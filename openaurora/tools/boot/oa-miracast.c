/* oa-miracast — Wireless Display (Miracast/WFD) sink helper.
 *
 * Stage 1: RTSP server on port 7236 speaking the WFD handshake
 * (OPTIONS / GET_PARAMETER / SET_PARAMETER / SETUP / PLAY /
 * TEARDOWN), then RTP/MPEG-TS ingest on the negotiated client
 * ports. The TS payload is written to the output file (default
 * /tmp/miracast.ts) for now; feeding the demuxed ES into the
 * MFC/fb0 decode path (oa-introplay machinery) is stage 2.
 * Stock reference: NovoWirelessDisplayHelper + RtspServerWrapper
 * in aurora.elf (WFD state machine EN_WFD_*; TS parser stop/start
 * around the session). Launched by ui_omarchy when the Wireless
 * Display source is selected; killed on leaving it.
 *
 * Usage: oa-miracast [-p rtsp-port] [-o outfile]
 *        [-v video-rtp-port] [-a audio-rtp-port]
 * Logs to stderr. Exits on SIGTERM/SIGINT (after TEARDOWN-less
 * shutdown) or when the RTSP client closes after PLAY.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <arpa/inet.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static volatile sig_atomic_t g_stop;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

struct session {
    int rtsp_port;
    int video_port, audio_port;
    int client_video_port, client_audio_port;
    char client_ip[48];
    char session_id[24];
    FILE *out;
    volatile int playing;
    volatile long video_pkts, video_bytes, audio_pkts, audio_bytes;
    int video_fd, audio_fd;
};

static int udp_bind(int port)
{
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0)
        return -1;
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((uint16_t)port);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

/* Strip the RTP header (RFC 3550 fixed header + CSRC list +
 * extension + padding); returns payload length or -1. */
static ssize_t rtp_payload(const unsigned char *p, ssize_t n)
{
    if (n < 12 || (p[0] >> 6) != 2)
        return -1;
    size_t hdr = 12 + (size_t)(p[0] & 0x0f) * 4;
    if (p[0] & 0x10) { /* extension */
        if (n < (ssize_t)hdr + 4)
            return -1;
        unsigned words = ((unsigned)p[hdr + 2] << 8) | p[hdr + 3];
        hdr += 4 + (size_t)words * 4;
    }
    if (n < (ssize_t)hdr)
        return -1;
    ssize_t len = n - (ssize_t)hdr;
    if (p[0] & 0x20) { /* padding */
        unsigned pad = p[n - 1];
        if (pad == 0 || pad > (unsigned)len)
            return -1;
        len -= pad;
    }
    return len;
}

static void *rtp_thread(void *v)
{
    struct session *s = v;
    unsigned char buf[2048];
    int is_video = 0;
    /* Two sockets share this loop via the video_fd/audio_fd pair:
     * poll both with a short timeout so PLAY-stop is prompt. */
    while (!g_stop && s->playing) {
        fd_set rf;
        FD_ZERO(&rf);
        int maxfd = 0;
        if (s->video_fd >= 0) {
            FD_SET(s->video_fd, &rf);
            if (s->video_fd > maxfd) maxfd = s->video_fd;
        }
        if (s->audio_fd >= 0) {
            FD_SET(s->audio_fd, &rf);
            if (s->audio_fd > maxfd) maxfd = s->audio_fd;
        }
        if (!maxfd)
            break;
        struct timeval tv = { 0, 200000 };
        if (select(maxfd + 1, &rf, NULL, NULL, &tv) <= 0)
            continue;
        for (int k = 0; k < 2; k++) {
            int fd = k == 0 ? s->video_fd : s->audio_fd;
            if (fd < 0 || !FD_ISSET(fd, &rf))
                continue;
            is_video = (k == 0);
            ssize_t r = recv(fd, buf, sizeof buf, 0);
            if (r <= 0)
                continue;
            ssize_t pay = rtp_payload(buf, r);
            if (pay <= 0)
                continue;
            if (is_video) {
                s->video_pkts++;
                s->video_bytes += pay;
                if (s->out) {
                    fwrite(buf + (r - pay), 1, (size_t)pay, s->out);
                    fflush(s->out);
                }
            } else {
                s->audio_pkts++;
                s->audio_bytes += pay;
            }
        }
    }
    return NULL;
}

static void send_resp(int fd, const char *cseq, const char *extra,
                      const char *body)
{
    char head[1024];
    int n = snprintf(head, sizeof head,
                     "RTSP/1.0 200 OK\r\nCSeq: %s\r\n", cseq ? cseq : "0");
    if (extra)
        n += snprintf(head + n, sizeof head - (size_t)n, "%s", extra);
    if (body)
        n += snprintf(head + n, sizeof head - (size_t)n,
                      "Content-Length: %zu\r\n", strlen(body));
    n += snprintf(head + n, sizeof head - (size_t)n, "\r\n");
    send(fd, head, (size_t)n, 0);
    if (body)
        send(fd, body, strlen(body), 0);
}

