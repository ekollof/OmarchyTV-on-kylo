/*
 * mod_display — the OSD layer, driven through fbdev.
 *
 * Measured on the set (see artifacts/reports/OSD-INIT-RE-2026-10-30.md):
 *
 *  - /dev/fb1 (OSD_NORMAL2, 1920x1080, 2 frames, BGRA) holds the vendor UI. Painting a
 *    vendor-initialised, enabled layer was visible; this does not establish cold scanout.
 *  - /dev/fb2 painting was not visible in the recorded experiment.
 *  - A historical region read showed source 1920x1080 and destination 3840x2160;
 *    quarter-screen boot paint did not establish a complete geometry/init cause.
 *    Use current OSD contract reports before adding cold setup calls.
 *
 * This module renders into an existing fbdev mapping and pans it. Independent OSD
 * allocation/binding/enable is incomplete. Offline decompilation proves the vendor
 * uses DRM ADDFB2/SETPLANE plus a private enable ioctl. Its CREATE_DUMB path allocates
 * only 4 KiB, while actual OSD allocation uses a private create command; the earlier
 * dumb-buffer failures do not rule DRM out. See OSD-BUFFER-CONTRACT-2026-10-31.md.
 */
#include <fcntl.h>
#include <linux/fb.h>
#include <math.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <poll.h>
#include <unistd.h>
#include <pthread.h>
#include <time.h>

#include "openaurora/events.h"
#include "openaurora/module.h"
#include "openaurora/services.h"
#include "openaurora/canvas.h"
#include "openaurora/fb_snapshot.h"
#include "openaurora/ui_anim.h"
#include "openaurora/oa_dummap_uapi.h"
#include "openaurora/scene_gles.h"

extern char **environ;

#define OSD_REG_RD 0x8020c86cu /* IOR(0xc8,108,32) */
#define OSD_REG_WR 0x4020c86bu /* IOW(0xc8,107,32) */

/* External video frame header (introplay -> display receiver):
 * type 1 = frame (wait for upload ack), 2 = end (fade out),
 * 3 = flush (drop pending). Planes are /dev/video10 carveout
 * phys addresses from the decoder descriptor. */
struct video_meta {
    uint32_t type, seq, w, h, stride_y, stride_c;
    uint64_t phys_y, phys_c;
};

struct ctx {
    const oa_host_api *api;
    int fd;
    char path[32];

    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    uint8_t *map;
    size_t maplen;

    unsigned frames;
    unsigned back;    /* frame we render into; 1 - displayed */
    int pan;          /* rotate frames after commit; off = commit the current frame */
    int want_region;  /* re-apply our window after a resume reopen */
    int verify;       /* verify pan/region/MAU after a first-frame commit */
    struct oa_fb_snapshot snapshot;
    int snapshot_active;
    int closing, cleanup_running, cleanup_result;
    pthread_t cleanup_thread;
    uint64_t retry_after;
    unsigned cleanup_delay_ms; /* diagnostic: hold the close worker open */
    int mirror;       /* copy the painted frame into the other frames (fights DFB's flip) */
    int profile;      /* log per-stage present timings when display.profile=1 */
    int cold_init;    /* repair an unconfigured fb before first use */
    int osd_reinit;   /* force the vendor SetPar path even on a valid var */
    unsigned cold_w, cold_h, cold_frames;
    /* OSD destination/canvas size. On this panel the vendor region reports
     * source 1920x1080 and destination 3840x2160; a cold boot can leave the
     * destination at the source size (top-left quadrant). */
    unsigned dst_w, dst_h;

    /* Offscreen RGBA scene: every draw renders here, present() copies it to the visible frame or
     * maps it through the recovered full-screen transition quad. */
    uint8_t *scene;
    int scene_w, scene_h;
    int scene_opaque; /* a full opaque fill; subsequent draws cannot reduce alpha */
    int fs_type;      /* 0 = no transition */
    float fs_p;

    /* Changed scene rectangle since the last successful present. */
    int dirty;
    int dirty_x0, dirty_y0, dirty_x1, dirty_y1;

    /* EGL present worker (display.renderer=egl): owns the Mali
     * context on its thread; present() posts one job and waits for
     * its ticket, preserving the committed-frame promise. */
    int egl_want, egl_on, egl_uploaded;
    int egl_suppressed, egl_failed; /* lazy start: EGL starts on first
                                     * unsuppressed present; suppression
                                     * (intro playback) keeps it off */
    pthread_t egl_thread;
    int egl_thread_started, egl_started, egl_open_rc;
    pthread_mutex_t egl_mu;
    pthread_cond_t egl_job_cv, egl_done_cv;
    int egl_quit, egl_job_pending, egl_job_rc;
    unsigned egl_job_seq, egl_done_seq;
    int egl_mode, egl_type;
    float egl_p;
    int egl_dx0, egl_dy0, egl_dx1, egl_dy1;
    /* Capture job (mode 4): caller buffer, valid while the loop
     * thread blocks in egl_submit_capture. */
    uint8_t *egl_capture_pixels;
    size_t egl_capture_size;

    /* External video receiver (introplay saver/intro frames):
     * receiver thread stores pending meta, the EGL worker uploads
     * and acks. Fade is an opacity ramp in the worker. */
    pthread_t video_thread;
    int video_thread_started, video_quit, video_listen_fd, video_fd;
    pthread_mutex_t video_mu;
    pthread_cond_t video_cv;
    struct video_meta video_pending;
    int video_pending_valid, video_active, video_fading_out;
    unsigned video_uploaded_seq;
    uint64_t video_fade_start_ms;
    void *video_my_va, *video_mc_va;
    size_t video_my_len, video_mc_len;
    uint64_t video_my_base, video_mc_base;

    /* Compositing (display.renderer=egl-comp): draw entry points
     * record quads instead of rasterizing into the scene buffer;
     * present() replays them on the EGL worker, or on CPU into the
     * scene buffer as fallback (also the host-test path). */
    int comp_on, comp_failed, comp_overflow, comp_replaying, comp_cpu;
    uint8_t *prev_scene; /* last completed CPU frame, for crossfade */
    int prev_valid;
    pthread_mutex_t comp_mu; /* serializes recording vs present replay */
    struct oa_scene_quad *comp_quads;
    size_t comp_n, comp_cap;
    struct oa_mesh_vert *comp_mesh;
    size_t comp_mesh_n;
    uint8_t *comp_arena;
    size_t comp_arena_len, comp_arena_cap;
    /* Glyph atlas (display.glyphs): coverage packed as white RGBA;
     * row-packed, reset wholesale when full (at present boundary). */
    uint8_t *atlas;
    int atlas_x, atlas_y, atlas_row_h;
    int atlas_dirty, atlas_reset_pending;
    struct atlas_glyph {
        const struct oa_bitmap_font *font;
        unsigned index;
        int x, y, w, h;
        int valid;
    } atlas_glyphs[1024];
    int atlas_glyph_n;

    /* DRM/KMS present (display.renderer=drm): GEM dumb FBs on the
     * DP/OSD plane, presented with SETPLANE. Requires plat
     * Hal_Video_DrmInit(1) (master held by this process). */
    int drm_want, drm_on, drm_noalpha;
    int drm_fd, drm_crtc, drm_plane;
    int plane_yielded; /* v6: external presenter owns fb1; present() suppressed */
    int drm_was_on;    /* drm_on state saved at yield, restored at reclaim */
    int dummap_fd; /* /dev/oa-dummap: phys mmap for dumb GEMs */
    uint32_t drm_fb[2];
    uint32_t drm_handle; /* both FBs share this GEM handle (offset page) */
    uint32_t drm_pitch;
    uint32_t drm_fb_w, drm_fb_h;
};

static struct ctx *g_ctx;

/* ---------------------------------------------------------------- drawing */

static void put_px(struct ctx *c, uint8_t *row, unsigned x, int r, int g, int b, int a)
{
    if (c->var.bits_per_pixel == 32) {
        /* measured on the set: /dev/fb1 is BGRA (a test pattern with byte0=255 showed as blue),
         * so the red channel goes in byte 2, not byte 0. */
        uint8_t *p = row + (size_t)x * 4;
        p[0] = (uint8_t)b;
        p[1] = (uint8_t)g;
        p[2] = (uint8_t)r;
        p[3] = (uint8_t)a;
    } else if (c->var.bits_per_pixel == 16) {
        ((uint16_t *)row)[x] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
}

static void mark_dirty(struct ctx *c, int x, int y, int w, int h)
{
    if (!c || !c->scene || w <= 0 || h <= 0)
        return;
    int64_t right = (int64_t)x + w, bottom = (int64_t)y + h;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = right > c->scene_w ? c->scene_w : (int)right;
    int y1 = bottom > c->scene_h ? c->scene_h : (int)bottom;
    if (x0 >= x1 || y0 >= y1)
        return;
    if (!c->dirty) {
        c->dirty = 1;
        c->dirty_x0 = x0; c->dirty_y0 = y0;
        c->dirty_x1 = x1; c->dirty_y1 = y1;
        return;
    }
    if (x0 < c->dirty_x0) c->dirty_x0 = x0;
    if (y0 < c->dirty_y0) c->dirty_y0 = y0;
    if (x1 > c->dirty_x1) c->dirty_x1 = x1;
    if (y1 > c->dirty_y1) c->dirty_y1 = y1;
}

/* ---- compositing recorder (display.renderer=egl-comp) ---- */
#define COMP_MAX_QUADS 8192u
#define COMP_STABLE_MIN (2u * 1024u * 1024u)
#define ATLAS_W 2048
#define ATLAS_H 2048
static int comp_active(struct ctx *c)
{
    return c->comp_on && !c->comp_failed && !c->comp_replaying;
}
static void comp_reset(struct ctx *c)
{
    c->comp_n = 0;
    c->comp_mesh_n = 0;
    c->comp_arena_len = 0;
    switch (c->atlas_reset_pending) {
    case 1:
        if (c->atlas)
            memset(c->atlas, 0, (size_t)ATLAS_W * ATLAS_H * 4u);
        c->atlas_x = c->atlas_y = c->atlas_row_h = 0;
        c->atlas_glyph_n = 0;
        c->atlas_dirty = 1;
        c->atlas_reset_pending = 0;
        break;
    default:
        break;
    }
}
static int comp_push(struct ctx *c, struct oa_scene_quad *q)
{
    pthread_mutex_lock(&c->comp_mu);
    if (c->comp_n >= COMP_MAX_QUADS) {
        c->comp_overflow = 1;
        pthread_mutex_unlock(&c->comp_mu);
        return -1;
    }
    if (q->pixels && q->pixels_size <= COMP_STABLE_MIN) {
        /* The arena base must never move: recorded quads hold
         * pointers into it until present completes. Allocate the
         * full capacity once; exceeding it overflows to CPU replay
         * of the recorded prefix instead of growing. */
        if (!c->comp_arena) {
            c->comp_arena = malloc(32u * 1024u * 1024u);
            if (!c->comp_arena) {
                c->comp_overflow = 1;
                pthread_mutex_unlock(&c->comp_mu);
                return -1;
            }
            c->comp_arena_cap = 32u * 1024u * 1024u;
        }
        if (c->comp_arena_len + q->pixels_size > c->comp_arena_cap) {
            c->comp_overflow = 1;
            pthread_mutex_unlock(&c->comp_mu);
            return -1;
        }
        /* Transient pixels (text strings freed by the caller before
         * present) are copied; large images are stable engine-owned
         * buffers and pass through to the worker texture cache. */
        memcpy(c->comp_arena + c->comp_arena_len, q->pixels, q->pixels_size);
        q->pixels = c->comp_arena + c->comp_arena_len;
        c->comp_arena_len += q->pixels_size;
    }
    if (c->comp_n == c->comp_cap) {
        size_t want = c->comp_cap ? c->comp_cap * 2 : 256;
        struct oa_scene_quad *nb = realloc(c->comp_quads, want * sizeof *nb);
        if (!nb) {
            c->comp_overflow = 1;
            pthread_mutex_unlock(&c->comp_mu);
            return -1;
        }
        c->comp_quads = nb;
        c->comp_cap = want;
    }
    c->comp_quads[c->comp_n++] = *q;
    pthread_mutex_unlock(&c->comp_mu);
    return 0;
}
static int comp_color(struct ctx *c, int x, int y, int w, int h,
                      int r, int g, int b, int a, int replace)
{
    struct oa_scene_quad q = { .x = x, .y = y, .w = w, .h = h,
        .rgba = { (uint8_t)r, (uint8_t)g, (uint8_t)b, (uint8_t)a },
        .pixels = NULL, .pixels_size = 0, .sw = 0, .sh = 0,
        .replace = replace };
    return comp_push(c, &q);
}
/** @brief Copy a triangle list for the EGL worker. Loop thread only. */
static int mesh_triangles(const struct oa_mesh_vert *v, int n)
{
    struct ctx *c = g_ctx;
    struct oa_scene_quad q = {0};
    int rc;
#ifdef OA_DISPLAY_NO_PLAT
    /* No EGL worker in the host recorder: request the caller's sprite fallback. */
    return -1;
#endif
    if (!c || !v || n < 3 || (n % 3) != 0 || n > 1536 || !comp_active(c) || c->comp_cpu ||
        c->comp_overflow)
        return -1;
    pthread_mutex_lock(&c->comp_mu);
    if (c->comp_mesh_n + (size_t)n > 1536u) {
        pthread_mutex_unlock(&c->comp_mu);
        return -1;
    }
    if (!c->comp_mesh) {
        c->comp_mesh = malloc(1536u * sizeof *c->comp_mesh);
        if (!c->comp_mesh) {
            pthread_mutex_unlock(&c->comp_mu);
            return -1;
        }
    }
    memcpy(c->comp_mesh + c->comp_mesh_n, v, (size_t)n * sizeof *v);
    q.mesh_first = (int)c->comp_mesh_n;
    q.mesh_count = n;
    c->comp_mesh_n += (size_t)n;
    pthread_mutex_unlock(&c->comp_mu);
    rc = comp_push(c, &q);
    if (rc != 0)
        c->comp_mesh_n -= (size_t)n;
    return rc;
}

static int comp_blitq(struct ctx *c, int x, int y, int w, int h,
                      int sw, int sh, const uint8_t *px)
{
    struct oa_scene_quad q = { .x = x, .y = y, .w = w, .h = h,
        .rgba = { 255, 255, 255, 255 }, .pixels = px,
        .pixels_size = (size_t)sw * (size_t)sh * 4u, .sw = sw, .sh = sh,
        .replace = 0 };
    return comp_push(c, &q);
}

static int fill_rect(struct ctx *c, int x, int y, int w, int h, int r, int g, int b)
{
    if (c->closing || !c->scene)
        return -1;
    int fx = c->scene_w, fy = c->scene_h;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = (x + w) > fx ? fx : x + w;
    int y1 = (y + h) > fy ? fy : y + h;
    if (x0 >= x1 || y0 >= y1)
        return 0;
    if (x0 == 0 && y0 == 0 && x1 == fx && y1 == fy) c->scene_opaque = 1;
    mark_dirty(c, x0, y0, x1 - x0, y1 - y0);
    if (comp_active(c)) {
        (void)comp_color(c, x, y, w, h, r, g, b, 255, 0);
        return 0;
    }

    for (int yy = y0; yy < y1; yy++) {
        uint8_t *row = c->scene + (size_t)yy * (size_t)fx * 4;
        for (int xx = x0; xx < x1; xx++) {
            uint8_t *p = row + (size_t)xx * 4;
            p[0] = (uint8_t)r;
            p[1] = (uint8_t)g;
            p[2] = (uint8_t)b;
            p[3] = 0xff;
        }
    }
    return 0;
}

static int clear(int r, int g, int b)
{
    if (!g_ctx)
        return -1;
    return fill_rect(g_ctx, 0, 0, (int)g_ctx->var.xres, (int)g_ctx->var.yres, r, g, b);
}

static int clear_rgba(int r, int g, int b, int a)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing || !c->scene) return -1;
    oa_canvas canvas = {c->scene, c->scene_w, c->scene_h};
    c->scene_opaque = a == 255;
    mark_dirty(c, 0, 0, c->scene_w, c->scene_h);
    if (comp_active(c)) {
        (void)comp_color(c, 0, 0, c->scene_w, c->scene_h, r, g, b, a, 1);
        return 0;
    }
    if (oa_canvas_clear(&canvas, r, g, b, a)) return -1;
    return 0;
}

static int fill(int x, int y, int w, int h, int r, int g, int b)
{
    return g_ctx ? fill_rect(g_ctx, x, y, w, h, r, g, b) : -1;
}

