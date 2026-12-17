/* Connectivity state provider for the Netwerk settings tab
 * (IPMultipleDeviceSettingsDialog). The vendor dialog reads a
 * connectivity object (DemoApp+0x32c: network-type state vt+0x20,
 * device list vt+0xe8/+0x18, availability predicates vt+0x3c/+0x8c/
 * +0x90) and NovoConnectivityConfiguration availability getters.
 * No hardware WiFi backend exists in this tree yet, so state is
 * configuration/settings-driven (network.* keys, falling back to
 * m_selected_network_device / m_wifi_profile_num /
 * m_wake_on_settings); scan/WPS/IP flows remain deferred behind a
 * future HAL. Device filtering mirrors the vendor
 * dialog build: wired excluded in only-wifi mode, wireless/direct
 * excluded when their availability predicates are off. */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "openaurora/module.h"
#include "openaurora/network_bwl.h"
#include "openaurora/services.h"

struct ctx {
    const oa_host_api *api;
    int published;
    int state;
    int devices[16];
    unsigned device_count;
    int wifi_available;
    int any_profile_saved;
    int wps_available;
    int wake_on_enabled;
    int wake_on;
    oa_network_bwl *bwl;
    int hal_ready;
    oa_network_bwl_server *ev_server;
    int wps_state; /* 0 idle, 1 PBC active, 2 PIN active (local-call driven) */
    uint32_t wps_pin;
};

static struct ctx *g_ctx;

static int cfg_int(struct ctx *c, const char *key, int def)
{
    const char *s = c->api->config_get(c->api->priv, key, NULL);
    char *end = NULL;
    long v;
    if (!s || !*s)
        return def;
    v = strtol(s, &end, 0);
    if (*end != '\0' || v < INT_MIN || v > INT_MAX)
        return def;
    return (int)v;
}

static int net_state(void)
{
    return g_ctx ? g_ctx->state : 3;
}

static int net_set_state(int state)
{
    if (!g_ctx || state < 0 || state > 3)
        return -1;
    g_ctx->state = state;
    return 0;
}

static int net_device_count(void)
{
    return g_ctx ? (int)g_ctx->device_count : 0;
}

static int net_device_type(int i)
{
    if (!g_ctx || i < 0 || (unsigned)i >= g_ctx->device_count)
        return -1;
    return g_ctx->devices[i];
}

static int net_wifi_available(void)
{
    return g_ctx ? g_ctx->wifi_available : 0;
}

static int net_any_profile_saved(void)
{
    return g_ctx ? g_ctx->any_profile_saved : 0;
}

static int net_wps_available(void)
{
    return g_ctx ? g_ctx->wps_available : 0;
}

static int net_wake_on_enabled(void)
{
    return g_ctx ? g_ctx->wake_on_enabled : 0;
}

static int net_wake_on(void)
{
    return g_ctx ? g_ctx->wake_on : 0;
}

static int net_set_wake_on(int on)
{
    if (!g_ctx || (on != 0 && on != 1))
        return -1;
    g_ctx->wake_on = on;
    return 0;
}

/* Lazy HAL bring-up mirroring the vendor flow once (Init+Up); the
 * daemon session then serves scan/connect ops. */
static int hal_ensure(struct ctx *c)
{
    int handle = 0, rc;
    if (!c)
        return -ENODEV;
    if (c->hal_ready)
        return 0;
    if (!c->bwl) {
        c->bwl = oa_network_bwl_create();
        if (!c->bwl) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "network hal: create failed (libnpc resolve/client)");
            return -ENODEV;
        }
    }
    rc = oa_network_bwl_init(c->bwl, &handle);
    if (rc != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "network hal: BrcmInit failed (%d)", rc);
        /* acc16: the daemon answered but rejected BrcmInit. Under
         * takeover the persistent privserver may already hold a
         * session from stock Aurora's boot-time init (the firmware
         * pre-sequence is just memset+Init). Probe BwlUp: success
         * means the session is usable; cold-start (our stack first)
         * would take the clean Init path above. */
        if (rc == -EBADMSG) {
            int urc = oa_network_bwl_up(c->bwl);
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "network hal: BwlUp probe after rejected init -> %d", urc);
            if (urc == 0)
                c->hal_ready = 1;
            return urc;
        }
        return rc;
    }
    rc = oa_network_bwl_up(c->bwl);
    if (rc == 0)
        c->hal_ready = 1;
    else
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "network hal: BwlUp failed (%d)", rc);
    return rc;
}

static int net_scan_start(void)
{
    int rc;
    if (!g_ctx)
        return -ENODEV;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_scan(g_ctx->bwl) : rc;
}

