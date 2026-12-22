/*
 * mod_audio_amp — gated AD82587 Init lifecycle.
 *
 * The blocking vendor Init runs on the existing amp_owner worker; the host
 * loop only submits, polls the completion and copies state. Hardware is
 * disabled by default:
 *
 *   audio_amp.enable = 0|1        explicit hardware gate
 *   audio_amp.monitor = 0|1       DEV_AMP_ID periodic check (default 0)
 *   audio_amp.hwprofile = PATH    EFSL profile (default /conf/mb230_hwprofile.bin)
 *   audio_amp.cleanup_delay_ms    diagnostic async-quiesce delay
 *
 * When enabled, start requires a ready plat service (platform GPIO/video
 * prelude, including NDAL_VideoExt_OpenDevice(0,10) for the STBC global fd),
 * reads the profile, opens the fixed MB230 AD82587 I2C session for writing and
 * creates the amp owner with the recovered cold-boot image. Nothing is
 * written until `amp-init` is requested. The service is reloadable: quiesce
 * unpublishes it, detaches the owner/I2C session and finishes the blocking
 * join plus close on a worker.
 */
#include <errno.h>
#include <stddef.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "openaurora/amp_board.h"
#include "openaurora/amp_i2c.h"
#include "openaurora/amp_init.h"
#include "openaurora/amp_monitor.h"
#include "openaurora/amp_owner.h"
#include "openaurora/amp_vendor.h"
#include "openaurora/audio_amp.h"
#include "openaurora/module.h"
#include "openaurora/services.h"

struct ctx {
    const oa_host_api *api;
    int published;
    int enabled;
    int monitor_enabled;
    int monitor_vendor_returns;
    int extended_enabled;
    int volume_known, volume;
    int soft_mute_known, soft_mute;
    int hp_mute_known, hp_mute;
    uint64_t monitor_timer;
    unsigned monitor_initial_ms;
    unsigned monitor_period_ms;
    const oa_plat_iface *plat;
    oa_amp_i2c *i2c;
    oa_amp_owner *owner;
    oa_amp_board board;
    oa_amp_vendor vendor;
    oa_amp_init_io init_io;
    oa_ad82587_profile profile;
    char power[32];
    int submitted;
    int have_result;
    oa_amp_completion result;
    int mute_known;
    int mute_state;
    int balance_known;
    int balance_state;

    /* ABI 3 quiesce: detach the owner/session, then join and close on a
     * worker. The host retries until the cleanup thread exits. */
    pthread_t cleanup_thread;
    int cleanup_running;
    oa_amp_owner *cleanup_owner;
    oa_amp_i2c *cleanup_i2c;
    int cleanup_result;
    unsigned cleanup_delay_ms;
};

static struct ctx *g_ctx;

static int load_profile(const char *path, oa_ad82587_profile *profile,
                        char power[32])
{
    if (!path || !*path || !profile || !power)
        return -EINVAL;
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
        return -errno;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 0x44 ||
        st.st_size > 16 * 1024 * 1024) {
        close(fd);
        return -EINVAL;
    }
    size_t size = (size_t)st.st_size;
    unsigned char *data = malloc(size + 1);
    if (!data) {
        close(fd);
        return -ENOMEM;
    }
    size_t got = 0;
    while (got < size) {
        ssize_t n = read(fd, data + got, size - got);
        if (n > 0) {
            got += (size_t)n;
            continue;
        }
        if (n < 0 && errno == EINTR)
            continue;
        free(data);
        close(fd);
        return -EIO;
    }
    close(fd);
    int rc = oa_ad82587_profile_from_hw(data, size, profile, power);
    free(data);
    return rc ? -rc : 0;
}

/* Worker-side monitor read. The owner invokes this on its worker, never on the
 * loop; the I2C session is module-owned and kept alive until quiesce. */
static int monitor_read(void *ud, uint8_t first, uint8_t count, uint8_t *out)
{
    struct ctx *c = ud;
    if (!c || !c->i2c || first != 3 || count != 3 || !out)
        return -EINVAL;
    return oa_amp_i2c_read_volume(c->i2c, out);
}

static void poll_result(struct ctx *c);

/* Loop timer: collect any owner completion first (otherwise one untaken
 * monitor result would block every later check), then submit one bounded
 * check. A pending/untaken job is skipped, not queued. */
