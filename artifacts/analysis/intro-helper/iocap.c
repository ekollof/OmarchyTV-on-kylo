/* ioctl interposer: log vendor DRM ioctls from libgstnvtsink.
 * Preload under stock gst-launch -> nvtvideosink to capture the
 * exact command sequence and argument structs for replay. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef int (*ioctl_fn)(int, unsigned long, ...);
typedef int (*drmioctl_fn)(int, unsigned long, void *);

static void dump_req(const char *tag, int fd, unsigned long req, void *arg)
{
    size_t n = 0;
    if (req == 0xc1a46451ul) n = 420;
    else if (req == 0xc03064b7ul) n = 48;
    else if (req == 0xc0546480ul) n = 84;
    else return;
    FILE *f = fopen("/tmp/iocap.log", "a");
    if (!f) return;
    fprintf(f, "%s fd=%d req=%08lx arg=%p\n", tag, fd, req, arg);
    if (arg) {
        const unsigned char *p = arg;
        for (size_t i = 0; i < n; i += 16) {
            fprintf(f, "  +%03zu:", i);
            for (size_t j = i; j < i + 16 && j < n; j++)
                fprintf(f, " %02x", p[j]);
            fprintf(f, "\n");
            if ((i / 16) >= 27 && n > 448) break;
        }
    }
    fclose(f);
}

int ioctl(int fd, unsigned long request, ...)
{
    static ioctl_fn real_fn;
    if (!real_fn)
        real_fn = (ioctl_fn)dlsym(RTLD_NEXT, "ioctl");
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);
    dump_req("ioctl", fd, request, arg);
    return real_fn(fd, request, arg);
}

int drmIoctl(int fd, unsigned long request, void *arg)
{
    static drmioctl_fn real_fn;
    if (!real_fn)
        real_fn = (drmioctl_fn)dlsym(RTLD_NEXT, "drmIoctl");
    dump_req("drmIoctl", fd, request, arg);
    if (real_fn)
        return real_fn(fd, request, arg);
    /* fall back to plain ioctl */
    return ioctl(fd, request, arg);
}
