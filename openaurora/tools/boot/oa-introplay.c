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
 *   ioctl(fd, 0xc03064b7, plane48)       SETPLANE on plane 55.
 *       The fb id is one this process created. The old stock id 63
 *       is not allocated after a takeover, so the commit returned
 *       ENOENT and the decoder buffers scanned as green static.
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
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <linux/fb.h>
#include "black_prime.h"
#include <time.h>
#include <unistd.h>

typedef void GstBuffer;

static void *g_gst;
static size_t (*p_extract)(void *, size_t, void *, size_t);
static unsigned long g_buf_gtype;
static int g_drmfd = -1;
/* Live KMS fb for SETPLANE. 0 means creation failed; the commit
 * then still names the historical id so the log stays comparable. */
static uint32_t g_video_fb;
static uint32_t g_crtc_id = 0x1a;

/* drm_mode_create_dumb / drm_mode_fb_cmd2 as Linux 4.9 packs them
 * (fb_id first, no modifier). Same layout as display.c. */
struct oa_drm_dumb {
    uint32_t height, width, bpp, flags, handle, pitch;
    uint64_t size;
};
struct oa_drm_fb2 {
    uint32_t fb_id;
    uint32_t width, height, pixel_format, flags;
    uint32_t handles[4], pitches[4], offsets[4];
};
struct oa_drm_res {
    uint64_t fb_ptr, crtc_ptr, conn_ptr, enc_ptr;
    uint32_t count_fbs, count_crtcs, count_conns, count_encs;
    uint32_t min_w, max_w, min_h, max_h;
};

struct oa_drm_planeres {
    uint64_t plane_ptr;
    uint32_t count_planes, min_w, max_w, min_h, max_h;
};
struct oa_drm_plane {
    uint32_t plane_id, crtc_id, fb_id, possible_crtcs, gamma_size;
    uint32_t count_formats;
    uint64_t formats_ptr;
};

/* Resolve the CRTC id. Do not allocate an XR24 dumb buffer here:
 * SETPLANE of that buffer replaces the H.264 decoder's frames. */
static void discover_crtc(void)
{
    struct oa_drm_res res;
    memset(&res, 0, sizeof res);
    if (ioctl(g_drmfd, _IOWR('d', 0xa0, struct oa_drm_res), &res) != 0 ||
        !res.count_crtcs)
        return;
    uint32_t *ids = calloc(res.count_crtcs, sizeof *ids);
    if (!ids)
        return;
    res.crtc_ptr = (uint64_t)(uintptr_t)ids;
    if (ioctl(g_drmfd, _IOWR('d', 0xa0, struct oa_drm_res), &res) == 0 && ids[0])
        g_crtc_id = ids[0];
    free(ids);
}

/* Framebuffer currently bound to plane 55, after the decoder submit.
 * 0 means the kernel is scanning the descriptor itself and a new
 * dumb fb must not be committed over it. */
static uint32_t plane55_fb(void)
{
    struct oa_drm_planeres pr;
    memset(&pr, 0, sizeof pr);
    if (ioctl(g_drmfd, _IOWR('d', 0xb5, struct oa_drm_planeres), &pr) != 0 ||
        !pr.count_planes)
        return 0;
    uint32_t *pids = calloc(pr.count_planes, sizeof *pids);
    if (!pids)
        return 0;
    pr.plane_ptr = (uint64_t)(uintptr_t)pids;
    uint32_t fb = 0;
    if (ioctl(g_drmfd, _IOWR('d', 0xb5, struct oa_drm_planeres), &pr) == 0) {
        for (uint32_t i = 0; i < pr.count_planes; i++) {
            if (pids[i] != 55u)
                continue;
            struct oa_drm_plane pl;
            memset(&pl, 0, sizeof pl);
            pl.plane_id = 55;
            if (ioctl(g_drmfd, _IOWR('d', 0xb6, struct oa_drm_plane), &pl) == 0)
                fb = pl.fb_id;
            break;
        }
    }
    free(pids);
    return fb;
}
/* Create the KMS fb SETPLANE commits. The Dec-15 working state
 * committed a constant fb (stock DrmInit dumb id 63) every submit;
 * after a takeover that id may not exist and plane 55 often has no
 * fb bound, which skipped SETPLANE and left the window geometry to
 * stale FR2IP ctx state (green-top/static garble). Content is
 * irrelevant: the state-9 DP submit supplies the scanned frames. */
static uint32_t create_video_fb(void)
{
    struct oa_drm_dumb d;
    memset(&d, 0, sizeof d);
    d.height = 1080; d.width = 1920; d.bpp = 32;
    if (ioctl(g_drmfd, _IOWR('d', 0xb2, struct oa_drm_dumb), &d) != 0) {
        fprintf(stderr, "oa-introplay: create dumb fb failed errno=%d\n", errno);
        return 0;
    }
    struct oa_drm_fb2 fb;
    memset(&fb, 0, sizeof fb);
    fb.width = 1920; fb.height = 1080; fb.pixel_format = 0x34325258u; /* XR24 */
    fb.handles[0] = d.handle; fb.pitches[0] = d.pitch;
    if (ioctl(g_drmfd, _IOWR('d', 0xb8, struct oa_drm_fb2), &fb) != 0) {
        fprintf(stderr, "oa-introplay: addfb2 errno=%d\n", errno);
        return 0;
    }
    fprintf(stderr, "oa-introplay: created video fb=%u handle=%u pitch=%u\n",
            fb.fb_id, d.handle, d.pitch);
    return fb.fb_id;
}

static int g_skipb7;
/* Decode-only probe mode (OA_INTROPLAY_DECODE_ONLY=1): no DRM/fb0
 * opens, no submits — count decoded buffers to prove the TV OMX
 * decoder accepts an encode variant without touching the panel. */
static int g_decode_only;
static int g_prime;
static int g_skipfirst;
static int g_primesubmit;
static int g_unmuted;
static unsigned long long g_frames;
/* Copy-coherence diagnostics (probe validation): stability sample
 * mismatches, post-recopy still-unstable, gst_buffer_map failures,
 * and per-stage validation failures (1=means, 2=HF, 3=half-chroma). */
static unsigned long g_stab_mismatch, g_stab_stillbad, g_map_failures;
static unsigned long g_fail_stage[4];
static int g_frame_stab; /* per-frame: 0 ok, 1 mismatch recovered, 2 still bad */
static int g_frame_mapped;
/* (scratch coherence copies removed: stability check is sampled) */
/* pacing state lives in the submit worker (below) */
static unsigned long long g_interval_us = 33333;

/* Thread-local fault guards: each thread that touches desc VAs arms
 * its own; the handler runs on the faulting thread and longjmps to
 * that thread's buffer. */
static __thread sigjmp_buf g_jb;
static __thread volatile sig_atomic_t g_armed;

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

/* now_us removed: pacing uses clock_nanosleep in the worker */

/* Pacing lives in the submit worker (below): the pad probe only
 * enqueues. Dropping frames in-probe loses bursts (decoder
 * delivers >> realtime in bursts); sleeping in-probe wedges the
 * decoder loop after the reorder depth. */

static int g_descdebug;
static int g_noremap;
static int (*g_cache_inval)(void *, size_t);

/* Chunked invalidate: vendor GPU_SYS_MEM_Cache_Invalidate issues one
 * ioctl(0x40044722,{va,size,1}) (libNDAL_EX @0x4db640fc); whether the
 * kernel covers multi-MB ranges per call is unverified — banded
 * stale reads (dump-verified) motivated 256KB chunking. */
/**
 * @brief Invalidate CPU cache for a VA range (256 KB chunks);
 *        gives up permanently after the first failure (the
 *        vendor invalidate always fails in this helper).
 * @param va Start VA.
 * @param size Range length.
 */
