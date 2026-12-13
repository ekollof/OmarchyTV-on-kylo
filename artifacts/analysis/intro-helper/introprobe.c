/* introprobe v3: callback-mode appsink probe.
 * Pull mode deadlocks after the preroll frame on this firmware
 * (1.4.5 appsink + vendor OMX), and the preroll GstBuffer is a
 * 32-byte descriptor, not pixels. This version uses
 * gst_app_sink_set_callbacks so the streaming thread pulls each
 * sample, prints sizes for the first frames, and tries a direct
 * mmap when the GstMemory is dmabuf-backed. Optional fb1 blit
 * from extracted bytes. Self-bounded: 35 s SIGALRM watchdog. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <time.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <unistd.h>

typedef void GstElement;
typedef void GstSample;
typedef void GstBuffer;
typedef void GstMemory;

static void *g_gst, *g_app, *g_alloc;
static void *(*p_pull_sample)(void *);
static void *(*p_pull_preroll)(void *);
static void *(*p_sample_buffer)(void *);
static size_t (*p_buf_size)(void *);
static size_t (*p_extract)(void *, size_t, void *, size_t);
static void *(*p_buf_memory)(void *, unsigned);
static unsigned (*p_buf_n_memory)(void *);
static int (*p_is_dmabuf)(void *);
static int (*p_dmabuf_fd)(void *);
static void (*p_mini_unref)(void *);
static int g_frames;
static volatile int g_eos;
static unsigned char *g_fb;
static int g_dump;
static int g_replay;
static int g_pullmode;
static int g_padmode;
static int (*p_is_buffer)(void *);
static unsigned long g_buf_gtype;
static int g_drmfd = -1;
static int g_dump_frame = 5;
static unsigned char *g_img;
static const char *g_frame0_path;

static void *alpha_thread(void *v)
{
    struct {
        unsigned char *fb;
        size_t sz;
    } *a = v;
    for (;;) {
        for (size_t i = 3; i < a->sz; i += 4)
            a->fb[i] = 0;
        struct timespec ts = { 0, 20000000 };
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static void on_alarm(int sig)
{
    (void)sig;
    const char *m = "introprobe: watchdog 35s exit\n";
    (void)!write(2, m, strlen(m));
    _exit(124);
}

static sigjmp_buf g_jb;
static volatile sig_atomic_t g_armed;
static void on_segv(int sig, siginfo_t *info, void *ctx)
{
    (void)sig; (void)ctx;
    if (g_armed)
        siglongjmp(g_jb, 1);
    char buf[128];
    int n = snprintf(buf, sizeof buf,
                     "introprobe: SIGSEGV fault_addr=%p\n",
                     info ? info->si_addr : NULL);
    (void)!write(2, buf, n > 0 ? (size_t)n : 0);
    _exit(139);
}

/* Fault-guarded VA readability probe: copy 16 bytes if readable. */
static int probe_bytes(uint32_t va, unsigned char *out)
{
    if (!va)
        return 0;
    g_armed = 1;
    if (sigsetjmp(g_jb, 1) == 0) {
        volatile unsigned char *p = (volatile unsigned char *)(uintptr_t)va;
        for (int i = 0; i < 16; i++)
            out[i] = p[i];
        g_armed = 0;
        return 1;
    }
    g_armed = 0;
    return 0;
}

