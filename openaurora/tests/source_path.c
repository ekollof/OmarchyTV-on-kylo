/* Call-order/argument test for the recovered source switch. Fake HAL only;
 * no TV, /dev, vendor library or display. */
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "openaurora/broadcast.h"
#include "openaurora/channels.h"
#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"
#include "openaurora/hdmi_switch.h"
#include "openaurora/source_vin.h"
#include "source_fake.h"

extern const oa_module *oa_module_entry(void);
static const oa_source_iface *iface;
static const oa_tuner_select_iface *select_iface;
static char select_log[4096];
static size_t select_log_n;
static int source_events;
static uint8_t source_event_type;
static int enabled = 1;
static int color_gate;
static int vin_gate;
static int inactive_gate;
static int effects_gate;
static int sink_gate;
static int vm_gate;
static const oa_video_mute_iface *vm_iface;
static int earphone_events, earphone_last_plugin;
static void (*fake_timer_cb)(void *);
static void *fake_timer_ud;
static uint64_t fake_timer_add(void *p, uint32_t delay_ms, uint32_t repeat_ms,
                               void (*cb)(void *), void *ud)
{
    (void)p; (void)delay_ms; (void)repeat_ms;
    fake_timer_cb = cb;
    fake_timer_ud = ud;
    return 99;
}
static void fake_timer_del(void *p, uint64_t id)
{
    (void)p; (void)id;
    fake_timer_cb = NULL;
    fake_timer_ud = NULL;
}
static int audio_mute_calls;
static int audio_last_mute;
static int audio_src_calls;
static int audio_src_type;
static int audio_src_rc = -2;
static int fake_select_video_type(int type)
{
    audio_src_calls++;
    audio_src_type = type;
    return audio_src_rc;
}
static const oa_audio_source_iface fake_audio_source = {
    .select_video_type = fake_select_video_type
};
static int pos;

static struct oa_channel_entry channel_entries[3];
static struct oa_channel_snapshot channel_snapshot = {
    .entries = channel_entries, .count = 3, .source = 1
};
static uint32_t tuner_selected;
static int tuner_select_calls;

static const struct oa_channel_snapshot *fake_channel_snapshot(void)
{
    return &channel_snapshot;
}
static const oa_channel_iface fake_channels = {
    fake_channel_snapshot, NULL, NULL
};
static int fake_tuner_select(uint32_t handle)
{
    tuner_selected = handle;
    tuner_select_calls++;
    return 0;
}
static const oa_tuner_iface fake_tuner = {
    NULL, NULL, NULL, fake_tuner_select, NULL
};

static int fake_pq_set_ipcsc(int path)
{
    source_fake_pq_ipcsc(path);
    return 0;
}
static int fake_pq_set_hdmi_pc(int on)
{
    source_fake_pq_hdmi_pc(on);
    return 0;
}
static int fake_pq_set_hdr_mode(int mode)
{
    (void)mode;
    return 0;
}
static int fake_pq_get_hdr_status(int *out)
{
    (void)out;
    return -1;
}
static int fake_pq_set_rgb_only(int on)
{
    (void)on;
    return 0;
}
static const oa_plat_pq_iface fake_plat_pq = {
    .set_hdr_mode = fake_pq_set_hdr_mode,
    .set_ipcsc = fake_pq_set_ipcsc,
    .set_hdmi_pc = fake_pq_set_hdmi_pc,
    .get_hdr_status = fake_pq_get_hdr_status,
    .set_rgb_only = fake_pq_set_rgb_only,
};

static struct oa_service_row service_rows[3] = {
    { .handle = 100 }, { .handle = 200 }, { .handle = 300 }
};
static struct oa_service_list service_list = {
    .rows = service_rows, .count = 3, .capacity = 3
};
static const struct oa_service_list *fake_service_snapshot(void)
{
    return &service_list;
}
static int fake_service_format(const struct oa_service_list *list, size_t index,
                               char *buf, size_t cap)
{
    (void)list; (void)index; (void)buf; (void)cap;
    return -1;
}
static const oa_service_list_iface fake_services = {
    fake_service_snapshot, fake_service_format
};

static int fake_audio_set_mute(int on)
{
    audio_mute_calls++;
    audio_last_mute = on ? 1 : 0;
    return 0;
}
static const oa_audio_iface fake_audio = {
    NULL, NULL, fake_audio_set_mute, NULL, NULL
};
static int fake_audio_set_mute_raw(int on)
{
    audio_mute_calls++;
    audio_last_mute = on ? 1 : 0;
    return 0;
}
static const oa_audio_effect_iface fake_audio_effect = { fake_audio_set_mute_raw };
static int earphone_gate;
static int cec_block;
static int fake_cec_local_permitted(void) { return cec_block ? 0 : 1; }
static const oa_cec_audio_iface fake_cec_audio = {
    NULL, NULL, fake_cec_local_permitted, NULL, NULL, NULL, NULL, NULL
};