static void invalidate_range(unsigned long va, size_t size)
{
    /* The vendor NDALex_GPU_Cache_Invalidate always fails here
     * (its GPU fd is never opened in this helper: ioctl EBADF
     * every call, log-spammed). Coherence comes from the
     * copy-compare retry, so stop paying 12+ failing ioctls
     * per frame once the first failure is seen. */
    static int inval_broken;
    if (inval_broken)
        return;
    size_t off = 0;
    while (off < size) {
        size_t chunk = size - off;
        if (chunk > 262144)
            chunk = 262144;
        if (g_cache_inval) {
            if (g_cache_inval((void *)(uintptr_t)(va + off), chunk) != 0) {
                inval_broken = 1;
                fprintf(stderr, "oa-introplay: cache invalidate unavailable, skipping\n");
                return;
            }
        } else
            syscall(0xf0002, (void *)(uintptr_t)(va + off), chunk, 0);
        off += chunk;
    }
}
static int (*g_buf_map)(void *, void *, int);
static void (*g_buf_unmap)(void *, void *);
static const char *g_dump;
static int g_dumped;
static int g_b7w1 = -1, g_b7w2 = -1;
static int g_subnext;
static int g_pre14, g_pre14_done;
static int g_w0zero;
static int g_w0first = -1, g_w0all = 9; /* KER state 9 (SwDec); see below */
static unsigned long g_calls, g_pace, g_w0f, g_nodesc, g_submit, g_rc1f, g_rc2f;
static unsigned long g_b7retry;
static int g_submitted_once;
static int g_preplane;
static int g_warm, g_warmed;

/* Paced submit worker ring: probe enqueues (desc copy + ref'd
 * buffer) and returns immediately; this thread submits at the
 * pacing rate. Ring full = drop (counted in g_pace). */
/* Ring depth 3 (2 usable): in fb0 mode the probe copies the NV12
 * planes into the slot at delivery time (the buffer is still valid
 * then; converting later from the desc VA races MFC reuse and
 * tears/garbles frames), and the worker converts from the copy. */
#define RING_N 6
struct ring_slot {
    unsigned char desc[420];
    void *buf; /* ref'd GstBuffer or NULL */
    unsigned char *ybuf; /* fb0 mode: probe-side NV12 plane copies */
    unsigned char *cbuf;
    int64_t pts_ns; /* GstBuffer PTS (ns), -1 if none */
};
/* Worker PTS anchoring (live sync): first valid PTS anchors
 * presentation times; late frames drop instead of accumulating. */
static uint64_t g_av_anchor_mono;
static int64_t g_av_anchor_pts;
static int64_t g_av_last_pts = -1;
static int g_av_anchor_on;
static unsigned long g_late_drops;

/**
 * @brief Compute a frame's PTS due time on the worker anchor.
 * @param pts Frame PTS (ns, >= 0).
 * @param now_ns Current monotonic time (ns).
 * @return Due monotonic time (ns). Re-anchors on PTS
 *         regression (loop restart) and re-baselines past
 *         1 s lateness instead of dropping frames.
 */
static int64_t av_due_ns(int64_t pts, uint64_t now_ns)
{
    int64_t due;
    if (!g_av_anchor_on || (g_av_last_pts >= 0 && pts < g_av_last_pts - 100000000LL)) {
        g_av_anchor_pts = pts;
        g_av_anchor_mono = now_ns;
        g_av_anchor_on = 1;
    }
    due = (int64_t)g_av_anchor_mono + (pts - g_av_anchor_pts);
    if ((int64_t)now_ns > due + 1000000000LL) {
        g_av_anchor_mono += (uint64_t)((int64_t)now_ns - due);
        g_late_drops++;
        if (g_late_drops <= 16)
            fprintf(stderr, "oa-introplay: re-baseline pts=%lld late=%lld ms\n", (long long)pts,
                    (long long)(((int64_t)now_ns - due) / 1000000));
        due = (int64_t)now_ns;
    }
    g_av_last_pts = pts;
    return due;
}
static struct ring_slot g_ring[RING_N];
static int g_ring_head, g_ring_tail;
static pthread_mutex_t g_ring_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ring_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_ring_notfull = PTHREAD_COND_INITIALIZER;
static volatile int g_stop;
/* SIGTERM/SIGINT exit flag: without a handler the default action
 * kills the process mid-session, skipping fb0_restore() and
 * leaving the CRTC latched to this process's fb0 (black panel
 * until reboot, observed after Miracast casts 2026-12-18).
 * The handler only sets the flag; the main loop breaks into the
 * normal teardown (worker join + fb0_restore). */
static volatile sig_atomic_t g_term;
static void on_term(int sig) { (void)sig; g_term = 1; }
static pthread_t g_worker;
static int g_worker_on;
static void *(*p_ref)(void *);
static void (*p_mini_unref)(void *);

/* crtc w, crtc h, src w 16.16, src h 16.16. The first row is the
 * window display.c commits. The later rows are the stock sink
 * trace (3840x2160 dest, and the height/width word order that
 * trace stored). The first one that SETPLANE accepts is kept. */
static const uint32_t g_b7_layouts[][4] = {
    { 1920, 1080, 1920u << 16, 1080u << 16 },
    { 3840, 2160, 1920u << 16, 1080u << 16 },
    { 3840, 2160, 1080u << 16, 1920u << 16 },
    { 1920, 1080, 1080u << 16, 1920u << 16 },
};
static int g_b7_pick = -1;

/* Physical address of a userspace pointer, from this process's
 * pagemap. FillFrameDataSwDec scans desc+0x70/+0x74, which is not
 * always the page the decoder VA sits on. 0 if the page is absent. */
static uint32_t va_phys(uint32_t va)
{
    if (va < 0x10000u)
        return 0;
    int fd = open("/proc/self/pagemap", O_RDONLY);
    if (fd < 0)
        return 0;
    uint64_t ent = 0;
    off_t at = (off_t)((uint64_t)va >> 12) * 8;
    ssize_t n = pread(fd, &ent, sizeof ent, at);
    close(fd);
    if (n != (ssize_t)sizeof ent || (ent & (1ull << 63)) == 0)
        return 0;
    uint64_t pfn = ent & ((1ull << 55) - 1ull);
    return (uint32_t)((pfn << 12) + (va & 0xfffu));
}

/* ---- fb0 bypass: CPU-convert NV12 -> XR24 into /dev/fb0 pages ----
 * The FR2IP desc-scan path (state-9 DP submits) garbles under
 * full-kill takeover: the kernel FR2IP ctx geometry/format is stale
 * (stock registrations released) and no fb is bound to plane 55, so
 * SETPLANE is skipped and the scan shows green-top/static splits or
 * grey bands regardless of format tag (on-TV screencaps, verified
 * against perfect in-memory NV12 dumps). fb0 (OSD_NORMAL1) is a
 * plain writable scanout surface: convert each decoded frame
 * (NV12, stride from desc) into alternating fb0 pages and pan.
 * Default scanout (verified coherent on-TV screencaps);
 * OA_INTROPLAY_NOFB0=1 falls back to the FR2IP DP-submit path. */
static int g_fb0mode;
static int g_fb0fd = -1;
static unsigned char *g_fb0map;
static size_t g_fb0len;
static uint32_t g_fb0line;
static int g_fb0page;
static struct fb_var_screeninfo g_fb0var;

