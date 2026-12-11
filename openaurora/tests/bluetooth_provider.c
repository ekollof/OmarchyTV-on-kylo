/* Bluetooth provider: config parse, enabled prefs, device lists,
 * setters, publish lifecycle. Fake host API, no HAL. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/module.h"
#include "openaurora/services.h"

extern const oa_module *oa_module_entry(void);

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

    void *ctx = NULL;
    const oa_module *m = oa_module_entry();
    assert(m && m->init(&api, &ctx) == 0 && ctx);
    assert(m->start(ctx) == 0);
    assert(published_iface && published_version == 1);
    const oa_bluetooth_iface *bt = published_iface;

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

    assert(m->quiesce(ctx) == 0);
    assert(!published_iface);
    m->stop(ctx);
    m->destroy(ctx);

    /* Defaults: both disabled (dated DB audio link 0), empty lists. */
    memset(cfg_keys, 0, sizeof cfg_keys);
    ctx = NULL;
    assert(m->init(&api, &ctx) == 0 && ctx);
    assert(m->start(ctx) == 0);
    bt = published_iface;
    assert(bt && bt->audio_link_enabled() == 0 &&
           bt->remote_enabled() == 0);
    assert(bt->paired_count(0) == 0 && bt->discovered_count() == 0);
    m->stop(ctx);
    m->destroy(ctx);

    puts("ok bluetooth provider: prefs, lists, setters, lifecycle");
    return 0;
}