#define SKIP INT64_MIN
static void expect(int kind, int64_t a, int64_t b, int64_t c, int64_t d,
                   int64_t e)
{
    assert(pos < source_fake_count());
    int at = pos++;
    const struct source_fake_event *ev = source_fake_at(at);
    if (!ev || ev->kind != kind) {
        fprintf(stderr, "expect pos=%d want=%d got=%d a=%lld b=%lld c=%lld d=%lld e=%lld\n",
                at, kind, ev ? ev->kind : -1,
                ev ? (long long)ev->a : -1, ev ? (long long)ev->b : -1,
                ev ? (long long)ev->c : -1, ev ? (long long)ev->d : -1,
                ev ? (long long)ev->e : -1);
        assert(0);
    }
    if (a != SKIP) assert(ev->a == a);
    if (b != SKIP) assert(ev->b == b);
    if (c != SKIP) assert(ev->c == c);
    if (d != SKIP) assert(ev->d == d);
    if (e != SKIP) assert(ev->e == e);
}
static void expect_fd(int a, int b, int c, int d, int e, int f, int g,
                      int h, int i)
{
    assert(pos < source_fake_count());
    const struct source_fake_event *ev = source_fake_at(pos++);
    assert(ev && ev->kind == SF_FD_SET);
    assert(ev->a == a && ev->b == b && ev->c == c && ev->d == d &&
           ev->e == e && ev->f == f && ev->g == g && ev->h == h &&
           ev->i == i);
}
static void expect_ioctl(int fd, int64_t req, int64_t which, int64_t count,
                         int64_t id, int64_t size)
{
    assert(pos < source_fake_count());
    const struct source_fake_event *ev = source_fake_at(pos++);
    assert(ev && ev->kind == SF_IOCTL);
    assert(ev->a == fd && ev->b == req && ev->c == which &&
           ev->d == count && ev->e == id && ev->f == size);
}
static void expect_drm_mute(int64_t fd, int64_t plane, int64_t on)
{
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_DRM_MUTE, fd, plane, 1, on, SKIP);
}
static void expect_dp_desc(int64_t dev, int64_t code, int64_t plane,
                           int64_t w2, int64_t tail)
{
    /* Skip fetch-until-stable repetitions (extra fetch + 50 ms
     * settle polls inside drm_connect) immediately before the
     * descriptor submit. */
    while (pos < source_fake_count() && source_fake_at(pos) &&
           (source_fake_at(pos)->kind == SF_DELAY ||
            source_fake_at(pos)->kind == SF_DRM_GET ||
            source_fake_at(pos)->kind == SF_FD_GET ||
            source_fake_at(pos)->kind == SF_INFO_GET ||
            source_fake_at(pos)->kind == SF_IOCTL))
        pos++;
    assert(pos < source_fake_count());
    const struct source_fake_event *ev = source_fake_at(pos++);
    if (!ev || ev->kind != SF_DP_DESC) {
        fprintf(stderr, "expect_dp_desc pos=%d kind=%d next:", pos - 1,
                ev ? ev->kind : -1);
        for (int k = 0; k < 6 && pos - 1 + k < source_fake_count(); k++)
            fprintf(stderr, " %d", source_fake_at(pos - 1 + k)->kind);
        fprintf(stderr, "\n");
        assert(0);
    }
    assert(ev->a == dev && ev->b == code && ev->c == plane &&
           ev->d == w2 && ev->g == tail);
}
/* The fetched desc passes through unforced: words 3/4 (timing
 * totals) and 7/8 stay at the fake fetch values (0). Forcing
 * 1920x1080 there corrupted the latch on the glass. */
static void expect_hdmi_geom(void)
{
    const struct source_fake_event *ev = source_fake_at(pos - 1);
    assert(ev && ev->kind == SF_DP_DESC);
    assert(ev->h == 0 && ev->i == 0);
    assert(ev->e == 0 && ev->f == 0);
}
static void reset(void)
{
    pos = 0;
    source_fake_reset();
}
static void log_message(void *p, int level, const char *fmt, ...)
{
    (void)p; (void)level;
    char msg[256];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    if (n <= 0 || strncmp(msg, "tuner.select:", 13))
        return; /* only capture effect traces, not ordinary module logs */
    if (select_log_n >= sizeof select_log)
        return;
    size_t len = (size_t)n < sizeof msg ? (size_t)n : sizeof msg - 1;
    if (len > sizeof select_log - select_log_n - 1)
        len = sizeof select_log - select_log_n - 1;
    memcpy(select_log + select_log_n, msg, len);
    select_log_n += len;
    select_log[select_log_n] = '\0';
}
static const char *config(void *p, const char *key, const char *def)
{
    (void)p;
    if (!strcmp(key, "source.enable")) return enabled ? "1" : "0";
    if (!strcmp(key, "source.auto_color_system")) return color_gate ? "1" : "0";
    if (!strcmp(key, "source.vin_status")) return vin_gate ? "1" : "0";
    if (!strcmp(key, "source.inactive_fallback")) return inactive_gate ? "1" : "0";
    if (!strcmp(key, "source.tuner_select_effects")) return effects_gate ? "1" : "0";
    if (!strcmp(key, "source.tuner_select_sink")) return sink_gate ? "1" : "0";
    if (!strcmp(key, "source.video_mute")) return vm_gate ? "1" : "0";
    if (!strcmp(key, "source.earphone")) return earphone_gate ? "1" : "0";
    if (!strcmp(key, "source.hotplug_pulse")) return "0";
    if (!strcmp(key, "source.hpd_poll")) return "0";
    if (!strcmp(key, "source.cleanup_delay_ms")) return "0";
    return def;
}
static int publish(void *p, const char *name, uint32_t version, const void *ifc)
{
    (void)p;
    if (!strcmp(name, OA_SVC_TUNER_SELECT)) {
        assert(version == 2);
        select_iface = ifc;
        return 0;
    }
    if (!strcmp(name, OA_SVC_VIDEO_MUTE)) {
        assert(version == 1);
        vm_iface = ifc;
        return 0;
    }
    assert(!strcmp(name, OA_SVC_SOURCE) && version == 5);
    iface = ifc;
    return 0;
}
static int unpublish(void *p, const char *name)
{
    (void)p;
    if (!strcmp(name, OA_SVC_TUNER_SELECT)) {
        select_iface = NULL;
        return 0;
    }
    if (!strcmp(name, OA_SVC_VIDEO_MUTE)) {
        vm_iface = NULL;
        return 0;
    }
    assert(!strcmp(name, OA_SVC_SOURCE));
    iface = NULL;
    return 0;
}
static void release(void *p, const char *name) { (void)p; (void)name; }
static void emit(void *p, const char *topic, const void *ev)
{
    (void)p;
    if (!strcmp(topic, OA_TOPIC_SOURCE) && ev) {
        const oa_source_event *e = ev;
        source_events++;
        source_event_type = e->type;
    }
    if (!strcmp(topic, OA_TOPIC_EARPHONE) && ev) {
        const oa_earphone_event *e = ev;
        earphone_events++;
        earphone_last_plugin = e->plugin ? 1 : 0;
    }
}
static const void *lookup(void *p, const char *name, uint32_t min_version)
{
    (void)p;
    if (min_version > 1) return NULL;
    if (!strcmp(name, OA_SVC_CHANNELS)) return &fake_channels;
    if (!strcmp(name, OA_SVC_TUNER)) return &fake_tuner;
    if (!strcmp(name, OA_SVC_SERVICE_LIST)) return &fake_services;
    if (!strcmp(name, OA_SVC_AUDIO)) return &fake_audio;
    if (!strcmp(name, OA_SVC_AUDIO_EFFECT)) return &fake_audio_effect;
    if (!strcmp(name, OA_SVC_CEC_AUDIO)) return &fake_cec_audio;
    if (!strcmp(name, OA_SVC_AUDIO_SOURCE)) return &fake_audio_source;
    if (!strcmp(name, OA_SVC_PLAT_PQ))
        return &fake_plat_pq;
    return NULL;
}
static const oa_host_api api = {
    .size = sizeof(oa_host_api), .abi = OA_ABI_VERSION,
    .log = log_message, .config_get = config, .publish = publish,
    .unpublish = unpublish, .lookup = lookup, .release = release,
    .emit = emit, .timer_add = fake_timer_add, .timer_del = fake_timer_del
};

