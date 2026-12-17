/* Bluetooth state provider for BluetoothDeviceSelectDialog.
 * Vendor flow: dialog reads UserPreferences
 * isBluetoothAudioLinkEnabled/isBluetoothRemoteEnabled and fills its
 * list via EASIBluetoothInterface::getPairedDevices (vt+0x38, mode
 * arg 0 audio / 0x8c remote). Device lists start configuration-driven
 * (bluetooth.paired_audio / bluetooth.paired_remote /
 * bluetooth.discovered, comma-separated names); the v2 surface drives
 * the libbsa HAL (common/bluetooth_hal.c): discovery clears and
 * refills the discovered list from BSA callbacks, pair_discovered
 * bonds by address, connect uses AV/HID open when a paired address
 * is known; disconnect closes AV/HID when a paired address is known. */
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "openaurora/bluetooth_db.h"
#include "openaurora/bluetooth_hal.h"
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
    uint8_t paired_addr[2][BT_MAX_DEVICES][6];
    unsigned char paired_has_addr[2][BT_MAX_DEVICES];
    uint8_t paired_cod[2][BT_MAX_DEVICES][3];
    char discovered[BT_MAX_DEVICES][BT_NAME_MAX];
    unsigned discovered_count;
    uint8_t discovered_addr[BT_MAX_DEVICES][6];
    unsigned char discovered_has_addr[BT_MAX_DEVICES];
    uint8_t discovered_cod[BT_MAX_DEVICES][3];
    oa_bluetooth_hal *hal;
    int disc_mode;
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

static int hal_ensure(struct ctx *c)
{
    const char *path;
    if (c->hal)
        return 0;
    path = c->api->config_get(c->api->priv, "bluetooth.libbsa", NULL);
    int rc = oa_bluetooth_hal_open(&c->hal, path);
    if (rc != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "bluetooth hal: open failed (%d) path=%s",
                    rc, path ? path : "(default libbsa.so)");
    return rc;
}

static void bt_disc_cb(int status, const oa_bt_device *dev, void *ud)
{
    struct ctx *c = ud;
    unsigned n;
    size_t len;
    if (!c || status != 0 || !dev)
        return; /* status 1 = discovery complete */
    if (c->discovered_count >= BT_MAX_DEVICES)
        return;
    n = c->discovered_count++;
    len = strlen(dev->name);
    if (len >= BT_NAME_MAX)
        len = BT_NAME_MAX - 1;
    memcpy(c->discovered[n], dev->name, len);
    c->discovered[n][len] = '\0';
    memcpy(c->discovered_addr[n], dev->addr, 6);
    c->discovered_has_addr[n] = 1;
    memcpy(c->discovered_cod[n], dev->cod, 3);
}

static const char *db_path(struct ctx *c)
{
    const char *p = c->api->config_get(c->api->priv,
                                       "bluetooth.paired_db", NULL);
    return (p && *p) ? p : "/conf/BTPairedDevicesDB.xml";
}

/* Persist the merged paired lists (addr-known entries only, deduped
 * by address) in vendor XML format. */
static void db_save(struct ctx *c)
{
    oa_bt_db_entry entries[BT_MAX_DEVICES * 2];
    unsigned n = 0;
    int mode, rc;
    for (mode = 0; mode < 2; mode++) {
        unsigned i, j;
        for (i = 0; i < c->paired_count[mode]; i++) {
            int dup = 0;
            if (!c->paired_has_addr[mode][i])
                continue;
            for (j = 0; j < n; j++)
                if (!memcmp(entries[j].addr, c->paired_addr[mode][i], 6))
                    dup = 1;
            if (dup || n >= sizeof entries / sizeof entries[0])
                continue;
            memset(&entries[n], 0, sizeof entries[n]);
            memcpy(entries[n].addr, c->paired_addr[mode][i], 6);
            memcpy(entries[n].name, c->paired[mode][i], BT_NAME_MAX - 1);
            memcpy(entries[n].cod, c->paired_cod[mode][i], 3);
            n++;
        }
    }
    rc = oa_bt_db_save(db_path(c), entries, n);
    if (rc != 0)
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "bluetooth paired DB save to %s failed (%d)",
                    db_path(c), rc);
}

static int bt_connect(int mode, int i)
{
    struct ctx *c = g_ctx;
    if (!c || (mode != 0 && mode != 1) || i < 0 ||
        (unsigned)i >= c->paired_count[mode] ||
        !c->paired_has_addr[mode][i])
        return -ENODEV;
    if (hal_ensure(c) != 0)
        return -ENODEV;
    if (mode == 0) /* AV device: vendor byte+6 is the entry type byte,
                      unknown from config/HAL lists; use 0. */
        return oa_bluetooth_hal_av_open(c->hal, c->paired_addr[mode][i], 0);
    return oa_bluetooth_hal_hh_open(c->hal, c->paired_addr[mode][i], 0, 0);
}

static int bt_disconnect(int mode, int i)
{
    struct ctx *c = g_ctx;
    if (!c || (mode != 0 && mode != 1) || i < 0 ||
        (unsigned)i >= c->paired_count[mode] ||
        !c->paired_has_addr[mode][i])
        return -ENODEV;
    if (hal_ensure(c) != 0)
        return -ENODEV;
    if (mode == 0) /* AV: same entry byte av_open used (0) */
        return oa_bluetooth_hal_av_close(c->hal, 0);
    return oa_bluetooth_hal_hh_close(c->hal, c->paired_addr[mode][i], 0);
}

