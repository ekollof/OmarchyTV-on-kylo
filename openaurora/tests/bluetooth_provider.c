/* Bluetooth provider: config parse, enabled prefs, device lists,
 * setters, publish lifecycle. Fake host API, no HAL. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/module.h"
#include "openaurora/services.h"

extern const oa_module *oa_module_entry(void);

/* Fake libbsa: records DiscStart param (mode + callback slot). */
static uint8_t g_disc_param[64];
static int g_bond_calls, g_av_calls, g_hh_calls;
static void fake_init(void *p) { memset(p, 0, 256); }
void BSA_MgtOpenInit(void *p) { fake_init(p); }
int BSA_MgtOpen(void *p) { (void)p; return 0; }
void BSA_OpsEnableInit(void *p) { fake_init(p); }
int BSA_OpsEnable(void *p) { (void)p; return 0; }
void BSA_DiscStartInit(void *p) { fake_init(p); }
int BSA_DiscStart(void *p) { memcpy(g_disc_param, p, sizeof g_disc_param); return 0; }
void BSA_DiscAbortInit(void *p) { fake_init(p); }
int BSA_DiscAbort(void *p) { (void)p; return 0; }
void BSA_SecBondInit(void *p) { fake_init(p); }
int BSA_SecBond(void *p) { (void)p; g_bond_calls++; return 0; }
void BSA_AvOpenInit(void *p) { fake_init(p); }
int BSA_AvOpen(void *p) { (void)p; g_av_calls++; return 0; }
void BSA_HhOpenInit(void *p) { fake_init(p); }
int BSA_HhOpen(void *p) { (void)p; g_hh_calls++; return 0; }
static int g_close_calls;
void BSA_AvCloseInit(void *p) { fake_init(p); }
int BSA_AvClose(void *p) { (void)p; g_close_calls++; return 0; }
void BSA_HhCloseInit(void *p) { fake_init(p); }
int BSA_HhClose(void *p) { (void)p; g_close_calls++; return 0; }
void BSA_SecRemoveDeviceInit(void *p) { fake_init(p); }
int BSA_SecRemoveDevice(void *p) { (void)p; g_close_calls++; return 0; }
void BSA_HhRemoveDevInit(void *p) { fake_init(p); }
int BSA_HhRemoveDev(void *p) { (void)p; g_close_calls++; return 0; }

static const void *published_iface;
static int published_version;
static const char *cfg_values[16];
static const char *cfg_keys[16];

static const char *fake_config(void *priv, const char *key, const char *def)
{
    (void)priv;
    for (int i = 0; cfg_keys[i]; i++)
        if (!strcmp(cfg_keys[i], key))
            return cfg_values[i];
    return def;
}

static void fake_log(void *priv, int level, const char *fmt, ...)
{
    (void)priv;
    (void)level;
    (void)fmt;
}

static int fake_publish(void *priv, const char *name, uint32_t version,
                        const void *iface)
{
    (void)priv;
    assert(!strcmp(name, OA_SVC_BLUETOOTH));
    published_version = (int)version;
    published_iface = iface;
    return 0;
}

static int fake_unpublish(void *priv, const char *name)
{
    (void)priv;
    assert(!strcmp(name, OA_SVC_BLUETOOTH));
    published_iface = NULL;
    return 0;
}

static void fake_release(void *priv, const char *name)
{
    (void)priv;
    assert(!strcmp(name, OA_SVC_BLUETOOTH));
}

static const oa_host_api api = {
    .size = sizeof(oa_host_api), .abi = OA_ABI_VERSION,
    .log = fake_log, .config_get = fake_config,
    .publish = fake_publish, .unpublish = fake_unpublish,
    .release = fake_release,
};

static void set_cfg(const char *key, const char *value, int idx)
{
    cfg_keys[idx] = key;
    cfg_values[idx] = value;
}

