/* oa-nambroker: replacement for the vendor NAM manager server
 * (com.nvt.appmgr's NAMMgrServer role, from libnam.so).
 *
 * Wire protocol recovered from libnpc/libnam (see
 * artifacts/reports/NAM-REPLACEMENT-2026-12-14.md):
 *  - unix stream socket, one transact per connection
 *  - request header {u32 pid, u32 magic 0x35670889, u32 code, u32 size}
 *    followed by an NPCParam payload (raw fields, each padded to a
 *    4-byte boundary; int32 = 4 bytes LE, cstring = bytes incl NUL)
 *  - reply header {u32 pid, u32 magic, u32 result, u32 size} + payload
 *  - manager codes: 1 join(name,pid), 2 exit(name,pid),
 *    5 (int,int,name), 6 cookie-signal(int x4, blob),
 *    11 (name,name)->16B reply, 13/19/20/21 blob events,
 *    14/15 (int,int), 16 (name)->0x32B reply, 17 (int), 18 (int),
 *    22 (int,name), 23 (int)->0x600B reply
 *
 * Vendor app-lifecycle events (the AM_Class callback in libappmgr)
 * are intentionally NOT reproduced: joining apps are registered and
 * code 6 cookie signals are accepted, everything else is acked.
 * In particular this broker never spawns apps. Per-app listeners
 * <prefix><pid> are bound on join (as the vendor per-app
 * NAMMgrServer instances do) and served with the same dispatch.
 */
#define _POSIX_C_SOURCE 200809L
#include <errno.h>
#include <poll.h>
#include <stddef.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include "oa-bwl.h"

#define NPC_MAGIC 0x35670889u
#define HDR_SIZE 16u
#define MAX_PAYLOAD (1u << 20)
#define MAX_APPS 100
#define DEFAULT_PATH "/tmp/.NPC.COM.NOVATEK.COMP.NAM"

static const char *g_path = DEFAULT_PATH;
static const char *g_app_prefix = DEFAULT_PATH;
static const char *g_bwl_path;
static const char *g_bwl_iface = "eth1";
static int g_bwl_test;
static struct oa_bwl *g_bwl;
static volatile sig_atomic_t g_stop;

struct app_slot {
    int used;
    int pid;
    char name[64];
    int lfd; /* per-app listener, -1 if none */
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
};

static struct app_slot g_apps[MAX_APPS];
static int g_main_lfd = -1;

#define MAX_EXTRA 8
static struct {
    int lfd;
    char path[sizeof(((struct sockaddr_un *)0)->sun_path)];
} g_extra[MAX_EXTRA];
static int g_nextra;

static void logmsg(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fprintf(stderr, "oa-nambroker: ");
    vfprintf(stderr, fmt, ap);
    fprintf(stderr, "\n");
    fflush(stderr);
    va_end(ap);
}

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

/* ---------- socket helpers ---------- */

static int read_full(int fd, void *buf, size_t n)
{
    unsigned char *p = buf;
    while (n > 0) {
        ssize_t r = recv(fd, p, n, 0);
        if (r < 0) {
            if (errno == EINTR && !g_stop)
                continue;
            return -1;
        }
        if (r == 0)
            return -1;
        p += (size_t)r;
        n -= (size_t)r;
    }
    return 0;
}

static int write_full(int fd, const void *buf, size_t n)
{
    const unsigned char *p = buf;
    while (n > 0) {
        ssize_t r = send(fd, p, n, MSG_NOSIGNAL);
        if (r < 0) {
            if (errno == EINTR && !g_stop)
                continue;
            return -1;
        }
        if (r == 0)
            return -1;
        p += (size_t)r;
        n -= (size_t)r;
    }
    return 0;
}

static uint32_t get32(const unsigned char *p)
{
    uint32_t v;
    memcpy(&v, p, sizeof v);
    return v;
}

static void put32(unsigned char *p, uint32_t v)
{
    memcpy(p, &v, sizeof v);
}

