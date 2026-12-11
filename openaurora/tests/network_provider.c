/* Network provider module: config-driven state/devices, filtering,
 * setters, publish lifecycle. Fake host API, no HAL. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/module.h"
#include "openaurora/services.h"

extern const oa_module *oa_module_entry(void);

/* Fake libnpc (NPCParam byte semantics + cmd-aware transact replies)
 * so the provider's HAL session paths run offline. */
#include <stdint.h>
#include <stdlib.h>

struct fake_param {
    unsigned char *data;
    uint32_t size, pos, cap, x;
};

static uint32_t f_align4(uint32_t n)
{
    return (n + 3) & ~3u;
}

static unsigned char *f_write_inplace(struct fake_param *p, uint32_t n)
{
    uint32_t a = f_align4(n);
    if (p->size + a > p->cap) {
        uint32_t nc = (p->size + a) * 3 / 2;
        unsigned char *nd;
        if (nc < 64)
            nc = 64;
        nd = realloc(p->data, nc);
        if (!nd)
            return NULL;
        memset(nd + p->cap, 0, nc - p->cap);
        p->data = nd;
        p->cap = nc;
    }
    unsigned char *ptr = p->data + p->size;
    p->size += a;
    return ptr;
}

static unsigned char *f_read_inplace(struct fake_param *p, uint32_t n)
{
    uint32_t a = f_align4(n);
    if (p->pos + a > p->size)
        return NULL;
    unsigned char *ptr = p->data + p->pos;
    p->pos += a;
    return ptr;
}

void f_param_ctor(void *self) __asm__("_ZN8NPCParamC1Ev");
void f_param_ctor(void *self)
{
    memset(self, 0, sizeof(struct fake_param));
}

void f_param_dtor(void *self) __asm__("_ZN8NPCParamD1Ev");
void f_param_dtor(void *self)
{
    struct fake_param *p = self;
    free(p->data);
    memset(self, 0, sizeof(struct fake_param));
}

int f_write_cstring(void *self, const char *s)
    __asm__("_ZN8NPCParam12writeCStringEPKc");
int f_write_cstring(void *self, const char *s)
{
    struct fake_param *p = self;
    size_t n = strlen(s) + 1;
    unsigned char *d = f_write_inplace(p, (uint32_t)n);
    if (!d)
        return -1;
    memcpy(d, s, n);
    return 0;
}

int f_write_int32(void *self, int v) __asm__("_ZN8NPCParam10writeInt32Ei");
int f_write_int32(void *self, int v)
{
    struct fake_param *p = self;
    unsigned char *d = f_write_inplace(p, 4);
    if (!d)
        return -1;
    memcpy(d, &v, 4);
    return 0;
}

int f_write(void *self, const void *src, uint32_t n)
    __asm__("_ZN8NPCParam5writeEPKvj");
int f_write(void *self, const void *src, uint32_t n)
{
    struct fake_param *p = self;
    unsigned char *d = f_write_inplace(p, n);
    if (!d)
        return -1;
    memcpy(d, src, n);
    return 0;
}

const char *f_read_cstring(void *self) __asm__("_ZN8NPCParam11readCStringEv");
const char *f_read_cstring(void *self)
{
    struct fake_param *p = self;
    const char *s = (const char *)(p->data + p->pos);
    if (!f_read_inplace(p, (uint32_t)strlen(s) + 1))
        return "";
    return s;
}

int f_read_int32(void *self) __asm__("_ZN8NPCParam9readInt32Ev");
int f_read_int32(void *self)
{
    struct fake_param *p = self;
    unsigned char *src = f_read_inplace(p, 4);
    int v = 0;
    if (src)
        memcpy(&v, src, 4);
    return v;
}

int f_read(void *self, void *dst, uint32_t n) __asm__("_ZN8NPCParam4readEPvj");
int f_read(void *self, void *dst, uint32_t n)
{
    struct fake_param *p = self;
    unsigned char *src = f_read_inplace(p, n);
    if (!src)
        return -1;
    memcpy(dst, src, n);
    return 0;
}

