/*
 * wspoll - minimal WebSocket client for the TV's state feed (ws://127.0.0.1:7681/).
 *
 * The OMI/aurora WS server pushes <tv_state value='X'/> once on connect and then on
 * every state change. This tool connects, reads the first state (or watches for a
 * while) and prints it, so a shell script can use it as a state oracle.
 *
 *   wspoll                 # one state, then exit   -> prints e.g. PORTAL
 *   wspoll -t 20           # watch for 20 s, print every state change
 *   wspoll -v              # also print raw frames
 *
 * Build (cross, static):
 *   arm-linux-musleabihf-gcc -static -Os -s -o wspoll wspoll.c
 *
 * Frame reading is exact-read based (short/coalesced TCP segments are
 * reassembled), fragmented messages are reassembled, oversized frames
 * are drained without desyncing the stream, and the HTTP upgrade
 * headers are consumed byte-wise so a coalesced first frame is never
 * swallowed. This is an observation-only client: it never sends key
 * commands (the SmartCenter tvstate POST below only asks for state).
 */
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int write_all(int fd, const char *buf, size_t len)
{
    size_t done = 0;

    while (done < len) {
        ssize_t n = write(fd, buf + done, len - done);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        done += (size_t)n;
    }
    return 0;
}

/* Read exactly len bytes. Returns 1 on success, 0 on timeout with no
 * bytes read (idle between frames), -1 on EOF/error or a timeout
 * part-way through (stream state is then unrecoverable). */
static int read_exact(int fd, void *buf, size_t len)
{
    size_t got = 0;

    while (got < len) {
        ssize_t n = read(fd, (char *)buf + got, len - got);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            if ((errno == EAGAIN || errno == EWOULDBLOCK) && got == 0)
                return 0;
            return -1;
        }
        if (n == 0)
            return -1; /* EOF */
        got += (size_t)n;
    }
    return 1;
}

static int ws_open(const char *host, int port)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa;
    char buf[1024];
    size_t total = 0;

    if (fd < 0)
        return -1;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1 ||
        connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        close(fd);
        return -1;
    }

    /* Sec-WebSocket-Key: fixed value is legal (server echoes it back) */
    const char *req =
        "GET / HTTP/1.1\r\n"
        "Host: 127.0.0.1:7681\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n"
        "Origin: http://192.168.178.87\r\n"
        "\r\n";
    if (write_all(fd, req, strlen(req)) != 0) {
        close(fd);
        return -1;
    }

    /* Read the HTTP response headers one byte at a time so a first
     * frame coalesced into the same segment is never consumed. */
    while (total < sizeof buf - 1) {
        char ch;
        ssize_t n = read(fd, &ch, 1);
        if (n <= 0) {
            if (n < 0 && errno == EINTR)
                continue;
            close(fd);
            return -1;
        }
        buf[total++] = ch;
        buf[total] = 0;
        if (total >= 4 && !memcmp(buf + total - 4, "\r\n\r\n", 4))
            break;
    }
    if (!strstr(buf, " 101")) {
        close(fd);
        return -1;
    }

    /* the app pushes tv_state in response to a SmartCenter command, so ask for it */
    int d = socket(AF_INET, SOCK_STREAM, 0);
    if (d >= 0) {
        struct sockaddr_in ds;
        memset(&ds, 0, sizeof ds);
        ds.sin_family = AF_INET;
        ds.sin_port = htons(56789);
        inet_pton(AF_INET, "127.0.0.1", &ds.sin_addr);
        if (connect(d, (struct sockaddr *)&ds, sizeof ds) == 0) {
            const char *body = "<command>tvstate</command>";
            char req2[512];
            int rl = snprintf(req2, sizeof req2,
                "POST /apps/SmartCenter HTTP/1.0\r\n"
                "Host: 127.0.0.1\r\n"
                "Content-Type: text/plain; charset=ISO-8859-1\r\n"
                "application_name: tv smart centre\r\n"
                "Content-Length: %d\r\n\r\n%s", (int)strlen(body), body);
            if (rl > 0)
                (void)write_all(d, req2, (size_t)rl); /* ignore result */
        }
        close(d);
    }
    return fd;
}

/* Consume len payload bytes, storing the first cap-1 into out
 * (NUL-terminated by the caller via the returned stored count is
 * not used; out is pre-zeroed by ws_message). Returns 0 ok,
 * -1 on error/EOF or mid-payload timeout. */
