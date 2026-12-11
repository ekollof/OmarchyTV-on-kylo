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
        rc = status == 0 ? 0 : -EIO;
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
