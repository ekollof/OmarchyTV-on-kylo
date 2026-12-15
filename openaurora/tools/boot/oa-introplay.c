/* oa-introplay: wallpaper intro clip player (helper subprocess).
 *
 * Decodes an Annex-B H.264 elementary stream with the firmware
 * GStreamer + OMX hardware decoder in its own process and, for
 * every decoded frame, replays the vendor nvtvideosink DRM plane
 * programming on /dev/dri/card0:
 *
 *   ioctl(fd, 0xc1a46451, frameinfo420)  plane/source setup; the
 *       420-byte struct is the decoder's per-buffer descriptor
 *       (pointed to by word0 of the 32-byte GstBuffer metadata)
 *       with byte +4 overwritten by the plane id 0x37, exactly as
 *       libgstnvtsink's render path does.
 *   ioctl(fd, 0xc03064b7, plane48)       constant plane setup.
 *
 * This bypasses the NDAL3 DRM-init handshake that blocks
 * nvtvideosink itself under takeover (probed on-TV), and avoids
 * CPU-reading the MFC planes, which race the decoder's in-place
 * VA reuse. Consumption is a src-pad probe on the decoder (no
 * appsink pull: pull-in-callback deadlocks the queue after the
 * port's buffer count; pull mode wedges at the preroll).
 *
 * The skin keeps its own canvas transparent while this runs, so
 * the DRM video plane shows through around the opaque panes.
 * Exits 0 at EOS, 1 on setup/decode failure.
 *
 * Usage: oa-introplay <es-path> [fps-num/fps-den]
 * Environment (vendor GStreamer) is set by the parent (wp_intro).
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include "black_prime.h"
#include <time.h>
#include <unistd.h>

typedef void GstBuffer;

static void *g_gst;
static size_t (*p_extract)(void *, size_t, void *, size_t);
static unsigned long g_buf_gtype;
static int g_drmfd = -1;
static int g_skipb7;
static int g_prime;
static int g_skipfirst;
static int g_primesubmit;
static int g_unmuted;
static unsigned long long g_frames;
static unsigned long long g_start_us;
static unsigned long long g_interval_us = 33333;

static sigjmp_buf g_jb;
static volatile sig_atomic_t g_armed;

/* Test-only: keep fb1 alpha at 0 so the video plane shows through
 * the skin's opaque presents (the skin does this itself via its
 * transparent canvas during real intro playback). */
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

static void on_segv(int sig, siginfo_t *info, void *ctx)
{
    (void)sig; (void)ctx;
    if (g_armed)
        siglongjmp(g_jb, 1);
    fprintf(stderr, "oa-introplay: SIGSEGV fault=%p\n",
            info ? info->si_addr : NULL);
    _exit(139);
}

static unsigned long long now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000000ull +
           (unsigned long long)ts.tv_nsec / 1000;
}

/* True when this frame is ahead of the presentation schedule and
 * should be skipped (no sleep: blocking the streaming thread in
 * the probe wedges the decoder loop after the reorder depth). */
static int ahead_of_schedule(void)
{
    if (!g_start_us)
        g_start_us = now_us();
    return now_us() < g_start_us + g_frames * g_interval_us;
}

static int g_descdebug;
static const char *g_dump;
static int g_dumped;
static int g_b7w1 = -1, g_b7w2 = -1;
static int g_subnext;
static int g_pre14, g_pre14_done;
static int g_w0zero;
static int g_w0first = -1, g_w0all = -1;
static int g_submitted_once;
static int g_preplane;
static int g_warm, g_warmed;