static int net_scan_count(unsigned *num_out)
{
    int rc;
    if (!g_ctx || !num_out)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_get_ap_num(g_ctx->bwl, num_out) : rc;
}

static int rssi_desc(const void *a, const void *b)
{
    int32_t ra = *(const int32_t *)a, rb = *(const int32_t *)b;
    return (rb > ra) - (rb < ra);
}

static int net_scan_results(void *buf, size_t len)
{
    unsigned num = 0;
    int rc;
    void *raw;
    size_t need;
    if (!g_ctx || !buf)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    if (rc != 0)
        return rc;
    rc = oa_network_bwl_get_ap_num(g_ctx->bwl, &num);
    if (rc != 0)
        return rc;
    need = (size_t)num * OA_NETWORK_BWL_RECORD_SIZE;
    if (len < need)
        return -ENOSPC;
    if (need == 0)
        return 0;
    raw = malloc(need);
    if (!raw)
        return -ENOMEM;
    rc = oa_network_bwl_get_scan_results(g_ctx->bwl, raw, need);
    if (rc == 0) {
        /* Vendor sorts by descending RSSI before conversion. */
        qsort(raw, num, OA_NETWORK_BWL_RECORD_SIZE, rssi_desc);
        memcpy(buf, raw, need);
    }
    free(raw);
    return rc;
}

static int net_connect_ap(const void *cred132)
{
    int rc;
    if (!g_ctx || !cred132)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_connect(g_ctx->bwl, cred132) : rc;
}

static int net_is_up(int *up_out)
{
    int rc;
    if (!g_ctx || !up_out)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_is_up(g_ctx->bwl, up_out) : rc;
}

static int net_link_status(int *status_out)
{
    int rc;
    if (!g_ctx || !status_out)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_get_link_status(g_ctx->bwl, status_out)
                   : rc;
}

static int net_connected_info(void *buf, size_t len, uint32_t *out_len)
{
    int rc;
    if (!g_ctx || !buf)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0
               ? oa_network_bwl_get_connected_info(g_ctx->bwl, buf, len,
                                                   out_len)
               : rc;
}

static int net_credential(void *buf1, size_t cap1, void *buf2, size_t cap2,
                          uint32_t *len1_out, uint32_t *len2_out)
{
    int rc;
    if (!g_ctx || !buf1 || !buf2)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_get_credential(g_ctx->bwl, buf1, cap1,
                                                   buf2, cap2, len1_out,
                                                   len2_out)
                   : rc;
}

static int net_sup_auth_status(int *status_out)
{
    int rc;
    if (!g_ctx || !status_out)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0
               ? oa_network_bwl_get_sup_auth_status(g_ctx->bwl, status_out)
               : rc;
}

static int net_disconnect(void)
{
    int rc;
    if (!g_ctx)
        return -ENODEV;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_disconnect(g_ctx->bwl) : rc;
}

static int net_is_present(int *present_out, char *name, size_t name_len)
{
    int rc;
    if (!g_ctx || !name)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0
               ? oa_network_bwl_is_present(g_ctx->bwl, present_out, name,
                                           name_len)
               : rc;
}

/* Vendor PIN generation (ICE_WiFi_BRCM_StartWPS type-1 path):
 * 7 random digits + Dijkstra checksum digit. The vendor rejection
 * loop and rand sequence are not reproduced (daemon validates the
 * checksum, so any 7 digits + correct checksum are equivalent). */
static void wps_generate_pin(char out[8])
{
    static int seeded;
    int sum = 0;
    if (!seeded) {
        srand((unsigned)(time(NULL) ^ (long)getpid()));
        seeded = 1;
    }
    /* Vendor rejection loop: first digit must be nonzero. */
    out[0] = '0';
    while (out[0] == '0')
        out[0] = (char)('0' + rand() % 10);
    {
        int d = out[0] - '0';
        sum += 3 * d;
    }
    for (int i = 1; i < 7; i++) {
        int d = rand() % 10;
        out[i] = (char)('0' + d);
        sum += (i % 2 == 0) ? 3 * d : d;
    }
    out[7] = (char)('0' + (10 - sum % 10) % 10);
}

