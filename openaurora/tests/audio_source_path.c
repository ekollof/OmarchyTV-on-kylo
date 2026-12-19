/* Call-order/argument test for the recovered ICE_AudioStart external branch.
 * Fake HAL only; no TV, no vendor library. */
#include <assert.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "audio_source_fake.h"
#include "openaurora/audio_curve.h"
#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"

extern const oa_module *oa_module_entry(void);
static const oa_audio_source_iface *iface;
static int enabled;
static int unmute;
static const char *aq_path;
static const char *pp_path;
static const char *so_val = "1";
static void (*earphone_cb)(const void *ev, void *ud);
static void *earphone_ud;
static int pos;

static void log_message(void *p, int level, const char *fmt, ...)
{
    (void)p; (void)level; (void)fmt;
}
static const char *config(void *p, const char *key, const char *def)
{
    (void)p;
    if (!strcmp(key, "audio.source_enable"))
        return enabled ? "1" : "0";
    if (!strcmp(key, "audio.source.unmute"))
        return unmute ? "1" : "0";
    if (!strcmp(key, "audio.source.aq"))
        return aq_path;
    if (!strcmp(key, "audio.source.pp_blob"))
        return pp_path;
    if (!strcmp(key, "audio.source.sound_output"))
        return so_val;
    return def;
}
static int publish(void *p, const char *name, uint32_t version, const void *ifc)
{
    (void)p;
    assert(!strcmp(name, OA_SVC_AUDIO_SOURCE) && version == 3);
    iface = ifc;
    return 0;
}
static int unpublish(void *p, const char *name)
{
    (void)p; (void)name;
    assert(!strcmp(name, OA_SVC_AUDIO_SOURCE));
    iface = NULL;
    return 0;
}
static void release(void *p, const char *name) { (void)p; (void)name; }
static uint32_t fake_subscribe(void *p, const char *topic,
                               void (*cb)(const void *ev, void *ud), void *ud)
{
    (void)p;
    assert(!strcmp(topic, OA_TOPIC_EARPHONE));
    earphone_cb = cb;
    earphone_ud = ud;
    return 7;
}
static void fake_unsubscribe(void *p, uint32_t id)
{
    (void)p;
    assert(id == 7);
    earphone_cb = NULL;
    earphone_ud = NULL;
}
static void emit_earphone(int plugin)
{
    oa_earphone_event ev = { (uint8_t)plugin };
    assert(earphone_cb);
    earphone_cb(&ev, earphone_ud);
}
static int amp_mute_calls, amp_mute_last, amp_hp_calls, amp_hp_last;
static int fake_amp_set_mute(int on)
{
    amp_mute_calls++;
    amp_mute_last = on;
    return 0;
}
static int fake_amp_hp_mute(int on)
{
    amp_hp_calls++;
    amp_hp_last = on;
    return 0;
}
static const oa_audio_amp_iface g_fake_amp = {
    .set_mute = fake_amp_set_mute,
    .hp_mute = fake_amp_hp_mute,
};
static int set_calls, set_last_val;
static const char *set_last_col;
static int fake_set_int(const char *col, int v)
{
    set_calls++;
    set_last_col = col;
    set_last_val = v;
    return 0;
}
static int fake_get_int(const char *col, int *out)
{
    /* Column-aware: the DB-wins sound-output init must not read a
     * value persisted for another column (e.g. lineout) as its own. */
    if (!col || !set_last_col || strcmp(col, set_last_col))
        return -1;
    *out = set_last_val;
    return 0;
}
static int fake_is_writable(void)
{
    return 1;
}
static const oa_settings_iface g_fake_settings = {
    .get_int = fake_get_int,
    .set_int = fake_set_int,
    .is_writable = fake_is_writable,
};
static const void *fake_lookup(void *p, const char *name, uint32_t min_version)
{
    (void)p;
    if (!strcmp(name, OA_SVC_AUDIO_AMP) && min_version <= 3)
        return &g_fake_amp;
    if (!strcmp(name, OA_SVC_SETTINGS) && min_version <= 1)
        return &g_fake_settings;
    return NULL;
}
static const oa_host_api api = {
    .size = sizeof(oa_host_api), .abi = OA_ABI_VERSION,
    .log = log_message, .config_get = config, .publish = publish,
    .unpublish = unpublish, .release = release,
    .subscribe = fake_subscribe, .unsubscribe = fake_unsubscribe,
    .lookup = fake_lookup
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
}