static void replay_frame(GstBuffer *b)
{
    if (g_frames && ahead_of_schedule()) {
        g_frames++;
        return;
    }
    uint32_t w0 = 0;
    if (p_extract(b, 0, &w0, sizeof w0) != sizeof w0 || !w0)
        return;
    /* NOT const: the kernel handler writes back into this struct;
     * a .rodata buffer faults EFAULT on copy_to_user (probed:
     * identical stack buffer succeeds, .rodata faults). */
    uint32_t b7[12] = {
        0x37, 0x1a, 0x3f, 0, 0, 0, 3840, 2160, 0, 0,
        1080u << 16, 1920u << 16
    };
    if (g_b7w1 >= 0) b7[1] = (uint32_t)g_b7w1;
    if (g_b7w2 >= 0) b7[2] = (uint32_t)g_b7w2;
    unsigned char buf[420];
    int have_desc = 0;
    g_armed = 1;
    if (sigsetjmp(g_jb, 1) == 0) {
        /* Native dmabuf mode: word0 points at the descriptor.
         * Copy mode (component memcpy's the 420B descriptor into
         * the OMX buffer): word0 is the descriptor's first field
         * (small enum), so the descriptor starts at the buffer
         * data itself. */
        if (w0 >= 0x10000u) {
            memcpy(buf, (void *)(uintptr_t)w0, sizeof buf);
            have_desc = 1;
        }
        g_armed = 0;
        if (!have_desc &&
            p_extract(b, 0, buf, sizeof buf) == sizeof buf)
            have_desc = 1;
        if (!have_desc)
            return;
        *(uint32_t *)(buf + 4) = 0x37; /* plane id, as the sink writes */
        /* FR2IP blends a second (sub) input buffer kept in its ctx;
         * it is only refreshed by submits whose 3D mode (desc[0x67])
         * is in 5..9 (Dolby callback path in
         * KER_FR2IP_DRM_SET_DP_SOURCE). A previous owner's sub frame
         * (omi_worker's last frame) otherwise ghosts through every
         * clip. Tagging the first submit with mode 5 re-registers
         * the sub slot from our own decoder buffer. */
        if (g_subnext && g_frames < (unsigned long long)g_subnext)
            *(uint32_t *)(buf + 0x19c) = 5;
        if (g_w0zero && g_frames >= 1)
            *(uint32_t *)(buf + 0) = 0;
        /* First submitted frame may carry word0=g_w0first
         * (OA_INTROPLAY_W0FIRST, default: MFC-native 1). The 0
         * variant was meant to force ChangeInput+OpenFr2ip reopen
         * (CloseFr2ip -> DRM_Open clears DisplayInit-once flag ->
         * sub disabled + zeroed), but on-panel it did not clear
         * the previous owner's stale FR2IP sub frame: the reopen
         * is gated by VPL_FR2IP_IsAvailable/SYS_Open early-return,
         * so the omi-era SYS ctx (sub copy + flags) survives.
         * Known-good interim: native word0=1 submits (animation
         * visible, sub ghost in dark areas). See WP-INTRO-VIDEO
         * FR2IP sub-input section. */
        if (!g_submitted_once)
            *(uint32_t *)(buf + 0) = (uint32_t)g_w0first;
        if (g_w0all >= 0)
            *(uint32_t *)(buf + 0) = (uint32_t)g_w0all;
        if (g_dump && !g_dumped && g_frames >= 30) {
            g_dumped = 1;
            uint32_t *w = (uint32_t *)buf;
            FILE *df = fopen(g_dump, "wb");
            if (df) {
                if (w[14])
                    fwrite((void *)(uintptr_t)w[14], 1, 2048u * 1080u, df);
                if (w[15])
                    fwrite((void *)(uintptr_t)w[15], 1, 2048u * 540u, df);
                fclose(df);
                fprintf(stderr, "oa-introplay: dumped va14=%#x va15=%#x\n",
                        w[14], w[15]);
            }
        }
        if (g_descdebug && g_frames < 8) {
            uint32_t *w = (uint32_t *)buf;
            fprintf(stderr,
                    "oa-introplay: desc f=%llu w0=%#x fmt2=%u w3=%u w4=%u "
                    "w7=%u ctrc=%u instb=%#x key1a=%u fps1b=%u "
                    "phys=%#x/%#x/%#x c66=%#x m67=%u tail68=%#x w2a=%#x\n",
                    g_frames, w[0], w[2], w[3], w[4], w[7], w[0xc],
                    w[0xb], w[0x1a], w[0x1b], w[0x1c], w[0x1d], w[0x1e],
                    w[0x66], w[0x67], w[0x68], w[0x2a]);
        }
        /* No plane zeroing here: memset races the MFC's async
         * writes and tears frames. Stale-owner ghosts in skipped
         * macroblocks are instead primed away by decoding a black
         * intra frame first (see main). */
        /* The prepended black-prime frame exists only to condition
         * the MFC output buffers (anti-ghost); submitting it poisons
         * the panel plane (flat purple for the whole clip, on-TV A/B
         * 2026-12-14: prime submitted = purple, prime skipped =
         * purple, no prime = clip visible). Opt-in only, never
         * submitted when enabled. */
        if (((g_prime && !g_primesubmit) || g_skipfirst) && !g_frames) {
            g_frames++;
            return;
        }
        /* Plane commit (0xb7) only after the source ioctl (0x51):
         * a pre-source 0xb7 always faults EFAULT and appears to
         * poison the session for later commits (probed on-TV:
         * introprobe's 51-then-B7 order gave rc=0 under CPU
         * present, the sandwich order faulted every frame). */
        if (g_pre14 && !g_pre14_done) {
            /* word0=0xe routes to NDP_ExtSrc_ChangeInput, which closes
             * the FR2IP device (DisplayTerm + SYS_Close) and clears
             * the per-devid ctx, including the stale second-input
             * (sub) registration a previous owner (omi_worker) left
             * behind. Re-registration happens on the next submit. */
            uint32_t pre[105];
            memset(pre, 0, sizeof pre);
            pre[0] = 0xe;
            pre[1] = (uint32_t)(g_preplane > 0 ? g_preplane : 0x37);
            int rcp = ioctl(g_drmfd, 0xc1a46451, pre);
            fprintf(stderr, "oa-introplay: pre14 (ChangeInput) rc=%d errno=%d\n",
                    rcp, errno);
            g_pre14_done = 1;
        }
        if (g_warm && !g_warmed) {
            /* First-ever submits after boot can latch a wrong GEM/
             * scaler config (skin intro = static; later standalone
             * runs in the same boot are clean). Re-submit the first
             * descriptor a few times, spaced, so registration
             * settles before the visible clip starts. */
            for (int i = 0; i < g_warm; i++) {
                (void)ioctl(g_drmfd, 0xc1a46451, buf);
                usleep(50000);
            }
            g_warmed = 1;
        }
        g_submitted_once = 1;
        int rc1 = ioctl(g_drmfd, 0xc1a46451, buf);
        int rc2 = -1;
        if (!g_skipb7) {
            for (int attempt = 0; attempt < 6; attempt++) {
                if (attempt)
                    usleep(20000);
                rc2 = ioctl(g_drmfd, 0xc03064b7, (void *)b7);
                if (!rc2)
                    break;
            }
        } else {
            rc2 = 0;
        }
        if ((rc1 || rc2) && g_frames < 6)
            fprintf(stderr,
                    "oa-introplay: ioctl rc51=%d rcB7=%d errno=%d\n",
                    rc1, rc2, errno);
        /* Enable the plane once (SDP_SET_ONOFF {plane,1,0}, as the
         * sink's render_drm_unmute(1) does after its first fill):
         * commits alone leave a disabled plane dark when no other
         * client (browser/Aurora) keeps it enabled. */
        if (!rc1 && !rc2 && !g_unmuted) {
            uint32_t onoff[3] = { 0x37, 1, 0 };
            int rcu = ioctl(g_drmfd, 0xc00c6455, onoff);
            fprintf(stderr, "oa-introplay: unmute rc=%d errno=%d\n",
                    rcu, errno);
            g_unmuted = 1;
        }
    } else {
        g_armed = 0;
        fprintf(stderr, "oa-introplay: descriptor fault frame %llu\n",
                g_frames);
    }
    g_frames++;
}

