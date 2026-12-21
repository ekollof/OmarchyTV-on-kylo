/*
 * mod_ui_console — a UI as a module, deliberately trivial.
 *
 * It subscribes to input/key and draws a text "home screen" on stdout, so the
 * whole UI lifecycle (load, start, stop, hot reload) can be exercised without a
 * display. The selection index is saved/restored, so `reload ui_console` keeps
 * the cursor where it was — that is the point of the state-handoff API.
 *
 * On the TV this module is replaced by a real renderer (DRM/Wayland/OMI); the
 * event contract stays identical.
 */
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"

#define TILES 4
static const char *g_tiles[TILES] = { "TV", "HDMI / sources", "apps & settings", "about" };

struct console_state {
    uint8_t sel;
    unsigned redraws;
};
#define OUT_SLOTS 8
#define OUT_FRAME_MAX 512

struct ctx {
    const oa_host_api *api;
    uint32_t sub_key;
    uint32_t sub_tick;
    struct console_state *state;
    int active;
    /* Async stdout writer: handlers never block on a full pipe.
     * Frames queue here; one worker owns fwrite/fflush. Queue
     * full drops the frame (counted). Stop discards pending. */
    pthread_mutex_t out_mu;
    pthread_cond_t out_cv;
    pthread_t out_thread;
    int out_on;
    int out_detached;
    int out_stop;
    int out_stopped;
    int out_broken; /* worker-only after start */
    char outq[OUT_SLOTS][OUT_FRAME_MAX];
    size_t out_len[OUT_SLOTS];
    int out_head, out_tail, out_count;
    unsigned long out_dropped;
    /* ABI 3 quiesce: selection state is detached and freed by a sched slice. */
    uint32_t cleanup_task;
    struct console_state *cleanup_state;
    unsigned cleanup_delay_ms;
    uint8_t saved_sel;
    int have_saved;
};

static void *out_worker(void *v)
{
    struct ctx *c = v;
    char frame[OUT_FRAME_MAX];

    for (;;) {
        size_t len;
        pthread_mutex_lock(&c->out_mu);
        while (!c->out_count && !c->out_stop)
            pthread_cond_wait(&c->out_cv, &c->out_mu);
        if (c->out_stop) {
            c->out_stopped = 1;
            pthread_mutex_unlock(&c->out_mu);
            return NULL;
        }
        len = c->out_len[c->out_head];
        memcpy(frame, c->outq[c->out_head], len);
        c->out_head = (c->out_head + 1) % OUT_SLOTS;
        c->out_count--;
        pthread_mutex_unlock(&c->out_mu);
        if (!c->out_broken &&
            (fwrite(frame, 1, len, stdout) != len || fflush(stdout) != 0))
            c->out_broken = 1; /* broken pipe: discard, keep draining */
    }
}

static void out_enqueue(struct ctx *c, const char *buf, size_t len)
{
    pthread_mutex_lock(&c->out_mu);
    if (!c->out_on || c->out_stop || c->out_count >= OUT_SLOTS ||
        len >= OUT_FRAME_MAX) {
        if (c->out_count >= OUT_SLOTS && ++c->out_dropped <= 3)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "ui_console: stdout queue full, frame dropped (n=%lu)",
                        c->out_dropped);
        pthread_mutex_unlock(&c->out_mu);
        return;
    }
    memcpy(c->outq[c->out_tail], buf, len);
    c->outq[c->out_tail][len] = '\0';
    c->out_len[c->out_tail] = len;
    c->out_tail = (c->out_tail + 1) % OUT_SLOTS;
    c->out_count++;
    pthread_cond_signal(&c->out_cv);
    pthread_mutex_unlock(&c->out_mu);
}

static void out_signal_stop(struct ctx *c)
{
    if (!c->out_on)
        return;
    pthread_mutex_lock(&c->out_mu);
    c->out_stop = 1;
    pthread_cond_broadcast(&c->out_cv);
    pthread_mutex_unlock(&c->out_mu);
}

static int out_is_stopped(struct ctx *c)
{
    int stopped;
    if (!c->out_on)
        return 1;
    pthread_mutex_lock(&c->out_mu);
    stopped = c->out_stopped;
    pthread_mutex_unlock(&c->out_mu);
    return stopped;
}

/* Bounded join; on timeout detach (worker may still write to
 * stdout after we return — destroy then leaks ctx, see there). */
static void out_join(struct ctx *c, long timeout_ms)
{
    struct timespec dl;
    if (!c->out_on)
        return;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += timeout_ms / 1000;
    dl.tv_nsec += (timeout_ms % 1000) * 1000000L;
    if (dl.tv_nsec >= 1000000000L) {
        dl.tv_sec++;
        dl.tv_nsec -= 1000000000L;
    }
    if (pthread_timedjoin_np(c->out_thread, NULL, &dl) != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "ui_console: stdout worker join timed out, detaching");
        pthread_detach(c->out_thread);
        c->out_detached = 1;
    }
    c->out_on = 0;
}