static void monitor_tick(void *ud)
{
    struct ctx *c = ud;
    if (!c || !c->published || !c->enabled || !c->monitor_enabled || !c->owner ||
        !c->i2c)
        return;
    poll_result(c);
    uint64_t ticket = 0;
    int rc = oa_amp_owner_submit_monitor(c->owner, monitor_read, c, &ticket);
    if (rc == 0) {
        c->submitted = 1;
    } else if (rc != -EBUSY) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "audio_amp: monitor submit failed (%d)", rc);
    }
}

static void poll_result(struct ctx *c)
{
    if (!c->owner || !c->submitted)
        return;
    oa_amp_completion completion;
    int rc = oa_amp_owner_take(c->owner, &completion);
    if (rc == 1) {
        c->submitted = 0;
        if (completion.kind == OA_AMP_JOB_INIT) {
            c->result = completion;
            c->have_result = 1;
            /* Init ends with the vendor Mute(1) step. The caller must unmute
             * through amp-mute 0 when the audio path is ready; the stock boot
             * flow does the same after DEV_AMP_Init. */
            c->mute_known = 1;
            c->mute_state = completion.state.mute_cached ? 1 : 0;
        } else if (completion.kind == OA_AMP_JOB_MUTE) {
            /* Never overwrite the retained Init result; apply a later mute
             * completion only to the mute cache. */
            if (completion.native_result == 0) {
                c->mute_known = 1;
                c->mute_state = completion.value ? 1 : 0;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "audio_amp: mute -> %d (ticket %llu)",
                            c->mute_state,
                            (unsigned long long)completion.ticket);
            } else {
                c->api->log(c->api->priv, OA_LOG_ERROR,
                            "audio_amp: mute failed (%d, ticket %llu)",
                            completion.native_result,
                            (unsigned long long)completion.ticket);
            }
        } else if (completion.kind == OA_AMP_JOB_BALANCE) {
            if (completion.native_result == 0) {
                c->balance_known = 1;
                c->balance_state = completion.value;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "audio_amp: balance -> %d (ticket %llu)",
                            c->balance_state,
                            (unsigned long long)completion.ticket);
            } else {
                c->api->log(c->api->priv, OA_LOG_ERROR,
                            "audio_amp: balance failed (%d, ticket %llu)",
                            completion.native_result,
                            (unsigned long long)completion.ticket);
            }
        } else if (completion.kind == OA_AMP_JOB_VOLUME) {
            if (completion.native_result == 0) {
                c->volume_known = 1;
                c->volume = completion.value;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "audio_amp: reg3 volume -> %d (ticket %llu)",
                            c->volume, (unsigned long long)completion.ticket);
            } else {
                c->api->log(c->api->priv, OA_LOG_ERROR,
                            "audio_amp: SetVolume failed (%d, ticket %llu)",
                            completion.native_result,
                            (unsigned long long)completion.ticket);
            }
        } else if (completion.kind == OA_AMP_JOB_SOFTMUTE) {
            if (completion.native_result == 0) {
                c->soft_mute_known = 1;
                c->soft_mute = completion.value ? 1 : 0;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "audio_amp: soft mute -> %d (ticket %llu)",
                            c->soft_mute, (unsigned long long)completion.ticket);
            } else {
                c->api->log(c->api->priv, OA_LOG_ERROR,
                            "audio_amp: SoftMute failed (%d, ticket %llu)",
                            completion.native_result,
                            (unsigned long long)completion.ticket);
            }
        } else if (completion.kind == OA_AMP_JOB_HP_MUTE) {
            if (completion.native_result == 0) {
                c->hp_mute_known = 1;
                c->hp_mute = completion.value ? 1 : 0;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "audio_amp: hp mute -> %d (ticket %llu)",
                            c->hp_mute, (unsigned long long)completion.ticket);
            } else {
                c->api->log(c->api->priv, OA_LOG_ERROR,
                            "audio_amp: HP_Mute failed (%d, ticket %llu)",
                            completion.native_result,
                            (unsigned long long)completion.ticket);
            }
        } else if (completion.kind == OA_AMP_JOB_GET_VOLUME) {
            if (completion.native_result == 0) {
                c->volume_known = 1;
                c->volume = completion.value;
                c->api->log(c->api->priv, OA_LOG_INFO,
                            "audio_amp: reg3 read -> %d (ticket %llu)",
                            c->volume, (unsigned long long)completion.ticket);
            } else {
                c->api->log(c->api->priv, OA_LOG_ERROR,
                            "audio_amp: GetVolume failed (%d, ticket %llu)",
                            completion.native_result,
                            (unsigned long long)completion.ticket);
            }
        } else if (completion.kind == OA_AMP_JOB_MONITOR) {
            /* The worker already ran Init->Mute(0) on mismatch. Do not touch
             * the user Init result/caches; log the bounded worker message. */
            c->api->log(c->api->priv,
                        completion.native_result < 0 ? OA_LOG_WARN : OA_LOG_INFO,
                        "audio_amp: monitor result %d fail %u mismatch %u "
                        "(ticket %llu): %s", completion.native_result,
                        completion.monitor_read_failures,
                        completion.monitor_mismatches,
                        (unsigned long long)completion.ticket,
                        completion.monitor_log);
        } else {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "audio_amp: unknown completion kind %d",
                        completion.kind);
        }
    } else if (rc < 0) {
        c->submitted = 0;
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "audio_amp: completion take failed (%d)", rc);
    }
}