static int bind_listener(const char *path)
{
    struct sockaddr_un un;
    size_t len = strlen(path);
    if (len >= sizeof un.sun_path) {
        logmsg("path too long: %s", path);
        return -1;
    }
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        logmsg("socket: %s", strerror(errno));
        return -1;
    }
    memset(&un, 0, sizeof un);
    un.sun_family = AF_UNIX;
    memcpy(un.sun_path, path, len + 1);
    unlink(path);
    if (bind(fd, (struct sockaddr *)&un, (socklen_t)(offsetof(struct sockaddr_un, sun_path) + len + 1)) < 0) {
        logmsg("bind %s: %s", path, strerror(errno));
        close(fd);
        return -1;
    }
    if (listen(fd, 20) < 0) {
        logmsg("listen %s: %s", path, strerror(errno));
        close(fd);
        unlink(path);
        return -1;
    }
    chmod(path, 0777);
    /* Listeners stay blocking: the poll loop accepts one connection
     * per wakeup (pending ones re-trigger poll immediately). This
     * also avoids fcntl, whose GLIBC_2.28 version in the cross
     * headers would not run on the TV's glibc 2.23. */
    return fd;
}

/* ---------- NPCParam reader / reply builder ---------- */

struct reader {
    const unsigned char *data;
    uint32_t size;
    uint32_t pos;
};

static uint32_t align4(uint32_t n)
{
    return (n + 3u) & ~3u;
}

static int32_t rd_int32(struct reader *r)
{
    if (align4(r->pos) + 4u > r->size || r->pos + 4u > r->size)
        return 0;
    int32_t v = (int32_t)get32(r->data + r->pos);
    r->pos += 4;
    return v;
}

/* Copies the cstring (without terminator) into out; advances past
 * the aligned end. Returns length or -1 when unterminated. */
static int rd_cstring(struct reader *r, char *out, size_t outsz)
{
    if (r->pos >= r->size)
        return -1;
    const unsigned char *s = r->data + r->pos;
    size_t rem = r->size - r->pos;
    const unsigned char *nul = memchr(s, 0, rem);
    if (!nul)
        return -1;
    size_t len = (size_t)(nul - s);
    if (out && outsz > 0) {
        size_t cpy = len < outsz - 1 ? len : outsz - 1;
        memcpy(out, s, cpy);
        out[cpy] = 0;
    }
    r->pos += (uint32_t)align4((uint32_t)len + 1u);
    return (int)len;
}

struct reply {
    unsigned char *data;
    uint32_t len;
    uint32_t cap;
};

static int rep_reserve(struct reply *rb, uint32_t extra)
{
    if (rb->len + extra <= rb->cap)
        return 0;
    uint32_t ncap = rb->cap ? rb->cap : 64;
    while (ncap < rb->len + extra)
        ncap *= 2;
    unsigned char *nd = realloc(rb->data, ncap);
    if (!nd)
        return -1;
    rb->data = nd;
    rb->cap = ncap;
    return 0;
}

static void rep_zeros(struct reply *rb, uint32_t n)
{
    if (rep_reserve(rb, n) < 0)
        return;
    memset(rb->data + rb->len, 0, n);
    rb->len += n;
}

static void rep_int32(struct reply *rb, int32_t v)
{
    if (rep_reserve(rb, 4) < 0)
        return;
    put32(rb->data + rb->len, (uint32_t)v);
    rb->len += 4;
}

static void rep_cstring(struct reply *rb, const char *s)
{
    size_t n = s ? strlen(s) : 0;
    uint32_t a = align4((uint32_t)n + 1u);
    if (rep_reserve(rb, a) < 0)
        return;
    memset(rb->data + rb->len, 0, a);
    if (n)
        memcpy(rb->data + rb->len, s, n);
    rb->len += a;
}

static void rep_blob(struct reply *rb, const void *data, uint32_t n)
{
    uint32_t a = align4(n);
    if (rep_reserve(rb, a) < 0)
        return;
    memset(rb->data + rb->len, 0, a);
    if (n && data)
        memcpy(rb->data + rb->len, data, n);
    rb->len += a;
}