static void copy_header(const char *req, const char *name, char *out,
                        size_t cap)
{
    out[0] = 0;
    const char *p = strcasestr(req, name);
    if (!p)
        return;
    p += strlen(name);
    while (*p == ' ')
        p++;
    size_t i = 0;
    while (p[i] && p[i] != '\r' && p[i] != '\n' && i + 1 < cap) {
        out[i] = p[i];
        i++;
    }
    out[i] = 0;
}

struct rtsp_ctx {
    struct session *s;
    const char *outfile;
    pthread_t *rtp_th;
    int *rtp_started;
};

/* Dispatch one complete RTSP request. Returns 1 on TEARDOWN. */
static int handle_request(struct rtsp_ctx *x, int fd, const char *req)
{
    struct session *s = x->s;
    char cseq[32];
    copy_header(req, "CSeq:", cseq, sizeof cseq);
    if (!cseq[0]) {
        const char *bad = "RTSP/1.0 400 Bad Request\r\n\r\n";
        send(fd, bad, strlen(bad), 0);
        return 0;
    }
    if (!strncmp(req, "OPTIONS", 7)) {
        send_resp(fd, cseq,
                  "Public: OPTIONS, GET_PARAMETER, SET_PARAMETER, "
                  "SETUP, PLAY, PAUSE, TEARDOWN\r\n", NULL);
    } else if (!strncmp(req, "GET_PARAMETER", 13)) {
        char resp[256];
        resp[0] = 0;
        if (strstr(req, "wfd_video_formats"))
            snprintf(resp, sizeof resp,
                     "wfd_video_formats: 00 00 02 01 81 02 04 01 "
                     "00 00 00 02 01 81 02 04 01 00 00 00\r\n");
        else if (strstr(req, "wfd_audio_codecs"))
            snprintf(resp, sizeof resp,
                     "wfd_audio_codecs: AAC 0000000000000001\r\n");
        send_resp(fd, cseq, NULL, resp[0] ? resp : NULL);
    } else if (!strncmp(req, "SET_PARAMETER", 13)) {
        const char *ports = strstr(req, "wfd_client_rtp_ports:");
        if (ports) {
            int v = 0, a = 0, d1 = 0, d2 = 0;
            if (sscanf(ports + 21, "%d %d %d %d", &v, &d1, &a, &d2) >= 1 && v) {
                s->client_video_port = v;
                if (a)
                    s->client_audio_port = a;
            } else if (sscanf(ports + 21, "%*[^0-9]%d %d", &v, &a) >= 1 && v) {
                /* Transport-style: "...;unicast 16384 16385 mode=play" */
                s->client_video_port = v;
                if (a)
                    s->client_audio_port = a;
            } else {
                const char *cp = strstr(ports, "client_port=");
                if (cp && sscanf(cp + 12, "%d-%d", &v, &d1) == 2) {
                    s->client_video_port = v;
                    s->client_audio_port = v + 2;
                }
            }
        }
        fprintf(stderr, "oa-miracast: client ports video=%d audio=%d\n",
                s->client_video_port, s->client_audio_port);
        send_resp(fd, cseq, NULL, NULL);
    } else if (!strncmp(req, "SETUP", 5)) {
        char trans[256];
        copy_header(req, "Transport:", trans, sizeof trans);
        int cp1 = 0, cp2 = 0;
        const char *hit = strstr(trans, "client_port=");
        if (hit)
            sscanf(hit + 12, "%d-%d", &cp1, &cp2);
        if (cp1)
            s->client_video_port = cp1;
        if (cp2)
            s->client_audio_port = cp2;
        snprintf(s->session_id, sizeof s->session_id, "%ld",
                 (long)getpid());
        char extra[256];
        snprintf(extra, sizeof extra,
                 "Transport: RTP/AVP;unicast;client_port=%d-%d;"
                 "server_port=%d-%d\r\nSession: %s;timeout=60\r\n",
                 s->client_video_port, s->client_audio_port,
                 s->video_port, s->video_port + 1, s->session_id);
        send_resp(fd, cseq, extra, NULL);
    } else if (!strncmp(req, "PLAY", 4)) {
        char extra[128];
        snprintf(extra, sizeof extra,
                 "Range: npt=0.000-\r\nSession: %s\r\n", s->session_id);
        send_resp(fd, cseq, extra, NULL);
        s->out = fopen(x->outfile, "wb");
        s->video_fd = udp_bind(s->video_port);
        s->audio_fd = udp_bind(s->audio_port);
        s->playing = 1;
        if (!*x->rtp_started && s->video_fd >= 0 &&
            pthread_create(x->rtp_th, NULL, rtp_thread, s) == 0)
            *x->rtp_started = 1;
        fprintf(stderr, "oa-miracast: PLAY (video fd %d)\n", s->video_fd);
    } else if (!strncmp(req, "PAUSE", 5)) {
        send_resp(fd, cseq, NULL, NULL);
        s->playing = 0;
    } else if (!strncmp(req, "TEARDOWN", 8)) {
        send_resp(fd, cseq, NULL, NULL);
        s->playing = 0;
        return 1;
    } else {
        send_resp(fd, cseq, NULL, NULL);
    }
    return 0;
}