static void *start(int on)
{
    enabled = on;
    void *ctx = NULL;
    assert(oa_module_entry()->init(&api, &ctx) == 0 && ctx);
    assert(oa_module_entry()->start(ctx) == 0 && iface);
    return ctx;
}
static void done(void *ctx)
{
    oa_module_entry()->stop(ctx);
    oa_module_entry()->destroy(ctx);
    assert(!iface);
    fake_timer_cb = NULL;
    fake_timer_ud = NULL;
}

int main(void)
{
    void *ctx = start(1);
    assert(iface->current_type() == -1 && iface->is_available() == 1);
    assert(source_fake_count() == 0); /* start must not open a VIN fd */
    /* The diagnostic reads the vendor tables but opens/switches nothing. */
    int drm_dev = -1, plane = -1;
    unsigned info[4] = { 0 }, fd[9] = { 0 };
    assert(iface->diag(&drm_dev, &plane, info, fd) == 0);
    assert(drm_dev == 7 && plane == 5);
    assert(info[0] == 0 && info[1] == 0x200 && info[2] == 0x11 &&
           info[3] == 0x22);
    assert(fd[0] == 1 && fd[8] == 9);
    assert(source_fake_count() == 4); /* DEV, PLANE, INFO_GET, FD_GET */
    source_fake_reset();

    /* Type 0: single VIN(0), VPLT 0x4c4 {1,0}, select id1, start, 4-word
     * V4L2Info (word2 preserved), 9-word FdCommon (fd word0), DRM and NDAL. */
    reset();
    assert(iface->select_type(0) == 0);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_OPEN, 0, 100, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x4c4, 0, 1, 0, SKIP);
    expect(SF_SELECT, 100, 1, SKIP, SKIP, SKIP);
    expect(SF_START, 100, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 0x200, 0x11, 0x22);
    expect(SF_INFO_SET, 0, 0, 100, 0x11, 0);
    expect(SF_FD_GET, SKIP, SKIP, SKIP, SKIP, SKIP);
    expect_fd(100, 2, 3, 4, 5, 6, 7, 8, 9);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 100, 0x11, 0);
    expect_ioctl(100, 0xc0185647, 0xa00000, 1, 0xa00968, 0x1a4);
    expect_dp_desc(7, 2, 0xa0, 0, 0x1234abcd);
    expect(SF_EXT, 0, 0, SKIP, SKIP, SKIP);
    assert(pos == source_fake_count());

    /* Type 17 (HDMI1): dual Open(3)+Open(2), VPLT {3,0}, fd1 select id3,
     * fd2 SelectInput 0 then SetStreamStart, V4L2Info(slot,slot,fd2,fd1,17),
     * FdCommon word3=fd2 word4=fd1. */
    reset();
    source_fake_set_hdmi_extra_b2(1);
    assert(iface->select_type(17) == 0);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP); /* DRM fd check */
    expect(SF_HDR_GET, 0, 14, SKIP, SKIP, SKIP); /* guard extra-info */
    /* DEV_SRC_ConfigFrontEndDevice for internal HDMI1=17 (port 3): clear
     * ratio/scramble, describe HDMI_HOTPLUG_4 (pin 277 active-low), extra
     * ctrl 8 = port byte, HPD high, RXCLK, 500 ms, HPD low. */
    expect(SF_HDMI_CLR, 3, SKIP, SKIP, SKIP, SKIP);
    expect(SF_GPIO_DESC, 207, SKIP, SKIP, SKIP, SKIP);
    expect(SF_HDMI_EXTRA, 8, 3, SKIP, SKIP, SKIP);
    expect(SF_GPIO_LEVEL, 277, 1, SKIP, SKIP, SKIP);
    expect(SF_HDMI_RXCLK, 3, 1, SKIP, SKIP, SKIP);
    expect(SF_DELAY, 500, SKIP, SKIP, SKIP, SKIP);
    expect(SF_GPIO_LEVEL, 277, 0, SKIP, SKIP, SKIP);
    expect_drm_mute(7, 0xa0, 1);
    /* Disconnect old type 0: DRM code 0xe + plane 0xa0, VPLT type25,
     * close the old fd, reset V4L2Info, FdCommon word0=-1. */
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 0x200, 0x11, 0x22);
    expect_ioctl(0x200, 0xc0185647, 0xa00000, 1, 0xa00968, 0x1a4);
    expect_dp_desc(7, 0x0e, 0xa0, 0, 0x1234abcd);
    expect(SF_VPLT, 0x4c4, 0, 255, 0, SKIP);
    expect(SF_SELECT, 100, 255, SKIP, SKIP, SKIP);
    expect(SF_CLOSE, 100, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_RESET, 0, SKIP, SKIP, SKIP, SKIP);
    expect_fd(-1, 2, 3, 4, 5, 6, 7, 8, 9);
    expect(SF_AUDIO, 0, 1, 1, SKIP, SKIP);
    expect(SF_OPEN, 3, 103, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x4c4, 0, 3, 0, SKIP);
    expect(SF_SELECT, 103, 3, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 0x200, 0x11, 0x22);
    expect(SF_FD_GET, SKIP, SKIP, SKIP, SKIP, SKIP);
    expect(SF_OPEN, 2, 102, SKIP, SKIP, SKIP);
    expect(SF_SELECT, 102, 0, SKIP, SKIP, SKIP);
    expect(SF_START, 102, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_SET, 0, 0, 102, 103, 17);
    expect_fd(1, 2, 3, 102, 103, 6, 7, 8, 9);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 102, 103, 17);
    expect_ioctl(102, 0xc0185647, 0xa00000, 1, 0xa00968, 0x1a4);
    expect_dp_desc(7, 7, 0xa0, 0, 0x1234abcd);
    expect_hdmi_geom();
    expect(SF_EXT, 0, 17, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 102, 103, 17);
    expect(SF_VPLT, 0x285, 0, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x287, 0, SKIP, SKIP, SKIP);
    expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_IPCSC, 3, SKIP, SKIP, SKIP, SKIP);
    expect(SF_HDR_GET, 0, 4, SKIP, SKIP, SKIP);
    expect(SF_HDR_SET, 2, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_IPCSC, 3, SKIP, SKIP, SKIP, SKIP);
    assert(pos == source_fake_count());
    /* Companion refusal must not drop the VIN route or fail the switch. */
    assert(audio_src_calls >= 1 && audio_src_type == 17 && audio_src_rc == -2);

    /* Same source: the frontend guard runs first (stock order),
     * then PLAT_VIU_ChangeInput's early return keeps the slot —
     * guard query only, no pulse (byte2=0) and no reconnect. */
    reset();
    assert(iface->select_type(17) == 0);
    {
        int saw_guard = 0, saw_clr = 0, saw_dp = 0;

        for (int i = 0; i < source_fake_count(); i++) {
            const struct source_fake_event *ev = source_fake_at(i);

            if (!ev) continue;
            if (ev->kind == SF_HDR_GET && ev->a == 0 && ev->b == 14)
                saw_guard++;
            if (ev->kind == SF_HDMI_CLR) saw_clr++;
            if (ev->kind == SF_DP_DESC) saw_dp++;
        }
        assert(saw_guard == 1 && saw_clr == 0 && saw_dp == 0);
    }
    /* Subsequent HDMI switch without extra-info byte2==1: the stock
     * ICE_VideoSelectSource guard skips DEV_SRC_ConfigFrontEndDevice
     * (no HPD pulse / clear / RXCLK), while the normal port/CSC path
     * runs. */
    reset();
    assert(iface->select_type(18) == 0);
    assert(audio_src_type == 18);
    int saw_guard = 0, saw_clr = 0, saw_delay = 0, csc_events = 0;
    for (int i = 0; i < source_fake_count(); i++) {
        const struct source_fake_event *ev = source_fake_at(i);
        if (!ev) continue;
        if (ev->kind == SF_HDR_GET && ev->a == 0 && ev->b == 14) saw_guard++;
        if (ev->kind == SF_HDMI_CLR) saw_clr++;
        if (ev->kind == SF_DELAY && ev->a == 500) saw_delay++;
        if (ev->kind == SF_PQ_IPCSC && ev->a == 0)
            csc_events++;
    }
    assert(saw_guard == 1 && saw_clr == 0 && saw_delay == 0);
    /* Connect-time CSC plus the HDR-apply SDR-fallback reapply. */
    assert(csc_events == 2);
    done(ctx);
    ctx = start(1);

    /* Type 19 (HDMI3): external video device 19 -> internal VIU
     * source type 15 (icevid_src_mapping), so dual Open(3)+Open(2)
     * with table A {1,0}, fd1 select 1, V4L2Info word3=15. */
    reset();
    source_fake_set_hdmi_extra_b2(1);
    assert(iface->select_type(19) == 0);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_HDR_GET, 0, 14, SKIP, SKIP, SKIP);
    expect(SF_HDMI_CLR, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_GPIO_DESC, 205, SKIP, SKIP, SKIP, SKIP);
    expect(SF_HDMI_EXTRA, 8, 1, SKIP, SKIP, SKIP);
    expect(SF_GPIO_LEVEL, 275, 1, SKIP, SKIP, SKIP);
    expect(SF_HDMI_RXCLK, 1, 1, SKIP, SKIP, SKIP);
    expect(SF_DELAY, 500, SKIP, SKIP, SKIP, SKIP);
    expect(SF_GPIO_LEVEL, 275, 0, SKIP, SKIP, SKIP);
    expect_drm_mute(7, 0xa0, 1);
    expect(SF_AUDIO, 0, 1, 1, SKIP, SKIP);
    expect(SF_OPEN, 3, 103, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x4c4, 0, 1, 0, SKIP);
    expect(SF_SELECT, 103, 1, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 0x200, 0x11, 0x22);
    expect(SF_FD_GET, SKIP, SKIP, SKIP, SKIP, SKIP);
    expect(SF_OPEN, 2, 102, SKIP, SKIP, SKIP);
    expect(SF_SELECT, 102, 0, SKIP, SKIP, SKIP);
    expect(SF_START, 102, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_SET, 0, 0, 102, 103, 15);
    expect_fd(1, 2, 3, 102, 103, 6, 7, 8, 9);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 102, 103, 15);
    expect_ioctl(102, 0xc0185647, 0xa00000, 1, 0xa00968, 0x1a4);
    expect_dp_desc(7, 7, 0xa0, 0, 0x1234abcd);
    expect_hdmi_geom();
    expect(SF_EXT, 0, 15, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 102, 103, 15);
    expect(SF_VPLT, 0x285, 0, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x287, 0, SKIP, SKIP, SKIP);
    expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_IPCSC, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_HDR_GET, 0, 4, SKIP, SKIP, SKIP);
    expect(SF_HDR_SET, 2, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_IPCSC, 1, SKIP, SKIP, SKIP, SKIP);
    assert(pos == source_fake_count());
    assert(audio_src_type == 19);
    done(ctx);
    ctx = start(1);

    /* Type 18 (HDMI2): external video device 18 -> internal VIU
     * type 14 (icevid_src_mapping), table A {0,0}, fd1 select 0
     * -> kernel source id 12 (the HDMI2 socket). The four HDMI
     * kernel ids must be pairwise distinct. */
    reset();
    source_fake_set_hdmi_extra_b2(1);
    assert(oa_source_viu_type(17) == 17);
    assert(oa_source_viu_type(18) == 14);
    assert(oa_source_viu_type(19) == 15);
    assert(oa_source_viu_type(22) == 16);
    assert(oa_source_viu_type(20) == 10);
    assert(oa_source_viu_type(16) == 19);
    assert(oa_source_viu_type(15) == 4);
    assert(oa_source_viu_type(0) == 0);
    assert(oa_source_kernel_id(17) == 15);
    assert(oa_source_kernel_id(18) == 12);
    assert(oa_source_kernel_id(19) == 13);
    assert(oa_source_kernel_id(22) == 14);
    assert(oa_source_kernel_id(17) != oa_source_kernel_id(18));
    assert(oa_source_kernel_id(18) != oa_source_kernel_id(19));
    assert(oa_source_kernel_id(17) != oa_source_kernel_id(19));
    assert(oa_ui_clock_presents(1, 0) == 0);
    assert(oa_ui_clock_presents(1, 1) == 1);
    assert(oa_ui_clock_presents(0, 0) == 1);
    assert(iface->select_type(18) == 0);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_HDR_GET, 0, 14, SKIP, SKIP, SKIP);
    expect(SF_HDMI_CLR, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_GPIO_DESC, 204, SKIP, SKIP, SKIP, SKIP); /* MHL absent */
    expect(SF_HDMI_EXTRA, 8, 0, SKIP, SKIP, SKIP);
    expect(SF_GPIO_LEVEL, 274, 1, SKIP, SKIP, SKIP);
    expect(SF_HDMI_RXCLK, 0, 1, SKIP, SKIP, SKIP);
    expect(SF_DELAY, 500, SKIP, SKIP, SKIP, SKIP);
    expect(SF_GPIO_LEVEL, 274, 0, SKIP, SKIP, SKIP);
    expect_drm_mute(7, 0xa0, 1);
    expect(SF_AUDIO, 0, 1, 1, SKIP, SKIP);
    expect(SF_OPEN, 3, 103, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x4c4, 0, 0, 0, SKIP);
    expect(SF_SELECT, 103, 0, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 0x200, 0x11, 0x22);
    expect(SF_FD_GET, SKIP, SKIP, SKIP, SKIP, SKIP);
    expect(SF_OPEN, 2, 102, SKIP, SKIP, SKIP);
    expect(SF_SELECT, 102, 0, SKIP, SKIP, SKIP);
    expect(SF_START, 102, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_SET, 0, 0, 102, 103, 14);
    expect_fd(1, 2, 3, 102, 103, 6, 7, 8, 9);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 102, 103, 14);
    expect_ioctl(102, 0xc0185647, 0xa00000, 1, 0xa00968, 0x1a4);
    expect_dp_desc(7, 7, 0xa0, 0, 0x1234abcd);
    expect_hdmi_geom();
    expect(SF_EXT, 0, 14, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 102, 103, 14);
    expect(SF_VPLT, 0x285, 0, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x287, 0, SKIP, SKIP, SKIP);
    expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_IPCSC, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_HDR_GET, 0, 4, SKIP, SKIP, SKIP);
    expect(SF_HDR_SET, 2, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PQ_IPCSC, 0, SKIP, SKIP, SKIP, SKIP);
    assert(pos == source_fake_count());
    assert(audio_src_type == 18);
    done(ctx);
    ctx = start(1);

    /* HDMI signal-loss cover (stock ICE_VideoHide/Show): hide on HDMI
     * switch, unmute only after two consecutive ready polls, re-hide on
     * signal loss, and show+stop polling when leaving HDMI. */
    {
        const uint32_t vready[OA_SOURCE_VIN_WORDS] = { 1, 1, 1, 0, 0 };
        const uint32_t vlost[OA_SOURCE_VIN_WORDS] = { 0, 1, 1, 0, 0xffffffffu };
        reset();
        source_fake_vin_set(vlost);
        source_fake_set_hdmi_extra_b2(1);
        assert(iface->select_type(17) == 0);
        assert(fake_timer_cb != NULL);
        int on1 = 0, off1 = 0;
        for (int i = 0; i < source_fake_count(); i++) {
            const struct source_fake_event *ev = source_fake_at(i);
            if (!ev || ev->kind != SF_DRM_MUTE) continue;
            assert(ev->a == 7 && ev->b == 0xa0 && ev->c == 1);
            if (ev->d == 1) on1++;
            if (ev->d == 0) off1++;
        }
        assert(on1 == 1 && off1 == 0);
        /* First ready poll is not enough; the second shows the video. */
        reset();
        source_fake_vin_set(vready);
        fake_timer_cb(fake_timer_ud);
        assert(source_fake_count() == 0);
        fake_timer_cb(fake_timer_ud);
        /* Show on the second ready tick, then CSC+HDR reapply.
         * Desc refetch is driven by the RX-ready edge (5df9af06),
         * not by lock-tick stability, so no INFO_GET/DP_DESC here. */
        expect_drm_mute(7, 0xa0, 0);
        expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
        expect(SF_PQ_IPCSC, 3, SKIP, SKIP, SKIP, SKIP); /* CSC reapplied on show */
        expect(SF_HDR_GET, 0, 4, SKIP, SKIP, SKIP);
        expect(SF_HDR_SET, 2, SKIP, SKIP, SKIP, SKIP);
        expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
        expect(SF_PQ_IPCSC, 3, SKIP, SKIP, SKIP, SKIP);
        assert(pos == source_fake_count());
        /* Signal loss hides again on the next poll. */
        reset();
        source_fake_vin_set(vlost);
        fake_timer_cb(fake_timer_ud);
        expect_drm_mute(7, 0xa0, 1);
        assert(pos == source_fake_count());
        /* Permanent no-lock must not stay muted forever: one HPD
         * re-handshake retry, then fail-open show. */
        reset();
        source_fake_vin_set(vlost);
        int showed = 0;
        for (int i = 0; i < 400 && !showed; i++) {
            fake_timer_cb(fake_timer_ud);
            for (int k = 0; k < source_fake_count(); k++) {
                const struct source_fake_event *ev = source_fake_at(k);
                if (ev && ev->kind == SF_DRM_MUTE && ev->d == 0)
                    showed = 1;
            }
        }
        int retries = 0, shows = 0;
        for (int k = 0; k < source_fake_count(); k++) {
            const struct source_fake_event *ev = source_fake_at(k);
            if (!ev) continue;
            if (ev->kind == SF_HDMI_CLR) retries++;
            if (ev->kind == SF_DRM_MUTE && ev->d == 0) shows++;
        }
        assert(showed && retries == 1 && shows == 1);
        /* Fail-open is latched: lost polls do not re-hide. Ready ticks
         * reapply CSC once and clear the latch, then loss hides again. */
        reset();
        source_fake_vin_set(vlost);
        fake_timer_cb(fake_timer_ud);
        assert(source_fake_count() == 0);
        reset();
        source_fake_vin_set(vready);
        fake_timer_cb(fake_timer_ud);
        fake_timer_cb(fake_timer_ud);
        expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
        expect(SF_PQ_IPCSC, 3, SKIP, SKIP, SKIP, SKIP);
        expect(SF_HDR_GET, 0, 4, SKIP, SKIP, SKIP);
        expect(SF_HDR_SET, 2, SKIP, SKIP, SKIP, SKIP);
        expect(SF_PQ_HDPC, 1, SKIP, SKIP, SKIP, SKIP);
        expect(SF_PQ_IPCSC, 3, SKIP, SKIP, SKIP, SKIP);
        assert(pos == source_fake_count());
        reset();
        source_fake_vin_set(vlost);
        fake_timer_cb(fake_timer_ud);
        expect_drm_mute(7, 0xa0, 1);
        assert(pos == source_fake_count());
        /* Leaving HDMI shows the plane and deletes the poll timer. */
        reset();
        assert(iface->select_type(0) == 0);
        int saw_show = 0;
        for (int i = 0; i < source_fake_count(); i++) {
            const struct source_fake_event *ev = source_fake_at(i);
            if (ev && ev->kind == SF_DRM_MUTE && ev->d == 0) saw_show++;
        }
        assert(saw_show == 1);
        assert(fake_timer_cb == NULL);
        done(ctx);
        source_fake_vin_set(vready);
    }
    ctx = start(1);

    /* Lock-before-fetch: with VIN ready, fetched timing words 2..8 pass
     * through unzeroed; with VIN never ready, the bounded wait times out
     * (39 delays) and the fetch falls back to zeroed timing. */
    {
        const uint32_t vready[OA_SOURCE_VIN_WORDS] = { 1, 1, 1, 0, 0 };
        const uint32_t vlost[OA_SOURCE_VIN_WORDS] = { 0, 1, 1, 0, 0xffffffffu };
        const uint32_t timing[7] = { 111, 4400, 2250, 7, 8, 9, 10 };
        int found, delays;
        reset();
        source_fake_vin_set(vready);
        source_fake_set_drm_timing(timing);
        assert(iface->select_type(17) == 0);
        found = 0;
        for (int i = 0; i < source_fake_count(); i++) {
            const struct source_fake_event *ev = source_fake_at(i);
            if (!ev || ev->kind != SF_DP_DESC) continue;
            assert(ev->d == 111 && ev->h == 4400 && ev->i == 2250);
            found++;
        }
        assert(found == 1);
        reset();
        assert(iface->select_type(0) == 0);
        reset();
        source_fake_vin_set(vlost);
        source_fake_set_drm_timing(timing);
        assert(iface->select_type(17) == 0);
        found = 0;
        delays = 0;
        for (int i = 0; i < source_fake_count(); i++) {
            const struct source_fake_event *ev = source_fake_at(i);
            if (!ev) continue;
            if (ev->kind == SF_DELAY) delays++;
            if (ev->kind != SF_DP_DESC || ev->b != 7) continue;
            assert(ev->d == 0 && ev->h == 0 && ev->i == 0);
            found++;
        }
        assert(found == 1 && delays == 119);
        source_fake_vin_set(vready);
        puts("  ok   lock-before-fetch: ready keeps fetched timing, timeout zeroes");
        done(ctx);
    }
    ctx = start(1);

    /* Type 16 (VGA/PC): external video device 16 -> internal VIU
     * type 19, single Open(4) video66, table A {66,0}, DRM code 5. */
    reset();
    assert(iface->select_type(16) == 0);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_AUDIO, 0, 1, 1, SKIP, SKIP);
    expect(SF_OPEN, 4, 104, SKIP, SKIP, SKIP);
    expect(SF_VPLT, 0x4c4, 0, 66, 0, SKIP);
    expect(SF_SELECT, 104, 66, SKIP, SKIP, SKIP);
    expect(SF_START, 104, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 0x200, 0x11, 0x22);
    expect(SF_INFO_SET, 0, 0, 104, 0x11, 19);
    expect(SF_FD_GET, SKIP, SKIP, SKIP, SKIP, SKIP);
    expect_fd(1, 2, 104, 4, 5, 6, 7, 8, 9);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 104, 0x11, 19);
    expect_ioctl(104, 0xc0185647, 0xa00000, 1, 0xa00968, 0x1a4);
    expect_dp_desc(7, 5, 0xa0, 0, 0x1234abcd);
    expect_hdmi_geom();
    expect(SF_EXT, 0, 19, SKIP, SKIP, SKIP);
    assert(pos == source_fake_count());
    assert(audio_src_type == 16);
    done(ctx);
    ctx = start(1);

    /* Type 1: SD connect + DRM + NDAL, no VIN slot open or audio select. */
    reset();
    assert(iface->select_type(1) == 0);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_SD, SKIP, SKIP, SKIP, SKIP, SKIP);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_PLANE_INFO, 5, SKIP, SKIP, SKIP, SKIP);
    expect(SF_INFO_GET, 0, 0, 0x200, 0x11, 0x22);
    expect(SF_DRM_GET, 0, SKIP, SKIP, SKIP, SKIP);
    expect_dp_desc(7, 0, 0xa0, 0, 0);
    expect(SF_EXT, 0, 1, SKIP, SKIP, SKIP);
    assert(pos == source_fake_count());
    done(ctx);
    ctx = start(1);

    /* Type 2 (WiDi, viu 2) skips the slot/DRM connect and does not
     * open the video-extension device either: oa-miracast's
     * oa-introplay fb0 path owns presentation (60967163). */
    reset();
    assert(iface->select_type(2) == 0);
    assert(source_fake_count() == 0);
    done(ctx);
    ctx = start(1);

    /* Unsupported slot types fail after the audio select and never open. */
    reset();
    assert(iface->select_type(6) == -1);
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    expect(SF_AUDIO, 0, 1, 1, SKIP, SKIP);
    assert(pos == source_fake_count());
    assert(iface->select_type(99) == -1);
    assert(source_fake_count() == 2);

    /* Disabled module: no HAL traffic at all. */
    done(ctx);
    reset();
    ctx = start(0);
    assert(iface->select_type(0) == -2);
    assert(source_fake_count() == 0);
    done(ctx);

    /* Uninitialized DRM (takeover profile): fail fast before any VIN/VPLT. */
    source_fake_set_drm_dev(-1);
    reset();
    ctx = start(1);
    assert(iface->select_type(17) == -1);
    assert(source_fake_count() == 1); /* the read-only DRM id check only */
    expect(SF_DRM_DEV, 0, SKIP, SKIP, SKIP, SKIP);
    source_fake_set_drm_dev(7);

    /* dev_src_init's plat_vin_slot_set_auto_color_system(2): open VIN(0),
     * set {0x00ff40ff, 0}, close. Explicit gate; the default start above
     * still opens nothing. */
    done(ctx);
    reset();
    color_gate = 1;
    ctx = start(1);
    expect(SF_OPEN, 0, 100, SKIP, SKIP, SKIP);
    expect(SF_COLOR, 100, 0x00ff40ff, 0, SKIP, SKIP);
    expect(SF_CLOSE, 100, SKIP, SKIP, SKIP, SKIP);
    assert(pos == source_fake_count());
    done(ctx);
    color_gate = 0;

    /* v2 source.video_status: source.vin_status gates the read-only HDMI RX
     * query. The fake returns the live ready/suspend word sets. */
    reset();
    vin_gate = 1;
    const uint32_t ready[OA_SOURCE_VIN_WORDS] = { 1, 1, 1, 0, 0 };
    const uint32_t sleep0[OA_SOURCE_VIN_WORDS] = { 0, 1, 1, 0, 0xffffffffu };
    const uint32_t sleep5[OA_SOURCE_VIN_WORDS] = { 5, 0, 0, 0, 0xffffffffu };
    source_fake_vin_set(ready);
    ctx = start(1);
    assert(source_fake_vin_opens() == 0 && source_fake_vin_reads() == 0);
    assert(iface->video_status() == 1);
    assert(source_fake_vin_opens() == 1 && source_fake_vin_reads() == 1);
    source_fake_vin_set(sleep0);
    assert(iface->video_status() == 0);
    source_fake_vin_set(sleep5);
    assert(iface->video_status() == 0);
    source_fake_vin_set(ready);
    assert(iface->video_status() == 1);
    assert(source_fake_vin_reads() == 4);
    done(ctx);
    assert(source_fake_vin_closes() == 1);
    vin_gate = 0;

    reset();
    source_fake_vin_set(ready);
    ctx = start(1);
    assert(iface->video_status() == -1);
    assert(source_fake_vin_opens() == 0);
    done(ctx);

    /* v3 inactive_source: CEC 0x9D worker selects DTV then the active-list
     * position's service handle. source.inactive_fallback gates it. */
    source_fake_set_drm_dev(7);
    channel_entries[0].handle = 100;
    channel_entries[1].handle = 200;
    channel_entries[2].handle = 300;
    channel_snapshot.count = 3;
    tuner_selected = 0;
    tuner_select_calls = 0;
    reset();
    source_events = 0;
    source_event_type = 0xff;
    inactive_gate = 1;
    ctx = start(1);
    assert(iface->inactive_source(-1) == -EINVAL);
    assert(iface->inactive_source(1) == 0);
    assert(tuner_selected == 200 && tuner_select_calls == 1);
    assert(iface->current_type() == 0);
    assert(source_events == 1 && source_event_type == 0);
    done(ctx);

    /* No runtime channel list: the stored service.list rows are the fallback. */
    reset();
    channel_snapshot.count = 0;
    service_list.count = 3;
    tuner_selected = 0;
    tuner_select_calls = 0;
    ctx = start(1);
    assert(iface->inactive_source(1) == 0);
    assert(tuner_selected == 200 && tuner_select_calls == 1);
    done(ctx);

    /* Neither source has a row: reject without guessing a service. */
    reset();
    service_list.count = 0;
    ctx = start(1);
    assert(iface->inactive_source(0) == -ENODEV);
    done(ctx);
    channel_snapshot.count = 3;
    service_list.count = 3;

    inactive_gate = 0;
    ctx = start(1);
    assert(iface->inactive_source(1) == -2);
    done(ctx);

    /* Gated pure EASI effect backend: the fake-service host exercises the
     * wired tuner.select service, its ordered effect log and the state
     * snapshot, with no device/HAL/UI I/O. */
    inactive_gate = 1;
    effects_gate = 1;
    select_log_n = 0;
    select_log[0] = '\0';
    ctx = start(1);
    assert(select_iface != NULL);

    oa_tuner_select_inputs sin;
    memset(&sin, 0, sizeof sin);
    sin.service_count = 10;
    sin.handle_valid = 1;
    sin.handle = 100;
    sin.select_result = 0;
    sin.display = 1;
    sin.post_select = 1;
    sin.decoder_available = 0;
    sin.authorized = 1;
    sin.current_service = 3;
    oa_tuner_select_result sout;
    assert(select_iface->display(&sin, &sout) == 0);
    assert(sout.ran && sout.pre_mute_applied && sout.unmute_applied &&
           sout.show_applied && sout.show_mode == 0);
    oa_easi_effects_state st;
    assert(select_iface->state(&st) == 0);
    assert(st.muted == 0 && st.scart_muted == 0 && st.decoder == 0 &&
           st.video_hidden == 0 && st.effects > 0);
    assert(strstr(select_log, "mute_on(1)") != NULL);
    assert(strstr(select_log, "decoder(0)") != NULL);
    assert(strstr(select_log, "show_video(0)") != NULL);

    /* Rejected select emits nothing and leaves the backend unchanged. */
    select_log_n = 0;
    select_log[0] = '\0';
    sin.service_count = 0;
    assert(select_iface->display(&sin, &sout) == 0);
    assert(!sout.ran && select_log_n == 0);
    oa_easi_effects_state st2;
    assert(select_iface->state(&st2) == 0 && st2.effects == st.effects);
    done(ctx);
    assert(select_iface == NULL);

    /* Disabled gate publishes no service and no effect log. */
    effects_gate = 0;
    select_log_n = 0;
    select_log[0] = '\0';
    ctx = start(1);
    assert(select_iface == NULL && select_log_n == 0);
    done(ctx);

    /* Real consumer: EASI mute effects drive the HAL-backed audio service;
     * effects without a replacement backend are counted unsupported, not
     * silently claimed as applied. */
    effects_gate = 1;
    sink_gate = 1;
    audio_mute_calls = 0;
    select_log_n = 0;
    select_log[0] = '\0';
    ctx = start(1);
    assert(select_iface != NULL);
    oa_tuner_select_inputs cin;
    memset(&cin, 0, sizeof cin);
    cin.service_count = 10;
    cin.handle_valid = 1;
    cin.handle = 100;
    cin.select_result = 0;
    cin.display = 1;
    cin.post_select = 1;
    cin.decoder_available = 0;
    cin.authorized = 1;
    cin.current_service = 3;
    oa_tuner_select_result cout;
    assert(select_iface->display(&cin, &cout) == 0);
    assert(cout.ran && cout.unmute_applied && cout.show_applied);
    oa_easi_sink_state ss;
    assert(select_iface->sink_status(&ss) == 0);
    assert(ss.queued >= 2);       /* mute_on + mute_off enqueued off-loop */
    assert(ss.unsupported > 0);   /* decoder/hide/scart/SPDIF/teletext etc. */
    assert(ss.failed == 0 && ss.no_backend == 0);
    for (int i = 0; i < 5000 && ss.completed < 2; i++) {
        const struct timespec pause = { .tv_nsec = 1000000 };
        (void)nanosleep(&pause, NULL);
        assert(select_iface->sink_status(&ss) == 0);
    }
    assert(ss.completed >= 2 && ss.completion_failed == 0);
    assert(audio_mute_calls == 2 && audio_last_mute == 0);
    assert(strstr(select_log, "sink=4") != NULL); /* OA_EASI_QUEUED */
    done(ctx);

    /* With the sink gate off, status is -2 and no audio call is made. */
    sink_gate = 0;
    audio_mute_calls = 0;
    ctx = start(1);
    assert(select_iface != NULL);
    assert(select_iface->sink_status(&ss) == -2);
    assert(select_iface->display(&cin, &cout) == 0);
    assert(audio_mute_calls == 0);
    done(ctx);

    /* Real video hide/show backend: the EASI HIDE/SHOW effects drive the
     * recovered plat_drm_set_mute chain through the fake libNDAL3 io, and the
     * video.mute service reports the last accepted transaction. */
    effects_gate = 1;
    sink_gate = 1;
    vm_gate = 1;
    ctx = start(1);
    assert(vm_iface != NULL);
    oa_video_mute_state vmst;
    assert(vm_iface->state(&vmst) == 0 && vmst.hidden == -1);
    assert(vm_iface->set_hidden(1) == 0);
    assert(vm_iface->state(&vmst) == 0 && vmst.hidden == 1 &&
           vmst.last_on == 1 && vmst.last_fd == 17 && vmst.last_plane == 42);
    assert(strstr(source_fake_log_text(), "vm mute fd=17 plane=42 en=1 on=1") != NULL);
    assert(vm_iface->set_hidden(0) == 0);
    assert(vm_iface->state(&vmst) == 0 && vmst.hidden == 0 && vmst.calls == 2);

    /* With the sink enabled, a display-select queues hide/show and mute on the
     * worker: nothing is applied inline, and sink_status() collects results. */
    reset();
    audio_mute_calls = 0;
    assert(select_iface != NULL);
    assert(select_iface->display(&cin, &cout) == 0);
    assert(cout.pre_mute_applied && cout.show_applied);
    oa_easi_sink_state ss2;
    assert(select_iface->sink_status(&ss2) == 0);
    assert(ss2.queued >= 4); /* mute_on/off + hide/show enqueued */
    assert(ss2.unsupported > 0); /* scart/SPDIF/decoder/teletext/subtitles */
    /* Wait for the worker to complete the queued HAL calls; sink_status() is
     * the loop-side collection point. */
    for (int i = 0; i < 5000 && ss2.completed < 4; i++) {
        const struct timespec pause = { .tv_nsec = 1000000 };
        (void)nanosleep(&pause, NULL);
        assert(select_iface->sink_status(&ss2) == 0);
    }
    assert(ss2.completed >= 4 && ss2.completion_failed == 0);
    assert(audio_mute_calls == 2);
    assert(strstr(source_fake_log_text(), "vm dev idx=0") != NULL);
    assert(strstr(source_fake_log_text(), "vm path=0") != NULL);
    done(ctx);
    assert(vm_iface == NULL);

    /* Video-mute gate off: no service, hide/show fall back to unsupported. */
    vm_gate = 0;
    ctx = start(1);
    assert(vm_iface == NULL);
    assert(select_iface != NULL);
    assert(select_iface->sink_status(&ss2) == 0);
    assert(select_iface->display(&cin, &cout) == 0);
    assert(select_iface->sink_status(&ss2) == 0);
    assert(ss2.unsupported >= 2); /* hide/show now unsupported */
    done(ctx);

    /* CEC System Audio Mode is decided on the loop: mute effects are refused
     * without any off-loop HAL call. */
    effects_gate = 1; sink_gate = 1; vm_gate = 1; cec_block = 1;
    audio_mute_calls = 0;
    ctx = start(1);
    assert(select_iface != NULL);
    assert(select_iface->display(&cin, &cout) == 0);
    assert(select_iface->sink_status(&ss2) == 0);
    assert(audio_mute_calls == 0);
    assert(ss2.unsupported >= 2); /* mute_on/mute_off refused by CEC policy */
    done(ctx);
    cec_block = 0;

    /* Gated GPIO 117 earphone detector: the worker records events, the loop
     * timer emits them. No event-17 audio routing is invented. */
    effects_gate = 0; sink_gate = 0; vm_gate = 0; earphone_gate = 1;
    earphone_events = 0; earphone_last_plugin = -1;
    source_fake_set_earphone_level(1); /* active level = plugin */
    ctx = start(1);
    assert(fake_timer_cb != NULL);
    for (int i = 0; i < 4; i++) {
        const struct timespec pause = { .tv_nsec = 100000000L };
        (void)nanosleep(&pause, NULL);
    }
    assert(earphone_events == 0); /* queued on the worker, not emitted there */
    fake_timer_cb(fake_timer_ud);
    assert(earphone_events == 1 && earphone_last_plugin == 1);
    source_fake_set_earphone_level(0); /* normal level = plugout */
    for (int i = 0; i < 4; i++) {
        const struct timespec pause = { .tv_nsec = 100000000L };
        (void)nanosleep(&pause, NULL);
    }
    fake_timer_cb(fake_timer_ud);
    assert(earphone_events == 2 && earphone_last_plugin == 0);
    done(ctx);

    earphone_gate = 0;
    ctx = start(1);
    assert(fake_timer_cb == NULL);
    done(ctx);

    /* Resume re-lock: suspend records the live slot; resume drops
     * it, forces the frontend rehandshake (stock bIsSTRON semantics)
     * and re-runs the full connect path for the same type instead
     * of the same-source early return. */
    {
        reset();
        source_fake_set_hdmi_extra_b2(0); /* guard alone would skip frontend */
        ctx = start(1);
        assert(iface->select_type(17) == 0);
        source_fake_reset();
        assert(oa_module_entry()->suspend(ctx) == 0);
        source_fake_reset();
        assert(oa_module_entry()->resume(ctx) == 0);
        int saw_frontend = 0, saw_select = 0;
        for (int i = 0; i < source_fake_count(); i++) {
            const struct source_fake_event *e = source_fake_at(i);
            if (e && e->kind == SF_HDMI_CLR && e->a == 3)
                saw_frontend = 1;
            if (e && e->kind == SF_SELECT)
                saw_select = 1;
        }
        assert(saw_frontend && saw_select);
        assert(iface->current_type() == 17);
        done(ctx);
    }

    puts("ok source path: type gates, VIN opens/VPLT, V4L2Info/FdCommon, "
         "DRM/NDAL, audio, gated HDMI RX status, inactive-source order, "
         "gated tuner.select effects, real EASI consumer, DRM video mute and "
         "gated earphone detector, resume re-lock");
    return 0;
}