static int rd_blob(struct reader *r, void *out, uint32_t n)
{
    uint32_t a = align4(n);
    if (r->pos > r->size || r->size - r->pos < a)
        return -1;
    if (out && n)
        memcpy(out, r->data + r->pos, n);
    r->pos += a;
    return 0;
}

static int32_t bwl_stat(int rc)
{
    return rc == 0 ? 0 : -1;
}

/* ---------- registry ---------- */

static struct app_slot *find_app_by_pid(int pid)
{
    for (int i = 0; i < MAX_APPS; i++)
        if (g_apps[i].used && g_apps[i].pid == pid)
            return &g_apps[i];
    return NULL;
}

static void app_slot_clear(struct app_slot *a)
{
    if (a->lfd >= 0) {
        close(a->lfd);
        unlink(a->path);
    }
    memset(a, 0, sizeof *a);
    a->lfd = -1;
}

/* Returns slot index or -1 when the registry is full. Rejoining the
 * same pid replaces the previous entry (vendor joinApps deletes the
 * old NAMAppClient/per-app server for that pid first). */
static int registry_join(const char *name, int pid)
{
    struct app_slot *a = find_app_by_pid(pid);
    if (a) {
        app_slot_clear(a);
    } else {
        for (int i = 0; i < MAX_APPS; i++) {
            if (!g_apps[i].used) {
                a = &g_apps[i];
                break;
            }
        }
        if (!a)
            return -1;
    }
    a->used = 1;
    a->pid = pid;
    a->lfd = -1;
    snprintf(a->name, sizeof a->name, "%s", name ? name : "");
    /* Per-app listener: vendor binds "<prefix><pid>" with no
     * separator (e.g. /tmp/.NPC.COM.NOVATEK.COMP.NAM1792). */
    int n = snprintf(a->path, sizeof a->path, "%s%d", g_app_prefix, pid);
    if (n > 0 && (size_t)n < sizeof a->path) {
        a->lfd = bind_listener(a->path);
        if (a->lfd < 0)
            logmsg("join pid=%d: per-app bind %s failed (continuing)", pid,
                   a->path);
    }
    logmsg("join pid=%d name=%s%s", pid, a->name,
           a->lfd >= 0 ? "" : " (no per-app listener)");
    return 0;
}

static int registry_exit(int pid)
{
    struct app_slot *a = find_app_by_pid(pid);
    if (!a)
        return -1;
    logmsg("exit pid=%d name=%s", pid, a->name);
    app_slot_clear(a);
    return 0;
}

/* ---------- dispatch ---------- */

static int32_t dispatch(uint32_t code, const unsigned char *payload,
                        uint32_t size, struct reply *rb)
{
    struct reader r = { payload, size, 0 };
    char name[64];
    switch (code) {
    case 1: { /* joinApps(name, pid) */
        name[0] = 0;
        rd_cstring(&r, name, sizeof name);
        int32_t pid = rd_int32(&r);
        return registry_join(name, pid) == 0 ? 0 : -1;
    }
    case 2: { /* exitApps(name, pid) */
        name[0] = 0;
        rd_cstring(&r, name, sizeof name);
        int32_t pid = rd_int32(&r);
        return registry_exit(pid);
    }
    case 5: /* AM event 4: (int, int, name) - ack only */
        (void)rd_int32(&r);
        (void)rd_int32(&r);
        name[0] = 0;
        (void)rd_cstring(&r, name, sizeof name);
        logmsg("code5 int,int,%s (ack)", name);
        return 0;
    case 6: /* replyCommand cookie signal: find pid, signal. Ack. */
        {
            int32_t pid = rd_int32(&r);
            int32_t cookie = rd_int32(&r);
            logmsg("code6 signal pid=%d cookie=%d (ack)", pid, cookie);
            return 0;
        }
    case 11: /* (name, name) -> 16-byte reply (vendor fills via AM cb) */
        rep_zeros(rb, 16);
        return 0;
    case 13:
    case 19:
    case 20:
    case 21: /* blob events - ack only */
        logmsg("code%u blob event size=%u (ack)", code, size);
        return 0;
    case 14:
    case 15: /* (int, int) events - ack only */
        (void)rd_int32(&r);
        (void)rd_int32(&r);
        return 0;
    case 16: /* (name) -> 0x32-byte reply */
        rep_zeros(rb, 0x32);
        return 0;
    case 17: /* (int) event - ack only */
        (void)rd_int32(&r);
        return 0;
    case 18: /* (int bool) event - ack only */
        (void)rd_int32(&r);
        return 0;
    case 22: /* (int, name) event - ack only */
        (void)rd_int32(&r);
        name[0] = 0;
        (void)rd_cstring(&r, name, sizeof name);
        return 0;
    case 23: /* (int) -> 0x600-byte reply */
        rep_zeros(rb, 0x600);
        return 0;
    default:
        logmsg("code%u unknown (ack)", code);
        return 0;
    }
}