static int blit(int x, int y, int w, int h, const unsigned char *rgba)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing || !c->scene || !rgba)
        return -1;

    mark_dirty(c, x, y, w, h);
    if (comp_active(c)) {
        (void)comp_blitq(c, x, y, w, h, w, h, rgba);
        return 0;
    }
    int W = c->scene_w, H = c->scene_h;
    for (int sy = 0; sy < h; sy++) {
        int dy = y + sy;
        if (dy < 0 || dy >= H)
            continue;
        uint8_t *row = c->scene + (size_t)dy * (size_t)W * 4;
        for (int sx = 0; sx < w; sx++) {
            int dx = x + sx;
            if (dx < 0 || dx >= W)
                continue;
            const unsigned char *p = rgba + ((size_t)sy * (size_t)w + (size_t)sx) * 4;
            uint8_t *d = row + (size_t)dx * 4;
            /* Opaque source pixels are an exact copy under
             * oa_canvas_over; avoid three divisions per pixel on
             * full-screen 1:1 blits (wallpaper every paint). */
            switch (p[3]) {
            case 255:
                d[0] = p[0]; d[1] = p[1]; d[2] = p[2]; d[3] = 255;
                break;
            case 0:
                break;
            default:
                oa_canvas_over(d, p);
                break;
            }
        }
    }
    return 0;
}

static int blit_scaled(int x, int y, int w, int h, int sw, int sh, const unsigned char *rgba)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing || !c->scene || !rgba || sw <= 0 || sh <= 0 || w <= 0 || h <= 0)
        return -1;
    if (comp_active(c)) {
        mark_dirty(c, x, y, w, h);
        (void)comp_blitq(c, x, y, w, h, sw, sh, rgba);
        return 0;
    }
    oa_canvas canvas = {c->scene, c->scene_w, c->scene_h};
    int rc = oa_canvas_blit_mipmap(&canvas, x, y, w, h, sw, sh, rgba);
    if (!rc) mark_dirty(c, x, y, w, h);
    return rc;
}

static int patch_fill_rgba(int x, int y, int w, int h, int r, int g, int b, int a)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing || !c->scene || w <= 0 || h <= 0 ||
        r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255 ||
        a < 0 || a > 255)
        return -1;
    int64_t right = (int64_t)x + w, bottom = (int64_t)y + h;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = right > c->scene_w ? c->scene_w : (int)right;
    int y1 = bottom > c->scene_h ? c->scene_h : (int)bottom;
    if (x0 >= x1 || y0 >= y1)
        return 0;
    if (comp_active(c)) {
        mark_dirty(c, x0, y0, x1 - x0, y1 - y0);
        (void)comp_color(c, x, y, w, h, r, g, b, a, 1);
        return 0;
    }
    for (int yy = y0; yy < y1; yy++) {
        uint8_t *row = c->scene + (size_t)yy * (size_t)c->scene_w * 4;
        for (int xx = x0; xx < x1; xx++) {
            uint8_t *p = row + (size_t)xx * 4;
            p[0] = (uint8_t)r; p[1] = (uint8_t)g;
            p[2] = (uint8_t)b; p[3] = (uint8_t)a;
        }
    }
    mark_dirty(c, x0, y0, x1 - x0, y1 - y0);
    return 0;
}

/* Source-over alpha fill (display.blend): blends over whatever is
 * already in the scene (e.g. the wallpaper) instead of replacing. */
static int blend_fill_rgba(int x, int y, int w, int h, int r, int g, int b, int a)
{
    struct ctx *c = g_ctx;
    uint8_t src[4];
    if (!c || c->closing || !c->scene || w <= 0 || h <= 0 ||
        r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255 ||
        a < 0 || a > 255)
        return -1;
    if (a == 255)
        return fill(x, y, w, h, r, g, b);
    if (a == 0)
        return 0;
    int64_t right = (int64_t)x + w, bottom = (int64_t)y + h;
    int x0 = x < 0 ? 0 : x, y0 = y < 0 ? 0 : y;
    int x1 = right > c->scene_w ? c->scene_w : (int)right;
    int y1 = bottom > c->scene_h ? c->scene_h : (int)bottom;
    if (x0 >= x1 || y0 >= y1)
        return 0;
    if (comp_active(c)) {
        mark_dirty(c, x0, y0, x1 - x0, y1 - y0);
        (void)comp_color(c, x, y, w, h, r, g, b, a, 0);
        return 0;
    }
    src[0] = (uint8_t)r; src[1] = (uint8_t)g;
    src[2] = (uint8_t)b; src[3] = (uint8_t)a;
    /* Constant source over the scene: for opaque destinations the
     * source-over result per channel is (s*a + d*(255-a))/255, which
     * depends only on the destination byte. Precompute that exact
     * 256-entry table per channel once per fill instead of paying
     * three divisions per pixel in oa_canvas_over. Non-opaque
     * destinations keep the general path. */
    {
        unsigned ia = 255u - (unsigned)a;
        uint8_t lut[3][256];
        for (int k = 0; k < 3; k++)
            for (unsigned v = 0; v < 256; v++)
                lut[k][v] = (uint8_t)(((unsigned)src[k] * (unsigned)a +
                                       v * ia) / 255u);
        for (int yy = y0; yy < y1; yy++) {
            uint8_t *row = c->scene + (size_t)yy * (size_t)c->scene_w * 4;
            for (int xx = x0; xx < x1; xx++) {
                uint8_t *p = row + (size_t)xx * 4;
                switch (p[3]) {
                case 255:
                    p[0] = lut[0][p[0]];
                    p[1] = lut[1][p[1]];
                    p[2] = lut[2][p[2]];
                    break;
                default:
                    oa_canvas_over(p, src);
                    break;
                }
            }
        }
    }
    mark_dirty(c, x0, y0, x1 - x0, y1 - y0);
    return 0;
}

/* ---- glyph atlas (display.glyphs) ----
 * Coverage is packed once per (font,glyph) into a 2048x2048 RGBA
 * atlas (white RGB, coverage alpha); the EGL worker uploads it as
 * one texture and draws ink-tinted sub-rect quads. CPU replay draws
 * the same rects from the CPU copy. Full atlas schedules a reset at
 * the next present boundary (never mid-frame). */
#define ATLAS_PAD 2
static int atlas_ensure(struct ctx *c, const struct oa_bitmap_font *font,
                        unsigned index, struct atlas_glyph **out)
{
    for (int i = 0; i < c->atlas_glyph_n; i++) {
        struct atlas_glyph *e = &c->atlas_glyphs[i];
        switch (e->valid && e->font == font && e->index == index) {
        case 1:
            *out = e;
            return 0;
        default:
            break;
        }
    }
    struct oa_bitmap_glyph g;
    if (oa_bitmap_font_glyph(font, index, &g) != 0)
        return -1;
    int gw = g.right - g.left, gh = g.bottom - g.top;
    if (c->atlas_glyph_n >= 1024) {
        c->atlas_reset_pending = 1;
        return -1;
    }
    struct atlas_glyph *e = &c->atlas_glyphs[c->atlas_glyph_n];
    e->font = font;
    e->index = index;
    e->valid = 1;
    switch (gw <= 0 || gh <= 0) {
    case 1:
        e->x = e->y = e->w = e->h = 0;
        c->atlas_glyph_n++;
        *out = e;
        return 0;
    default:
        break;
    }
    if (!g.coverage || (int64_t)g.stride < gw)
        return -1;
    if (!c->atlas) {
        c->atlas = calloc((size_t)ATLAS_W * ATLAS_H, 4u);
        if (!c->atlas)
            return -1;
    }
    int cw = gw + 2 * ATLAS_PAD, ch = gh + 2 * ATLAS_PAD;
    if (c->atlas_x + cw > ATLAS_W) {
        c->atlas_x = 0;
        c->atlas_y += c->atlas_row_h;
        c->atlas_row_h = 0;
    }
    if (c->atlas_y + ch > ATLAS_H) {
        c->atlas_reset_pending = 1;
        return -1;
    }
    int cx = c->atlas_x + ATLAS_PAD, cy = c->atlas_y + ATLAS_PAD;
    for (int row = 0; row < gh; row++) {
        const unsigned char *src = g.coverage + (size_t)row * (size_t)g.stride;
        uint8_t *dst = c->atlas + ((size_t)(cy + row) * ATLAS_W + cx) * 4u;
        for (int x = 0; x < gw; x++) {
            dst[x * 4 + 0] = 255;
            dst[x * 4 + 1] = 255;
            dst[x * 4 + 2] = 255;
            dst[x * 4 + 3] = src[x];
        }
    }
    c->atlas_x += cw;
    if (ch > c->atlas_row_h)
        c->atlas_row_h = ch;
    c->atlas_dirty = 1;
    e->x = cx;
    e->y = cy;
    e->w = gw;
    e->h = gh;
    c->atlas_glyph_n++;
    *out = e;
    return 0;
}

static int draw_glyphs(const struct oa_glyph_place *places, size_t count,
                       const uint8_t rgba[4])
{
    struct ctx *c = g_ctx;
    if (!c || c->closing || !places || !count || !rgba)
        return -1;
    if (!comp_active(c))
        return -1;
    switch (c->comp_n + count > COMP_MAX_QUADS) {
    case 1:
        return -1;
    default:
        break;
    }
    for (size_t i = 0; i < count; i++) {
        struct atlas_glyph *e = NULL;
        if (atlas_ensure(c, places[i].font, places[i].index, &e) != 0)
            return -1;
    }
    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0, have_box = 0;
    for (size_t i = 0; i < count; i++) {
        struct atlas_glyph *e = NULL;
        if (atlas_ensure(c, places[i].font, places[i].index, &e) != 0)
            return -1;
        switch (e->w > 0 && e->h > 0 && places[i].w > 0 && places[i].h > 0) {
        case 1: {
            struct oa_scene_quad q = { .x = places[i].x, .y = places[i].y,
                .w = places[i].w, .h = places[i].h,
                .rgba = { rgba[0], rgba[1], rgba[2], rgba[3] },
                .pixels = c->atlas,
                .pixels_size = (size_t)ATLAS_W * ATLAS_H * 4u,
                .sw = ATLAS_W, .sh = ATLAS_H, .replace = 0,
                .uv = { (float)e->x / ATLAS_W, (float)e->y / ATLAS_H,
                        (float)(e->x + e->w) / ATLAS_W,
                        (float)(e->y + e->h) / ATLAS_H },
                .atlas = 1, .atlas_refresh = c->atlas_dirty };
            if (comp_push(c, &q) != 0)
                return -1;
            switch (have_box) {
            case 0:
                bx0 = q.x; by0 = q.y; bx1 = q.x + q.w; by1 = q.y + q.h;
                have_box = 1;
                break;
            default:
                if (q.x < bx0) bx0 = q.x;
                if (q.y < by0) by0 = q.y;
                if (q.x + q.w > bx1) bx1 = q.x + q.w;
                if (q.y + q.h > by1) by1 = q.y + q.h;
                break;
            }
            break;
        }
        default:
            break;
        }
    }
    switch (have_box) {
    case 1:
        mark_dirty(c, bx0, by0, bx1 - bx0, by1 - by0);
        break;
    default:
        break;
    }
    return 0;
}
static const oa_display_glyphs_iface glyphs_iface = {draw_glyphs};

/* CPU replay of recorded quads into the scene buffer. Used when EGL
 * compositing is unavailable/failed and by host tests; entry points
 * bypass recording while comp_replaying is set. */
static void comp_replay_cpu(struct ctx *c)
{
    c->comp_replaying = 1;
    for (size_t i = 0; i < c->comp_n; i++) {
        const struct oa_scene_quad *q = &c->comp_quads[i];
        switch (q->atlas) {
        case 1:
            if (c->atlas) {
                int ax0 = (int)(q->uv[0] * ATLAS_W), ay0 = (int)(q->uv[1] * ATLAS_H);
                int ax1 = (int)(q->uv[2] * ATLAS_W), ay1 = (int)(q->uv[3] * ATLAS_H);
                for (int dy = 0; dy < q->h; dy++) {
                    int sy = q->y + dy;
                    if (sy < 0 || sy >= c->scene_h) continue;
                    int ay = ay0 + (int)((int64_t)dy * (ay1 - ay0) / (q->h ? q->h : 1));
                    if (ay < ay0) ay = ay0;
                    if (ay >= ay1) ay = ay1 - 1;
                    for (int dx = 0; dx < q->w; dx++) {
                        int sx = q->x + dx;
                        if (sx < 0 || sx >= c->scene_w) continue;
                        int ax = ax0 + (int)((int64_t)dx * (ax1 - ax0) / (q->w ? q->w : 1));
                        if (ax < ax0) ax = ax0;
                        if (ax >= ax1) ax = ax1 - 1;
                        uint8_t src[4] = { q->rgba[0], q->rgba[1], q->rgba[2],
                            (uint8_t)(c->atlas[((size_t)ay * ATLAS_W + ax) * 4u + 3] *
                                      q->rgba[3] / 255u) };
                        oa_canvas_over(c->scene + ((size_t)sy * c->scene_w + sx) * 4u, src);
                    }
                }
            }
            break;
        default:
            break;
        }
        if (q->atlas)
            continue;
        switch (q->pixels != NULL) {
        case 1:
            if (q->sw == q->w && q->sh == q->h)
                (void)blit(q->x, q->y, q->w, q->h, q->pixels);
            else
                (void)blit_scaled(q->x, q->y, q->w, q->h, q->sw, q->sh, q->pixels);
            break;
        case 0:
            switch (q->replace) {
            case 1:
                (void)patch_fill_rgba(q->x, q->y, q->w, q->h,
                                      q->rgba[0], q->rgba[1], q->rgba[2], q->rgba[3]);
                break;
            default:
                switch (q->rgba[3]) {
                case 255:
                    (void)fill(q->x, q->y, q->w, q->h, q->rgba[0], q->rgba[1], q->rgba[2]);
                    break;
                default:
                    (void)blend_fill_rgba(q->x, q->y, q->w, q->h,
                                          q->rgba[0], q->rgba[1], q->rgba[2], q->rgba[3]);
                    break;
                }
                break;
            }
            break;
        }
    }
    c->comp_replaying = 0;
}

/* ------------------------------------------------------- scene presentation */

static void scene_to_fb_rect(struct ctx *c, int x0, int y0, int x1, int y1)
{
    unsigned w = c->var.xres, h = c->var.yres;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)w) x1 = (int)w;
    if (y1 > (int)h) y1 = (int)h;
    if (x0 >= x1 || y0 >= y1) return;
    if (c->var.bits_per_pixel == 32) {
        /* The common opaque case needs no per-channel multiply. A 32-bit store
         * is also materially cheaper than four byte stores on the TV's ARM. */
        for (int y = y0; y < y1; y++) {
            uint8_t *row = c->map + (size_t)(c->back * h + (unsigned)y) * c->fix.line_length;
            uint32_t *dst = (uint32_t *)row;
            const uint8_t *srow = c->scene + (size_t)y * (size_t)w * 4;
            for (int x = x0; x < x1; x++) {
                const uint8_t *p = srow + (size_t)x * 4;
                unsigned a = p[3];
                if (a == 255) {
                    dst[x] = (uint32_t)p[2] | ((uint32_t)p[1] << 8) |
                             ((uint32_t)p[0] << 16) | 0xff000000u;
                } else {
                    unsigned r = (p[0]*a+127)/255, g = (p[1]*a+127)/255;
                    unsigned b = (p[2]*a+127)/255;
                    dst[x] = b | (g << 8) | (r << 16) | (a << 24);
                }
            }
        }
        return;
    }
    for (int y = y0; y < y1; y++) {
        uint8_t *row = c->map + (size_t)(c->back * h + (unsigned)y) * c->fix.line_length;
        const uint8_t *srow = c->scene + (size_t)y * (size_t)w * 4;
        for (int x = x0; x < x1; x++) {
            const uint8_t *p = srow + (size_t)x * 4;
            put_px(c, row, (unsigned)x, (p[0]*p[3]+127)/255, (p[1]*p[3]+127)/255,
                   (p[2]*p[3]+127)/255, p[3]);
        }
    }
}

/* Map the offscreen scene through the recovered four-vertex clip-space quad:
 *   BL(-1,-1) BR(1,-1) TR(1,1) TL(-1,1), UV (0,0) (1,0) (1,1) (0,1)
 * Type 1 scales only the two right vertices (keystone); types 2/3 translate x,
 * 4/5 y, 7/8 scale uniformly. The vendor draws GL_TRIANGLE_FAN (0,1,2),(0,2,3),
 * with w=1: interpolate UV linearly within each triangle, not bilinearly across
 * the quad. For the keystone these differ on either side of diagonal 0->2.
 */
/* Opaque slide/fade scenes have one constant fractional texture offset. Build
 * the exact two-texel/filter/fade result once per byte pair rather than doing
 * float channel interpolation for every 1080p pixel. This is the same linear
 * filter as the general rasterizer, not a nearest-neighbour approximation. */
