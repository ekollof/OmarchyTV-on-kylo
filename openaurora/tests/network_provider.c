/* Network provider module: config-driven state/devices, filtering,
 * setters, publish lifecycle. Fake host API, no HAL. */
#include <assert.h>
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
    assert(!strcmp(name, OA_SVC_NETWORK));
    published_version = (int)version;
    published_iface = iface;
    return 0;
}

static int fake_unpublish(void *priv, const char *name)
{
    (void)priv;
    assert(!strcmp(name, OA_SVC_NETWORK));
    published_iface = NULL;
    return 0;
}

static void fake_release(void *priv, const char *name)
{
    (void)priv;
    assert(!strcmp(name, OA_SVC_NETWORK));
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
    /* devices "0,1,2" with only_wifi on and wireless pred off: only the
     * wifi-direct device survives filtering. */
    set_cfg("network.state", "2", 0);
    set_cfg("network.devices", "0,1,2", 1);
    set_cfg("network.only_wifi", "1", 2);
    set_cfg("network.pred_wireless_ok", "0", 3);
    set_cfg("network.wake_on_enabled", "1", 4);
    set_cfg("network.wake_on", "1", 5);
    set_cfg("network.any_profile_saved", "1", 6);

    void *ctx = NULL;
    const oa_module *m = oa_module_entry();
    assert(m && m->init(&api, &ctx) == 0 && ctx);
    assert(m->start(ctx) == 0);
    assert(published_iface && published_version == 2);
    const oa_network_iface *net = published_iface;

    assert(net->state() == 2);
    assert(net->set_state(3) == 0 && net->state() == 3);
    assert(net->set_state(4) == -1 && net->state() == 3);
    assert(net->set_state(-1) == -1);
    assert(net->device_count() == 1);
    assert(net->device_type(0) == 2);
    assert(net->device_type(1) == -1);
    assert(net->device_type(-1) == -1);
    assert(net->wifi_available() == 1);
    assert(net->any_profile_saved() == 1);
    assert(net->wps_available() == 0);
    assert(net->wake_on_enabled() == 1);
    assert(net->wake_on() == 1);
    assert(net->set_wake_on(0) == 0 && net->wake_on() == 0);
    assert(net->set_wake_on(2) == -1 && net->wake_on() == 0);

    assert(m->quiesce(ctx) == 0);
    assert(!published_iface);
    m->stop(ctx);
    m->destroy(ctx);

    /* Defaults (no config, no settings service): state 0 (wired,
     * the dated m_selected_network_device value), one wireless
     * device included, wifi available, nothing saved. */
    memset(cfg_keys, 0, sizeof cfg_keys);
    ctx = NULL;
    assert(m->init(&api, &ctx) == 0 && ctx);
    assert(m->start(ctx) == 0);
    net = published_iface;
    assert(net && net->state() == 0);
    assert(net->any_profile_saved() == 0 && net->wake_on() == 0);
    assert(net->device_count() == 1 && net->device_type(0) == 1);
    assert(net->wifi_available() == 1);
    m->stop(ctx);
    m->destroy(ctx);

    puts("ok network provider: config state/devices/filter, setters, lifecycle");
    return 0;
}
