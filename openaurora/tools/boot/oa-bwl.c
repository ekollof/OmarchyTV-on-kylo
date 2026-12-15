/* oa-bwl — see oa-bwl.h. Real mode uses WEXT ioctls on the existing network
 * interface (eth1/wlan0) and never creates a competing supplicant; the vendor
 * MTK/BCM driver and any established association stay owned by the kernel. */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include <errno.h>
#include <net/if.h>
#include <linux/wireless.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "oa-bwl.h"

#define BWL_RECORD_SIZE 196u
#define BWL_CRED_SIZE 132u
#define MAX_SCAN 64

struct oa_bwl {
    char iface[IFNAMSIZ];
    int test;
    int handle;
    int up;
    int wps_init;
    int wps_type;
    uint32_t wps_pin;
    unsigned nscan;
    unsigned char scan[(size_t)MAX_SCAN * BWL_RECORD_SIZE];
    unsigned char cred[BWL_CRED_SIZE];
    size_t cred_len;
    int connected;
    char ssid[40];
};

static int iface_exists(const char *name)
{
    char path[128];
    snprintf(path, sizeof path, "/sys/class/net/%s", name);
    struct stat st;
    return stat(path, &st) == 0;
}

struct oa_bwl *oa_bwl_create(const char *iface, int test_mode)
{
    struct oa_bwl *bwl = calloc(1, sizeof *bwl);
    if (!bwl)
        return NULL;
    bwl->test = test_mode ? 1 : 0;
    bwl->cred_len = 0;
    if (test_mode) {
        snprintf(bwl->iface, sizeof bwl->iface, "%s",
                 iface && *iface ? iface : "eth1");
        return bwl;
    }
    const char *cand = iface && *iface ? iface : getenv("OA_BWL_IFACE");
    if (cand && *cand)
        snprintf(bwl->iface, sizeof bwl->iface, "%s", cand);
    else if (iface_exists("eth1"))
        snprintf(bwl->iface, sizeof bwl->iface, "eth1");
    else if (iface_exists("wlan0"))
        snprintf(bwl->iface, sizeof bwl->iface, "wlan0");
    else
        snprintf(bwl->iface, sizeof bwl->iface, "eth1");
    return bwl;
}

void oa_bwl_destroy(struct oa_bwl *bwl)
{
    free(bwl);
}

static int ifreq_ioctl(struct oa_bwl *bwl, unsigned long req, struct ifreq *ifr)
{
    if (!bwl || bwl->test || bwl->iface[0] == '\0')
        return -ENODEV;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -errno;
    memset(ifr->ifr_name, 0, sizeof ifr->ifr_name);
    snprintf(ifr->ifr_name, sizeof ifr->ifr_name, "%s", bwl->iface);
    int rc = ioctl(fd, req, ifr);
    int err = errno;
    close(fd);
    return rc == 0 ? 0 : -err;
}

int oa_bwl_init(struct oa_bwl *bwl, int *handle_out)
{
    if (!bwl)
        return -EINVAL;
    if (!bwl->test && !iface_exists(bwl->iface))
        return -ENODEV;
    bwl->handle = bwl->test ? 42 : 1;
    if (handle_out)
        *handle_out = bwl->handle;
    return 0;
}

int oa_bwl_up(struct oa_bwl *bwl)
{
    if (!bwl)
        return -EINVAL;
    if (bwl->test) {
        bwl->up = 1;
        return 0;
    }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    int rc = ifreq_ioctl(bwl, SIOCGIFFLAGS, &ifr);
    if (rc)
        return rc;
    ifr.ifr_flags |= IFF_UP;
    rc = ifreq_ioctl(bwl, SIOCSIFFLAGS, &ifr);
    if (rc == 0)
        bwl->up = 1;
    return rc;
}

int oa_bwl_down(struct oa_bwl *bwl)
{
    if (!bwl)
        return -EINVAL;
    if (bwl->test) {
        bwl->up = 0;
        return 0;
    }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    int rc = ifreq_ioctl(bwl, SIOCGIFFLAGS, &ifr);
    if (rc)
        return rc;
    ifr.ifr_flags &= (short)~IFF_UP;
    rc = ifreq_ioctl(bwl, SIOCSIFFLAGS, &ifr);
    if (rc == 0)
        bwl->up = 0;
    return rc;
}