static int iface_init(void)
{
    struct ctx *c = g_ctx;
    if (!c || !c->published || !c->enabled || !c->owner)
        return -ENODEV;
    poll_result(c);
    if (c->submitted)
        return -EBUSY;
    /* A successful Init result is final for this generation. A failed result
     * (0 = first write failed, negative = argument error) may be retried: the
     * owner keeps the preceding image, matching the vendor's repeated-Init
     * contract. */
    if (c->have_result && c->result.native_result == 1)
        return -EBUSY;
    if (c->have_result)
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "audio_amp: retrying Init after result %d",
                    c->result.native_result);
    uint64_t ticket = 0;
    int rc = oa_amp_owner_submit(c->owner, &c->profile, &ticket);
    if (rc)
        return rc;
    c->submitted = 1;
    c->have_result = 0;
    c->mute_known = 0;
    c->balance_known = 0;
    memset(&c->result, 0, sizeof c->result);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio_amp: init submitted (ticket %llu)",
                (unsigned long long)ticket);
    return 0;
}

/* Version-split state writers: the caller's struct is only as large as the
 * interface version it looked up. v1 stops at balance; v3 is the full struct.
 * Never write appended fields through a v1/v2 table. */
static int state_common(struct ctx *c, oa_audio_amp_status *out)
{
    if (!c || !out || !c->published)
        return -ENODEV;
    poll_result(c);
    memset(out, 0, sizeof *out);
    out->enabled = c->enabled;
    out->busy = c->submitted;
    out->have_result = c->have_result;
    if (c->have_result) {
        out->ticket = c->result.ticket;
        out->native_result = c->result.native_result;
        out->reset_cached = c->result.state.reset_cached;
        out->mute_cached = c->result.state.mute_cached;
    } else {
        out->native_result = -1;
    }
    out->mute_known = c->mute_known;
    out->mute = c->mute_known ? c->mute_state : 0;
    out->balance_known = c->balance_known;
    out->balance = c->balance_known ? c->balance_state : 0;
    out->volume_known = c->volume_known;
    out->volume = c->volume_known ? c->volume : 0;
    out->soft_mute_known = c->soft_mute_known;
    out->soft_mute = c->soft_mute_known ? c->soft_mute : 0;
    return 0;
}

static int iface_state(oa_audio_amp_status *out)
{
    /* v2 struct size; also used by the v3 table (its struct is the same or
     * larger). v1 callers must use iface_state_v1. */
    return state_common(g_ctx, out);
}

static int iface_state_v1(oa_audio_amp_status *out)
{
    oa_audio_amp_status st;
    int rc = state_common(g_ctx, &st);
    if (rc == 0)
        /* v1 callers' struct ends before volume_known. Copy only that prefix;
         * never write sizeof(st) through an older caller's buffer. */
        memcpy(out, &st, offsetof(oa_audio_amp_status, volume_known));
    return rc;
}

static int iface_hp_state(int *known, int *value)
{
    struct ctx *c = g_ctx;
    if (!c || !c->published)
        return -ENODEV;
    poll_result(c);
    if (known)
        *known = c->hp_mute_known;
    if (value)
        *value = c->hp_mute_known ? c->hp_mute : 0;
    return 0;
}