static int net_wps_start(int type, const char *pin, uint32_t *pin_out)
{
    char pin_buf[9], reply[65];
    int rc;
    if (!g_ctx)
        return -ENODEV;
    if (type != 1 && type != 2)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    if (rc != 0)
        return rc;
    /* Vendor BRCM_StartWPS order: WPS_Init (0x2c), then the connect
     * op from the session task (Pb for type 2, Pin for type 1). */
    rc = oa_network_bwl_wps_init(g_ctx->bwl);
    if (rc != 0)
        return rc;
    if (type == 1) {
        /* PIN display mode: generate when no PIN was supplied. */
        const char *use_pin = pin;
        uint32_t pin_int;
        if (!use_pin) {
            char *end = NULL;
            wps_generate_pin(pin_buf);
            pin_buf[8] = '\0';
            pin_int = (uint32_t)strtoul(pin_buf, &end, 10);
            use_pin = pin_buf;
        } else {
            pin_int = (uint32_t)strtoul(use_pin, NULL, 10);
        }
        rc = oa_network_bwl_wps_connect_pin(g_ctx->bwl, "eth1", "", (int)pin_int,
                                            reply, sizeof reply);
        if (rc == 0) {
            g_ctx->wps_state = 2; /* PIN active */
            g_ctx->wps_pin = pin_int;
            if (pin_out)
                *pin_out = pin_int;
        }
        return rc;
    }
    /* type 2: PBC push-button. */
    rc = oa_network_bwl_wps_connect_pb(g_ctx->bwl, "eth1", reply,
                                       sizeof reply);
    if (rc == 0) {
        g_ctx->wps_state = 1; /* PBC active */
        if (pin_out)
            *pin_out = 0;
    }
    return rc;
}

static int net_wps_stop(void)
{
    int rc;
    if (!g_ctx)
        return -ENODEV;
    rc = hal_ensure(g_ctx);
    if (rc == 0)
        rc = oa_network_bwl_wps_abort(g_ctx->bwl);
    if (rc == 0)
        g_ctx->wps_state = 0;
    return rc;
}

static int net_wps_state(void)
{
    return g_ctx ? g_ctx->wps_state : 0;
}

static uint32_t net_wps_last_pin(void)
{
    return g_ctx ? g_ctx->wps_pin : 0;
}

static int net_wps_connect_pb(const char *a, char *out, size_t out_len)
{
    int rc;
    if (!g_ctx || !a || !out)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0 ? oa_network_bwl_wps_connect_pb(g_ctx->bwl, a, out, out_len)
                   : rc;
}

static int net_wps_connect_pin(const char *a, const char *b, int c,
                               char *out, size_t out_len)
{
    int rc;
    if (!g_ctx || !a || !b || !out)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0
               ? oa_network_bwl_wps_connect_pin(g_ctx->bwl, a, b, c, out,
                                                out_len)
               : rc;
}

static int net_set_ap(const void *blob1, uint32_t len1, const void *blob2,
                      uint32_t len2)
{
    int rc;
    if (!g_ctx || !blob1 || !blob2)
        return -EINVAL;
    rc = hal_ensure(g_ctx);
    return rc == 0
               ? oa_network_bwl_set_ap(g_ctx->bwl, blob1, len1, blob2, len2)
               : rc;
}

static int net_register_event(oa_network_event_fn fn, void *ud)
{
    if (!g_ctx)
        return -ENODEV;
    if (g_ctx->ev_server) {
        oa_network_bwl_server_destroy(g_ctx->ev_server);
        g_ctx->ev_server = NULL;
    }
    if (!fn)
        return 0;
    g_ctx->ev_server = oa_network_bwl_server_create(fn, ud);
    return g_ctx->ev_server ? 0 : -ENODEV;
}

static const oa_network_iface g_net = {
    .state = net_state,
    .set_state = net_set_state,
    .device_count = net_device_count,
    .device_type = net_device_type,
    .wifi_available = net_wifi_available,
    .any_profile_saved = net_any_profile_saved,
    .wps_available = net_wps_available,
    .wake_on_enabled = net_wake_on_enabled,
    .wake_on = net_wake_on,
    .set_wake_on = net_set_wake_on,
    .scan_start = net_scan_start,
    .scan_count = net_scan_count,
    .scan_results = net_scan_results,
    .connect_ap = net_connect_ap,
    .is_up = net_is_up,
    .link_status = net_link_status,
    .connected_info = net_connected_info,
    .credential = net_credential,
    .sup_auth_status = net_sup_auth_status,
    .disconnect = net_disconnect,
    .is_present = net_is_present,
    .wps_start = net_wps_start,
    .wps_connect_pb = net_wps_connect_pb,
    .wps_connect_pin = net_wps_connect_pin,
    .set_ap = net_set_ap,
    .register_event = net_register_event,
    .wps_stop = net_wps_stop,
    .wps_state = net_wps_state,
    .wps_last_pin = net_wps_last_pin,
};

static int m_init(const oa_host_api *api, void **out)
{
    struct ctx *c;
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    *out = c;
    return 0;
}