int oa_bwl_is_up(struct oa_bwl *bwl, int *up_out)
{
    if (!bwl || !up_out)
        return -EINVAL;
    if (bwl->test) {
        *up_out = bwl->up;
        return 0;
    }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    int rc = ifreq_ioctl(bwl, SIOCGIFFLAGS, &ifr);
    if (rc)
        return rc;
    *up_out = (ifr.ifr_flags & IFF_UP) ? 1 : 0;
    bwl->up = *up_out;
    return 0;
}

int oa_bwl_link_status(struct oa_bwl *bwl, int *status_out)
{
    if (!bwl || !status_out)
        return -EINVAL;
    if (bwl->test) {
        *status_out = bwl->up ? 2 : 0;
        return 0;
    }
    struct ifreq ifr;
    memset(&ifr, 0, sizeof ifr);
    int rc = ifreq_ioctl(bwl, SIOCGIFFLAGS, &ifr);
    if (rc)
        return rc;
    if (!(ifr.ifr_flags & IFF_UP))
        *status_out = 0;
    else if (ifr.ifr_flags & IFF_RUNNING)
        *status_out = 2;
    else
        *status_out = 1;
    return 0;
}

static void put_i32(unsigned char *p, int32_t v)
{
    memcpy(p, &v, sizeof v);
}

static unsigned char *scan_record(struct oa_bwl *bwl, unsigned idx)
{
    return bwl->scan + (size_t)idx * BWL_RECORD_SIZE;
}

/* Decode a WEXT SIOCGIWSCAN stream into the vendor 196-byte record shape
 * used by our network provider (RSSI int32 at 0, SSID at 121, BSSID at 160). */
static unsigned parse_wext_scan(struct oa_bwl *bwl, const unsigned char *buf,
                                size_t len)
{
    unsigned found = 0;
    unsigned current = (unsigned)-1;
    size_t off = 0;
    while (off + 4 <= len && found < MAX_SCAN) {
        uint16_t elen = 0, cmd = 0;
        memcpy(&elen, buf + off, 2);
        memcpy(&cmd, buf + off + 2, 2);
        if (elen < 4 || off + elen > len)
            break;
        const unsigned char *ev = buf + off;
        const unsigned char *payload = ev + 4;
        size_t plen = (size_t)elen - 4;
        if (cmd == SIOCGIWAP && plen >= sizeof(struct sockaddr)) {
            if (found >= MAX_SCAN)
                break;
            current = found++;
            unsigned char *rec = scan_record(bwl, current);
            memset(rec, 0, BWL_RECORD_SIZE);
            const struct sockaddr *sa =
                (const struct sockaddr *)(const void *)payload;
            memcpy(rec + 160, sa->sa_data, 6);
            put_i32(rec, -100);
        } else if (current != (unsigned)-1 && cmd == SIOCGIWESSID &&
                   elen >= 8) {
            /* Point events in the scan stream omit the userspace pointer:
             * [len][cmd][length u16][flags u16][payload]. */
            uint16_t slen = 0;
            memcpy(&slen, ev + 4, 2);
            size_t avail = (size_t)elen - 8;
            if (slen > avail)
                slen = (uint16_t)avail;
            if (slen > 32)
                slen = 32;
            unsigned char *rec = scan_record(bwl, current);
            memset(rec + 121, 0, 40);
            memcpy(rec + 121, ev + 8, slen);
        } else if (current != (unsigned)-1 && cmd == IWEVQUAL &&
                   plen >= sizeof(struct iw_quality)) {
            struct iw_quality q;
            memcpy(&q, payload, sizeof q);
            int rssi = (int)q.level;
            if (q.updated & IW_QUAL_DBM) {
                if (rssi > 63)
                    rssi -= 256;
            } else if (rssi >= 0) {
                rssi -= 100;
            }
            unsigned char *rec = scan_record(bwl, current);
            put_i32(rec, rssi);
        }
        off += elen;
    }
    return found;
}