static void slide_scene(struct ctx *c)
{
    oa_fs_scene transform;
    oa_fs_scene_transform(c->fs_type, c->fs_p, &transform);
    int vertical = transform.dx == 0.0f;
    float shift = vertical ? transform.dy * (float)c->scene_h * 0.5f :
                             -transform.dx * (float)c->scene_w * 0.5f;
    int base = (int)floorf(shift);
    float fraction = shift - (float)base;
    uint8_t blend[65536];
    for (int a = 0; a < 256; a++)
        for (int b = 0; b < 256; b++)
            blend[a * 256 + b] = (uint8_t)(((float)a + fraction * (float)(b-a)) * c->fs_p + 0.5f);
    uint8_t alpha = (uint8_t)(255.0f * c->fs_p + 0.5f);
    for (int y = 0; y < c->scene_h; y++) {
        uint8_t *row = c->map + (size_t)(c->back * c->var.yres + (unsigned)y) * c->fix.line_length;
        float position = (float)y + 0.5f + shift;
        if (vertical && (position < 0.0f || position > (float)c->scene_h)) {
            memset(row, 0, (size_t)c->scene_w * 4);
            continue;
        }
        int sy = vertical ? y + base : y;
        int ny = sy + (vertical != 0);
        if (sy < 0) sy = 0;
        if (ny < 0) ny = 0;
        if (sy >= c->scene_h) sy = c->scene_h - 1;
        if (ny >= c->scene_h) ny = c->scene_h - 1;
        const uint8_t *top = c->scene + (size_t)sy * (size_t)c->scene_w * 4;
        const uint8_t *bottom = c->scene + (size_t)ny * (size_t)c->scene_w * 4;
        for (int x = 0; x < c->scene_w; x++) {
            uint8_t *out = row + (size_t)x * 4;
            position = (float)x + 0.5f + shift;
            if (!vertical && (position < 0.0f || position > (float)c->scene_w)) {
                memset(out, 0, 4);
                continue;
            }
            int sx = vertical ? x : x + base;
            int nx = sx + !vertical;
            if (sx < 0) sx = 0;
            if (nx < 0) nx = 0;
            if (sx >= c->scene_w) sx = c->scene_w - 1;
            if (nx >= c->scene_w) nx = c->scene_w - 1;
            const uint8_t *a = top + (size_t)sx * 4;
            const uint8_t *b = bottom + (size_t)nx * 4;
            out[0] = blend[a[2] * 256 + b[2]];
            out[1] = blend[a[1] * 256 + b[1]];
            out[2] = blend[a[0] * 256 + b[0]];
            out[3] = alpha;
        }
    }
}

static void warp_scene(struct ctx *c)
{
    /* UNIFORM_ONLY crossfade over the previous completed frame, so
     * screen fades never expose the video plane behind the UI. */
    if (c->fs_type == OA_FS_UNIFORM_ONLY && c->fs_p < 1.0f &&
        c->prev_valid && c->prev_scene && c->var.bits_per_pixel == 32) {
        int pp = (int)(c->fs_p * 255.0f + 0.5f);
        int ip = 255 - pp;
        for (int y = 0; y < c->scene_h; y++) {
            uint8_t *row = c->map + (size_t)(c->back * c->var.yres + (unsigned)y) * c->fix.line_length;
            const uint8_t *crow = c->scene + (size_t)y * (size_t)c->scene_w * 4u;
            const uint8_t *prow = c->prev_scene + (size_t)y * (size_t)c->scene_w * 4u;
            for (int x = 0; x < c->scene_w; x++) {
                uint8_t *out = row + (size_t)x * 4u;
                const uint8_t *cu = crow + (size_t)x * 4u;
                const uint8_t *pu = prow + (size_t)x * 4u;
                /* Mix straight channels, then premultiply by the
                 * mixed alpha (fb storage is premultiplied BGRA). */
                int ma = (cu[3] * pp + pu[3] * ip + 127) / 255;
                out[0] = (uint8_t)(((cu[2] * pp + pu[2] * ip + 127) / 255) * ma / 255);
                out[1] = (uint8_t)(((cu[1] * pp + pu[1] * ip + 127) / 255) * ma / 255);
                out[2] = (uint8_t)(((cu[0] * pp + pu[0] * ip + 127) / 255) * ma / 255);
                out[3] = (uint8_t)ma;
            }
        }
        return;
    }
    const float W = (float)c->scene_w, H = (float)c->scene_h;
    oa_fs_scene sc;
    float xl, xr, ybl, ytl, ybr, ytr;

    if (c->scene_opaque && c->var.bits_per_pixel == 32 && c->fs_type >= OA_FS_SLIDE_NEG &&
        c->fs_type <= OA_FS_UNIFORM_ONLY) {
        slide_scene(c);
        return;
    }

    oa_fs_scene_transform(c->fs_type, c->fs_p, &sc);
    if (c->fs_type == OA_FS_SCALE_AXES) {
        xl = -1.0f;
        xr = sc.sx;
        ybl = -1.0f;
        ytl = 1.0f;
        ybr = -sc.sy;
        ytr = sc.sy;
    } else {
        xl = sc.dx - sc.sx;
        xr = sc.dx + sc.sx;
        ybl = sc.dy - sc.sy;
        ytl = sc.dy + sc.sy;
        ybr = ybl;
        ytr = ytl;
    }

    const float inv_width = 1.0f / (xr - xl);
    const float inv_left_height = 1.0f / (ytl - ybl);
    const float inv_right_height = 1.0f / (ytr - ybr);
    for (unsigned Y = 0; Y < c->var.yres; Y++) {
        float yc = 1.0f - 2.0f * ((float)Y + 0.5f) / H;
        uint8_t *row = c->map + (size_t)(c->back * c->var.yres + Y) * c->fix.line_length;
        for (unsigned X = 0; X < c->var.xres; X++) {
            float xc = 2.0f * ((float)X + 0.5f) / W - 1.0f;
            float u = (xc - xl) * inv_width;
            float v = -1.0f;
            if (u >= 0.0f && u <= 1.0f) {
                float bottom = ybl + u * (ybr - ybl);
                float diagonal = ybl + u * (ytr - ybl);
                v = yc <= diagonal ? (yc - bottom) * inv_right_height :
                                     u + (yc - diagonal) * inv_left_height;
            }
            if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
                put_px(c, row, X, 0, 0, 0, 0);
                continue;
            }
            /* createFrameBufferObject selects GL_LINEAR and CLAMP_TO_EDGE.
             * Normalized UVs address texel centers at (i+0.5)/size. */
            float tx = u * W - 0.5f, ty = (1.0f - v) * H - 0.5f;
            if (tx < 0.0f) tx = 0.0f;
            if (ty < 0.0f) ty = 0.0f;
            if (tx > W - 1.0f) tx = W - 1.0f;
            if (ty > H - 1.0f) ty = H - 1.0f;
            int sx = (int)tx, sy = (int)ty;
            int nx = sx + (sx + 1 < c->scene_w), ny = sy + (sy + 1 < c->scene_h);
            float fx = tx - (float)sx, fy = ty - (float)sy, sample[4];
            const uint8_t *p00 = c->scene + ((size_t)sy * (size_t)c->scene_w + (size_t)sx) * 4;
            const uint8_t *p10 = c->scene + ((size_t)sy * (size_t)c->scene_w + (size_t)nx) * 4;
            const uint8_t *p01 = c->scene + ((size_t)ny * (size_t)c->scene_w + (size_t)sx) * 4;
            const uint8_t *p11 = c->scene + ((size_t)ny * (size_t)c->scene_w + (size_t)nx) * 4;
            for (int channel = 0; channel < 4; channel++) {
                float top = (float)p00[channel] + fx * ((float)p10[channel] - (float)p00[channel]);
                float bottom = (float)p01[channel] + fx * ((float)p11[channel] - (float)p01[channel]);
                sample[channel] = top + fy * (bottom - top);
            }
            /* The vendor texture shader multiplies alpha by progress (uAlpha),
             * then blends SRC_ALPHA/ONE_MINUS_SRC_ALPHA onto transparent black.
             * Alpha uses ONE/ONE. Preserve that premultiplied output in BGRA;
             * type6 is a fade even though its vertices do not move. */
            float alpha = sample[3] * c->fs_p;
            float coverage = alpha / 255.0f;
            put_px(c, row, X, (int)(sample[0] * coverage + 0.5f),
                   (int)(sample[1] * coverage + 0.5f),
                   (int)(sample[2] * coverage + 0.5f), (int)(alpha + 0.5f));
        }
    }
}

static int set_scene_transform(int type, float progress)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing)
        return -1;
    if (type < 0 || type > 8)
        return -1;
    if (type == 0 || progress < 0.0f || progress > 1.0f || progress != progress) {
        c->fs_type = 0;
        c->fs_p = 0.0f;
        mark_dirty(c, 0, 0, c->scene_w, c->scene_h);
        return 0;
    }
    c->fs_type = type;
    c->fs_p = progress;
    mark_dirty(c, 0, 0, c->scene_w, c->scene_h);
    return 0;
}

static uint64_t monotonic_ms(void);

#ifndef OA_DISPLAY_NO_PLAT
/* ---- External video receiver (introplay frames) ----
 * introplay connects to /tmp/oa-video.sock, passes its
 * /dev/video10 fd once (SCM_RIGHTS), then sends per-frame phys
 * plane addresses; the EGL worker mmaps them through that fd,
 * uploads to GL textures, and acks so the decoder cannot reuse
 * the carveout VA mid-upload. Fade is an opacity ramp here. */
#ifndef OA_DISPLAY_NO_PLAT
static uint64_t monotonic_ms(void);

static void video_invalidate(const void *va, size_t len)
{
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > 262144)
            chunk = 262144;
        syscall(0xf0002, (void *)((const char *)va + off), chunk, 0);
        off += chunk;
    }
}

/* Map (cached) the page-aligned span holding phys[0..len). */
static unsigned char *video_map_phys(struct ctx *c, uint64_t phys, size_t len, void **slot_va,
                                     size_t *slot_len, uint64_t *slot_base)
{
    uint64_t base = phys & ~(uint64_t)4095;
    size_t delta = (size_t)(phys - base);
    if (*slot_va && *slot_base == base && *slot_len >= len + delta)
        return (unsigned char *)*slot_va + delta;
    if (*slot_va) {
        munmap(*slot_va, *slot_len);
        *slot_va = NULL;
        *slot_len = 0;
        *slot_base = 0;
    }
    size_t mlen = len + delta;
    void *p = mmap(NULL, mlen, PROT_READ, MAP_SHARED, c->video_fd, (off_t)base);
    if (p == MAP_FAILED)
        return NULL;
    *slot_va = p;
    *slot_len = mlen;
    *slot_base = base;
    return (unsigned char *)p + delta;
}

static int video_pending_peek(struct ctx *c)
{
    int v;
    if (!c->video_thread_started)
        return 0;
    pthread_mutex_lock(&c->video_mu);
    v = c->video_pending_valid;
    pthread_mutex_unlock(&c->video_mu);
    return v;
}

static int video_fading_peek(struct ctx *c)
{
    int v;
    if (!c->video_thread_started)
        return 0;
    pthread_mutex_lock(&c->video_mu);
    v = c->video_active && c->video_fading_out;
    pthread_mutex_unlock(&c->video_mu);
    return v;
}

/* EGL worker thread only: upload the pending frame (if any) and
 * advance the fade opacity for this present. */
static void video_worker_upload(struct ctx *c, oa_scene_gles *s)
{
    struct video_meta m;
    int have = 0;
    if (!c->video_thread_started)
        return;
    pthread_mutex_lock(&c->video_mu);
    if (c->video_pending_valid) {
        m = c->video_pending;
        have = 1;
    }
    pthread_mutex_unlock(&c->video_mu);
    if (have && c->video_fd >= 0 && m.w && m.h && m.stride_y >= m.w &&
        m.stride_c >= (m.w + 1) / 2) {
        size_t ylen = (size_t)m.stride_y * m.h;
        size_t clen = (size_t)m.stride_c * ((m.h + 1) / 2);
        unsigned char *yv =
            video_map_phys(c, m.phys_y, ylen, &c->video_my_va, &c->video_my_len, &c->video_my_base);
        unsigned char *cv =
            video_map_phys(c, m.phys_c, clen, &c->video_mc_va, &c->video_mc_len, &c->video_mc_base);
        if (yv && cv) {
            video_invalidate(yv, ylen);
            video_invalidate(cv, clen);
            if (oa_scene_gles_set_video(s, yv, cv, m.w, m.h, m.stride_y, m.stride_c) == 0) {
                pthread_mutex_lock(&c->video_mu);
                c->video_uploaded_seq = m.seq;
                if (c->video_pending_valid && c->video_pending.seq == m.seq)
                    c->video_pending_valid = 0;
                if (!c->video_active) {
                    c->video_active = 1;
                    c->video_fading_out = 0;
                    c->video_fade_start_ms = monotonic_ms();
                }
                pthread_cond_broadcast(&c->video_cv);
                pthread_mutex_unlock(&c->video_mu);
            }
        }
    }
    float op = 0.0f;
    int cleared = 0;
    pthread_mutex_lock(&c->video_mu);
    if (c->video_active) {
        uint64_t now = monotonic_ms();
        uint64_t e = now >= c->video_fade_start_ms ? now - c->video_fade_start_ms : 0;
        if (c->video_fading_out) {
            if (e >= 500) {
                c->video_active = 0;
                c->video_fading_out = 0;
                cleared = 1;
            } else
                op = 1.0f - (float)e / 500.0f;
        } else
            op = e >= 600 ? 1.0f : (float)e / 600.0f;
    }
    pthread_mutex_unlock(&c->video_mu);
    oa_scene_gles_set_video_opacity(s, op);
    if (cleared)
        oa_scene_gles_clear_video(s);
}

