/* oa-dhcp — minimal DHCP client for eth0 lease acquisition/renewal.
 *
 * Replaces the stock busybox udhcpc invocation in oa-keepalive so
 * the cold-boot process list needs no stock DHCP client binary.
 * Speaks just enough DHCP (RFC 2131): DISCOVER -> OFFER ->
 * REQUEST (with requested-IP hint when -r is given) -> ACK, then
 * runs the bound script with the same environment busybox udhcpc
 * provides (interface, ip, subnet, router, dns, lease, broadcast,
 * serverid, domain, nisdomain). Retries are bounded (tries x
 * timeout), matching the envelope of the old
 * `timeout -t 18 udhcpc -n -t 5 -T 3` invocation. */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <net/if.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define DHCP_PACKET 300
#define OPT_PAD 0
#define OPT_SUBNET 1
#define OPT_ROUTER 3
#define OPT_DNS 6
#define OPT_DOMAIN 15
#define OPT_BROADCAST 28
#define OPT_NISDOMAIN 29
#define OPT_LEASE 51
#define OPT_MSGTYPE 53
#define OPT_SERVERID 54
#define OPT_PARAMLIST 55
#define OPT_REQUESTED 50
#define OPT_END 255
#define MT_DISCOVER 1
#define MT_OFFER 2
#define MT_REQUEST 3
#define MT_ACK 5
#define MT_NAK 6

struct lease_info {
    uint32_t ip, serverid, lease, broadcast;
    uint32_t subnet, router[8];
    int nrouter;
    uint32_t dns[8];
    int ndns;
    char domain[128];
    char nisdomain[128];
    int have_subnet, have_broadcast, have_lease;
};

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int parse_mac(const char *s, uint8_t mac[6])
{
    unsigned v[6];
    if (sscanf(s, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4],
               &v[5]) != 6)
        return -1;
    for (int i = 0; i < 6; i++) {
        if (v[i] > 255)
            return -1;
        mac[i] = (uint8_t)v[i];
    }
    return 0;
}

static int read_iface_mac(const char *iface, uint8_t mac[6])
{
    char path[128], buf[64];
    snprintf(path, sizeof path, "/sys/class/net/%s/address", iface);
    FILE *f = fopen(path, "r");
    if (!f)
        return -1;
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return parse_mac(buf, mac);
}

static size_t build_packet(uint8_t *p, uint8_t op_type, uint32_t xid,
                           const uint8_t mac[6], uint32_t req_ip,
                           uint32_t serverid)
{
    memset(p, 0, DHCP_PACKET);
    p[0] = 1; /* BOOTREQUEST */
    p[1] = 1; /* Ethernet */
    p[2] = 6;
    put32(p + 4, xid);
    p[10] = 0x80; /* broadcast reply expected */
    memcpy(p + 28, mac, 6);
    put32(p + 236, 0x63825363u);
    uint8_t *o = p + 240;
    *o++ = OPT_MSGTYPE;
    *o++ = 1;
    *o++ = op_type;
    if (req_ip) {
        *o++ = OPT_REQUESTED;
        *o++ = 4;
        put32(o, req_ip);
        o += 4;
    }
    if (serverid) {
        *o++ = OPT_SERVERID;
        *o++ = 4;
        put32(o, serverid);
        o += 4;
    }
    *o++ = OPT_PARAMLIST;
    *o++ = 7;
    *o++ = OPT_SUBNET;
    *o++ = OPT_ROUTER;
    *o++ = OPT_DNS;
    *o++ = OPT_DOMAIN;
    *o++ = OPT_BROADCAST;
    *o++ = OPT_LEASE;
    *o++ = OPT_NISDOMAIN;
    *o++ = OPT_END;
    return (size_t)(o - p);
}