static int clamp255(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

static void blit_fb1(unsigned char *fb, const unsigned char *img)
{
    const unsigned char *Y = img;
    const unsigned char *U = img + 1920 * 1080;
    const unsigned char *V = U + 960 * 540;
    for (int yy = 0; yy < 1080; yy++) {
        unsigned char *row = fb + (size_t)yy * 1920 * 4;
        const unsigned char *yrow = Y + (size_t)yy * 1920;
        const unsigned char *urow = U + (size_t)(yy / 2) * 960;
        const unsigned char *vrow = V + (size_t)(yy / 2) * 960;
        for (int xx = 0; xx < 1920; xx++) {
            int C = yrow[xx] - 16;
            int D = urow[xx / 2] - 128;
            int E = vrow[xx / 2] - 128;
            row[xx * 4 + 0] = (unsigned char)clamp255((298 * C + 516 * D + 128) >> 8);
            row[xx * 4 + 1] = (unsigned char)clamp255((298 * C - 100 * D - 208 * E + 128) >> 8);
            row[xx * 4 + 2] = (unsigned char)clamp255((298 * C + 409 * E + 128) >> 8);
            row[xx * 4 + 3] = 255;
        }
    }
}

static void process_buffer(GstBuffer *b, const char *what)
{
    size_t size = b ? p_buf_size(b) : 0;
    unsigned nmem = b ? p_buf_n_memory(b) : 0;
    size_t n = 0;
    const unsigned char *src = NULL;
    unsigned char *mapped = NULL;
    size_t maplen = 0;
    if (b && nmem) {
        GstMemory *m0 = p_buf_memory(b, 0);
        if (m0 && p_is_dmabuf && p_is_dmabuf(m0)) {
            int fd = p_dmabuf_fd(m0);
            size_t want = 1920u * 1080u * 3u / 2u;
            mapped = mmap(NULL, want, PROT_READ, MAP_SHARED, fd, 0);
            if (mapped != MAP_FAILED) {
                src = mapped;
                maplen = want;
            }
        }
    }
    if (!src && b && size && size <= 1920u * 1080u * 3u / 2u + 4096u)
        n = p_extract(b, 0, g_img, size);
    if (!src && n) {
        src = g_img;
        maplen = n;
    }
    if (g_frames < 6 || g_frames % 60 == 0)
        fprintf(stderr,
                "introprobe: %s frame %d size=%zu nmem=%u extracted=%zu "
                "mapped=%zu first=%02x %02x %02x %02x %02x %02x\n",
                what, g_frames, size, nmem, n, maplen,
                maplen > 5 ? src[0] : 0, maplen > 5 ? src[1] : 0,
                maplen > 5 ? src[2] : 0, maplen > 5 ? src[3] : 0,
                maplen > 5 ? src[4] : 0, maplen > 5 ? src[5] : 0);
    fflush(stderr);
    if (g_frames < 2 && src && maplen >= 4) {
        uint32_t w0;
        memcpy(&w0, src, 4);
        GstMemory *m0 = (b && nmem) ? p_buf_memory(b, 0) : NULL;
        fprintf(stderr,
                "introprobe: follow frame %d word0=%08x is_dmabuf=%d fd=%d\n",
                g_frames, w0,
                (m0 && p_is_dmabuf) ? p_is_dmabuf(m0) : -1,
                (m0 && p_is_dmabuf && p_dmabuf_fd) ? p_dmabuf_fd(m0) : -99);
        fflush(stderr);
        if (w0 >= 0x00010000u && w0 < 0x80000000u && !(w0 & 3u)) {
            volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)w0;
            fprintf(stderr, "introprobe: *word0:");
            for (int i = 0; i < 105; i++)
                fprintf(stderr, " [%d]=%08x", i * 4, p[i]);
            fprintf(stderr, "\n");
            fflush(stderr);
            static const int cand[3] = { 14, 15, 16 }; /* word idx: +56/+60/+64 */
            for (int ci = 0; ci < 3; ci++) {
                uint32_t va = p[cand[ci]];
                unsigned char bytes[16];
                int ok = probe_bytes(va, bytes);
                fprintf(stderr, "introprobe: cand[%d]=%08x ok=%d bytes:",
                        cand[ci] * 4, va, ok);
                if (ok)
                    for (int i = 0; i < 16; i++)
                        fprintf(stderr, " %02x", bytes[i]);
                fprintf(stderr, "\n");
                fflush(stderr);
            }
            {
                uint32_t extra[3] = { p[15] + 518400u, p[14] + 2073600u,
                                      p[14] + 2211840u };
                for (int ci = 0; ci < 3; ci++) {
                    unsigned char bytes[16];
                    int ok = probe_bytes(extra[ci], bytes);
                    fprintf(stderr, "introprobe: extra[%d]=%08x ok=%d first=%02x %02x %02x %02x\n",
                            ci, extra[ci], ok,
                            ok ? bytes[0] : 0, ok ? bytes[1] : 0,
                            ok ? bytes[2] : 0, ok ? bytes[3] : 0);
                    fflush(stderr);
                }
            }
            uint32_t omx = p[1];
            if (omx >= 0x00010000u && omx < 0x80000000u && !(omx & 3u)) {
                volatile uint32_t *o = (volatile uint32_t *)(uintptr_t)omx;
                fprintf(stderr, "introprobe: omxbuf(+4src):");
                for (int i = 0; i < 16; i++)
                    fprintf(stderr, " [%d]=%08x", i * 4, o[i]);
                fprintf(stderr, "\n");
                fflush(stderr);
                /* standard OMX pBuffer at +12; vendor may differ */
                unsigned char *px = (unsigned char *)(uintptr_t)o[3];
                if (px) {
                    fprintf(stderr, "introprobe: omx+12 bytes:");
                    for (int i = 0; i < 16; i++)
                        fprintf(stderr, " %02x", px[i]);
                    fprintf(stderr, "\n");
                    fflush(stderr);
                }
            }
        }
    }
    if (g_replay && src && maplen >= 4) {
        uint32_t w0;
        memcpy(&w0, src, 4);
        unsigned char buf[420];
        uint32_t b7[12] = { 0x37, 0x1a, 0x3f, 0, 0, 0, 3840, 2160, 0, 0,
                            1080u << 16, 1920u << 16 };
        g_armed = 1;
        if (sigsetjmp(g_jb, 1) == 0) {
            memcpy(buf, (void *)(uintptr_t)w0, sizeof buf);
            g_armed = 0;
            *(uint32_t *)(buf + 4) = 0x37;
            int rc1 = ioctl(g_drmfd, 0xc1a46451, buf);
            int e1 = errno;
            int rc2 = ioctl(g_drmfd, 0xc03064b7, b7);
            int e2 = errno;
            if (g_frames < 6 || g_frames % 60 == 0) {
                fprintf(stderr,
                        "introprobe: replay frame %d rc51=%d e=%d rcB7=%d e=%d\n",
                        g_frames, rc1, e1, rc2, e2);
                fflush(stderr);
            }
        } else {
            g_armed = 0;
            fprintf(stderr, "introprobe: replay desc420 fault frame %d\n",
                    g_frames);
            fflush(stderr);
        }
    }
    if (g_frames == 0 && g_frame0_path && src && maplen) {
        FILE *f = fopen(g_frame0_path, "wb");
        if (f) {
            (void)fwrite(src, 1, maplen, f);
            fclose(f);
        }
    }
    if (g_dump && g_frames == g_dump_frame && src && maplen >= 4) {
        uint32_t w0;
        memcpy(&w0, src, 4);
        volatile uint32_t *d = (volatile uint32_t *)(uintptr_t)w0;
        const unsigned char *Y = (const unsigned char *)(uintptr_t)d[14];
        const unsigned char *UV = (const unsigned char *)(uintptr_t)d[15];
        /* Validated snapshot: live planes recycle underneath slow
         * reads, and CPU cache can hold stale lines of HW-written
         * frames. Invalidate, copy twice, compare; dump the copy
         * only when two consecutive reads agree. */
        unsigned char *snapY = malloc(2048u * 1080u);
        unsigned char *snapUV = malloc(2048u * 540u);
        unsigned char *snapY2 = malloc(2048u * 1080u);
        if (snapY && snapUV && snapY2) {
            for (int attempt = 0; attempt < 8; attempt++) {
                memcpy(snapY, Y, 2048u * 1080u);
                memcpy(snapY2, Y, 2048u * 1080u);
                unsigned diff = 0;
                for (unsigned i = 0; i < 2048u * 1080u; i++)
                    if (snapY[i] != snapY2[i])
                        diff++;
                fprintf(stderr,
                        "introprobe: snap attempt %d diff=%u\n",
                        attempt, diff);
                fflush(stderr);
                if (diff == 0)
                    break;
                usleep(5000);
            }
            memcpy(snapUV, UV, 2048u * 540u);
            free(snapY2);
        }
        {
            void *ex = dlopen("/vendor/lib/libNDAL_EX.so", RTLD_LAZY);
            if (!ex)
                fprintf(stderr, "introprobe: NDAL_EX dlopen: %s\n",
                        dlerror() ? dlerror() : "?");
            if (ex) {
                void (*p_inv)(void *, size_t) =
                    dlsym(ex, "NDALex_GPU_Cache_Invalidate");
                void (*p_flush)(void) =
                    dlsym(ex, "NDALex_GPU_Cache_Flush_All");
                if (p_flush) p_flush();
                if (p_inv) {
                    p_inv((void *)Y, 2048u * 1080u);
                    p_inv((void *)UV, 2048u * 540u);
                }
                fprintf(stderr, "introprobe: cache inval_range=%p\n",
                        (void *)p_inv);
            }
        }
        FILE *fy = fopen("/buffer/planeY.raw", "wb");
        FILE *fuv = fopen("/buffer/planeUV.raw", "wb");
        if (fy && fuv) {
            (void)fwrite(snapY ? snapY : Y, 1, 2048u * 1080u, fy);
            (void)fwrite(snapUV ? snapUV : UV, 1, 2048u * 540u, fuv);
            fprintf(stderr, "introprobe: planes dumped Y=%p UV=%p\n",
                    (void *)Y, (void *)UV);
        }
        if (fy) fclose(fy);
        if (fuv) fclose(fuv);
        fflush(stderr);
        _exit(0);
    }
    if (g_fb && src && maplen >= 4) {
      g_armed = 1;
      if (sigsetjmp(g_jb, 1) == 0) {
        uint32_t w0;
        memcpy(&w0, src, 4);
        if (w0 >= 0x00010000u && w0 < 0x90000000u && !(w0 & 3u)) {
            volatile uint32_t *d = (volatile uint32_t *)(uintptr_t)w0;
            const unsigned char *Y =
                (const unsigned char *)(uintptr_t)d[14];
            /* d[15] is NV12 semi-planar UV (U even, V odd bytes);
             * d[16] is not a readable VA in this process. */
            const unsigned char *U =
                (const unsigned char *)(uintptr_t)d[15];
            const unsigned char *V = U + 1;
            int ys = (int)d[19] >= 1920 ? (int)d[19] : 1920;
            int cs = (int)d[20] >= 1920 ? (int)d[20] : 1920;
            for (int pg = 0; pg < 2; pg++)
            for (int yy = 0; yy < 1080; yy++) {
                unsigned char *row = g_fb + (size_t)pg * 1920 * 1080 * 4 + (size_t)yy * 1920 * 4;
                const unsigned char *yrow = Y + (size_t)yy * ys;
                const unsigned char *urow = U + (size_t)(yy / 2) * cs;
                const unsigned char *vrow = V + (size_t)(yy / 2) * cs;
                for (int xx = 0; xx < 1920; xx++) {
                    int C = yrow[xx] - 16;
                    int Dd = urow[2 * (xx / 2)] - 128;
                    int E = vrow[2 * (xx / 2)] - 128;
                    row[xx * 4 + 0] =
                        (unsigned char)clamp255((298 * C + 516 * Dd + 128) >> 8);
                    row[xx * 4 + 1] = (unsigned char)clamp255(
                        (298 * C - 100 * Dd - 208 * E + 128) >> 8);
                    row[xx * 4 + 2] =
                        (unsigned char)clamp255((298 * C + 409 * E + 128) >> 8);
                    row[xx * 4 + 3] = 255;
                }
            }
            if (g_frames < 3 || g_frames % 60 == 0) {
                fprintf(stderr,
                        "introprobe: blit frame %d Y=%p U=%p V=%p ys=%d cs=%d\n",
                        g_frames, (void *)Y, (void *)U, (void *)V, ys, cs);
                fflush(stderr);
            }
        }
        g_armed = 0;
      } else {
        g_armed = 0;
        fprintf(stderr, "introprobe: blit fault skipped frame %d\n",
                g_frames);
        fflush(stderr);
      }
    }
    if (mapped && mapped != MAP_FAILED)
        munmap(mapped, maplen);
    g_frames++;
}

