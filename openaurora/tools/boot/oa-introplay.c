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
static int g_skipb7;
static int g_prime;
static int g_skipfirst;
static int g_primesubmit;
static int g_unmuted;
static unsigned long long g_frames;
/* pacing state lives in the submit worker (below) */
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

/* now_us removed: pacing uses clock_nanosleep in the worker */

/* Pacing lives in the submit worker (below): the pad probe only
 * enqueues. Dropping frames in-probe loses bursts (decoder
 * delivers >> realtime in bursts); sleeping in-probe wedges the
 * decoder loop after the reorder depth. */

static int g_descdebug;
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
#define RING_N 64
struct ring_slot {
    unsigned char desc[420];
    void *buf; /* ref'd GstBuffer or NULL */
};
static struct ring_slot g_ring[RING_N];
static int g_ring_head, g_ring_tail;
static pthread_mutex_t g_ring_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ring_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_ring_notfull = PTHREAD_COND_INITIALIZER;
static volatile int g_stop;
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

static void submit_desc(unsigned char *buf)
{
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
        if (dw[24] == 4u)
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

static void *submit_worker(void *arg)
{
    struct timespec next;
    int have_next = 0;
    (void)arg;
    for (;;) {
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
        if (!g_stop) {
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
                memcpy(s->desc, buf, sizeof s->desc);
                s->buf = p_ref ? p_ref(b) : NULL;
                g_ring_head = (g_ring_head + 1) % RING_N;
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
    discover_crtc();
    fprintf(stderr, "oa-introplay: crtc=%u (no XR24 dumb fb)\n", g_crtc_id);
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
    /* p_mini_unref/p_ref are file-static (submit worker) */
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
    *(void **)&p_ref = dlsym(g_gst, "gst_mini_object_ref");
    if (!p_gst_init || !p_parse_launch || !p_set_state || !p_get_child ||
        !p_get_pad || !p_add_probe || !p_buf_type || !p_extract ||
        !p_get_bus || !p_bus_pop || !p_mini_unref) {
        fprintf(stderr, "oa-introplay: dlsym missing\n");
        return 1;
    }
    (void)p_bus_pop;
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
    g_stop = 1;
    pthread_mutex_lock(&g_ring_lock);
    pthread_cond_broadcast(&g_ring_cond);
    pthread_cond_broadcast(&g_ring_notfull);
    pthread_mutex_unlock(&g_ring_lock);
    if (g_worker_on)
        pthread_join(g_worker, NULL);
    fprintf(stderr, "oa-introplay: done frames=%llu\n", g_frames);
    fprintf(stderr,
            "oa-introplay: counters calls=%lu drop=%lu w0fail=%lu nodesc=%lu submit=%lu rc51fail=%lu rcB7fail=%lu b7retry=%lu\n",
            g_calls, g_pace, g_w0f, g_nodesc, g_submit, g_rc1f, g_rc2f,
            g_b7retry);
    if (prime_path[0])
        unlink(prime_path);
    return 0;
}