static int video_read_exact(int fd, void *buf, size_t len)
{
    unsigned char *p = buf;
    while (len) {
        ssize_t n = read(fd, p, len);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static int video_write_all(int fd, const void *buf, size_t len)
{
    const unsigned char *p = buf;
    while (len) {
        ssize_t n = write(fd, p, len);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        if (n == 0)
            return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

static void video_handle_client(struct ctx *c, int fd)
{
    char payload[4];
    struct iovec iov = {payload, sizeof payload};
    char ctrl[CMSG_SPACE(sizeof(int))];
    struct msghdr msg;
    memset(&msg, 0, sizeof msg);
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = ctrl;
    msg.msg_controllen = sizeof ctrl;
    ssize_t n;
    do {
        n = recvmsg(fd, &msg, 0);
    } while (n < 0 && errno == EINTR);
    if (n != 4) {
        c->api->log(c->api->priv, OA_LOG_WARN, "video: bad hello");
        return;
    }
    int vfd = -1;
    for (struct cmsghdr *cm = CMSG_FIRSTHDR(&msg); cm; cm = CMSG_NXTHDR(&msg, cm)) {
        if (cm->cmsg_level == SOL_SOCKET && cm->cmsg_type == SCM_RIGHTS &&
            cm->cmsg_len >= CMSG_LEN(sizeof(int)))
            memcpy(&vfd, CMSG_DATA(cm), sizeof(int));
    }
    if (vfd < 0) {
        c->api->log(c->api->priv, OA_LOG_WARN, "video: hello without fd");
        return;
    }
    pthread_mutex_lock(&c->video_mu);
    if (c->video_fd >= 0)
        close(c->video_fd);
    if (c->video_my_va) {
        munmap(c->video_my_va, c->video_my_len);
        c->video_my_va = NULL;
    }
    if (c->video_mc_va) {
        munmap(c->video_mc_va, c->video_mc_len);
        c->video_mc_va = NULL;
    }
    c->video_fd = vfd;
    pthread_mutex_unlock(&c->video_mu);
    c->api->log(c->api->priv, OA_LOG_INFO, "video: client connected");
    for (;;) {
        struct video_meta hdr;
        if (video_read_exact(fd, &hdr, sizeof hdr) != 0)
            break;
        if (hdr.type == 1) {
            pthread_mutex_lock(&c->video_mu);
            c->video_pending = hdr;
            c->video_pending_valid = 1;
            pthread_mutex_unlock(&c->video_mu);
            /* Wake the EGL worker for a video-only present: UI
             * presents may be deduped (comp_n==0 early-out) while
             * the saver scene is static. */
            pthread_mutex_lock(&c->egl_mu);
            pthread_cond_signal(&c->egl_job_cv);
            pthread_mutex_unlock(&c->egl_mu);
            struct timespec deadline;
            clock_gettime(CLOCK_REALTIME, &deadline);
            deadline.tv_sec += 2;
            pthread_mutex_lock(&c->video_mu);
            while (c->video_uploaded_seq != hdr.seq && !c->video_quit) {
                if (pthread_cond_timedwait(&c->video_cv, &c->video_mu, &deadline) == ETIMEDOUT)
                    break;
            }
            int done = c->video_uploaded_seq == hdr.seq;
            pthread_mutex_unlock(&c->video_mu);
            if (!done) {
                c->api->log(c->api->priv, OA_LOG_WARN, "video: upload ack timeout seq=%u", hdr.seq);
                break;
            }
            if (video_write_all(fd, &hdr.seq, sizeof hdr.seq) != 0)
                break;
        } else if (hdr.type == 2) {
            pthread_mutex_lock(&c->video_mu);
            c->video_fading_out = 1;
            c->video_fade_start_ms = monotonic_ms();
            pthread_mutex_unlock(&c->video_mu);
            pthread_mutex_lock(&c->egl_mu);
            pthread_cond_signal(&c->egl_job_cv);
            pthread_mutex_unlock(&c->egl_mu);
            if (video_write_all(fd, &hdr.seq, sizeof hdr.seq) != 0)
                break;
        } else if (hdr.type == 3) {
            pthread_mutex_lock(&c->video_mu);
            c->video_pending_valid = 0;
            pthread_mutex_unlock(&c->video_mu);
            if (video_write_all(fd, &hdr.seq, sizeof hdr.seq) != 0)
                break;
        } else
            break;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "video: client disconnected");
    pthread_mutex_lock(&c->video_mu);
    c->video_pending_valid = 0;
    pthread_mutex_unlock(&c->video_mu);
}

static void *video_thread_main(void *v)
{
    struct ctx *c = v;
    int lfd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (lfd < 0) {
        c->api->log(c->api->priv, OA_LOG_WARN, "video: socket failed");
        return NULL;
    }
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof addr);
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof addr.sun_path, "/tmp/oa-video.sock");
    unlink(addr.sun_path);
    if (bind(lfd, (struct sockaddr *)&addr, sizeof addr) != 0 || listen(lfd, 2) != 0) {
        c->api->log(c->api->priv, OA_LOG_WARN, "video: bind/listen failed");
        close(lfd);
        return NULL;
    }
    c->video_listen_fd = lfd;
    c->api->log(c->api->priv, OA_LOG_INFO, "video: receiver listening");
    while (!c->video_quit) {
        struct pollfd pfd;
        pfd.fd = lfd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        if (poll(&pfd, 1, 200) <= 0)
            continue;
        int fd = accept(lfd, NULL, NULL);
        if (fd < 0)
            continue;
        video_handle_client(c, fd);
        close(fd);
    }
    close(lfd);
    if (c->video_listen_fd == lfd)
        c->video_listen_fd = -1;
    unlink(addr.sun_path);
    return NULL;
}

static int video_start(struct ctx *c)
{
    if (c->video_thread_started)
        return 0;
    pthread_mutex_init(&c->video_mu, NULL);
    pthread_cond_init(&c->video_cv, NULL);
    c->video_fd = -1;
    c->video_quit = 0;
    c->video_listen_fd = -1;
    if (pthread_create(&c->video_thread, NULL, video_thread_main, c) != 0)
        return -1;
    c->video_thread_started = 1;
    return 0;
}

static void video_stop(struct ctx *c)
{
    if (!c->video_thread_started)
        return;
    c->video_quit = 1;
    pthread_mutex_lock(&c->video_mu);
    pthread_cond_broadcast(&c->video_cv);
    pthread_mutex_unlock(&c->video_mu);
    if (c->video_listen_fd >= 0)
        close(c->video_listen_fd);
    pthread_join(c->video_thread, NULL);
    c->video_thread_started = 0;
    if (c->video_my_va) {
        munmap(c->video_my_va, c->video_my_len);
        c->video_my_va = NULL;
    }
    if (c->video_mc_va) {
        munmap(c->video_mc_va, c->video_mc_len);
        c->video_mc_va = NULL;
    }
    if (c->video_fd >= 0)
        close(c->video_fd);
    c->video_fd = -1;
    pthread_mutex_destroy(&c->video_mu);
    pthread_cond_destroy(&c->video_cv);
}
#endif /* OA_DISPLAY_NO_PLAT */

/* ---- EGL present worker ----
 * The worker thread owns the oa_scene_gles context (Mali EGL native
 * window on fb1, probe profile: FRAMEBUFFER_2=/dev/fb1,
 * MALI_MAU_SWITCH=0,0,0,0,0). present() posts one job and waits for
 * its completion ticket, so its committed-frame promise holds. The
 * loop thread is blocked inside present() while the worker reads
 * c->scene (all draws run on the loop thread), so no canvas lock is
 * needed. Any failure disables EGL and present() falls back to CPU. */
static void *egl_worker_main(void *v)
{
    struct ctx *c = v;
    oa_scene_gles *s = NULL;
    int rc;
    setenv("FRAMEBUFFER_2", "/dev/fb1", 0);
    setenv("MALI_MAU_SWITCH", "0,0,0,0,0", 0);
    rc = oa_scene_gles_open_window(&s, c->var.xres, c->var.yres);
    pthread_mutex_lock(&c->egl_mu);
    c->egl_open_rc = rc;
    c->egl_started = 1;
    pthread_cond_signal(&c->egl_done_cv);
    pthread_mutex_unlock(&c->egl_mu);
    if (rc != 0) {
        if (s && oa_scene_gles_close(&s) != 0)
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "egl: failed-open close retained handles");
        pthread_mutex_lock(&c->egl_mu);
        c->egl_thread_started = 0;
        pthread_mutex_unlock(&c->egl_mu);
        return NULL;
    }
    for (;;) {
        int video_only = 0;
        pthread_mutex_lock(&c->egl_mu);
        while (!c->egl_job_pending && !c->egl_quit && !video_pending_peek(c) &&
               !video_fading_peek(c))
            pthread_cond_wait(&c->egl_job_cv, &c->egl_mu);
        if (video_fading_peek(c) && !c->egl_job_pending && !video_pending_peek(c)) {
            /* Fade-out step: wake periodically to advance opacity. */
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 50000000L;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000L;
            }
            pthread_cond_timedwait(&c->egl_job_cv, &c->egl_mu, &ts);
            if (!c->egl_job_pending && !c->egl_quit && !video_pending_peek(c))
                video_only = 1;
        }
        if (c->egl_quit) {
            pthread_mutex_unlock(&c->egl_mu);
            break;
        }
        if (!c->egl_job_pending && video_pending_peek(c))
            video_only = 1;
        int mode = c->egl_mode, type = c->egl_type;
        float p = c->egl_p;
        int dx0 = c->egl_dx0, dy0 = c->egl_dy0;
        int dw = c->egl_dx1 - c->egl_dx0, dh = c->egl_dy1 - c->egl_dy0;
        uint8_t *cap_px = c->egl_capture_pixels;
        size_t cap_size = c->egl_capture_size;
        unsigned seq = c->egl_job_seq;
        if (!video_only)
            c->egl_job_pending = 0;
        pthread_mutex_unlock(&c->egl_mu);

        size_t bytes = (size_t)c->scene_w * (size_t)c->scene_h * 4u;
        int jrc = 0;
        if (video_only) {
            /* Present with the retained scene FBO (count=0 reads no
             * comp quads, so recording on the loop thread is safe)
             * under the freshly uploaded video frame. */
            video_worker_upload(c, s);
            jrc = oa_scene_gles_render_quads(s, NULL, 0, 0, 1.0f, NULL, 0);
        } else if (mode == 1) {
            jrc = oa_scene_gles_render(s, c->scene, bytes, type, p, NULL, 0);
        } else if (mode == 2) {
            jrc = oa_scene_gles_upload(s, c->scene, bytes, (unsigned)dx0,
                                       (unsigned)dy0, (unsigned)dw, (unsigned)dh);
            if (!jrc)
                jrc = oa_scene_gles_render(s, NULL, 0, type, p, NULL, 0);
        } else if (mode == 3) {
            video_worker_upload(c, s);
            oa_scene_gles_set_mesh(s, c->comp_mesh_n ? c->comp_mesh : NULL, (int)c->comp_mesh_n);
            jrc = oa_scene_gles_render_quads(s, c->comp_quads, c->comp_n,
                                             type, p, NULL, 0);
            oa_scene_gles_set_mesh(s, NULL, 0);
        } else if (mode == 4) {
            /* Virtual framebuffer readback: render recorded quads
             * into the comp FBO and read pixels out; no swap, no
             * video layer, comp_front untouched (panel unchanged). */
            oa_scene_gles_set_mesh(s, c->comp_mesh_n ? c->comp_mesh : NULL, (int)c->comp_mesh_n);
            jrc = oa_scene_gles_render_quads_capture(s, c->comp_quads, c->comp_n, cap_px, cap_size);
            oa_scene_gles_set_mesh(s, NULL, 0);
        } else {
            jrc = oa_scene_gles_render(s, NULL, 0, type, p, NULL, 0);
        }
        if (!video_only) {
            pthread_mutex_lock(&c->egl_mu);
            c->egl_job_rc = jrc;
            c->egl_done_seq = seq;
            pthread_cond_signal(&c->egl_done_cv);
            pthread_mutex_unlock(&c->egl_mu);
        }
    }
    if (oa_scene_gles_close(&s) != 0)
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "egl: close failed, handles retained");
    pthread_mutex_lock(&c->egl_mu);
    c->egl_thread_started = 0;
    pthread_mutex_unlock(&c->egl_mu);
    return NULL;
}

static int egl_start(struct ctx *c)
{
    if (c->egl_on || c->egl_thread_started)
        return 0;
    if (strcmp(c->path, "/dev/fb1") || c->mirror || c->verify ||
        c->var.xres != 1920 || c->var.yres != 1080 ||
        c->var.xres_virtual != 1920 || c->var.yres_virtual != 2160 ||
        c->var.bits_per_pixel != 32) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "egl: skipped (fb1 profile mismatch or mirror/verify on)");
        return -1;
    }
    pthread_mutex_lock(&c->egl_mu);
    c->egl_started = 0;
    c->egl_open_rc = -1;
    c->egl_quit = 0;
    c->egl_job_pending = 0;
    c->egl_done_seq = c->egl_job_seq;
    c->egl_thread_started = 1;
    pthread_mutex_unlock(&c->egl_mu);
    if (pthread_create(&c->egl_thread, NULL, egl_worker_main, c) != 0) {
        pthread_mutex_lock(&c->egl_mu);
        c->egl_thread_started = 0;
        pthread_mutex_unlock(&c->egl_mu);
        c->api->log(c->api->priv, OA_LOG_WARN, "egl: worker create failed");
        return -1;
    }
    pthread_mutex_lock(&c->egl_mu);
    while (!c->egl_started)
        pthread_cond_wait(&c->egl_done_cv, &c->egl_mu);
    int rc = c->egl_open_rc;
    pthread_mutex_unlock(&c->egl_mu);
    if (rc != 0) {
        (void)pthread_join(c->egl_thread, NULL);
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "egl: open_window failed (%d), CPU present", rc);
        return -1;
    }
    c->egl_on = 1;
    c->egl_uploaded = 0;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "egl: Mali window present worker ready (%ux%u)",
                c->var.xres, c->var.yres);
    return 0;
}

static void egl_stop(struct ctx *c)
{
    pthread_t th;
    int started;
    pthread_mutex_lock(&c->egl_mu);
    started = c->egl_thread_started;
    if (started) {
        th = c->egl_thread;
        c->egl_quit = 1;
        pthread_cond_signal(&c->egl_job_cv);
    }
    pthread_mutex_unlock(&c->egl_mu);
    c->egl_on = 0;
    c->egl_uploaded = 0;
    if (started)
        (void)pthread_join(th, NULL); /* close runs on the worker */
}

static int egl_submit(struct ctx *c, int type, float p, int mode,
                      int x0, int y0, int x1, int y1)
{
    pthread_mutex_lock(&c->egl_mu);
    if (c->egl_job_pending || !c->egl_thread_started) {
        pthread_mutex_unlock(&c->egl_mu);
        return -EIO;
    }
    c->egl_mode = mode;
    c->egl_type = type;
    c->egl_p = p;
    c->egl_dx0 = x0; c->egl_dy0 = y0; c->egl_dx1 = x1; c->egl_dy1 = y1;
    unsigned seq = ++c->egl_job_seq;
    c->egl_job_pending = 1;
    pthread_cond_signal(&c->egl_job_cv);
    while (c->egl_done_seq != seq)
        pthread_cond_wait(&c->egl_done_cv, &c->egl_mu);
    int rc = c->egl_job_rc;
    pthread_mutex_unlock(&c->egl_mu);
    if (!rc && mode)
        c->egl_uploaded = 1;
    if (rc)
        c->egl_uploaded = 0;
    return rc;
}
/* Mode 3: replay recorded comp quads on the worker. The loop thread
 * is blocked in present() until completion, so comp_quads/arena stay
 * stable for the job (same contract as scene reads in modes 1/2). */
static int egl_submit_comp(struct ctx *c)
{
    pthread_mutex_lock(&c->egl_mu);
    if (c->egl_job_pending || !c->egl_thread_started) {
        pthread_mutex_unlock(&c->egl_mu);
        return -EIO;
    }
    c->egl_mode = 3;
    c->egl_type = c->fs_type;
    c->egl_p = c->fs_type > 0 ? c->fs_p : 1.0f;
    c->egl_dx0 = c->egl_dy0 = c->egl_dx1 = c->egl_dy1 = 0;
    unsigned seq = ++c->egl_job_seq;
    c->egl_job_pending = 1;
    pthread_cond_signal(&c->egl_job_cv);
    while (c->egl_done_seq != seq)
        pthread_cond_wait(&c->egl_done_cv, &c->egl_mu);
    int rc = c->egl_job_rc;
    pthread_mutex_unlock(&c->egl_mu);
    return rc;
}
/* Mode 4: capture the recorded comp canvas into caller RGBA without
 * presenting. Same blocked-loop-thread stability contract as mode 3;
 * unlike egl_submit it never touches egl_uploaded (no scene texture
 * upload/swap happens). */
static int egl_submit_capture(struct ctx *c, uint8_t *pixels, size_t size)
{
    pthread_mutex_lock(&c->egl_mu);
    if (c->egl_job_pending || !c->egl_thread_started) {
        pthread_mutex_unlock(&c->egl_mu);
        return -EIO;
    }
    c->egl_mode = 4;
    c->egl_type = 0;
    c->egl_p = 1.0f;
    c->egl_dx0 = c->egl_dy0 = c->egl_dx1 = c->egl_dy1 = 0;
    c->egl_capture_pixels = pixels;
    c->egl_capture_size = size;
    unsigned seq = ++c->egl_job_seq;
    c->egl_job_pending = 1;
    pthread_cond_signal(&c->egl_job_cv);
    while (c->egl_done_seq != seq)
        pthread_cond_wait(&c->egl_done_cv, &c->egl_mu);
    int rc = c->egl_job_rc;
    c->egl_capture_pixels = NULL;
    c->egl_capture_size = 0;
    pthread_mutex_unlock(&c->egl_mu);
    return rc;
}
#endif /* OA_DISPLAY_NO_PLAT (EGL worker) */

#ifndef OA_DISPLAY_NO_PLAT
/* ---- DRM/KMS present (display.renderer=drm) ---- */
extern int Hal_Video_Get_DrmDeviceId(int index);
struct drm_res_s {
    uint64_t fb_ptr, crtc_ptr, conn_ptr, enc_ptr;
    uint32_t count_fbs, count_crtcs, count_conns, count_encs;
    uint32_t min_w, max_w, min_h, max_h;
};
struct drm_planeres_s {
    uint64_t plane_ptr;
    uint32_t count_planes, min_w, max_w, min_h, max_h;
};
struct drm_plane_get {
    uint32_t plane_id, crtc_id, fb_id, possible_crtcs, gamma_size;
    uint32_t count_formats;
    uint64_t formats_ptr;
};
struct drm_create_dumb_s {
    uint32_t height, width, bpp, flags, handle, pitch;
    uint64_t size;
};
struct drm_ndal_mapoff {
    uint32_t handle, pad;
    uint64_t offset;
};
struct drm_fb_cmd2_49 {
    /* 4.9 uapi layout: fb_id FIRST, no modifier (verified against
     * linux-4.9.118 drm_mode.h; the modern fb_id-last layout EINVALs). */
    uint32_t fb_id;
    uint32_t width, height, pixel_format, flags;
    uint32_t handles[4], pitches[4], offsets[4];
};
struct drm_set_plane_s {
    uint32_t plane_id, crtc_id, fb_id, flags;
    uint32_t crtc_x, crtc_y, crtc_w, crtc_h;
    uint32_t src_x, src_y, src_w, src_h;
};
#define OA_DRM_IOC(nr, sz) _IOWR('d', nr, sz)