/* Parse a reply packet; returns message type or -1. */
static int parse_reply(const uint8_t *p, ssize_t len, uint32_t xid,
                       const uint8_t mac[6], struct lease_info *li)
{
    if (len < 240 || p[0] != 2)
        return -1;
    if (get32(p + 4) != xid)
        return -1;
    if (memcmp(p + 28, mac, 6) != 0)
        return -1;
    if (get32(p + 236) != 0x63825363u)
        return -1;
    memset(li, 0, sizeof *li);
    li->ip = get32(p + 16);
    const uint8_t *o = p + 240;
    const uint8_t *end = p + len;
    int type = -1;
    while (o < end) {
        uint8_t code = *o++;
        if (code == OPT_PAD)
            continue;
        if (code == OPT_END)
            break;
        if (o >= end)
            break;
        uint8_t olen = *o++;
        if (o + olen > end)
            break;
        switch (code) {
        case OPT_MSGTYPE:
            if (olen >= 1)
                type = o[0];
            break;
        case OPT_SERVERID:
            if (olen >= 4)
                li->serverid = get32(o);
            break;
        case OPT_LEASE:
            if (olen >= 4) {
                li->lease = get32(o);
                li->have_lease = 1;
            }
            break;
        case OPT_SUBNET:
            if (olen >= 4) {
                li->subnet = get32(o);
                li->have_subnet = 1;
            }
            break;
        case OPT_BROADCAST:
            if (olen >= 4) {
                li->broadcast = get32(o);
                li->have_broadcast = 1;
            }
            break;
        case OPT_ROUTER:
            for (size_t i = 0; i + 4 <= olen && li->nrouter < 8; i += 4)
                li->router[li->nrouter++] = get32(o + i);
            break;
        case OPT_DNS:
            for (size_t i = 0; i + 4 <= olen && li->ndns < 8; i += 4)
                li->dns[li->ndns++] = get32(o + i);
            break;
        case OPT_DOMAIN:
            if (olen < sizeof li->domain) {
                memcpy(li->domain, o, olen);
                li->domain[olen] = 0;
            }
            break;
        case OPT_NISDOMAIN:
            if (olen < sizeof li->nisdomain) {
                memcpy(li->nisdomain, o, olen);
                li->nisdomain[olen] = 0;
            }
            break;
        default:
            break;
        }
        o += olen;
    }
    return type;
}

static void fmt_ip(uint32_t v, char *buf, size_t cap)
{
    struct in_addr a;
    a.s_addr = htonl(v);
    inet_ntop(AF_INET, &a, buf, cap);
}

static void fmt_ip_list(const uint32_t *v, int n, char *buf, size_t cap)
{
    buf[0] = 0;
    for (int i = 0; i < n; i++) {
        char one[48];
        fmt_ip(v[i], one, sizeof one);
        strncat(buf, one, cap - strlen(buf) - 1);
        if (i + 1 < n && cap > strlen(buf) + 1)
            strncat(buf, " ", cap - strlen(buf) - 1);
    }
}

/* UDP broadcast send needs a local address/route on the iface;
 * after a cold-boot MAC repair the interface is up with no
 * address and sendto fails ENETUNREACH (stock udhcpc used raw
 * packet sockets and never noticed). Fall back to giving the
 * interface the 0.0.0.0 placeholder address, which installs
 * the broadcast route; the bound script replaces it with the
 * lease address on ACK. */
static ssize_t dhcp_send(int fd, const void *pkt, size_t n,
                         const struct sockaddr_in *peer, const char *iface)
{
    ssize_t r = sendto(fd, pkt, n, 0, (const struct sockaddr *)peer,
                       sizeof *peer);
    if (r < 0 && errno == ENETUNREACH) {
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s >= 0) {
            struct ifreq ifr;
            memset(&ifr, 0, sizeof ifr);
            snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", iface);
            struct sockaddr_in *sin = (struct sockaddr_in *)&ifr.ifr_addr;
            sin->sin_family = AF_INET;
            sin->sin_addr.s_addr = htonl(INADDR_ANY);
            if (ioctl(s, SIOCSIFADDR, &ifr) == 0) {
                struct ifreq nfr;
                memset(&nfr, 0, sizeof nfr);
                snprintf(nfr.ifr_name, sizeof nfr.ifr_name, "%s", iface);
                struct sockaddr_in *nsin =
                    (struct sockaddr_in *)&nfr.ifr_netmask;
                nsin->sin_family = AF_INET;
                nsin->sin_addr.s_addr = htonl(INADDR_ANY);
                (void)ioctl(s, SIOCSIFNETMASK, &nfr);
            }
            close(s);
        }
        r = sendto(fd, pkt, n, 0, (const struct sockaddr *)peer,
                   sizeof *peer);
    }
    return r;
}