static int cfg_present(struct ctx *c, const char *key)
{
    const char *s = c->api->config_get(c->api->priv, key, NULL);
    return s && *s;
}

static int m_start(void *v)
{
    struct ctx *c = v;
    const char *devs;
    int only_wifi, pred_wireless_ok, pred_direct_ok;
    if (!c || c->published)
        return -1;
    /* State/saved/wake fall back to the settingsDB currents when the
     * matching network.* config keys are absent (dated DB on this set:
     * m_selected_network_device=0, m_wifi_profile_num=1,
     * m_wake_on_settings=1). */
    c->state = cfg_present(c, "network.state")
                   ? cfg_int(c, "network.state", 0)
                   : 0;
    if (c->state < 0 || c->state > 3)
        c->state = 3;
    c->wifi_available = cfg_int(c, "network.wifi_available", 1) != 0;
    c->any_profile_saved = cfg_present(c, "network.any_profile_saved")
                               ? cfg_int(c, "network.any_profile_saved", 0) != 0
                               : 0;
    c->wps_available = cfg_int(c, "network.wps_available", 0) != 0;
    c->wake_on_enabled = cfg_int(c, "network.wake_on_enabled", 0) != 0;
    c->wake_on = cfg_present(c, "network.wake_on")
                     ? cfg_int(c, "network.wake_on", 0) != 0
                     : 0;
    if (c->api->lookup) {
        const oa_settings_iface *s =
            c->api->lookup(c->api->priv, OA_SVC_SETTINGS, 1);
        if (s && s->get_int) {
            int v;
            if (!cfg_present(c, "network.any_profile_saved") &&
                s->get_int("m_wifi_profile_num", &v) == 0)
                c->any_profile_saved = v > 0;
            if (!cfg_present(c, "network.wake_on") &&
                s->get_int("m_wake_on_settings", &v) == 0)
                c->wake_on = v != 0;
            if (!cfg_present(c, "network.state") &&
                s->get_int("m_selected_network_device", &v) == 0 &&
                v >= 0 && v <= 3)
                c->state = v;
        }
        if (s)
            c->api->release(c->api->priv, OA_SVC_SETTINGS);
    }
    only_wifi = cfg_int(c, "network.only_wifi", 0) != 0;
    pred_wireless_ok = cfg_int(c, "network.pred_wireless_ok", 1) != 0;
    pred_direct_ok = cfg_int(c, "network.pred_direct_ok", 1) != 0;
    devs = c->api->config_get(c->api->priv, "network.devices", "1");
    c->device_count = 0;
    if (devs) {
        const char *p = devs;
        while (*p && c->device_count < 16) {
            char *end = NULL;
            long t = strtol(p, &end, 0);
            int include;
            if (end == p)
                break;
            include = (t == 0 && !only_wifi) ||
                      (t == 1 && pred_wireless_ok) ||
                      (t == 2 && pred_direct_ok);
            if (include)
                c->devices[c->device_count++] = (int)t;
            p = end;
            if (*p == ',')
                p++;
        }
    }
    g_ctx = c;
    if (c->api->publish(c->api->priv, OA_SVC_NETWORK, 6, &g_net) != 0) {
        g_ctx = NULL;
        return -1;
    }
    c->published = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "network: state %d, %u device(s), wifi %d (config-driven, no HAL)",
                c->state, c->device_count, c->wifi_available);
    return 0;
}

static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c)
        return 0;
    if (c->published) {
        c->api->release(c->api->priv, OA_SVC_NETWORK);
        c->api->unpublish(c->api->priv, OA_SVC_NETWORK);
        c->published = 0;
    }
    if (c->ev_server) {
        oa_network_bwl_server_destroy(c->ev_server);
        c->ev_server = NULL;
    }
    if (c->bwl) {
        oa_network_bwl_destroy(c->bwl);
        c->bwl = NULL;
        c->hal_ready = 0;
    }
    if (g_ctx == c)
        g_ctx = NULL;
    return 0;
}

static void m_stop(void *v)
{
    (void)m_quiesce(v);
}

static void m_destroy(void *v)
{
    struct ctx *c = v;
    if (g_ctx == c)
        g_ctx = NULL;
    free(c);
}

/* The NPC/BWL client reconnects once on transact failure
 * (network_bwl.c), so a stale session after RAM suspend self-heals
 * on the next operation; nothing to freeze. */
static int m_suspend(void *v) { (void)v; return 0; }
static int m_resume(void *v) { (void)v; return 0; }

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "network",
    .version = "0.1",
    .requires = { "", 0 },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .quiesce = m_quiesce,
    .suspend = m_suspend,
    .resume = m_resume,
};

OA_MODULE_EXPORT(g_module)
