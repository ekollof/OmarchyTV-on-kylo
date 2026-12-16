/* oa-bwl — see oa-bwl.h. Real mode uses WEXT ioctls for scan/up on
 * the existing network interface (eth1/wlan0). Association runs the
 * stock /vendor/wpa_supplicant (started by us: under the cold native
 * takeover no other supplicant exists) with a config generated from
 * the vendor 132-byte credential record, then a one-shot DHCP lease
 * via our oa-udhcpc.sh. */
#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <net/if.h>
#include <linux/wireless.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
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

/* Re-resolve the interface in case it appears after create (driver
 * enumeration races the daemon start at cold boot). */
static void resolve_iface(struct oa_bwl *bwl)
{
    if (bwl->test || iface_exists(bwl->iface))
        return;
    if (iface_exists("eth1"))
        snprintf(bwl->iface, sizeof bwl->iface, "eth1");
    else if (iface_exists("wlan0"))
        snprintf(bwl->iface, sizeof bwl->iface, "wlan0");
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
    /* The forced vendor name "eth1" may not exist (the kernel device
     * is wlan0 until the stock WiFi bring-up renames/aliases it);
     * fall back to an existing interface so BrcmInit does not fail
     * with ENODEV on cold takeover. */
    if (cand && *cand && iface_exists(cand))
        snprintf(bwl->iface, sizeof bwl->iface, "%s", cand);
    else if (iface_exists("eth1"))
        snprintf(bwl->iface, sizeof bwl->iface, "eth1");
    else if (iface_exists("wlan0"))
        snprintf(bwl->iface, sizeof bwl->iface, "wlan0");
    else if (cand && *cand)
        snprintf(bwl->iface, sizeof bwl->iface, "%s", cand);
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
    resolve_iface(bwl);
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
    resolve_iface(bwl);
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

/* --- real WPA association via the stock supplicant ------------------ */

#define OA_WPA_BIN "/vendor/wpa_supplicant"
#define OA_WPA_CLI "/vendor/wpa_cli"
#define OA_WPA_CONF "/tmp/oa-wpa_supplicant.conf"
#define OA_WPA_PIDFILE "/tmp/oa-wpa_supplicant.pid"
#define OA_UDHCPC_SCRIPT "/buffer/openaurora/oa-udhcpc.sh"

static void supplicant_stop(void)
{
    FILE *f = fopen(OA_WPA_PIDFILE, "r");
    if (!f)
        return;
    long pid = 0;
    if (fscanf(f, "%ld", &pid) == 1 && pid > 1)
        (void)kill((pid_t)pid, SIGTERM);
    fclose(f);
    (void)unlink(OA_WPA_PIDFILE);
}

static int spawn_wait(const char *path, char *const argv[])
{
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            (void)dup2(devnull, STDIN_FILENO);
            (void)dup2(devnull, STDOUT_FILENO);
            (void)dup2(devnull, STDERR_FILENO);
        }
        execv(path, argv);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        continue;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* Run wpa_cli status; return 0 with COMPLETED seen, 1 still pending,
 * -1 on error. */
static int supplicant_associated(const char *iface)
{
    int pipefd[2];
    if (pipe(pipefd) < 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (pid == 0) {
        (void)dup2(pipefd[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0)
            (void)dup2(devnull, STDERR_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);
        char *const args[] = { (char *)OA_WPA_CLI, "-i", (char *)iface,
                               "status", NULL };
        execv(OA_WPA_CLI, args);
        _exit(127);
    }
    close(pipefd[1]);
    char buf[2048];
    size_t used = 0;
    struct timeval tv = { 3, 0 };
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(pipefd[0], &rfds);
    int ready = select(pipefd[0] + 1, &rfds, NULL, NULL, &tv);
    if (ready > 0) {
        ssize_t n = read(pipefd[0], buf, sizeof buf - 1);
        if (n > 0) {
            used = (size_t)n;
            buf[used] = '\0';
        }
    }
    close(pipefd[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        continue;
    if (used == 0)
        return -1;
    return strstr(buf, "wpa_state=COMPLETED") ? 0 : 1;
}

static int conf_escape(FILE *f, const char *s, size_t maxlen)
{
    for (size_t i = 0; i < maxlen && s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == '"' || c == '\\')
            return -1;
        if (fputc(c, f) == EOF)
            return -1;
    }
    return 0;
}

static int dhcp_on_wlan(struct oa_bwl *bwl);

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
    /* Vendor credential record (132 bytes), recovered from
     * ice_WiFi_BRCM_ConvertCredentialsToIce/ToBwl in aurora.elf:
     *   u32@0 valid, u32@4 security (1/2/3), password @28 (65 bytes),
     *   SSID @93 (33 bytes). */
    const unsigned char *c = bwl->cred;
    uint32_t sec;
    memcpy(&sec, c + 4, sizeof sec);
    char ssid[33];
    char psk[65];
    memcpy(ssid, c + 93, sizeof ssid - 1);
    ssid[sizeof ssid - 1] = '\0';
    memcpy(psk, c + 28, sizeof psk - 1);
    psk[sizeof psk - 1] = '\0';
    if (ssid[0] == '\0')
        return -EINVAL;
    resolve_iface(bwl);
    if (!iface_exists(bwl->iface))
        return -ENODEV;
    if (access(OA_WPA_BIN, X_OK) != 0)
        return -ENOTSUP;

    FILE *f = fopen(OA_WPA_CONF, "w");
    if (!f)
        return -errno;
    (void)fputs("ctrl_interface=/var/run/wpa_supplicant\n"
                "update_config=0\nnetwork={\nssid=\"", f);
    if (conf_escape(f, ssid, sizeof ssid) < 0) {
        fclose(f);
        return -EINVAL;
    }
    (void)fputs("\"\n", f);
    if (psk[0] != '\0' && sec != 0) {
        (void)fputs("psk=\"", f);
        if (conf_escape(f, psk, sizeof psk) < 0) {
            fclose(f);
            return -EINVAL;
        }
        (void)fputs("\"\nkey_mgmt=WPA-PSK\n", f);
    } else {
        (void)fputs("key_mgmt=NONE\n", f);
    }
    (void)fputs("}\n", f);
    if (fclose(f) != 0)
        return -errno;

    supplicant_stop();
    if (oa_bwl_up(bwl) != 0)
        return -EIO;
    char *const wargs[] = { (char *)OA_WPA_BIN, "-B", "-i", bwl->iface,
                            "-Dnl80211", "-c", (char *)OA_WPA_CONF,
                            "-P", (char *)OA_WPA_PIDFILE, NULL };
    if (spawn_wait(OA_WPA_BIN, wargs) != 0) {
        /* Fall back to the WEXT driver binding. */
        char *const wargs2[] = { (char *)OA_WPA_BIN, "-B", "-i",
                                 bwl->iface, "-Dwext", "-c",
                                 (char *)OA_WPA_CONF, "-P",
                                 (char *)OA_WPA_PIDFILE, NULL };
        if (spawn_wait(OA_WPA_BIN, wargs2) != 0)
            return -EIO;
    }
    int assoc = 1;
    for (int i = 0; i < 80 && assoc != 0; i++) {
        struct timespec pause = { .tv_sec = 0, .tv_nsec = 250000000L };
        (void)nanosleep(&pause, NULL);
        assoc = supplicant_associated(bwl->iface);
    }
    if (assoc != 0) {
        supplicant_stop();
        return -ETIMEDOUT;
    }
    /* One-shot DHCP lease on the wireless interface. */
    (void)dhcp_on_wlan(bwl);
    bwl->connected = 1;
    snprintf(bwl->ssid, sizeof bwl->ssid, "%s", ssid);
    return 0;
}

int oa_bwl_disconnect(struct oa_bwl *bwl)
{
    if (!bwl)
        return -EINVAL;
    if (!bwl->test)
        supplicant_stop();
    bwl->connected = 0;
    bwl->ssid[0] = '\0';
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
    if (bwl->connected)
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

/* Run one wpa_cli command, capturing up to `cap` bytes. Returns the
 * byte count, or -1 on fork/exec failure. */
static int wpa_cli_run(const char *iface, const char *cmd, char *out,
                       size_t cap)
{
    int pipefd[2];
    if (pipe(pipefd) < 0)
        return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (pid == 0) {
        (void)dup2(pipefd[1], STDOUT_FILENO);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0)
            (void)dup2(devnull, STDERR_FILENO);
        close(pipefd[0]);
        close(pipefd[1]);
        char *const args[] = { (char *)OA_WPA_CLI, "-i", (char *)iface,
                               (char *)cmd, NULL };
        execv(OA_WPA_CLI, args);
        _exit(127);
    }
    close(pipefd[1]);
    struct timeval tv = { 3, 0 };
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(pipefd[0], &rfds);
    size_t used = 0;
    if (select(pipefd[0] + 1, &rfds, NULL, NULL, &tv) > 0) {
        ssize_t n = read(pipefd[0], out, cap - 1);
        if (n > 0)
            used = (size_t)n;
    }
    close(pipefd[0]);
    int status;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
        continue;
    if (cap > 0)
        out[used] = '\0';
    return (int)used;
}

/* Poll wpa_cli status until COMPLETED (copying ssid= when seen) or
 * the attempt budget expires. */
static int assoc_poll(struct oa_bwl *bwl, int max_tenths)
{
    char status[2048];
    for (int i = 0; i < max_tenths; i++) {
        if (wpa_cli_run(bwl->iface, "status", status, sizeof status) > 0 &&
            strstr(status, "wpa_state=COMPLETED")) {
            const char *s = strstr(status, "\nssid=");
            if (!s)
                s = strstr(status, "ssid=");
            if (s) {
                s = strchr(s, '=') + 1;
                size_t n = 0;
                while (s[n] && s[n] != '\n' && n + 1 < sizeof bwl->ssid)
                    n++;
                memcpy(bwl->ssid, s, n);
                bwl->ssid[n] = '\0';
            }
            return 0;
        }
        struct timespec pause = { .tv_sec = 0, .tv_nsec = 500000000L };
        (void)nanosleep(&pause, NULL);
    }
    return -ETIMEDOUT;
}

static int dhcp_on_wlan(struct oa_bwl *bwl)
{
    char cmd[256];
    snprintf(cmd, sizeof cmd, "timeout -t 25 udhcpc -i %s -s %s -n -q -t 5 -T 3",
             bwl->iface, OA_UDHCPC_SCRIPT);
    return system(cmd) == 0 ? 0 : -EIO;
}

int oa_bwl_wps_connect_pb(struct oa_bwl *bwl, const char *a, char *out,
                          size_t out_len)
{
    (void)a;
    if (!bwl || !out || out_len == 0)
        return -EINVAL;
    if (bwl->test) {
        bwl->connected = 1;
        snprintf(bwl->ssid, sizeof bwl->ssid, "%s", "TestAP");
        return wps_reply(bwl, out, out_len);
    }
    /* Real PBC flow: supplicant with a WPA-EAP network block, then
     * `wpa_cli wps_pbc`; the user presses the router WPS button
     * during the poll window. */
    resolve_iface(bwl);
    if (!iface_exists(bwl->iface))
        return -ENODEV;
    if (access(OA_WPA_BIN, X_OK) != 0 || access(OA_WPA_CLI, X_OK) != 0)
        return -ENOTSUP;
    FILE *f = fopen(OA_WPA_CONF, "w");
    if (!f)
        return -errno;
    (void)fputs("ctrl_interface=/var/run/wpa_supplicant\n"
                "update_config=0\nnetwork={\nkey_mgmt=WPA-EAP\n}\n", f);
    if (fclose(f) != 0)
        return -errno;
    supplicant_stop();
    if (oa_bwl_up(bwl) != 0)
        return -EIO;
    char *const wargs[] = { (char *)OA_WPA_BIN, "-B", "-i", bwl->iface,
                            "-Dnl80211", "-c", (char *)OA_WPA_CONF,
                            "-P", (char *)OA_WPA_PIDFILE, NULL };
    if (spawn_wait(OA_WPA_BIN, wargs) != 0) {
        char *const wargs2[] = { (char *)OA_WPA_BIN, "-B", "-i",
                                 bwl->iface, "-Dwext", "-c",
                                 (char *)OA_WPA_CONF, "-P",
                                 (char *)OA_WPA_PIDFILE, NULL };
        if (spawn_wait(OA_WPA_BIN, wargs2) != 0)
            return -EIO;
    }
    char reply[256];
    if (wpa_cli_run(bwl->iface, "wps_pbc", reply, sizeof reply) <= 0 ||
        !strstr(reply, "OK")) {
        supplicant_stop();
        return -EIO;
    }
    if (assoc_poll(bwl, 240) != 0) { /* ~2 min WPS window */
        supplicant_stop();
        return -ETIMEDOUT;
    }
    (void)dhcp_on_wlan(bwl);
    bwl->connected = 1;
    snprintf(out, out_len, "%s", "OK");
    return 0;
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