/* Run the bound script with the busybox udhcpc environment. */
static void run_script(const char *script, const char *iface,
                       const struct lease_info *li)
{
    if (!script)
        return;
    char ip[48], subnet[48], router[256], dns[256], lease_s[32],
        bcast[48], serverid[48];
    fmt_ip(li->ip, ip, sizeof ip);
    fmt_ip(li->have_subnet ? li->subnet : 0xffffff00u, subnet, sizeof subnet);
    fmt_ip_list(li->router, li->nrouter, router, sizeof router);
    fmt_ip_list(li->dns, li->ndns, dns, sizeof dns);
    snprintf(lease_s, sizeof lease_s, "%u", li->have_lease ? li->lease : 86400u);
    fmt_ip(li->have_broadcast ? li->broadcast : (li->ip | 0xffu), bcast,
           sizeof bcast);
    fmt_ip(li->serverid, serverid, sizeof serverid);
    pid_t pid = fork();
    if (pid < 0)
        return;
    if (pid == 0) {
        setenv("interface", iface, 1);
        setenv("ip", ip, 1);
        setenv("subnet", subnet, 1);
        setenv("router", router, 1);
        setenv("dns", dns, 1);
        setenv("lease", lease_s, 1);
        setenv("broadcast", bcast, 1);
        setenv("serverid", serverid, 1);
        setenv("domain", li->domain, 1);
        setenv("nisdomain", li->nisdomain, 1);
        execl("/bin/sh", "sh", script, "bound", (char *)NULL);
        _exit(127);
    }
    int st;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR)
        ;
}

