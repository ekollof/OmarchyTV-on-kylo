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

/* Fake NPCServerInterface: ctor records name/arg; vtable slot 2 is
 * the base onTransact (replaced by the shim in create). */
static void fake_server_base_on_transact(void *self, uint32_t cmd,
                                         void *in, void *out, uint32_t flag)
{
    (void)self;
    (void)cmd;
    (void)in;
    (void)out;
    (void)flag;
}

void *g_fake_server_vtable[5] __asm__("_ZTV18NPCServerInterface");

static char g_server_name[64];
static int g_server_arg = -1;
void fake_server_ctor(void *self, const char *name, int arg)
    __asm__("_ZN18NPCServerInterfaceC2EPKci");
void fake_server_ctor(void *self, const char *name, int arg)
{
    memset(self, 0, 256);
    *(void **)self = g_fake_server_vtable + 2;
    snprintf(g_server_name, sizeof g_server_name, "%s", name ? name : "");
    g_server_arg = arg;
}

static int ev_calls;
static uint32_t ev_cmd;
static int32_t ev_a, ev_b;
static const char *ev_s;
static void *ev_ud;

static void record_event(void *ud, uint32_t cmd, int32_t a, int32_t b,
                         const char *s)
{
    ev_calls++;
    ev_cmd = cmd;
    ev_a = a;
    ev_b = b;
    ev_s = s;
    ev_ud = ud;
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

    /* Link status: CString req, Int32+Int32 reply. */
    set_reply_cstring_ints(NULL, 0, 2, 2);
    int link = -1;
    assert(oa_network_bwl_get_link_status(bwl, &link) == 0 && link == 2);
    assert(g_last_cmd == 0x22);
    expect_req("BwlGetLinkStatus\0\0\0\0", 20);

    /* SupAuthStatus: second Int32 is the auth status. */
    set_reply_cstring_ints(NULL, 0, 5, 2);
    int auth = -1;
    assert(oa_network_bwl_get_sup_auth_status(bwl, &auth) == 0 && auth == 5);
    assert(g_last_cmd == 0x23);

    /* Disconnect: single Int32 reply. */
    set_reply_cstring_ints(NULL, 0, 0, 1);
    assert(oa_network_bwl_disconnect(bwl) == 0);
    assert(g_last_cmd == 0x1f);

    /* IsPresent: Int32(cap) req; Int32,Int32,CString reply. */
    {
        char name[32];
        int present = -1;
        memset(g_reply, 0, sizeof g_reply);
        int zero = 0, one = 1;
        memcpy(g_reply, &zero, 4);
        memcpy(g_reply + 4, &one, 4);
        memcpy(g_reply + 8, "wlan0", 6);
        g_reply_len = 8 + 8;
        assert(oa_network_bwl_is_present(bwl, &present, name,
                                         sizeof name) == 0);
        assert(present == 1 && !strcmp(name, "wlan0"));
        assert(g_last_cmd == 0x27);
        int32_t cap32 = (int32_t)sizeof name;
        assert(g_last_req_len == 4 && !memcmp(g_last_req, &cap32, 4));
    }

    /* GetConnectedInfo: empty request; Int32,Int32(len),raw. */
    {
        unsigned char info[16];
        uint32_t out_len = 0;
        memset(g_reply, 0, sizeof g_reply);
        int zero = 0, four = 4;
        memcpy(g_reply, &zero, 4);
        memcpy(g_reply + 4, &four, 4);
        memcpy(g_reply + 8, "INFO", 4);
        g_reply_len = 12;
        assert(oa_network_bwl_get_connected_info(bwl, info, sizeof info,
                                                 &out_len) == 0);
        assert(out_len == 4 && !memcmp(info, "INFO", 4));
        assert(g_last_cmd == 0x2b && g_last_req_len == 0);
    }

    /* GetCredential: empty req; Int32 x3 (status,len1,len2) + blobs. */
    {
        unsigned char b1[8], b2[8];
        uint32_t l1 = 0, l2 = 0;
        memset(g_reply, 0, sizeof g_reply);
        int zero = 0, three = 3, two = 2;
        memcpy(g_reply, &zero, 4);
        memcpy(g_reply + 4, &three, 4);
        memcpy(g_reply + 8, &two, 4);
        memcpy(g_reply + 12, "abc", 3);
        memcpy(g_reply + 16, "xy", 2);
        g_reply_len = 20;
        assert(oa_network_bwl_get_credential(bwl, b1, sizeof b1, b2,
                                             sizeof b2, &l1, &l2) == 0);
        assert(l1 == 3 && l2 == 2 && !memcmp(b1, "abc", 3) &&
               !memcmp(b2, "xy", 2));
        assert(g_last_cmd == 0x2a);
    }

    /* WPS start: Int32(handle from Init=77), Int32(type), CString(pin). */
    set_reply_cstring_ints(NULL, 0, 1234, 2);
    uint32_t pin_out = 0;
    assert(oa_network_bwl_wps_start(bwl, 2, "87654321", &pin_out) == 0);
    assert(pin_out == 1234 && g_last_cmd == 0x2f);
    {
        int32_t h = 77, t = 2;
        unsigned char want[4 + 4 + 12];
        memset(want, 0, sizeof want);
        memcpy(want, &h, 4);
        memcpy(want + 4, &t, 4);
        memcpy(want + 8, "87654321", 8);
        expect_req((const char *)want, (uint32_t)sizeof want);
    }

    /* WPS by PB: CString(name), CString(a), Int32(c). */
    set_reply_cstring_ints("PINOK", 0, 0, 1);
    /* reply is Int32 first for this op: rebuild as Int32+CString */
    memset(g_reply, 0, sizeof g_reply);
    {
        int zero = 0;
        memcpy(g_reply, &zero, 4);
        memcpy(g_reply + 4, "OK", 3);
        g_reply_len = 8;
    }
    {
        char out[16] = { 0 };
        assert(oa_network_bwl_wps_connect_pb(bwl, "MyAP", out,
                                             sizeof out) == 0);
        assert(!strcmp(out, "OK"));
    }
    assert(g_last_cmd == 0x25);

    /* WPS by PIN: CString x3 + Int32 x2. */
    memset(g_reply, 0, sizeof g_reply);
    {
        int zero = 0;
        memcpy(g_reply, &zero, 4);
        memcpy(g_reply + 4, "OK", 3);
        g_reply_len = 8;
    }
    {
        char out[16] = { 0 };
        assert(oa_network_bwl_wps_connect_pin(bwl, "MyAP", "12345670", 1,
                                              out, sizeof out) == 0);
        assert(!strcmp(out, "OK"));
    }
    assert(g_last_cmd == 0x26);

    /* WpsInit: empty request, Int32 reply (cmd 0x2c). */
    set_reply_cstring_ints(NULL, 0, 0, 1);
    assert(oa_network_bwl_wps_init(bwl) == 0);
    assert(g_last_cmd == 0x2c && g_last_req_len == 0);

    /* WpsAbort: CString req, Int32 reply (cmd 0x24). */
    set_reply_cstring_ints(NULL, 0, 0, 1);
    assert(oa_network_bwl_wps_abort(bwl) == 0);
    assert(g_last_cmd == 0x24);
    expect_req("BwlWpsAbort\0", 12);

    /* SetAp: Int32(len1),Int32(len2),blob1,blob2 (cmd 0x2e). */
    unsigned char blob1[4] = { 1, 2, 3, 4 }, blob2[2] = { 9, 8 };
    set_reply_cstring_ints(NULL, 0, 0, 1);
    assert(oa_network_bwl_set_ap(bwl, blob1, sizeof blob1, blob2,
                                 sizeof blob2) == 0);
    assert(g_last_cmd == 0x2e);
    {
        int32_t l1 = 4, l2 = 2;
        unsigned char want[4 + 4 + 4 + 4];
        memset(want, 0, sizeof want);
        memcpy(want, &l1, 4);
        memcpy(want + 4, &l2, 4);
        memcpy(want + 8, blob1, 4);
        memcpy(want + 12, blob2, 2);
        expect_req((const char *)want, (uint32_t)sizeof want);
    }

    /* Event server: ctor name/arg, shim vtable, dispatch + ack. */
    {
        static int ud_token;
        void (*base_fn)(void *, uint32_t, void *, void *, uint32_t) =
            fake_server_base_on_transact;
        memcpy(&g_fake_server_vtable[2], &base_fn, sizeof base_fn);
        oa_network_bwl_server *srv =
            oa_network_bwl_server_create(record_event, &ud_token);
        assert(srv);
        assert(!strcmp(g_server_name, "COM.NVT.PRIVSERVER.CB") &&
               g_server_arg == 5);
        /* Reach the shim slot through the object vptr. */
        struct fake_param in, out;
        void **vt = *(void ***)oa_network_bwl_server_obj(srv);
        typedef void (*on_transact_fn)(void *, uint32_t, void *, void *,
                                       uint32_t);
        on_transact_fn handler;
        memcpy(&handler, &vt[0], sizeof handler);
        assert(handler != (on_transact_fn)fake_server_base_on_transact);
        /* cmd 3: Int32,Int32 -> cb(3,5,9,NULL) + ack Int32(flag) */
        fake_param_ctor(&in);
        fake_param_ctor(&out);
        fake_write_int32(&in, 5);
        fake_write_int32(&in, 9);
        ev_calls = 0;
        handler(oa_network_bwl_server_obj(srv), 3, &in, &out, 0x77);
        assert(ev_calls == 1 && ev_cmd == 3 && ev_a == 5 && ev_b == 9 &&
               ev_s == NULL && ev_ud == &ud_token);
        assert(out.size == 4 && !memcmp(out.data, "\x77\0\0\0", 4));
        fake_param_dtor(&in);
        fake_param_dtor(&out);
        /* cmd 4: Int32,Int32,CString -> cb(4,2,8,"PIN!") */
        fake_param_ctor(&in);
        fake_param_ctor(&out);
        fake_write_int32(&in, 2);
        fake_write_int32(&in, 8);
        fake_write_cstring(&in, "PIN!");
        ev_calls = 0;
        handler(oa_network_bwl_server_obj(srv), 4, &in, &out, 0x55);
        assert(ev_calls == 1 && ev_cmd == 4 && ev_a == 2 && ev_b == 8 &&
               ev_s && !strcmp(ev_s, "PIN!"));
        fake_param_dtor(&in);
        fake_param_dtor(&out);
        /* unknown cmd: no callback, no ack */
        fake_param_ctor(&in);
        fake_param_ctor(&out);
        ev_calls = 0;
        handler(oa_network_bwl_server_obj(srv), 99, &in, &out, 0x33);
        assert(ev_calls == 0 && out.size == 0);
        fake_param_dtor(&in);
        fake_param_dtor(&out);
        oa_network_bwl_server_destroy(srv);
    }

    oa_network_bwl_destroy(bwl);
    puts("ok network bwl: Init/Up/Scan/Num/Results/IsUp/Down/Connect wire bytes");
    return 0;
}