/* PRIVSERVER BWL service: matches common/network_bwl.c wire replies.
 * Stock privserver CNPCPrivCtrlServer handled these command ids; the
 * BWL backend keeps the existing kernel WiFi interface intact. */
static int32_t dispatch_bwl(uint32_t code, const unsigned char *payload,
                            uint32_t size, struct reply *rb)
{
    struct reader r = { payload, size, 0 };
    char s1[256], s2[256];
    char out[512];
    int32_t a, b, c;
    switch (code) {
    case 0x15: { /* BrcmInit: CString -> CString, Int32, Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        int handle = 0;
        int rc = g_bwl ? oa_bwl_init(g_bwl, &handle) : -ENODEV;
        rep_cstring(rb, "BrcmInit");
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? handle : 0);
        return 0;
    }
    case 0x16: { /* BwlUp: CString -> CString, Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        int rc = g_bwl ? oa_bwl_up(g_bwl) : -ENODEV;
        rep_cstring(rb, "BwlUp");
        rep_int32(rb, bwl_stat(rc));
        return 0;
    }
    case 0x21: { /* BwlDown: CString -> Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        rep_int32(rb, bwl_stat(g_bwl ? oa_bwl_down(g_bwl) : -ENODEV));
        return 0;
    }
    case 0x20: { /* BwlIsUp: CString -> Int32, Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        int up = 0;
        int rc = g_bwl ? oa_bwl_is_up(g_bwl, &up) : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? up : 0);
        return 0;
    }
    case 0x1c: { /* BwlScan: CString, CString -> CString, Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        (void)rd_cstring(&r, s2, sizeof s2);
        int rc = g_bwl ? oa_bwl_scan(g_bwl) : -ENODEV;
        rep_cstring(rb, "BwlScan");
        rep_int32(rb, bwl_stat(rc));
        return 0;
    }
    case 0x1d: { /* BwlGetApNum: CString -> Int32, Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        unsigned n = g_bwl ? oa_bwl_scan_num(g_bwl) : 0;
        rep_int32(rb, g_bwl ? 0 : -1);
        rep_int32(rb, (int32_t)n);
        return 0;
    }
    case 0x1e: { /* BwlGetScanResults: CString -> Int32, Int32, raw */
        (void)rd_cstring(&r, s1, sizeof s1);
        unsigned n = g_bwl ? oa_bwl_scan_num(g_bwl) : 0;
        int rc = g_bwl ? 0 : -ENODEV;
        rep_int32(rb, (int32_t)n);
        rep_int32(rb, bwl_stat(rc));
        if (rc == 0 && n > 0) {
            unsigned char *raw = calloc(n, 196);
            if (raw &&
                oa_bwl_scan_results(g_bwl, raw, (size_t)n * 196) == 0)
                rep_blob(rb, raw, n * 196);
            free(raw);
        }
        return 0;
    }
    case 0x22: { /* BwlGetLinkStatus: CString -> Int32, Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        int link = 0;
        int rc = g_bwl ? oa_bwl_link_status(g_bwl, &link) : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? link : 0);
        return 0;
    }
    case 0x23: { /* BwlGetSupAuthStatus: CString -> Int32, Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        int st = 0;
        int rc = g_bwl ? oa_bwl_sup_auth_status(g_bwl, &st) : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? st : 0);
        return 0;
    }
    case 0x1f: { /* BwlDisconnect: CString -> Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        rep_int32(rb, bwl_stat(g_bwl ? oa_bwl_disconnect(g_bwl) : -ENODEV));
        return 0;
    }
    case 0x27: { /* IsPresent: Int32(cap) -> Int32, Int32, CString */
        a = rd_int32(&r);
        if (a <= 0 || a > 512)
            a = 512;
        int present = 0;
        char name[512];
        memset(name, 0, sizeof name);
        int rc = g_bwl ? oa_bwl_is_present(g_bwl, &present, name,
                                           (size_t)a) : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? present : 0);
        rep_cstring(rb, rc == 0 ? name : "");
        return 0;
    }
    case 0x2b: { /* GetConnectedInfo: empty -> Int32, Int32(len), blob */
        unsigned char info[512];
        uint32_t len = 0;
        int rc = g_bwl ? oa_bwl_connected_info(g_bwl, info, sizeof info,
                                                &len) : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? (int32_t)len : 0);
        if (rc == 0 && len)
            rep_blob(rb, info, len);
        return 0;
    }
    case 0x2a: { /* GetCredential: empty -> Int32, Int32 len1, Int32 len2, blobs */
        unsigned char b1[256], b2[256];
        uint32_t l1 = 0, l2 = 0;
        int rc = g_bwl ? oa_bwl_credential(g_bwl, b1, sizeof b1, b2,
                                           sizeof b2, &l1, &l2) : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? (int32_t)l1 : 0);
        rep_int32(rb, rc == 0 ? (int32_t)l2 : 0);
        if (rc == 0 && l1)
            rep_blob(rb, b1, l1);
        if (rc == 0 && l2)
            rep_blob(rb, b2, l2);
        return 0;
    }
    case 0x2d: { /* ConnectAp: Int32 len1, Int32 len2, blob, blob -> Int32 */
        a = rd_int32(&r);
        b = rd_int32(&r);
        if (a < 0 || b < 0 || a > 65536 || b > 65536) {
            rep_int32(rb, -1);
            return 0;
        }
        unsigned char *blob1 = a ? calloc(1, (size_t)a) : NULL;
        int bad = (a && (!blob1 || rd_blob(&r, blob1, (uint32_t)a) != 0));
        if (!bad && b && rd_blob(&r, NULL, (uint32_t)b) != 0)
            bad = 1;
        int rc = (!bad && g_bwl) ? oa_bwl_connect(g_bwl, blob1, (size_t)a)
                                 : (bad ? -EINVAL : -ENODEV);
        free(blob1);
        rep_int32(rb, bwl_stat(rc));
        return 0;
    }
    case 0x2e: { /* SetAp: Int32 len1, Int32 len2, blob, blob -> Int32 */
        a = rd_int32(&r);
        b = rd_int32(&r);
        if (a < 0 || b < 0 || a > 65536 || b > 65536) {
            rep_int32(rb, -1);
            return 0;
        }
        unsigned char *blob1 = a ? calloc(1, (size_t)a) : NULL;
        unsigned char *blob2 = b ? calloc(1, (size_t)b) : NULL;
        int bad = (a && (!blob1 || rd_blob(&r, blob1, (uint32_t)a) != 0)) ||
                  (b && (!blob2 || rd_blob(&r, blob2, (uint32_t)b) != 0));
        int rc = (!bad && g_bwl) ? oa_bwl_set_ap(g_bwl, blob1 ? blob1 : (void *)"",
                                                 (uint32_t)a,
                                                 blob2 ? blob2 : (void *)"",
                                                 (uint32_t)b)
                                 : (bad ? -EINVAL : -ENODEV);
        free(blob1);
        free(blob2);
        rep_int32(rb, bwl_stat(rc));
        return 0;
    }
    case 0x2c: /* WpsInit: empty -> Int32 */
        rep_int32(rb, bwl_stat(g_bwl ? oa_bwl_wps_init(g_bwl) : -ENODEV));
        return 0;
    case 0x24: { /* WpsAbort: CString -> Int32 */
        (void)rd_cstring(&r, s1, sizeof s1);
        rep_int32(rb, bwl_stat(g_bwl ? oa_bwl_wps_abort(g_bwl) : -ENODEV));
        return 0;
    }
    case 0x2f: { /* WpsStart: Int32 handle, Int32 type, CString -> Int32, Int32 */
        a = rd_int32(&r);
        b = rd_int32(&r);
        s1[0] = 0;
        (void)rd_cstring(&r, s1, sizeof s1);
        uint32_t pin = 0;
        int rc = g_bwl ? oa_bwl_wps_start(g_bwl, (int)b, s1, &pin) : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_int32(rb, rc == 0 ? (int32_t)pin : 0);
        (void)a;
        return 0;
    }
    case 0x25: { /* WpsConnectByPb: CString, CString, Int32 -> Int32, CString */
        s1[0] = 0;
        s2[0] = 0;
        (void)rd_cstring(&r, s1, sizeof s1);
        (void)rd_cstring(&r, s2, sizeof s2);
        a = rd_int32(&r);
        if (a <= 0 || a > (int32_t)sizeof out)
            a = (int32_t)sizeof out;
        memset(out, 0, sizeof out);
        int rc = g_bwl ? oa_bwl_wps_connect_pb(g_bwl, s2, out, (size_t)a)
                       : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_cstring(rb, rc == 0 ? out : "");
        return 0;
    }
    case 0x26: { /* WpsConnectByPin: CString x3, Int32, Int32 -> Int32, CString */
        s1[0] = 0;
        s2[0] = 0;
        char s3[128];
        s3[0] = 0;
        (void)rd_cstring(&r, s1, sizeof s1);
        (void)rd_cstring(&r, s2, sizeof s2);
        (void)rd_cstring(&r, s3, sizeof s3);
        a = rd_int32(&r);
        b = rd_int32(&r);
        if (b <= 0 || b > (int32_t)sizeof out)
            b = (int32_t)sizeof out;
        memset(out, 0, sizeof out);
        int rc = g_bwl ? oa_bwl_wps_connect_pin(g_bwl, s2, s3, (int)a, out,
                                                (size_t)b)
                       : -ENODEV;
        rep_int32(rb, bwl_stat(rc));
        rep_cstring(rb, rc == 0 ? out : "");
        (void)c;
        return 0;
    }
    default:
        logmsg("bwl: code=%u size=%u unknown (ack)", code, size);
        return 0;
    }
}