static int bt_start_discovery(int mode)
{
    struct ctx *c = g_ctx;
    int rc;
    if (!c || (mode != 0 && mode != 1))
        return -EINVAL;
    rc = hal_ensure(c);
    if (rc != 0)
        return -ENODEV;
    /* Vendor: clearDiscoveredDevicesDB before BSA_DiscStart. */
    c->discovered_count = 0;
    memset(c->discovered_has_addr, 0, sizeof c->discovered_has_addr);
    c->disc_mode = mode;
    /* BSA_DiscStart word0 is the inquiry duration: bsa_server accepts
     * only 1..48 (0 or >48 -> status 200; acc18 proved 0 and 0x8c both
     * rejected). The old 0/0x8c mapping was misapplied from
     * getPairedDevices. Stock COD/AI discovery uses word0=0x14 (20);
     * the plain-path UI value is vtable-dispatched and unrecovered,
     * so both UI modes use the stock constant 20 for now. */
    return oa_bluetooth_hal_start_discovery(c->hal, 20, bt_disc_cb, c);
}

static int bt_stop_discovery(void)
{
    struct ctx *c = g_ctx;
    if (!c || !c->hal)
        return -ENODEV;
    return oa_bluetooth_hal_stop_discovery(c->hal);
}

static int bt_pair_discovered(int i)
{
    struct ctx *c = g_ctx;
    unsigned n, len;
    int rc;
    if (!c || i < 0 || (unsigned)i >= c->discovered_count ||
        !c->discovered_has_addr[i])
        return -ENODEV;
    if (hal_ensure(c) != 0)
        return -ENODEV;
    rc = oa_bluetooth_hal_sec_bond(c->hal, c->discovered_addr[i]);
    if (rc != 0)
        return rc;
    if (c->paired_count[c->disc_mode] < BT_MAX_DEVICES) {
        n = c->paired_count[c->disc_mode]++;
        len = strlen(c->discovered[i]);
        if (len >= BT_NAME_MAX)
            len = BT_NAME_MAX - 1;
        memcpy(c->paired[c->disc_mode][n], c->discovered[i], len);
        c->paired[c->disc_mode][n][len] = '\0';
        memcpy(c->paired_addr[c->disc_mode][n], c->discovered_addr[i], 6);
        c->paired_has_addr[c->disc_mode][n] = 1;
        memcpy(c->paired_cod[c->disc_mode][n], c->discovered_cod[i], 3);
    }
    db_save(c); /* vendor writes the paired DB on bond */
    return 0;
}

static const oa_bluetooth_iface_v2 g_bt = {
    .base = {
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
    },
    .start_discovery = bt_start_discovery,
    .stop_discovery = bt_stop_discovery,
    .pair_discovered = bt_pair_discovered,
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
    {
        /* Vendor paired DB (/conf/BTPairedDevicesDB.xml) wins over the
         * config CSV seeds when it holds entries; split by the vendor
         * mode predicate (0 audio / 0x8c remote). */
        oa_bt_db_entry db[OA_BT_DB_MAX];
        int n = oa_bt_db_load(db_path(c), db, OA_BT_DB_MAX);
        int loaded = 0;
        if (n > 0) {
            int i, mode;
            for (i = 0; i < n; i++) {
                for (mode = 0; mode < 2; mode++) {
                    unsigned slot;
                    if (!oa_bt_db_matches_mode(db[i].cod,
                                                mode == 0 ? 0 : 0x8c))
                        continue;
                    if (c->paired_count[mode] >= BT_MAX_DEVICES)
                        continue;
                    slot = c->paired_count[mode]++;
                    memset(c->paired[mode][slot], 0, BT_NAME_MAX);
                    memcpy(c->paired[mode][slot], db[i].name, BT_NAME_MAX - 1);
                    memcpy(c->paired_addr[mode][slot], db[i].addr, 6);
                    c->paired_has_addr[mode][slot] = 1;
                    memcpy(c->paired_cod[mode][slot], db[i].cod, 3);
                    loaded = 1;
                }
            }
        }
        if (!loaded) {
            c->paired_count[0] = parse_names(
                c->api->config_get(c->api->priv, "bluetooth.paired_audio", ""),
                c->paired[0], BT_MAX_DEVICES);
            c->paired_count[1] = parse_names(
                c->api->config_get(c->api->priv,
                                   "bluetooth.paired_remote", ""),
                c->paired[1], BT_MAX_DEVICES);
        }
    }
    c->discovered_count = parse_names(
        c->api->config_get(c->api->priv, "bluetooth.discovered", ""),
        c->discovered, BT_MAX_DEVICES);
    g_ctx = c;
    if (c->api->publish(c->api->priv, OA_SVC_BLUETOOTH, 2, &g_bt) != 0) {
        g_ctx = NULL;
        return -1;
    }
    c->published = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "bluetooth: audio %d remote %d, paired %u/%u, discovered %u config; libbsa HAL lazy",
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
    if (c->hal) {
        oa_bluetooth_hal_close(c->hal);
        c->hal = NULL;
    }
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

/* libbsa HAL state is re-derived per operation (lazy init in the
 * HAL wrapper); no held session needs freezing across RAM suspend. */
static int m_suspend(void *v) { (void)v; return 0; }
static int m_resume(void *v) { (void)v; return 0; }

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
    .suspend = m_suspend,
    .resume = m_resume,
};

OA_MODULE_EXPORT(g_module)