int main(int argc, char **argv)
{
    struct session s;
    memset(&s, 0, sizeof s);
    s.rtsp_port = 7236;
    s.video_port = 19000;
    s.audio_port = 19002;
    s.video_fd = s.audio_fd = -1;
    const char *outfile = "/tmp/miracast.ts";
    int opt;
    while ((opt = getopt(argc, argv, "p:o:v:a:h")) != -1) {
        switch (opt) {
        case 'p': s.rtsp_port = atoi(optarg); break;
        case 'o': outfile = optarg; break;
        case 'v': s.video_port = atoi(optarg); break;
        case 'a': s.audio_port = atoi(optarg); break;
        default:
            fprintf(stderr,
                    "usage: %s [-p rtsp-port] [-o outfile] "
                    "[-v video-port] [-a audio-port]\n", argv[0]);
            return 2;
        }
    }
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) {
        perror("oa-miracast: socket");
        return 1;
    }
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    /* NOTE: no SO_RCVTIMEO on the listen socket — Linux inherits
     * it into accepted sockets, which would time out the RTSP
     * session 1 s after PLAY. Accept via select below instead. */
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons((uint16_t)s.rtsp_port);
    if (bind(ls, (struct sockaddr *)&a, sizeof a) < 0 ||
        listen(ls, 1) < 0) {
        perror("oa-miracast: bind/listen");
        return 1;
    }
    fprintf(stderr, "oa-miracast: RTSP sink on port %d (out %s)\n",
            s.rtsp_port, outfile);
    fprintf(stdout, "READY\n");
    fflush(stdout);

    pthread_t rtp_th;
    int rtp_started = 0;
    while (!g_stop) {
        fd_set rf;
        FD_ZERO(&rf);
        FD_SET(ls, &rf);
        struct timeval tv = { 1, 0 };
        if (select(ls + 1, &rf, NULL, NULL, &tv) <= 0)
            continue;
        struct sockaddr_in peer;
        socklen_t plen = sizeof peer;
        int fd = accept(ls, (struct sockaddr *)&peer, &plen);
        if (fd < 0) {
            if (g_stop)
                break;
            continue;
        }
        inet_ntop(AF_INET, &peer.sin_addr, s.client_ip, sizeof s.client_ip);
        fprintf(stderr, "oa-miracast: client %s connected\n", s.client_ip);
        /* Buffered dispatch: clients may pipeline requests in
         * one TCP segment (e.g. SET_PARAMETER + SETUP back to
         * back); process every complete request in the buffer
         * before reading more. */
        struct rtsp_ctx rx = { &s, outfile, &rtp_th, &rtp_started };
        char acc[16384];
        acc[0] = 0;
        int acc_len = 0, done = 0;
        while (!done && !g_stop) {
            char *hdr_end;
            while (!done && (hdr_end = strstr(acc, "\r\n\r\n")) != NULL) {
                int hlen = (int)(hdr_end - acc) + 4;
                char clbuf[32];
                int clen = 0;
                copy_header(acc, "Content-Length:", clbuf, sizeof clbuf);
                if (clbuf[0])
                    clen = atoi(clbuf);
                if (clen < 0 || clen > 8000)
                    clen = 0;
                if (acc_len < hlen + clen)
                    break; /* incomplete body: read more */
                char req[8192];
                int rlen = hlen + clen;
                if (rlen >= (int)sizeof req)
                    rlen = (int)sizeof req - 1;
                memcpy(req, acc, (size_t)rlen);
                req[rlen] = 0;
                fprintf(stderr, "oa-miracast: req %.64s\n", req);
                if (handle_request(&rx, fd, req))
                    done = 1;
                int consumed = hlen + clen;
                memmove(acc, acc + consumed, (size_t)(acc_len - consumed));
                acc_len -= consumed;
                acc[acc_len] = 0;
            }
            if (done)
                break;
            if (acc_len >= (int)sizeof acc - 1) {
                acc_len = 0;
                acc[0] = 0;
            }
            ssize_t r = recv(fd, acc + acc_len, sizeof acc - 1 - acc_len, 0);
            if (r <= 0)
                break;
            acc_len += (int)r;
            acc[acc_len] = 0;
        }
        if (rtp_started) {
            s.playing = 0;
            pthread_join(rtp_th, NULL);
            rtp_started = 0;
        }
        if (s.video_fd >= 0) { close(s.video_fd); s.video_fd = -1; }
        if (s.audio_fd >= 0) { close(s.audio_fd); s.audio_fd = -1; }
        if (s.out) {
            fclose(s.out);
            s.out = NULL;
        }
        fprintf(stderr,
                "oa-miracast: session end video pkts=%ld bytes=%ld "
                "audio pkts=%ld bytes=%ld\n",
                s.video_pkts, s.video_bytes, s.audio_pkts, s.audio_bytes);
        s.video_pkts = s.video_bytes = s.audio_pkts = s.audio_bytes = 0;
        close(fd);
    }
    close(ls);
    fprintf(stderr, "oa-miracast: stopped\n");
    return 0;
}
