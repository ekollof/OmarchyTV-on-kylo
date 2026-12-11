/* BWL NPC client ops against a fake libnpc: NPCParam byte semantics
 * mirror the recovered layout (data/size/pos/capacity words, 4-byte
 * aligned chunks); transact captures cmd+request and fills canned
 * replies. The client name/id construction is the vendor's
 * NPCClientInterface("COM.NVT.PRIVSERVER", 0). */
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "openaurora/network_bwl.h"

struct fake_param {
    unsigned char *data;
    uint32_t size, pos, cap, x;
};

static uint32_t align4(uint32_t n)
{
    return (n + 3) & ~3u;
}

static int ensure_cap(struct fake_param *p, uint32_t need)
{
    uint32_t want = p->size + need;
    uint32_t newcap;
    unsigned char *nd;
    if (want <= p->cap)
        return 0;
    newcap = want * 3 / 2;
    if (newcap < 64)
        newcap = 64;
    nd = realloc(p->data, newcap);
    if (!nd)
        return -1;
    memset(nd + p->cap, 0, newcap - p->cap);
    p->data = nd;
    p->cap = newcap;
    return 0;
}

static unsigned char *write_inplace(struct fake_param *p, uint32_t n)
{
    uint32_t a = align4(n);
    unsigned char *ptr;
    if (ensure_cap(p, a) != 0)
        return NULL;
    ptr = p->data + p->size;
    p->size += a;
    return ptr;
}

static unsigned char *read_inplace(struct fake_param *p, uint32_t n)
{
    uint32_t a = align4(n);
    unsigned char *ptr;
    if (p->pos + a > p->size)
        return NULL;
    ptr = p->data + p->pos;
    p->pos += a;
    return ptr;
}

void fake_param_ctor(void *self) __asm__("_ZN8NPCParamC1Ev");
void fake_param_ctor(void *self)
{
    memset(self, 0, sizeof(struct fake_param));
}

void fake_param_dtor(void *self) __asm__("_ZN8NPCParamD1Ev");
void fake_param_dtor(void *self)
{
    struct fake_param *p = self;
    free(p->data);
    memset(self, 0, sizeof(struct fake_param));
}

int fake_write_cstring(void *self, const char *s)
    __asm__("_ZN8NPCParam12writeCStringEPKc");
int fake_write_cstring(void *self, const char *s)
{
    struct fake_param *p = self;
    size_t n = strlen(s) + 1;
    unsigned char *dst = write_inplace(p, (uint32_t)n);
    if (!dst)
        return -1;
    memcpy(dst, s, n);
    return 0;
}

int fake_write_int32(void *self, int v) __asm__("_ZN8NPCParam10writeInt32Ei");
int fake_write_int32(void *self, int v)
{
    struct fake_param *p = self;
    unsigned char *dst = write_inplace(p, 4);
    if (!dst)
        return -1;
    memcpy(dst, &v, 4);
    return 0;
}

int fake_write(void *self, const void *src, uint32_t n)
    __asm__("_ZN8NPCParam5writeEPKvj");
int fake_write(void *self, const void *src, uint32_t n)
{
    struct fake_param *p = self;
    unsigned char *dst = write_inplace(p, n);
    if (!dst)
        return -1;
    memcpy(dst, src, n);
    return 0;
}

const char *fake_read_cstring(void *self) __asm__("_ZN8NPCParam11readCStringEv");
const char *fake_read_cstring(void *self)
{
    struct fake_param *p = self;
    const char *s = (const char *)(p->data + p->pos);
    size_t n = strlen(s) + 1;
    if (read_inplace(p, (uint32_t)n) == NULL)
        return "";
    return s;
}

int fake_read_int32(void *self) __asm__("_ZN8NPCParam9readInt32Ev");
int fake_read_int32(void *self)
{
    struct fake_param *p = self;
    unsigned char *src = read_inplace(p, 4);
    int v = 0;
    if (src)
        memcpy(&v, src, 4);
    return v;
}

int fake_read(void *self, void *dst, uint32_t n) __asm__("_ZN8NPCParam4readEPvj");
int fake_read(void *self, void *dst, uint32_t n)
{
    struct fake_param *p = self;
    unsigned char *src = read_inplace(p, n);
    if (!src)
        return -1;
    memcpy(dst, src, n);
    return 0;
}

void fake_client_ctor(void *self, const char *name, uint32_t id)
    __asm__("_ZN18NPCClientInterfaceC2EPKcj");
static char g_client_name[64];
static uint32_t g_client_id;
void fake_client_ctor(void *self, const char *name, uint32_t id)
{
    memset(self, 0, 256);
    snprintf(g_client_name, sizeof g_client_name, "%s", name ? name : "");
    g_client_id = id;
}

int fake_client_is_valid(void *self) __asm__("_ZN18NPCClientInterface7isValidEv");
int fake_client_is_valid(void *self)
{
    (void)self;
    return 1;
}

static unsigned g_last_cmd;
static unsigned char g_last_req[1024];
static uint32_t g_last_req_len;
static unsigned char g_reply[1024];
static uint32_t g_reply_len;

int fake_transact(void *self, uint32_t cmd, void *req, void *rep,
                  uint32_t flags)
    __asm__("_ZN18NPCClientInterface8transactEjR8NPCParamPS0_j");
