/* PLAT_PRIVCTRL_BWL client over libnpc NPCClientInterface, recovered
 * from CNPCPrivCtrlClient in aurora.elf (see network_bwl.h and
 * artifacts/analysis/network-provider-2026-12-11/hal-contract.txt).
 * Symbols are resolved with dlsym(RTLD_DEFAULT) so host builds link
 * without libnpc; resolution failure yields -ENODEV from every op.
 * Single-client, single-threaded use (the provider owns it). */
#include <dlfcn.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "openaurora/network_bwl.h"

/* NPCParam as allocated by the vendor stack frames: 20 words. The
 * object is only ever touched through libnpc entry points. */
typedef union {
    uint64_t align;
    unsigned char bytes[80];
} npc_param_storage;

typedef void (*npc_ctor_fn)(void *);
typedef void (*npc_dtor_fn)(void *);
typedef int (*npc_write_cstring_fn)(void *, const char *);
typedef int (*npc_write_int32_fn)(void *, int);
typedef int (*npc_write_fn)(void *, const void *, uint32_t);
typedef const char *(*npc_read_cstring_fn)(void *);
typedef int (*npc_read_int32_fn)(void *);
typedef int (*npc_read_fn)(void *, void *, uint32_t);
typedef void (*npc_client_ctor_fn)(void *, const char *, uint32_t);
typedef int (*npc_client_transact_fn)(void *, uint32_t, void *, void *,
                                      uint32_t);
typedef int (*npc_client_is_valid_fn)(void *);

struct npc_syms {
    int resolved;
    npc_ctor_fn param_ctor;
    npc_dtor_fn param_dtor;
    npc_write_cstring_fn write_cstring;
    npc_write_int32_fn write_int32;
    npc_write_fn write;
    npc_read_cstring_fn read_cstring;
    npc_read_int32_fn read_int32;
    npc_read_fn read;
    npc_client_ctor_fn client_ctor;
    npc_client_transact_fn transact;
    npc_client_is_valid_fn is_valid;
    void (*server_ctor)(void *, const char *, int);
    const void *server_vtable;
};

static struct npc_syms g_syms;

static void load_sym(void *dst, const char *name)
{
    void *p = dlsym(RTLD_DEFAULT, name);
    memcpy(dst, &p, sizeof p);
}

static int resolve_syms(void)
{
    if (g_syms.resolved)
        return g_syms.param_ctor ? 0 : -ENODEV;
    g_syms.resolved = 1;
    /* The host binary does not link libnpc; load it explicitly
     * (leaked for the process lifetime, like the vendor registry). */
    (void)dlopen("libnpc.so", RTLD_NOW | RTLD_GLOBAL);
    load_sym(&g_syms.param_ctor, "_ZN8NPCParamC1Ev");
    load_sym(&g_syms.param_dtor, "_ZN8NPCParamD1Ev");
    load_sym(&g_syms.write_cstring, "_ZN8NPCParam12writeCStringEPKc");
    load_sym(&g_syms.write_int32, "_ZN8NPCParam10writeInt32Ei");
    load_sym(&g_syms.write, "_ZN8NPCParam5writeEPKvj");
    load_sym(&g_syms.read_cstring, "_ZN8NPCParam11readCStringEv");
    load_sym(&g_syms.read_int32, "_ZN8NPCParam9readInt32Ev");
    load_sym(&g_syms.read, "_ZN8NPCParam4readEPvj");
    load_sym(&g_syms.client_ctor, "_ZN18NPCClientInterfaceC2EPKcj");
    load_sym(&g_syms.transact, "_ZN18NPCClientInterface8transactEjR8NPCParamPS0_j");
    load_sym(&g_syms.is_valid, "_ZN18NPCClientInterface7isValidEv");
    load_sym(&g_syms.server_ctor, "_ZN18NPCServerInterfaceC2EPKci");
    g_syms.server_vtable =
        dlsym(RTLD_DEFAULT, "_ZTV18NPCServerInterface");
    if (!g_syms.param_ctor || !g_syms.param_dtor || !g_syms.write_cstring ||
        !g_syms.write_int32 || !g_syms.write || !g_syms.read_cstring ||
        !g_syms.read_int32 || !g_syms.read || !g_syms.client_ctor ||
        !g_syms.transact || !g_syms.is_valid)
        return -ENODEV;
    return 0;
}

struct oa_network_bwl {
    unsigned char client[256];
    int handle;
    int handle_valid;
};