static int padprobe_cb(void *pad, void *info, void *ud)
{
    (void)pad; (void)ud;
    /* GstPadProbeInfo in this libgstreamer: word0 = probe type
     * bitmask (BUFFER = 0x10, per gst_pad_probe_info_get_buffer),
     * word2 = data pointer. Discriminate on the type bit, not on
     * the GstBuffer GType: with the plugin-loaded libgstreamer
     * instance the buffer type id need not match the one from
     * gst_buffer_get_type() through our dlopen handle. */
    unsigned long *w = (unsigned long *)info;
    GstBuffer *b = *(GstBuffer **)((char *)info + 8);
    if (b && (w[0] & 0x10ul))
        replay_frame(b);
    return 0; /* GST_PAD_PROBE_OK */
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: oa-introplay <es-path> [fps-num/fps-den]\n");
        return 2;
    }
    if (argc > 2) {
        unsigned int n = 30, d = 1;
        if (sscanf(argv[2], "%u/%u", &n, &d) == 2 && n)
            g_interval_us = (unsigned long long)d * 1000000ull / n;
    }
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_segv;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, NULL);
    }
    g_skipb7 = getenv("OA_INTROPLAY_SKIPB7") != NULL;
    g_descdebug = getenv("OA_INTROPLAY_DESCDEBUG") != NULL;
    g_skipfirst = getenv("OA_INTROPLAY_SKIPFIRST") != NULL;
    g_primesubmit = getenv("OA_INTROPLAY_PRIME_SUBMIT") != NULL;
    g_dump = getenv("OA_INTROPLAY_DUMP");
    { const char *e = getenv("OA_INTROPLAY_B7W1"); if (e) g_b7w1 = atoi(e); }
    { const char *e = getenv("OA_INTROPLAY_B7W2"); if (e) g_b7w2 = atoi(e); }
    { const char *e = getenv("OA_INTROPLAY_SUBNEXT");
      g_subnext = e ? atoi(e) : 0; if (e && !g_subnext) g_subnext = 1; }
    g_pre14 = getenv("OA_INTROPLAY_PRE14") != NULL;
    g_w0zero = getenv("OA_INTROPLAY_W0ZERO") != NULL;
    { const char *e = getenv("OA_INTROPLAY_W0FIRST"); if (e) g_w0first = atoi(e); }
    /* OA_INTROPLAY_W0FIRST=1 restores the MFC-native first frame. */
    { const char *e = getenv("OA_INTROPLAY_W0ALL"); if (e) g_w0all = atoi(e); }
    { const char *e = getenv("OA_INTROPLAY_PREPLANE"); if (e) g_preplane = atoi(e); }
    { const char *e = getenv("OA_INTROPLAY_WARM"); if (e) g_warm = atoi(e); }
    g_drmfd = open("/dev/dri/card0", O_RDWR);
    if (g_drmfd < 0) {
        fprintf(stderr, "oa-introplay: open /dev/dri/card0: %s\n",
                strerror(errno));
        return 1;
    }
    /* Note: DRM_IOCTL_SET_MASTER cannot steal mastership from the
     * EGL worker (EINVAL, probed); plane-commit 0xb7 faults EFAULT
     * under display.renderer=egl while succeeding under CPU
     * present and standalone. See WP-INTRO-VIDEO report. */
    if (getenv("OA_INTROPLAY_ALPHA")) {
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
                struct {
                    unsigned char *fb;
                    size_t sz;
                } *arg = malloc(sizeof *arg);
                pthread_t th;
                arg->fb = fbm;
                arg->sz = fbsz;
                fprintf(stderr, "oa-introplay: alpha fb mapped sz=%zu\n", fbsz);
                if (pthread_create(&th, NULL, alpha_thread, arg) == 0)
                    pthread_detach(th);
            } else {
                fprintf(stderr, "oa-introplay: alpha fb mmap failed\n");
            }
        }
    }

    g_gst = dlopen("libgstreamer-1.0.so.0",
                   RTLD_NOW | RTLD_GLOBAL);
    if (!g_gst) {
        fprintf(stderr, "oa-introplay: dlopen gstreamer: %s\n",
                dlerror() ? dlerror() : "?");
        return 1;
    }
    void (*p_gst_init)(int *, char ***);
    void *(*p_parse_launch)(const char *, void **);
    int (*p_set_state)(void *, int);
    void *(*p_get_child)(void *, const char *);
    void *(*p_get_pad)(void *, const char *);
    unsigned long (*p_add_probe)(void *, int, void *, void *, void *);
    unsigned long (*p_buf_type)(void);
    void *(*p_get_bus)(void *);
    void *(*p_bus_pop)(void *, unsigned long long, int);
    void (*p_mini_unref)(void *);
    *(void **)&p_gst_init = dlsym(g_gst, "gst_init");
    *(void **)&p_parse_launch = dlsym(g_gst, "gst_parse_launch");
    *(void **)&p_set_state = dlsym(g_gst, "gst_element_set_state");
    *(void **)&p_get_child = dlsym(g_gst, "gst_bin_get_by_name");
    *(void **)&p_get_pad = dlsym(g_gst, "gst_element_get_static_pad");
    *(void **)&p_add_probe = dlsym(g_gst, "gst_pad_add_probe");
    *(void **)&p_buf_type = dlsym(g_gst, "gst_buffer_get_type");
    *(void **)&p_extract = dlsym(g_gst, "gst_buffer_extract");
    *(void **)&p_get_bus = dlsym(g_gst, "gst_element_get_bus");
    *(void **)&p_bus_pop = dlsym(g_gst, "gst_bus_timed_pop_filtered");
    *(void **)&p_mini_unref = dlsym(g_gst, "gst_mini_object_unref");
    if (!p_gst_init || !p_parse_launch || !p_set_state || !p_get_child ||
        !p_get_pad || !p_add_probe || !p_buf_type || !p_extract ||
        !p_get_bus || !p_bus_pop || !p_mini_unref) {
        fprintf(stderr, "oa-introplay: dlsym missing\n");
        return 1;
    }
    (void)p_bus_pop;
    (void)p_mini_unref; /* retained for EOS-bus use; see sleep loop */
    g_buf_gtype = p_buf_type();

    int gc_argc = argc;
    char **gc_argv = argv;
    p_gst_init(&gc_argc, &gc_argv);

    /* Prime the decoder output buffers with a black intra frame:
     * the MFC only writes macroblocks that changed vs its
     * reference, so a reused dmabuf would otherwise ghost the
     * previous owner's UI through every static region. Decoding
     * one black frame first (same stream, same buffers) makes
     * skipped macroblocks copy black. */
    char prime_path[64];
    prime_path[0] = '\0';
    /* Prime is opt-in (OA_INTROPLAY_PRIME): decoding the prepended
     * black frame poisons FR2IP scaler state on-panel (purple/
     * static) even when its submit is skipped, and the previous
     * owner's sub-input ghost (see g_w0first note) is not cleared
     * by it either. Default playback is the MFC-native stream. */
    if (getenv("OA_INTROPLAY_PRIME")) {
        g_prime = 1;
        snprintf(prime_path, sizeof prime_path,
                 "/tmp/oa-introplay-%d.tmp", (int)getpid());
        FILE *in = fopen(argv[1], "rb");
        FILE *out = in ? fopen(prime_path, "wb") : NULL;
        if (in && out) {
            unsigned char chunk[8192];
            size_t n;
            fwrite(kBlackPrime, 1, sizeof kBlackPrime, out);
            while ((n = fread(chunk, 1, sizeof chunk, in)) > 0)
                fwrite(chunk, 1, n, out);
            fclose(out);
        } else {
            prime_path[0] = '\0';
        }
        if (in)
            fclose(in);
    }
    const char *playpath = prime_path[0] ? prime_path : argv[1];

    char desc[1024];
    if (snprintf(desc, sizeof desc,
                 "filesrc location=%s ! h264parse ! "
                 "omx_nvt_video_dec name=dec ! fakesink sync=false",
                 playpath) >= (int)sizeof desc)
        return 2;
    void *gerr = NULL;
    void *pipe = p_parse_launch(desc, &gerr);
    if (!pipe) {
        fprintf(stderr, "oa-introplay: parse_launch failed\n");
        return 1;
    }
    void *dec = p_get_child(pipe, "dec");
    void *pad = dec ? p_get_pad(dec, "src") : NULL;
    void *cbv;
    {
        int (*cb)(void *, void *, void *) = padprobe_cb;
        memcpy(&cbv, &cb, sizeof cbv);
    }
    if (!pad || !p_add_probe(pad, 0x10 /* BUFFER */, cbv, NULL, NULL)) {
        fprintf(stderr, "oa-introplay: pad probe setup failed\n");
        return 1;
    }
    if (p_set_state(pipe, 4) == 0) /* PLAYING (GstState 4); failure return is 0 */
        fprintf(stderr, "oa-introplay: set PLAYING failed\n");
    void *bus = p_get_bus(pipe);
    if (!bus)
        return 1;
    /* No bus polling: popping the bus from the main thread wedges
     * the decoder loop on this firmware (probed: sleep-loop main
     * flows, bus-pop main stalls at the reorder depth). EOS is
     * detected as frame stall (clip end or wedged pipeline); the
     * parent watchdog bounds the worst case either way.
     * The default main context is still iterated (non-blocking)
     * so the pipeline's internal bus watch can complete async
     * state changes to PLAYING; without it the pipeline can stay
     * in PAUSED after preroll on some gstomx timings. */
    (void)bus;
    {
        int (*p_ctx_iter)(void *, int);
        void *ctx = NULL;
        void *glib = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
        void *sym = glib ? dlsym(glib, "g_main_context_iteration") : NULL;
        if (!sym)
            sym = dlsym(RTLD_DEFAULT, "g_main_context_iteration");
        if (sym)
            memcpy(&p_ctx_iter, &sym, sizeof p_ctx_iter);
        else
            p_ctx_iter = NULL;
        sym = glib ? dlsym(glib, "g_main_context_default") : NULL;
        if (!sym)
            sym = dlsym(RTLD_DEFAULT, "g_main_context_default");
        if (sym) {
            void *(*p_ctx_def)(void);
            memcpy(&p_ctx_def, &sym, sizeof p_ctx_def);
            ctx = p_ctx_def();
        }
        (void)p_ctx_iter;
        (void)ctx;
        int idle = 0;
        unsigned long long last = 0;
        while (g_frames < 600) {
            if (p_ctx_iter && ctx) {
                for (int i = 0; i < 10; i++)
                    p_ctx_iter(ctx, 0);
            }
            sleep(1);
            if (g_frames != last) {
                last = g_frames;
                idle = 0;
            } else if (++idle > 10) {
                fprintf(stderr, "oa-introplay: stall/EOS exit\n");
                break;
            }
        }
    }
    fprintf(stderr, "oa-introplay: done frames=%llu\n", g_frames);
    if (prime_path[0])
        unlink(prime_path);
    return 0;
}