/* Generic ack for extra service paths (e.g. PQMGR): read header,
 * log, reply result=0 with empty payload. Protocol-specific
 * replies can be added per code once observed. */
static void handle_conn_extra(int fd)
{
    struct timeval tv;
    tv.tv_sec = 5;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    unsigned char hdr[HDR_SIZE];
    if (read_full(fd, hdr, sizeof hdr) < 0)
        return;
    uint32_t pid = get32(hdr + 0);
    uint32_t magic = get32(hdr + 4);
    uint32_t code = get32(hdr + 8);
    uint32_t size = get32(hdr + 12);
    if (magic != NPC_MAGIC) {
        logmsg("extra: bad magic %#x from pid=%u (closing)", magic, pid);
        return;
    }
    if (size > MAX_PAYLOAD) {
        logmsg("extra: oversize %u from pid=%u code=%u (closing)", size,
               pid, code);
        return;
    }
    unsigned char sinkbuf[256];
    uint32_t left = size;
    while (left > 0) {
        uint32_t chunk = left > sizeof sinkbuf ? sizeof sinkbuf : left;
        if (read_full(fd, sinkbuf, chunk) < 0)
            return;
        left -= chunk;
    }
    logmsg("extra: code=%u size=%u pid=%u (ack0)", code, size, pid);
    unsigned char rhdr[HDR_SIZE];
    put32(rhdr + 0, (uint32_t)getpid());
    put32(rhdr + 4, NPC_MAGIC);
    put32(rhdr + 8, 0);
    put32(rhdr + 12, 0);
    (void)write_full(fd, rhdr, sizeof rhdr);
}