int main(int argc, char **argv)
{
    const char *iface = "eth0";
    const char *script = NULL;
    const char *dest = "255.255.255.255";
    char mac_arg[32] = "";
    uint32_t req_ip = 0;
    int tries = 3, timeout_s = 3, cport = 68, sport = 67;
    int opt;
    while ((opt = getopt(argc, argv, "i:r:s:t:T:c:S:b:m:h")) != -1) {
        switch (opt) {
        case 'i':
            iface = optarg;
            break;
        case 'r': {
            struct in_addr a;
            if (inet_pton(AF_INET, optarg, &a) == 1)
                req_ip = ntohl(a.s_addr);
            break;
        }
        case 's':
            script = optarg;
            break;
        case 't':
            tries = atoi(optarg);
            break;
        case 'T':
            timeout_s = atoi(optarg);
            break;
        case 'c':
            cport = atoi(optarg);
            break;
        case 'S':
            sport = atoi(optarg);
            break;
        case 'b':
            dest = optarg;
            break;
        case 'm':
            snprintf(mac_arg, sizeof mac_arg, "%s", optarg);
            break;
        default:
            fprintf(stderr,
                    "usage: %s [-i iface] [-r ip] [-s script] [-t tries] "
                    "[-T sec] [-c port] [-S port] [-b dest] [-m mac]\n",
                    argv[0]);
            return 2;
        }
    }
    if (tries <= 0)
        tries = 1;
    if (timeout_s <= 0)
        timeout_s = 3;

    uint8_t mac[6];
    if (mac_arg[0]) {
        if (parse_mac(mac_arg, mac) != 0) {
            fprintf(stderr, "oa-dhcp: bad MAC '%s'\n", mac_arg);
            return 2;
        }
    } else if (read_iface_mac(iface, mac) != 0) {
        fprintf(stderr, "oa-dhcp: cannot read MAC for %s: %s\n", iface,
                strerror(errno));
        return 1;
    }

    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) {
        perror("oa-dhcp: socket");
        return 1;
    }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_BROADCAST, &one, sizeof one);
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in local;
    memset(&local, 0, sizeof local);
    local.sin_family = AF_INET;
    local.sin_addr.s_addr = htonl(INADDR_ANY);
    local.sin_port = htons((uint16_t)cport);
    if (bind(fd, (struct sockaddr *)&local, sizeof local) < 0) {
        perror("oa-dhcp: bind");
        return 1;
    }
    struct sockaddr_in peer;
    memset(&peer, 0, sizeof peer);
    peer.sin_family = AF_INET;
    peer.sin_port = htons((uint16_t)sport);
    if (inet_pton(AF_INET, dest, &peer.sin_addr) != 1) {
        fprintf(stderr, "oa-dhcp: bad dest '%s'\n", dest);
        return 2;
    }

    fprintf(stderr, "oa-dhcp: started, iface=%s\n", iface);
    uint8_t pkt[DHCP_PACKET];
    uint8_t buf[DHCP_PACKET + 64];
    struct timeval tv;
    tv.tv_sec = timeout_s;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    /* INIT-REBOOT first when a specific address was requested:
     * at cold boot the stock udhcpc may already have bound a
     * different lease (bad-MAC race), after which the router
     * offers that wrong address even on DISCOVER with a hint.
     * A REQUEST for our address (RFC 2131 s3.1) reclaims it
     * directly when the router still holds it for our MAC. */
    if (req_ip) {
        uint32_t xid = (uint32_t)time(NULL) * 1103515245u +
                       (uint32_t)getpid() * 12345u + 777u;
        char ipb[48];
        fmt_ip(req_ip, ipb, sizeof ipb);
        fprintf(stderr, "oa-dhcp: sending request for %s (init-reboot)\n",
                ipb);
        size_t n = build_packet(pkt, MT_REQUEST, xid, mac, req_ip, 0);
        if (dhcp_send(fd, pkt, n, &peer, iface) >= 0) {
            ssize_t r;
            while ((r = recv(fd, buf, sizeof buf, 0)) > 0) {
                struct lease_info li;
                int t = parse_reply(buf, r, xid, mac, &li);
                if (t == MT_ACK && li.ip == req_ip) {
                    fprintf(stderr,
                            "oa-dhcp: lease of %s obtained, lease time %u\n",
                            ipb, li.have_lease ? li.lease : 86400u);
                    run_script(script, iface, &li);
                    close(fd);
                    return 0;
                }
                if (t == MT_NAK)
                    break;
            }
        }
        fprintf(stderr, "oa-dhcp: init-reboot not ACKed, discovering\n");
    }
    for (int attempt = 0; attempt < tries; attempt++) {
        uint32_t xid = (uint32_t)time(NULL) * 1103515245u +
                       (uint32_t)getpid() * 12345u +
                       (uint32_t)(attempt + 1) * 2654435761u;
        size_t n = build_packet(pkt, MT_DISCOVER, xid, mac, req_ip, 0);
        fprintf(stderr, "oa-dhcp: sending discover\n");
        if (dhcp_send(fd, pkt, n, &peer, iface) < 0) {
            perror("oa-dhcp: send discover");
            continue;
        }
        /* Wait for OFFER with this xid. */
        struct lease_info li;
        int type = -1;
        struct timeval tv;
        tv.tv_sec = timeout_s;
        tv.tv_usec = 0;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        ssize_t r;
        while ((r = recv(fd, buf, sizeof buf, 0)) > 0) {
            type = parse_reply(buf, r, xid, mac, &li);
            if (type == MT_OFFER && (!req_ip || li.ip == req_ip))
                break;
            type = -1;
        }
        if (type != MT_OFFER)
            continue;
        char ipb[48];
        fmt_ip(li.ip, ipb, sizeof ipb);
        fprintf(stderr, "oa-dhcp: sending select for %s\n", ipb);
        n = build_packet(pkt, MT_REQUEST, xid, mac, li.ip, li.serverid);
        if (dhcp_send(fd, pkt, n, &peer, iface) < 0) {
            perror("oa-dhcp: send request");
            continue;
        }
        type = -1;
        while ((r = recv(fd, buf, sizeof buf, 0)) > 0) {
            struct lease_info ack;
            int t = parse_reply(buf, r, xid, mac, &ack);
            if (t == MT_ACK) {
                li = ack;
                type = MT_ACK;
                break;
            }
            if (t == MT_NAK) {
                type = MT_NAK;
                break;
            }
        }
        if (type == MT_ACK) {
            fprintf(stderr, "oa-dhcp: lease of %s obtained, lease time %u\n",
                    ipb, li.have_lease ? li.lease : 86400u);
            run_script(script, iface, &li);
            close(fd);
            return 0;
        }
        if (type == MT_NAK)
            fprintf(stderr, "oa-dhcp: NAK, restarting\n");
    }
    fprintf(stderr, "oa-dhcp: no lease obtained\n");
    close(fd);
    return 1;
}