static int fb0_init(void)
{
    struct fb_fix_screeninfo fx;
    g_fb0fd = open("/dev/fb0", O_RDWR);
    if (g_fb0fd < 0) {
        fprintf(stderr, "oa-introplay: fb0 open errno=%d\n", errno);
        return -1;
    }
    memset(&fx, 0, sizeof fx);
    memset(&g_fb0var, 0, sizeof g_fb0var);
    if (ioctl(g_fb0fd, FBIOGET_FSCREENINFO, &fx) != 0 ||
        ioctl(g_fb0fd, FBIOGET_VSCREENINFO, &g_fb0var) != 0) {
        fprintf(stderr, "oa-introplay: fb0 info errno=%d\n", errno);
        return -1;
    }
    /* Cold boot: fb0 is registered but never activated/configured
     * (no vendor aurora committed it): fix.line_length reads 0 and
     * pans succeed yet nothing scans out (black intro; log hint
     * "fb0 1920x1080 line=0", verified on-TV 2026-12-16). Re-PUT the
     * same var with FB_ACTIVATE_NOW to configure/activate the
     * plane, mirroring mod_display's cold fb1 repair, then re-read
     * the fix info so the row stride is real. Runtime takeover
     * already has fb0 active with a valid stride; the re-PUT of
     * the identical var is a no-op there. */
    {
        struct fb_var_screeninfo v = g_fb0var;
        v.activate = FB_ACTIVATE_NOW;
        v.yoffset = 0;
        if (ioctl(g_fb0fd, FBIOPUT_VSCREENINFO, &v) != 0)
            fprintf(stderr, "oa-introplay: fb0 activate errno=%d\n", errno);
        memset(&fx, 0, sizeof fx);
        if (ioctl(g_fb0fd, FBIOGET_FSCREENINFO, &fx) == 0 &&
            ioctl(g_fb0fd, FBIOGET_VSCREENINFO, &g_fb0var) != 0)
            fprintf(stderr, "oa-introplay: fb0 re-info errno=%d\n", errno);
    }
    g_fb0line = fx.line_length;
    if (!g_fb0line && g_fb0var.xres)
        g_fb0line = g_fb0var.xres * 4;
    g_fb0len = fx.smem_len;
    g_fb0map = mmap(NULL, g_fb0len, PROT_READ | PROT_WRITE, MAP_SHARED,
                    g_fb0fd, 0);
    if (g_fb0map == MAP_FAILED) {
        fprintf(stderr, "oa-introplay: fb0 mmap errno=%d\n", errno);
        return -1;
    }
    /* Opaque black, not transparent: fb0 composites below the
     * fb1 OSD and above the scaler plane, so alpha=0 regions
     * (untouched by a sub-1080p frame) would show the viu2
     * scaler bars through (Miracast 720p cast, 2026-12-18). */
    memset(g_fb0map, 0, g_fb0len);
    for (size_t i = 3; i < g_fb0len; i += 4)
        g_fb0map[i] = 255;
    g_fb0var.yoffset = 0;
    if (ioctl(g_fb0fd, FBIOPAN_DISPLAY, &g_fb0var) != 0)
        fprintf(stderr, "oa-introplay: fb0 pan0 errno=%d\n", errno);
    fprintf(stderr, "oa-introplay: fb0 %ux%u line=%u len=%zu\n",
            g_fb0var.xres, g_fb0var.yres, g_fb0line, g_fb0len);
    return 0;
}

static void fb0_restore(void)
{
    if (!g_fb0map)
        return;
    /* Fully transparent on restore (the opposite of init):
     * fb0 composites above the scaler plane, and the driver
     * keeps the plane enabled after we exit. Opaque black here
     * latched over HDMI video (black panel while OSD still
     * composited; verified on-TV 2026-12-18 by clearing fb0
     * from a probe — Deck picture returned instantly).
     * Alpha=0 lets the scaler show through wherever the fb1
     * OSD canvas is transparent (external-source watching). */
    memset(g_fb0map, 0, g_fb0len);
    /* Pan with a FRESH var: the cached g_fb0var goes stale when
     * the display side reconfigures fb1/fb0 timings, and panning
     * with it silently fails — the driver keeps scanning the
     * last opaque page over the scaler (black HDMI after intro/
     * cast; a probe panning with a freshly-read var restored
     * the picture instantly, 2026-12-18). */
    {
        struct fb_var_screeninfo v;
        memset(&v, 0, sizeof v);
        if (ioctl(g_fb0fd, FBIOGET_VSCREENINFO, &v) == 0) {
            v.yoffset = 0;
            /* activate=0 is load-bearing: panning with the
             * activate=1 var from init keeps the fb0 plane in
             * the composition (opaque to the scaler despite
             * alpha=0 content — HDMI black, OSD still blended
             * above it). Panning with activate=0 (the template
             * var a fresh opener GETs after the driver reset
             * fb0 on our close) drops fb0 from the composition
             * and the scaler shows through. Verified with a
             * probe tool on-TV, 2026-12-18. */
            v.activate = 0;
            if (ioctl(g_fb0fd, FBIOPAN_DISPLAY, &v) != 0)
                fprintf(stderr, "oa-introplay: fb0 restore pan errno=%d\n",
                        errno);
        } else {
            fprintf(stderr, "oa-introplay: fb0 restore getvar errno=%d\n",
                    errno);
            g_fb0var.yoffset = 0;
            if (ioctl(g_fb0fd, FBIOPAN_DISPLAY, &g_fb0var) != 0)
                fprintf(stderr, "oa-introplay: fb0 restore pan(cached) errno=%d\n",
                        errno);
        }
    }
    munmap(g_fb0map, g_fb0len);
    g_fb0map = NULL;
    if (g_fb0fd >= 0)
        close(g_fb0fd);
    g_fb0fd = -1;
}

static unsigned char clamp255(int v)
{
    return (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : v);
}

#ifdef __ARM_NEON__
#include <arm_neon.h>
/* BT709 limited-range, Q6 fixed point. Coeffs/64: Y 1.164->75,
 * R +1.596E->102, G -0.391D->-25 -0.813E->-52, B +2.018D->129.
 * Intermediates fit int16; vqrshrun_s16 rounds (+32) and saturates. */
static uint8x8x4_t cvt_half(int16x8_t Y, int16x8_t D, int16x8_t E)
{
    int16x8_t c75 = vmulq_n_s16(Y, 75);
    int16x8_t r = vaddq_s16(vmlaq_n_s16(c75, E, 102), vdupq_n_s16(32));
    int16x8_t g = vaddq_s16(vmlsq_n_s16(vmlsq_n_s16(c75, D, 25), E, 52),
                            vdupq_n_s16(32));
    int16x8_t b = vaddq_s16(vmlaq_n_s16(c75, D, 129), vdupq_n_s16(32));
    uint8x8x4_t px;
    px.val[0] = vqrshrun_n_s16(b, 6);
    px.val[1] = vqrshrun_n_s16(g, 6);
    px.val[2] = vqrshrun_n_s16(r, 6);
    px.val[3] = vdup_n_u8(255);
    return px;
}

static void cvt_row_neon(const unsigned char *yr, const unsigned char *cr,
                         unsigned char *dst, uint32_t w)
{
    uint32_t x = 0;
    for (; x + 16 <= w; x += 16) {
        uint8x16_t yv = vld1q_u8(yr + x);
        uint8x8x2_t uv = vld2_u8(cr + x);
        uint8x8x2_t uu = vzip_u8(uv.val[0], uv.val[0]);
        uint8x8x2_t vv = vzip_u8(uv.val[1], uv.val[1]);
        int16x8_t ylo = vaddq_s16(
            vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(yv))),
            vdupq_n_s16(-16));
        int16x8_t yhi = vaddq_s16(
            vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(yv))),
            vdupq_n_s16(-16));
        int16x8_t dlo = vaddq_s16(
            vreinterpretq_s16_u16(vmovl_u8(uu.val[0])), vdupq_n_s16(-128));
        int16x8_t elo = vaddq_s16(
            vreinterpretq_s16_u16(vmovl_u8(vv.val[0])), vdupq_n_s16(-128));
        int16x8_t dhi = vaddq_s16(
            vreinterpretq_s16_u16(vmovl_u8(uu.val[1])), vdupq_n_s16(-128));
        int16x8_t ehi = vaddq_s16(
            vreinterpretq_s16_u16(vmovl_u8(vv.val[1])), vdupq_n_s16(-128));
        uint8x8x4_t plo = cvt_half(ylo, dlo, elo);
        uint8x8x4_t phi = cvt_half(yhi, dhi, ehi);
        uint8x16x4_t px;
        px.val[0] = vcombine_u8(plo.val[0], phi.val[0]);
        px.val[1] = vcombine_u8(plo.val[1], phi.val[1]);
        px.val[2] = vcombine_u8(plo.val[2], phi.val[2]);
        px.val[3] = vcombine_u8(plo.val[3], phi.val[3]);
        vst4q_u8(dst + x * 4, px);
    }
    /* scalar tail */
    for (; x < w; x++) {
        const unsigned char *cpr = cr + (x & ~1u);
        int cc = (int)cpr[0] - 128;
        int ee = (int)cpr[1] - 128;
        int c = (int)yr[x] - 16;
        uint32_t *d = (uint32_t *)(dst + x * 4);
        int r = clamp255((298 * c + 409 * ee + 128) >> 8);
        int g = clamp255((298 * c - 100 * cc - 208 * ee + 128) >> 8);
        int b = clamp255((298 * c + 516 * cc + 128) >> 8);
        *d = (255u << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) |
             (uint32_t)b;
    }
}
#endif