static void reset(void)
{
    pos = 0;
    amp_mute_calls = amp_hp_calls = 0;
    amp_mute_last = amp_hp_last = -1;
    set_calls = 0;
    set_last_val = -1;
    set_last_col = NULL;
    audio_fake_reset();
}
static void expect(int kind, int a, int b, int c, const char *name)
{
    assert(pos < audio_fake_count());
    const struct audio_fake_event *ev = audio_fake_at(pos++);
    if (ev->kind != kind || ev->a != a || ev->b != b || ev->c != c ||
        (name && strcmp(ev->name ? ev->name : "", name))) {
        fprintf(stderr, "pos %d: kind %d a %d b %d c %d name %s\n", pos - 1,
                ev->kind, ev->a, ev->b, ev->c, ev->name ? ev->name : "(null)");
        assert(0);
    }
}
static void expect_at(int index, int kind, int a, int b, int c, const char *name)
{
    assert(index >= 0 && index < audio_fake_count());
    const struct audio_fake_event *ev = audio_fake_at(index);
    if (ev->kind != kind || ev->a != a || ev->b != b || ev->c != c ||
        (name && strcmp(ev->name ? ev->name : "", name))) {
        fprintf(stderr, "at %d: kind %d a %d b %d c %d name %s\n", index,
                ev->kind, ev->a, ev->b, ev->c, ev->name ? ev->name : "(null)");
        assert(0);
    }
}
static void expect_ctrl(int op, int w0, int w1, int w2, int w3)
{
    assert(pos < audio_fake_count());
    const struct audio_fake_event *ev = audio_fake_at(pos++);
    if (ev->kind != AF_CTRL || ev->a != op || ev->b != w0 || ev->c != w1 ||
        ev->d != w2 || ev->e != w3) {
        fprintf(stderr, "pos %d ctrl: op %d %d,%d,%d,%d want %d %d,%d,%d,%d\n",
                pos - 1, ev->a, ev->b, ev->c, ev->d, ev->e, op, w0, w1, w2, w3);
        assert(0);
    }
}

static void expect_send(const char *name, int src, int port)
{
    assert(pos < audio_fake_count());
    const struct audio_fake_event *ev = audio_fake_at(pos++);
    if (ev->kind != AF_SEND || ev->a != src || ev->b != port ||
        !ev->name || strcmp(ev->name, name)) {
        fprintf(stderr, "pos %d send: kind %d %d,%d name %s want %s %d,%d\n",
                pos - 1, ev->kind, ev->a, ev->b,
                ev->name ? ev->name : "(null)", name, src, port);
        assert(0);
    }
}

static void expect_dual(int op)
{
    assert(pos < audio_fake_count());
    const struct audio_fake_event *ev = audio_fake_at(pos++);
    if (ev->kind != AF_DUAL || ev->a != op) {
        fprintf(stderr, "pos %d dual: kind %d op %d want %d\n", pos - 1,
                ev->kind, ev->a, op);
        assert(0);
    }
}

static void expect_ctrl_op_count(int op, int w0, int w2, int w3)
{
    assert(pos < audio_fake_count());
    const struct audio_fake_event *ev = audio_fake_at(pos++);
    if (ev->kind != AF_CTRL || ev->a != op || ev->b != w0 ||
        ev->d != w2 || ev->e != w3) {
        fprintf(stderr, "pos %d ctrl*: op %d %d,%d,%d,%d want %d %d,*,%d,%d\n",
                pos - 1, ev->a, ev->b, ev->c, ev->d, ev->e, op, w0, w2, w3);
        assert(0);
    }
}

static void expect_send_len(const char *name, int len)
{
    assert(pos < audio_fake_count());
    const struct audio_fake_event *ev = audio_fake_at(pos++);
    if (ev->kind != AF_SEND || ev->b != len || !ev->name ||
        strcmp(ev->name, name)) {
        fprintf(stderr, "pos %d send-len: kind %d b %d name %s want %s %d\n",
                pos - 1, ev->kind, ev->b, ev->name ? ev->name : "(null)",
                name, len);
        assert(0);
    }
}