static void process_sample(GstSample *s, const char *what)
{
    process_buffer(p_sample_buffer(s), what);
    p_mini_unref(s);
}

/* Pad probe on decoder src pad: runs in streaming thread without
 * pulling (pull-in-callback self-deadlocks the appsink queue). */
static int padprobe_cb(void *pad, void *info, void *ud)
{
    (void)pad; (void)ud;
    uint32_t type = *(uint32_t *)((char *)info + 4);
    static int printed;
    if (printed < 20) {
        printed++;
        uint32_t *w = (uint32_t *)info;
        fprintf(stderr,
                "introprobe: padprobe call%d words=[%08x %08x %08x %08x] type=%u bufgt=%lu isbuf=%p\n",
                printed, w[0], w[1], w[2], w[3], type,
                g_buf_gtype, (void *)p_is_buffer);
        fflush(stderr);
    }
    {
        GstBuffer *b = *(GstBuffer **)((char *)info + 8);
        if (b && g_buf_gtype && *(unsigned long *)b == g_buf_gtype)
            process_buffer(b, "pad");
    }
    return 0; /* GST_PAD_PROBE_OK */
}

/* GstFlowReturn: 1 = OK in 1.4.5 enum order (GST_FLOW_OK=1? actually
 * GST_FLOW_OK is 1 in gstflow.h: ERROR=-1, EOS=2... check: enum
 * GstFlowReturn { GST_FLOW_ERROR=-1, GST_FLOW_OK=1, GST_FLOW_NOT_LINKED=-2,
 * GST_FLOW_FLUSHING=-3, GST_FLOW_EOS=-4, GST_FLOW_NOT_NEGOTIATED=-5,
 * GST_FLOW_NOT_IMPLEMENTED=-6, GST_FLOW_NOT_READY=-7, GST_FLOW_NOT_SUPPORTED=-8,
 * GST_FLOW_CUSTOM_SUCCESS=2, GST_FLOW_CUSTOM_ERROR=3 } — return 1. */
