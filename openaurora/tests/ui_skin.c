/* Skin selection over ui.engine: ui.skin selects the registered skin at
 * runtime; the vendor skin and the OmarchyTV skeleton switch by unloading one
 * and starting the other (no rebuild). Recorder display only. */
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host.h"
#include "openaurora/channels.h"
#include "openaurora/events.h"
#include "openaurora/services.h"
#include "ui_nav_trace.h"
#include "openaurora/ui_engine.h"

static const char *g_skin = "omarchy";
static char asset_dir[] = "/tmp/oa-ui-review-XXXXXX";
static char gate_dir[] = "/tmp/oa-ui-failsafe-XXXXXX";
static char net_sys[512], net_proc[512], net_ethmod[512];
static char net_insmod_bin[512], net_ifconfig_bin[512], net_dhcp_bin[512];
static char own_map_path[512];
static int use_fps;

static void pump(oa_host *h)
{
    oa_host_dispatch_posts(h);
    for (int i = 0; i < MAX_TIMERS; i++) if (h->timers[i].active && !h->timers[i].repeat_ms) {
        oa_timer t = h->timers[i]; h->timers[i].active = 0;
        h->cur_module = t.owner; t.cb(t.ud); h->cur_module = 0;
    }
    oa_host_dispatch_posts(h);
}
static void queue_key_id(oa_host *h, int id)
{ oa_key_event e = {.id = (uint8_t)id, .kind = OA_KEY_PRESS}; h->api.emit(h, OA_TOPIC_KEY, &e); }
static void queue_release_id(oa_host *h, int id)
{ oa_key_event e = {.id = (uint8_t)id, .kind = OA_KEY_RELEASE}; h->api.emit(h, OA_TOPIC_KEY, &e); }
static void queue_key(oa_host *h) { queue_key_id(h, 19); }
static uint64_t deny_timer(void *p, uint32_t delay, uint32_t repeat, void (*cb)(void *), void *ud)
{ (void)p; (void)delay; (void)repeat; (void)cb; (void)ud; return 0; }

static const char *config(void *ud, const char *key, const char *def)
{
    (void)ud;
    if (!strcmp(key, "ui.skin")) return g_skin;
    if (!strcmp(key, "ui.ok_file")) return "";
    if (!strcmp(key, "ui.fps")) return use_fps ? "20" : "0";
    if (!strcmp(key, "ui.dir")) return asset_dir;
    if (!strcmp(key, "ui.omarchy.wallpaper")) return "wallpaper";
    if (!strcmp(key, "ui.omarchy.own_apps_map")) return own_map_path;
    if (!strcmp(key, "ui.omarchy.boot")) return "off"; /* skip boot anim */
    if (!strcmp(key, "host.failsafe_dir")) return gate_dir;
    if (!strcmp(key, "host.net_sysfs")) return net_sys;
    if (!strcmp(key, "host.net_proc")) return net_proc;
    if (!strcmp(key, "host.net_ethmod")) return net_ethmod;
    if (!strcmp(key, "host.net_insmod")) return net_insmod_bin;
    if (!strcmp(key, "host.net_ifconfig")) return net_ifconfig_bin;
    if (!strcmp(key, "host.net_dhcpclient")) return net_dhcp_bin;
    if (!strcmp(key, "host.net_lease_wait_secs")) return "0";
    if (!strcmp(key, "host.miracast_tmpdir")) return gate_dir;
    if (!strcmp(key, "ui.font_index") && getenv("OA_UI_FONT_INDEX"))
        return getenv("OA_UI_FONT_INDEX");
    if (!strcmp(key, "ui.font_pack") && getenv("OA_UI_FONT_PACK"))
        return getenv("OA_UI_FONT_PACK");
    return def;
}

static int action_count;
static oa_action_event last_action;
static char last_action_name[64];
static void on_action(const void *evp, void *ud)
{
    (void)ud;
    const oa_action_event *ev = evp;
    if (!ev) return;
    last_action = *ev;
    snprintf(last_action_name, sizeof last_action_name, "%s",
             ev->name ? ev->name : "");
    last_action.name = last_action_name;
    action_count++;
}
struct oa_launcher_list { int n; };
static const char *fake_app_names[] = { "Netflix", "YouTube", "Amazon" };
static int fake_launcher_read_all(struct oa_launcher_list **out)
{
    if (!out) return -1;
    struct oa_launcher_list *l = calloc(1, sizeof *l);
    if (!l) return -1;
    l->n = 3;
    *out = l;
    return 0;
}
static size_t fake_launcher_count(const struct oa_launcher_list *l)
{
    return l ? (size_t)l->n : 0;
}
static int fake_launcher_get(const struct oa_launcher_list *l, size_t i,
                             struct oa_launcher_row_view *out)
{
    if (!l || !out || i >= (size_t)l->n) return -1;
    memset(out, 0, sizeof *out);
    out->application_name = fake_app_names[i];
    return 0;
}
static int fake_launcher_format(const struct oa_launcher_list *l, size_t i,
                                char *buf, size_t cap)
{
    if (!l || !buf || i >= (size_t)l->n) return -1;
    snprintf(buf, cap, "%s", fake_app_names[i]);
    return 0;
}
static void fake_launcher_release(struct oa_launcher_list *l) { free(l); }
static const oa_launcher_db_iface fake_launcher = {
    fake_launcher_read_all, NULL, fake_launcher_count, fake_launcher_get,
    fake_launcher_format, fake_launcher_release
};