/* soft_mute(1,1) on the stock speaker table: 0..3, types 0..3. */
static void expect_soft_mute(void)
{
    expect(AF_KITEM, 0x43, 1, 0, NULL);
    expect(AF_SET, 0x46, 1, 0, NULL);
    expect(AF_SET, 0x4e, 1, 0, NULL);
    expect(AF_SET, 0x4b, 1, 0, NULL);
}

/* PLAT_VAUD_SwitchHP(3) on the stock map (DAT_0176da40=0 != da00=1). */
static void expect_hp_mode3(void)
{
    expect_ctrl(0x2b, 1, 0, 0, 0);
    expect_ctrl(0x15, 0, 0, 0, 0);
    for (int i = 0; i < 9; i++)
        expect_ctrl(0x2c, i, 4, 0x0f, 0x01);
    for (int i = 0; i < 9; i++)
        expect_ctrl(0x2d, i, 4, 0x34, 0x00);
}

/* PLAT_VAUD_SwitchHP modes 3/4 with explicit gains (mode 4: 08/00/3b/00). */
static void expect_hp_sw34(int g0, int g1, int g2, int g3)
{
    expect_ctrl(0x2b, 1, 0, 0, 0);
    expect_ctrl(0x15, 0, 0, 0, 0);
    for (int i = 0; i < 9; i++)
        expect_ctrl(0x2c, i, 4, g0, g1);
    for (int i = 0; i < 9; i++)
        expect_ctrl(0x2d, i, 4, g2, g3);
}

/* PLAT_VAUD_SwitchHP table branch (modes 1/2 on the stock unequal map). */
static void expect_hp_table(int g0, int g1, int g2, int g3)
{
    for (int i = 0; i < 9; i++)
        expect_ctrl(0x2c, i, 4, g0, g1);
    for (int i = 0; i < 9; i++)
        expect_ctrl(0x2d, i, 4, g2, g3);
    expect_ctrl(0x2b, 1, 0, 0, 0);
    expect_ctrl(0x2b, 0, 0, 0, 0);
}

static void expect_tail(void)
{
    expect(AF_KITEM, 0x52, 0, 0, NULL);
    expect_hp_mode3();
}