static void fb0_submit(const unsigned char *buf, const unsigned char *yp,
                       const unsigned char *cp)
{
    const uint32_t *dw = (const uint32_t *)buf;
    const unsigned char *yv = yp ? yp : (const unsigned char *)(uintptr_t)dw[14];
    const unsigned char *cv = cp ? cp : (const unsigned char *)(uintptr_t)dw[15];
    uint32_t w = dw[3], h = dw[4];
    uint32_t ys = dw[19] ? dw[19] : 2048u;
    uint32_t cs = dw[20] ? dw[20] : 2048u;
    if (!yv || !cv || w < 16u || h < 16u)
        return;
    if (w > g_fb0var.xres) w = g_fb0var.xres;
    if (h > g_fb0var.yres) h = g_fb0var.yres;
    unsigned char *page = g_fb0map +
        (size_t)g_fb0page * g_fb0var.yres * g_fb0line;
    /* Pages available in the virtual height; flip between the first two. */
    if (w == g_fb0var.xres && h == g_fb0var.yres) {
        for (uint32_t y = 0; y < h; y++) {
            const unsigned char *yr = yv + (size_t)y * ys;
            const unsigned char *cr = cv + (size_t)(y / 2) * cs;
            unsigned char *dst = page + (size_t)y * g_fb0line;
#ifdef __ARM_NEON__
            cvt_row_neon(yr, cr, dst, w);
#else
            for (uint32_t x = 0; x + 1 < w; x += 2) {
                int cc = (int)cr[x] - 128;
                int ee = (int)cr[x + 1] - 128;
                for (int k = 0; k < 2; k++) {
                    int c = (int)yr[x + k] - 16;
                    int r = clamp255((298 * c + 409 * ee + 128) >> 8);
                    int g = clamp255((298 * c - 100 * cc - 208 * ee + 128) >> 8);
                    int b = clamp255((298 * c + 516 * cc + 128) >> 8);
                    ((uint32_t *)dst)[x + k] =
                        (255u << 24) | ((uint32_t)r << 16) |
                        ((uint32_t)g << 8) | (uint32_t)b;
                }
            }
#endif
        }
    } else {
        /* Sub-1080p source (e.g. 720p Miracast): aspect-preserving
         * nearest-neighbour scale to fill the panel, black bars
         * (opaque, so the scaler plane stays covered). Convert
         * each source row once into a temp row, then stretch. */
        static unsigned char rowtmp[1920 * 4];
        uint32_t dw = g_fb0var.xres, dh = g_fb0var.yres;
        uint32_t out_w, out_h;
        if (dw * h <= dh * w) { /* width-limited */
            out_w = dw;
            out_h = h * dw / w;
        } else { /* height-limited */
            out_h = dh;
            out_w = w * dh / h;
        }
        if (!out_w || !out_h)
            return;
        uint32_t ox = (dw - out_w) / 2, oy = (dh - out_h) / 2;
        size_t pagebytes = (size_t)dh * g_fb0line;
        uint32_t *pw = (uint32_t *)page;
        for (size_t i = 0; i + 4 <= pagebytes; i += 4)
            pw[i / 4] = 0xff000000u; /* opaque black */
        for (uint32_t dy = 0; dy < out_h; dy++) {
            uint32_t sy = dy * h / out_h;
            const unsigned char *yr = yv + (size_t)sy * ys;
            const unsigned char *cr = cv + (size_t)(sy / 2) * cs;
            unsigned char *dst = page + (size_t)(oy + dy) * g_fb0line;
            uint32_t *dpx = ((uint32_t *)dst) + ox;
            const uint32_t *tpx = (const uint32_t *)rowtmp;
#ifdef __ARM_NEON__
            cvt_row_neon(yr, cr, rowtmp, w);
#else
            for (uint32_t x = 0; x + 1 < w; x += 2) {
                int cc = (int)cr[x] - 128;
                int ee = (int)cr[x + 1] - 128;
                for (int k = 0; k < 2; k++) {
                    int c = (int)yr[x + k] - 16;
                    int r = clamp255((298 * c + 409 * ee + 128) >> 8);
                    int g = clamp255((298 * c - 100 * cc - 208 * ee + 128) >> 8);
                    int b = clamp255((298 * c + 516 * cc + 128) >> 8);
                    ((uint32_t *)rowtmp)[x + k] =
                        (255u << 24) | ((uint32_t)r << 16) |
                        ((uint32_t)g << 8) | (uint32_t)b;
                }
            }
#endif
            for (uint32_t dx = 0; dx < out_w; dx++)
                dpx[dx] = tpx[dx * w / out_w];
        }
    }
    size_t pagebytes = (size_t)g_fb0var.yres * g_fb0line;
    (void)msync(page, pagebytes, MS_SYNC);
    {
        /* Post-convert green-dominance check: garbage frames that
         * slipped probe validation convert to green-noise pages.
         * Hold the last good page instead of panning to garbage. */
        unsigned long sr = 0, sg = 0, sb = 0, sn = 0;
        uint32_t *px32 = (uint32_t *)page;
        size_t npix = (size_t)g_fb0var.xres * g_fb0var.yres;
        for (size_t i = 0; i < npix; i += 64) {
            uint32_t p = px32[i];
            sb += p & 0xffu;
            sg += (p >> 8) & 0xffu;
            sr += (p >> 16) & 0xffu;
            sn++;
        }
        if (sn) {
            long rm = (long)(sr / sn), gm = (long)(sg / sn),
                 bm = (long)(sb / sn);
            if (gm - (rm + bm) / 2 > 45) {
                static int green_drops;
                if (++green_drops <= 8 || green_drops % 30 == 0)
                    fprintf(stderr,
                            "oa-introplay: drop green frame %llu (rgb %ld %ld %ld)\n",
                            g_frames, rm, gm, bm);
                return;
            }
        }
    }
    {
        struct fb_var_screeninfo v = g_fb0var;
        v.yoffset = (uint32_t)g_fb0page * g_fb0var.yres;
        int prc = ioctl(g_fb0fd, FBIOPAN_DISPLAY, &v);
        if (prc != 0)
            fprintf(stderr, "oa-introplay: fb0 pan page=%d rc=%d errno=%d\n",
                    g_fb0page, prc, errno);
        else {
            if (g_submit < 4)
                fprintf(stderr, "oa-introplay: fb0 pan page=%d ok\n", g_fb0page);
            /* First presented frame: tell the parent (ready pipe is
             * stdout; /dev/null when spawned from a shell). */
            static int ready_sent;
            if (!ready_sent) {
                ready_sent = 1;
                (void)!write(STDOUT_FILENO, "R", 1);
            }
        }
    }
    g_fb0page ^= 1;
}