static int fake_source_select;
static int fake_source_current = -1;
static int fake_cec;
static int fake_cec_sets;
static int fake_omarchy_theme = -1;
static int fake_set_int(const char *col, int v)
{
    if (!strcmp(col, "m_omarchy_theme")) { fake_omarchy_theme = v; return 0; }
    if (strcmp(col, "m_cec_enabled")) return -1;
    fake_cec = v;
    fake_cec_sets++;
    return 0;
}
static int fake_get_int(const char *col, int *out)
{
    if (!strcmp(col, "m_current_source") && out) { *out = 0; return 0; }
    if (!strcmp(col, "m_cec_enabled") && out) { *out = fake_cec; return 0; }
    if (!strcmp(col, "m_omarchy_theme") && out) {
        if (fake_omarchy_theme < 0) return -1;
        *out = fake_omarchy_theme;
        return 0;
    }
    return -1;
}
static int fake_writable(void) { return 1; }
static const oa_settings_iface fake_settings = {
    fake_get_int, fake_set_int, fake_writable
};
static int fake_select_type(int type) { fake_source_select = type; fake_source_current = type; return 0; }
static int fake_current_type(void) { return fake_source_current; }
static int fake_available(void) { return 1; }
static int fake_video_status = 1;
static int fake_video_status_fn(void) { return fake_video_status; }
static const oa_source_iface fake_source = {
    .select_type = fake_select_type,
    .current_type = fake_current_type,
    .is_available = fake_available,
    .diag = NULL,
    .video_status = fake_video_status_fn
};
static struct oa_channel_entry fake_channel_entries[2] = {
    { .rsn = 1, .handle = 101, .name = "Alpha", .type = 1 },
    { .rsn = 2, .handle = 102, .name = "Beta", .type = 1 },
};
static const struct oa_channel_snapshot fake_channel_snapshot = {
    .entries = fake_channel_entries, .count = 2, .source = 1,
    .lcn_known = 0, .visibility_known = 0
};
static const struct oa_channel_snapshot *fake_channels_snapshot(void)
{
    return &fake_channel_snapshot;
}
static const oa_channel_iface fake_channels = {
    .snapshot = fake_channels_snapshot,
    .ingest_xml = NULL,
    .clear = NULL
};
static uint32_t fake_tuner_selected;
static int fake_tuner_select(uint32_t handle)
{
    fake_tuner_selected = handle;
    return 0;
}
static const oa_tuner_iface fake_tuner = {
    .status = NULL,
    .scan_start = NULL,
    .scan_cancel = NULL,
    .select = fake_tuner_select,
    .selected = NULL
};
/* Fake network service for the Settings -> Network page scenario. */
static int fake_net_scans, fake_net_connects, fake_net_connected;
static unsigned char fake_net_cred[132];
static char fake_net_ssid[40];
static int fake_net_state(void) { return 0; }
static int fake_net_scan_start(void) { fake_net_scans++; return 0; }
static int fake_net_scan_count(unsigned *num_out)
{
    if (!num_out) return -1;
    *num_out = 3;
    return 0;
}
static int fake_net_scan_results(void *buf, size_t len)
{
    static const struct { int rssi; const char *ssid; } aps[3] = {
        { -40, "HomeNet" }, { -70, "Cafe" }, { -85, "Lab" }
    };
    if (!buf || len < 3u * 196u) return -1;
    memset(buf, 0, 3u * 196u);
    for (unsigned i = 0; i < 3; i++) {
        unsigned char *rec = (unsigned char *)buf + i * 196u;
        int32_t rssi = aps[i].rssi;
        memcpy(rec, &rssi, sizeof rssi);
        memcpy(rec + 121, aps[i].ssid, strlen(aps[i].ssid));
        rec[160] = 0x02; rec[161] = (unsigned char)i;
    }
    return 0;
}
static int fake_net_connect(const void *cred132)
{
    if (!cred132) return -1;
    memcpy(fake_net_cred, cred132, sizeof fake_net_cred);
    memcpy(fake_net_ssid, fake_net_cred + 93, sizeof fake_net_ssid - 1);
    fake_net_ssid[sizeof fake_net_ssid - 1] = '\0';
    fake_net_connects++;
    fake_net_connected = 1;
    return 0;
}
static int fake_net_connected_info(void *buf, size_t len, uint32_t *out_len)
{
    if (!buf || len < 32 || !out_len) return -1;
    int n = fake_net_connected
        ? snprintf((char *)buf, len, "iface=wlan0 ssid=%s", fake_net_ssid)
        : snprintf((char *)buf, len, "iface=wlan0 up=0");
    *out_len = (uint32_t)n;
    return 0;
}
static int fake_net_disconnect(void) { fake_net_connected = 0; return 0; }
static int fake_net_wps_start(int type, const char *pin, uint32_t *pin_out)
{
    (void)type; (void)pin;
    if (pin_out) *pin_out = 0;
    fake_net_connected = 1;
    snprintf(fake_net_ssid, sizeof fake_net_ssid, "%s", "HomeNet");
    return 0;
}
static int fake_power_standby_calls;
static int fake_power_standby(void) { fake_power_standby_calls++; return 0; }
static int fake_power_available(void) { return 1; }
static const oa_power_iface fake_power = {
    .standby = fake_power_standby,
    .is_available = fake_power_available,
};
static const oa_network_iface fake_network = {
    .state = fake_net_state,
    .scan_start = fake_net_scan_start,
    .scan_count = fake_net_scan_count,
    .scan_results = fake_net_scan_results,
    .connect_ap = fake_net_connect,
    .connected_info = fake_net_connected_info,
    .disconnect = fake_net_disconnect,
    .wps_start = fake_net_wps_start,
};
static int fake_volume = 50;
static int fake_mute;
static int fake_volume_calls;
static int fake_mute_calls;
static int fake_audio_set_volume(int v)
{
    fake_volume = v;
    fake_volume_calls++;
    return 0;
}
static int fake_audio_get_volume(void) { return fake_volume; }
static int fake_audio_set_mute(int on)
{
    fake_mute = on;
    fake_mute_calls++;
    return 0;
}
static int fake_audio_available(void) { return 1; }
static const oa_audio_iface fake_audio = {
    fake_audio_set_volume, fake_audio_get_volume, fake_audio_set_mute,
    fake_audio_available, NULL
};

static int command(oa_host *host, const char *text, char *out, size_t cap)
{
    char line[160];
    snprintf(line, sizeof line, "%s", text);
    return oa_control_command(host, line, out, cap);
}