static int consume_payload(int fd, char *out, int cap, uint32_t len,
                           int store_from)
{
    unsigned char trash[512];
    uint32_t remaining = len;

    if (out && store_from < cap) {
        uint32_t want = len;
        uint32_t room = (uint32_t)(cap - 1 - store_from);
        if (want > room)
            want = room;
        if (want && read_exact(fd, out + store_from, want) != 1)
            return -1;
        remaining -= want;
    }
    while (remaining) {
        uint32_t chunk = remaining > sizeof trash ? (uint32_t)sizeof trash
                                                  : remaining;
        if (read_exact(fd, trash, chunk) != 1)
            return -1;
        remaining -= chunk;
    }
    return 0;
}

/* Read one complete WS message (fragments reassembled) into out.
 * Returns payload length (>0), 0 = idle timeout with no message,
 * -1 = error/EOF. Control frames are consumed and skipped. */
static int ws_message(int fd, char *out, int cap)
{
    int total = 0;
    int started = 0;

    if (cap < 1)
        return -1;
    out[0] = 0;
    for (;;) {
        unsigned char h[2];
        unsigned char ext[8];
        uint32_t len;
        int opcode, fin, rr;

        rr = read_exact(fd, h, 2);
        if (rr == 0)
            return 0; /* idle timeout: no complete message */
        if (rr < 0)
            return -1;
        fin = (h[0] & 0x80) != 0;
        opcode = h[0] & 0x0f;
        len = h[1] & 0x7f;
        if (len == 126) {
            if (read_exact(fd, ext, 2) != 1)
                return -1;
            len = ((uint32_t)ext[0] << 8) | ext[1];
        } else if (len == 127) {
            if (read_exact(fd, ext, 8) != 1)
                return -1;
            if (ext[0] & 0x80)
                return -1; /* length MSB set: invalid */
            len = ((uint32_t)ext[4] << 24) | (ext[5] << 16) |
                  (ext[6] << 8) | ext[7];
        }
        if (h[1] & 0x80) { /* masked (server frames should not be) */
            if (read_exact(fd, ext, 4) != 1)
                return -1;
        }
        if (opcode >= 8) { /* control frame: consume, skip */
            if (consume_payload(fd, NULL, 0, len, 0) != 0)
                return -1;
            continue;
        }
        if (opcode != 0) { /* new message (text/binary) */
            if (started)
                return -1; /* new message mid-fragment: desync */
            started = 1;
            total = 0;
            out[0] = 0;
        }
        if (consume_payload(fd, out, cap, len, total) != 0)
            return -1;
        if (len <= (uint32_t)(cap - 1 - total))
            total += (int)len;
        else if (cap - 1 > total)
            total = cap - 1;
        out[total] = 0;
        if (fin)
            return total;
    }
}

static void extract(const char *frame, char *state, int cap, int verbose)
{
    const char *p;

    state[0] = 0;
    if (verbose)
        printf("frame: %s\n", frame);
    p = strstr(frame, "tv_state value='");
    if (!p)
        return;
    p += strlen("tv_state value='");
    int i = 0;
    while (*p && *p != '\'' && i < cap - 1)
        state[i++] = *p++;
    state[i] = 0;
}

int main(int argc, char **argv)
{
    int watch = 0, verbose = 0, c;
    while ((c = getopt(argc, argv, "vt:")) != -1) {
        if (c == 'v') verbose = 1;
        else if (c == 't') watch = atoi(optarg);
    }
    int fd = ws_open("127.0.0.1", 7681);
    if (fd < 0) { fprintf(stderr, "wspoll: cannot connect to ws://127.0.0.1:7681/\n"); return 2; }

    char frame[4096], state[64] = "";
    time_t start = time(NULL);

    for (;;) {
        struct timeval tv = { watch ? 2 : 3, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        int n = ws_message(fd, frame, sizeof frame);
        if (n < 0) {
            if (!watch) { close(fd); return 1; }
            if (time(NULL) - start >= watch) break;
            continue;
        }
        if (n == 0) { /* idle timeout */
            if (watch && time(NULL) - start >= watch) break;
            continue;
        }
        extract(frame, state, sizeof state, verbose);
        if (state[0]) {
            printf("%s\n", state);
            fflush(stdout);
            if (!watch) { close(fd); return 0; }
        }
        if (watch && time(NULL) - start >= watch) break;
    }
    close(fd);
    return 0;
}