oa_network_bwl *oa_network_bwl_create(void)
{
    oa_network_bwl *bwl;
    if (resolve_syms() != 0)
        return NULL;
    bwl = calloc(1, sizeof *bwl);
    if (!bwl)
        return NULL;
    /* Vendor _getClient creation: NPCClientInterface("COM.NVT.PRIVSERVER", 0). */
    g_syms.client_ctor(bwl->client, "COM.NVT.PRIVSERVER", 0);
    if (!g_syms.is_valid(bwl->client)) {
        free(bwl);
        return NULL;
    }
    return bwl;
}

void oa_network_bwl_destroy(oa_network_bwl *bwl)
{
    free(bwl);
}

/* One transact round-trip. Builders fill `req`, replies are parsed
 * from `rep` after a 0 return; both are destroyed here. */
static int bwl_transact(oa_network_bwl *bwl, uint32_t cmd, void *req,
                        void *rep)
{
    int rc = g_syms.transact(bwl->client, cmd, req, rep, 0);
    if (rc < 0) {
        /* Daemon (oa-nambroker) may have been restarted in place via
         * oa-service-restart.sh: re-construct the NPC client (fresh
         * connection to the privserver socket) and retry once. The
         * Init handle is dropped; our daemon does not enforce it
         * and hal_ensure re-Inits on the next explicit init path. */
        g_syms.client_ctor(bwl->client, "COM.NVT.PRIVSERVER", 0);
        bwl->handle_valid = 0;
        if (!g_syms.is_valid(bwl->client))
            return -EIO;
        rc = g_syms.transact(bwl->client, cmd, req, rep, 0);
    }
    return rc < 0 ? -EIO : 0;
}

#define BWL_BEGIN(req, rep)                                                \
    npc_param_storage req, rep;                                            \
    do {                                                                   \
        g_syms.param_ctor(&req);                                           \
        g_syms.param_ctor(&rep);                                           \
    } while (0)
#define BWL_END(req, rep)                                                  \
    do {                                                                   \
        g_syms.param_dtor(&rep);                                           \
        g_syms.param_dtor(&req);                                           \
    } while (0)