static int out_append(char *buf, size_t cap, size_t *off, const char *fmt,
                      ...)
{
    va_list ap;
    int n;

    if (*off >= cap)
        return -1;
    va_start(ap, fmt);
    n = vsnprintf(buf + *off, cap - *off, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *off)
        return -1;
    *off += (size_t)n;
    return 0;
}

static void draw(struct ctx *c)
{
    char buf[OUT_FRAME_MAX];
    size_t off = 0;
    int i;

    if (!c->active || !c->state) return;
    c->state->redraws++;
    if (out_append(buf, sizeof buf, &off,
                   "\n  +-- openaurora --------------------------------+\n") != 0)
        return;
    for (i = 0; i < TILES; i++)
        if (out_append(buf, sizeof buf, &off, "  | %s %-42s|\n",
                       i == c->state->sel ? ">" : " ", g_tiles[i]) != 0)
            return;
    if (out_append(buf, sizeof buf, &off,
                   "  +---------------------------------------------+\n") != 0)
        return;
    out_enqueue(c, buf, off);
}

/* key ids are the NEC command bytes published by mod_ir */
static void on_key(const void *evp, void *ud)
{
    struct ctx *c = ud;
    const oa_key_event *ev = evp;
    if (!c->active || !c->state || ev->kind != OA_KEY_PRESS)
        return;

    switch (ev->id) {
    case 0x30: /* '9' */
    case 0x50: /* '7' */
        break;
    default:
        break;
    }

    /* digits select a tile by number: 1..4 are cmd 0x20,0xa0,0xfa,0xe0 */
    switch (ev->id) {
    case 0x20: c->state->sel = 0; break;
    case 0xa0: c->state->sel = 1; break;
    case 0xfa: c->state->sel = 2; break;
    case 0xe0: c->state->sel = 3; break;
    case 0x8a: { /* OK */
        oa_action_event act;
        memset(&act, 0, sizeof act);
        act.kind = OA_ACTION_SELECT;
        act.index = c->state->sel;
        act.name = g_tiles[c->state->sel];
        c->api->emit(c->api->priv, OA_TOPIC_ACTION, &act);
        {
            char line[128];
            int n = snprintf(line, sizeof line, "  [ui] select %u (%s)\n",
                             c->state->sel, g_tiles[c->state->sel]);
            if (n > 0 && (size_t)n < sizeof line)
                out_enqueue(c, line, (size_t)n);
        }
        return;
    }
    default:
        c->api->log(c->api->priv, OA_LOG_DEBUG, "ui: key 0x%02x not bound", ev->id);
        return;
    }
    draw(c);
}

static void on_tick(const void *evp, void *ud)
{
    (void)evp;
    struct ctx *c = ud;
    if (c->active && c->state && c->state->redraws == 0)
        draw(c);
}

static int cleanup_step(void *v, uint32_t *delay_ms)
{
    (void)delay_ms;
    struct ctx *c = v;
    free(c->cleanup_state);
    c->cleanup_state = NULL;
    c->cleanup_task = 0;
    return OA_SCHED_DONE;
}

static void cancel_cleanup(struct ctx *c)
{
    if (c->cleanup_task) {
        const oa_sched_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SCHED, 1);
        if (s) {
            (void)s->cancel(s->context, c->cleanup_task);
            c->api->release(c->api->priv, OA_SVC_SCHED);
        }
        c->cleanup_task = 0;
    }
    free(c->cleanup_state);
    c->cleanup_state = NULL;
}

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->state = calloc(1, sizeof *c->state);
    if (!c->state) { free(c); return -1; }
    if (pthread_mutex_init(&c->out_mu, NULL) != 0 ||
        pthread_cond_init(&c->out_cv, NULL) != 0) {
        pthread_mutex_destroy(&c->out_mu);
        free(c->state);
        free(c);
        return -1;
    }
    c->api = api;
    *out = c;
    return 0;
}