int main(void)
{
    aq_path = "/tmp/oa-audio-source-aq.bin";
    FILE *af = fopen(aq_path, "wb");
    assert(af);
    uint8_t zbuf[OA_AUDIO_AQ_SIZE] = { 0 };
    assert(fwrite(zbuf, 1, sizeof zbuf, af) == sizeof zbuf);
    fclose(af);
    pp_path = "/tmp/oa-audio-source-pp.bin";
    af = fopen(pp_path, "wb");
    assert(af);
    uint8_t ppbuf[0x18a0] = { 0 };
    assert(fwrite(ppbuf, 1, sizeof ppbuf, af) == sizeof ppbuf);
    fclose(af);

    /* Disabled gate: no HAL traffic at all. */
    reset();
    void *ctx = start(0);
    assert(iface->select_source(37) == -2);
    assert(audio_fake_count() == 0);
    assert(iface->select_video_type(17) == -2);
    assert(audio_fake_count() == 0);
    assert(iface->current_source() == -1 && iface->is_available() == 1);
    done(ctx);

    /* HDMI-class source 37 -> table 0x801. */
    reset();
    ctx = start(1);
    assert(iface->select_source(37) == 0);
    expect_ctrl(0x11, 1, 0, 0, 0);
    expect_ctrl(0x40, 0, 0, 0, 0);
    expect_ctrl(0x1e, 1, 0, 0, 0);
    expect_ctrl(0x37, 0, 0, 0, 0);
    expect_ctrl(0x1e, 0, 0, 0, 0);
    expect_dual(0x4a);
    expect_ctrl_op_count(0x2e, 0, 101, 0);
    expect_ctrl(0x3e, 0, 0, 0, 0);
    expect_send_len("AQuality", 0x18a0);
    expect_ctrl(0x3c, 0, -1, 0x8000, 0);
    expect_ctrl(0x3d, 0, -1, -1, 0);
    expect_send("MuxInput", 0x801, 0);
    expect_soft_mute();
    expect_ctrl(0x2a, 0xfff, 1, 0, 0);
    expect_ctrl(0x2a, 0x802, 0, 0, 0);
    expect(AF_SELECT, 0, 1, 0, "adc on");
    expect(AF_SELECT, 2, 0, 0, "decoder0");
    expect(AF_SELECT, 3, 1, 0, "hdmirx audio on");
    expect(AF_SELECT, 0x32, 1, 0, "dec0 open");
    expect(AF_SELECT, 0x32, 2, 0, "dec0 start");
    expect(AF_SELECT, 5, 0x801, 0, "HDMI ES");
    expect_tail();
    assert(pos == audio_fake_count());
    assert(iface->current_source() == 37);

    /* Same source again: AIN is cached, but the start sequence still runs. */
    reset();
    assert(iface->select_source(37) == 0);
    expect_soft_mute();
    expect_tail();
    assert(pos == audio_fake_count());

    /* ATV source 8 -> table 0x101: no PIP/ADEC, EasySelect(1) and path 5. */
    reset();
    assert(iface->select_source(8) == 0);
    expect_send("MuxInput", 0x101, 8);
    expect_soft_mute();
    expect(AF_SELECT, 1, 1, 0, "atv on");
    expect(AF_SELECT, 5, 0x101, 0, "ATV");
    expect_tail();
    assert(pos == audio_fake_count());
    assert(iface->current_source() == 8);

    /* Source 10 is the vendor's "skip AIN connect" special case. */
    reset();
    assert(iface->select_source(10) == 0);
    expect_send("MuxInput", 0x201, 0);
    expect_soft_mute();
    expect_tail();
    assert(pos == audio_fake_count());

    /* Bronlijst video type 17 -> HDMI1 audio device 0x25 -> table 0x801. */
    reset();
    assert(iface->select_video_type(17) == 0);
    expect_send("MuxInput", 0x801, 0);
    expect_soft_mute();
    expect_ctrl(0x2a, 0xfff, 1, 0, 0);
    expect_ctrl(0x2a, 0x802, 0, 0, 0);
    expect(AF_SELECT, 0, 1, 0, "adc on");
    expect(AF_SELECT, 2, 0, 0, "decoder0");
    expect(AF_SELECT, 3, 1, 0, "hdmirx audio on");
    expect(AF_SELECT, 0x32, 1, 0, "dec0 open");
    expect(AF_SELECT, 0x32, 2, 0, "dec0 start");
    expect(AF_SELECT, 5, 0x801, 0, "HDMI ES");
    expect_tail();
    assert(pos == audio_fake_count());
    assert(iface->current_source() == 37);

    /* Video type 15 -> CVBS audio 0x23 -> table 0x301 -> AV. */
    reset();
    assert(iface->select_video_type(15) == 0);
    expect_send("MuxInput", 0x301, 1);
    expect_soft_mute();
    expect(AF_SELECT, 5, 0x301, 0, "AV");
    expect(AF_DELAY, 200, 0, 0, NULL); /* CVBS is an ADC source (0x23) */
    expect_tail();
    assert(pos == audio_fake_count());
    assert(iface->current_source() == 0x23);

    /* TV and unknown video types have no external interface. */
    reset();
    assert(iface->select_video_type(0) == -1);
    assert(iface->select_video_type(99) == -1);
    assert(audio_fake_count() == 0);

    /* Opt-in speaker release mirroring _ice_AudioSwitchPath2MM. */
    done(ctx);
    unmute = 1;
    reset();
    ctx = start(1);
    assert(iface->select_video_type(17) == 0);
    int n = audio_fake_count();
    assert(n >= 4);
    expect_at(n - 4, AF_KITEM, 0x43, 0, 0, NULL);
    expect_at(n - 3, AF_SET, 0x46, 0, 0, NULL);
    expect_at(n - 2, AF_SET, 0x4e, 0, 0, NULL);
    expect_at(n - 1, AF_SET, 0x4b, 0, 0, NULL);
    assert(iface->current_source() == 37);
    done(ctx);
    unmute = 0;
    ctx = start(1);

    /* Out-of-range device source. */
    reset();
    assert(iface->select_source(56) == -1);
    assert(audio_fake_count() == 0);
    assert(iface->select_source(-1) == -1);
    assert(audio_fake_count() == 0);
    done(ctx);

    /* Event-17 consumer (handler 0x7ddd44): SwitchHP mode selection +
     * grounded speaker steps. sound_output 1: plugout -> mode 3 then
     * SetSpeakerMute(pair1,0); plugin -> mode 3 then HWMute(pair0,0). */
    ctx = start(1);
    reset();
    emit_earphone(0);
    expect_hp_mode3();
    expect(AF_SET, 0x46, 0, 0, NULL);
    expect(AF_KITEM, 0x43, 0, 0, NULL);
    assert(audio_fake_count() == pos);
    assert(amp_mute_calls == 1 && amp_mute_last == 0);
    reset();
    emit_earphone(1);
    expect_hp_mode3();
    expect_ctrl(0x16, 0, 50, 0, 0);
    expect(AF_KITEM, 0x43, 0, 0, NULL);
    expect_ctrl(0x35, 0, 0, 0, 0);
    assert(audio_fake_count() == pos);
    assert(amp_hp_calls == 0 && amp_mute_calls == 0);
    done(ctx);

    /* Plugout else-branch after AudioStart cleared pair4: HP_Mute(0). */
    ctx = start(1);
    assert(iface->select_source(37) == 0);
    reset();
    emit_earphone(0);
    expect_hp_mode3();
    expect(AF_SET, 0x46, 0, 0, NULL);
    expect(AF_KITEM, 0x43, 0, 0, NULL);
    assert(audio_fake_count() == pos);
    assert(amp_mute_calls == 1 && amp_mute_last == 0);
    assert(amp_hp_calls == 1 && amp_hp_last == 0);
    done(ctx);

    /* sound_output 3: plugout pair-unequal speaker steps precede
     * SwitchHP mode 1 (table branch), balance, then post-params(15)
     * resend of the captured block (well-formed AQuality struct). */
    so_val = "3";
    ctx = start(1);
    assert(iface->select_source(37) == 0);
    reset();
    emit_earphone(0);
    expect(AF_KITEM, 0x43, 1, 0, NULL);
    expect_ctrl(0x35, 0, 1, 0, 0);
    expect_ctrl(0x2f, 0, 3, 0, 0);
    expect_hp_table(0x0f, 0x01, 0x34, 0x00);
    expect_ctrl(0x16, 4, 50, 0, 0);
    expect(AF_SET, 0x45, 20, 0, NULL); /* balance volume-if-changed (ch1) */
    {
        const struct audio_fake_event *ev = audio_fake_at(pos++);
        assert(ev && ev->kind == AF_SEND && ev->b == 0x18a0 && ev->d == 1 &&
               ev->name && !strcmp(ev->name, "AQuality"));
    }
    assert(audio_fake_count() == pos);
    assert(amp_hp_calls == 1 && amp_hp_last == 0);
    assert(amp_mute_calls == 1 && amp_mute_last == 1);
    done(ctx);

    /* sound_output 3: plugin -> mode 3 + balance + HWMute + HP mute. */
    ctx = start(1);
    reset();
    emit_earphone(1);
    expect_hp_mode3();
    expect_ctrl(0x16, 0, 50, 0, 0);
    expect(AF_KITEM, 0x43, 0, 0, NULL);
    expect_ctrl(0x35, 0, 0, 0, 0);
    assert(audio_fake_count() == pos);
    assert(amp_hp_calls == 1 && amp_hp_last == 1);
    assert(amp_mute_calls == 1 && amp_mute_last == 0);
    done(ctx);

    /* sound_output 3: plugin with pp loaded -> post-params(16) resend
     * after balance/mute/HWMute, before the amp tail. */
    ctx = start(1);
    assert(iface->select_source(37) == 0);
    reset();
    emit_earphone(1);
    expect_hp_mode3();
    expect_ctrl(0x16, 0, 50, 0, 0);
    expect(AF_KITEM, 0x43, 0, 0, NULL);
    expect_ctrl(0x35, 0, 0, 0, 0);
    {
        const struct audio_fake_event *ev = audio_fake_at(pos++);
        assert(ev && ev->kind == AF_SEND && ev->b == 0x18a0 && ev->d == 1 &&
               ev->name && !strcmp(ev->name, "AQuality"));
    }
    assert(audio_fake_count() == pos);
    assert(amp_hp_calls == 1 && amp_hp_last == 1);
    assert(amp_mute_calls == 1 && amp_mute_last == 0);
    done(ctx);

    /* sound_output 4: plugin -> mode 2 (table branch). */
    so_val = "4";
    ctx = start(1);
    reset();
    emit_earphone(1);
    expect_hp_table(0x08, 0x00, 0x3b, 0x00);
    assert(audio_fake_count() == pos);
    assert(amp_mute_calls == 1 && amp_mute_last == 1 && amp_hp_calls == 0);
    done(ctx);
    so_val = "1";

    /* Lineout toggle (v2): shortcut persists but emits no HAL. */
    ctx = start(1);
    reset();
    {
        int lo = -1;
        assert(iface->get_lineout_headphone(&lo) == 0 && lo == 0);
        assert(iface->set_lineout_headphone(0) == 0);
        assert(audio_fake_count() == 0);
        assert(set_calls == 1 && set_last_val == 0 &&
               set_last_col && !strcmp(set_last_col,
                                       "m_audio_lineout_headphone"));
    }

    /* Full path on=1 (sound-output 1): HPVol 'd' + SetBalance(1) ctrl,
     * SwitchHP(4), setup HP-unmute + speaker unmute (finished was 1). */
    reset();
    assert(iface->set_lineout_headphone(1) == 0);
    expect_ctrl(0x16, 4, 50, 0, 0);
    expect(AF_SET, 0x45, 100, 0, NULL); /* balance volume-if-changed */
    expect_hp_sw34(0x08, 0x00, 0x3b, 0x00);
    expect(AF_SET, 0x46, 0, 0, NULL);
    assert(audio_fake_count() == pos);
    assert(amp_hp_calls == 1 && amp_hp_last == 0 && amp_mute_calls == 0);
    assert(set_calls == 1 && set_last_val == 1);
    {
        int lo = -1;
        assert(iface->get_lineout_headphone(&lo) == 0 && lo == 1);
    }

    /* Full path on=0: HPVol char + balance ctrl, SwitchHP(3), setup. */
    reset();
    assert(iface->set_lineout_headphone(0) == 0);
    expect_ctrl(0x16, 4, 50, 0, 0);
    expect(AF_SET, 0x45, 20, 0, NULL); /* balance volume-if-changed */
    expect_hp_mode3();
    expect(AF_SET, 0x46, 0, 0, NULL);
    assert(audio_fake_count() == pos);
    assert(amp_hp_calls == 1 && amp_hp_last == 0);
    done(ctx);

    /* sound_output 3 + EP plugged: teardown mutes first, then
     * PostParams(15) + SwitchHP(1), then setup unmutes. */
    so_val = "3";
    ctx = start(1);
    assert(iface->select_source(37) == 0);
    reset();
    emit_earphone(1);
    reset();
    assert(iface->set_lineout_headphone(1) == 0);
    expect(AF_SET, 0x46, 1, 0, NULL);
    expect_ctrl(0x16, 4, 50, 0, 0);
    expect(AF_SET, 0x45, 100, 0, NULL); /* balance volume-if-changed */
    {
        const struct audio_fake_event *ev = audio_fake_at(pos++);
        assert(ev && ev->kind == AF_SEND && ev->b == 0x18a0 && ev->d == 1 &&
               ev->name && !strcmp(ev->name, "AQuality"));
    }
    expect_hp_table(0x0f, 0x01, 0x34, 0x00);
    expect(AF_SET, 0x46, 0, 0, NULL);
    assert(audio_fake_count() == pos);
    assert(amp_hp_calls == 2 && amp_hp_last == 0 && amp_mute_calls == 0);
    done(ctx);
    so_val = "1";

    /* Disabled gate: set returns -2 with no HAL traffic or persist. */
    ctx = start(0);
    reset();
    assert(iface->set_lineout_headphone(1) == -2);
    assert(audio_fake_count() == 0 && set_calls == 0);
    done(ctx);

    /* Disabled gate: earphone state updates, no HAL traffic. */
    ctx = start(0);
    reset();
    emit_earphone(1);
    assert(audio_fake_count() == 0);
    done(ctx);
    unlink(aq_path);
    unlink(pp_path);

    puts("ok audio source: soft mute, AIN/ADEC/audio EasySelect, output mute, HP, AQ table, AQuality, unmute, video map, gate, earphone event-17 SwitchHP");
    return 0;
}