static int cb_new_sample(void *sink, void *ud)
{
    (void)ud;
    GstSample *s = p_pull_sample(sink);
    if (s)
        process_sample(s, "sample");
    return 1;
}

static int cb_new_preroll(void *sink, void *ud)
{
    (void)ud;
    GstSample *s = p_pull_preroll(sink);
    if (s)
        process_sample(s, "preroll");
    return 1;
}

static void cb_eos(void *sink, void *ud)
{
    (void)sink; (void)ud;
    g_eos = 1;
}

struct app_callbacks {
    void *eos;
    void *new_preroll;
    void *new_sample;
    void *_padding[4];
};

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: introprobe <es-path> [frame0-out] [fb1]\n");
        return 2;
    }
    signal(SIGALRM, on_alarm);
    alarm(35);
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_segv;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, NULL);
    }
    g_frame0_path = argc > 2 ? argv[2] : NULL;
    g_dump = argc > 4 && !strcmp(argv[4], "dump");
    g_replay = argc > 3 && (!strcmp(argv[3], "replay") || !strcmp(argv[3], "pull") ||
                             !strcmp(argv[3], "pad"));
    g_pullmode = argc > 3 && !strcmp(argv[3], "pull");
    g_padmode = argc > 3 && !strcmp(argv[3], "pad");
    if (g_replay) {
        g_drmfd = open("/dev/dri/card0", O_RDWR);
        fprintf(stderr, "introprobe: card0 fd=%d errno=%d\n",
                g_drmfd, errno);
        fflush(stderr);
        /* Keep fb1 alpha=0 so the video plane shows through our
         * opaque UI presents (mirrors skin intro transparency). */
        int fbfd = open("/dev/fb1", O_RDWR);
        if (fbfd >= 0) {
            size_t fbsz = 1920u * 2160u * 4u;
            unsigned char *fbm = mmap(NULL, fbsz, PROT_READ | PROT_WRITE,
                                      MAP_SHARED, fbfd, 0);
            if (fbm == MAP_FAILED) {
                fbsz = 1920u * 1080u * 4u;
                fbm = mmap(NULL, fbsz, PROT_READ | PROT_WRITE,
                           MAP_SHARED, fbfd, 0);
            }
            if (fbm != MAP_FAILED) {
                pthread_t th;
                struct {
                    unsigned char *fb;
                    size_t sz;
                } *arg = malloc(sizeof *arg);
                arg->fb = fbm;
                arg->sz = fbsz;
                if (pthread_create(&th, NULL, alpha_thread, arg) == 0)
                    pthread_detach(th);
                fprintf(stderr, "introprobe: alpha thread on fb1 %zu\n",
                        fbsz);
            }
        }
        fflush(stderr);
    }
    if (argc > 5)
        g_dump_frame = atoi(argv[5]);

    g_gst = dlopen("/vendor/lib/gstreamer/libgstreamer-1.0.so.0",
                   RTLD_NOW | RTLD_GLOBAL);
    g_app = dlopen("/vendor/lib/gstreamer/libgstapp-1.0.so.0",
                   RTLD_NOW | RTLD_GLOBAL);
    g_alloc = dlopen("/vendor/lib/gstreamer/libgstallocators-1.0.so.0",
                     RTLD_NOW | RTLD_GLOBAL);
    if (!g_gst || !g_app) {
        fprintf(stderr, "introprobe: dlopen failed: %s\n",
                dlerror() ? dlerror() : "?");
        return 3;
    }
    void (*p_gst_init)(int *, char ***) = dlsym(g_gst, "gst_init");
    void *(*p_parse_launch)(const char *, void **) =
        dlsym(g_gst, "gst_parse_launch");
    int (*p_set_state)(void *, int) = dlsym(g_gst, "gst_element_set_state");
    void *(*p_get_child)(void *, const char *) =
        dlsym(g_gst, "gst_bin_get_by_name");
    void (*p_set_callbacks)(void *, const void *, void *, void *) =
        dlsym(g_app, "gst_app_sink_set_callbacks");
    p_pull_sample = dlsym(g_app, "gst_app_sink_pull_sample");
    p_pull_preroll = dlsym(g_app, "gst_app_sink_pull_preroll");
    p_sample_buffer = dlsym(g_gst, "gst_sample_get_buffer");
    p_buf_size = dlsym(g_gst, "gst_buffer_get_size");
    p_extract = dlsym(g_gst, "gst_buffer_extract");
    p_buf_memory = dlsym(g_gst, "gst_buffer_get_memory");
    p_buf_n_memory = dlsym(g_gst, "gst_buffer_n_memory");
    p_mini_unref = dlsym(g_gst, "gst_mini_object_unref");
    if (g_alloc) {
        p_is_dmabuf = dlsym(g_alloc, "gst_is_dmabuf_memory");
        p_dmabuf_fd = dlsym(g_alloc, "gst_dmabuf_memory_get_fd");
    }
    if (!p_gst_init || !p_parse_launch || !p_set_state || !p_get_child ||
        !p_set_callbacks || !p_pull_sample || !p_pull_preroll ||
        !p_sample_buffer || !p_buf_size || !p_extract || !p_buf_memory ||
        !p_buf_n_memory || !p_mini_unref) {
        fprintf(stderr, "introprobe: dlsym missing core\n");
        return 3;
    }
    fprintf(stderr, "introprobe: dmabuf helpers is=%p fd=%p\n",
            (void *)p_is_dmabuf, (void *)p_dmabuf_fd);

    if (argc > 3 && !strcmp(argv[3], "fb1")) {
        int fd = open("/dev/fb1", O_RDWR);
        if (fd < 0) {
            fprintf(stderr, "introprobe: open fb1 failed\n");
            return 5;
        }
        size_t fbsz = 1920u * 2160u * 4u;
        g_fb = mmap(NULL, fbsz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (g_fb == MAP_FAILED) {
            fbsz = 1920u * 1080u * 4u;
            g_fb = mmap(NULL, fbsz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        }
        if (g_fb == MAP_FAILED) {
            fprintf(stderr, "introprobe: mmap fb1 failed\n");
            return 5;
        }
        fprintf(stderr, "introprobe: fb1 mapped %zu bytes\n", fbsz);
    }
    g_img = malloc(1920u * 1080u * 3u / 2u + 4096u);
    if (!g_img)
        return 6;

    p_gst_init(&argc, &argv);
    char desc[1024];
    if (g_padmode)
        snprintf(desc, sizeof desc,
                 "filesrc location=%s ! h264parse ! "
                 "omx_nvt_video_dec name=dec ! fakesink sync=false", argv[1]);
    else
        snprintf(desc, sizeof desc,
                 "filesrc location=%s ! h264parse ! omx_nvt_video_dec ! "
                 "appsink name=sink sync=false", argv[1]);
    void *gerr = NULL;
    GstElement *pipe = p_parse_launch(desc, &gerr);
    if (!pipe) {
        fprintf(stderr, "introprobe: parse_launch failed\n");
        return 4;
    }
    GstElement *sink = NULL;
    if (g_padmode) {
        void *(*p_get_pad)(void *, const char *) =
            dlsym(g_gst, "gst_element_get_static_pad");
        unsigned long (*p_add_probe)(void *, int, void *, void *, void *) =
            dlsym(g_gst, "gst_pad_add_probe");
        p_is_buffer = dlsym(g_gst, "gst_is_buffer");
        {
            unsigned long (*p_bgt)(void) = dlsym(g_gst, "gst_buffer_get_type");
            if (p_bgt)
                g_buf_gtype = p_bgt();
        }
        GstElement *dec = p_get_child(pipe, "dec");
        void *pad = dec ? p_get_pad(dec, "src") : NULL;
        unsigned long pid_ = pad ? p_add_probe(pad, -1, (void *)padprobe_cb,
                                              NULL, NULL) : 0;
        fprintf(stderr, "introprobe: padprobe dec=%p pad=%p probeid=%lu\n",
                (void *)dec, pad, pid_);
        fflush(stderr);
        if (!pad || !pid_)
            return 4;
    } else {
        sink = p_get_child(pipe, "sink");
        if (!sink) {
            fprintf(stderr, "introprobe: no appsink child\n");
            return 4;
        }
    }
    struct app_callbacks cbs;
    memset(&cbs, 0, sizeof cbs);
    cbs.eos = (void *)cb_eos;
    cbs.new_preroll = (void *)cb_new_preroll;
    cbs.new_sample = (void *)cb_new_sample;
    if (!g_pullmode && !g_padmode)
        p_set_callbacks(sink, &cbs, NULL, NULL);
    void (*p_set_drop)(void *, int) = dlsym(g_app, "gst_app_sink_set_drop");
    if (p_set_drop && sink)
        p_set_drop(sink, 1); /* never back-pressure the OMX loop */

    int st = p_set_state(pipe, 3); /* PLAYING */
    fprintf(stderr, "introprobe: set PLAYING rc=%d\n", st);
    fflush(stderr);

    if (g_pullmode) {
        GstSample *pending = p_pull_preroll(sink);
        fprintf(stderr, "introprobe: pullmode preroll=%p\n", (void *)pending);
        fflush(stderr);
        while (g_frames < 600) {
            GstSample *s = pending;
            pending = NULL;
            if (!s)
                s = p_pull_sample(sink);
            if (!s) {
                fprintf(stderr, "introprobe: pullmode NULL (EOS)\n");
                g_eos = 1;
                break;
            }
            process_sample(s, "pull");
        }
    } else {
        while (!g_eos && g_frames < 600)
            sleep(1);
    }
    fprintf(stderr, "introprobe: done frames=%d eos=%d\n", g_frames, g_eos);
    return 0;
}