static int iface_set_mute(int on)
{
    struct ctx *c = g_ctx;
    if (!c || !c->published || !c->enabled || !c->owner)
        return -ENODEV;
    poll_result(c);
    /* One ordered owner slot: a mute cannot overtake a pending Init or an
     * untaken result. The STBC/GPIO write runs only on the worker. */
    if (c->submitted)
        return -EBUSY;
    if (on != 0 && on != 1)
        return -EINVAL;
    uint64_t ticket = 0;
    int rc = oa_amp_owner_submit_mute(c->owner, on, &ticket);
    if (rc)
        return rc;
    c->submitted = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio_amp: mute submitted -> %d (ticket %llu)", on,
                (unsigned long long)ticket);
    return 0;
}

static int iface_set_balance(int balance)
{
    struct ctx *c = g_ctx;
    if (!c || !c->published || !c->enabled || !c->owner)
        return -ENODEV;
    poll_result(c);
    if (c->submitted)
        return -EBUSY;
    uint8_t reg4 = 0, reg5 = 0;
    if (oa_ad82587_balance_regs(balance, &reg4, &reg5) != 0)
        return -EINVAL;
    uint64_t ticket = 0;
    int rc = oa_amp_owner_submit_balance(c->owner, balance, &ticket);
    if (rc)
        return rc;
    c->submitted = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio_amp: balance submitted -> %d (ticket %llu)", balance,
                (unsigned long long)ticket);
    return 0;
}

/* Vendor-boolean register read for the extended jobs. Never called on the
 * control loop: the owner copies this pointer and calls it on its worker. */
static int amp_register_read(void *ud, uint8_t first, uint8_t count,
                             uint8_t *out)
{
    struct ctx *c = ud;
    return oa_amp_i2c_read_regs(c->i2c, first, count, out) == 0 ? 1 : 0;
}

static int submit_extended(struct ctx *c, int kind)
{
    uint64_t ticket = 0;
    int rc;
    if (!c || !c->published || !c->enabled || !c->owner || !c->extended_enabled)
        return -ENODEV;
    poll_result(c);
    if (c->submitted)
        return -EBUSY;
    if (kind == OA_AMP_JOB_VOLUME)
        rc = oa_amp_owner_submit_volume(c->owner, c->volume, &ticket);
    else if (kind == OA_AMP_JOB_GET_VOLUME)
        rc = oa_amp_owner_submit_get_volume(c->owner, &ticket);
    else if (kind == OA_AMP_JOB_HP_MUTE)
        rc = oa_amp_owner_submit_hp_mute(c->owner, c->hp_mute, &ticket);
    else
        rc = oa_amp_owner_submit_soft_mute(c->owner, c->soft_mute, &ticket);
    if (rc)
        return rc;
    c->submitted = 1;
    return 0;
}

static int iface_set_volume(int volume)
{
    struct ctx *c = g_ctx;
    if (!c || !c->extended_enabled || volume < 0 || volume > 255)
        return -EINVAL;
    c->volume = volume;
    return submit_extended(c, OA_AMP_JOB_VOLUME);
}

static int iface_get_volume(void)
{
    struct ctx *c = g_ctx;
    return submit_extended(c, OA_AMP_JOB_GET_VOLUME);
}

static int iface_soft_mute(int on)
{
    struct ctx *c = g_ctx;
    if (!c || !c->extended_enabled || (on != 0 && on != 1))
        return -EINVAL;
    c->soft_mute = on;
    return submit_extended(c, OA_AMP_JOB_SOFTMUTE);
}

static int iface_hp_mute(int on)
{
    struct ctx *c = g_ctx;
    if (!c || !c->extended_enabled || (on != 0 && on != 1))
        return -EINVAL;
    c->hp_mute = on;
    return submit_extended(c, OA_AMP_JOB_HP_MUTE);
}

static const oa_audio_amp_iface g_iface = {
    .init = iface_init, .state = iface_state_v1, .set_mute = iface_set_mute,
    .set_balance = iface_set_balance
};
static const oa_audio_amp_iface g_iface_ext = {
    .init = iface_init, .state = iface_state, .set_mute = iface_set_mute,
    .set_balance = iface_set_balance, .set_volume = iface_set_volume,
    .get_volume = iface_get_volume, .soft_mute = iface_soft_mute,
    .hp_mute = iface_hp_mute, .hp_state = iface_hp_state
};