static void handle_conn_mode(int fd, int bwl)
{
    struct timeval tv;
    tv.tv_sec = 5;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);

    unsigned char hdr[HDR_SIZE];
    if (read_full(fd, hdr, sizeof hdr) < 0)
        return;
    uint32_t pid = get32(hdr + 0);
    uint32_t magic = get32(hdr + 4);
    uint32_t code = get32(hdr + 8);
    uint32_t size = get32(hdr + 12);
    if (magic != NPC_MAGIC) {
        logmsg("bad magic %#x from pid=%u (closing)", magic, pid);
        return;
    }
    if (size > MAX_PAYLOAD) {
        logmsg("oversize payload %u from pid=%u code=%u (closing)", size,
               pid, code);
        return;
    }
    unsigned char *payload = NULL;
    if (size > 0) {
        payload = malloc(size);
        if (!payload)
            return;
        if (read_full(fd, payload, size) < 0) {
            free(payload);
            return;
        }
    }
    struct reply rb = { NULL, 0, 0 };
    int32_t result = bwl ? dispatch_bwl(code, payload, size, &rb)
                         : dispatch(code, payload, size, &rb);
    free(payload);

    unsigned char rhdr[HDR_SIZE];
    put32(rhdr + 0, (uint32_t)getpid());
    put32(rhdr + 4, NPC_MAGIC);
    put32(rhdr + 8, (uint32_t)result);
    put32(rhdr + 12, rb.len);
    if (write_full(fd, rhdr, sizeof rhdr) == 0 && rb.len > 0)
        (void)write_full(fd, rb.data, rb.len);
    free(rb.data);
}