static void submit_desc(unsigned char *buf)
{
    if (g_fb0mode) {
        fb0_submit(buf, NULL, NULL);
        g_submit++;
        return;
    }
    int nlay = (int)(sizeof g_b7_layouts / sizeof g_b7_layouts[0]);
    int lay = g_b7_pick >= 0 ? g_b7_pick : 0;
    uint32_t b7[12] = {
        0x37, g_crtc_id, g_video_fb ? g_video_fb : 0x3fu,
        0, 0, 0,
        g_b7_layouts[lay][0], g_b7_layouts[lay][1], 0, 0,
        g_b7_layouts[lay][2], g_b7_layouts[lay][3]
    };
    if (g_b7w1 >= 0) b7[1] = (uint32_t)g_b7w1;
    if (g_b7w2 >= 0) b7[2] = (uint32_t)g_b7w2;
    /* Plane commit (0xb7) only after the source ioctl (0x51):
     * a pre-source 0xb7 always faults EFAULT and appears to
     * poison the session for later commits (probed on-TV). */
    if (g_pre14 && !g_pre14_done) {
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
        for (int i = 0; i < g_warm; i++) {
            (void)ioctl(g_drmfd, 0xc1a46451, buf);
            usleep(50000);
        }
        g_warmed = 1;
    }
    g_submitted_once = 1;
    /* _KER_FR2IP_DRM_FillFrameDataSwDec (nondovi 0x14a534) copies
     * width/height from desc+12/+16 and the row strides from
     * desc+76/+80 into the frame the plane scans. The MFC rows are
     * 2048 bytes; a different stride walks the face into bars. */
    {
        uint32_t *dw = (uint32_t *)buf;
        if (g_submit == 0)
            fprintf(stderr,
                    "oa-introplay: scan stride %u/%u fmt60=%u wh=%u/%u\n",
                    dw[19], dw[20], dw[24], dw[3], dw[4]);
        if (dw[19] != 2048u || dw[20] != 2048u) {
            dw[19] = 2048u;
            dw[20] = 2048u;
        }
        /* ntkndpcodec cColor: 2=YUV420, 3=YUV422H, 4=YUV422V.
         * FillFrameDataSwDec maps 2 to hardware code 0x1110 and 4
         * to 0x1202. This stream is 4:2:0; a 422V tag scans it as
         * packed pixels. */
        if (dw[24] == 4u && !g_noremap)
            dw[24] = 2u;
        /* SET_DP_SOURCE (0x14b260) calls FR2IP_SYS_Display only when
         * desc+0x6c has no bits set except bit 1. Any other bit
         * returns success without scanning, so the color code never
         * reaches the sample-mode store at ctx+0xb0. */
        if (g_submit == 0 && (dw[27] & ~2u))
            fprintf(stderr, "oa-introplay: desc+0x6c was %08x, masking to bit1\n",
                    dw[27]);
        dw[27] &= 2u;
        {
            uint32_t yp = va_phys(dw[14]);
            uint32_t cp = va_phys(dw[15]);
            if (g_submit == 0)
                fprintf(stderr,
                        "oa-introplay: phys desc %08x/%08x pagemap %08x/%08x\n",
                        dw[0x1c], dw[0x1d], yp, cp);
            if (yp)
                dw[0x1c] = yp;
            if (cp)
                dw[0x1d] = cp;
        }
    }
    int rc1 = ioctl(g_drmfd, 0xc1a46451, buf);
    int rc2 = -1;
    /* The H.264 decoder submit above is what scans the frame.
     * SETPLANE only keeps the window if plane 55 already has a
     * framebuffer. Falling back to id 63 commits the empty XR24
     * dumb buffer allocated earlier and hides the decoded frame. */
    if (g_b7w2 >= 0) {
        b7[2] = (uint32_t)g_b7w2;
    } else if (!g_video_fb) {
        g_video_fb = plane55_fb();
        b7[2] = g_video_fb;
        if (!g_video_fb && g_submit == 0)
            fprintf(stderr, "oa-introplay: plane 55 has no fb; scanning the decoder frame only\n");
    } else {
        b7[2] = g_video_fb;
    }
    if (!g_skipb7 && b7[2]) {
        int tries = g_b7_pick >= 0 ? 1 : nlay;
        for (int t = 0; t < tries; t++) {
            if (g_b7_pick < 0) {
                lay = t;
                b7[6] = g_b7_layouts[lay][0];
                b7[7] = g_b7_layouts[lay][1];
                b7[10] = g_b7_layouts[lay][2];
                b7[11] = g_b7_layouts[lay][3];
            }
            rc2 = ioctl(g_drmfd, 0xc03064b7, (void *)b7);
            if (!rc2) {
                if (g_b7_pick < 0) {
                    g_b7_pick = lay;
                    fprintf(stderr,
                            "oa-introplay: SETPLANE fb=%u crtc=%ux%u src=%ux%u\n",
                            b7[2], b7[6], b7[7],
                            b7[10] >> 16, b7[11] >> 16);
                }
                break;
            }
            if (g_rc2f < 4)
                fprintf(stderr,
                        "oa-introplay: rcB7 fail=%d errno=%d layout=%d\n",
                        rc2, errno, lay);
            g_b7retry++;
        }
    } else {
        rc2 = 0;
    }
    g_submit++;
    if (rc1) { if (g_rc1f < 3) fprintf(stderr, "oa-introplay: rc51 fail=%d errno=%d\n", rc1, errno); g_rc1f++; }
    if (rc2) g_rc2f++;
    if (!rc1 && !rc2 && !g_unmuted) {
        uint32_t onoff[3] = { 0x37, 1, 0 };
        int rcu = ioctl(g_drmfd, 0xc00c6455, onoff);
        fprintf(stderr, "oa-introplay: unmute rc=%d errno=%d\n",
                rcu, errno);
        g_unmuted = 1;
    }
}

/**
 * @brief Submit worker: pace ring frames to PTS due times
 *        (drop-free: re-baseline past 1 s late) and submit.
 * @param arg Unused.
 * @return Always NULL.
 */
static void *submit_worker(void *arg)
{
    struct timespec next;
    int have_next = 0;
    (void)arg;
    for (;;) {
        if (g_fb0mode) {
            struct ring_slot *s;
            pthread_mutex_lock(&g_ring_lock);
            while (g_ring_tail == g_ring_head && !g_stop)
                pthread_cond_wait(&g_ring_cond, &g_ring_lock);
            if (g_ring_tail == g_ring_head) {
                pthread_mutex_unlock(&g_ring_lock);
                break;
            }
            s = &g_ring[g_ring_tail];
            pthread_mutex_unlock(&g_ring_lock);
            if (!g_stop && s->pts_ns >= 0) {
                /* PTS-paced presentation (stock sink model). */
                struct timespec now;
                clock_gettime(CLOCK_MONOTONIC, &now);
                uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ULL + (uint64_t)now.tv_nsec;
                int64_t due = av_due_ns(s->pts_ns, now_ns);
                if (due > (int64_t)now_ns) {
                    struct timespec dl;
                    dl.tv_sec = (time_t)(due / 1000000000LL);
                    dl.tv_nsec = (long)(due % 1000000000LL);
                    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dl, NULL);
                }
            } else if (!g_stop) {
                struct timespec now;
                clock_gettime(CLOCK_MONOTONIC, &now);
                if (!have_next) {
                    next = now;
                    have_next = 1;
                }
                next.tv_sec += (time_t)(g_interval_us / 1000000ull);
                next.tv_nsec += (long)(g_interval_us % 1000000ull) * 1000;
                if (next.tv_nsec >= 1000000000) {
                    next.tv_nsec -= 1000000000;
                    next.tv_sec += 1;
                }
                if (next.tv_sec < now.tv_sec ||
                    (next.tv_sec == now.tv_sec && next.tv_nsec < now.tv_nsec)) {
                    next = now;
                    next.tv_sec += (time_t)(g_interval_us / 1000000ull);
                    next.tv_nsec += (long)(g_interval_us % 1000000ull) * 1000;
                    if (next.tv_nsec >= 1000000000) {
                        next.tv_nsec -= 1000000000;
                        next.tv_sec += 1;
                    }
                }
                clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
            }
            fb0_submit(s->desc, s->ybuf, s->cbuf);
            g_submit++;
            pthread_mutex_lock(&g_ring_lock);
            g_ring_tail = (g_ring_tail + 1) % RING_N;
            pthread_cond_signal(&g_ring_notfull);
            pthread_mutex_unlock(&g_ring_lock);
            continue;
        }
        struct ring_slot slot;
        int have = 0;
        pthread_mutex_lock(&g_ring_lock);
        while (g_ring_tail == g_ring_head && !g_stop)
            pthread_cond_wait(&g_ring_cond, &g_ring_lock);
        if (g_ring_tail != g_ring_head) {
            slot = g_ring[g_ring_tail];
            g_ring_tail = (g_ring_tail + 1) % RING_N;
            have = 1;
            pthread_cond_signal(&g_ring_notfull);
        }
        pthread_mutex_unlock(&g_ring_lock);
        if (!have)
            break;
        if (!g_stop && slot.pts_ns >= 0) {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ULL + (uint64_t)now.tv_nsec;
            int64_t due = av_due_ns(slot.pts_ns, now_ns);
            if (due > (int64_t)now_ns) {
                struct timespec dl;
                dl.tv_sec = (time_t)(due / 1000000000LL);
                dl.tv_nsec = (long)(due % 1000000000LL);
                clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dl, NULL);
            }
        } else if (!g_stop) {
            struct timespec now;
            clock_gettime(CLOCK_MONOTONIC, &now);
            if (!have_next) {
                next = now;
                have_next = 1;
            }
            next.tv_sec += (time_t)(g_interval_us / 1000000ull);
            next.tv_nsec += (long)(g_interval_us % 1000000ull) * 1000;
            if (next.tv_nsec >= 1000000000) {
                next.tv_nsec -= 1000000000;
                next.tv_sec += 1;
            }
            if (next.tv_sec < now.tv_sec ||
                (next.tv_sec == now.tv_sec && next.tv_nsec < now.tv_nsec)) {
                /* lagging: resync, no burst catch-up */
                next = now;
                next.tv_sec += (time_t)(g_interval_us / 1000000ull);
                next.tv_nsec += (long)(g_interval_us % 1000000ull) * 1000;
                if (next.tv_nsec >= 1000000000) {
                    next.tv_nsec -= 1000000000;
                    next.tv_sec += 1;
                }
                clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
            } else {
                clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
            }
        }
        submit_desc(slot.desc);
        if (slot.buf && p_mini_unref)
            p_mini_unref(slot.buf);
    }
    return NULL;
}