static void release_plat(struct ctx *c)
{
    if (c->plat) {
        c->api->release(c->api->priv, OA_SVC_PLAT);
        c->plat = NULL;
    }
}

static void finish_owner(oa_amp_owner *owner, int *result)
{
    if (!owner)
        return;
    int rc = oa_amp_owner_quiesce(owner);
    while (rc == -EBUSY) {
        const struct timespec pause = { .tv_nsec = 5000000 };
        (void)nanosleep(&pause, NULL);
        rc = oa_amp_owner_join(owner);
    }
    if (rc == 0) {
        if (oa_amp_owner_destroy(owner) != 0 && result)
            *result = -1;
    } else if (result) {
        *result = -1;
    }
}

static void *cleanup_worker(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_delay_ms) {
        const struct timespec pause = {
            .tv_sec = c->cleanup_delay_ms / 1000u,
            .tv_nsec = (long)(c->cleanup_delay_ms % 1000u) * 1000000L
        };
        (void)nanosleep(&pause, NULL);
    }
    oa_amp_owner *owner = c->cleanup_owner;
    c->cleanup_owner = NULL;
    int result = 0;
    finish_owner(owner, &result);
    oa_amp_i2c *i2c = c->cleanup_i2c;
    c->cleanup_i2c = NULL;
    if (i2c && oa_amp_i2c_close(&i2c) != 0)
        result = -1;
    c->cleanup_result = result;
    return NULL;
}

static void stop_monitor(struct ctx *c)
{
    if (c->monitor_timer) {
        c->api->timer_del(c->api->priv, c->monitor_timer);
        c->monitor_timer = 0;
    }
    c->monitor_enabled = 0;
    c->monitor_vendor_returns = 0;
}

static void teardown_now(struct ctx *c)
{
    stop_monitor(c);
    if (c->published) {
        c->api->unpublish(c->api->priv, OA_SVC_AUDIO_AMP);
        c->published = 0;
    }
    release_plat(c);
    if (c->cleanup_running) {
        (void)pthread_join(c->cleanup_thread, NULL);
        c->cleanup_running = 0;
    }
    oa_amp_owner *owner = c->cleanup_owner;
    c->cleanup_owner = NULL;
    if (!owner)
        owner = c->owner;
    c->owner = NULL;
    int result = 0;
    finish_owner(owner, &result);
    oa_amp_i2c *i2c = c->cleanup_i2c;
    c->cleanup_i2c = NULL;
    if (!i2c)
        i2c = c->i2c;
    c->i2c = NULL;
    if (i2c)
        (void)oa_amp_i2c_close(&i2c);
}

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION ||
        !out)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    g_ctx = c;
    *out = c;
    return 0;
}