static void capture(const oa_nav_trace *trace, const char *name)
{
    const char *dir = getenv("OA_UI_CAPTURE_DIR");
    if (!dir || !*dir) return;
    char path[512];
    snprintf(path, sizeof path, "%s/%s.rgba", dir, name);
    (void)trace->capture(path);
}

static int has_fill(const oa_nav_trace *trace, int x, int y, int w, int h, int r, int g, int b)
{
    int n = trace->fill_count();
    for (int i = 0; i < n; i++) {
        int fx, fy, fw, fh, fr, fg, fb;
        if (trace->fill_at(i, &fx, &fy, &fw, &fh, &fr, &fg, &fb) == 0 &&
            fx == x && fy == y && fw == w && fh == h &&
            fr == r && fg == g && fb == b)
            return 1;
    }
    return 0;
}

static int has_scaled(const oa_nav_trace *trace, int x, int y, int w, int h,
                      int sw, int sh)
{
    int n = trace->scaled_count();
    for (int i = 0; i < n; i++) {
        int sx, sy, dw, dh, ssw, ssh;
        if (trace->scaled_at(i, &sx, &sy, &dw, &dh, &ssw, &ssh) == 0 &&
            sx == x && sy == y && dw == w && dh == h &&
            ssw == sw && ssh == sh)
            return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    assert(mkdtemp(asset_dir));
    assert(mkdtemp(gate_dir));
    {
        char gate_boot[512];
        snprintf(gate_boot, sizeof gate_boot, "%s/oa_boot", gate_dir);
        FILE *gf = fopen(gate_boot, "wb");
        assert(gf && !fclose(gf));
        /* net-reactivate stubs: record invocations; insmod fakes eth0. */
        char dirbuf[1024];
        snprintf(net_sys, sizeof net_sys, "%s/sys", gate_dir);
        snprintf(net_proc, sizeof net_proc, "%s/proc", gate_dir);
        snprintf(net_ethmod, sizeof net_ethmod,
                 "%s/vendor/modules/ntkethmac.ko", gate_dir);
        snprintf(net_insmod_bin, sizeof net_insmod_bin,
                 "%s/net-insmod.sh", gate_dir);
        snprintf(net_ifconfig_bin, sizeof net_ifconfig_bin,
                 "%s/net-ifconfig.sh", gate_dir);
        snprintf(net_dhcp_bin, sizeof net_dhcp_bin,
                 "%s/net-oa-dhcp.sh", gate_dir);
        snprintf(dirbuf, sizeof dirbuf, "%s/vendor", gate_dir);
        assert(!mkdir(dirbuf, 0755));
        snprintf(dirbuf, sizeof dirbuf, "%s/vendor/modules", gate_dir);
        assert(!mkdir(dirbuf, 0755));
        gf = fopen(net_ethmod, "wb");
        assert(gf && !fclose(gf));
        assert(!mkdir(net_sys, 0755));
        assert(!mkdir(net_proc, 0755));
        snprintf(dirbuf, sizeof dirbuf, "%s/modules", net_proc);
        gf = fopen(dirbuf, "wb");
        assert(gf && !fclose(gf));
        char netlog[512];
        snprintf(netlog, sizeof netlog, "%s/net.log", gate_dir);
        const struct { const char *path, *word; int make_eth0; } stubs[] = {
            { net_insmod_bin, "insmod", 1 },
            { net_ifconfig_bin, "ifconfig", 0 },
            { net_dhcp_bin, "oa-dhcp", 0 },
        };
        for (size_t i = 0; i < sizeof stubs / sizeof stubs[0]; i++) {
            gf = fopen(stubs[i].path, "wb");
            assert(gf);
            fprintf(gf, "#!/bin/sh\necho \"%s $*\" >> \"%s\"\n",
                    stubs[i].word, netlog);
            if (stubs[i].make_eth0)
                fprintf(gf, "mkdir -p \"%s/class/net/eth0\"\n", net_sys);
            assert(!fclose(gf));
            assert(!chmod(stubs[i].path, 0755));
        }
    }
    oa_host host;
    assert(!oa_host_init(&host, argv[1], NULL));
    host.log_level = OA_LOG_ERROR;
    host.api.config_get = config;
    assert(!host.api.publish(&host, OA_SVC_SETTINGS, 1, &fake_settings));
    assert(!host.api.publish(&host, OA_SVC_SOURCE, 1, &fake_source));
    assert(!host.api.publish(&host, OA_SVC_CHANNELS, 1, &fake_channels));
    assert(!host.api.publish(&host, OA_SVC_TUNER, 1, &fake_tuner));
    assert(!host.api.publish(&host, OA_SVC_LAUNCHER_DB, 1, &fake_launcher));
    assert(!host.api.publish(&host, OA_SVC_AUDIO, 1, &fake_audio));
    assert(!host.api.publish(&host, OA_SVC_NETWORK, 6, &fake_network));
    assert(!host.api.publish(&host, OA_SVC_POWER, 1, &fake_power));
    assert(host.api.subscribe(&host, OA_TOPIC_ACTION, on_action, NULL));
    char out[256];

    assert(!command(&host, "load nav_display", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start nav_display", out, sizeof out) && !strcmp(out, "ok\n"));
    assert(!command(&host, "load ui_engine", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start ui_engine", out, sizeof out) && !strcmp(out, "ok\n"));
    const oa_ui_engine_iface *engine = host.api.lookup(&host, OA_SVC_UI_ENGINE, 2);
    assert(engine && engine->register_skin(NULL, NULL) == -1 && errno == ENOTSUP);
    char asset_path[256]; snprintf(asset_path, sizeof asset_path, "%s/bad.rgba", asset_dir);
    const unsigned char blob[] = {'O','A','I','1',1,0,0,0,1,0,0,0,10,20,30,128,99};
    FILE *file = fopen(asset_path, "wb");
    assert(file && fwrite(blob, 1, sizeof blob, file) == sizeof blob && !fclose(file));
    assert(!engine->icon("bad")); /* trailing bytes are malformed, not a cached valid icon */
    file = fopen(asset_path, "wb");
    assert(file && fwrite(blob, 1, 16, file) == 16 && !fclose(file));
    const oa_ui_icon *icon = engine->icon("bad");
    assert(icon && icon->w == 1 && icon->h == 1 && icon->rgba[3] == 128);
    assert(!engine->icon("../bad"));
    char long_name[80]; memset(long_name, 'x', sizeof long_name-1); long_name[79] = 0;
    assert(!engine->icon(long_name));
    assert(!engine->set_scene_transform(4, 0.5f));
    puts("  ok   engine rejects malformed or ambiguous asset names/sizes and keeps RGBA alpha");
    snprintf(asset_path, sizeof asset_path, "%s/wallpaper.rgba", asset_dir);
    const unsigned char wall[] = {
        'O','A','I','1',2,0,0,0,2,0,0,0,
        0,0,0,255, 255,255,255,255,
        255,255,255,255, 0,0,0,255
    };
    file = fopen(asset_path, "wb");
    assert(file && fwrite(wall, 1, sizeof wall, file) == sizeof wall && !fclose(file));

    /* Own-apps map: path-like program becomes a tile; a vendor NAM name
     * in the same map must not. Vendor DB apps are default-hidden by the
     * seeding in apps_load, so TestApp is the first visible app tile. */
    snprintf(own_map_path, sizeof own_map_path, "%s/own.map", asset_dir);
    file = fopen(own_map_path, "wb");
    assert(file && fputs("TestApp\t/opt/oa/testapp\t--selftest\n"
                         "Plain\tnetflix\t\n", file) >= 0 && !fclose(file));

    assert(!command(&host, "load ui_omarchy", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start ui_omarchy", out, sizeof out) && !strcmp(out, "ok\n"));
    const oa_nav_trace *trace = host.api.lookup(&host, OA_SVC_NAV_TRACE, 1);
    capture(trace, "home");
    assert(trace);
    int transform;
    assert(!trace->transform(&transform, NULL, NULL) && transform == 0);
    assert(has_fill(trace, 0, 0, 1920, 52, 9, 8, 9));            /* top bar */
    assert(has_scaled(trace, 0, 0, 1920, 1080, 2, 2));           /* native wallpaper */
    assert(has_fill(trace, 40, 86, 520, 336, 9, 8, 9));           /* status terminal */
    assert(has_fill(trace, 60, 804, 273, 196, 9, 8, 9));          /* dock tile 0 */
    assert(has_fill(trace, 56, 800, 281, 4, 181, 151, 144));      /* focus frame 0 */
    /* Workspace 2 (Inputs) through the bar, as in the reference. */
    queue_key_id(&host, 20); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));         /* Sources screen */
    assert(has_fill(trace, 70, 202, 430, 260, 9, 8, 9));         /* source tile 0 */
    capture(trace, "sources");
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);       /* BACK AV */
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
    assert(fake_source_select == 15);                             /* BACK AV */
    assert(action_count == 1 && last_action.kind == OA_ACTION_SOURCE &&
           last_action.index == 15 && !strcmp(last_action_name, "BACK AV"));
    /* Idle 1 Hz clock must not present over an external plane.
     * An overlay (volume) still presents, and the VIN select stays. */
    {
        int clears0 = 0, presents0 = 0, sw = 0, sh = 0, fired = 0;
        assert(!trace->counts(&clears0, &presents0, &sw, &sh));
        for (int i = 0; i < MAX_TIMERS; i++) {
            if (!host.timers[i].active || host.timers[i].repeat_ms != 1000)
                continue;
            oa_timer t = host.timers[i];
            host.cur_module = t.owner;
            t.cb(t.ud);
            host.cur_module = 0;
            fired++;
        }
        int clears1 = 0, presents1 = 0;
        assert(fired == 1);
        assert(!trace->counts(&clears1, &presents1, &sw, &sh));
        assert(presents1 == presents0);
        assert(fake_source_select == 15);
        queue_key_id(&host, 16); oa_host_dispatch_posts(&host);
        int presents2 = 0;
        assert(!trace->counts(&clears1, &presents2, &sw, &sh));
        assert(presents2 > presents1);
        assert(has_fill(trace, 1520, 944, 360, 96, 18, 21, 28));
        fired = 0;
        for (int i = 0; i < MAX_TIMERS; i++) {
            if (!host.timers[i].active || host.timers[i].repeat_ms != 1000)
                continue;
            oa_timer t = host.timers[i];
            host.cur_module = t.owner;
            t.cb(t.ud);
            host.cur_module = 0;
            fired++;
        }
        int presents3 = 0;
        assert(fired == 1);
        assert(!trace->counts(&clears1, &presents3, &sw, &sh));
        assert(presents3 > presents2);
        queue_key_id(&host, 17); oa_host_dispatch_posts(&host);
        pump(&host);
        assert(!has_fill(trace, 1520, 944, 360, 96, 18, 21, 28));
    }
    queue_key_id(&host, 10); oa_host_dispatch_posts(&host);
    assert(action_count == 1);                                    /* wake: no action */
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));          /* external wake keeps screen */
    queue_key_id(&host, 10); oa_host_dispatch_posts(&host);
    assert(action_count == 1);                                    /* internal back: no action */
    assert(has_fill(trace, 56, 800, 281, 4, 181, 151, 144));      /* dock focus unchanged */
    /* No-signal dialog: HDMI selected while RX reports lost shows the
     * opaque dialog; ready again clears it on the next paint. */
    {
        int saved_actions = action_count;
        fake_video_status = 0;
        queue_key_id(&host, 56); oa_host_dispatch_posts(&host);   /* Aux -> Sources */
        queue_key_id(&host, 22); oa_host_dispatch_posts(&host);   /* -> HDMI1 tile */
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host);   /* select: lost */
        assert(fake_source_select == 17);
        assert(has_fill(trace, 580, 390, 760, 300, 9, 8, 9));     /* dialog panel */
        assert(has_fill(trace, 580, 390, 760, 3, 181, 151, 144)); /* dialog accent */
        int dialogs = 0;
        for (int i = 0; i < trace->fill_count(); i++) {
            int fx, fy, fw, fh, fr, fg, fb;
            if (trace->fill_at(i, &fx, &fy, &fw, &fh, &fr, &fg, &fb) == 0 &&
                fx == 580 && fy == 390 && fw == 760 && fh == 3)
                dialogs++;
        }
        assert(dialogs >= 1);
        fake_video_status = 1;
        queue_key_id(&host, 16); oa_host_dispatch_posts(&host);   /* volume repaint */
        int dialogs2 = 0;
        for (int i = 0; i < trace->fill_count(); i++) {
            int fx, fy, fw, fh, fr, fg, fb;
            if (trace->fill_at(i, &fx, &fy, &fw, &fh, &fr, &fg, &fb) == 0 &&
                fx == 580 && fy == 390 && fw == 760 && fh == 3)
                dialogs2++;
        }
        /* Trace window resets on present: no dialog fill after ready. */
        assert(dialogs2 == 0);
        puts("  ok   no-signal dialog on lost HDMI, cleared when ready");
        queue_key_id(&host, 17); oa_host_dispatch_posts(&host);   /* volume back down */
        queue_key_id(&host, 10); oa_host_dispatch_posts(&host);   /* wake to UI */
        action_count = saved_actions;
    }
    /* Omarchy source/channel keys drive the existing source and tuner
     * services (channel zap + input picker + channel list). */
    fake_source_current = 17;
    fake_source_select = -1;
    fake_tuner_selected = 0;
    queue_key_id(&host, 32); oa_host_dispatch_posts(&host);       /* ProgramUp */
    assert(fake_source_select == 0 && fake_tuner_selected == 102);
    queue_key_id(&host, 33); oa_host_dispatch_posts(&host);       /* ProgramDown wraps */
    assert(fake_tuner_selected == 101);
    queue_key_id(&host, 56); oa_host_dispatch_posts(&host);       /* Aux -> Sources */
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));
    queue_key_id(&host, 10); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 0xf1); oa_host_dispatch_posts(&host);     /* KeyChannels */
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));
    queue_key_id(&host, 19); oa_host_dispatch_posts(&host);       /* Beta */
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);       /* watch */
    assert(fake_tuner_selected == 102);
    /* TV viewing is fullscreen: with no tuner lock the no-signal
     * dialog paints instead of the home bar. */
    assert(has_fill(trace, 580, 390, 760, 300, 9, 8, 9));         /* no-signal dialog */
    puts("  ok   source/channel keys drive source + tuner services");
    /* Workspace 3 (Apps) through the bar. */
    queue_key_id(&host, 20); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));         /* Apps screen */
    /* Vendor DB apps are default-hidden (seeded); tile 0 is our own app. */
    assert(has_fill(trace, 70, 202, 237, 200, 9, 8, 9));         /* own app tile 0 */
    capture(trace, "apps");
    /* Own-app tile OK is a tracked long-press: launch happens on release. */
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
    queue_release_id(&host, 53); oa_host_dispatch_posts(&host);
    assert(action_count == 2 && last_action.kind == OA_ACTION_SELECT &&
           last_action.index == 0 && !strcmp(last_action_name, "TestApp"));
    /* Vendor apps sit behind the Show-hidden pseudo-tile (tile 1 here):
     * OK opens the hidden list, OK unhides the first vendor app. */
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);       /* Right -> pseudo */
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);       /* open hidden list */
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);       /* unhide Netflix */
    assert(action_count == 2);                                    /* unhide: no action */
    queue_key_id(&host, 10); oa_host_dispatch_posts(&host);       /* leave hidden list */
    queue_key_id(&host, 10); oa_host_dispatch_posts(&host);       /* back home */
    /* Workspace 4 (Settings) through the bar. */
    queue_key_id(&host, 20); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));         /* Settings screen */
    assert(has_fill(trace, 70, 212, 1780, 76, 9, 8, 9));         /* settings row 0 */
    capture(trace, "settings");
    queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
    assert(fake_cec == 1 && fake_cec_sets == 1);                  /* CEC toggled on */
    queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));         /* About screen */
    capture(trace, "about");
    queue_key_id(&host, 10); oa_host_dispatch_posts(&host);       /* About -> home */
    /* TV source still selected: home shows the no-signal dialog. */
    assert(has_fill(trace, 580, 390, 760, 300, 9, 8, 9));         /* TV no-signal */
    /* Reopen Settings and enter Troubleshooting (row below About). */
    queue_key_id(&host, 20); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);       /* Settings */
    queue_key_id(&host, 19); oa_host_dispatch_posts(&host);       /* -> Troubleshooting row */
    queue_key_id(&host, 53); oa_host_dispatch_posts(&host);       /* open it */
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));         /* Trouble panel */
    assert(has_fill(trace, 70, 636, 560, 64, 24, 22, 24));       /* Reactivate button */
    capture(trace, "trouble");
    {
        char gate_boot[512], gate_safe[512], gate_fail[512], netlog[512];
        snprintf(gate_boot, sizeof gate_boot, "%s/oa_boot", gate_dir);
        snprintf(gate_safe, sizeof gate_safe, "%s/oa_safe", gate_dir);
        snprintf(gate_fail, sizeof gate_fail, "%s/oa_bootfail", gate_dir);
        snprintf(netlog, sizeof netlog, "%s/net.log", gate_dir);
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host);   /* reactivate */
        char netbuf[2048] = "";
        for (int i = 0; i < 200; i++) {
            FILE *nf = fopen(netlog, "rb");
            if (nf) {
                size_t got = fread(netbuf, 1, sizeof netbuf - 1, nf);
                netbuf[got] = '\0';
                fclose(nf);
            }
            if (strstr(netbuf, "insmod") && strstr(netbuf, "ifconfig eth0 up") &&
                strstr(netbuf, "oa-dhcp"))
                break;
            usleep(10000);
        }
        assert(strstr(netbuf, "insmod"));
        assert(strstr(netbuf, "ifconfig eth0 hw ether"));
        assert(strstr(netbuf, "ifconfig eth0 up"));
        assert(strstr(netbuf, "oa-dhcp -i eth0"));
        puts("  ok   Troubleshooting reactivate: insmod/ifconfig/oa-dhcp invoked");
        /* Miracast reset (focus 1): clears session markers in the
         * configured tmpdir (gate_dir in this test). */
        {
            char marker[512];
            snprintf(marker, sizeof marker, "%s/oa-miracast.playing", gate_dir);
            FILE *mf = fopen(marker, "wb");
            assert(mf && !fclose(mf));
            queue_key_id(&host, 19); oa_host_dispatch_posts(&host);   /* -> Miracast reset */
            queue_key_id(&host, 53); oa_host_dispatch_posts(&host);   /* reset */
            assert(access(marker, F_OK) != 0);
            puts("  ok   Troubleshooting Miracast reset: markers cleared");
        }
        queue_key_id(&host, 19); oa_host_dispatch_posts(&host);   /* -> Failsafe */
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host);   /* arm */
        assert(has_fill(trace, 70, 900, 560, 64, 195, 139, 123)); /* armed */
        assert(access(gate_boot, F_OK) == 0 && host.running && !host.reload_requested);
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host);   /* confirm */
        assert(access(gate_boot, F_OK) != 0);                     /* oa_boot removed */
        assert(access(gate_safe, F_OK) == 0);                     /* oa_safe created */
        FILE *gf = fopen(gate_fail, "rb");
        assert(gf);
        char failbuf[16] = "";
        assert(fgets(failbuf, sizeof failbuf, gf) && !strcmp(failbuf, "3\n"));
        assert(!fclose(gf));
        assert(host.reload_requested == 1 && !host.running);     /* clean exit 75 path */
        puts("  ok   Troubleshooting failsafe: arm/confirm sets oa_safe, removes oa_boot, pins fail=3, clean-exits");
        host.running = 1;                                         /* test harness continues */
        host.reload_requested = 0;
    }
    {
        /* ui-goto topic: direct section jumps for MCP tv_goto. */
        oa_ui_goto_event gev = {0};
        gev.screen = 6; /* SCREEN_TROUBLE */
        host.api.emit(&host, OA_TOPIC_UI_GOTO, &gev);
        oa_host_dispatch_posts(&host);
        assert(has_fill(trace, 70, 636, 560, 64, 24, 22, 24)); /* Reactivate btn */
        gev.screen = 3;                                        /* SCREEN_SETTINGS */
        host.api.emit(&host, OA_TOPIC_UI_GOTO, &gev);
        oa_host_dispatch_posts(&host);
        gev.screen = 6; /* SCREEN_TROUBLE again: repaint must happen */
        host.api.emit(&host, OA_TOPIC_UI_GOTO, &gev);
        oa_host_dispatch_posts(&host);
        assert(has_fill(trace, 70, 636, 560, 64, 24, 22, 24)); /* Reactivate btn */
        puts("  ok   ui-goto topic jumps sections directly (tv_goto)");
        /* Leave screen at TROUBLE: the following Back-key segment
         * expects key_trouble's Back -> Settings transition. */
    }
    queue_key_id(&host, 10); oa_host_dispatch_posts(&host);       /* -> Settings */
    assert(has_fill(trace, 40, 86, 1840, 954, 9, 8, 9));         /* Settings screen */
    assert(!command(&host, "settings-get m_cec_enabled", out, sizeof out) &&
           atoi(out) == 1);
    assert(!command(&host, "settings-set m_cec_enabled 0", out, sizeof out) &&
           !strcmp(out, "ok\n"));
    assert(fake_cec == 0 && fake_cec_sets == 2);
    assert(command(&host, "settings-set m_cec_enabled nope", out,
                   sizeof out) == -1);
    assert(command(&host, "settings-get", out, sizeof out) == -1);
    puts("  ok   settings-get/set expose the snapshot/restore columns");

    /* Volume/mute keys are global to the shell: codes 16/17/13. */
    fake_volume = 50; fake_volume_calls = 0; fake_mute_calls = 0; fake_mute = 0;
    queue_key_id(&host, 16); oa_host_dispatch_posts(&host);
    assert(fake_volume_calls == 1 && fake_volume == 52);
    assert(has_fill(trace, 1520, 944, 360, 96, 18, 21, 28));
    queue_key_id(&host, 13); oa_host_dispatch_posts(&host);
    assert(fake_mute_calls == 1 && fake_mute == 1);
    puts("  ok   volume/mute keys call the audio service and draw the native OSD");
    pump(&host);
    assert(!has_fill(trace, 1520, 944, 360, 96, 18, 21, 28));

    /* Theme persistence: switch to tokyo-night, cycle the module,
     * and the bar must keep the tokyo-night panel color. */
    {
        queue_key_id(&host, 37); oa_host_dispatch_posts(&host); /* back to Settings */
        queue_key_id(&host, 4); oa_host_dispatch_posts(&host);  /* Settings */
        /* Clamp focus to the last row first (Down saturates), then
         * walk up to row 0 — pressing Up at row 0 diverts to the bar.
         * 20 presses saturate regardless of SETTINGS_ROWS. */
        for (int i = 0; i < 20; i++) {
            queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
        }
        for (int i = 0; i < 17; i++) { /* SETTINGS_ROWS=18: bottom -> row 0 */
            queue_key_id(&host, 20); oa_host_dispatch_posts(&host);
        }
        queue_key_id(&host, 22); oa_host_dispatch_posts(&host); /* Theme -> next */
        assert(fake_omarchy_theme == 1);
        assert(!command(&host, "unload ui_omarchy", out, sizeof out) && strstr(out, "ok"));
        g_skin = "omarchy";
        assert(!command(&host, "load ui_omarchy", out, sizeof out) && strstr(out, "ok"));
        assert(!command(&host, "start ui_omarchy", out, sizeof out) && !strcmp(out, "ok\n"));
        assert(has_fill(trace, 0, 0, 1920, 52, 19, 20, 28));
        puts("  ok   theme choice persists across module reload (state v8 theme_idx)");
        /* Restore last-horizon for the scenarios below. */
        queue_key_id(&host, 4); oa_host_dispatch_posts(&host);
        for (int i = 0; i < 20; i++) {
            queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
        }
        for (int i = 0; i < 17; i++) { /* SETTINGS_ROWS=18: bottom -> row 0 */
            queue_key_id(&host, 20); oa_host_dispatch_posts(&host);
        }
        queue_key_id(&host, 21); oa_host_dispatch_posts(&host); /* Theme -> prev */
        assert(fake_omarchy_theme == 0);
        assert(!command(&host, "unload ui_omarchy", out, sizeof out) && strstr(out, "ok"));
        assert(!command(&host, "load ui_omarchy", out, sizeof out) && strstr(out, "ok"));
        assert(!command(&host, "start ui_omarchy", out, sizeof out) && !strcmp(out, "ok\n"));
        assert(has_fill(trace, 0, 0, 1920, 52, 9, 8, 9)); /* last-horizon restored */
    }

    /* The fake launcher is not a real vendor list; drop it before ui_vendor. */
    assert(!host.api.unpublish(&host, OA_SVC_LAUNCHER_DB));
    /* Switch to the vendor skin: unload omarchy, select vendor, start it. */
    assert(!command(&host, "unload ui_omarchy", out, sizeof out) && strstr(out, "ok"));
    g_skin = "vendor";
    assert(!command(&host, "load ui_vendor", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start ui_vendor", out, sizeof out) && !strcmp(out, "ok\n"));
    /* The focused rail slot at ui.focus=2 is 150x150; the vendor rail paints
     * RAIL[2] = 190,30,45 and the fallback accent 247,148,30 is not used when
     * the highlight frames are absent. */
    assert(has_fill(trace, 11, 451, 150, 150, 190, 30, 45));

    /* Switch back to the skeleton, proving selection is not compile-time. */
    assert(!command(&host, "unload ui_vendor", out, sizeof out) && strstr(out, "ok"));
    g_skin = "omarchy";
    assert(!command(&host, "load ui_omarchy", out, sizeof out) && strstr(out, "ok"));
    assert(!command(&host, "start ui_omarchy", out, sizeof out) && !strcmp(out, "ok\n"));
    assert(has_fill(trace, 0, 0, 1920, 52, 9, 8, 9));

    puts("  ok   ui.skin selects the engine's active skin; vendor and omarchy switch by reload, no rebuild");
    queue_key(&host);
    assert(host.nposts > 0);
    assert(!oa_module_unload(&host, "ui_engine", 1));
    oa_host_dispatch_posts(&host); /* queued skin trampoline must survive provider dlclose */
    assert(!command(&host, "load ui_engine", out, sizeof out));
    assert(!command(&host, "start ui_engine", out, sizeof out));
    pump(&host);
    queue_key(&host); oa_host_dispatch_posts(&host);
    assert(has_fill(trace, 0, 0, 1920, 52, 9, 8, 9));
    assert(oa_module_unload(&host, "ui_engine", 0) == -1);
    puts("  ok   queued input survives forced engine removal safely; Omarchy rebinds and pins its replacement");
    for (unsigned i = 0; i < 40; i++) {
        queue_key(&host);
        assert(!oa_module_unload(&host, "ui_omarchy", 0));
        oa_mod *m = oa_module_load(&host, "ui_omarchy");
        assert(m && !oa_module_start(&host, m));
    }
    pump(&host);
    queue_key(&host);
    assert(!oa_module_suspend_all(&host));
    oa_host_dispatch_posts(&host); /* old generation cannot call a suspended skin */
    assert(!oa_module_resume_all(&host)); pump(&host);
    puts("  ok   queued-input skin unload/reload and suspend/resume leave no borrowed callbacks or heap posts");
    assert(!oa_module_unload(&host, "ui_omarchy", 0));
    g_skin = "vendor";
    oa_mod *m = oa_module_load(&host, "ui_vendor"); assert(m && !oa_module_start(&host, m));
    pump(&host); queue_key(&host);
    assert(!oa_module_unload(&host, "ui_engine", 1));
    oa_host_dispatch_posts(&host);
    m = oa_module_load(&host, "ui_engine"); assert(m && !oa_module_start(&host, m));
    pump(&host);
    assert(oa_module_unload(&host, "ui_engine", 0) == -1);
    const oa_portal_iface *portal = host.api.lookup(&host, OA_SVC_PORTAL, 1);
    assert(portal);
    queue_key(&host); oa_host_dispatch_posts(&host);
    assert(has_fill(trace, 11, 571, 150, 150, 129, 25, 36));
    puts("  ok   vendor skin re-registers after forced engine replacement and receives keys again");
    assert(!oa_module_unload(&host, "ui_vendor", 0));
    assert(!oa_module_unload(&host, "ui_engine", 0));
    use_fps = 1; g_skin = "omarchy";
    m = oa_module_load(&host, "ui_engine"); assert(m);
    uint64_t (*real_timer)(void *, uint32_t, uint32_t, void (*)(void *), void *) = host.api.timer_add;
    host.api.timer_add = deny_timer;
    assert(oa_module_start(&host, m) == -1);
    host.api.timer_add = real_timer;
    assert(!oa_module_start(&host, m));
    m = oa_module_load(&host, "ui_omarchy"); assert(m && !oa_module_start(&host, m)); pump(&host);
    assert(!oa_module_suspend_all(&host));
    host.api.timer_add = deny_timer;
    assert(oa_module_resume_all(&host) == -1);
    assert(oa_host_find_module(&host, "ui_engine")->state == OA_ST_SUSPENDED);
    host.api.timer_add = real_timer;
    assert(!oa_module_resume_all(&host)); pump(&host);
    puts("  ok   configured repaint timer allocation failures reject start/resume and remain retryable");
    /* Network page: Settings row 12 -> scan list -> keyboard connect. */
    {
        fake_net_scans = 0; fake_net_connects = 0; fake_net_connected = 0;
        queue_key_id(&host, 4); oa_host_dispatch_posts(&host); /* Settings */
        /* (navigation above) */
        for (int i = 0; i < 12; i++) {
            queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
        }
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host); /* Network */
        assert(fake_net_scans >= 1);
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host); /* kb: HomeNet */
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host); /* type 'a' */
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host); /* type 'a' */
        for (int i = 0; i < 4; i++) {
            queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
        }
        queue_key_id(&host, 22); oa_host_dispatch_posts(&host);
        queue_key_id(&host, 22); oa_host_dispatch_posts(&host); /* DONE */
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
        assert(fake_net_connects == 1 && fake_net_connected);
        {
            uint32_t w0, w1;
            memcpy(&w0, fake_net_cred, sizeof w0);
            memcpy(&w1, fake_net_cred + 4, sizeof w1);
            assert(w0 == 1 && w1 == 2);
            assert(!strcmp((const char *)fake_net_cred + 28, "aa"));
            assert(!strcmp((const char *)fake_net_cred + 93, "HomeNet"));
        }
        for (int i = 0; i < 5; i++) { /* APs(3) + rescan + WPS -> disconnect */
            queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
        }
        queue_key_id(&host, 53); oa_host_dispatch_posts(&host);
        assert(!fake_net_connected);
        puts("  ok   Network page: scan list, keyboard password entry builds cred132, disconnect");
        /* Remote Power key enters standby via OA_SVC_POWER. */
        fake_power_standby_calls = 0;
        queue_key_id(&host, 12); oa_host_dispatch_posts(&host);
        assert(fake_power_standby_calls == 1);
        puts("  ok   remote Power key routes to standby");
    }
    {
        int timer = -1;
        assert(!command(&host, "load saver", out, sizeof out) && strstr(out, "ok"));
        assert(!command(&host, "start saver", out, sizeof out) && !strcmp(out, "ok\n"));
        queue_key_id(&host, 39); oa_host_dispatch_posts(&host);
        for (int i = 0; i < MAX_TIMERS; i++) {
            if (host.timers[i].active && host.timers[i].repeat_ms == 33) {
                assert(timer == -1);
                timer = i;
            }
        }
        assert(timer >= 0);
        usleep(710000); /* Finish the real entry fade before painting the provider. */
        host.cur_module = host.timers[timer].owner;
        host.timers[timer].cb(host.timers[timer].ud);
        host.cur_module = 0;
        assert(!command(&host, "reload saver", out, sizeof out) && strstr(out, "ok"));
        queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
        queue_key_id(&host, 19); oa_host_dispatch_posts(&host);
        assert(host.timers[timer].active); /* Repeated wake keys must not cut the fade short. */
        assert(!command(&host, "unload saver", out, sizeof out) && strstr(out, "ok"));
        {
            const oa_saver_iface incomplete = {0};
            assert(!host.api.publish(&host, OA_SVC_SAVER, 1, &incomplete));
            host.cur_module = host.timers[timer].owner;
            host.timers[timer].cb(host.timers[timer].ud);
            host.cur_module = 0;
            for (int i = 0; i < MAX_HOLDS; i++)
                assert(!host.holds[i].used || strcmp(host.holds[i].name, OA_SVC_SAVER));
            assert(!host.api.unpublish(&host, OA_SVC_SAVER));
        }
        usleep(560000);
        host.cur_module = host.timers[timer].owner;
        host.timers[timer].cb(host.timers[timer].ud);
        host.cur_module = 0;
        assert(!host.timers[timer].active);
        puts("  ok   saver reload/incomplete-provider fallback releases holds; wake keys preserve exit fade");
    }
    host.stop_requested = 1; assert(!oa_host_run(&host));
    close(host.selfpipe[0]); close(host.selfpipe[1]); pthread_mutex_destroy(&host.post_mu);
    char bad_path[256]; snprintf(bad_path, sizeof bad_path, "%s/bad.rgba", asset_dir);
    assert(!unlink(asset_path) && !unlink(bad_path) &&
           !unlink(own_map_path) && !rmdir(asset_dir));
    {
        char gate_file[1024];
        snprintf(gate_file, sizeof gate_file, "%s/oa_safe", gate_dir);
        (void)unlink(gate_file);
        snprintf(gate_file, sizeof gate_file, "%s/oa_bootfail", gate_dir);
        (void)unlink(gate_file);
        snprintf(gate_file, sizeof gate_file, "%s/oa_fail", gate_dir);
        (void)unlink(gate_file);
        snprintf(gate_file, sizeof gate_file, "%s/net.log", gate_dir);
        (void)unlink(gate_file);
        (void)unlink(net_insmod_bin);
        (void)unlink(net_ifconfig_bin);
        (void)unlink(net_dhcp_bin);
        (void)unlink(net_ethmod);
        snprintf(gate_file, sizeof gate_file, "%s/modules", net_proc);
        (void)unlink(gate_file);
        snprintf(gate_file, sizeof gate_file, "%s/class/net/eth0", net_sys);
        (void)rmdir(gate_file);
        snprintf(gate_file, sizeof gate_file, "%s/class/net", net_sys);
        (void)rmdir(gate_file);
        snprintf(gate_file, sizeof gate_file, "%s/class", net_sys);
        (void)rmdir(gate_file);
        (void)rmdir(net_sys);
        (void)rmdir(net_proc);
        snprintf(gate_file, sizeof gate_file, "%s/vendor/modules", gate_dir);
        (void)rmdir(gate_file);
        snprintf(gate_file, sizeof gate_file, "%s/vendor", gate_dir);
        (void)rmdir(gate_file);
        assert(!rmdir(gate_dir));
    }
    return 0;
}