static int drm_setplane(struct ctx *c, uint32_t fb_id)
{
    struct drm_set_plane_s sp;
    memset(&sp, 0, sizeof sp);
    sp.plane_id = (uint32_t)c->drm_plane;
    sp.crtc_id = (uint32_t)c->drm_crtc;
    sp.fb_id = fb_id;
    /* Plane destination = source size for now: 3840x2160 dst from a
     * 1920x1080 source returns ENOSPC (scaler limit?) probed on-TV.
     * Full-panel scaling needs the 4096-wide dumb geometry. */
    sp.crtc_w = c->var.xres;
    sp.crtc_h = c->var.yres;
    sp.src_w = c->var.xres << 16;
    sp.src_h = c->var.yres << 16;
    return ioctl(c->drm_fd, OA_DRM_IOC(0xb7, struct drm_set_plane_s), &sp) == 0 ? 0 : -1;
}

static void drm_stop(struct ctx *c)
{
    struct drm_set_plane_s sp;
    if (!c->drm_on)
        return;
    memset(&sp, 0, sizeof sp);
    sp.plane_id = (uint32_t)c->drm_plane;
    sp.crtc_id = (uint32_t)c->drm_crtc;
    sp.fb_id = 0;
    (void)ioctl(c->drm_fd, OA_DRM_IOC(0xb7, struct drm_set_plane_s), &sp);
    c->drm_on = 0;
    /* drm_fd belongs to plat/libNDAL3 (master fd): do not close. */
}

/* Drop the KMS FBs and GEM handle after the plane is disabled, so a
 * reload does not leak FBs/handles from the shared GEM pool. */
static void drm_release(struct ctx *c)
{
    if (c->drm_fd < 0) {
        c->drm_fb[0] = c->drm_fb[1] = 0;
        c->drm_handle = 0;
        return;
    }
    for (int i = 0; i < 2; i++) {
        if (c->drm_fb[i] && (i == 0 || c->drm_fb[i] != c->drm_fb[0])) {
            struct drm_rmfb_s { uint32_t fb_id; } rf = { c->drm_fb[i] };
            (void)ioctl(c->drm_fd, OA_DRM_IOC(0xaf, struct drm_rmfb_s), &rf);
        }
        c->drm_fb[i] = 0;
    }
    if (c->drm_handle) {
        struct drm_close_s { uint32_t handle, pad; } cl = { c->drm_handle, 0 };
        (void)ioctl(c->drm_fd, OA_DRM_IOC(0x09, struct drm_close_s), &cl);
        c->drm_handle = 0;
    }
}

static int drm_start(struct ctx *c)
{
    struct drm_res_s r;
    struct drm_planeres_s pr;
    struct drm_create_dumb_s cd;
    struct drm_ndal_mapoff mo;
    struct drm_fb_cmd2_49 fb;
    uint32_t *ids = NULL, *pids = NULL, *fmts = NULL;
    uint32_t i, fourcc = 0;
    struct { int plane, crtc, has_ar, has_xr; } cand[16];
    int ncand = 0;
    int fd = Hal_Video_Get_DrmDeviceId(0);
    void *map;
    if (fd < 0) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "drm: no DRM device id (plat.drm_init=1 required)");
        return -1;
    }
    c->drm_fd = fd;
    if (c->dummap_fd < 0) {
        c->dummap_fd = open("/dev/oa-dummap", O_RDWR | O_CLOEXEC);
        if (c->dummap_fd < 0)
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "drm: /dev/oa-dummap unavailable (%s); dumb mmap needs module",
                        strerror(errno));
    }
    memset(&r, 0, sizeof r);
    if (ioctl(fd, OA_DRM_IOC(0xa0, struct drm_res_s), &r) < 0 || !r.count_crtcs) {
        c->api->log(c->api->priv, OA_LOG_WARN, "drm: getresources failed");
        return -1;
    }
    /* Pass 2 must provide every array the pass-1 counts promise, or
     * the kernel EFAULTs copying into the NULL pointers. */
    {
        uint32_t *fb_ids = malloc((r.count_fbs + 1) * sizeof(uint32_t));
        uint32_t *conn_ids = malloc((r.count_conns + 1) * sizeof(uint32_t));
        uint32_t *enc_ids = malloc((r.count_encs + 1) * sizeof(uint32_t));
        ids = malloc((r.count_crtcs + 1) * sizeof(uint32_t));
        if (!fb_ids || !conn_ids || !enc_ids || !ids) {
            free(fb_ids); free(conn_ids); free(enc_ids); free(ids);
            return -1;
        }
        r.fb_ptr = (uint64_t)(uintptr_t)fb_ids;
        r.crtc_ptr = (uint64_t)(uintptr_t)ids;
        r.conn_ptr = (uint64_t)(uintptr_t)conn_ids;
        r.enc_ptr = (uint64_t)(uintptr_t)enc_ids;
        if (ioctl(fd, OA_DRM_IOC(0xa0, struct drm_res_s), &r) < 0) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "drm: getresources pass2 failed (%s)", strerror(errno));
            free(fb_ids); free(conn_ids); free(enc_ids); free(ids);
            return -1;
        }
        free(fb_ids); free(conn_ids); free(enc_ids);
    }
    c->drm_crtc = (int)ids[0];
    free(ids);
    memset(&pr, 0, sizeof pr);
    if (ioctl(fd, OA_DRM_IOC(0xb5, struct drm_planeres_s), &pr) < 0 || !pr.count_planes) {
        c->api->log(c->api->priv, OA_LOG_WARN, "drm: getplaneresources failed");
        return -1;
    }
    pids = malloc((pr.count_planes + 1) * sizeof(uint32_t));
    if (!pids)
        return -1;
    pr.plane_ptr = (uint64_t)(uintptr_t)pids;
    if (ioctl(fd, OA_DRM_IOC(0xb5, struct drm_planeres_s), &pr) < 0) {
        free(pids);
        return -1;
    }
    c->drm_plane = -1;
    for (i = 0; i < pr.count_planes; i++) {
        struct drm_plane_get pl;
        uint32_t j;
        int has_ar = 0, has_xr = 0;
        memset(&pl, 0, sizeof pl);
        pl.plane_id = pids[i];
        if (ioctl(fd, OA_DRM_IOC(0xb6, struct drm_plane_get), &pl) < 0)
            continue;
        if (!(pl.possible_crtcs & 1u))
            continue;
        fmts = malloc((pl.count_formats + 1) * sizeof(uint32_t));
        if (!fmts)
            continue;
        pl.formats_ptr = (uint64_t)(uintptr_t)fmts;
        if (ioctl(fd, OA_DRM_IOC(0xb6, struct drm_plane_get), &pl) < 0) {
            free(fmts);
            fmts = NULL;
            continue;
        }
        for (j = 0; j < pl.count_formats; j++) {
            if (fmts[j] == 0x34325241u) /* AR24 */
                has_ar = 1;
            if (fmts[j] == 0x34325258u) /* XR24 */
                has_xr = 1;
        }
        free(fmts);
        fmts = NULL;
        if ((has_ar || has_xr) && ncand < 16) {
            cand[ncand].plane = (int)pids[i];
            cand[ncand].crtc = (int)pl.crtc_id;
            cand[ncand].has_ar = has_ar;
            cand[ncand].has_xr = has_xr;
            ncand++;
        }
    }
    free(pids);
    if (!ncand) {
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "drm: no ARGB/XRGB plane found");
        return -1;
    }
    /* Prefer XR24 (vendor create_fb uses it; AR24 planes ENOSPC at
     * SETPLANE probed on-TV); plane 55 is tried first at SETPLANE. */
    fourcc = 0x34325241u;
    for (i = 0; i < (uint32_t)ncand; i++)
        if (cand[i].has_xr)
            fourcc = 0x34325258u;
    c->drm_noalpha = (fourcc == 0x34325258u);
    /* Allocation ladder (probed on-TV): dumb ADDFB2 EINVALs from a
     * non-master process (may be master-gated; vendor create_fb runs
     * as master) and dumb mmap via NDAL map-off EINVALs; NDAL GEMs
     * mmap but ADDFB2 EINVALs at pitches 7680/8192. As master, try
     * alloc -> ADDFB2 -> mmap per attempt, closing handles on
     * failure (the GEM pool leaks otherwise). */
    {
        struct drm_close_s { uint32_t handle, pad; };
        struct drm_rmfb_s { uint32_t fb_id; };
        static const struct { int ndal; uint32_t w, h, pitch; } tries[] = {
            { 0, 4096, 2304, 0 }, /* vendor create_fb geometry */
            { 0, 4096, 2160, 0 },
            { 1, 1920, 1080, 8192 },
            { 1, 1920, 2160, 8192 },
        };
        size_t ti;
        int ok = 0;
        map = MAP_FAILED;
        for (ti = 0; ti < sizeof tries / sizeof tries[0] && !ok; ti++) {
            uint32_t handle = 0, pitch = tries[ti].pitch;
            uint64_t size = 0;
            uint32_t fb_id = 0;
            const char *tag = tries[ti].ndal ? "ndal" : "dumb";
            if (tries[ti].ndal) {
                struct drm_ndal_alloc_s {
                    uint32_t size, pad, phys, handle;
                } al;
                memset(&al, 0, sizeof al);
                al.size = pitch * tries[ti].h;
                if (ioctl(fd, OA_DRM_IOC(0x40, struct drm_ndal_alloc_s), &al) < 0) {
                    c->api->log(c->api->priv, OA_LOG_WARN,
                                "drm: %s alloc %ux%u pitch=%u failed (%s)",
                                tag, tries[ti].w, tries[ti].h, pitch, strerror(errno));
                    continue;
                }
                handle = al.handle;
                size = al.size;
            } else {
                memset(&cd, 0, sizeof cd);
                cd.width = tries[ti].w;
                cd.height = tries[ti].h;
                cd.bpp = 32;
                if (ioctl(fd, OA_DRM_IOC(0xb2, struct drm_create_dumb_s), &cd) < 0) {
                    c->api->log(c->api->priv, OA_LOG_WARN,
                                "drm: %s alloc %ux%u failed (%s)",
                                tag, tries[ti].w, tries[ti].h, strerror(errno));
                    continue;
                }
                handle = cd.handle;
                pitch = cd.pitch;
                size = cd.size;
            }
            memset(&fb, 0, sizeof fb);
            fb.width = tries[ti].w;
            fb.height = tries[ti].h;
            fb.pixel_format = fourcc;
            fb.handles[0] = handle;
            fb.pitches[0] = pitch;
            fb.offsets[0] = 0;
            if (ioctl(fd, OA_DRM_IOC(0xb8, struct drm_fb_cmd2_49), &fb) < 0) {
                struct drm_close_s cl = { handle, 0 };
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "drm: %s addfb2 %ux%u pitch=%u failed (%s)",
                            tag, tries[ti].w, tries[ti].h, pitch, strerror(errno));
                (void)ioctl(fd, OA_DRM_IOC(0x09, struct drm_close_s), &cl);
                continue;
            }
            fb_id = fb.fb_id;
            {
                int placed = 0, pass, ci;
                for (pass = 0; pass < 2 && !placed; pass++) {
                    for (ci = 0; ci < ncand && !placed; ci++) {
                        int is55 = cand[ci].plane == 55;
                        if ((pass == 0) != is55)
                            continue;
                        if (fourcc == 0x34325241u ? !cand[ci].has_ar : !cand[ci].has_xr)
                            continue;
                        c->drm_plane = cand[ci].plane;
                        c->drm_crtc = cand[ci].crtc ? cand[ci].crtc : c->drm_crtc;
                        if (drm_setplane(c, fb_id) == 0) {
                            placed = 1;
                        } else {
                            c->api->log(c->api->priv, OA_LOG_WARN,
                                        "drm: %s setplane plane=%d crtc=%d failed (%s)",
                                        tag, c->drm_plane, c->drm_crtc, strerror(errno));
                        }
                    }
                }
                if (!placed) {
                    struct drm_close_s cl = { handle, 0 };
                    struct drm_rmfb_s rf = { fb_id };
                    (void)ioctl(fd, OA_DRM_IOC(0xaf, struct drm_rmfb_s), &rf);
                    (void)ioctl(fd, OA_DRM_IOC(0x09, struct drm_close_s), &cl);
                    continue;
                }
            }
            /* mmap variants: oa-dummap physical mapping for dumb GEMs
             * (the DRM driver never registers a usable dumb vma), then
             * NDAL map-off (works for NDAL GEMs), prime fd (dumb export),
             * handle<<PAGE_SHIFT (classic dumb mmap offset). */
            map = MAP_FAILED;
            if (!tries[ti].ndal && c->dummap_fd >= 0) {
                struct oa_dummap_phys dp;
                memset(&dp, 0, sizeof dp);
                dp.drm_fd = (uint32_t)fd;
                dp.handle = handle;
                dp.size = (uint32_t)size;
                if (ioctl(c->dummap_fd, OA_DUMMAP_IOC_PHYS, &dp) == 0 &&
                    dp.phys) {
                    map = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE,
                               MAP_SHARED, c->dummap_fd,
                               (off_t)(dp.phys & ~0xfffu));
                    if (map == MAP_FAILED)
                        c->api->log(c->api->priv, OA_LOG_WARN,
                                    "drm: oa-dummap phys=%08x size=%llu mmap failed (%s)",
                                    dp.phys, (unsigned long long)size,
                                    strerror(errno));
                }
            }
            memset(&mo, 0, sizeof mo);
            mo.handle = handle;
            if (map == MAP_FAILED &&
                ioctl(fd, OA_DRM_IOC(0xb3, struct drm_ndal_mapoff), &mo) == 0)
                map = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE,
                           MAP_SHARED, fd, (off_t)mo.offset);
            if (map == MAP_FAILED) {
                struct drm_prime_s { uint32_t handle, flags; int32_t pfd; } pf;
                memset(&pf, 0, sizeof pf);
                pf.handle = handle;
                if (ioctl(fd, OA_DRM_IOC(0x2d, struct drm_prime_s), &pf) == 0) {
                    map = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE,
                               MAP_SHARED, pf.pfd, 0);
                    close(pf.pfd);
                }
            }
            if (map == MAP_FAILED)
                map = mmap(NULL, (size_t)size, PROT_READ | PROT_WRITE,
                           MAP_SHARED, fd, (off_t)handle << 12);
            if (map == MAP_FAILED) {
                struct drm_close_s cl = { handle, 0 };
                struct drm_rmfb_s rf = { fb_id };
                c->api->log(c->api->priv, OA_LOG_WARN,
                            "drm: %s mmap %ux%u pitch=%u failed (%s)",
                            tag, tries[ti].w, tries[ti].h, pitch, strerror(errno));
                c->drm_on = 1;
                drm_stop(c); /* unplace the test FB from the plane */
                (void)ioctl(fd, OA_DRM_IOC(0xaf, struct drm_rmfb_s), &rf);
                (void)ioctl(fd, OA_DRM_IOC(0x09, struct drm_close_s), &cl);
                continue;
            }
            memset(&cd, 0, sizeof cd);
            cd.width = tries[ti].w;
            cd.height = tries[ti].h;
            cd.pitch = pitch;
            cd.size = size;
            cd.handle = handle;
            c->drm_fb[0] = fb_id;
            ok = 1;
        }
        if (!ok)
            return -1;
    }
    c->drm_fb_w = cd.width;
    c->drm_fb_h = cd.height;
    if (cd.height > c->var.yres) {
        fb.handles[0] = cd.handle;
        fb.pitches[0] = cd.pitch;
        fb.offsets[0] = cd.pitch * c->var.yres;
        fb.fb_id = 0;
        if (ioctl(fd, OA_DRM_IOC(0xb8, struct drm_fb_cmd2_49), &fb) < 0) {
            c->api->log(c->api->priv, OA_LOG_WARN, "drm: addfb2[1] failed (%s)",
                        strerror(errno));
            /* fb[0] is already on the plane: take it down and release. */
            c->drm_handle = cd.handle;
            c->drm_on = 1;
            drm_stop(c);
            drm_release(c);
            munmap(map, (size_t)cd.size);
            return -1;
        }
        c->drm_fb[1] = fb.fb_id;
    } else {
        c->drm_fb[1] = c->drm_fb[0];
    }
    c->drm_handle = cd.handle;
    c->drm_pitch = cd.pitch;
    /* Plane already placed by the ladder attempt; only take over
     * c->map/c->fix on success (caller keeps fbdev on failure). */
    c->drm_on = 1;
    c->map = map;
    c->maplen = (size_t)cd.size;
    c->fix.line_length = cd.pitch;
    c->frames = cd.height > c->var.yres ? 2 : 1;
    c->back = 0;
    c->pan = 1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "drm: KMS present ready plane=%d crtc=%d fourcc=%08x pitch=%u",
                c->drm_plane, c->drm_crtc, fourcc, cd.pitch);
    return 0;
}
#endif

/* Virtual framebuffer capture (display v5): replay the recorded
 * comp canvas on the EGL worker into the off-screen FBO and read it
 * back as top-down RGBA. Nothing is presented or swapped, so the
 * panel keeps showing the previously committed frame; the recorded
 * canvas is consumed exactly as present() consumes it. Requires the
 * running egl-comp worker (never lazy-starts EGL just to capture). */