static int m_start(void *v)
{
    struct ctx *c = v;
    if (c->active || c->cleanup_task || c->cleanup_state ||
        c->out_detached) return -EBUSY;
    long delay = atol(c->api->config_get(c->api->priv,
                                         "ui_console.cleanup_delay_ms", "0"));
    c->cleanup_delay_ms = delay > 0 ? (unsigned)delay : 0;
    if (!c->state && !(c->state = calloc(1, sizeof *c->state))) return -ENOMEM;
    if (c->have_saved) c->state->sel = c->saved_sel;
    c->sub_key = c->api->subscribe(c->api->priv, OA_TOPIC_KEY, on_key, c);
    c->sub_tick = c->api->subscribe(c->api->priv, OA_TOPIC_TICK, on_tick, c);
    if (!c->sub_key || !c->sub_tick) {
        if (c->sub_key) c->api->unsubscribe(c->api->priv, c->sub_key);
        if (c->sub_tick) c->api->unsubscribe(c->api->priv, c->sub_tick);
        c->sub_key = c->sub_tick = 0;
        return -1;
    }
    c->out_stop = 0;
    c->out_stopped = 0;
    c->out_broken = 0;
    c->out_head = c->out_tail = c->out_count = 0;
    if (pthread_create(&c->out_thread, NULL, out_worker, c) != 0) {
        c->api->unsubscribe(c->api->priv, c->sub_key);
        c->api->unsubscribe(c->api->priv, c->sub_tick);
        c->sub_key = c->sub_tick = 0;
        return -1;
    }
    c->out_on = 1;
    c->active = 1;
    draw(c);
    c->api->log(c->api->priv, OA_LOG_INFO, "ui_console up (selection %u)",
                c->state->sel);
    return 0;
}

/* ABI 3 gate: stop callbacks and unsubscribe synchronously, snapshot/detach
 * the selection state, then free it from a scheduler slice after
 * ui_console.cleanup_delay_ms. */
static int m_quiesce(void *v)
{
    struct ctx *c = v;
    struct console_state *state;

    if (!c) return 0;
    c->active = 0;
    if (c->sub_key) {
        c->api->unsubscribe(c->api->priv, c->sub_key);
        c->sub_key = 0;
    }
    if (c->sub_tick) {
        c->api->unsubscribe(c->api->priv, c->sub_tick);
        c->sub_tick = 0;
    }
    out_signal_stop(c);
    if (c->cleanup_task || c->cleanup_state) return -EAGAIN;
    state = c->state;
    c->state = NULL;
    if (state) {
        c->saved_sel = state->sel;
        c->have_saved = 1;
        if (!c->cleanup_delay_ms) {
            free(state);
        } else {
            const oa_sched_iface *s =
                c->api->lookup(c->api->priv, OA_SVC_SCHED, 1);
            if (!s) {
                free(state);
            } else {
                uint32_t id = 0;
                int rc = s->submit(s->context, cleanup_step, c,
                                   c->cleanup_delay_ms, &id);
                c->api->release(c->api->priv, OA_SVC_SCHED);
                if (rc) {
                    free(state);
                    return -EIO;
                }
                c->cleanup_state = state;
                c->cleanup_task = id;
                return -EAGAIN;
            }
        }
    }
    return out_is_stopped(c) ? 0 : -EAGAIN;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    c->active = 0;
    if (c->sub_key) {
        c->api->unsubscribe(c->api->priv, c->sub_key);
        c->sub_key = 0;
    }
    if (c->sub_tick) {
        c->api->unsubscribe(c->api->priv, c->sub_tick);
        c->sub_tick = 0;
    }
    out_join(c, 2000);
    cancel_cleanup(c);
    free(c->state);
    c->state = NULL;
}

static void m_destroy(void *v)
{
    struct ctx *c = v;
    if (c->out_on)
        out_join(c, 500);
    if (c->out_detached) {
        /* Worker still dereferences the queue/mutex: leak ctx
         * rather than free under it (process-lifetime toy skin). */
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "ui_console: detached stdout worker; leaking ctx");
        return;
    }
    cancel_cleanup(c);
    free(c->state);
    pthread_mutex_destroy(&c->out_mu);
    pthread_cond_destroy(&c->out_cv);
    free(c);
}

static size_t m_save(void *v, void *buf, size_t cap)
{
    struct ctx *c = v;
    uint8_t sel = c->state ? c->state->sel : c->saved_sel;
    if (!c->state && !c->have_saved) return 0;
    if (buf && cap >= 1) ((unsigned char *)buf)[0] = sel;
    return 1;
}

static int m_restore(void *v, const void *buf, size_t len)
{
    struct ctx *c = v;
    if (len < 1) return -1;
    uint8_t sel = ((const unsigned char *)buf)[0];
    if (sel >= TILES) sel = 0;
    c->saved_sel = sel;
    c->have_saved = 1;
    if (!c->state && !(c->state = calloc(1, sizeof *c->state))) return -1;
    c->state->sel = sel;
    return 0;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "ui_console",
    .version = "0.1",
    .requires = { "", 0 },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .save = m_save,
    .restore = m_restore,
    .quiesce = m_quiesce,
};

OA_MODULE_EXPORT(g_module)