static void handle_conn(int fd)
{
    handle_conn_mode(fd, 0);
}

static void cleanup_and_exit(void)
{
    if (g_main_lfd >= 0) {
        close(g_main_lfd);
        unlink(g_path);
    }
    for (int i = 0; i < MAX_APPS; i++)
        if (g_apps[i].used)
            app_slot_clear(&g_apps[i]);
    for (int i = 0; i < g_nextra; i++) {
        if (g_extra[i].lfd >= 0) {
            close(g_extra[i].lfd);
            unlink(g_extra[i].path);
        }
    }
    if (g_bwl_path) {
        unlink(g_bwl_path);
        g_bwl_path = NULL;
    }
    if (g_bwl) {
        oa_bwl_destroy(g_bwl);
        g_bwl = NULL;
    }
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--path") == 0 && i + 1 < argc) {
            g_path = argv[++i];
        } else if (strcmp(argv[i], "--app-prefix") == 0 && i + 1 < argc) {
            g_app_prefix = argv[++i];
        } else if (strcmp(argv[i], "--bwl-path") == 0 && i + 1 < argc) {
            g_bwl_path = argv[++i];
        } else if (strcmp(argv[i], "--bwl-iface") == 0 && i + 1 < argc) {
            g_bwl_iface = argv[++i];
        } else if (strcmp(argv[i], "--bwl-test") == 0) {
            g_bwl_test = 1;
        } else if (strcmp(argv[i], "--extra-path") == 0 && i + 1 < argc) {
            if (g_nextra < MAX_EXTRA) {
                const char *p = argv[++i];
                snprintf(g_extra[g_nextra].path,
                         sizeof g_extra[g_nextra].path, "%s", p);
                g_extra[g_nextra].lfd = -1;
                g_nextra++;
            } else {
                fprintf(stderr, "oa-nambroker: too many --extra-path\n");
                return 2;
            }
        } else if (strcmp(argv[i], "--help") == 0 ||
                   strcmp(argv[i], "-h") == 0) {
            printf("usage: %s [--path PATH] [--app-prefix PREFIX]\n"
                   "  [--bwl-path PATH] [--bwl-iface IFACE] [--bwl-test]\n"
                   "  [--extra-path PATH]\n"
                   "defaults: %s\n",
                   argv[0], DEFAULT_PATH);
            return 0;
        } else {
            fprintf(stderr, "oa-nambroker: unknown arg %s\n", argv[i]);
            return 2;
        }
    }

    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    for (int i = 0; i < MAX_APPS; i++)
        g_apps[i].lfd = -1;

    g_main_lfd = bind_listener(g_path);
    if (g_main_lfd < 0)
        return 1;
    logmsg("listening on %s (pid=%d)", g_path, (int)getpid());
    for (int i = 0; i < g_nextra; i++) {
        g_extra[i].lfd = bind_listener(g_extra[i].path);
        if (g_extra[i].lfd < 0)
            logmsg("extra-path %s bind failed (continuing)",
                   g_extra[i].path);
        else
            logmsg("extra listening on %s", g_extra[i].path);
    }
    int bwl_lfd = -1;
    if (g_bwl_path) {
        g_bwl_path = strdup(g_bwl_path);
        if (!g_bwl_path)
            return 1;
        g_bwl = oa_bwl_create(g_bwl_iface, g_bwl_test);
        if (!g_bwl) {
            logmsg("bwl backend create failed");
            return 1;
        }
        bwl_lfd = bind_listener(g_bwl_path);
        if (bwl_lfd < 0) {
            logmsg("bwl-path %s bind failed", g_bwl_path);
            return 1;
        }
        logmsg("bwl listening on %s (iface=%s test=%d)", g_bwl_path,
               g_bwl_iface, g_bwl_test);
    }

    while (!g_stop) {
        struct pollfd pfds[2 + MAX_EXTRA + MAX_APPS];
        int kinds[2 + MAX_EXTRA + MAX_APPS]; /* 0 main, 1 app, 2 extra, 3 bwl */
        int nfd = 0;
        pfds[nfd].fd = g_main_lfd;
        pfds[nfd].events = POLLIN;
        pfds[nfd].revents = 0;
        kinds[nfd] = 0;
        nfd++;
        if (bwl_lfd >= 0) {
            pfds[nfd].fd = bwl_lfd;
            pfds[nfd].events = POLLIN;
            pfds[nfd].revents = 0;
            kinds[nfd] = 3;
            nfd++;
        }
        for (int i = 0; i < g_nextra; i++) {
            if (g_extra[i].lfd >= 0) {
                pfds[nfd].fd = g_extra[i].lfd;
                pfds[nfd].events = POLLIN;
                pfds[nfd].revents = 0;
                kinds[nfd] = 2;
                nfd++;
            }
        }
        for (int i = 0; i < MAX_APPS; i++) {
            if (g_apps[i].used && g_apps[i].lfd >= 0) {
                pfds[nfd].fd = g_apps[i].lfd;
                pfds[nfd].events = POLLIN;
                pfds[nfd].revents = 0;
                kinds[nfd] = 1;
                nfd++;
            }
        }
        int pr = poll(pfds, (nfds_t)nfd, 1000);
        if (pr < 0) {
            if (errno == EINTR)
                continue;
            logmsg("poll: %s", strerror(errno));
            break;
        }
        if (pr == 0)
            continue;
        for (int i = 0; i < nfd; i++) {
            if (!(pfds[i].revents & POLLIN))
                continue;
            int cfd = accept(pfds[i].fd, NULL, NULL);
            if (cfd < 0) {
                if (errno != EINTR)
                    logmsg("accept: %s", strerror(errno));
                continue;
            }
            if (kinds[i] == 2)
                handle_conn_extra(cfd);
            else if (kinds[i] == 3)
                handle_conn_mode(cfd, 1);
            else
                handle_conn(cfd);
            close(cfd);
            if (g_stop)
                break;
        }
    }

    logmsg("stopping");
    if (bwl_lfd >= 0)
        close(bwl_lfd);
    cleanup_and_exit();
    return 0;
}