static int render_memory(uint8_t *rgba, size_t size)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing || !c->map || !c->scene || !rgba) {
        errno = EINVAL;
        return -1;
    }
    if (c->scene_w <= 0 || c->scene_h <= 0 || size < (size_t)c->scene_w * (size_t)c->scene_h * 4u) {
        errno = EINVAL;
        return -1;
    }
#ifndef OA_DISPLAY_NO_PLAT
    if (c->comp_on && !c->comp_failed && !c->comp_cpu && c->egl_on && !c->drm_on &&
        !c->comp_overflow) {
        pthread_mutex_lock(&c->comp_mu);
        int erc = egl_submit_capture(c, rgba, size);
        if (erc == 0) {
            c->atlas_dirty = 0; /* worker uploaded the atlas */
            comp_reset(c);
            pthread_mutex_unlock(&c->comp_mu);
            return 0;
        }
        pthread_mutex_unlock(&c->comp_mu);
        c->api->log(c->api->priv, OA_LOG_WARN, "render_to(MEMORY): worker render failed (%d)", erc);
        return -1;
    }
#endif
    return -1;
}

static int present(void){
    struct ctx *c = g_ctx;
    if (!c || c->closing || !c->map || !c->scene)
        return -1;
    if (c->plane_yielded)
        return 0; /* external presenter owns scanout (v6 yield) */

    int full = c->fs_type > 0;
    /* Rotating frames without mirroring would show stale pixels outside a
     * partial dirty rectangle, so force a full render in that mode. */
    if (c->pan && c->frames > 1 && !c->mirror)
        full = 1;
    int noop = !full && !c->dirty;
    int x0 = full ? 0 : noop ? 0 : c->dirty_x0;
    int y0 = full ? 0 : noop ? 0 : c->dirty_y0;
    int x1 = full ? (int)c->var.xres : noop ? (int)c->var.xres : c->dirty_x1;
    int y1 = full ? (int)c->var.yres : noop ? (int)c->var.yres : c->dirty_y1;
    size_t frame_bytes = (size_t)c->fix.line_length * c->var.yres;

#ifndef OA_DISPLAY_NO_PLAT
    if (c->egl_want && !c->egl_on && !c->egl_suppressed && !c->egl_failed &&
        !c->drm_on && !c->closing) {
        c->api->log(c->api->priv, OA_LOG_INFO, "lazy egl_start at present");
        if (egl_start(c) != 0)
            c->egl_failed = 1; /* CPU present path from here on */
    }
#endif
    if (c->comp_on && !c->comp_failed) {
        pthread_mutex_lock(&c->comp_mu);
        if (c->comp_n == 0 && c->comp_mesh_n == 0 && c->fs_type == 0 && !c->comp_overflow) {
            pthread_mutex_unlock(&c->comp_mu);
            return 0; /* nothing recorded: previous frame stands */
        }
#ifndef OA_DISPLAY_NO_PLAT
        if (!c->comp_cpu && c->egl_on && !c->drm_on && !c->closing && !c->comp_overflow) {
            uint64_t ct0 = c->profile ? monotonic_ms() : 0;
            int erc = egl_submit_comp(c);
            if (erc == 0) {
                c->dirty = 0;
                if (c->profile) {
                    uint64_t et = monotonic_ms() - ct0;
                    if (et > 100)
                        c->api->log(c->api->priv, OA_LOG_INFO,
                                    "present: comp %llums quads=%d",
                                    (unsigned long long)et, (int)c->comp_n);
                }
                c->atlas_dirty = 0; /* worker uploaded the atlas */
                comp_reset(c);
                pthread_mutex_unlock(&c->comp_mu);
                return 0;
            }
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "comp present failed (%d); disabling compositing, CPU fallback", erc);
            c->comp_failed = 1;
            egl_stop(c);
            c->egl_on = 0;
        }
#endif
        /* CPU replay: host builds, EGL off/failed, or record overflow. */
        comp_replay_cpu(c);
        comp_reset(c);
        c->comp_overflow = 0;
        pthread_mutex_unlock(&c->comp_mu);
        /* fall through to the scene present below */
    }
#ifndef OA_DISPLAY_NO_PLAT
    if (c->egl_on && !c->drm_on && !c->closing) {
        if (noop)
            return 0; /* frame already on screen */
        /* The pan-forced `full` above is for the CPU fbdev flip path.
         * EGL presents by swap, not pan: after the first upload only
         * the dirty rectangle needs re-uploading (mode 2), instead
         * of a full 1920x1080 texture upload on every keypress. */
        if (c->egl_uploaded && !c->dirty && c->fs_type == 0)
            return 0; /* frame already on screen */
        uint64_t et0 = c->profile ? monotonic_ms() : 0;
        int upload_needed = !c->egl_uploaded || c->dirty;
        int mode = 0;
        int dx0 = 0, dy0 = 0, dx1 = (int)c->var.xres, dy1 = (int)c->var.yres;
        if (upload_needed) {
            mode = !c->egl_uploaded ? 1 : 2;
            if (mode == 2) {
                dx0 = c->dirty_x0; dy0 = c->dirty_y0;
                dx1 = c->dirty_x1; dy1 = c->dirty_y1;
            }
        }
        (void)full;
        int erc = egl_submit(c, c->fs_type, c->fs_type > 0 ? c->fs_p : 1.0f,
                             mode, dx0, dy0, dx1, dy1);
        if (erc == 0) {
            c->dirty = 0;
            if (c->profile) {
                uint64_t et = monotonic_ms() - et0;
                if (et > 100)
                    c->api->log(c->api->priv, OA_LOG_INFO,
                                "present: egl %llums type=%d mode=%d",
                                (unsigned long long)et, c->fs_type, mode);
            }
            return 0;
        }
        c->api->log(c->api->priv, OA_LOG_WARN,
                    "egl present failed (%d); disabling EGL, CPU fallback", erc);
        egl_stop(c);
        c->egl_on = 0;
        /* fall through to the CPU present below */
    }
#endif

    uint64_t t0 = c->profile ? monotonic_ms() : 0;
    if (!noop) {
        if (c->fs_type > 0 && c->fs_p == 0.0f)
            memset(c->map + (size_t)c->back * c->var.yres * c->fix.line_length,
                   0, (size_t)c->var.yres * c->fix.line_length);
        else if (c->fs_type > 0 && c->fs_p > 0.0f && c->fs_p < 1.0f)
            warp_scene(c);
        else
            scene_to_fb_rect(c, x0, y0, x1, y1);
    }
    uint64_t t1 = c->profile ? monotonic_ms() : 0;

    /* Mirror the rendered rectangle into every frame of the layer.
     *
     * The vendor's DirectFB also owns this layer and flips its own two buffers, so a single
     * frame of ours alternates with a frame of theirs — visible as a one-frame flash. Filling
     * both halves means whichever frame gets scanned out is ours, and the image stays put
     * until aurora repaints. A takeover with stock stopped sets display.mirror=0; the active
     * frame and its dirty rows are then the only work.
     */
    if (!noop && c->mirror && c->frames > 1) {
        size_t span = (size_t)(x1 - x0) * 4u;
        for (int y = y0; y < y1; y++) {
            uint8_t *src = c->map + (size_t)c->back * frame_bytes +
                           (size_t)y * c->fix.line_length + (size_t)x0 * 4u;
            for (unsigned f = 0; f < c->frames; f++)
                if (f != c->back)
                    memcpy(c->map + (size_t)f * frame_bytes +
                           (size_t)y * c->fix.line_length + (size_t)x0 * 4u, src, span);
        }
    }
    uint64_t t2 = c->profile ? monotonic_ms() : 0;

    /* Push the rendered rows out before flipping. Sync only page-rounded dirty
     * ranges (and every mirrored frame), not the whole 16.5 MB mapping. */
    long ps = sysconf(_SC_PAGESIZE);
    size_t page = ps > 0 ? (size_t)ps : 4096u;
    unsigned first_frame = noop ? c->back : c->mirror ? 0 : c->back;
    unsigned last_frame = noop ? c->back : c->mirror ? c->frames - 1 : c->back;
    for (unsigned f = first_frame; f <= last_frame; f++) {
        size_t start = (size_t)f * frame_bytes + (size_t)y0 * c->fix.line_length +
                       (size_t)x0 * 4u;
        size_t end = (size_t)f * frame_bytes + (size_t)(y1 - 1) * c->fix.line_length +
                     (size_t)x1 * 4u;
        start &= ~(page - 1u);
        end = (end + page - 1u) & ~(page - 1u);
        if (end > c->maplen) end = c->maplen;
        if (msync(c->map + start, end - start, MS_SYNC) != 0)
            return -1;
    }
    uint64_t t3 = c->profile ? monotonic_ms() : 0;

    /* NVTGA_OSD_UpdateRegion/FlipRegion always commit through FBIOPAN_DISPLAY.
     * The kernel's _ker_osd_fb_PanDisplay binds the physical buffer and calls
     * pfUpdateEnable. This is needed even without buffer rotation (or with one
     * frame); msync alone does not follow the vendor presentation path. */
#ifndef OA_DISPLAY_NO_PLAT
    if (c->drm_on) {
        if (drm_setplane(c, c->drm_fb[c->back]) != 0)
            return -1;
    } else
#endif
    {
        struct fb_var_screeninfo v = c->var;
        v.yoffset = c->back * c->var.yres;
        if (ioctl(c->fd, FBIOPAN_DISPLAY, &v) != 0)
            return -1;
        c->var.yoffset = v.yoffset;
    }
    if (c->pan && c->frames > 1)
        c->back = (c->back + 1) % c->frames;
    c->dirty = 0;
    /* Retain completed frames for UNIFORM_ONLY crossfades (CPU path). */
    if (c->fs_type == 0 || c->fs_p >= 1.0f) {
        size_t sbytes = (size_t)c->scene_w * (size_t)c->scene_h * 4u;
        if (!c->prev_scene)
            c->prev_scene = malloc(sbytes);
        if (c->prev_scene) {
            memcpy(c->prev_scene, c->scene, sbytes);
            c->prev_valid = 1;
        }
    }
    if (c->profile) {
        uint64_t t4 = monotonic_ms();
        /* Only slow presents log: at 1 Hz idle presents this otherwise
         * spams one INFO line per frame at display.profile=1. */
        if (t4 - t0 > 100)
            c->api->log(c->api->priv, OA_LOG_INFO,
                        "present: scene=%llums mirror=%llums sync=%llums pan=%llums mirror=%d rect=%d,%d %dx%d",
                        (unsigned long long)(t1-t0), (unsigned long long)(t2-t1),
                        (unsigned long long)(t3-t2), (unsigned long long)(t4-t3),
                        c->mirror, x0, y0, x1 - x0, y1 - y0);
    }
    return 0;
}

/* Generalized render target (v5): PANEL is present(); MEMORY is the
 * virtual-framebuffer capture above, without scanout. */
static int render_to(int target, uint8_t *rgba, size_t size)
{
    switch (target) {
        case OA_DISP_TARGET_PANEL:
            return present();
        case OA_DISP_TARGET_MEMORY:
            return render_memory(rgba, size);
        default:
            errno = EINVAL;
            return -1;
    }
}

static int info(int *w, int *h, int *bpp, int *frames)
{
    if (!g_ctx || g_ctx->closing)
        return -1;
    if (w) *w = (int)g_ctx->var.xres;
    if (h) *h = (int)g_ctx->var.yres;
    if (bpp) *bpp = g_ctx->var.bits_per_pixel;
    if (frames) *frames = (int)g_ctx->frames;
    return 0;
}

/* Runtime present-path toggle (v3): mode 0 stops the EGL worker
 * (CPU presents take over; present() already falls back per-frame
 * on EGL failure, and egl_submit re-checks thread state under
 * egl_mu, so a concurrent present degrades cleanly). Mode 1
 * restarts the worker only when display.renderer=egl opted in at
 * start. Called from the intro player thread, not the loop. */
static int set_renderer(int mode)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing)
        return -1;
    (void)mode; /* unused only under OA_DISPLAY_NO_PLAT (test stub) */
#ifndef OA_DISPLAY_NO_PLAT
    if (mode == 0) {
        c->egl_suppressed = 1;
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "set_renderer cpu (egl_on=%d)", c->egl_on);
        if (c->egl_on)
            egl_stop(c);
        return 0;
    }
    if (mode == 1) {
        if (c->drm_on) {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "set_renderer egl refused (drm present active)");
            return -1;
        }
        c->egl_suppressed = 0;
        c->egl_failed = 0;
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "set_renderer egl (want=%d egl_on=%d)",
                    c->egl_want, c->egl_on);
        if (!c->egl_want || c->egl_on)
            return 0;
        return egl_start(c);
    }
#endif
    return -1;
}

/* v6 panel yield: unbind our DRM plane so an external presenter
 * (stock Cobalt via Mali EGL fbdev window) owns fb1 scanout.
 * GEMs/FBs stay allocated for reclaim; present() is suppressed
 * while yielded. Idempotent. (Outside the OA_DISPLAY_NO_PLAT
 * region: test fixtures compile the guard out but link g_iface.) */
static int yield_plane(void)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing)
        return -1;
    if (c->plane_yielded)
        return 0;
    c->drm_was_on = c->drm_on;
#ifndef OA_DISPLAY_NO_PLAT
    drm_stop(c);
#endif
    c->plane_yielded = 1;
    return 0;
}

static int reclaim_plane(void)
{
    struct ctx *c = g_ctx;
    if (!c || c->closing)
        return -1;
    if (!c->plane_yielded)
        return 0;
    c->plane_yielded = 0;
#ifndef OA_DISPLAY_NO_PLAT
    if (c->drm_was_on && c->drm_fb[c->back]) {
        if (drm_setplane(c, c->drm_fb[c->back]) != 0)
            return -1;
        c->drm_on = 1;
    }
#endif
    return 0;
}

static const oa_display_iface g_iface = {
    .clear = clear,
    .fill = fill,
    .blit = blit,
    .blit_scaled = blit_scaled,
    .present = present,
    .info = info,
    .set_scene_transform = set_scene_transform,
    .set_renderer = set_renderer,
    .triangles = mesh_triangles,
    .render_to = render_to,
    .yield_plane = yield_plane,
    .reclaim_plane = reclaim_plane,
};
static const oa_display_alpha_iface alpha_iface = {clear_rgba};
static const oa_display_patch_iface patch_iface = {patch_fill_rgba};
static const oa_display_blend_iface blend_iface = {blend_fill_rgba};

/* ------------------------------------------------------------------- layer */

/* Set source dimensions and destination origin while preserving the driver's
 * source origin. The destination size is programmed from display.dst_width/
 * dst_height (default 3840x2160, the panel canvas): a cold boot can leave the
 * destination at the source size, which shows the 1920x1080 UI as a top-left
 * quadrant. Stock's region is [2]/[3]=1920x1080, [4]/[5]=0, [6]/[7]=3840x2160. */
static int set_region(struct ctx *c, unsigned w, unsigned h)
{
    /* Read-modify-write, as NVTGA_OSD_SetRegion does (libdirectfb_tdga,
     * 0x152b8; verified: ioctl 0x8020c86c reads 0x20 bytes, then
     * 0x4020c86b writes them):
     *   words 2/3 = source/window size, 4/5 = position on the OSD canvas,
     *   6/7 = destination size. Words 0/1 are left as the driver reports.
     * The vendor setter only writes 2/3; the cold-boot destination must be
     * programmed explicitly. */
    uint32_t reg[8];
    memset(reg, 0, sizeof reg);
    if (ioctl(c->fd, OSD_REG_RD, reg) != 0)
        return -1;
    uint32_t was[8];
    memcpy(was, reg, sizeof reg);
    reg[2] = w;
    reg[3] = h;
    reg[4] = 0;
    reg[5] = 0;
    reg[6] = c->dst_w;
    reg[7] = c->dst_h;
    int rc = ioctl(c->fd, OSD_REG_WR, reg) == 0 ? 0 : -1;
    c->api->log(c->api->priv, OA_LOG_INFO,
                "region: src %ux%u dst %ux%u was dst %ux%u pos %u,%u (%s)",
                w, h, c->dst_w, c->dst_h, was[6], was[7], was[4], was[5],
                rc == 0 ? "ok" : "refused");
    return rc;
}

/*
 * The vendor UI brings the display up before it touches /dev/fb*: Hal_Video_DrmInit(1) opens
 * /dev/dri/card0 (its own retry is only 5 s, so we wait for the node first), then does
 * info/framebuffer/KMS init, and only afterwards does it open fb1/fb0/fb2 (boot trace:
 * artifacts/protocol/oatrace-boot-2026-10-31.txt).
 *
 * Linked, not dlopen'd: aurora has libNDAL3.so and libNDAL_EX.so as NEEDED entries and the loader
 * resolves gs32Ndp_PQ_fd from EX by that order - the display module now links both the same way the
 * panel module links the PWM HAL (see VENDOR_MODULES in the Makefile). dlopen'ing NDAL3 without EX in
 * scope is what produced the earlier "undefined symbol" error.
 */
