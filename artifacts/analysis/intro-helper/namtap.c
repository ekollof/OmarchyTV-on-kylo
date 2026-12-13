/* namtap v2: log all unix-socket connects + send/recv hex.
 * Abstract sockets handled via explicit sun_path length. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

__attribute__((constructor)) static void tap_ctor(void)
{
    FILE *f = fopen("/tmp/namcap.log", "a");
    if (f) {
        fprintf(f, "TAPLOADED pid=%d\n", getpid());
        fclose(f);
    }
}

static int (*real_connect)(int, const struct sockaddr *, socklen_t);
static ssize_t (*real_send)(int, const void *, size_t, int);
static ssize_t (*real_recv)(int, void *, size_t, int);
static int g_ufd[128];

static int is_unix(int fd)
{
    for (int i = 0; i < 128; i++)
        if (g_ufd[i] == fd)
            return 1;
    return 0;
}

static void loghex(const char *tag, int fd, const void *buf, ssize_t n)
{
    FILE *f = fopen("/tmp/namcap.log", "a");
    if (!f)
        return;
    fprintf(f, "%s fd=%d len=%zd:", tag, fd, n);
    const unsigned char *p = buf;
    ssize_t cap = n > 256 ? 256 : n;
    for (ssize_t i = 0; i < cap; i++)
        fprintf(f, " %02x", p[i]);
    fprintf(f, "\n");
    fclose(f);
}

int connect(int fd, const struct sockaddr *addr, socklen_t len)
{
    if (!real_connect)
        real_connect = (int (*)(int, const struct sockaddr *, socklen_t))
            dlsym(RTLD_NEXT, "connect");
    int rc = real_connect(fd, addr, len);
    if (addr && addr->sa_family == AF_UNIX && len > 2) {
        const struct sockaddr_un *un = (const struct sockaddr_un *)addr;
        size_t plen = (size_t)len - offsetof(struct sockaddr_un, sun_path);
        char path[128];
        size_t cplen = plen < sizeof path - 1 ? plen : sizeof path - 1;
        memcpy(path, un->sun_path, cplen);
        path[cplen] = '\0';
        for (int i = 0; i < 128; i++) {
            if (!g_ufd[i]) {
                g_ufd[i] = fd;
                break;
            }
        }
        FILE *f = fopen("/tmp/namcap.log", "a");
        if (f) {
            fprintf(f, "CONNECT fd=%d rc=%d pathlen=%zu path=%s\n",
                    fd, rc, plen, path[0] ? path : "(abstract)");
            fclose(f);
        }
    }
    return rc;
}

ssize_t send(int fd, const void *buf, size_t n, int flags)
{
    if (!real_send)
        real_send = (ssize_t (*)(int, const void *, size_t, int))
            dlsym(RTLD_NEXT, "send");
    ssize_t rc = real_send(fd, buf, n, flags);
    if (rc > 0 && is_unix(fd))
        loghex("SEND", fd, buf, rc);
    return rc;
}

ssize_t recv(int fd, void *buf, size_t n, int flags)
{
    if (!real_recv)
        real_recv = (ssize_t (*)(int, void *, size_t, int))
            dlsym(RTLD_NEXT, "recv");
    ssize_t rc = real_recv(fd, buf, n, flags);
    if (rc > 0 && is_unix(fd))
        loghex("RECV", fd, buf, rc);
    return rc;
}