int oa_bwl_scan(struct oa_bwl *bwl)
{
    if (!bwl)
        return -EINVAL;
    if (bwl->test) {
        static const struct { int rssi; const char *ssid;
                              unsigned char mac[6]; } aps[] = {
            { -40, "Office", { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 } },
            { -70, "Guest", { 0x02, 0x66, 0x77, 0x88, 0x99, 0xaa } },
            { -85, "Lab", { 0x02, 0xbb, 0xcc, 0xdd, 0xee, 0xff } },
        };
        bwl->nscan = 0;
        for (unsigned i = 0; i < sizeof aps / sizeof aps[0]; i++) {
            unsigned char *rec = scan_record(bwl, bwl->nscan++);
            memset(rec, 0, BWL_RECORD_SIZE);
            put_i32(rec, aps[i].rssi);
            snprintf((char *)rec + 121, 33, "%s", aps[i].ssid);
            memcpy(rec + 160, aps[i].mac, 6);
        }
        return 0;
    }
    if (!iface_exists(bwl->iface))
        return -ENODEV;
    struct iwreq wrq;
    memset(&wrq, 0, sizeof wrq);
    snprintf(wrq.ifr_name, sizeof wrq.ifr_name, "%s", bwl->iface);
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -errno;
    int rc = ioctl(fd, SIOCSIWSCAN, &wrq);
    int err = errno;
    close(fd);
    if (rc != 0 && err != EAGAIN && err != EBUSY && err != EINPROGRESS)
        return -err;
    unsigned char *buf = malloc(32768);
    if (!buf)
        return -ENOMEM;
    bwl->nscan = 0;
    for (int attempt = 0; attempt < 12 && bwl->nscan == 0; attempt++) {
        struct timespec pause = { .tv_sec = 0, .tv_nsec = 100000000L };
        (void)nanosleep(&pause, NULL);
        struct iwreq q;
        memset(&q, 0, sizeof q);
        snprintf(q.ifr_name, sizeof q.ifr_name, "%s", bwl->iface);
        q.u.data.pointer = buf;
        q.u.data.length = 32768;
        q.u.data.flags = 0;
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0)
            break;
        rc = ioctl(s, SIOCGIWSCAN, &q);
        err = errno;
        close(s);
        if (rc == 0) {
            size_t got = q.u.data.length;
            if (got > 32768)
                got = 32768;
            bwl->nscan = parse_wext_scan(bwl, buf, got);
            break;
        }
        if (err != EAGAIN && err != EBUSY)
            break;
    }
    free(buf);
    return bwl->nscan > 0 ? 0 : -EAGAIN;
}

unsigned oa_bwl_scan_num(struct oa_bwl *bwl)
{
    return bwl ? bwl->nscan : 0;
}

int oa_bwl_scan_results(struct oa_bwl *bwl, void *buf, size_t len)
{
    if (!bwl || !buf)
        return -EINVAL;
    size_t need = (size_t)bwl->nscan * BWL_RECORD_SIZE;
    if (need > len)
        need = len;
    memcpy(buf, bwl->scan, need);
    return 0;
}

int oa_bwl_connect(struct oa_bwl *bwl, const void *cred, size_t len)
{
    if (!bwl || !cred)
        return -EINVAL;
    if (len > sizeof bwl->cred)
        len = sizeof bwl->cred;
    memcpy(bwl->cred, cred, len);
    bwl->cred_len = len;
    if (bwl->test) {
        bwl->connected = 1;
        snprintf(bwl->ssid, sizeof bwl->ssid, "%s", "TestAP");
        return 0;
    }
    /* Hardware WPA association uses the stock MTK wpa_supplicant path and
     * requires cred layout/hardware acceptance; do not pretend success. */
    return -ENOTSUP;
}

int oa_bwl_disconnect(struct oa_bwl *bwl)
{
    if (!bwl)
        return -EINVAL;
    if (bwl->test) {
        bwl->connected = 0;
        bwl->ssid[0] = '\0';
        return 0;
    }
    return 0;
}

