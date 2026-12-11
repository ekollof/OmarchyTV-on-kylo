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

#include "openaurora/module.h"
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
    if (c->api->publish(c->api->priv, OA_SVC_NETWORK, 1, &g_net) != 0) {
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
};

OA_MODULE_EXPORT(g_module)
