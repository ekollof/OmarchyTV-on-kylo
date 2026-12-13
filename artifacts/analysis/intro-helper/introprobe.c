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
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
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
static unsigned char *g_img;
static const char *g_frame0_path;

static void on_alarm(int sig)
{
    (void)sig;
    const char *m = "introprobe: watchdog 35s exit\n";
    (void)!write(2, m, strlen(m));
    _exit(124);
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

static void process_sample(GstSample *s, const char *what)
{
    GstBuffer *b = p_sample_buffer(s);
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
    if (g_frames == 0 && g_frame0_path && src && maplen) {
        FILE *f = fopen(g_frame0_path, "wb");
        if (f) {
            (void)fwrite(src, 1, maplen, f);
            fclose(f);
        }
    }
    if (g_fb && maplen >= 1920u * 1080u * 3u / 2u)
        blit_fb1(g_fb, src);
    if (mapped && mapped != MAP_FAILED)
        munmap(mapped, maplen);
    p_mini_unref(s);
    g_frames++;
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
    g_frame0_path = argc > 2 ? argv[2] : NULL;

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
    snprintf(desc, sizeof desc,
             "filesrc location=%s ! h264parse ! omx_nvt_video_dec ! "
             "appsink name=sink", argv[1]);
    void *gerr = NULL;
    GstElement *pipe = p_parse_launch(desc, &gerr);
    if (!pipe) {
        fprintf(stderr, "introprobe: parse_launch failed\n");
        return 4;
    }
    GstElement *sink = p_get_child(pipe, "sink");
    if (!sink) {
        fprintf(stderr, "introprobe: no appsink child\n");
        return 4;
    }
    struct app_callbacks cbs;
    memset(&cbs, 0, sizeof cbs);
    cbs.eos = (void *)cb_eos;
    cbs.new_preroll = (void *)cb_new_preroll;
    cbs.new_sample = (void *)cb_new_sample;
    p_set_callbacks(sink, &cbs, NULL, NULL);

    int st = p_set_state(pipe, 3); /* PLAYING */
    fprintf(stderr, "introprobe: set PLAYING rc=%d\n", st);
    fflush(stderr);

    while (!g_eos && g_frames < 600)
        sleep(1);
    fprintf(stderr, "introprobe: done frames=%d eos=%d\n", g_frames, g_eos);
    return 0;
}
