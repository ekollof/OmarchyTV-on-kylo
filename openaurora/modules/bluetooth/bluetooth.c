/* Bluetooth state provider for BluetoothDeviceSelectDialog.
 * Vendor flow: dialog reads UserPreferences
 * isBluetoothAudioLinkEnabled/isBluetoothRemoteEnabled and fills its
 * list via EASIBluetoothInterface::getPairedDevices (vt+0x38, mode
 * arg 0 audio / 0x8c remote). No BT HAL exists in this tree yet, so
 * device lists are configuration-driven (bluetooth.paired_audio /
 * bluetooth.paired_remote / bluetooth.discovered, comma-separated
 * names) and connect/disconnect return -ENODEV. */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "openaurora/module.h"
#include "openaurora/services.h"

#define BT_MAX_DEVICES 16
#define BT_NAME_MAX 32

struct ctx {
    const oa_host_api *api;
    int published;
    int audio_enabled;
    int remote_enabled;
    char paired[2][BT_MAX_DEVICES][BT_NAME_MAX];
    unsigned paired_count[2];
    char discovered[BT_MAX_DEVICES][BT_NAME_MAX];
    unsigned discovered_count;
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

static unsigned parse_names(const char *csv, char out[][BT_NAME_MAX],
                            unsigned max)
{
    unsigned n = 0;
    const char *p = csv;
    if (!p)
        return 0;
    while (*p && n < max) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        if (len >= BT_NAME_MAX)
            len = BT_NAME_MAX - 1;
        memcpy(out[n], p, len);
        out[n][len] = '\0';
        n++;
        if (!comma)
            break;
        p = comma + 1;
    }
    return n;
}

static int bt_audio_enabled(void)
{
    return g_ctx ? g_ctx->audio_enabled : 0;
}

static int bt_set_audio_enabled(int on)
{
    if (!g_ctx || (on != 0 && on != 1))
        return -1;
    g_ctx->audio_enabled = on;
    return 0;
}

static int bt_remote_enabled(void)
{
    return g_ctx ? g_ctx->remote_enabled : 0;
}

static int bt_set_remote_enabled(int on)
{
    if (!g_ctx || (on != 0 && on != 1))
        return -1;
    g_ctx->remote_enabled = on;
    return 0;
}

static int bt_paired_count(int mode)
{
    if (!g_ctx || (mode != 0 && mode != 1))
        return -1;
    return (int)g_ctx->paired_count[mode];
}

static int bt_paired_name(int mode, int i, char *buf, size_t len)
{
    const char *src;
    size_t n;
    if (!g_ctx || !buf || (mode != 0 && mode != 1) || i < 0 ||
        (unsigned)i >= g_ctx->paired_count[mode])
        return -1;
    src = g_ctx->paired[mode][i];
    n = strlen(src);
    if (n >= len)
        n = len - 1;
    memcpy(buf, src, n);
    buf[n] = '\0';
    return 0;
}

static int bt_discovered_count(void)
{
    return g_ctx ? (int)g_ctx->discovered_count : 0;
}

static int bt_discovered_name(int i, char *buf, size_t len)
{
    const char *src;
    size_t n;
    if (!g_ctx || !buf || i < 0 ||
        (unsigned)i >= g_ctx->discovered_count)
        return -1;
    src = g_ctx->discovered[i];
    n = strlen(src);
    if (n >= len)
        n = len - 1;
    memcpy(buf, src, n);
    buf[n] = '\0';
    return 0;
}

static int bt_connect(int mode, int i)
{
    (void)mode;
    (void)i;
    return -ENODEV; /* no EASI BT HAL yet */
}

static int bt_disconnect(int mode, int i)
{
    (void)mode;
    (void)i;
    return -ENODEV;
}

static const oa_bluetooth_iface g_bt = {
    .audio_link_enabled = bt_audio_enabled,
    .set_audio_link_enabled = bt_set_audio_enabled,
    .remote_enabled = bt_remote_enabled,
    .set_remote_enabled = bt_set_remote_enabled,
    .paired_count = bt_paired_count,
    .paired_name = bt_paired_name,
    .discovered_count = bt_discovered_count,
    .discovered_name = bt_discovered_name,
    .connect = bt_connect,
    .disconnect = bt_disconnect,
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

static int m_start(void *v)
{
    struct ctx *c = v;
    if (!c || c->published)
        return -1;
    /* Dated DB: m_bluetooth_audio_link_enabled=0. */
    c->audio_enabled = cfg_int(c, "bluetooth.audio_enabled", 0) != 0;
    c->remote_enabled = cfg_int(c, "bluetooth.remote_enabled", 0) != 0;
    c->paired_count[0] = parse_names(
        c->api->config_get(c->api->priv, "bluetooth.paired_audio", ""),
        c->paired[0], BT_MAX_DEVICES);
    c->paired_count[1] = parse_names(
        c->api->config_get(c->api->priv, "bluetooth.paired_remote", ""),
        c->paired[1], BT_MAX_DEVICES);
    c->discovered_count = parse_names(
        c->api->config_get(c->api->priv, "bluetooth.discovered", ""),
        c->discovered, BT_MAX_DEVICES);
    g_ctx = c;
    if (c->api->publish(c->api->priv, OA_SVC_BLUETOOTH, 1, &g_bt) != 0) {
        g_ctx = NULL;
        return -1;
    }
    c->published = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "bluetooth: audio %d remote %d, paired %u/%u, discovered %u (config-driven, no HAL)",
                c->audio_enabled, c->remote_enabled, c->paired_count[0],
                c->paired_count[1], c->discovered_count);
    return 0;
}

static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c)
        return 0;
    if (c->published) {
        c->api->release(c->api->priv, OA_SVC_BLUETOOTH);
        c->api->unpublish(c->api->priv, OA_SVC_BLUETOOTH);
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
    .name = "bluetooth",
    .version = "0.1",
    .requires = { "", 0 },
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .quiesce = m_quiesce,
};

OA_MODULE_EXPORT(g_module)
