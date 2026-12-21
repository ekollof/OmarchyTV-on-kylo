/* oa-player — single-process TS/HLS stream player.
 *
 * Input (argv[1]): an http(s) URL, an .m3u8 HLS playlist URL, or a
 * local file path. The TS demuxer (adapted from oa-miracast.c /
 * oa-stream.c; RTSP/RTP/MICE/P2P legs dropped) splits H.264 video
 * access units and AAC audio frames. Video decodes in-process:
 * access units go to an appsrc -> h264parse -> omx_nvt_video_dec
 * pipeline whose decoded buffers are intercepted by a pad probe
 * and presented by a paced worker (fb0 CPU-convert by default,
 * FR2IP DP-submit fallback) — the machinery proven in
 * oa-introplay, re-hosted here so stream playback never spawns
 * the introplay binary. Audio goes to the in-process esplayer
 * hosting (libesplyrclient, stock aurora model).
 *
 * A/V sync: ONE shared anchor (first PES PTS90 <-> monotonic
 * arrival). Video AUs carry anchor-relative PTS into appsrc; the
 * present worker paces on them and publishes its first-frame
 * decode-latency offset, which the audio feeder also waits for,
 * so both legs present on the same timeline. A worker
 * re-baseline shifts the shared anchor (both legs slip together
 * instead of drifting apart).
 *
 * Launched by ui_omarchy for pane-line "play:" actions; killed
 * on stop (SIGTERM: appsrc EOS + pipeline teardown + fb0
 * restore). HTTP(S) fetching is via wget subprocesses (busybox
 * TLS is broken against modern servers; plain-http streams and
 * local files are the reliable inputs, https best-effort).
 */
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
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <dlfcn.h>
#include <linux/fb.h>

#include "openaurora/oa_util.h"

static volatile sig_atomic_t g_stop;
static void on_signal(int sig) { (void)sig; g_stop = 1; }

#define VAU_N 32 /* video AU queue depth (demux -> appsrc feeder) */

struct session {
    /* TS demux state (video ES extracted for the decoder) */
    int pmt_pid, video_pid, video_type;
    int pes_hdr_skip;
    long pes_left; /* -1 unbounded */
    unsigned char tsbuf[376];
    int tslen;
    /* Audio leg: demuxed AAC frames -> esplayer in-process. */
    int audio_pid, audio_type;
    int a_pes_hdr_skip;
    long a_pes_left;
    unsigned char *a_buf; /* ADTS reassembly buffer */
    size_t a_len, a_cap;
    uint64_t a_pts;     /* synthetic fallback PTS (ns) */
    uint64_t a_pes_pts; /* current audio PES PTS (90kHz) */
    int a_pes_pts_valid;
    uint64_t a_frame_pts; /* next audio frame PTS (90kHz) */
    int a_frame_pts_valid;
    uint64_t v_pes_pts; /* current video PES PTS (90kHz) */
    int v_pes_pts_valid;
    int64_t sync_anchor_pts;   /* 90kHz anchor, -1 unset */
    uint64_t sync_anchor_mono; /* anchor arrival (monotonic ns) */
    uint64_t sync_lag_ns;      /* EMA of video pacing debt */
    unsigned long sync_reanchors;
    unsigned long sync_pusi_count;
    /* Frame ring between demux (audio_emit) and feeder thread. */
    unsigned char *ring_data[256];
    int ring_len[256];
    uint64_t ring_pts[256];
    int ring_head, ring_tail, ring_count;
    pthread_mutex_t ring_mu;
    pthread_cond_t ring_cv;
    int esp_started; /* esplayer session live */
    pthread_t esp_thread;
    int esp_thread_on;
    volatile int audio_stop;
    unsigned audio_rate;     /* from ADTS header, 0 = unknown */
    unsigned audio_channels; /* from ADTS header, 0 = unknown */
    int audio_ac3;           /* 0 = not AC-3, 1 = AC-3, 2 = E-AC-3 (sniffed) */
    uint64_t a_cur_pts_ns;   /* PTS assigned to the current audio PES */
    int audio_dead;          /* esplayer failed; drop audio */
    int esp_utils_done;
    unsigned char *v_pes; /* current PES ES accumulation buffer */
    size_t v_pes_len, v_pes_cap;
    uint64_t v_pes_pts90;
    int v_pes_overflow;
    unsigned long v_fed; /* AUs enqueued (synthetic-PTS fallback) */
    int64_t start_ms;    /* OA_PLAYER_START_MS resume seek (0=off) */
    int seek_done;
    int64_t seek_base_ns; /* rel PTS of seek IDR (pts rebased by this) */
    int64_t last_pts_ns; /* last presented anchor-rel PTS (pos file) */
    /* Video AU queue: demux -> appsrc feeder thread. Decouples
     * audio feeding from decode pace: the demux thread never
     * blocks on the decoder (drops whole AUs when full). */
    unsigned char *vau_data[VAU_N];
    size_t vau_len[VAU_N];
    int64_t vau_pts[VAU_N]; /* anchor-relative ns, -1 = none */
    int vau_head, vau_tail, vau_count;
    pthread_mutex_t vau_mu;
    pthread_cond_t vau_cv;
    pthread_t vau_thread;
    int vau_thread_on;
    volatile int vau_stop;
    unsigned long vau_drops;
    /* In-process decode/present pipeline (see player_init). */
    void *pl_pipe, *pl_src, *pl_dec;
    int pl_on;
    int64_t v_present_offset_ns; /* first-frame decode latency */
    int v_offset_valid;
};

typedef void GstBuffer;

/* Player glue shared with the transplanted present machinery
 * below (probe/ring/worker): the live session for the shared
 * sync anchor, plus the appsrc/buffer dlsym handles. */
static struct session *g_pl_session;

/* Position report for the UI resume store: last presented
 * anchor-relative position (ms). Written periodically by the
 * present worker and finally at teardown (before exit, so a
 * BACK stop's waitpid observes the final value). */
static void pl_write_pos(struct session *s)
{
    FILE *f = fopen("/tmp/oa-player-pos.txt", "w");
    if (!f)
        return;
    fprintf(f, "%lld\n",
            (long long)((s->last_pts_ns + s->seek_base_ns) / 1000000LL));
    fclose(f);
}

static void *(*p_buf_wrap)(int, void *, size_t, size_t, size_t, void *,
                           void *);