int main(void)
{
    set_cfg("bluetooth.audio_enabled", "1", 0);
    set_cfg("bluetooth.paired_audio", "LivingRoom Speaker,Headphones", 1);
    set_cfg("bluetooth.paired_remote", "TV Remote", 2);
    set_cfg("bluetooth.discovered", "NearDevice", 3);
    set_cfg("bluetooth.paired_db", "/tmp/opencode/bt-provider-db.xml", 4);
    remove("/tmp/opencode/bt-provider-db.xml");

    void *ctx = NULL;
    const oa_module *m = oa_module_entry();
    assert(m && m->init(&api, &ctx) == 0 && ctx);
    assert(m->start(ctx) == 0);
    assert(published_iface && published_version == 2);
    const oa_bluetooth_iface_v2 *bt2 = published_iface;
    const oa_bluetooth_iface *bt = &bt2->base;

    assert(bt->audio_link_enabled() == 1);
    assert(bt->remote_enabled() == 0);
    assert(bt->set_remote_enabled(1) == 0 && bt->remote_enabled() == 1);
    assert(bt->set_audio_link_enabled(2) == -1 &&
           bt->audio_link_enabled() == 1);
    assert(bt->paired_count(0) == 2 && bt->paired_count(1) == 1);
    assert(bt->paired_count(2) == -1);
    char name[32];
    assert(bt->paired_name(0, 0, name, sizeof name) == 0 &&
           !strcmp(name, "LivingRoom Speaker"));
    assert(bt->paired_name(0, 1, name, sizeof name) == 0 &&
           !strcmp(name, "Headphones"));
    assert(bt->paired_name(0, 2, name, sizeof name) == -1);
    assert(bt->paired_name(1, 0, name, sizeof name) == 0 &&
           !strcmp(name, "TV Remote"));
    assert(bt->discovered_count() == 1);
    assert(bt->discovered_name(0, name, sizeof name) == 0 &&
           !strcmp(name, "NearDevice"));
    assert(bt->connect(0, 0) == -ENODEV);
    assert(bt->disconnect(0, 0) == -ENODEV);

    /* v2 HAL flow: discovery clears config list, BSA callback fills
     * it, pair bonds by address, connect opens AV/HID by mode. */
    assert(bt2->start_discovery(1) == 0);
    assert(bt->discovered_count() == 0);
    {
        int mode = 0;
        void (*cb)(int, const uint8_t *) = NULL;
        uint8_t rec[0x118];
        memcpy(&mode, g_disc_param, 4);
        /* DiscStart word0 = inquiry duration; bsa_server accepts
         * only 1..48 (acc18: 0 and 0x8c both -> status 200). Stock
         * COD/AI discovery uses 20. */
        assert(mode == 20);
        memcpy(&cb, g_disc_param + 4, sizeof cb);
        assert(cb != NULL);
        memset(rec, 0, sizeof rec);
        rec[0] = 0xaa; rec[1] = 0xbb;
        memcpy(rec + 9, "RemoteX", 8);
        cb(0, rec);
        assert(bt->discovered_count() == 1);
        assert(bt->discovered_name(0, name, sizeof name) == 0 &&
               !strcmp(name, "RemoteX"));
        assert(bt2->pair_discovered(0) == 0 && g_bond_calls == 1);
        assert(bt->paired_count(1) == 2);
        assert(bt->paired_name(1, 1, name, sizeof name) == 0 &&
               !strcmp(name, "RemoteX"));
        assert(bt->connect(1, 1) == 0 && g_hh_calls == 1);
        assert(bt->disconnect(1, 1) == 0 && g_close_calls == 2); /* HhClose+SecRemove */
        /* Pairing persisted the device in vendor XML format. */
        {
            FILE *f = fopen("/tmp/opencode/bt-provider-db.xml", "r");
            char content[2048];
            size_t len;
            assert(f);
            len = fread(content, 1, sizeof content - 1, f);
            content[len] = '\0';
            fclose(f);
            assert(strstr(content, "<bt_devices>") != NULL);
            assert(strstr(content, "<device_name>RemoteX</device_name>") != NULL);
            assert(strstr(content, "<bd_addr>AA:BB:") != NULL);
            remove("/tmp/opencode/bt-provider-db.xml");
        }
        cb(1, NULL); /* discovery complete: no state change */
        assert(bt->discovered_count() == 1);
    }
    assert(bt2->stop_discovery() == 0);
    assert(bt2->start_discovery(2) == -EINVAL);
    assert(bt2->pair_discovered(9) == -ENODEV);

    assert(m->quiesce(ctx) == 0);
    assert(!published_iface);
    m->stop(ctx);
    m->destroy(ctx);

    /* Defaults: both disabled (dated DB audio link 0), empty lists. */
    memset(cfg_keys, 0, sizeof cfg_keys);
    ctx = NULL;
    assert(m->init(&api, &ctx) == 0 && ctx);
    assert(m->start(ctx) == 0);
    bt = &((const oa_bluetooth_iface_v2 *)published_iface)->base;
    assert(bt && bt->audio_link_enabled() == 0 &&
           bt->remote_enabled() == 0);
    assert(bt->paired_count(0) == 0 && bt->discovered_count() == 0);
    m->stop(ctx);
    m->destroy(ctx);

    puts("ok bluetooth provider: prefs, lists, setters, lifecycle");
    return 0;
}