#if defined(OA_NO_VENDOR) || defined(OA_DISPLAY_NO_PLAT)
/* Host builds have no vendor HAL: keep the module loadable so the lifecycle tests still run. */
static void Hal_Video_Vpltio_Init(void) {}
static void Hal_Video_V4l2InfoInit(void) {}
static void Hal_Video_DrmShareMemCreate(void) {}
static void Hal_Video_DrmInit(int enable)
{
    (void)enable;
}
static int Hal_Video_Vpltio_SendCmd(int cmd, int a, void *buf, int b, int c, int d, int e, int f,
                                    int g)
{
    (void)cmd; (void)a; (void)buf; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g;
    return 0;
}
#else
extern void Hal_Video_Vpltio_Init(void);
extern void Hal_Video_V4l2InfoInit(void);
extern void Hal_Video_DrmShareMemCreate(void);
extern void Hal_Video_DrmInit(int enable);
extern int Hal_Video_Get_DrmDeviceId(int index);
extern int Hal_Video_Vpltio_SendCmd(int cmd, int a, void *buf, int b, int c, int d, int e, int f,
                                    int g);
#endif

static void drm_bringup(struct ctx *c)
{
    /* The vendor bring-up now lives in mod_plat (same order as PLAT_DRV_INI_Init) and display
     * requires that service, so this is off by default: running plat_common_init twice is not
     * something the vendor does. Kept behind a flag for isolating display problems. */
    if (c->api->config_get(c->api->priv, "display.drm_init", "0")[0] != '1')
        return;

    /* Vendor order, from aurora's plat_common_init("DVIF") @009247f8 - called from
     * PLAT_DRV_INI_Init after the audio Protect/Mixer/Proxy inits, and idempotent via a module-level
     * flag. Doing only Hal_Video_DrmInit(1) (what this module used to do) leaves vpltio/v4l2 and the
     * shared-memory pool uninitialised. These calls do not reproduce the separate
     * OSD surface allocation, buffer binding and enable sequence. */
    c->api->log(c->api->priv, OA_LOG_INFO, "drm_init: vpltio/v4l2/drm bring-up (DVIF)");
    Hal_Video_Vpltio_Init();
    Hal_Video_V4l2InfoInit();
    Hal_Video_DrmShareMemCreate();
    Hal_Video_DrmInit(1);

    int src = 1;                                 /* DVIF (SIF would be 0) */
    Hal_Video_Vpltio_SendCmd(0x302, 0, &src, 0, 0, 0, 0, 0, 0);
    c->api->log(c->api->priv, OA_LOG_INFO, "drm_init: done");
}

/* sysfs is the authority on whether a framebuffer exists: /proc/fb lists it and
 * /sys/class/graphics/fbN/dev holds its major:minor even when the /dev node has not been created
 * (devtmpfs/hotplug timing - mdev is only wired up by rc.local's active_usb()). So drive readiness
 * from sysfs and create the node ourselves if it is missing. Returns 1 when the fb is registered. */
static int fb_registered(const char *path)
{
    char name[96];
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    snprintf(name, sizeof name, "/sys/class/graphics/%s/dev", base);
    return access(name, R_OK) == 0;
}

#ifndef OA_DISPLAY_NO_PLAT
static int run_mdev_scan(void)
{
    char *const argv[] = { (char *)"/sbin/mdev", (char *)"-s", NULL };
    pid_t pid = -1;
    int rc = posix_spawn(&pid, "/sbin/mdev", NULL, NULL, argv, environ);
    if (rc) {
        errno = rc;
        return -1;
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR)
            return -1;
    }
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}
#endif

static int fb_make_node(struct ctx *c)
{
#ifdef OA_DISPLAY_NO_PLAT
    /* An already-initialized binding must not run global device discovery. */
    (void)c;errno=ENOENT;return -1;
#else
    /* rc.local sets hotplug to /sbin/mdev but leaves `mdev -s` commented out, so a framebuffer
     * registered before the hotplug helper was installed ends up with sysfs entries and no /dev
     * node - exactly the state seen in a takeover boot. mdev is the vendor's own mechanism for
     * populating /dev from sysfs, so use it instead of hand-rolling mknod. */
    if (run_mdev_scan() != 0)
        return -1;
    if (access(c->path, F_OK) != 0)
        return -1;
    c->api->log(c->api->priv, OA_LOG_INFO, "%s: created by mdev -s", c->path);
    return 0;
#endif
}

/* Cold-boot repair: the kernel driver registers fb1 even when its var has not
 * been mode-configured yet. The shipped template for fb1 is 1920x1080, two
 * frames, 32bpp (install_fpga.sh: size 1920x1080, buffers 2). Opt-in only;
 * a valid var is left untouched so takeover behavior does not change. */
static int cold_repair(struct ctx *c)
{
    if (!c->cold_init && !c->osd_reinit)
        return 0;
    int valid = c->var.xres && c->var.yres && c->var.bits_per_pixel == 32 &&
                c->fix.line_length;
    if (valid && !c->osd_reinit)
        return 0;

    struct fb_var_screeninfo v;
    memset(&v, 0, sizeof v);
    v.xres = c->cold_w;
    v.xres_virtual = c->cold_w;
    v.yres = c->cold_h;
    v.yres_virtual = c->cold_h * c->cold_frames;
    v.bits_per_pixel = 32;
    v.red.offset = 16;   v.red.length = 8;
    v.green.offset = 8;  v.green.length = 8;
    v.blue.offset = 0;   v.blue.length = 8;
    v.transp.offset = 24; v.transp.length = 8;
    v.activate = FB_ACTIVATE_NOW;
    v.yoffset = valid ? c->var.yoffset : 0;
    if (v.yoffset >= c->cold_h * c->cold_frames)
        v.yoffset = 0;
    if (ioctl(c->fd, FBIOPUT_VSCREENINFO, &v) != 0)
        return -1;
    if (ioctl(c->fd, FBIOGET_VSCREENINFO, &c->var) != 0 ||
        ioctl(c->fd, FBIOGET_FSCREENINFO, &c->fix) != 0)
        return -1;
    if (c->var.xres != c->cold_w || c->var.yres != c->cold_h ||
        c->var.bits_per_pixel != 32 || !c->fix.line_length)
        return -1;
    if (c->fix.line_length < c->var.xres * 4u ||
        (c->fix.line_length & 31u) != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "%s: rejected stride %u for %ux%u x32",
                    c->path, c->fix.line_length, c->var.xres, c->var.yres);
        return -1;
    }
    if (c->var.transp.offset != 24 || c->var.transp.length != 8) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "%s: rejected alpha field offset=%u length=%u",
                    c->path, c->var.transp.offset, c->var.transp.length);
        return -1;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "%s: %s set %ux%u x32, %u frame(s), stride %u, alpha %u/%u before first use",
                c->path, c->osd_reinit ? "osd reinit" : "cold repair",
                c->var.xres, c->var.yres, c->cold_frames, c->fix.line_length,
                c->var.transp.offset, c->var.transp.length);
    return 0;
}

/* Clear the framebuffer pages so no stale image can scan out across
 * a layer reopen or teardown: oa-splash dual-writes its wordmark
 * into both fb1 pages during the boot hold (rewritten every
 * 500 ms, so clearing here cannot hurt the boot splash), and a
 * page a present path never writes keeps that image indefinitely.
 * On reload the region resets to 1920x1080 dest (top-left
 * quadrant) until set_region runs — with cleared pages that shows
 * blank instead of the stale wordmark the owner saw on HDMI2
 * (2026-12-19). Suspend closes (keep_scene) stay opaque black to
 * cover the scaler (FBIOBLANK is EINVAL); stop/reopen clears are
 * transparent so a quadrant glitch shows the source through. */
static void fb_clear(struct ctx *c, int opaque)
{
    if (!c || !c->map || !c->maplen)
        return;
    memset(c->map, 0, c->maplen);
    if (opaque && c->var.bits_per_pixel == 32) {
        unsigned char *p = c->map;
        for (size_t i = 3; i < c->maplen; i += 4)
            p[i] = 255;
    }
    (void)msync(c->map, c->maplen, MS_SYNC);
}

static int open_layer(struct ctx *c)
{
    /* The fb devices are not necessarily there when the UI process starts (the boot hook runs
     * before the display driver has published them), so wait for the node instead of failing:
     * measured on the set, /dev/fb1 appears a moment after the hook starts. */
    int timeout_ms = atoi(c->api->config_get(c->api->priv, "display.open_timeout_ms", "60000"));
    int waited = 0;
    int made = 0;
    for (;;) {
        c->fd = open(c->path, O_RDWR);
        if (c->fd >= 0)
            break;
        int err = errno;
        struct stat st;
        int have = stat(c->path, &st) == 0;
        /* node missing but the framebuffer is registered -> create the node from sysfs */
        if (!made && !have && fb_registered(c->path)) {
            made = 1;
            if (fb_make_node(c) == 0)
                continue;
        }
        /* one line per second: is the node there, is the fb registered, what does open say, and -
         * because there are five OSD layers - which of the others exist right now */
        if (waited % 1000 == 0)
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "%s: open %s, node %s, fb %s, nodes present: %d%d%d%d%d (waited %d ms)",
                        c->path, strerror(err), have ? "ok" : "missing",
                        fb_registered(c->path) ? "registered" : "absent",
                        access("/dev/fb0", F_OK) == 0, access("/dev/fb1", F_OK) == 0,
                        access("/dev/fb2", F_OK) == 0, access("/dev/fb3", F_OK) == 0,
                        access("/dev/fb4", F_OK) == 0, waited);
        if (waited >= timeout_ms)
            return -1;
        usleep(200000);
        waited += 200;
    }
    if (waited)
        c->api->log(c->api->priv, OA_LOG_INFO, "%s: appeared after %d ms", c->path, waited);
    if (ioctl(c->fd, FBIOGET_VSCREENINFO, &c->var) != 0 ||
        ioctl(c->fd, FBIOGET_FSCREENINFO, &c->fix) != 0) {
        close(c->fd);
        c->fd = -1;
        return -1;
    }
    if (cold_repair(c) != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "%s: cold repair failed", c->path);
        close(c->fd);
        c->fd = -1;
        return -1;
    }
    c->frames = c->var.yres ? c->var.yres_virtual / c->var.yres : 1;
    if (c->frames == 0)
        c->frames = 1;
    c->back = c->var.yres ? c->var.yoffset / c->var.yres : 0;
    if (c->back >= c->frames)
        c->back = 0;
    if (c->pan && c->frames > 1)
        c->back = (c->back + 1) % c->frames;
    c->maplen = (size_t)c->fix.line_length * c->var.yres_virtual;
    c->map = mmap(NULL, c->maplen, PROT_READ | PROT_WRITE, MAP_SHARED, c->fd, 0);
    if (c->map == MAP_FAILED) {
        c->map = NULL;
        close(c->fd);
        c->fd = -1;
        return -1;
    }
    /* A resume reopen keeps the last scene: the vendor re-enables the OSD plane
     * and restores its first frame, so our fbdev equivalent recommits this
     * retained scene after mapping the new fd. A stop/reload still frees it. */
    int reuse = c->scene && c->scene_w == (int)c->var.xres &&
                c->scene_h == (int)c->var.yres;
    if (!reuse) {
        free(c->scene);
        c->scene = calloc((size_t)c->var.xres * (size_t)c->var.yres, 4);
    }
    c->scene_w = (int)c->var.xres;
    c->scene_h = (int)c->var.yres;
    c->scene_opaque = 0;
    c->dirty = 0;
    if (!c->scene) {
        munmap(c->map, c->maplen);
        c->map = NULL;
        close(c->fd);
        c->fd = -1;
        return -1;
    }
#ifndef OA_DISPLAY_NO_PLAT
    if (c->drm_want) {
        void *fb_map = c->map;
        size_t fb_maplen = c->maplen;
        if (drm_start(c) == 0) {
            /* GEM mapping replaced the fbdev mapping; the fb fd stays
             * open for var/snapshot ioctls. */
            munmap(fb_map, fb_maplen);
        } else {
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "drm: KMS present unavailable, fbdev fallback");
            if (c->dummap_fd >= 0) {
                close(c->dummap_fd);
                c->dummap_fd = -1;
            }
        }
    }
#endif
    fb_clear(c, 0);
    return 0;
}

static int restore_snapshot(struct ctx *c)
{
    if (!c->snapshot_active) return 0;
    int rc = oa_fb_snapshot_restore(c->fd, &c->snapshot);
    if (rc) return rc; /* retain snapshot and fd for a later attempt */
    oa_fb_snapshot_free(&c->snapshot);
    c->snapshot_active = 0;
    return 0;
}

static int close_layer(struct ctx *c, int keep_scene)
{
#ifndef OA_DISPLAY_NO_PLAT
    drm_stop(c); /* disable our KMS plane before unmapping its GEM */
    drm_release(c); /* drop FBs and GEM handle after the plane is off */
#endif
    if (!keep_scene) {
        free(c->scene);
        c->scene = NULL;
        c->scene_w = c->scene_h = 0;
    }
    if (c->map) {
        fb_clear(c, keep_scene);
        if (munmap(c->map, c->maplen)) return -(errno ? errno : EIO);
        c->map = NULL;
    }
    if (c->dummap_fd >= 0) {
        close(c->dummap_fd);
        c->dummap_fd = -1;
    }
    if (c->fd >= 0) {
        int fd = c->fd;
        c->fd = -1;
        /* Linux close consumes the descriptor even on a final-close error. */
        if (close(fd)) return -(errno ? errno : EIO);
    }
    return 0;
}

/* Snapshot restore/retry is openaurora's temporary-binding/reload policy,
 * not the vendor TDGA RemoveRegion (a no-op), pool unmap or kernel PMI resume.
 * Only this worker accesses mutable layer/snapshot state while closing.
 * The loop reads it again only after actual join (including TLS destruction).
 * No host API is called from the worker. */
static void *cleanup_worker(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_delay_ms) {
        const struct timespec pause = {
            .tv_sec = c->cleanup_delay_ms / 1000u,
            .tv_nsec = (long)(c->cleanup_delay_ms % 1000u) * 1000000L
        };
        (void)nanosleep(&pause, NULL);
    }
#ifndef OA_DISPLAY_NO_PLAT
    egl_stop(c); /* EGL owns scanout until joined; then fb restore */
#endif
    c->api->log(c->api->priv, OA_LOG_INFO, "cleanup: worker past egl_stop");
    c->cleanup_result = restore_snapshot(c);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "cleanup: restore_snapshot rc=%d", c->cleanup_result);
    if (!c->cleanup_result) c->cleanup_result = close_layer(c, 0);
    c->api->log(c->api->priv, OA_LOG_INFO,
                "cleanup: close_layer rc=%d", c->cleanup_result);
    return NULL;
}

/* A pan ioctl return is not scanout proof. When display.verify_scanout=1,
 * re-read the driver's live var/region/MAU after a first frame and require the
 * state we asked for: the committed yoffset, our window size/origin, and an
 * unchanged MAU. This does not prove the panel showed the frame; it catches a
 * driver that ignored the pan/region request. */
static int verify_scanout(struct ctx *c, const char *where)
{
    if (!c->verify || c->drm_on) return 0; /* KMS plane: no fbdev scanout to verify */
    struct fb_var_screeninfo v;
    if (ioctl(c->fd, FBIOGET_VSCREENINFO, &v) != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "%s: scanout var read failed: %s", c->path, strerror(errno));
        return -1;
    }
    uint32_t reg[8] = {0};
    int region_ok = 1;
    if (c->want_region) {
        if (ioctl(c->fd, OSD_REG_RD, reg) != 0) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                        "%s: scanout region read failed: %s", c->path, strerror(errno));
            return -1;
        }
        region_ok = reg[2] == c->var.xres && reg[3] == c->var.yres &&
                    reg[4] == 0 && reg[5] == 0;
    }
    uint32_t mau = 0;
    int mau_ok = 1;
    if (c->snapshot_active) {
        if (ioctl(c->fd, OA_FB_MAU_RD, &mau) != 0) mau_ok = 0;
        else if (mau != c->snapshot.mau) mau_ok = 0;
    }
    int offset_ok = v.yoffset == c->var.yoffset;
    if (!offset_ok || !region_ok || !mau_ok) {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "%s: scanout mismatch at %s: yoffset %u (want %u), "
                    "region %ux%u at %u,%u (want %ux%u at 0,0), mau %u (want %u)",
                    c->path, where, v.yoffset, c->var.yoffset,
                    reg[2], reg[3], reg[4], reg[5],
                    c->var.xres, c->var.yres, mau, c->snapshot.mau);
        return -1;
    }
    c->api->log(c->api->priv, OA_LOG_INFO,
                "%s: scanout verified at %s: yoffset %u region %ux%u at %u,%u mau %u",
                c->path, where, v.yoffset, reg[2], reg[3], reg[4], reg[5], mau);
    return 0;
}