void f_client_ctor(void *self, const char *name, uint32_t id)
    __asm__("_ZN18NPCClientInterfaceC2EPKcj");
void f_client_ctor(void *self, const char *name, uint32_t id)
{
    (void)name;
    (void)id;
    memset(self, 0, 256);
}

int f_client_is_valid(void *self) __asm__("_ZN18NPCClientInterface7isValidEv");
int f_client_is_valid(void *self)
{
    (void)self;
    return 1;
}

static void f_reply_begin(struct fake_param *rp, const char *s, int a, int b,
                          int nints)
{
    uint32_t off = 0;
    free(rp->data);
    rp->data = calloc(1, 64);
    rp->cap = 64;
    rp->pos = 0;
    if (s) {
        size_t len = strlen(s) + 1;
        memcpy(rp->data + off, s, len);
        off += f_align4((uint32_t)len);
    }
    if (nints > 0) {
        memcpy(rp->data + off, &a, 4);
        off += 4;
    }
    if (nints > 1) {
        memcpy(rp->data + off, &b, 4);
        off += 4;
    }
    rp->size = off;
}

int f_transact(void *self, uint32_t cmd, void *req, void *rep, uint32_t flags)
    __asm__("_ZN18NPCClientInterface8transactEjR8NPCParamPS0_j");
int f_transact(void *self, uint32_t cmd, void *req, void *rep, uint32_t flags)
{
    struct fake_param *rp = rep;
    (void)self;
    (void)req;
    (void)flags;
    switch (cmd) {
    case 0x15: /* Init: CString, status, handle */
        f_reply_begin(rp, "OK", 0, 77, 2);
        break;
    case 0x16: /* Up */
        f_reply_begin(rp, "OK", 0, 0, 1);
        break;
    case 0x2f: /* WpsStart: status, pin */
        f_reply_begin(rp, NULL, 0, 4242, 2);
        break;
    case 0x2c: /* WpsInit: status */
        f_reply_begin(rp, NULL, 0, 0, 1);
        break;
    case 0x25: /* WpsConnectByPb: status + CString */
    case 0x26: /* WpsConnectByPin: status + CString */
        f_reply_begin(rp, "OK", 0, 0, 1);
        /* reply layout for connect ops is Int32 then CString: rebuild */
        {
            int zero = 0;
            memset(rp->data, 0, rp->cap);
            memcpy(rp->data, &zero, 4);
            memcpy(rp->data + 4, "OK", 3);
            rp->size = 8;
            rp->pos = 0;
        }
        break;
    case 0x24: /* WpsAbort: status */
        f_reply_begin(rp, NULL, 0, 0, 1);
        break;
    default:
        f_reply_begin(rp, NULL, 0, 0, 1);
        break;
    }
    return 0;
}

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
    assert(published_iface && published_version == 6);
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

    /* WPS session (fake libnpc): type 1 generates a PIN (Dijkstra
     * checksum verified below), type 2 is PBC; stop aborts to idle. */
    assert(net->wps_state() == 0 && net->wps_last_pin() == 0);
    {
        uint32_t pin = 0;
        assert(net->wps_start(1, NULL, &pin) == 0);
        assert(net->wps_state() == 2 && net->wps_last_pin() == pin &&
               pin >= 1000000u);
        {
            char digits[16];
            int sum = 0;
            snprintf(digits, sizeof digits, "%08u", pin);
            for (int i = 0; i < 7; i++) {
                int d = digits[i] - '0';
                sum += (i % 2 == 0) ? 3 * d : d;
            }
            assert(digits[7] - '0' == (10 - sum % 10) % 10);
        }
        assert(net->wps_stop() == 0 && net->wps_state() == 0);
        assert(net->wps_start(2, NULL, &pin) == 0);
        assert(net->wps_state() == 1);
        assert(net->wps_stop() == 0 && net->wps_state() == 0);
        assert(net->wps_start(9, NULL, &pin) == -EINVAL);
    }

    m->stop(ctx);
    m->destroy(ctx);

    puts("ok network provider: config state/devices/filter, setters, lifecycle");
    return 0;
}