int oa_bwl_is_present(struct oa_bwl *bwl, int *present, char *name,
                      size_t name_len)
{
    if (!bwl || !present || !name || name_len == 0)
        return -EINVAL;
    int ok = bwl->test ? 1 : iface_exists(bwl->iface);
    *present = ok ? 1 : 0;
    snprintf(name, name_len, "%s", ok ? bwl->iface : "");
    return 0;
}

int oa_bwl_connected_info(struct oa_bwl *bwl, void *buf, size_t len,
                          uint32_t *out_len)
{
    if (!bwl || !buf || !out_len)
        return -EINVAL;
    char info[256];
    int n;
    if (bwl->test && bwl->connected)
        n = snprintf(info, sizeof info, "iface=%s ssid=%s", bwl->iface,
                     bwl->ssid);
    else
        n = snprintf(info, sizeof info, "iface=%s up=%d", bwl->iface,
                     bwl->up);
    if (n < 0)
        n = 0;
    if ((size_t)n > sizeof info)
        n = (int)sizeof info;
    *out_len = (uint32_t)n;
    if (len < (size_t)n)
        return -ENOSPC;
    memcpy(buf, info, (size_t)n);
    return 0;
}

int oa_bwl_credential(struct oa_bwl *bwl, void *buf1, size_t cap1, void *buf2,
                      size_t cap2, uint32_t *len1, uint32_t *len2)
{
    if (!bwl || !buf1 || !buf2 || !len1 || !len2)
        return -EINVAL;
    uint32_t n1 = (uint32_t)bwl->cred_len;
    uint32_t n2 = 0;
    *len1 = n1;
    *len2 = n2;
    if (n1 > cap1 || n2 > cap2)
        return -ENOSPC;
    if (n1)
        memcpy(buf1, bwl->cred, n1);
    return 0;
}

int oa_bwl_sup_auth_status(struct oa_bwl *bwl, int *status_out)
{
    if (!bwl || !status_out)
        return -EINVAL;
    *status_out = bwl->test ? (bwl->connected ? 4 : 0) : 0;
    return 0;
}

int oa_bwl_wps_init(struct oa_bwl *bwl)
{
    if (!bwl)
        return -EINVAL;
    bwl->wps_init = 1;
    return 0;
}

int oa_bwl_wps_start(struct oa_bwl *bwl, int type, const char *pin,
                     uint32_t *pin_out)
{
    if (!bwl)
        return -EINVAL;
    bwl->wps_type = type;
    uint32_t v = 0;
    if (pin && *pin)
        v = (uint32_t)strtoul(pin, NULL, 10);
    if (!v)
        v = 12345670u;
    bwl->wps_pin = v;
    if (pin_out)
        *pin_out = v;
    if (bwl->test)
        return 0;
    return -ENOTSUP;
}

int oa_bwl_wps_abort(struct oa_bwl *bwl)
{
    if (!bwl)
        return -EINVAL;
    bwl->wps_init = 0;
    return 0;
}

static int wps_reply(struct oa_bwl *bwl, char *out, size_t out_len)
{
    if (!bwl || !out || out_len == 0)
        return -EINVAL;
    snprintf(out, out_len, "%s", bwl->test ? "OK" : "");
    return bwl->test ? 0 : -ENOTSUP;
}

int oa_bwl_wps_connect_pb(struct oa_bwl *bwl, const char *a, char *out,
                          size_t out_len)
{
    (void)a;
    return wps_reply(bwl, out, out_len);
}

int oa_bwl_wps_connect_pin(struct oa_bwl *bwl, const char *a, const char *b,
                           int c, char *out, size_t out_len)
{
    (void)a;
    (void)b;
    (void)c;
    return wps_reply(bwl, out, out_len);
}

int oa_bwl_set_ap(struct oa_bwl *bwl, const void *blob1, uint32_t len1,
                  const void *blob2, uint32_t len2)
{
    (void)blob1;
    (void)len1;
    (void)blob2;
    (void)len2;
    if (!bwl)
        return -EINVAL;
    return bwl->test ? 0 : -ENOTSUP;
}