static uint64_t monotonic_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
    return (uint64_t)t.tv_sec * 1000 + (uint64_t)t.tv_nsec / 1000000;
}

static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c) return 0;
    c->closing = 1;
    /* Every draw/info entry point checks closing while the worker restores
     * and closes the layer; m_stop unpublishes after the worker joins. */
    /* Check running before inspecting fields that the worker may modify. */
    if (c->cleanup_running) {
        int rc = pthread_tryjoin_np(c->cleanup_thread, NULL);
        if (rc) return -rc; /* retain code, ctx, fd and snapshot on join error */
        c->cleanup_running = 0;
        if (c->cleanup_result) {
            c->api->log(c->api->priv, OA_LOG_ERROR, "%s: cleanup pending: %s",
                c->path, strerror(-c->cleanup_result));
            c->retry_after = monotonic_ms() + 250;
            return c->cleanup_result;
        }
    }
    if (c->fd < 0 && !c->map && !c->snapshot_active) {
        /* A successfully suspended instance has no layer to restore or close;
         * only the retained first-post-wake scene remains. Freeing heap is not
         * fallible device work, so this gate completes synchronously. */
        free(c->scene);
        c->scene = NULL;
        c->scene_w = c->scene_h = 0;
        return 0;
    }
    if (monotonic_ms() < c->retry_after) return -EAGAIN;
    int rc = pthread_create(&c->cleanup_thread, NULL, cleanup_worker, c);
    if (rc) return -rc;
    c->api->log(c->api->priv, OA_LOG_INFO, "cleanup: worker spawned");
    c->cleanup_running = 1;
    return -EAGAIN;
}

/* ---------------------------------------------------------------- module */

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->size < sizeof(oa_host_api) || api->abi != OA_ABI_VERSION)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    c->fd = -1;
    c->dummap_fd = -1;
    pthread_mutex_init(&c->comp_mu, NULL);
#ifndef OA_DISPLAY_NO_PLAT
    pthread_mutex_init(&c->egl_mu, NULL);
    pthread_cond_init(&c->egl_job_cv, NULL);
    pthread_cond_init(&c->egl_done_cv, NULL);
#endif
    snprintf(c->path, sizeof c->path, "%s", "/dev/fb1");
    *out = c;
    g_ctx = c;
    return 0;
}

static int m_start(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_running || (c->closing && c->fd >= 0)) return -EBUSY;
    c->closing = 0;
    long delay = atol(c->api->config_get(c->api->priv,
                                         "display.cleanup_delay_ms", "0"));
    c->cleanup_delay_ms = delay > 0 ? (unsigned)delay : 0;
#ifdef OA_DISPLAY_NO_PLAT
    if (c->api->config_get(c->api->priv,"display.drm_init","0")[0]=='1') {
        c->api->log(c->api->priv,OA_LOG_ERROR,"display_fb cannot initialize platform HAL");
        errno=ENOTSUP;return -1;
    }
#endif
    const char *dev = c->api->config_get(c->api->priv, "display.fb", "/dev/fb1");
    snprintf(c->path, sizeof c->path, "%s", dev);

    int want_region = c->api->config_get(c->api->priv, "display.set_region", "1")[0] == '1';
    c->want_region = want_region;
    c->mirror = c->api->config_get(c->api->priv, "display.mirror", "1")[0] == '1';
    c->verify = c->api->config_get(c->api->priv, "display.verify_scanout", "0")[0] == '1';
    c->profile = c->api->config_get(c->api->priv, "display.profile", "0")[0] == '1';
    {
        const char *renderer = c->api->config_get(c->api->priv,
                                                  "display.renderer", "cpu");
        c->comp_on = !strcmp(renderer, "egl-comp");
        c->comp_cpu = c->api->config_get(c->api->priv,
                                         "display.comp_cpu", "0")[0] == '1';
        c->egl_want = !strcmp(renderer, "egl") || c->comp_on;
        c->drm_want = !strcmp(renderer, "drm");
    }
#ifndef OA_DISPLAY_NO_PLAT
    /* Not suppressed by default: the intro's plane-commit ioctl
     * faults after the EGL worker has been stopped, so playback
     * runs alongside EGL presents instead (probed on-TV). */
#endif
    c->cold_init = c->api->config_get(c->api->priv, "display.cold_init", "0")[0] == '1';
    c->osd_reinit = c->api->config_get(c->api->priv, "display.osd_reinit", "0")[0] == '1';
    c->cold_w = (unsigned)atoi(c->api->config_get(c->api->priv, "display.cold_width", "1920"));
    c->cold_h = (unsigned)atoi(c->api->config_get(c->api->priv, "display.cold_height", "1080"));
    c->cold_frames = (unsigned)atoi(c->api->config_get(c->api->priv, "display.cold_frames", "2"));
    if (!c->cold_w || c->cold_w > 4096) c->cold_w = 1920;
    if (!c->cold_h || c->cold_h > 4096) c->cold_h = 1080;
    if (!c->cold_frames || c->cold_frames > 8) c->cold_frames = 2;
    c->dst_w = (unsigned)atoi(c->api->config_get(c->api->priv, "display.dst_width", "3840"));
    c->dst_h = (unsigned)atoi(c->api->config_get(c->api->priv, "display.dst_height", "2160"));
    if (!c->dst_w || c->dst_w > 8192) c->dst_w = 3840;
    if (!c->dst_h || c->dst_h > 8192) c->dst_h = 2160;
    c->pan = c->api->config_get(c->api->priv, "display.pan", want_region ? "0" : "1")[0] == '1';

    drm_bringup(c);

    if (open_layer(c) != 0) {
        c->api->log(c->api->priv, OA_LOG_ERROR, "%s: cannot open layer", c->path);
        return -1;
    }
    c->api->log(c->api->priv, OA_LOG_INFO, "%s: %ux%u %ubpp, %u frame(s), back=%u", c->path,
                c->var.xres, c->var.yres, c->var.bits_per_pixel, c->frames, c->back);

    if (c->api->config_get(c->api->priv, "display.restore_snapshot", "0")[0] == '1') {
        int rc = oa_fb_snapshot_save(c->fd, &c->snapshot);
        if (rc) {
            c->api->log(c->api->priv, OA_LOG_ERROR,
                "%s: full snapshot failed: %s", c->path, strerror(-rc));
            (void)close_layer(c, 0);
            return -1;
        }
        c->snapshot_active = 1;
        c->api->log(c->api->priv, OA_LOG_INFO,
            "%s: full snapshot saved (%u bytes, mau %u)", c->path,
            c->snapshot.fix.smem_len, c->snapshot.mau);
    }

    /* Rotation is configurable; present() still commits with the vendor ioctl
     * when rotation is disabled. Region words 0/1 retain the current source origin. */
    if (want_region) {
        int rc = set_region(c, c->var.xres, c->var.yres);
        c->api->log(c->api->priv, rc == 0 ? OA_LOG_INFO : OA_LOG_WARN,
                    "region -> %ux%u (%s)", c->var.xres, c->var.yres, rc == 0 ? "ok" : "refused");
    }

    /* EGL worker starts lazily on the first unsuppressed present
     * (see present()): starting it here poisons the DRM plane
     * state the wallpaper intro needs before it can play. */
    if (c->api->publish(c->api->priv, OA_SVC_DISPLAY, 6, &g_iface)) {
        return -1;
    }
    if (c->api->publish(c->api->priv, OA_SVC_DISPLAY_ALPHA, 1, &alpha_iface)) {
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY);
        return -1;
    }
    if (c->api->publish(c->api->priv, OA_SVC_DISPLAY_PATCH, 1, &patch_iface)) {
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_ALPHA);
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY);
        return -1;
    }
    if (c->api->publish(c->api->priv, OA_SVC_DISPLAY_BLEND, 1, &blend_iface)) {
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_PATCH);
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_ALPHA);
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY);
        return -1;
    }
    if (c->api->publish(c->api->priv, OA_SVC_DISPLAY_GLYPHS, 1, &glyphs_iface)) {
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_BLEND);
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_PATCH);
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_ALPHA);
        c->api->unpublish(c->api->priv, OA_SVC_DISPLAY);
        return -1;
    }
    /* optional self-test: a colour band or full-screen bars, so "does the
     * layer actually show" is one command away */
    const char *test = c->api->config_get(c->api->priv, "display.test", "0");
    if (test[0] == '1') {
        fill_rect(c, 0, 0, (int)c->var.xres, (int)c->var.yres / 8, 255, 0, 255);
        present();
        c->api->log(c->api->priv, OA_LOG_INFO, "self-test: magenta band painted");
        if (verify_scanout(c, "start") != 0)
            return -1;
    } else if (test[0] == '2') {
        static const int bars[8][3] = {
            { 255, 255, 255 }, { 255, 255, 0 }, { 0, 255, 255 }, { 0, 255, 0 },
            { 255, 0, 255 }, { 255, 0, 0 }, { 0, 0, 255 }, { 0, 0, 0 }
        };
        int w = (int)c->var.xres, h = (int)c->var.yres;
        for (int i = 0; i < 8; i++) {
            int x0 = i * w / 8, x1 = (i + 1) * w / 8;
            fill_rect(c, x0, 0, x1 - x0, h, bars[i][0], bars[i][1], bars[i][2]);
        }
        present();
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "self-test: 8 full-screen colour bars painted");
        if (verify_scanout(c, "start") != 0)
            return -1;
    }
#ifndef OA_DISPLAY_NO_PLAT
    if (c->comp_on && video_start(c) != 0)
        c->api->log(c->api->priv, OA_LOG_WARN, "video: receiver start failed");
#endif
    return 0;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
#ifndef OA_DISPLAY_NO_PLAT
    egl_stop(c); /* normally already stopped by the quiesce worker */
    video_stop(c);
#endif
    c->api->release(c->api->priv, OA_SVC_DISPLAY);
    c->api->unpublish(c->api->priv, OA_SVC_DISPLAY);
    c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_ALPHA);
    c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_PATCH);
    c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_BLEND);
    c->api->unpublish(c->api->priv, OA_SVC_DISPLAY_GLYPHS);
    /* ABI3 quiesce completed restoration and close on its owning thread. */
}

static void m_destroy(void *v)
{
    struct ctx *c = v;
    if (c->snapshot_active) {
        oa_fb_snapshot_free(&c->snapshot);
        c->snapshot_active = 0;
    }
    if (g_ctx == c)
        g_ctx = NULL;
    free(c->comp_quads);
    free(c->comp_mesh);
    free(c->comp_arena);
    free(c->atlas);
    free(c->prev_scene);
    c->comp_quads = NULL;
    c->comp_arena = NULL;
    pthread_mutex_destroy(&c->comp_mu);
#ifndef OA_DISPLAY_NO_PLAT
    pthread_cond_destroy(&c->egl_job_cv);
    pthread_cond_destroy(&c->egl_done_cv);
    pthread_mutex_destroy(&c->egl_mu);
#endif
    free(c);
}

/* Panel blank/unblank via fbdev (best effort: drivers without
 * FBIOBLANK support keep the last frame). Skipped under the DRM
 * renderer, which owns scanout through its KMS plane instead. */
static void display_blank(struct ctx *c, int blanked)
{
    if (c->fd < 0 || c->drm_on)
        return;
    int mode = blanked ? FB_BLANK_POWERDOWN : FB_BLANK_UNBLANK;
    if (ioctl(c->fd, FBIOBLANK, mode) != 0) {
        static int blank_warned;
        if (!blank_warned) {
            /* This fbdev rejects FBIOBLANK outright (EINVAL all modes);
             * the opaque black fill carries the transition instead. */
            blank_warned = 1;
            c->api->log(c->api->priv, OA_LOG_WARN,
                        "%s: blank %s failed: %s", c->path,
                        blanked ? "powerdown" : "unblank", strerror(errno));
        }
    }
}

/* Fill every fbdev frame opaque black. Alpha must be 0xFF: a zeroed
 * frame is transparent in composition and lets the scaler plane's
 * suspend/resume garbage show through. */
static void display_fill_black(struct ctx *c)
{
    if (!c->map || !c->maplen || c->drm_on)
        return;
    uint32_t *px = (uint32_t *)c->map;
    size_t n = c->maplen / sizeof(uint32_t);
    for (size_t i = 0; i < n; i++)
        px[i] = 0xFF000000u;
}

static int m_suspend(void *v)
{
    struct ctx *c = v;
    if (c->closing || c->cleanup_running) return -EBUSY;
    /* The host's suspend transaction is synchronous; unlike quiesce it has
     * no asynchronous retry protocol. Preserve the existing sync path but
     * propagate failure and retain the snapshot/fd instead of discarding it.
     * Keep the scene: the vendor re-enables the OSD plane on resume, and our
     * fbdev equivalent recommits this frame after reopening the layer.
     * Like stock, go to a black blanked panel first: black fill plus
     * FBIOBLANK powerdown after the snapshot restore, so no stale or
     * noise frame is scanned out across the suspend transition. */
#ifndef OA_DISPLAY_NO_PLAT
    egl_stop(c);
#endif
    int rc = restore_snapshot(c);
    if (rc) return rc;
    display_fill_black(c);
    display_blank(c, 1);
    return close_layer(c, 1);
}

static int m_resume(void *v)
{
    struct ctx *c = v;
    if (c->cleanup_running) return -EBUSY;
    /* fd>=0 with a live map only happens after a failed first-frame attempt
     * whose snapshot restore also failed. Retry present/restore without
     * reopening, following the kernel's still-suspended PanDisplay EFAULT. */
    if (c->fd < 0) {
        if (open_layer(c) != 0) return -1;
        /* Mirror start: capture the pre-ownership state before changing the
         * region, so a later stop restores the driver's snapshot, not ours. */
        if (c->api->config_get(c->api->priv, "display.restore_snapshot", "0")[0] == '1') {
            int rc = oa_fb_snapshot_save(c->fd, &c->snapshot);
            if (rc) {
                c->api->log(c->api->priv, OA_LOG_ERROR,
                    "%s: resume snapshot failed: %s", c->path, strerror(-rc));
                (void)close_layer(c, 1);
                return -1;
            }
            c->snapshot_active = 1;
        }
        if (c->want_region) {
            int rr = set_region(c, c->var.xres, c->var.yres);
            c->api->log(c->api->priv, rr == 0 ? OA_LOG_INFO : OA_LOG_WARN,
                        "resume region -> %ux%u (%s)", c->var.xres, c->var.yres,
                        rr == 0 ? "ok" : "refused");
        }
    }
#ifndef OA_DISPLAY_NO_PLAT
    if (c->egl_want)
        (void)egl_start(c);
#endif
    c->closing = 0;
    c->plane_yielded = 0; /* resume reclaims scanout ownership */
    if (!c->scene) return -1;
    /* The vendor's idtvResume re-enables the OSD plane and restores its STR
     * frame. With fbdev the recovered PanDisplay path both binds the buffer and
     * shows a hidden plane/region on its first commit, so recommit the retained
     * scene here instead of leaving the reopened layer blank until a consumer
     * repaints. */
    /* Black from the reopen until the retained scene commits, so
     * driver garbage in fb memory never scans out on wake. */
    display_fill_black(c);
    mark_dirty(c, 0, 0, c->scene_w, c->scene_h);
    if (present() == 0 && verify_scanout(c, "resume") == 0) {
        c->api->log(c->api->priv, OA_LOG_INFO,
                    "resume: first frame committed (yoffset %u)", c->var.yoffset);
        display_blank(c, 0);
        return 0;
    }
    c->api->log(c->api->priv, OA_LOG_ERROR,
                "%s: resume first frame failed or did not verify", c->path);
    int rc = restore_snapshot(c);
    if (rc == 0) {
        (void)close_layer(c, 1);
    } else {
        c->api->log(c->api->priv, OA_LOG_ERROR,
                    "%s: resume restore pending: %s", c->path, strerror(-rc));
    }
    return -1;
}

static const oa_module g_module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
#ifdef OA_DISPLAY_NO_PLAT
    .name = "display_fb",
#else
    .name = "display",
#endif
    .version = "0.1",
#ifndef OA_DISPLAY_NO_PLAT
    .requires = { OA_SVC_PLAT, "" },
#else
    /* Supervised binding to the vendor-initialized fb1: no platform bring-up.
     * Only valid while the vendor has already initialized the OSD layer. */
    .requires = { "", 0 },
#endif
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .suspend = m_suspend,
    .resume = m_resume,
    .quiesce = m_quiesce,
};

OA_MODULE_EXPORT(g_module)