static void pl_free_data(void *p)
{
    free(p);
}
static unsigned (*p_app_push)(void *, void *);
static unsigned (*p_app_eos)(void *);
static void (*p_app_set_caps)(void *, void *);
static void *(*p_caps_string)(const char *);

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
        fprintf(stderr, "oa-player: create dumb fb failed errno=%d\n", errno);
        return 0;
    }
    struct oa_drm_fb2 fb;
    memset(&fb, 0, sizeof fb);
    fb.width = 1920; fb.height = 1080; fb.pixel_format = 0x34325258u; /* XR24 */
    fb.handles[0] = d.handle; fb.pitches[0] = d.pitch;
    if (ioctl(g_drmfd, _IOWR('d', 0xb8, struct oa_drm_fb2), &fb) != 0) {
        fprintf(stderr, "oa-player: addfb2 errno=%d\n", errno);
        return 0;
    }
    fprintf(stderr, "oa-player: created video fb=%u handle=%u pitch=%u\n",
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

static void on_segv(int sig, siginfo_t *info, void *ctx)
{
    (void)sig; (void)ctx;
    if (g_armed)
        siglongjmp(g_jb, 1);
    fprintf(stderr, "oa-player: SIGSEGV fault=%p\n",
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
                fprintf(stderr,
                        "oa-player: cache invalidate unavailable, skipping\n");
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
static int g_av_anchor_on;
static unsigned long g_late_drops;
static struct ring_slot g_ring[RING_N];
static int g_ring_head, g_ring_tail;
static pthread_mutex_t g_ring_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_ring_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t g_ring_notfull = PTHREAD_COND_INITIALIZER;
/* SIGTERM/SIGINT exit flag: without a handler the default action
 * kills the process mid-session, skipping fb0_restore() and
 * leaving the CRTC latched to this process's fb0 (black panel
 * until reboot, observed after Miracast casts 2026-12-18).
 * The handler only sets the flag; the main loop breaks into the
 * normal teardown (worker join + fb0_restore). */
static volatile sig_atomic_t g_stop;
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
static int g_nomsync; /* OA_PLAYER_NOMSYNC: skip per-frame msync */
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
        fprintf(stderr, "oa-player: fb0 open errno=%d\n", errno);
        return -1;
    }
    memset(&fx, 0, sizeof fx);
    memset(&g_fb0var, 0, sizeof g_fb0var);
    if (ioctl(g_fb0fd, FBIOGET_FSCREENINFO, &fx) != 0 ||
        ioctl(g_fb0fd, FBIOGET_VSCREENINFO, &g_fb0var) != 0) {
        fprintf(stderr, "oa-player: fb0 info errno=%d\n", errno);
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
            fprintf(stderr, "oa-player: fb0 activate errno=%d\n", errno);
        memset(&fx, 0, sizeof fx);
        if (ioctl(g_fb0fd, FBIOGET_FSCREENINFO, &fx) == 0 &&
            ioctl(g_fb0fd, FBIOGET_VSCREENINFO, &g_fb0var) != 0)
            fprintf(stderr, "oa-player: fb0 re-info errno=%d\n", errno);
    }
    g_fb0line = fx.line_length;
    if (!g_fb0line && g_fb0var.xres)
        g_fb0line = g_fb0var.xres * 4;
    g_fb0len = fx.smem_len;
    g_fb0map = mmap(NULL, g_fb0len, PROT_READ | PROT_WRITE, MAP_SHARED,
                    g_fb0fd, 0);
    if (g_fb0map == MAP_FAILED) {
        fprintf(stderr, "oa-player: fb0 mmap errno=%d\n", errno);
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
        fprintf(stderr, "oa-player: fb0 pan0 errno=%d\n", errno);
    fprintf(stderr, "oa-player: fb0 %ux%u line=%u len=%zu\n",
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
                fprintf(stderr, "oa-player: fb0 restore pan errno=%d\n",
                        errno);
        } else {
            fprintf(stderr, "oa-player: fb0 restore getvar errno=%d\n",
                    errno);
            g_fb0var.yoffset = 0;
            if (ioctl(g_fb0fd, FBIOPAN_DISPLAY, &g_fb0var) != 0)
                fprintf(stderr, "oa-player: fb0 restore pan(cached) errno=%d\n",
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
        static unsigned char rowbig[1920 * 4];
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
        /* Full-cover output rewrites every pixel below; skip the
         * full-page black fill (bars only exist when the output
         * rect is smaller than the panel). */
        if (out_w != dw || out_h != dh) {
            uint32_t *pw = (uint32_t *)page;
            for (size_t i = 0; i + 4 <= pagebytes; i += 4)
                pw[i / 4] = 0xff000000u; /* opaque black */
        }
        /* Fixed-point scale steps: per-pixel/per-row divisions
         * (dx*w/out_w) cost ~150 ms/frame at 1080p output on this
         * CPU (measured on-TV 2026-12-20: worker due-now stepping
         * -150 ms/frame) and throttled the whole pipeline. Each
         * source row is converted+expanded once, then memcpy'd
         * to every output row that maps to it. */
        uint32_t xstep = (uint32_t)(((uint64_t)w << 16) / out_w);
        uint32_t ystep = (uint32_t)(((uint64_t)h << 16) / out_h);
        uint32_t yacc = 0;
        uint32_t sy_prev = 0xffffffffu;
        for (uint32_t dy = 0; dy < out_h; dy++) {
            uint32_t sy = yacc >> 16;
            yacc += ystep;
            unsigned char *dst = page + (size_t)(oy + dy) * g_fb0line;
            uint32_t *dpx = ((uint32_t *)dst) + ox;
            if (sy != sy_prev) {
                const unsigned char *yr = yv + (size_t)sy * ys;
                const unsigned char *cr = cv + (size_t)(sy / 2) * cs;
                const uint32_t *tpx = (const uint32_t *)rowtmp;
                uint32_t *big = (uint32_t *)rowbig;
                uint32_t xacc = 0;
                sy_prev = sy;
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
                for (uint32_t dx = 0; dx < out_w; dx++) {
                    big[dx] = tpx[xacc >> 16];
                    xacc += xstep;
                }
            }
            memcpy(dpx, rowbig, out_w * sizeof(uint32_t));
        }
    }
    size_t pagebytes = (size_t)g_fb0var.yres * g_fb0line;
    if (!g_nomsync)
        (void)msync(page, pagebytes, MS_SYNC);
    /* No post-convert green check here (oa-player): it read back
     * 32K samples from uncached fb0 per frame (~10 ms) and the
     * probe validity checks already gate garbage frames. */
    {
        struct fb_var_screeninfo v = g_fb0var;
        v.yoffset = (uint32_t)g_fb0page * g_fb0var.yres;
        int prc = ioctl(g_fb0fd, FBIOPAN_DISPLAY, &v);
        if (prc != 0)
            fprintf(stderr, "oa-player: fb0 pan page=%d rc=%d errno=%d\n",
                    g_fb0page, prc, errno);
        else {
            if (g_submit < 4)
                fprintf(stderr, "oa-player: fb0 pan page=%d ok\n", g_fb0page);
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
        fprintf(stderr, "oa-player: pre14 (ChangeInput) rc=%d errno=%d\n",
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
                    "oa-player: scan stride %u/%u fmt60=%u wh=%u/%u\n",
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
            fprintf(stderr, "oa-player: desc+0x6c was %08x, masking to bit1\n",
                    dw[27]);
        dw[27] &= 2u;
        {
            uint32_t yp = va_phys(dw[14]);
            uint32_t cp = va_phys(dw[15]);
            if (g_submit == 0)
                fprintf(stderr,
                        "oa-player: phys desc %08x/%08x pagemap %08x/%08x\n",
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
            fprintf(stderr, "oa-player: plane 55 has no fb; scanning the decoder frame only\n");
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
                            "oa-player: SETPLANE fb=%u crtc=%ux%u src=%ux%u\n",
                            b7[2], b7[6], b7[7],
                            b7[10] >> 16, b7[11] >> 16);
                }
                break;
            }
            if (g_rc2f < 4)
                fprintf(stderr,
                        "oa-player: rcB7 fail=%d errno=%d layout=%d\n",
                        rc2, errno, lay);
            g_b7retry++;
        }
    } else {
        rc2 = 0;
    }
    g_submit++;
    if (rc1) { if (g_rc1f < 3) fprintf(stderr, "oa-player: rc51 fail=%d errno=%d\n", rc1, errno); g_rc1f++; }
    if (rc2) g_rc2f++;
    if (!rc1 && !rc2 && !g_unmuted) {
        uint32_t onoff[3] = { 0x37, 1, 0 };
        int rcu = ioctl(g_drmfd, 0xc00c6455, onoff);
        fprintf(stderr, "oa-player: unmute rc=%d errno=%d\n",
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
                /* PTS-paced presentation (stock sink model):
                 * present at PTS due time on the worker anchor;
                 * drop frames >100 ms late instead of drifting. */
                struct timespec now;
                clock_gettime(CLOCK_MONOTONIC, &now);
                uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ULL +
                                  (uint64_t)now.tv_nsec;
                if (!g_av_anchor_on) {
                    g_av_anchor_pts = s->pts_ns;
                    g_av_anchor_mono = now_ns;
                    g_av_anchor_on = 1;
                    /* Publish the decode-latency offset on the
                     * shared sync anchor: the audio feeder waits
                     * for this so audio presents on the video
                     * timeline, not the demux-arrival timeline. */
                    if (g_pl_session &&
                        g_pl_session->sync_anchor_pts >= 0) {
                        int64_t off =
                            (int64_t)(now_ns - (uint64_t)s->pts_ns) -
                            (int64_t)g_pl_session->sync_anchor_mono;
                        if (off < 0)
                            off = 0;
                        if (off > 60000000000LL)
                            off = 60000000000LL;
                        g_pl_session->v_present_offset_ns = off;
                        g_pl_session->v_offset_valid = 1;
                    }
                }
                int64_t due = (int64_t)g_av_anchor_mono +
                              (s->pts_ns - g_av_anchor_pts);
                {
                    static unsigned long wlog;
                    if (wlog < 3 || wlog % 300 == 0)
                        fprintf(stderr,
                                "oa-player: worker pts=%lld due-now=%lld ms\n",
                                (long long)s->pts_ns,
                                (long long)((due - (int64_t)now_ns) /
                                            1000000LL));
                    wlog++;
                }
                if ((int64_t)now_ns > due + 1000000000LL) {
                    /* >1 s late: re-baseline anchor (present now)
                     * instead of dropping — decode latency at
                     * startup is ~0.5 s, so drop-if-late storms.
                     * Shift the shared anchor by the same amount
                     * so audio slips with video, never drifts. */
                    g_av_anchor_mono += (uint64_t)((int64_t)now_ns - due);
                    if (g_pl_session &&
                        g_pl_session->sync_anchor_pts >= 0)
                        g_pl_session->sync_anchor_mono +=
                            (uint64_t)((int64_t)now_ns - due);
                    g_late_drops++;
                    if (g_late_drops <= 16)
                        fprintf(stderr,
                                "oa-player: re-baseline pts=%lld late=%lld ms\n",
                                (long long)s->pts_ns,
                                (long long)(((int64_t)now_ns - due) / 1000000));
                    due = (int64_t)now_ns;
                }
                /* Chunked sleep: an abstime sleep to a far due
                 * would stall teardown's worker join (SIGKILL
                 * escalation skips fb0_restore). */
                while (!g_stop && due > (int64_t)now_ns) {
                    int64_t rem_ns = due - (int64_t)now_ns;
                    struct timespec dl;
                    struct timespec now2;
                    if (rem_ns > 100000000LL)
                        rem_ns = 100000000LL;
                    dl.tv_sec = (time_t)(rem_ns / 1000000000LL);
                    dl.tv_nsec = (long)(rem_ns % 1000000000LL);
                    clock_nanosleep(CLOCK_MONOTONIC, 0, &dl, NULL);
                    clock_gettime(CLOCK_MONOTONIC, &now2);
                    now_ns = (uint64_t)now2.tv_sec * 1000000000ULL +
                             (uint64_t)now2.tv_nsec;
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
            if (g_pl_session) {
                g_pl_session->last_pts_ns = s->pts_ns;
                if ((g_submit % 150) == 0)
                    pl_write_pos(g_pl_session);
            }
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
            uint64_t now_ns = (uint64_t)now.tv_sec * 1000000000ULL +
                              (uint64_t)now.tv_nsec;
            if (!g_av_anchor_on) {
                g_av_anchor_pts = slot.pts_ns;
                g_av_anchor_mono = now_ns;
                g_av_anchor_on = 1;
                if (g_pl_session && g_pl_session->sync_anchor_pts >= 0) {
                    int64_t off =
                        (int64_t)(now_ns - (uint64_t)slot.pts_ns) -
                        (int64_t)g_pl_session->sync_anchor_mono;
                    if (off < 0)
                        off = 0;
                    if (off > 60000000000LL)
                        off = 60000000000LL;
                    g_pl_session->v_present_offset_ns = off;
                    g_pl_session->v_offset_valid = 1;
                }
            }
            int64_t due = (int64_t)g_av_anchor_mono +
                          (slot.pts_ns - g_av_anchor_pts);
            if ((int64_t)now_ns > due + 1000000000LL) {
                g_av_anchor_mono += (uint64_t)((int64_t)now_ns - due);
                if (g_pl_session && g_pl_session->sync_anchor_pts >= 0)
                    g_pl_session->sync_anchor_mono +=
                        (uint64_t)((int64_t)now_ns - due);
                g_late_drops++;
                due = (int64_t)now_ns;
            }
            while (!g_stop && due > (int64_t)now_ns) {
                int64_t rem_ns = due - (int64_t)now_ns;
                struct timespec dl;
                struct timespec now2;
                if (rem_ns > 100000000LL)
                    rem_ns = 100000000LL;
                dl.tv_sec = (time_t)(rem_ns / 1000000000LL);
                dl.tv_nsec = (long)(rem_ns % 1000000000LL);
                clock_nanosleep(CLOCK_MONOTONIC, 0, &dl, NULL);
                clock_gettime(CLOCK_MONOTONIC, &now2);
                now_ns = (uint64_t)now2.tv_sec * 1000000000ULL +
                         (uint64_t)now2.tv_nsec;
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
        if (g_pl_session) {
            g_pl_session->last_pts_ns = slot.pts_ns;
            if ((g_submit % 150) == 0)
                pl_write_pos(g_pl_session);
        }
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
    int64_t slot_pts = bpts_raw == 0xffffffffffffffffULL
                           ? -1
                           : (int64_t)bpts_raw;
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
                    "oa-player: submit va=%08x/%08x phys=%08x/%08x w6c=%08x\n",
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
                    fprintf(stderr, "oa-player: dumped decoder Y/C\n");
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
                fprintf(stderr, "oa-player: dumped va14=%#x va15=%#x\n",
                        w[14], w[15]);
            }
        }
        if (g_descdebug && g_frames < 8) {
            uint32_t *w = (uint32_t *)buf;
            fprintf(stderr,
                    "oa-player: desc f=%llu w0=%#x fmt2=%u w3=%u w4=%u "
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
                        for (int attempt = 0; attempt < 1; attempt++) {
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
                            /* Compare only the active width: bytes
                             * past dw[3] in each stride row are
                             * MFC padding junk that changes per
                             * frame (at 360p most of the 2048-byte
                             * row is padding, so the full-row
                             * compare never stabilizes). */
                            uint32_t actw = dw[3] ? dw[3] : ys;
                            if (actw > ys)
                                actw = ys;
                            for (uint32_t ry = 0; ry < hh && stable; ry += 4)
                                if (memcmp(s->ybuf + (size_t)ry * ys,
                                           (const unsigned char *)(uintptr_t)dw[14] +
                                               (size_t)ry * ys,
                                           actw))
                                    stable = 0;
                            for (uint32_t ry = 0; ry + 1 < hh && stable; ry += 4) {
                                uint32_t actc = actw < cs ? actw : cs;
                                if (memcmp(s->cbuf + (size_t)ry * cs,
                                           (const unsigned char *)(uintptr_t)dw[15] +
                                               (size_t)ry * cs,
                                           actc))
                                    stable = 0;
                            }
                            if (stable)
                                break;
                            g_stab_mismatch++;
                            g_frame_stab = attempt == 1 ? 2 : 1;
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
                            /* Stream-content bounds (oa-player):
                             * the intro-clip bounds (chroma
                             * 72..184) reject legit dim/desaturated
                             * video (chroma ~67-72 measured on-TV).
                             * True garbage collapses chroma far
                             * outside 40..216. */
                            if (ymean < 6 || cmean < 40 || cmean > 216) {
                                valid = 0;
                                fail_stage = 1;
                            }
                        }
                        /* HF noise check: stream video (camera
                         * grain) measures mean |dx| ~7; garbage
                         * planes are noise (mean |dx| ~38-57).
                         * Sampled on the staging Y copy. */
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
                            if (hn && hf / hn > 20) {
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
                            if ((cn2 && (dbg_c1 < 40 || dbg_c1 > 216)) ||
                                (cn3 && (dbg_c2 < 40 || dbg_c2 > 216))) {
                                valid = 0;
                                fail_stage = 3;
                            }
                        }
                        if (!valid && consec_drop < 120) {
                            static unsigned long drop_logged;
                            consec_drop++;
                            g_fail_stage[fail_stage]++;
                            fprintf(stderr,
                                    "oa-player: drop garbage frame %llu\n",
                                    g_frames);
                            if (drop_logged < 16) {
                                drop_logged++;
                                fprintf(stderr,
                                        "oa-player: dropwhy f=%llu stage=%d stab=%d ym=%lu cm=%lu hf=%lu c1=%lu c2=%lu ys=%u cs=%u hh=%u va=%#x/%#x\n",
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
        fprintf(stderr, "oa-player: descriptor fault frame %llu\n",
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
static void set_vendor_env(void)
{
    if (access("/vendor/lib/gstreamer", F_OK) == 0) {
        setenv("LD_LIBRARY_PATH", "/vendor/lib:/vendor/lib/gstreamer", 1);
        setenv("GST_PLUGIN_PATH",
               "/vendor/lib/gstreamer/gstreamer-1.0:/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
        setenv("GST_PLUGIN_PATH_1_0",
               "/vendor/lib/gstreamer/gstreamer-1.0:/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
        setenv("GST_PLUGIN_SCANNER",
               "/vendor/lib/gstreamer/libexec/gstreamer-1.0/gst-plugin-scanner", 1);
        setenv("GST_OMX_CONFIG_DIR", "/vendor", 1);
        {
            const char *orig = getenv("LD_PRELOAD");
            char merged[512] = "";
            if (access("/lib/librt.so.1", F_OK) == 0)
                snprintf(merged, sizeof merged, "/lib/librt.so.1");
            if (orig && *orig && !strstr(orig, "librt.so") &&
                !strstr(orig, "libnpc.so")) {
                size_t used = strlen(merged);
                snprintf(merged + used, sizeof merged - used, "%s%s",
                         used ? ":" : "", orig);
            }
            if (access("/vendor/lib/nlib/libnpc.so", F_OK) == 0 &&
                !strstr(merged, "libnpc.so")) {
                size_t used = strlen(merged);
                snprintf(merged + used, sizeof merged - used, "%s%s",
                         used ? ":" : "", "/vendor/lib/nlib/libnpc.so");
            }
            if (merged[0])
                setenv("LD_PRELOAD", merged, 1);
        }
    }
    if (access("/buffer", F_OK) == 0) {
        setenv("GST_REGISTRY", "/buffer/openaurora-gstreg.bin", 1);
        setenv("GST_REGISTRY_1_0", "/buffer/openaurora-gstreg.bin", 1);
    }
}

static void audio_stop_all(struct session *s);
/* ---- audio leg -------------------------------------------------------
 * Demuxed AAC -> in-process esplayer API (libesplyrclient.so,
 * the stock aurora hosting model): aurora calls
 * ESPLAYERSRV_Open(0) at PLAT init; per session a client would
 * drive Utils_Initial -> Audio_Initial -> Audio_SetStrmInfo ->
 * Audio_Start -> Utils_AddInputData. With
 * GST_TIZEN3_MM_TZ=yes the server builds appsrc -> queue ->
 * mmaudiodec -> mmaudiosink -> ALSA compress comprC2D5; the
 * decoded output reaches the amp/SPDIF only when our audio
 * stack routes the MM input (audio_source device 11, ain
 * 0x1200) — selected automatically for WiDi/AVShare types.
 * Signatures recovered by Ghidra (ghidra_esplyr project,
 * artifacts/analysis/widi-audio-2026-12-18/). */
typedef int (*esp_open_fn)(int);
typedef int (*esp_utils_initial_fn)(unsigned char *);
typedef int (*esp_audio_initial_fn)(unsigned char *);
typedef int (*esp_setstrm_fn)(unsigned char *);
typedef int (*esp_start_fn)(unsigned char *);
typedef int (*esp_addinput_fn)(unsigned char *);
typedef int (*esp_stop_fn)(unsigned char *);
typedef void *(*esp_getctx_fn)(int);
typedef int (*gst_set_state_fn)(void *, int);
typedef void (*gobj_set_fn)(void *, const char *, ...);

static esp_open_fn g_esp_open;
static esp_utils_initial_fn g_esp_utils_initial;
static esp_audio_initial_fn g_esp_audio_initial;
static esp_setstrm_fn g_esp_set_strm;
static esp_start_fn g_esp_audio_start;
static esp_addinput_fn g_esp_add_input;
static esp_stop_fn g_esp_audio_stop;
static esp_stop_fn g_esp_audio_terminal;
static esp_getctx_fn g_esp_utils_getctxobj;
static esp_getctx_fn g_esp_audio_getctxobj;
static gst_set_state_fn g_gst_set_state;
static gobj_set_fn g_g_object_set;
static int g_esp_loaded = -1; /* -1 unknown, 0 failed, 1 ok */
static int g_esp_opened;      /* ESPLAYERSRV_Open done (once) */

/**
 * @brief Load esplayer/GStreamer symbols (once, cached).
 * @return 1 on success, 0 on failure (audio dropped by caller).
 */
static int esp_load(void)
{
    if (g_esp_loaded >= 0)
        return g_esp_loaded;
    g_esp_loaded = 0;
    set_vendor_env();
    setenv("GST_PLUGIN_SYSTEM_PATH_1_0",
           "/vendor/lib/gstreamer/gstreamer-1.0:"
           "/vendor/lib/gstreamer/gstreamer-1.0_ext", 1);
    setenv("GST_OMX_CONFIG_DIR", "/vendor", 1);
    /* Tizen MM branch in Audio_Initial (mmaudiodec path). */
    setenv("GST_TIZEN3_MM_TZ", "yes", 1);
    if (getenv("OA_AUDIO_DEBUG"))
        setenv("GST_DEBUG", getenv("OA_AUDIO_DEBUG"), 1);
    void *lib = dlopen("libesplyrclient.so", RTLD_NOW | RTLD_GLOBAL);
    void *gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *gobj = dlopen("libgobject-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!lib || !gst || !gobj) {
        fprintf(stderr, "oa-player: esplayer dlopen: %s\n", dlerror() ? dlerror() : "?");
        return 0;
    }
    void *sy;
    sy = dlsym(lib, "ESPLAYERSRV_Open");
    memcpy(&g_esp_open, &sy, sizeof g_esp_open);
    sy = dlsym(lib, "ESPLAYERSRV_Utils_Initial");
    memcpy(&g_esp_utils_initial, &sy, sizeof g_esp_utils_initial);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Initial");
    memcpy(&g_esp_audio_initial, &sy, sizeof g_esp_audio_initial);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_SetStrmInfo");
    memcpy(&g_esp_set_strm, &sy, sizeof g_esp_set_strm);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Start");
    memcpy(&g_esp_audio_start, &sy, sizeof g_esp_audio_start);
    sy = dlsym(lib, "ESPLAYERSRV_Utils_AddInputData");
    memcpy(&g_esp_add_input, &sy, sizeof g_esp_add_input);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Stop");
    memcpy(&g_esp_audio_stop, &sy, sizeof g_esp_audio_stop);
    sy = dlsym(lib, "ESPLAYERSRV_Audio_Terminal");
    memcpy(&g_esp_audio_terminal, &sy, sizeof g_esp_audio_terminal);
    sy = dlsym(lib, "_esplayersrv_utils_getctxobj");
    memcpy(&g_esp_utils_getctxobj, &sy, sizeof g_esp_utils_getctxobj);
    sy = dlsym(lib, "_esplayersrv_audio_getctxobj");
    memcpy(&g_esp_audio_getctxobj, &sy, sizeof g_esp_audio_getctxobj);
    sy = dlsym(gst, "gst_element_set_state");
    memcpy(&g_gst_set_state, &sy, sizeof g_gst_set_state);
    sy = dlsym(gobj, "g_object_set");
    memcpy(&g_g_object_set, &sy, sizeof g_g_object_set);
    if (!g_esp_open || !g_esp_utils_initial || !g_esp_audio_initial || !g_esp_set_strm ||
        !g_esp_audio_start || !g_esp_add_input || !g_esp_utils_getctxobj ||
        !g_esp_audio_getctxobj || !g_gst_set_state || !g_g_object_set) {
        fprintf(stderr, "oa-player: esplayer symbols missing\n");
        return 0;
    }
    g_esp_loaded = 1;
    return 1;
}

static void esp_put32(unsigned char *b, size_t off, uint32_t v)
{
    memcpy(b + off, &v, 4);
}

static unsigned esp_sf_index(unsigned rate)
{
    static const unsigned rates[12] = {96000, 88200, 64000, 48000, 44100, 32000,
                                       24000, 22050, 16000, 12000, 11025, 8000};
    for (unsigned i = 0; i < 12; i++)
        if (rates[i] == rate)
            return i;
    return 3; /* 48000 */
}

/**
 * @brief Enqueue one raw AAC frame for the feeder thread.
 * @param s Session.
 * @param data Frame bytes (ownership passes; freed on drop).
 * @param len Frame length.
 * @param pts Anchor-relative presentation time (ns).
 */
static void esp_ring_push(struct session *s, unsigned char *data, int len, uint64_t pts)
{
    pthread_mutex_lock(&s->ring_mu);
    if (s->ring_count >= 256) {
        static int drops;
        if (++drops <= 3)
            fprintf(stderr, "oa-player: audio ring full, dropping frame\n");
        pthread_mutex_unlock(&s->ring_mu);
        free(data);
        return;
    }
    s->ring_data[s->ring_tail] = data;
    s->ring_len[s->ring_tail] = len;
    s->ring_pts[s->ring_tail] = pts;
    s->ring_tail = (s->ring_tail + 1) & 255;
    s->ring_count++;
    pthread_cond_signal(&s->ring_cv);
    pthread_mutex_unlock(&s->ring_mu);
}

/**
 * @brief Feeder thread: pace queued frames by PTS and hand
 *        them to esplayer via Utils_AddInputData (kind 0).
 * @param v Session pointer.
 * @return Always NULL.
 */
static void *esp_feeder(void *v)
{
    struct session *s = v;
    uint64_t t0 = 0, pts0 = 0;
    int first = 1;
    /* A/V sync trim on top of the measured present offset
     * (OA_PLAYER_AUDIO_DELAY_MS overrides; negative = feed
     * audio early). */
    long delay_ms = 0;
    {
        const char *e = getenv("OA_PLAYER_AUDIO_DELAY_MS");
        if (!e || !*e)
            e = getenv("OA_STREAM_AUDIO_DELAY_MS");
        if (e && *e)
            delay_ms = strtol(e, NULL, 10);
        if (delay_ms < -1000)
            delay_ms = -1000;
        if (delay_ms > 10000)
            delay_ms = 10000;
    }
    unsigned long fed = 0, errs = 0;
    unsigned char desc[256];
    /* Wait (bounded) for the video present offset: the worker
     * publishes it at the first decoded frame, absorbing decode
     * latency into the shared timeline. On timeout (audio-only
     * or video never started) fall back to offset 0. Queued ring
     * frames (~5 s capacity) cover the wait. */
    {
        uint64_t waited = 0;
        while (!s->audio_stop && !s->v_offset_valid &&
               waited < 30000000000ULL && !g_stop) {
            usleep(50000);
            waited += 50000000ULL;
        }
        if (s->v_offset_valid)
            fprintf(stderr,
                    "oa-player: audio feeder offset=%lld ms\n",
                    (long long)(s->v_present_offset_ns / 1000000LL));
    }
    while (!s->audio_stop) {
        unsigned char *data = NULL;
        int len = 0;
        uint64_t pts = 0;
        pthread_mutex_lock(&s->ring_mu);
        while (!s->ring_count && !s->audio_stop) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 250000000L;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&s->ring_cv, &s->ring_mu, &ts);
        }
        if (s->ring_count) {
            data = s->ring_data[s->ring_head];
            len = s->ring_len[s->ring_head];
            pts = s->ring_pts[s->ring_head];
            s->ring_head = (s->ring_head + 1) & 255;
            s->ring_count--;
        }
        pthread_mutex_unlock(&s->ring_mu);
        if (!data)
            continue;
        int64_t delay_ns = (int64_t)delay_ms * 1000000LL;
        if (first) {
            pts0 = pts;
            t0 = oa_mono_ns();
            first = 0;
        }
        /* Anchor mode: ring pts is anchor-relative ns; due time
         * is anchor arrival + video present offset + pts (+ trim).
         * The offset is re-read per frame so a worker re-baseline
         * (shared-anchor shift) moves audio with it. Legacy
         * no-PTS mode: pace from first-frame arrival. */
        uint64_t target;
        if (s->sync_anchor_pts >= 0) {
            int64_t voff = s->v_offset_valid ? s->v_present_offset_ns : 0;
            target = (uint64_t)((int64_t)s->sync_anchor_mono +
                                (int64_t)pts + voff + delay_ns);
        } else
            target = (uint64_t)((int64_t)t0 + (int64_t)(pts - pts0) + delay_ns);
        while (!s->audio_stop) {
            uint64_t now = oa_mono_ns();
            if (now >= target)
                break;
            uint64_t rem = target - now;
            usleep(rem > 5000000ULL ? 5000 : (unsigned)(rem / 1000));
        }
        if (s->audio_stop) {
            free(data);
            break;
        }
        memset(desc, 0, sizeof desc);
        desc[0] = 0;           /* player idx */
        desc[2] = 0;           /* not EOS */
        esp_put32(desc, 4, 1); /* audio */
        esp_put32(desc, 9, (uint32_t)(uintptr_t)data);
        esp_put32(desc, 0xd, (uint32_t)len);
        esp_put32(desc, 0x11, (uint32_t)(pts & 0xffffffffu));
        esp_put32(desc, 0x15, (uint32_t)(pts >> 32));
        esp_put32(desc, 0x25, 0); /* kind 0: plain ES buffer (avdemux-style) */
        int rc = g_esp_add_input(desc);
        free(data);
        if (rc != 0) {
            if (++errs <= 3)
                fprintf(stderr, "oa-player: esplayer AddInputData rc=%d\n", rc);
            s->audio_dead = 1;
            break;
        }
        fed++;
        if (fed <= 2 || fed % 500 == 0)
            fprintf(stderr, "oa-player: audio fed=%lu len=%d\n", fed, len);
    }
    pthread_mutex_lock(&s->ring_mu);
    while (s->ring_count) {
        free(s->ring_data[s->ring_head]);
        s->ring_head = (s->ring_head + 1) & 255;
        s->ring_count--;
    }
    pthread_mutex_unlock(&s->ring_mu);
    return NULL;
}

/**
 * @brief Open + Utils_Initial once per session (shared by the
 *        audio and video legs; stock aurora hosting sequence).
 * @return 0 when utils are live, -1 on failure.
 */
static int esp_ensure_utils(struct session *s)
{
    if (s->esp_utils_done)
        return 0;
    if (!g_esp_opened) {
        int rc = g_esp_open(0);
        if (rc != 0)
            fprintf(stderr, "oa-player: ESPLAYERSRV_Open rc=%d (continuing)\n", rc);
        g_esp_opened = 1;
    }
    unsigned char uparam[16];
    memset(uparam, 0, sizeof uparam);
    esp_put32(uparam, 3, 0x49444957u); /* 'WIDI' session magic */
    int rc = g_esp_utils_initial(uparam);
    if (rc != 0) {
        fprintf(stderr, "oa-player: Utils_Initial rc=%d\n", rc);
        return -1;
    }
    s->esp_utils_done = 1;
    return 0;
}

/**
 * @brief Start one esplayer audio session (stock aurora
 *        hosting sequence, harness-verified on-TV).
 * @param s Session (rate/channels sniffed from ADTS or AC-3 header).
 * @return 0 when live, -1 on failure (audio_dead set).
 */
static int esp_start(struct session *s)
{
    if (s->esp_started)
        return 0;
    if (s->audio_dead)
        return -1;
    if (getenv("OA_STREAM_NO_AUDIO")) {
        s->audio_dead = 1;
        return -1;
    }
    if (s->audio_type != 0x0f && !s->audio_ac3) {
        fprintf(stderr, "oa-player: audio type 0x%02x unsupported (AAC ADTS / AC-3 only)\n",
                s->audio_type);
        s->audio_dead = 1;
        return -1;
    }
    if (!esp_load()) {
        s->audio_dead = 1;
        return -1;
    }
    if (esp_ensure_utils(s) != 0) {
        s->audio_dead = 1;
        return -1;
    }
    int rc;
    unsigned char idxbuf[16];
    memset(idxbuf, 0, sizeof idxbuf);
    rc = g_esp_audio_initial(idxbuf);
    if (rc != 0) {
        fprintf(stderr, "oa-player: Audio_Initial rc=%d\n", rc);
        s->audio_dead = 1;
        return -1;
    }
    /* appsrc is-live so the pipeline clock lets PLAYING complete
     * (harness-verified; without it the transition stalls async). */
    {
        void *actx = g_esp_audio_getctxobj(0);
        if (actx) {
            void *asrc = *(void **)((unsigned char *)actx + 0x80);
            if (asrc)
                g_g_object_set(asrc, "is-live", 1, NULL);
        }
    }
    unsigned rate = s->audio_rate ? s->audio_rate : 48000;
    unsigned chans = s->audio_channels ? s->audio_channels : 2;
    unsigned char *sinfo = calloc(1, 0xc20);
    if (!sinfo) {
        s->audio_dead = 1;
        return -1;
    }
    sinfo[0] = 0;                     /* player idx */
    sinfo[1] = 0;                     /* secureMode */
    if (s->audio_ac3) {
        /* srv caps mapper _esplayersrv_audio_findcodec @0x4e0a39dc
         * (libesplyrsrv.so MD5 3913dee984a0e4764c9541b9b39bad4a):
         * 'AC3 ' -> audio/x-ac3, 'EAC3' -> audio/x-eac3. No
         * codec_data for AC-3 (size 0 skips the caps field). */
        esp_put32(sinfo, 2, s->audio_ac3 == 2 ? 0x33434145u : 0x20334341u);
        esp_put32(sinfo, 6, rate);
        esp_put32(sinfo, 10, chans);
        esp_put32(sinfo, 0x12, 0); /* codec_data size */
    } else {
        esp_put32(sinfo, 2, 0x6134706du); /* 'mp4a' */
        esp_put32(sinfo, 6, rate);
        esp_put32(sinfo, 10, chans);
        esp_put32(sinfo, 0x12, 2); /* codec_data size */
        {
            uint16_t asc = (uint16_t)((2u << 11) | (esp_sf_index(rate) << 7) | (chans << 3));
            sinfo[0xc00] = (unsigned char)(asc >> 8);
            sinfo[0xc01] = (unsigned char)asc;
        }
    }
    esp_put32(sinfo, 0x1a, 0); /* drmType */
    rc = g_esp_set_strm(sinfo);
    free(sinfo);
    if (rc != 0) {
        fprintf(stderr, "oa-player: Audio_SetStrmInfo rc=%d\n", rc);
        s->audio_dead = 1;
        return -1;
    }
    unsigned char startp[32];
    memset(startp, 0, sizeof startp);
    rc = g_esp_audio_start(startp);
    if (rc != 0) {
        fprintf(stderr, "oa-player: Audio_Start rc=%d\n", rc);
        s->audio_dead = 1;
        return -1;
    }
    {
        void *ctx = g_esp_utils_getctxobj(0);
        if (ctx) {
            void *pipe = *(void **)((unsigned char *)ctx + 0x30);
            if (pipe) {
                int sr = g_gst_set_state(pipe, 4); /* PLAYING */
                fprintf(stderr, "oa-player: esplayer pipeline PLAYING rc=%d\n", sr);
            }
        }
    }
    s->audio_stop = 0;
    s->a_pts = 0;
    s->esp_started = 1;
    if (pthread_create(&s->esp_thread, NULL, esp_feeder, s) == 0) {
        s->esp_thread_on = 1;
    } else {
        s->audio_dead = 1;
        return -1;
    }
    fprintf(stderr, "oa-player: esplayer audio started rate=%u ch=%u\n", rate, chans);
    return 0;
}

/**
 * @brief Stop feeder, send EOS, stop/terminal esplayer session.
 * @param s Session (no-op when no session was started).
 */
static void audio_stop_all(struct session *s)
{
    if (!s->esp_started && !s->esp_thread_on) {
        s->a_len = 0;
        return;
    }
    s->audio_stop = 1;
    pthread_cond_broadcast(&s->ring_cv);
    if (s->esp_thread_on) {
        /* Bounded join: a feeder blocked in a wedged srv
         * AddInputData call must not hang teardown (the caller
         * escalates to SIGKILL, skipping fb0_restore). */
        struct timespec dl;
        clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_sec += 3;
        if (pthread_timedjoin_np(s->esp_thread, NULL, &dl) != 0) {
            fprintf(stderr, "oa-player: audio feeder join timeout, detaching\n");
            pthread_detach(s->esp_thread);
        }
        s->esp_thread_on = 0;
    }
    if (s->esp_started) {
        unsigned char desc[64];
        unsigned char b[16];
        memset(desc, 0, sizeof desc);
        desc[0] = 0;
        desc[2] = 1; /* EOS */
        esp_put32(desc, 4, 1);
        esp_put32(desc, 0x25, 1);
        if (g_esp_add_input)
            (void)g_esp_add_input(desc);
        memset(b, 0, sizeof b);
        if (g_esp_audio_stop)
            (void)g_esp_audio_stop(b);
        if (g_esp_audio_terminal)
            (void)g_esp_audio_terminal(b);
        s->esp_started = 0;
    }
    s->a_len = 0;
}

static int64_t pts_diff90(uint64_t a, uint64_t b);


/* ---- video AU queue + appsrc feeder + pipeline lifecycle ----------
 * GstBuffer field offsets in this gst build (1.4): pts +0x28 (the
 * present probe reads the same offset), dts +0x30. There is no
 * gst_buffer_set_pts export; writing the fields directly is the
 * same contract the probe side already relies on. */
#define PL_PTS_OFF 0x28
#define PL_DTS_OFF 0x30

static int (*p_pl_set_state)(void *, int);

/* GLib main-context iteration: both our gstomx pipeline and
 * the esplayer srv audio pipeline complete async state changes
 * (PLAYING rc=ASYNC) only when the default context is iterated
 * (introplay main loop did this inline). Without it the srv
 * audio pipeline stays in preroll: AddInputData keeps accepting
 * frames but nothing is ever played (audio silent, on-TV
 * 2026-12-20). Iterated from the demux thread in feed_ts (and
 * the teardown drain), never from a dedicated thread: a second
 * iterating thread deadlocked gst teardown on stop. */
static void *pl_ctx;
static int (*p_ctx_iter)(void *, int);

static void pl_iter_ctx(void)
{
    if (pl_ctx && p_ctx_iter) {
        for (int i = 0; i < 10; i++)
            p_ctx_iter(pl_ctx, 0);
    }
}

/**
 * @brief Video payload sink: accumulate current PES ES bytes.
 *        Whole access units are enqueued at PES end
 *        (video_pes_flush); the demux thread never blocks here.
 * @param s Session.
 * @param p Appended ES bytes.
 * @param n Byte count.
 */
static void ts_emit(struct session *s, const unsigned char *p, size_t n)
{
    if (!n)
        return;
    if (s->v_pes_len + n > (1u << 20)) {
        if (!s->v_pes_overflow)
            fprintf(stderr, "oa-player: video PES overflow, dropping\n");
        s->v_pes_overflow = 1;
        s->v_pes_len = 0;
        return;
    }
    if (s->v_pes_len + n > s->v_pes_cap) {
        size_t ncap = s->v_pes_cap ? s->v_pes_cap * 2 : 65536;
        while (ncap < s->v_pes_len + n)
            ncap *= 2;
        unsigned char *nb = realloc(s->v_pes, ncap);
        if (!nb) {
            s->v_pes_overflow = 1;
            s->v_pes_len = 0;
            return;
        }
        s->v_pes = nb;
        s->v_pes_cap = ncap;
    }
    memcpy(s->v_pes + s->v_pes_len, p, n);
    s->v_pes_len += n;
}

/**
 * @brief Enqueue one complete access unit for the appsrc feeder.
 * @param s Session.
 * @param pts_rel_ns Anchor-relative PTS (ns), -1 if none.
 * @return 0 enqueued, -1 dropped (queue full / OOM).
 */
static int vau_enqueue(struct session *s, int64_t pts_rel_ns)
{
    unsigned char *copy = malloc(s->v_pes_len ? s->v_pes_len : 1);
    if (!copy)
        return -1;
    memcpy(copy, s->v_pes, s->v_pes_len);
    pthread_mutex_lock(&s->vau_mu);
    if (s->vau_count >= VAU_N) {
        s->vau_drops++;
        if (s->vau_drops <= 3)
            fprintf(stderr,
                    "oa-player: video AU queue full, dropping (n=%lu)\n",
                    s->vau_drops);
        pthread_mutex_unlock(&s->vau_mu);
        free(copy);
        return -1;
    }
    s->vau_data[s->vau_tail] = copy;
    s->vau_len[s->vau_tail] = s->v_pes_len;
    s->vau_pts[s->vau_tail] = pts_rel_ns;
    s->vau_tail = (s->vau_tail + 1) % VAU_N;
    s->vau_count++;
    pthread_cond_signal(&s->vau_cv);
    pthread_mutex_unlock(&s->vau_mu);
    return 0;
}

/**
 * @brief Feeder thread: pace queued access units to the shared
 *        anchor and push them (with PTS) into appsrc. Pacing is
 *        skipped while stopping so an EOF drain pushes the
 *        remaining queue immediately.
 * @param v Session pointer.
 * @return Always NULL.
 */
/**
 * @brief Pace one access unit to the shared anchor (150 ms
 *        lead so decode latency lands frames near due time).
 *        No-op while stopping (EOF drain pushes immediately).
 * @param s Session.
 * @param pts_rel Anchor-relative PTS (ns), -1 = none.
 */
static void vau_pace(struct session *s, int64_t pts_rel)
{
    int64_t voff, due;

    if (s->vau_stop || g_stop || pts_rel < 0 || s->sync_anchor_pts < 0)
        return;
    voff = s->v_offset_valid ? s->v_present_offset_ns : 0;
    due = (int64_t)s->sync_anchor_mono + voff + pts_rel - 150000000LL;
    while (!s->vau_stop && !g_stop) {
        uint64_t now = oa_mono_ns();
        uint64_t rem;
        if ((int64_t)now >= due)
            break;
        rem = (uint64_t)(due - (int64_t)now);
        usleep(rem > 5000000ULL ? 5000 : (unsigned)(rem / 1000));
    }
}

/**
 * @brief Wrap one access unit into a GstBuffer and push it to
 *        appsrc with anchor-relative PTS/DTS. Ownership of
 *        data transfers to gst (freed via the wrap notify;
 *        gst_buffer_new_allocate segfaults in this process,
 *        fault 0x5f2e on-TV 2026-12-20, so the feeder must
 *        not allocate gst memory itself).
 * @param s Session.
 * @param data AU bytes (ownership transfers on wrap).
 * @param len AU length.
 * @param pts_rel Anchor-relative PTS (ns).
 * @param fedp/feeder counters (updated in place).
 * @return 1 if gst took ownership, 0 if caller still owns data.
 */
static int vau_push(struct session *s, unsigned char *data, size_t len,
                    int64_t pts_rel, unsigned long *fedp,
                    unsigned long *errsp)
{
    void (*notify_fn)(void *) = pl_free_data;
    void *notify_ptr;
    GstBuffer *b;
    unsigned flow;

    if (!s->pl_src || !p_buf_wrap || !p_app_push)
        return 0;
    memcpy(&notify_ptr, &notify_fn, sizeof notify_ptr);
    if (*fedp < 3)
        fprintf(stderr, "oa-player: feeder wrap len=%zu\n", len);
    b = p_buf_wrap(0, data, len, 0, len, data, notify_ptr);
    if (*fedp < 3)
        fprintf(stderr, "oa-player: feeder wrapped b=%p\n", (void *)b);
    if (!b) {
        if (++*errsp <= 3)
            fprintf(stderr, "oa-player: appsrc buffer wrap failed\n");
        return 1; /* gst freed the data via notify */
    }
    /* Anchor-relative PTS/DTS: h264parse + omx carry these to
     * the decoded buffers the probe reads. */
    *(uint64_t *)((char *)b + PL_PTS_OFF) = (uint64_t)pts_rel;
    *(uint64_t *)((char *)b + PL_DTS_OFF) = (uint64_t)pts_rel;
    flow = p_app_push(s->pl_src, b);
    (*fedp)++;
    if ((*fedp % 500) == 0)
        fprintf(stderr, "oa-player: feeder pushed=%lu t=%llu\n", *fedp,
                (unsigned long long)(oa_mono_ns() / 1000000ULL));
    if (*fedp <= 3)
        fprintf(stderr, "oa-player: feeder pushed flow=%u\n", flow);
    if (flow != 0 && ++*errsp <= 3)
        fprintf(stderr, "oa-player: appsrc push flow=%u (fed=%lu)\n",
                flow, *fedp);
    return 1;
}

static void *vau_feeder(void *v)
{
    struct session *s = v;
    unsigned long errs = 0, fed = 0;

    for (;;) {
        unsigned char *data = NULL;
        size_t len = 0;
        int64_t pts_rel = -1;
        pthread_mutex_lock(&s->vau_mu);
        while (s->vau_count == 0 && !s->vau_stop && !g_stop)
            pthread_cond_wait(&s->vau_cv, &s->vau_mu);
        if (s->vau_count == 0) {
            pthread_mutex_unlock(&s->vau_mu);
            break; /* stop requested and drained */
        }
        data = s->vau_data[s->vau_head];
        len = s->vau_len[s->vau_head];
        pts_rel = s->vau_pts[s->vau_head];
        s->vau_head = (s->vau_head + 1) % VAU_N;
        s->vau_count--;
        pthread_mutex_unlock(&s->vau_mu);
        if (!data)
            continue;
        if (fed < 3)
            fprintf(stderr, "oa-player: feeder dequeued len=%zu ptsrel=%lld\n",
                    len, (long long)pts_rel);
        vau_pace(s, pts_rel);
        if (vau_push(s, data, len, pts_rel, &fed, &errs))
            data = NULL; /* gst owns it now */
        free(data);
    }
    return NULL;
}

/* Does this Annex-B access unit carry an IDR NAL (type 5)? */
static int au_has_idr(const unsigned char *p, size_t n)
{
    for (size_t i = 0; i + 3 < n; i++) {
        size_t sc = 0;
        if (p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1)
            sc = 3;
        else if (i + 4 <= n && p[i] == 0 && p[i + 1] == 0 &&
                 p[i + 2] == 0 && p[i + 3] == 1)
            sc = 4;
        if (sc && i + sc < n && (p[i + sc] & 0x1f) == 5)
            return 1;
    }
    return 0;
}

/**
 * @brief End the current video PES: enqueue the buffered access
 *        unit with its anchor-relative PTS for the feeder.
 * @param s Session.
 * @return 0 always (drops are counted in vau_enqueue).
 */
static int video_pes_flush(struct session *s)
{
    if (!s->v_pes_len || s->v_pes_overflow) {
        s->v_pes_len = 0;
        s->v_pes_overflow = 0;
        return 0;
    }
    int64_t rel_ns;
    if (s->v_pes_pts_valid && s->sync_anchor_pts >= 0) {
        int64_t rel90 = pts_diff90(s->v_pes_pts90,
                                   (uint64_t)s->sync_anchor_pts);
        rel_ns = rel90 * 1000000000LL / 90000;
    } else {
        rel_ns = (int64_t)(s->v_fed * 1000000000ULL / 30ULL);
    }
    s->v_fed++;
    /* Resume seek: drop AUs before the start offset until the
     * first IDR at/after it (mid-GOP entry would artifact until
     * the next keyframe anyway; the decoder resyncs cleanly
     * from an IDR with SPS/PPS in the same AU). */
    if (!s->seek_done) {
        if (rel_ns < s->start_ms * 1000000LL ||
            !au_has_idr(s->v_pes, s->v_pes_len)) {
            s->v_pes_len = 0;
            return 0;
        }
        s->seek_done = 1;
        /* Rebase PTS at the seek IDR from here on (feeder,
         * omx buffers, worker, audio ring all carry
         * seek-relative PTS; the anchor stays session-start
         * and the worker's present-offset absorbs the drop
         * phase wall time for the audio leg). */
        s->seek_base_ns = rel_ns > 0 ? rel_ns : 0;
    }
    (void)vau_enqueue(s, rel_ns - s->seek_base_ns);
    s->v_pes_len = 0;
    return 0;
}

/**
 * @brief Bring up the in-process decode/present pipeline:
 *        DRM/fb0 setup (mirrors the proven helper bring-up),
 *        gst appsrc -> h264parse -> omx_nvt_video_dec ->
 *        fakesink with the present probe on the decoder pad,
 *        paced present worker, and the AU feeder thread.
 * @param s Session.
 * @param argc/argv Program arguments (handed to gst_init).
 * @return 0 when live, -1 on failure (audio-only remains possible).
 */
/**
 * @brief Set up fb0 scanout (default present path): activate
 *        fb0, resolve cache-invalidate, allocate ring staging.
 *        OA_PLAYER_NOFB0=1 or fb0_init failure falls back to
 *        the FR2IP desc-scan path (garbles under takeover;
 *        see fb0_submit in the present block).
 */
static void player_fb0_setup(void)
{
    void *ex;
    void *sym;
    int i;

    if (getenv("OA_PLAYER_NOFB0") || fb0_init() != 0)
        return;
    g_fb0mode = 1;
    ex = dlopen("/vendor/lib/libNDAL_EX.so", RTLD_LAZY | RTLD_GLOBAL);
    if (ex) {
        sym = dlsym(ex, "NDALex_GPU_Cache_Invalidate");
        if (sym)
            memcpy(&g_cache_inval, &sym, sizeof sym);
    }
    if (!g_cache_inval)
        fprintf(stderr, "oa-player: cache invalidate unavailable\n");
    for (i = 0; i < RING_N; i++) {
        g_ring[i].ybuf = malloc(2048u * 1080u);
        g_ring[i].cbuf = malloc(2048u * 540u);
        if (!g_ring[i].ybuf || !g_ring[i].cbuf) {
            fprintf(stderr, "oa-player: fb0 staging alloc failed\n");
            g_fb0mode = 0;
            break;
        }
    }
}

/** @brief Resolve the GLib default main context for pl_iter_ctx. */
static void player_ctx_resolve(void)
{
    void *glib = dlopen("libglib-2.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    void *sym = glib ? dlsym(glib, "g_main_context_iteration") : NULL;

    if (!sym)
        sym = dlsym(RTLD_DEFAULT, "g_main_context_iteration");
    if (sym)
        memcpy(&p_ctx_iter, &sym, sizeof p_ctx_iter);
    sym = glib ? dlsym(glib, "g_main_context_default") : NULL;
    if (!sym)
        sym = dlsym(RTLD_DEFAULT, "g_main_context_default");
    if (sym) {
        void *(*p_def)(void);
        memcpy(&p_def, &sym, sizeof p_def);
        pl_ctx = p_def();
    }
    if (!pl_ctx || !p_ctx_iter)
        fprintf(stderr, "oa-player: main-context unavailable\n");
}

static int player_init(struct session *s, int argc, char **argv)
{
    void (*p_gst_init)(int *, char ***);
    void *(*p_parse_launch)(const char *, void **);
    void *(*p_get_child)(void *, const char *);
    void *(*p_get_pad)(void *, const char *);
    unsigned long (*p_add_probe)(void *, int, void *, void *, void *);
    unsigned long (*p_buf_type)(void);
    void *sy;
    void *libapp;

    g_pl_session = s;
    g_nomsync = getenv("OA_PLAYER_NOMSYNC") != NULL;
    pthread_mutex_init(&s->vau_mu, NULL);
    pthread_cond_init(&s->vau_cv, NULL);
    set_vendor_env();
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_sigaction = on_segv;
        sa.sa_flags = SA_SIGINFO;
        sigaction(SIGSEGV, &sa, NULL);
    }
    g_drmfd = open("/dev/dri/card0", O_RDWR);
    if (g_drmfd < 0) {
        fprintf(stderr, "oa-player: open /dev/dri/card0: %s\n",
                strerror(errno));
        return -1;
    }
    discover_crtc();
    if (getenv("OA_PLAYER_CREATEFB"))
        g_video_fb = create_video_fb();
    player_fb0_setup();
    fprintf(stderr, "oa-player: crtc=%u fb0mode=%d\n", g_crtc_id, g_fb0mode);

    g_gst = dlopen("libgstreamer-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!g_gst) {
        fprintf(stderr, "oa-player: dlopen gstreamer: %s\n",
                dlerror() ? dlerror() : "?");
        return -1;
    }
    libapp = dlopen("libgstapp-1.0.so.0", RTLD_NOW | RTLD_GLOBAL);
    if (!libapp) {
        fprintf(stderr, "oa-player: dlopen gstapp: %s\n",
                dlerror() ? dlerror() : "?");
        return -1;
    }
    *(void **)&p_gst_init = dlsym(g_gst, "gst_init");
    *(void **)&p_parse_launch = dlsym(g_gst, "gst_parse_launch");
    *(void **)&p_pl_set_state = dlsym(g_gst, "gst_element_set_state");
    *(void **)&p_get_child = dlsym(g_gst, "gst_bin_get_by_name");
    *(void **)&p_get_pad = dlsym(g_gst, "gst_element_get_static_pad");
    *(void **)&p_add_probe = dlsym(g_gst, "gst_pad_add_probe");
    *(void **)&p_buf_type = dlsym(g_gst, "gst_buffer_get_type");
    *(void **)&p_extract = dlsym(g_gst, "gst_buffer_extract");
    *(void **)&p_mini_unref = dlsym(g_gst, "gst_mini_object_unref");
    *(void **)&p_ref = dlsym(g_gst, "gst_mini_object_ref");
    *(void **)&p_buf_wrap = dlsym(g_gst, "gst_buffer_new_wrapped_full");
    *(void **)&p_caps_string = dlsym(g_gst, "gst_caps_from_string");
    *(void **)&p_app_push = dlsym(libapp, "gst_app_src_push_buffer");
    *(void **)&p_app_eos = dlsym(libapp, "gst_app_src_end_of_stream");
    *(void **)&p_app_set_caps = dlsym(libapp, "gst_app_src_set_caps");
    sy = dlsym(g_gst, "gst_buffer_map");
    if (sy)
        memcpy(&g_buf_map, &sy, sizeof sy);
    sy = dlsym(g_gst, "gst_buffer_unmap");
    if (sy)
        memcpy(&g_buf_unmap, &sy, sizeof sy);
    if (!p_gst_init || !p_parse_launch || !p_pl_set_state || !p_get_child ||
        !p_get_pad || !p_add_probe || !p_buf_type || !p_extract ||
        !p_mini_unref || !p_buf_wrap || !p_caps_string || !p_app_push ||
        !p_app_eos || !p_app_set_caps || !g_buf_map || !g_buf_unmap) {
        fprintf(stderr, "oa-player: dlsym missing\n");
        return -1;
    }
    if (pthread_create(&g_worker, NULL, submit_worker, NULL) == 0) {
        struct sched_param sp;
        sp.sched_priority = 20;
        if (pthread_setschedparam(g_worker, SCHED_FIFO, &sp) != 0)
            fprintf(stderr, "oa-player: worker sched_fifo failed\n");
        g_worker_on = 1;
    } else
        fprintf(stderr, "oa-player: submit worker create failed\n");
    g_buf_gtype = p_buf_type();
    p_gst_init(&argc, &argv);

    void *gerr = NULL;
    void *pipe = p_parse_launch(
        "appsrc name=src max-bytes=16777216 ! h264parse ! "
        "omx_nvt_video_dec name=dec ! fakesink sync=false",
        &gerr);
    if (!pipe) {
        fprintf(stderr, "oa-player: parse_launch failed\n");
        return -1;
    }
    void *src = p_get_child(pipe, "src");
    void *dec = p_get_child(pipe, "dec");
    void *pad = dec ? p_get_pad(dec, "src") : NULL;
    void *cbv;
    {
        int (*cb)(void *, void *, void *) = padprobe_cb;
        memcpy(&cbv, &cb, sizeof cbv);
    }
    if (!src || !pad || !p_add_probe(pad, 0x10 /* BUFFER */, cbv, NULL, NULL)) {
        fprintf(stderr, "oa-player: pad probe setup failed\n");
        return -1;
    }
    /* No caps on appsrc: setting stream caps here crashed the
     * vendor omx streaming thread at the stream-start event
     * (fault 0x5f2e, on-TV 2026-12-20). h264parse generates the
     * caps from the AU stream, like the proven filesrc pipeline. */
    (void)p_caps_string;
    (void)p_app_set_caps;
    if (p_pl_set_state(pipe, 4) == 0) /* PLAYING (GstState 4) */
        fprintf(stderr, "oa-player: set PLAYING failed\n");
    s->pl_pipe = pipe;
    s->pl_src = src;
    s->pl_dec = dec;
    s->pl_on = 1;
    if (pthread_create(&s->vau_thread, NULL, vau_feeder, s) == 0)
        s->vau_thread_on = 1;
    else
        fprintf(stderr, "oa-player: AU feeder create failed\n");
    player_ctx_resolve();
    fprintf(stderr, "oa-player: pipeline live\n");
    return 0;
}

/**
 * @brief Stop feeder + audio, EOS appsrc, drain decoded frames,
 *        stop the present worker, NULL the pipeline and restore
 *        fb0 (mirrors the proven helper teardown).
 * @param s Session.
 */
/**
 * @brief Stop the AU feeder (bounded joins; detach rather
 *        than hang teardown — the caller escalates to SIGKILL
 *        after 8 s, which would skip fb0_restore) and free
 *        any undelivered access units.
 * @param s Session.
 */
static void vau_stop_join(struct session *s)
{
    struct timespec dl;

    if (!s->vau_thread_on)
        return;
    pthread_mutex_lock(&s->vau_mu);
    s->vau_stop = 1;
    pthread_cond_broadcast(&s->vau_cv);
    pthread_mutex_unlock(&s->vau_mu);
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 3;
    if (pthread_timedjoin_np(s->vau_thread, NULL, &dl) != 0) {
        /* Feeder blocked in push against a wedged pipeline:
         * NULL the pipeline to unblock it, then join again. */
        if (s->pl_pipe && p_pl_set_state)
            p_pl_set_state(s->pl_pipe, 1); /* NULL state */
        clock_gettime(CLOCK_REALTIME, &dl);
        dl.tv_sec += 2;
        if (pthread_timedjoin_np(s->vau_thread, NULL, &dl) != 0) {
            fprintf(stderr, "oa-player: feeder join timeout, detaching\n");
            pthread_detach(s->vau_thread);
        }
    }
    s->vau_thread_on = 0;
    pthread_mutex_lock(&s->vau_mu);
    while (s->vau_count) {
        free(s->vau_data[s->vau_head]);
        s->vau_head = (s->vau_head + 1) % VAU_N;
        s->vau_count--;
    }
    pthread_mutex_unlock(&s->vau_mu);
}

static void player_teardown(struct session *s)
{
    (void)video_pes_flush(s);
    audio_stop_all(s);
    vau_stop_join(s);
    if (s->pl_on && p_app_eos && s->pl_src)
        (void)p_app_eos(s->pl_src);
    /* EOF drain: let the decoder/worker present what remains
     * until frames stall (bounded). Skipped on signal stop. */
    if (!g_stop && s->pl_on) {
        unsigned long long last = g_frames;
        int idle = 0;
        for (int i = 0; i < 80 && idle < 15; i++) {
            usleep(100000);
            pl_iter_ctx();
            if (g_frames != last) {
                last = g_frames;
                idle = 0;
            } else {
                idle++;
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
    if (s->pl_on && p_pl_set_state)
        p_pl_set_state(s->pl_pipe, 1); /* NULL */
    if (s->last_pts_ns > 0)
        pl_write_pos(s); /* final resume position for the UI store */
    if (g_fb0mode)
        fb0_restore();
    fprintf(stderr, "oa-player: done frames=%llu calls=%lu submit=%lu\n",
            g_frames, g_calls, g_submit);
    fprintf(stderr,
            "oa-player: counters drop=%lu w0fail=%lu nodesc=%lu "
            "rc51fail=%lu rcB7fail=%lu b7retry=%lu latedrop=%lu "
            "vaudrop=%lu vaufed=%lu\n",
            g_pace, g_w0f, g_nodesc, g_rc1f, g_rc2f, g_b7retry,
            g_late_drops, s->vau_drops, s->v_fed);
    s->pl_on = 0;
}

/**
 * @brief Demux-thread AC-3/E-AC-3 sink: sniff the first syncframe
 *        (bsid >= 16 means E-AC-3), then hand TS-payload chunks to
 *        the feeder as-is (the srv framed parser reassembles, like
 *        avdemux feeds mmaudiodec); PTS is assigned per PES and
 *        fragments of a PES share it. One AC-3 frame is 1536 samples.
 * @param s Session.
 * @param p Appended ES bytes.
 * @param n Byte count.
 */
static void audio_emit_ac3(struct session *s, const unsigned char *p, size_t n)
{
    static const unsigned rates[3] = {48000, 44100, 32000};
    static const unsigned chans_by_acmod[8] = {2, 1, 2, 3, 3, 4, 5, 5};
    unsigned char *raw;
    uint64_t frame_pts_ns;
    unsigned rate;

    if (s->audio_dead || !n)
        return;
    if (!s->audio_ac3) {
        size_t i;

        for (i = 0; i + 6 <= n; i++) {
            unsigned fscod, acmod;

            if (p[i] != 0x0b || p[i + 1] != 0x77)
                continue;
            fscod = p[i + 2] >> 6;
            acmod = (p[i + 4] >> 5) & 7;
            s->audio_ac3 = (p[i + 3] >> 3) >= 16 ? 2 : 1;
            if (fscod < 3)
                s->audio_rate = rates[fscod];
            s->audio_channels = chans_by_acmod[acmod] + ((p[i + 4] >> 2) & 1); /* LFE */
            break;
        }
        if (!s->audio_ac3)
            return; /* syncframe not in this chunk yet; drop it */
        fprintf(stderr, "oa-player: audio %s sniffed rate=%u ch=%u\n",
                s->audio_ac3 == 2 ? "E-AC-3" : "AC-3", s->audio_rate, s->audio_channels);
        if (esp_start(s) < 0)
            return;
    }
    raw = malloc(n);
    if (!raw) {
        s->audio_dead = 1;
        return;
    }
    memcpy(raw, p, n);
    rate = s->audio_rate ? s->audio_rate : 48000;
    if (!s->a_frame_pts_valid) {
        if (s->a_pes_pts_valid && s->sync_anchor_pts >= 0) {
            int64_t rel = pts_diff90(s->a_pes_pts, (uint64_t)s->sync_anchor_pts);

            frame_pts_ns = (uint64_t)((rel * 1000000000LL) / 90000);
            s->a_frame_pts = s->a_pes_pts + 1536ULL * 90000ULL / rate;
        } else {
            frame_pts_ns = s->a_pts;
            s->a_pts += 1536ULL * 1000000000ULL / rate;
        }
        s->a_cur_pts_ns = frame_pts_ns;
        s->a_frame_pts_valid = 1;
    } else {
        frame_pts_ns = s->a_cur_pts_ns;
    }
    /* Resume seek (audio side): drop until the video seek IDR
     * lands, mirroring audio_emit. */
    if (s->start_ms > 0 && !s->seek_done)
        free(raw);
    else
        esp_ring_push(s, raw, (int)n, (uint64_t)((int64_t)frame_pts_ns - s->seek_base_ns));
}

/**
 * @brief Demux-thread audio sink: reassemble ADTS frames from
 *        TS-payload chunks, strip headers (raw access units,
 *        like avdemux feeds mmaudiodec), enqueue for feeder.
 * @param s Session.
 * @param p Appended ES bytes.
 * @param n Byte count.
 */
static void audio_emit(struct session *s, const unsigned char *p, size_t n)
{
    if (s->audio_dead || !n)
        return;
    if (s->audio_type == 0x06 || s->audio_type == 0x81 || s->audio_type == 0x87) {
        audio_emit_ac3(s, p, n);
        return;
    }
    if (s->a_len + n > s->a_cap) {
        size_t ncap = s->a_cap ? s->a_cap * 2 : 8192;
        while (ncap < s->a_len + n)
            ncap *= 2;
        if (ncap > (1u << 18)) {
            fprintf(stderr, "oa-player: audio reassembly overflow\n");
            s->audio_dead = 1;
            return;
        }
        unsigned char *nb = realloc(s->a_buf, ncap);
        if (!nb) {
            s->audio_dead = 1;
            return;
        }
        s->a_buf = nb;
        s->a_cap = ncap;
    }
    memcpy(s->a_buf + s->a_len, p, n);
    s->a_len += n;
    for (;;) {
        /* Resync to ADTS sync word. */
        size_t off = 0;
        while (off + 7 <= s->a_len &&
               !(s->a_buf[off] == 0xff && (s->a_buf[off + 1] & 0xf0) == 0xf0))
            off++;
        if (off) {
            memmove(s->a_buf, s->a_buf + off, s->a_len - off);
            s->a_len -= off;
        }
        if (s->a_len < 7)
            return;
        int framelen = ((s->a_buf[3] & 3) << 11) | (s->a_buf[4] << 3) | ((s->a_buf[5] >> 5) & 7);
        int hdr = (s->a_buf[1] & 1) ? 7 : 9; /* protection_absent */
        if (framelen < hdr || framelen > (1 << 17)) {
            memmove(s->a_buf, s->a_buf + 1, s->a_len - 1);
            s->a_len--;
            continue;
        }
        if (s->a_len < (size_t)framelen)
            return; /* incomplete frame: wait for more TS */
        if (!s->audio_rate) {
            static const unsigned rates[16] = {96000, 88200, 64000, 48000, 44100, 32000,
                                               24000, 22050, 16000, 12000, 11025, 8000,
                                               7350,  0,     0,     0};
            unsigned sf = (s->a_buf[2] >> 2) & 0xf;
            unsigned ch = ((unsigned)(s->a_buf[2] & 1) << 2) | (s->a_buf[3] >> 6);
            if (sf < 13)
                s->audio_rate = rates[sf];
            if (ch >= 1 && ch <= 2)
                s->audio_channels = ch;
        }
        if (esp_start(s) < 0) {
            s->a_len = 0;
            return;
        }
        unsigned char *raw = malloc((size_t)(framelen - hdr));
        if (!raw) {
            s->audio_dead = 1;
            s->a_len = 0;
            return;
        }
        memcpy(raw, s->a_buf + hdr, (size_t)(framelen - hdr));
        unsigned rate = s->audio_rate ? s->audio_rate : 48000;
        uint64_t frame_pts_ns;
        if (s->a_pes_pts_valid && s->sync_anchor_pts >= 0) {
            uint64_t f90 = s->a_frame_pts_valid ? s->a_frame_pts : s->a_pes_pts;
            int64_t rel = pts_diff90(f90, (uint64_t)s->sync_anchor_pts);
            frame_pts_ns = (uint64_t)((rel * 1000000000LL) / 90000);
            s->a_frame_pts = f90 + 1024ULL * 90000ULL / rate;
            s->a_frame_pts_valid = 1;
        } else {
            frame_pts_ns = s->a_pts;
            s->a_pts += 1024ULL * 1000000000ULL / rate;
        }
        /* Resume seek (audio side): drop everything until the
         * video seek IDR lands (seek_done, same demux thread),
         * then push rebased PTS so A/V start together at the
         * IDR point. */
        if (s->start_ms > 0 && !s->seek_done)
            free(raw);
        else
            esp_ring_push(s, raw, framelen - hdr,
                          (uint64_t)((int64_t)frame_pts_ns -
                                     s->seek_base_ns));
        memmove(s->a_buf, s->a_buf + framelen, s->a_len - (size_t)framelen);
        s->a_len -= (size_t)framelen;
    }
}

/* ---- A/V sync (TS PTS, one anchor) ------------------------------------
 * First PES PTS of either stream anchors (pts90 <-> monotonic
 * arrival). Audio frames carry anchor-relative PTS to the
 * feeder; video FIFO writes pace to the same anchor. Residual
 * decode-latency offset is trimmed via OA_STREAM_AUDIO_DELAY_MS. */
/**
 * @brief Decode a PES PTS field (33-bit, 90 kHz).
 * @param pay PES header bytes (PTS at offset 9).
 * @return PTS in 90 kHz units.
 */
static uint64_t pes_parse_pts(const unsigned char *pay)
{
    return ((uint64_t)((pay[9] >> 1) & 7) << 30) | ((uint64_t)pay[10] << 22) |
           ((uint64_t)((pay[11] >> 1) & 0x7f) << 15) | ((uint64_t)pay[12] << 7) |
           (uint64_t)((pay[13] >> 1) & 0x7f);
}

static int64_t pts_diff90(uint64_t a, uint64_t b)
{
    int64_t d = (int64_t)((a - b) & 0x1ffffffffULL);
    if (d >= (1LL << 32))
        d -= (1LL << 33);
    return d;
}

/**
 * @brief Set the sync anchor from the first PTS seen.
 * @param s Session.
 * @param pts90 First PES PTS (90 kHz).
 */
static void sync_anchor_set(struct session *s, uint64_t pts90)
{
    if (s->sync_anchor_pts < 0) {
        s->sync_anchor_pts = (int64_t)pts90;
        s->sync_anchor_mono = oa_mono_ns();
    }
}

static void ts_packet(struct session *s, const unsigned char *p)
{
    if (p[0] != 0x47)
        return;
    int pusi = (p[1] & 0x40) != 0;
    int pid = ((p[1] & 0x1f) << 8) | p[2];
    int afc = (p[3] >> 4) & 3;
    if (!afc)
        return;
    size_t off = 4;
    if (afc & 2) {
        off += 1u + p[4];
        if (off > 188)
            return;
    }
    if (!(afc & 1))
        return;
    const unsigned char *pay = p + off;
    size_t paylen = 188 - off;

    if (pid == 0 && pusi) {
        if (paylen < 9)
            return;
        size_t sec_off = 1u + pay[0];
        if (sec_off + 12 > paylen)
            return;
        const unsigned char *sec = pay + sec_off;
        if (sec[0] != 0)
            return;
        unsigned seclen = ((sec[1] & 0x0f) << 8) | sec[2];
        size_t base = 8, end = 3u + seclen - 4;
        if (end > paylen)
            end = paylen;
        for (size_t i = base; i + 4 <= end; i += 4) {
            unsigned prog = ((unsigned)sec[i] << 8) | sec[i + 1];
            if (prog == 0)
                continue;
            s->pmt_pid = ((sec[i + 2] & 0x1f) << 8) | sec[i + 3];
        }
        return;
    }
    if (pid == s->pmt_pid && pusi && s->pmt_pid >= 0) {
        if (paylen < 12)
            return;
        size_t sec_off = 1u + pay[0];
        if (sec_off + 12 > paylen)
            return;
        const unsigned char *sec = pay + sec_off;
        if (sec[0] != 2)
            return;
        unsigned seclen = ((sec[1] & 0x0f) << 8) | sec[2];
        unsigned pilen = ((sec[10] & 0x0f) << 8) | sec[11];
        size_t i = 12u + pilen, end = 3u + seclen - 4;
        if (end > paylen)
            end = paylen;
        while (i + 5 <= end) {
            unsigned st = sec[i];
            int epid = ((sec[i + 1] & 0x1f) << 8) | sec[i + 2];
            unsigned eslen = ((sec[i + 3] & 0x0f) << 8) | sec[i + 4];
            if (st == 0x1b || st == 0x24) {
                if (epid != s->video_pid)
                    fprintf(stderr,
                            "oa-player: video pid=%d type=0x%02x\n",
                            epid, st);
                s->video_pid = epid;
                s->video_type = (int)st;
            } else if ((st == 0x0f || st == 0x11 || st == 0x03 || st == 0x04 || st == 0x06 ||
                        st == 0x81 || st == 0x87) &&
                       s->audio_pid < 0) {
                /* AAC (ADTS 0x0f / LATM 0x11), MPEG audio, or
                 * AC-3 (0x06 DVB / 0x81 ATSC) / E-AC-3 (0x87) */
                s->audio_pid = epid;
                s->audio_type = (int)st;
                fprintf(stderr, "oa-player: audio pid=%d type=0x%02x\n",
                        epid, st);
            }
            i += 5u + eslen;
        }
        return;
    }
    if (pid == s->audio_pid && s->audio_pid >= 0) {
        /* Audio PES: same header handling as video, separate
         * state, ES bytes to the decode child (parser resyncs). */
        if (pusi) {
            if (paylen < 9 || pay[0] != 0 || pay[1] != 0 || pay[2] != 1)
                return;
            if ((pay[7] & 0x80) && paylen >= 14) {
                s->a_pes_pts = pes_parse_pts(pay);
                s->a_pes_pts_valid = 1;
                s->a_frame_pts_valid = 0;
                sync_anchor_set(s, s->a_pes_pts);
            }
            unsigned peslen = ((unsigned)pay[4] << 8) | pay[5];
            unsigned hdrlen = pay[8];
            size_t skip = 9u + hdrlen;
            s->a_pes_left = peslen ? (long)(6u + peslen) - (long)skip : -1;
            if (skip >= paylen) {
                s->a_pes_hdr_skip = (int)(skip - paylen);
                return;
            }
            pay += skip;
            paylen -= skip;
            s->a_pes_hdr_skip = 0;
        } else if (s->a_pes_hdr_skip > 0) {
            size_t sk = (size_t)s->a_pes_hdr_skip < paylen
                            ? (size_t)s->a_pes_hdr_skip : paylen;
            s->a_pes_hdr_skip -= (int)sk;
            pay += sk;
            paylen -= sk;
            if (!paylen)
                return;
        }
        if (s->a_pes_left == 0)
            return;
        if (s->a_pes_left > 0 && (size_t)s->a_pes_left < paylen)
            paylen = (size_t)s->a_pes_left;
        if (s->a_pes_left > 0)
            s->a_pes_left -= (long)paylen;
        audio_emit(s, pay, paylen);
        return;
    }
    if (pid != s->video_pid || s->video_pid < 0)
        return;
    if (s->video_type != 0x1b) {
        /* HEVC/other: counted by caller, not decoded in stage 2. */
        return;
    }
    if (pusi) {
        /* End of the previous video PES: enqueue it for the
         * appsrc feeder (whole access units, PTS attached). */
        (void)video_pes_flush(s);
        if (paylen < 9 || pay[0] != 0 || pay[1] != 0 || pay[2] != 1)
            return;
        if ((pay[7] & 0x80) && paylen >= 14) {
            s->v_pes_pts = pes_parse_pts(pay);
            s->v_pes_pts90 = s->v_pes_pts;
            s->v_pes_pts_valid = 1;
            sync_anchor_set(s, s->v_pes_pts);
            /* Backpressure: throttle input reading by AU queue
             * level, not clock math. The anchor-due sleep (250 ms
             * cap per PUSI) over-slept whenever the shared anchor
             * ran ahead of video PTS (measured: 6 input chunks in
             * 25 s on-TV). Presentation pacing lives in the appsrc
             * feeder and the present worker on the shared anchor;
             * here we only keep the queue from overflowing. */
            if (s->pl_on && !g_stop) {
                uint64_t waited = 0;
                for (;;) {
                    int cnt;
                    pthread_mutex_lock(&s->vau_mu);
                    cnt = s->vau_count;
                    pthread_mutex_unlock(&s->vau_mu);
                    if (cnt < VAU_N - 8 || g_stop || s->vau_stop ||
                        waited >= 2000000000ULL)
                        break;
                    usleep(5000);
                    waited += 5000000ULL;
                }
            }
        }
        unsigned peslen = ((unsigned)pay[4] << 8) | pay[5];
        unsigned hdrlen = pay[8];
        size_t skip = 9u + hdrlen;
        s->pes_left = peslen ? (long)(6u + peslen) - (long)skip : -1;
        if (skip >= paylen) {
            s->pes_hdr_skip = (int)(skip - paylen);
            return;
        }
        pay += skip;
        paylen -= skip;
        s->pes_hdr_skip = 0;
    } else if (s->pes_hdr_skip > 0) {
        size_t sk = (size_t)s->pes_hdr_skip < paylen
                        ? (size_t)s->pes_hdr_skip : paylen;
        s->pes_hdr_skip -= (int)sk;
        pay += sk;
        paylen -= sk;
        if (!paylen)
            return;
    }
    if (s->pes_left == 0)
        return;
    if (s->pes_left > 0 && (size_t)s->pes_left < paylen)
        paylen = (size_t)s->pes_left;
    if (s->pes_left > 0)
        s->pes_left -= (long)paylen;
    ts_emit(s, pay, paylen);
}

static void ts_feed(struct session *s, const unsigned char *p, size_t n)
{
    while (n > 0) {
        if (s->tslen == 0 && p[0] != 0x47) {
            /* resync: scan to the next sync byte */
            size_t i = 0;
            while (i < n && p[i] != 0x47)
                i++;
            p += i;
            n -= i;
            if (!n)
                return;
        }
        size_t want = 188u - (size_t)s->tslen;
        size_t take = n < want ? n : want;
        memcpy(s->tsbuf + s->tslen, p, take);
        s->tslen += (int)take;
        p += take;
        n -= take;
        if (s->tslen == 188) {
            ts_packet(s, s->tsbuf);
            s->tslen = 0;
        }
    }
}

/* ---- input ------------------------------------------------------------ */

static int is_url(const char *s)
{
    return !strncmp(s, "http://", 7) || !strncmp(s, "https://", 8);
}

static void shell_quote(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    if (o + 1 < cap)
        out[o++] = '\'';
    for (size_t i = 0; in[i] && o + 5 < cap; i++) {
        if (in[i] == '\'') {
            memcpy(out + o, "'\\''", 4);
            o += 4;
        } else {
            out[o++] = in[i];
        }
    }
    if (o + 1 < cap)
        out[o++] = '\'';
    out[o] = '\0';
}

/* Open a TS byte source: local file or wget subprocess for URLs.
 * Returns a readable FILE* or NULL (caller logs). */
static FILE *open_input(const char *url)
{
    if (is_url(url)) {
        char q[1200];
        char cmd[1300];
        shell_quote(url, q, sizeof q);
        snprintf(cmd, sizeof cmd, "wget -qO- -T 30 %s", q);
        FILE *f = popen(cmd, "r");
        if (!f)
            fprintf(stderr, "oa-player: popen wget: %s\n", strerror(errno));
        return f;
    }
    FILE *f = fopen(url, "rb");
    if (!f)
        fprintf(stderr, "oa-player: open %s: %s\n", url, strerror(errno));
    return f;
}

/* Feed one TS byte stream to EOF (or g_stop). Returns 0 on EOF. */
static int feed_ts(FILE *in, struct session *s)
{
    unsigned char buf[65536];
    size_t n;
    int64_t bytes = 0;
    unsigned long chunks = 0;
    uint64_t t0 = oa_mono_ns();
    while (!g_stop && (n = fread(buf, 1, sizeof buf, in)) > 0) {
        ts_feed(s, buf, n);
        pl_iter_ctx();
        bytes += (int64_t)n;
        if (++chunks % 16 == 0) {
            int cnt;
            pthread_mutex_lock(&s->vau_mu);
            cnt = s->vau_count;
            pthread_mutex_unlock(&s->vau_mu);
            fprintf(stderr,
                    "oa-player: demux chunk=%lu bytes=%lld t=%llu "
                    "vaufed=%lu auq=%d\n",
                    chunks, (long long)bytes,
                    (unsigned long long)((oa_mono_ns() - t0) / 1000000ULL),
                    s->v_fed, cnt);
        }
    }
    fprintf(stderr, "oa-player: input EOF bytes=%lld stop=%d\n",
            (long long)bytes, (int)g_stop);
    return g_stop ? -1 : 0;
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (p)
        memcpy(p, s, n);
    return p;
}

static char *resolve_url(const char *base, const char *rel)
{
    const char *slash;
    size_t blen;
    char *out;
    if (is_url(rel) || rel[0] == '/')
        return xstrdup(rel);
    slash = strrchr(base, '/');
    blen = slash ? (size_t)(slash - base + 1) : 0;
    out = malloc(blen + strlen(rel) + 1);
    if (!out)
        return NULL;
    memcpy(out, base, blen);
    memcpy(out + blen, rel, strlen(rel) + 1);
    return out;
}

/* Fetch a whole playlist/input into memory (cap 256 KiB).
 * Returns length or -1. */
static int fetch_all(const char *url, char *buf, size_t cap, size_t *len_out)
{
    FILE *in = open_input(url);
    size_t len = 0;
    if (!in)
        return -1;
    while (len < cap - 1) {
        size_t n = fread(buf + len, 1, cap - 1 - len, in);
        if (!n)
            break;
        len += n;
    }
    fclose(in);
    buf[len] = '\0';
    *len_out = len;
    return 0;
}

static void sleep_stop_check(unsigned ms)
{
    unsigned done = 0;
    while (!g_stop && done < ms) {
        usleep(100000);
        done += 100;
    }
}

/* HLS: repeatedly fetch the playlist, feed new TS segments in
 * order. VOD (ENDLIST) ends playback; live refreshes every
 * target duration. Segment identity is tracked by URL string. */
static int stream_hls(const char *url, struct session *s)
{
    char *pl = malloc(262144);
    char *last_seg = NULL;
    int rc = -1;
    if (!pl)
        return -1;
    while (!g_stop) {
        size_t len = 0;
        unsigned target = 6;
        int endlist = 0, fed_any = 0;
        char **segs = NULL;
        size_t nseg = 0, segcap = 0;
        if (fetch_all(url, pl, 262144, &len) != 0) {
            fprintf(stderr, "oa-player: playlist fetch failed: %s\n", url);
            break;
        }
        char *save = NULL;
        for (char *line = strtok_r(pl, "\r\n", &save); line;
             line = strtok_r(NULL, "\r\n", &save)) {
            if (!strncmp(line, "#EXT-X-TARGETDURATION:", 22))
                target = (unsigned)atoi(line + 22);
            else if (!strcmp(line, "#EXT-X-ENDLIST"))
                endlist = 1;
            else if (line[0] && line[0] != '#') {
                char *abs = resolve_url(url, line);
                if (!abs)
                    continue;
                if (nseg == segcap) {
                    segcap = segcap ? segcap * 2 : 16;
                    char **ns = realloc(segs, segcap * sizeof *ns);
                    if (!ns) {
                        free(abs);
                        break;
                    }
                    segs = ns;
                }
                segs[nseg++] = abs;
            }
        }
        for (size_t i = 0; i < nseg; i++) {
            if (g_stop)
                break;
            if (last_seg && !strcmp(segs[i], last_seg))
                continue;
            FILE *in = open_input(segs[i]);
            if (!in) {
                fprintf(stderr, "oa-player: segment open failed: %s\n", segs[i]);
                continue;
            }
            free(last_seg);
            last_seg = xstrdup(segs[i]);
            feed_ts(in, s);
            fclose(in);
            fed_any = 1;
            if (g_stop)
                break;
        }
        for (size_t i = 0; i < nseg; i++)
            free(segs[i]);
        free(segs);
        if (g_stop)
            break;
        if (endlist) {
            rc = 0;
            break;
        }
        if (!fed_any) {
            /* Playlist fetched but no new segments (live edge):
             * wait one target duration and refresh. */
            sleep_stop_check(target * 1000u);
        } else {
            sleep_stop_check(200);
        }
    }
    free(last_seg);
    free(pl);
    return rc;
}

int main(int argc, char **argv)
{
    struct session s;
    const char *url;
    int rc = 1;
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_signal;
        sa.sa_flags = 0; /* no SA_RESTART: blocked reads must wake */
        sigaction(SIGINT, &sa, NULL);
        sigaction(SIGTERM, &sa, NULL);
        signal(SIGPIPE, SIG_IGN);
    }
    if (argc < 2) {
        fprintf(stderr, "usage: %s <url-or-file>\n", argv[0]);
        return 2;
    }
    url = argv[1];
    memset(&s, 0, sizeof s);
    pthread_mutex_init(&s.ring_mu, NULL);
    pthread_cond_init(&s.ring_cv, NULL);
    s.sync_anchor_pts = -1;
    s.pmt_pid = -1;
    s.video_pid = -1;
    s.audio_pid = -1;
    {
        const char *e = getenv("OA_PLAYER_START_MS");
        if (e && *e)
            s.start_ms = strtoll(e, NULL, 10);
        s.seek_done = s.start_ms <= 0;
    }
    fprintf(stderr, "oa-player: playing %s\n", url);
    /* In-process decode/present pipeline first (video preroll
     * overlaps demux start). Failure degrades to audio-only:
     * enqueued AUs simply drop without a feeder. */
    if (player_init(&s, argc, argv) != 0)
        fprintf(stderr, "oa-player: pipeline unavailable, audio only\n");
    if (strstr(url, ".m3u8")) {
        rc = stream_hls(url, &s);
    } else {
        FILE *in = open_input(url);
        if (in) {
            rc = feed_ts(in, &s) == 0 ? 0 : 1;
            fclose(in);
        }
    }
    player_teardown(&s);
    free(s.a_buf);
    free(s.v_pes);
    /* No frames decoded at all (HTTP error body, unsupported
     * codec, empty input): report failure distinctly so the UI
     * can surface it instead of a silent EOF exit. */
    if (g_frames == 0) {
        fprintf(stderr, "oa-player: playback failed: no frames presented\n");
        rc = 3;
    }
    fprintf(stderr, "oa-player: exit rc=%d stop=%d\n", rc, (int)g_stop);
    return rc;
}