static int m_start(void *v)
{
    struct ctx *c = v;
    if (c->published || c->cleanup_running || c->owner || c->i2c)
        return -EBUSY;
    c->submitted = 0;
    c->have_result = 0;
    c->mute_known = 0;
    c->mute_state = 0;
    c->balance_known = 0;
    c->balance_state = 0;
    c->monitor_enabled = 0;
    c->monitor_vendor_returns = 0;
    c->monitor_timer = 0;
    memset(&c->result, 0, sizeof c->result);
    long delay = atol(c->api->config_get(c->api->priv,
                                         "audio_amp.cleanup_delay_ms", "0"));
    c->cleanup_delay_ms = delay > 0 ? (unsigned)delay : 0;
    const char *enable = c->api->config_get(c->api->priv,
                                             "audio_amp.enable", "0");
    c->enabled = enable && (!strcmp(enable, "1") || !strcmp(enable, "true"));

    if (c->enabled) {
        c->plat = c->api->lookup(c->api->priv, OA_SVC_PLAT, 1);
        if (!c->plat || c->plat->is_ready() != 1 ||
            c->plat->stage_errors() != 0) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "audio_amp: platform is not ready; refusing hardware");
            release_plat(c);
            return -ENODEV;
        }
        const char *path = c->api->config_get(
            c->api->priv, "audio_amp.hwprofile",
            "/conf/mb230_hwprofile.bin");
        int rc = load_profile(path, &c->profile, c->power);
        if (rc) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "audio_amp: profile '%s' rejected (%d)", path, rc);
            release_plat(c);
            return rc;
        }
        rc = oa_amp_i2c_open(&c->i2c, 1, NULL);
        if (rc) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "audio_amp: I2C open failed (%d)", rc);
            release_plat(c);
            return rc;
        }
        oa_amp_board_defaults(&c->board);
        oa_amp_vendor_io vio;
        memset(&vio, 0, sizeof vio);
        if (oa_amp_vendor_init(&c->vendor, &vio, c->i2c, &c->board,
                               &c->init_io) != 0) {
            (void)oa_amp_i2c_close(&c->i2c);
            release_plat(c);
            return -EINVAL;
        }
        oa_amp_init_state initial;
        memset(&initial, 0, sizeof initial);
        memcpy(initial.image, oa_ad82587_baseline, OA_AD82587_REGISTERS);
        rc = oa_amp_owner_create(&c->owner, &initial, &c->init_io);
        if (rc) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "audio_amp: owner create failed (%d)", rc);
            (void)oa_amp_i2c_close(&c->i2c);
            release_plat(c);
            return rc;
        }
        /* The monitor's on-mismatch reinit uses the same configured image as
         * an explicit Init; carry it into the owner before any job runs. */
        rc = oa_amp_owner_set_profile(c->owner, &c->profile);
        if (rc) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "audio_amp: owner profile rejected (%d)", rc);
            (void)oa_amp_i2c_close(&c->i2c);
            release_plat(c);
            return rc;
        }
    }

    const char *extended = c->api->config_get(c->api->priv,
        "audio_amp.extended_controls", "0");
    c->extended_enabled = c->enabled && extended &&
        (!strcmp(extended, "1") || !strcmp(extended, "true"));
    if (c->extended_enabled && c->owner && c->i2c) {
        int rc = oa_amp_owner_set_register_read(c->owner, amp_register_read, c);
        if (rc) {
            c->extended_enabled = 0;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "audio_amp: register read setup failed (%d)", rc);
        }
    } else if (c->extended_enabled) {
        c->extended_enabled = 0;
    }
    uint32_t iface_version = c->extended_enabled ? 3u : 1u;
    const oa_audio_amp_iface *iface = c->extended_enabled ? &g_iface_ext : &g_iface;
    if (c->api->publish(c->api->priv, OA_SVC_AUDIO_AMP, iface_version, iface) != 0) {
        teardown_now(c);
        return -1;
    }
    c->published = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "audio_amp: %s (profile '%s', %u registers)",
                c->enabled ? "hardware enabled" : "disabled",
                c->enabled ? c->profile.speaker_power : "-",
                OA_AD82587_REGISTERS);

    const char *monitor = c->api->config_get(c->api->priv,
                                             "audio_amp.monitor", "0");
    c->monitor_enabled = c->enabled && monitor &&
        (!strcmp(monitor, "1") || !strcmp(monitor, "true"));
    const char *vendor = c->api->config_get(c->api->priv,
        "audio_amp.monitor_vendor_returns", "0");
    c->monitor_vendor_returns = vendor &&
        (!strcmp(vendor, "1") || !strcmp(vendor, "true"));
    if (c->monitor_enabled && c->owner) {
        int rc = oa_amp_owner_set_monitor_vendor_returns(
            c->owner, c->monitor_vendor_returns);
        if (rc) {
            c->monitor_vendor_returns = 0;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "audio_amp: monitor vendor-return setup failed (%d)",
                        rc);
        }
    }
    if (c->monitor_enabled) {
        const char *initial = c->api->config_get(c->api->priv,
            "audio_amp.monitor_initial_ms", "15000");
        const char *period = c->api->config_get(c->api->priv,
            "audio_amp.monitor_period_ms", "2500");
        long first = atol(initial), every = atol(period);
        c->monitor_initial_ms = first > 0 ? (unsigned)first : 15000;
        c->monitor_period_ms = every > 0 ? (unsigned)every : 2500;
        c->monitor_timer = c->api->timer_add(c->api->priv,
            c->monitor_initial_ms, c->monitor_period_ms, monitor_tick, c);
        if (!c->monitor_timer) {
            c->monitor_enabled = 0;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "audio_amp: monitor timer unavailable");
        } else {
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "audio_amp: monitor enabled (%u/%u ms)",
                        c->monitor_initial_ms, c->monitor_period_ms);
        }
    }
    return 0;
}