static void replay_frame(GstBuffer *b)
{
    g_calls++; /* pacing + submit in the worker thread */
    /* GstBuffer.pts at +0x28 in this gst build (esplayer
     * AddInputData stores pts there; no gst_buffer_get_pts). */
    uint64_t bpts_raw = *(uint64_t *)((char *)b + 0x28);
    int64_t slot_pts = bpts_raw == 0xffffffffffffffffULL ? -1 : (int64_t)bpts_raw;
    uint32_t w0 = 0;
    size_t ex0 = p_extract(b, 0, &w0, sizeof w0);
    if (ex0 != sizeof w0 || !w0) {
        g_w0f++;
        return;
    }
    /* b7 plane setup lives in submit_desc (worker thread) */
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
            p_extract(b, 0, buf, sizeof buf) == sizeof buf) {
            have_desc = 1;
        }
        if (!have_desc) {
            g_nodesc++;
            return;
        }
        *(uint32_t *)(buf + 4) = 0x37; /* plane id, as the sink writes */
        if (g_calls == 1) {
            const uint32_t *dw = (const uint32_t *)buf;
            uint32_t yva = dw[14], cva = dw[15];
            fprintf(stderr,
                    "oa-introplay: submit va=%08x/%08x phys=%08x/%08x w6c=%08x\n",
                    yva, cva, dw[0x1c], dw[0x1d], dw[27]);
            /* One frame of the buffers this submit points at.
             * Stride 2048 is what FillFrameDataSwDec copies. */
            if (yva >= 0x10000u && cva >= 0x10000u) {
                FILE *yf = fopen("/buffer/oa-dec-y.bin", "wb");
                FILE *cf = fopen("/buffer/oa-dec-c.bin", "wb");
                g_armed = 1;
                if (yf && cf) {
                    fwrite((const void *)(uintptr_t)yva, 1, 2048u * 1080u, yf);
                    fwrite((const void *)(uintptr_t)cva, 1, 2048u * 540u, cf);
                    fprintf(stderr, "oa-introplay: dumped decoder Y/C\n");
                }
                g_armed = 0;
                if (yf) fclose(yf);
                if (cf) fclose(cf);
            }
        }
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
        /* word0 selects the KER_FR2IP_DRM_SET_DP_SOURCE state:
         * MFC-native 0xffffffff EINVALs every submit (the reason
         * DP output stayed zero in earlier builds); states 1/10
         * dedupe on the devctx bufinfo pts, which is static in
         * this replay, so only the first frame would display.
         * State 9 (SwDec) is the software-decoder path:
         * FillFrameDataSwDec builds the frameinfo from this
         * descriptor (phys at desc[0x1c..]) and Display runs on
         * every submit (desc[0x1b]=0 passes its gate). Default
         * g_w0all=9 (above); OA_INTROPLAY_W0ALL overrides for
         * A/B; g_w0first applies only to frame 0 when g_w0all<0.
         * Stale-plane cleanliness comes from DisplayInit zeroing
         * the sub copy/flags plus the takeover fb wipe
         * (oa-peekpoke). See WP-INTRO-VIDEO. */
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
        /* Enqueue for the paced submit worker: ioctls in-probe
         * block the streaming thread (decoder loop wedge) and
         * burst pacing drops frames. Worker owns the
         * pre14/warm/submit/unmute sequence at pacing rate. */
        {
            /* Backpressure: wait for ring space instead of
             * dropping. The decoder free-runs (~200fps bursts);
             * blocking here throttles it to pacing rate (like a
             * queue element) with no frame loss. */
            pthread_mutex_lock(&g_ring_lock);
            while ((g_ring_head + 1) % RING_N == g_ring_tail && !g_stop)
                pthread_cond_wait(&g_ring_notfull, &g_ring_lock);
            if (!g_stop && (g_ring_head + 1) % RING_N != g_ring_tail) {
                struct ring_slot *s = &g_ring[g_ring_head];
                if (g_fb0mode) {
                    /* Copy planes now, at delivery: converting later
                     * from the desc VA races MFC buffer reuse and
                     * tears/garbles frames. Slot index is stable
                     * while unlocked (only the probe advances head);
                     * the fault guard longjmps without the lock held. */
                    const uint32_t *dw = (const uint32_t *)buf;
                    uint32_t ys = dw[19] ? dw[19] : 2048u;
                    uint32_t cs = dw[20] ? dw[20] : 2048u;
                    uint32_t hh = dw[4];
                    if (hh > 1080u) hh = 1080u;
                    int slot_idx = g_ring_head;
                    pthread_mutex_unlock(&g_ring_lock);
                    /* MFC writes planes by DMA; CPU cache lines from a
                     * previous read of this VA can be stale (garbage
                     * green frames). Invalidate before copying, and
                     * verify stability: sample-checksum the copy, then
                     * re-copy a sample region and compare; a buffer
                     * being rewritten under us changes between copies
                     * (retry once, then drop the frame). */
                    if (!g_cache_inval) {
                        void *sym = dlsym(RTLD_DEFAULT,
                                          "NDALex_GPU_Cache_Invalidate");
                        if (!sym) {
                            /* RTLD_LAZY, not NOW: eager binding of
                             * libNDAL_EX fails in this standalone
                             * helper (libNDAL3 references the ALSA
                             * snd_ctl_elem_value_set_integer, absent
                             * unless libasound is already loaded;
                             * probe-verified on-TV 2026-12-17). */
                            void *ex3 = dlopen("/vendor/lib/libNDAL3.so",
                                               RTLD_LAZY | RTLD_GLOBAL);
                            (void)ex3;
                            void *ex = dlopen("/vendor/lib/libNDAL_EX.so",
                                              RTLD_LAZY | RTLD_GLOBAL);
                            if (ex)
                                sym = dlsym(ex, "NDALex_GPU_Cache_Invalidate");
                        }
                        if (sym)
                            memcpy(&g_cache_inval, &sym, sizeof sym);
                    }
                    invalidate_range(dw[14], (size_t)ys * hh);
                    invalidate_range(dw[15], (size_t)cs * (hh / 2));
                    g_armed = 1;
                    {
                        /* Map the buffer first: for dmabuf memories
                         * gst_buffer_map issues DMA_BUF_IOCTL_SYNC,
                         * without which CPU reads of the desc VAs
                         * intermittently return stale/garbage lines
                         * (green frames). VA pointers stay the same. */
                        unsigned char mapinfo[64];
                        int mapped = 0;
                        if (g_buf_map) {
                            memset(mapinfo, 0, sizeof mapinfo);
                            mapped = g_buf_map(b, mapinfo, 1) == 1;
                        }
                        g_frame_mapped = mapped;
                        /* Full-plane coherence: the MFC reuses this VA
                         * in-place and writes the next frame while we
                         * copy (top-sample stability checks miss tears
                         * below the top rows — measured: stab never
                         * fired while ~80% of frames failed HF). Two
                         * successive full copies must match; retry
                         * bounded. A coherent copy may be the next
                         * frame's image — acceptable (ring pacing
                         * duplicates/drops by time anyway). */
                        g_frame_stab = 0;
                        for (int attempt = 0; attempt < 3; attempt++) {
                            memcpy(s->ybuf,
                                   (const void *)(uintptr_t)dw[14],
                                   (size_t)ys * hh);
                            memcpy(s->cbuf,
                                   (const void *)(uintptr_t)dw[15],
                                   (size_t)cs * (hh / 2));
                            /* Settle gap between the copies: the
                             * MFC writeback frontier lags the push
                             * signal, so back-to-back reads can be
                             * equal-but-stale ahead of the frontier
                             * (dump-verified garbage bands at varying
                             * row offsets). Sleep + refresh invalidate
                             * so equality means the source was stable
                             * across a real time window. Stability is
                             * sampled (every 4th row, both planes):
                             * the downstream validity/HF checks catch
                             * any tear outside the sampled rows, and
                             * full-frame double copies cost ~2x frame
                             * traffic (live drift source at 30fps). */
                            if (g_stop)
                                break;
                            usleep(2000);
                            invalidate_range(dw[14], (size_t)ys * hh);
                            invalidate_range(dw[15], (size_t)cs * (hh / 2));
                            int stable = 1;
                            for (uint32_t ry = 0; ry < hh && stable; ry += 4)
                                if (memcmp(s->ybuf + (size_t)ry * ys,
                                           (const unsigned char *)(uintptr_t)dw[14] +
                                               (size_t)ry * ys,
                                           ys))
                                    stable = 0;
                            for (uint32_t ry = 0; ry + 1 < hh && stable; ry += 4)
                                if (memcmp(s->cbuf + (size_t)ry * cs,
                                           (const unsigned char *)(uintptr_t)dw[15] +
                                               (size_t)ry * cs,
                                           cs))
                                    stable = 0;
                            if (stable)
                                break;
                            g_stab_mismatch++;
                            g_frame_stab = attempt == 2 ? 2 : 1;
                        }
                        if (mapped)
                            g_buf_unmap(b, mapinfo);
                    }
                    g_armed = 0;
                    if (!g_frame_mapped)
                        g_map_failures++;
                    if (g_frame_stab == 2)
                        g_stab_stillbad++;
                    {
                        /* Validity check: some late frames' VA contents
                         * are garbage (deterministic by clip position;
                         * chroma mean collapses far from 128). Drop
                         * such frames (hold last good); cap consecutive
                         * drops so an odd-but-legit scene still plays. */
                        static int consec_drop;
                        unsigned long ysum = 0, csum = 0;
                        size_t yn = 0, cn = 0;
                        size_t ytot = (size_t)ys * hh;
                        size_t ctot = (size_t)cs * (hh / 2);
                        int valid = 1;
                        int fail_stage = 0;
                        unsigned long dbg_ym = 0, dbg_cm = 0, dbg_hf = 0,
                            dbg_c1 = 0, dbg_c2 = 0;
                        for (size_t off = 0; off < ytot; off += 64) {
                            ysum += s->ybuf[off];
                            yn++;
                        }
                        for (size_t off = 0; off < ctot; off += 64) {
                            csum += s->cbuf[off];
                            cn++;
                        }
                        if (yn && cn) {
                            unsigned long ymean = ysum / yn;
                            unsigned long cmean = csum / cn;
                            dbg_ym = ymean;
                            dbg_cm = cmean;
                            if (ymean < 6 || cmean < 72 || cmean > 184) {
                                valid = 0;
                                fail_stage = 1;
                            }
                        }
                        /* HF noise check: valid animation frames are
                         * smooth (mean |dx| ~1), garbage planes are
                         * noise (mean |dx| ~38-57). Sampled on the
                         * staging Y copy. */
                        if (valid) {
                            unsigned long hf = 0, hn = 0;
                            uint32_t sw = dw[3] ? dw[3] : 1920u;
                            if (sw > 1920u) sw = 1920u;
                            for (uint32_t ry = 0; ry < hh; ry += 16) {
                                const unsigned char *row =
                                    s->ybuf + (size_t)ry * ys;
                                for (uint32_t rx = 0; rx + 1 < sw; rx++) {
                                    int d = (int)row[rx + 1] - (int)row[rx];
                                    hf += (unsigned long)(d < 0 ? -d : d);
                                    hn++;
                                }
                            }
                            if (hn && hf / hn > 6) {
                                valid = 0;
                                fail_stage = 2;
                                dbg_hf = hf / hn;
                            }
                        }
                        /* Per-half chroma: partial garbage (top/bottom
                         * band) dilutes the whole-frame mean into range. */
                        if (valid && cn >= 2) {
                            unsigned long csum2 = 0, csum3 = 0;
                            size_t cn2 = 0, cn3 = 0;
                            size_t cmid = ctot / 2;
                            cmid -= cmid % 64;
                            for (size_t off = 0; off < cmid; off += 64) {
                                csum2 += s->cbuf[off];
                                cn2++;
                            }
                            for (size_t off = cmid; off < ctot; off += 64) {
                                csum3 += s->cbuf[off];
                                cn3++;
                            }
                            dbg_c1 = cn2 ? csum2 / cn2 : 0;
                            dbg_c2 = cn3 ? csum3 / cn3 : 0;
                            if ((cn2 && (dbg_c1 < 72 || dbg_c1 > 184)) ||
                                (cn3 && (dbg_c2 < 72 || dbg_c2 > 184))) {
                                valid = 0;
                                fail_stage = 3;
                            }
                        }
                        if (!valid && consec_drop < 120) {
                            static unsigned long drop_logged;
                            consec_drop++;
                            g_fail_stage[fail_stage]++;
                            fprintf(stderr,
                                    "oa-introplay: drop garbage frame %llu\n",
                                    g_frames);
                            if (drop_logged < 16) {
                                drop_logged++;
                                fprintf(stderr,
                                        "oa-introplay: dropwhy f=%llu stage=%d stab=%d ym=%lu cm=%lu hf=%lu c1=%lu c2=%lu ys=%u cs=%u hh=%u va=%#x/%#x\n",
                                        g_frames, fail_stage, g_frame_stab,
                                        dbg_ym, dbg_cm, dbg_hf, dbg_c1, dbg_c2,
                                        ys, cs, hh, dw[14], dw[15]);
                            }
                            g_frames++;
                            return;
                        }
                        consec_drop = 0;
                    }
                    pthread_mutex_lock(&g_ring_lock);
                    memcpy(s->desc, buf, sizeof s->desc);
                    s->buf = NULL;
                    s->pts_ns = slot_pts;
                    g_ring_head = (slot_idx + 1) % RING_N;
                } else {
                    memcpy(s->desc, buf, sizeof s->desc);
                    s->buf = p_ref ? p_ref(b) : NULL;
                    s->pts_ns = slot_pts;
                    g_ring_head = (g_ring_head + 1) % RING_N;
                }
                pthread_cond_signal(&g_ring_cond);
            } else {
                g_pace++; /* stopping: drop */
            }
            pthread_mutex_unlock(&g_ring_lock);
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
    if (b && (w[0] & 0x10ul)) {
        if (g_decode_only) {
            g_calls++;
            g_frames++;
        } else {
            replay_frame(b);
        }
    }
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
        /* No SA_RESTART: a sleeping main loop must wake and run
         * the restore teardown instead of dying on the spot. */
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_term;
        sa.sa_flags = 0;
        sigaction(SIGTERM, &sa, NULL);
        sigaction(SIGINT, &sa, NULL);
    }
    g_decode_only = getenv("OA_INTROPLAY_DECODE_ONLY") != NULL;
    g_skipb7 = getenv("OA_INTROPLAY_SKIPB7") != NULL;
    g_noremap = getenv("OA_INTROPLAY_NOREMAP") != NULL;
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
    if (!g_decode_only) {
        g_drmfd = open("/dev/dri/card0", O_RDWR);
        if (g_drmfd < 0) {
            fprintf(stderr, "oa-introplay: open /dev/dri/card0: %s\n",
                    strerror(errno));
            return 1;
        }
        discover_crtc();
        if (getenv("OA_INTROPLAY_CREATEFB"))
            g_video_fb = create_video_fb();
    }
    /* fb0 conversion is the default scanout (FR2IP desc-scan garbles
     * under full-kill; see fb0_submit). OA_INTROPLAY_NOFB0=1 restores
     * the FR2IP DP-submit path; fb0_init failure also falls back. */
    if (!g_decode_only && !getenv("OA_INTROPLAY_NOFB0") && fb0_init() == 0) {
        g_fb0mode = 1;
        {
            /* LAZY: NOW fails on libNDAL3's unresolved ALSA symbol
             * in this process (see worker retry below). */
            void *ex = dlopen("/vendor/lib/libNDAL_EX.so", RTLD_LAZY | RTLD_GLOBAL);
            if (ex) {
                void *sym = dlsym(ex, "NDALex_GPU_Cache_Invalidate");
                if (sym)
                    memcpy(&g_cache_inval, &sym, sizeof sym);
            }
            if (!g_cache_inval)
                fprintf(stderr, "oa-introplay: cache invalidate unavailable\n");
        }
        for (int i = 0; i < RING_N; i++) {
            g_ring[i].ybuf = malloc(2048u * 1080u);
            g_ring[i].cbuf = malloc(2048u * 540u);
            if (!g_ring[i].ybuf || !g_ring[i].cbuf) {
                fprintf(stderr, "oa-introplay: fb0 staging alloc failed\n");
                g_fb0mode = 0;
                break;
            }
        }
    }
    { const char *e = getenv("OA_INTROPLAY_B7LAYOUT");
      if (e) g_b7_pick = atoi(e); }
    fprintf(stderr, "oa-introplay: crtc=%u (no XR24 dumb fb)\n", g_crtc_id);
    /* Note: DRM_IOCTL_SET_MASTER cannot steal mastership from the
     * EGL worker (EINVAL, probed); plane-commit 0xb7 faults EFAULT
     * under display.renderer=egl while succeeding under CPU
     * present and standalone. See WP-INTRO-VIDEO report. */
    if (!g_decode_only && getenv("OA_INTROPLAY_ALPHA")) {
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
    int (*p_seek)(void *, int, int, uint64_t);
    unsigned long (*p_buf_type)(void);
    void *(*p_get_bus)(void *);
    void *(*p_bus_pop)(void *, unsigned long long, int);
    /* p_mini_unref/p_ref are file-static (submit worker) */
    *(void **)&p_gst_init = dlsym(g_gst, "gst_init");
    *(void **)&p_parse_launch = dlsym(g_gst, "gst_parse_launch");
    *(void **)&p_set_state = dlsym(g_gst, "gst_element_set_state");
    *(void **)&p_get_child = dlsym(g_gst, "gst_bin_get_by_name");
    *(void **)&p_get_pad = dlsym(g_gst, "gst_element_get_static_pad");
    *(void **)&p_add_probe = dlsym(g_gst, "gst_pad_add_probe");
    *(void **)&p_buf_type = dlsym(g_gst, "gst_buffer_get_type");
    *(void **)&p_extract = dlsym(g_gst, "gst_buffer_extract");
    *(void **)&p_seek = dlsym(g_gst, "gst_element_seek_simple");
    *(void **)&p_get_bus = dlsym(g_gst, "gst_element_get_bus");
    *(void **)&p_bus_pop = dlsym(g_gst, "gst_bus_timed_pop_filtered");
    *(void **)&p_mini_unref = dlsym(g_gst, "gst_mini_object_unref");
    *(void **)&p_ref = dlsym(g_gst, "gst_mini_object_ref");
    if (!p_gst_init || !p_parse_launch || !p_set_state || !p_get_child ||
        !p_get_pad || !p_add_probe || !p_buf_type || !p_extract ||
        !p_get_bus || !p_bus_pop || !p_mini_unref) {
        fprintf(stderr, "oa-introplay: dlsym missing\n");
        return 1;
    }
    (void)p_bus_pop;
    {
        void *sym = dlsym(g_gst, "gst_buffer_map");
        if (sym)
            memcpy(&g_buf_map, &sym, sizeof sym);
        sym = dlsym(g_gst, "gst_buffer_unmap");
        if (sym)
            memcpy(&g_buf_unmap, &sym, sizeof sym);
        if (!g_buf_map || !g_buf_unmap)
            fprintf(stderr, "oa-introplay: gst_buffer_map unavailable\n");
    }
    (void)p_mini_unref; /* retained for EOS-bus use; see sleep loop */
    if (pthread_create(&g_worker, NULL, submit_worker, NULL) == 0) {
        struct sched_param sp;
        sp.sched_priority = 20;
        if (pthread_setschedparam(g_worker, SCHED_FIFO, &sp) != 0)
            fprintf(stderr, "oa-introplay: worker sched_fifo failed\n");
        g_worker_on = 1;
    } else
        fprintf(stderr, "oa-introplay: submit worker create failed\n");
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
    /* Prime copies the whole input before playback, so it is
     * only for regular files: on a live FIFO (Miracast) the copy
     * blocks until EOF — i.e. until the cast ends — and GST
     * never starts during the cast (zero frames submitted,
     * verified on-TV 2026-12-18). FIFOs play directly. */
    int input_regular = 0;
    {
        struct stat st;
        if (stat(argv[1], &st) == 0 && S_ISREG(st.st_mode))
            input_regular = 1;
    }
    if (((g_fb0mode && !getenv("OA_INTROPLAY_NOPRIME")) ||
         getenv("OA_INTROPLAY_PRIME")) && input_regular) {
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
        /* Frame cap is for boot clips (~100 frames). Live FIFO
         * input (Miracast) must run until stall/EOF/SIGTERM —
         * the 600-frame cap killed a GND cast at ~20 s. Loop
         * mode (screensaver) seeks to 0 at EOS instead of exiting. */
        int loop_mode = getenv("OA_INTROPLAY_LOOP") != NULL;
        while (loop_mode || (input_regular ? (g_frames < 600) : 1)) {
            if (p_ctx_iter && ctx) {
                for (int i = 0; i < 10; i++)
                    p_ctx_iter(ctx, 0);
            }
            sleep(1);
            if (g_term) {
                fprintf(stderr, "oa-introplay: SIGTERM exit\n");
                break;
            }
            if (g_frames != last) {
                last = g_frames;
                idle = 0;
            } else if (++idle > 10) {
                if (loop_mode && p_seek && p_seek(pipe, 3 /*GST_FORMAT_TIME*/, 1 /*FLUSH*/, 0)) {
                    fprintf(stderr, "oa-introplay: loop seek to start\n");
                    idle = 0;
                    last = g_frames;
                } else {
                    fprintf(stderr, "oa-introplay: stall/EOS exit\n");
                    break;
                }
            }
        }
    }
    g_stop = 1;
    pthread_mutex_lock(&g_ring_lock);
    pthread_cond_broadcast(&g_ring_cond);
    pthread_cond_broadcast(&g_ring_notfull);
    pthread_mutex_unlock(&g_ring_lock);
    if (g_worker_on)
        pthread_join(g_worker, NULL);
    if (g_fb0mode)
        fb0_restore();
    fprintf(stderr, "oa-introplay: done frames=%llu\n", g_frames);
    fprintf(stderr,
            "oa-introplay: counters calls=%lu drop=%lu w0fail=%lu nodesc=%lu "
            "submit=%lu rc51fail=%lu rcB7fail=%lu b7retry=%lu latedrop=%lu\n",
            g_calls, g_pace, g_w0f, g_nodesc, g_submit, g_rc1f, g_rc2f, g_b7retry, g_late_drops);
    fprintf(stderr,
            "oa-introplay: coherence stab=%lu stillbad=%lu mapfail=%lu failmean=%lu failhf=%lu failhalfc=%lu\n",
            g_stab_mismatch, g_stab_stillbad, g_map_failures,
            g_fail_stage[1], g_fail_stage[2], g_fail_stage[3]);
    if (prime_path[0])
        unlink(prime_path);
    return 0;
}