int oa_network_bwl_init(oa_network_bwl *bwl, int *handle_out)
{
    BWL_BEGIN(req, rep);
    int status, handle, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BrcmInit");
    rc = bwl_transact(bwl, 0x15, &req, &rep);
    if (rc == 0) {
        (void)g_syms.read_cstring(&rep);
        status = g_syms.read_int32(&rep);
        handle = g_syms.read_int32(&rep);
        if (handle_out)
            *handle_out = handle;
        bwl->handle = handle;
        bwl->handle_valid = 1;
        /* Transact failure (-EIO) vs daemon nonzero status (-EBADMSG)
         * are kept distinct for diagnosis. */
        rc = status == 0 ? 0 : -EBADMSG;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_up(oa_network_bwl *bwl)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlUp");
    rc = bwl_transact(bwl, 0x16, &req, &rep);
    if (rc == 0) {
        (void)g_syms.read_cstring(&rep);
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_down(oa_network_bwl *bwl)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlDown");
    rc = bwl_transact(bwl, 0x21, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_is_up(oa_network_bwl *bwl, int *up_out)
{
    BWL_BEGIN(req, rep);
    int status, up, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlIsUp");
    rc = bwl_transact(bwl, 0x20, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        up = g_syms.read_int32(&rep);
        if (up_out)
            *up_out = up;
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_scan(oa_network_bwl *bwl)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlScan");
    g_syms.write_cstring(&req, "");
    rc = bwl_transact(bwl, 0x1c, &req, &rep);
    if (rc == 0) {
        (void)g_syms.read_cstring(&rep);
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_get_ap_num(oa_network_bwl *bwl, unsigned *num_out)
{
    BWL_BEGIN(req, rep);
    int status, num, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlGetApNum");
    rc = bwl_transact(bwl, 0x1d, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        num = g_syms.read_int32(&rep);
        if (num_out)
            *num_out = num < 0 ? 0 : (unsigned)num;
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_get_scan_results(oa_network_bwl *bwl, void *buf,
                                    size_t len)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl || !buf)
        return -EINVAL;
    g_syms.write_cstring(&req, "BwlGetScanResults");
    rc = bwl_transact(bwl, 0x1e, &req, &rep);
    if (rc == 0) {
        (void)g_syms.read_int32(&rep);
        status = g_syms.read_int32(&rep);
        if (status == 0 && g_syms.read(&rep, buf, (uint32_t)len) < 0)
            rc = -EIO;
        else
            rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_connect(oa_network_bwl *bwl, const void *cred132)
{
    static const unsigned char zeros[6] = { 0 };
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl || !cred132)
        return -EINVAL;
    /* Vendor writes Int32(len), Int32(len2), blob, blob (the second
     * blob is uninitialized stack in the vendor; we send zeros). */
    g_syms.write_int32(&req, (int)OA_NETWORK_BWL_CRED_SIZE);
    g_syms.write_int32(&req, 6);
    g_syms.write(&req, cred132, OA_NETWORK_BWL_CRED_SIZE);
    g_syms.write(&req, zeros, 6);
    rc = bwl_transact(bwl, 0x2d, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_get_link_status(oa_network_bwl *bwl, int *status_out)
{
    BWL_BEGIN(req, rep);
    int status, link, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlGetLinkStatus");
    rc = bwl_transact(bwl, 0x22, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        link = g_syms.read_int32(&rep);
        if (status_out)
            *status_out = link;
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_get_connected_info(oa_network_bwl *bwl, void *buf,
                                      size_t len, uint32_t *out_len)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    uint32_t plen;
    if (!bwl || !buf)
        return -EINVAL;
    rc = bwl_transact(bwl, 0x2b, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        plen = (uint32_t)g_syms.read_int32(&rep);
        if (out_len)
            *out_len = plen;
        if (status != 0)
            rc = -EIO;
        else if (plen > len)
            rc = -ENOSPC;
        else if (g_syms.read(&rep, buf, plen) < 0)
            rc = -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_get_credential(oa_network_bwl *bwl, void *buf1,
                                  size_t cap1, void *buf2, size_t cap2,
                                  uint32_t *len1_out, uint32_t *len2_out)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    uint32_t len1, len2;
    if (!bwl || !buf1 || !buf2)
        return -EINVAL;
    rc = bwl_transact(bwl, 0x2a, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        len1 = (uint32_t)g_syms.read_int32(&rep);
        len2 = (uint32_t)g_syms.read_int32(&rep);
        if (len1_out)
            *len1_out = len1;
        if (len2_out)
            *len2_out = len2;
        if (status != 0)
            rc = -EIO;
        else if (len1 > cap1 || len2 > cap2)
            rc = -ENOSPC;
        else if (g_syms.read(&rep, buf1, len1) < 0 ||
                 g_syms.read(&rep, buf2, len2) < 0)
            rc = -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_get_sup_auth_status(oa_network_bwl *bwl, int *status_out)
{
    BWL_BEGIN(req, rep);
    int status, auth, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlGetSupAuthStatus");
    rc = bwl_transact(bwl, 0x23, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        auth = g_syms.read_int32(&rep);
        if (status_out)
            *status_out = auth;
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_disconnect(oa_network_bwl *bwl)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlDisconnect");
    rc = bwl_transact(bwl, 0x1f, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_is_present(oa_network_bwl *bwl, int *present_out,
                              char *name, size_t name_len)
{
    BWL_BEGIN(req, rep);
    int status, present, rc;
    if (!bwl || !name)
        return -EINVAL;
    g_syms.write_int32(&req, (int)name_len);
    rc = bwl_transact(bwl, 0x27, &req, &rep);
    if (rc == 0) {
        const char *src;
        size_t n;
        status = g_syms.read_int32(&rep);
        present = g_syms.read_int32(&rep);
        if (present_out)
            *present_out = present;
        src = g_syms.read_cstring(&rep);
        n = strlen(src);
        if (n >= name_len)
            n = name_len - 1;
        memcpy(name, src, n);
        name[n] = '\0';
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_wps_start(oa_network_bwl *bwl, int type,
                             const char *pin, uint32_t *pin_out)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    uint32_t pinv;
    if (!bwl)
        return -ENODEV;
    g_syms.write_int32(&req, bwl->handle_valid ? bwl->handle : 0);
    g_syms.write_int32(&req, type);
    g_syms.write_cstring(&req, pin ? pin : "");
    rc = bwl_transact(bwl, 0x2f, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        pinv = (uint32_t)g_syms.read_int32(&rep);
        if (pin_out)
            *pin_out = pinv;
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

static void copy_reply_cstring(oa_network_bwl *bwl, void *rep, char *out,
                               size_t out_len)
{
    const char *src;
    size_t n;
    (void)bwl;
    if (!out || out_len == 0)
        return;
    src = g_syms.read_cstring(rep);
    n = strlen(src);
    if (n >= out_len)
        n = out_len - 1;
    memcpy(out, src, n);
    out[n] = '\0';
}

int oa_network_bwl_wps_connect_pb(oa_network_bwl *bwl, const char *a,
                                  char *out, size_t out_len)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl || !a || !out)
        return -EINVAL;
    g_syms.write_cstring(&req, "BwlWpsConnectByPb");
    g_syms.write_cstring(&req, a);
    g_syms.write_int32(&req, (int)out_len);
    rc = bwl_transact(bwl, 0x25, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        copy_reply_cstring(bwl, &rep, out, out_len);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_wps_connect_pin(oa_network_bwl *bwl, const char *a,
                                   const char *b, int c, char *out,
                                   size_t out_len)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl || !a || !b || !out)
        return -EINVAL;
    g_syms.write_cstring(&req, "BwlWpsConnectByPin");
    g_syms.write_cstring(&req, a);
    g_syms.write_cstring(&req, b);
    g_syms.write_int32(&req, c);
    g_syms.write_int32(&req, (int)out_len);
    rc = bwl_transact(bwl, 0x26, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        copy_reply_cstring(bwl, &rep, out, out_len);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_wps_init(oa_network_bwl *bwl)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl)
        return -ENODEV;
    rc = bwl_transact(bwl, 0x2c, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_wps_abort(oa_network_bwl *bwl)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl)
        return -ENODEV;
    g_syms.write_cstring(&req, "BwlWpsAbort");
    rc = bwl_transact(bwl, 0x24, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

int oa_network_bwl_set_ap(oa_network_bwl *bwl, const void *blob1,
                          uint32_t len1, const void *blob2, uint32_t len2)
{
    BWL_BEGIN(req, rep);
    int status, rc;
    if (!bwl || !blob1 || !blob2)
        return -EINVAL;
    g_syms.write_int32(&req, (int)len1);
    g_syms.write_int32(&req, (int)len2);
    g_syms.write(&req, blob1, len1);
    g_syms.write(&req, blob2, len2);
    rc = bwl_transact(bwl, 0x2e, &req, &rep);
    if (rc == 0) {
        status = g_syms.read_int32(&rep);
        rc = status == 0 ? 0 : -EIO;
    }
    BWL_END(req, rep);
    return rc;
}

/* --- Event server (CNPCPrivCtrlCBServer equivalent) --- */

struct oa_network_bwl_server {
    unsigned char obj[256];
    unsigned char *vtable; /* owned 20-byte copy, slot 2 replaced */
};

static oa_network_bwl_event_fn g_event_fn;
static void *g_event_ud;

/* onTransact slot replacement: plain C function with the vendor
 * member-call ABI (r0=this, r1=cmd, r2=in, r3=out, r4=flag). */
static void bwl_on_transact(void *self, uint32_t cmd, void *in, void *out,
                            uint32_t flag)
{
    int32_t a = 0, b = 0;
    const char *s = NULL;
    (void)self;
    switch (cmd) {
    case 1: /* MTK P2P state: Int32, CString */
        a = g_syms.read_int32(in);
        s = g_syms.read_cstring(in);
        break;
    case 2: /* BCM P2P send: CString, Int32 */
        s = g_syms.read_cstring(in);
        a = g_syms.read_int32(in);
        break;
    case 3: /* WiFi state change: Int32, Int32 */
        a = g_syms.read_int32(in);
        b = g_syms.read_int32(in);
        break;
    case 4: /* WPS event: Int32, Int32, CString */
        a = g_syms.read_int32(in);
        b = g_syms.read_int32(in);
        s = g_syms.read_cstring(in);
        break;
    default:
        return; /* vendor writes no ack for unknown cmds */
    }
    if (g_event_fn)
        g_event_fn(g_event_ud, cmd, a, b, s);
    g_syms.write_int32(out, (int)flag);
}

oa_network_bwl_server *oa_network_bwl_server_create(
    oa_network_bwl_event_fn fn, void *ud)
{
    oa_network_bwl_server *srv;
    if (!fn || resolve_syms() != 0 || !g_syms.server_ctor ||
        !g_syms.server_vtable)
        return NULL;
    srv = calloc(1, sizeof *srv);
    if (!srv)
        return NULL;
    srv->vtable = malloc(5 * sizeof(void *));
    if (!srv->vtable) {
        free(srv);
        return NULL;
    }
    /* Primary vtable: [offset-to-top, typeinfo, D1, D0, onTransact];
     * slot 2 (onTransact) is replaced, address point is word 2. */
    memcpy(srv->vtable, g_syms.server_vtable, 5 * sizeof(void *));
    {
        void (*handler)(void *, uint32_t, void *, void *, uint32_t) =
            bwl_on_transact;
        void **slots = (void **)srv->vtable;
        memcpy(&slots[2], &handler, sizeof handler);
    }
    g_event_fn = fn;
    g_event_ud = ud;
    g_syms.server_ctor(srv->obj, "COM.NVT.PRIVSERVER.CB", 5);
    *(void **)srv->obj = (void **)srv->vtable + 2;
    return srv;
}

void *oa_network_bwl_server_obj(oa_network_bwl_server *srv)
{
    return srv ? srv->obj : NULL;
}

void oa_network_bwl_server_destroy(oa_network_bwl_server *srv)
{
    if (!srv)
        return;
    g_event_fn = NULL;
    g_event_ud = NULL;
    free(srv->vtable);
    free(srv);
}