static void m_stop(void *v)
{
    teardown_now(v);
}

static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c)
        return 0;
    if (c->cleanup_running) {
        for (int i = 0; i < 10; i++) {
            int rc = pthread_tryjoin_np(c->cleanup_thread, NULL);
            if (rc == 0) {
                c->cleanup_running = 0;
                int result = c->cleanup_result;
                c->cleanup_result = 0;
                if (result) {
                    c->api->log(c->api->priv, OA_LOG_ERROR,
                                "audio_amp: cleanup failed (%d)", result);
                    return -EIO;
                }
                return 0;
            }
            if (rc != EBUSY) {
                c->cleanup_running = 0;
                return -EIO;
            }
            const struct timespec pause = { .tv_nsec = 5000000 };
            (void)nanosleep(&pause, NULL);
        }
        return -EAGAIN;
    }

    stop_monitor(c);
    if (c->published) {
        c->api->unpublish(c->api->priv, OA_SVC_AUDIO_AMP);
        c->published = 0;
    }
    c->enabled = 0;
    release_plat(c);
    if (!c->owner && !c->i2c) {
        c->submitted = 0;
        return 0;
    }
    c->cleanup_owner = c->owner;
    c->owner = NULL;
    c->cleanup_i2c = c->i2c;
    c->i2c = NULL;
    c->submitted = 0;
    int rc = pthread_create(&c->cleanup_thread, NULL, cleanup_worker, c);
    if (rc) {
        /* Rare fallback: finish on the loop rather than leaking devices. */
        int result = 0;
        finish_owner(c->cleanup_owner, &result);
        c->cleanup_owner = NULL;
        if (c->cleanup_i2c) {
            (void)oa_amp_i2c_close(&c->cleanup_i2c);
            c->cleanup_i2c = NULL;
        }
        return -EIO;
    }
    c->cleanup_running = 1;
    return -EAGAIN;
}

static void m_destroy(void *v)
{
    struct ctx *c = v;
    if (!c)
        return;
    teardown_now(c);
    if (g_ctx == c)
        g_ctx = NULL;
    free(c);
}

/* standby: release the vendor I2C session and owner thread. The hardware
 * registers are not read back; resume starts a fresh generation, so a
 * successful Init result and caches are intentionally not carried across. */
static int m_suspend(void *v)
{
    struct ctx *c = v;
    /* Drain a completed-but-untaken result first (mute/balance jobs
     * have no routine poller when the monitor is off, so `submitted`
     * would otherwise stick at 1 forever). A still-running job means
     * the owner worker may be inside the Init sequencer; joining it
     * here would block the host loop. Reject without changing state
     * so the caller can amp-state and retry. */
    if (c)
        poll_result(c);
    /* Stock DEV_AMP_PowerDown(amp,1) runs before device suspend:
     * mute the output stage first (bounded wait for the owner
     * job), then tear down. Still-running after the bound falls
     * into the -EBUSY retry below. */
    if (c && c->owner && c->mute_known && !c->mute_state && !c->submitted) {
        uint64_t ticket = 0;

        if (oa_amp_owner_submit_mute(c->owner, 1, &ticket) == 0) {
            int waited;

            c->submitted = 1;
            for (waited = 0; waited < 200 && c->submitted; waited++) {
                struct timespec pause = {0, 5 * 1000 * 1000};

                poll_result(c);
                if (!c->submitted)
                    break;
                (void)nanosleep(&pause, NULL);
            }
            if (c->submitted)
                c->api->log(c->api->priv, OA_LOG_WARN, "audio_amp: mute-down timed out at suspend");
        }
    }
    if (!c || c->cleanup_running || c->submitted)
        return -EBUSY;
    teardown_now(c);
    return 0;
}

static int m_resume(void *v)
{
    struct ctx *c = v;
    if (c->published && c->owner) return 0; /* already resumed */
    return m_start(v);
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof g_module,
    .name = "audio_amp",
    .version = "0.1",
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .quiesce = m_quiesce,
    .suspend = m_suspend,
    .resume = m_resume,
};

OA_MODULE_EXPORT(g_module)