int fake_transact(void *self, uint32_t cmd, void *req, void *rep,
                  uint32_t flags)
{
    struct fake_param *rp = rep;
    struct fake_param *rq = req;
    (void)self;
    (void)flags;
    g_last_cmd = cmd;
    g_last_req_len = rq->size;
    assert(rq->size <= sizeof g_last_req);
    memcpy(g_last_req, rq->data, rq->size);
    free(rp->data);
    rp->data = malloc(g_reply_len ? g_reply_len : 1);
    assert(rp->data);
    memcpy(rp->data, g_reply, g_reply_len);
    rp->size = g_reply_len;
    rp->pos = 0;
    rp->cap = g_reply_len;
    return 0;
}

static void set_reply_cstring_ints(const char *s, int a, int b, int nints)
{
    uint32_t off = 0;
    memset(g_reply, 0, sizeof g_reply);
    if (s) {
        size_t len = strlen(s) + 1;
        memcpy(g_reply + off, s, len);
        off += align4((uint32_t)len);
    }
    if (nints > 0)
        memcpy(g_reply + off, &a, 4), off += 4;
    if (nints > 1)
        memcpy(g_reply + off, &b, 4), off += 4;
    g_reply_len = off;
}

static void expect_req(const char *bytes, uint32_t len)
{
    assert(g_last_req_len == len);
    assert(!memcmp(g_last_req, bytes, len));
}

int main(void)
{
    oa_network_bwl *bwl = oa_network_bwl_create();
    assert(bwl);
    assert(!strcmp(g_client_name, "COM.NVT.PRIVSERVER") && g_client_id == 0);

    /* Init: CString reply + status 0 + handle 77. */
    int handle = -1;
    set_reply_cstring_ints("OK", 0, 77, 2);
    assert(oa_network_bwl_init(bwl, &handle) == 0 && handle == 77);
    assert(g_last_cmd == 0x15);
    expect_req("BrcmInit\0\0\0\0", 12);

    /* Up: CString + status. */
    set_reply_cstring_ints("OK", 0, 0, 1);
    assert(oa_network_bwl_up(bwl) == 0);
    assert(g_last_cmd == 0x16);
    expect_req("BwlUp\0\0\0", 8);

    /* Scan: two CStrings ("BwlScan", ""). */
    set_reply_cstring_ints("OK", 0, 0, 1);
    assert(oa_network_bwl_scan(bwl) == 0);
    assert(g_last_cmd == 0x1c);
    expect_req("BwlScan\0\0\0\0\0", 12);

    /* GetApNum: status + count. */
    set_reply_cstring_ints(NULL, 0, 3, 2);
    unsigned num = 0;
    assert(oa_network_bwl_get_ap_num(bwl, &num) == 0 && num == 3);
    assert(g_last_cmd == 0x1d);

    /* GetScanResults: status,count + raw records. */
    unsigned char raw[2 * OA_NETWORK_BWL_RECORD_SIZE];
    memset(raw, 0, sizeof raw);
    int32_t rssi0 = -40, rssi1 = -80;
    memcpy(raw, &rssi0, 4);
    memcpy(raw + OA_NETWORK_BWL_RECORD_SIZE, &rssi1, 4);
    memset(g_reply, 0, sizeof g_reply);
    memcpy(g_reply, &rssi0, 4);
    int zero = 0;
    memcpy(g_reply + 4, &zero, 4);
    memcpy(g_reply + 8, raw, sizeof raw);
    g_reply_len = 8 + (uint32_t)sizeof raw;
    unsigned char out[sizeof raw];
    assert(oa_network_bwl_get_scan_results(bwl, out, sizeof out) == 0);
    assert(g_last_cmd == 0x1e);
    assert(!memcmp(out, raw, sizeof raw));

    /* IsUp: status + up flag. */
    int up = -1;
    set_reply_cstring_ints(NULL, 0, 1, 2);
    assert(oa_network_bwl_is_up(bwl, &up) == 0 && up == 1);
    assert(g_last_cmd == 0x20);

    /* Down: single status int. */
    set_reply_cstring_ints(NULL, 0, 0, 1);
    assert(oa_network_bwl_down(bwl) == 0);
    assert(g_last_cmd == 0x21);

    /* Connect: Int32(132), Int32(6), cred blob, 6 zero bytes. */
    unsigned char cred[OA_NETWORK_BWL_CRED_SIZE];
    memset(cred, 0xab, sizeof cred);
    set_reply_cstring_ints(NULL, 0, 0, 1);
    assert(oa_network_bwl_connect(bwl, cred) == 0);
    assert(g_last_cmd == 0x2d);
    {
        unsigned char want[4 + 4 + OA_NETWORK_BWL_CRED_SIZE + 8];
        int32_t a = 132, b = 6;
        memset(want, 0, sizeof want);
        memcpy(want, &a, 4);
        memcpy(want + 4, &b, 4);
        memcpy(want + 8, cred, sizeof cred);
        expect_req((const char *)want, (uint32_t)sizeof want);
    }

    /* Vendor nonzero status maps to -EIO. */
    set_reply_cstring_ints("ERR", -1, 0, 1);
    assert(oa_network_bwl_up(bwl) == -EIO);

    oa_network_bwl_destroy(bwl);
    puts("ok network bwl: Init/Up/Scan/Num/Results/IsUp/Down/Connect wire bytes");
    return 0;
}
