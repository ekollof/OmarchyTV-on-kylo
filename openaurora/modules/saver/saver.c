/* Reloadable screensaver animation provider (ui.saver).
 *
 * Stateless: paint() draws the current theme's shapes from
 * (theme_idx, tsec) alone, so the module can be rebuilt and
 * hot-reloaded (tv_reload saver) without restarting anything.
 * Glows are one bilinear sprite each. On display.renderer=egl-comp
 * that is a single GPU quad, not a stack of scanline fills.
 * Each theme cycles four demo parts, the last a morphing 3D object show.
 * 9 s hold, then a 2.2 s smoothstep crossfade between demo parts.
 * Ken Burns on the plate stays slow.
 * ui_omarchy looks the service up per paint and falls back to
 * the wordmark+clock saver when it is absent. */
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "openaurora/module.h"
#include "openaurora/services.h"
#include "openaurora/ui_engine.h"
#include "teapot_data.h"

struct ctx {
    const oa_host_api *api;
    int published;
};

/* Deterministic per-element hash in [0,1) (stable across frames). */
static float saver_hash(unsigned i, unsigned seed)
{
    uint32_t h = (i + 1u) * 2654435761u ^ seed * 40503u;
    h ^= h >> 13;
    h *= 0x5bd1e995u;
    h ^= h >> 15;
    return (float)(h >> 8) / 16777216.0f;
}

static float saver_frac(float x)
{
    return x - (float)(int)x;
}

/* Sine lookup table (1024 entries, linear interpolation): the ring,
 * spoke and orbit loops call trig thousands of times per frame and
 * the visuals cannot resolve better than ~1e-4. cos(x) is
 * sin(x + pi/2). Built once from libm on first use; paint runs on
 * the loop thread, so no locking is needed. */
#define SAVER_SIN_N 1024
static float saver_sin_tab[SAVER_SIN_N];
static int saver_sin_ready;

static void saver_sin_init(void)
{
    for (int i = 0; i < SAVER_SIN_N; i++)
        saver_sin_tab[i] = sinf((float)i * 6.2831853f / (float)SAVER_SIN_N);
    saver_sin_ready = 1;
}

static float saver_sin(float x)
{
    float t, fl;
    int i0;
    if (!saver_sin_ready)
        saver_sin_init();
    t = x * ((float)SAVER_SIN_N / 6.2831853f);
    fl = floorf(t);
    i0 = (int)fl % SAVER_SIN_N;
    if (i0 < 0)
        i0 += SAVER_SIN_N;
    float frac = t - fl;
    float a = saver_sin_tab[i0];
    float b = saver_sin_tab[(i0 + 1) % SAVER_SIN_N];
    return a + (b - a) * frac;
}

static float saver_cos(float x)
{
    return saver_sin(x + 1.5707963f);
}

/* Lerp a theme color toward the background by visibility f (0..1). */
static void saver_lerp(const int bg[3], const int col[3], float f, int out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = bg[i] + (int)((col[i] - bg[i]) * f);
}

/* One radial sprite. egl-comp samples it as a single bilinear quad,
 * so a glow is one fragment-shaded draw instead of a stack of fills.
 * The core stays bright out to ~35% of the radius so a blob still
 * reads from across the room after the halo falls off. */
#define SAVER_GLOW 64
#define SAVER_GLOW_SLOTS 12
static unsigned char saver_glow[SAVER_GLOW_SLOTS][SAVER_GLOW * SAVER_GLOW * 4];
static int saver_glow_key[SAVER_GLOW_SLOTS][4];

/** @brief Fill one glow slot with a hot-core radial sprite. */
static void saver_glow_build(int slot, int r, int g, int b, int a)
{
    if (saver_glow_key[slot][0] == r && saver_glow_key[slot][1] == g &&
        saver_glow_key[slot][2] == b && saver_glow_key[slot][3] == a)
        return;
    saver_glow_key[slot][0] = r;
    saver_glow_key[slot][1] = g;
    saver_glow_key[slot][2] = b;
    saver_glow_key[slot][3] = a;
    for (int y = 0; y < SAVER_GLOW; y++) {
        for (int x = 0; x < SAVER_GLOW; x++) {
            float dx = ((float)x + 0.5f) / (float)SAVER_GLOW * 2.0f - 1.0f;
            float dy = ((float)y + 0.5f) / (float)SAVER_GLOW * 2.0f - 1.0f;
            float d = sqrtf(dx * dx + dy * dy);
            float halo = d >= 1.0f ? 0.0f : (1.0f - d);
            float core = d >= 0.35f ? 0.0f : (1.0f - d / 0.35f);
            halo = halo * halo;
            float e = core > halo ? core : halo;
            unsigned char *p = saver_glow[slot] + ((size_t)y * SAVER_GLOW + (size_t)x) * 4u;
            p[0] = (unsigned char)r;
            p[1] = (unsigned char)g;
            p[2] = (unsigned char)b;
            p[3] = (unsigned char)(a * e);
        }
    }
}

/* Soft disc. Prefer one scaled sprite (GPU); fall back to scanlines. */
static void saver_disc(const oa_ui_engine_iface *d, int cx, int cy, int rad, const int col[3],
                       int alpha, float f, const int bg[3])
{
    if (rad <= 0)
        return;
    int cc[3];
    saver_lerp(bg, col, f, cc);
    int a = (int)(alpha * f);
    if (a <= 0)
        return;
    if (a > 255)
        a = 255;
    if (d->blit_scaled) {
        static unsigned glow_rr;
        int slot = -1;
        for (int i = 0; i < SAVER_GLOW_SLOTS; i++) {
            if (saver_glow_key[i][0] == cc[0] && saver_glow_key[i][1] == cc[1] &&
                saver_glow_key[i][2] == cc[2] && saver_glow_key[i][3] == a) {
                slot = i;
                break;
            }
        }
        if (slot < 0) {
            slot = (int)(glow_rr++ % (unsigned)SAVER_GLOW_SLOTS);
            saver_glow_build(slot, cc[0], cc[1], cc[2], a);
        }
        d->blit_scaled(cx - rad, cy - rad, rad * 2, rad * 2, SAVER_GLOW, SAVER_GLOW,
                       saver_glow[slot]);
        return;
    }
    if (!d->fill_rgba)
        return;
    static const float lr[6] = {1.0f, 0.85f, 0.7f, 0.55f, 0.4f, 0.26f};
    static const float la[6] = {0.1f, 0.22f, 0.36f, 0.52f, 0.7f, 0.9f};
    for (int l = 0; l < 6; l++) {
        int rr = (int)(rad * lr[l]);
        if (rr <= 0)
            continue;
        int laa = (int)(a * la[l]);
        if (laa <= 0)
            continue;
        for (int dy = -rr; dy <= rr; dy += 2) {
            int hw = (int)sqrtf((float)(rr * rr - dy * dy));
            if (hw <= 0)
                continue;
            d->fill_rgba(cx - hw, cy + dy, hw * 2, 2, cc[0], cc[1], cc[2], laa);
        }
    }
}

/* Ellipse outline from small square dots along the parametric path. */
static void saver_ring(const oa_ui_engine_iface *d, int cx, int cy, int rx, int ry, int thick,
                       const int col[3], int alpha, float f, const int bg[3])
{
    if (rx <= 0 || ry <= 0 || !d->fill_rgba)
        return;
    int cc[3];
    saver_lerp(bg, col, f, cc);
    int a = (int)(alpha * f);
    if (a <= 0)
        return;
    const float ta = 6.2831853f;
    int steps = rx / 2;
    if (steps < 56)
        steps = 56;
    if (steps > 480)
        steps = 480;
    for (int i = 0; i < steps; i++) {
        float ang = ta * (float)i / (float)steps;
        int x = cx + (int)(saver_cos(ang) * (float)rx);
        int y = cy + (int)(saver_sin(ang) * (float)ry);
        d->fill_rgba(x - thick, y - thick, thick * 2 + 1, thick * 2 + 1, cc[0], cc[1], cc[2], a);
    }
}

/* Ellipse outline with directional shading: segments facing a
 * fixed upper-left light stay bright, the far side falls off
 * toward the background (tunnel-wall shading). */
static void saver_ring_shaded(const oa_ui_engine_iface *d, int cx, int cy, int rx, int ry,
                              int thick, const int col[3], int alpha, float f, const int bg[3])
{
    if (rx <= 0 || ry <= 0 || !d->fill_rgba)
        return;
    int base[3];
    saver_lerp(bg, col, f, base);
    int a = (int)(alpha * f);
    if (a <= 0)
        return;
    const float ta = 6.2831853f;
    const float la = 3.93f; /* light direction (upper-left) */
    int steps = rx / 2;
    if (steps < 56)
        steps = 56;
    if (steps > 480)
        steps = 480;
    for (int i = 0; i < steps; i++) {
        float ang = ta * (float)i / (float)steps;
        float cs = saver_cos(ang), sn = saver_sin(ang);
        float s = 0.45f + 0.55f * (0.5f + 0.5f * (cs * saver_cos(la) + sn * saver_sin(la)));
        int cc[3];
        int x = cx + (int)(cs * (float)rx);
        int y = cy + (int)(sn * (float)ry);
        for (int k = 0; k < 3; k++)
            cc[k] = bg[k] + (int)((base[k] - bg[k]) * s);
        d->fill_rgba(x - thick, y - thick, thick * 2 + 1, thick * 2 + 1, cc[0], cc[1], cc[2], a);
    }
}

/* Extra theme ink (green, red, yellow) matching ui_omarchy THEMES[]. */
static const int SAVER_EXTRA[7][3][3] = {
    {{135, 169, 176}, {195, 139, 123}, {107, 94, 115}},
    {{158, 206, 106}, {247, 118, 142}, {224, 175, 104}},
    {{166, 227, 161}, {243, 139, 168}, {249, 226, 175}},
    {{169, 182, 101}, {234, 105, 98}, {216, 166, 87}},
    {{163, 190, 140}, {191, 97, 106}, {235, 203, 139}},
    {{167, 192, 128}, {230, 126, 128}, {219, 188, 127}},
    {{169, 201, 114}, {255, 142, 124}, {235, 207, 112}},
};

/** @brief Alpha-capable rectangle so a morph can fade a paint, not pop it. */
static void saver_solid(const oa_ui_engine_iface *d, int x, int y, int w, int h, const int col[3],
                        float vis)
{
    int a;
    if (!d || w <= 0 || h <= 0 || vis <= 0.02f)
        return;
    a = (int)(255.0f * vis);
    if (a > 255)
        a = 255;
    if (d->fill_rgba) {
        d->fill_rgba(x, y, w, h, col[0], col[1], col[2], a);
        return;
    }
    if (vis > 0.85f && d->fill)
        d->fill(x, y, w, h, col[0], col[1], col[2]);
}

/* 9 s on each effect, then a 2.2 s smoothstep into the next of four. */
static void saver_schedule(float tsec, int *a, int *b, float *wa, float *wb)
{
    const float hold = 9.0f;
    const float morph = 2.2f;
    const float slot = hold + morph;
    float t = saver_frac(tsec / (slot * 4.0f)) * (slot * 4.0f);
    float u;
    int i = (int)(t / slot);
    if (i < 0)
        i = 0;
    if (i > 3)
        i = 3;
    *a = i;
    *b = (i + 1) % 4;
    t -= (float)i * slot;
    if (t <= hold) {
        *wa = 1.0f;
        *wb = 0.0f;
        return;
    }
    u = (t - hold) / morph;
    if (u < 0.0f)
        u = 0.0f;
    if (u > 1.0f)
        u = 1.0f;
    u = u * u * (3.0f - 2.0f * u);
    /* Quantize so glow sprites reuse slots instead of rebuilding every frame. */
    *wa = floorf((1.0f - u) * 12.0f + 0.5f) / 12.0f;
    *wb = floorf(u * 12.0f + 0.5f) / 12.0f;
}

/** @brief Pan the theme plate and fade it against the cleared background. */
static void saver_plate(const oa_ui_engine_iface *d, int theme, int W, int H, float tsec,
                        float fade, const int bg[3])
{
    if (!d->icon || !d->blit_scaled || theme < 0 || theme > 6)
        return;
    char name[16];
    snprintf(name, sizeof name, "saver%d", theme);
    const oa_ui_icon *ic = d->icon(name);
    if (!ic || !ic->rgba || ic->w < 2 || ic->h < 2)
        return;
    float z = 1.10f + 0.04f * saver_sin(tsec * 0.11f);
    int dw = (int)((float)W * z);
    int dh = (int)((float)H * z);
    float u = 0.5f + 0.5f * saver_sin(tsec * 0.07f);
    float v = 0.5f + 0.5f * saver_cos(tsec * 0.05f);
    int ox = (int)((float)(dw - W) * u);
    int oy = (int)((float)(dh - H) * v);
    d->blit_scaled(-ox, -oy, dw, dh, ic->w, ic->h, ic->rgba);
    if (fade < 1.0f && d->fill_rgba)
        d->fill_rgba(0, 0, W, H, bg[0], bg[1], bg[2], (int)(255.0f * (1.0f - fade)));
}

/** @brief Full-width copper bars on two sine waves. */
static void saver_coppers(const oa_ui_engine_iface *d, int ink[6][3], int W, int H, float tsec,
                          float fade, float w, int n, float speed, float y_mid, float amp)
{
    int i;
    (void)H;
    if (n < 1 || w < 0.04f)
        return;
    for (i = 0; i < n; i++) {
        float y = y_mid + saver_sin(tsec * speed + (float)i * 0.55f) * amp +
                  saver_sin(tsec * speed * 2.3f + (float)i * 0.9f) * amp * 0.45f;
        int thick = 8 + (i % 4) * 8;
        saver_solid(d, 0, (int)y - thick / 2, W, thick, ink[i % 6], fade * w * 0.9f);
    }
}

/** @brief Stars rushing out of the vanishing point. vertical=1 is rain. */
static void saver_starfield(const oa_ui_engine_iface *d, const int bg[3], int ink[6][3], int W,
                            int H, float tsec, float fade, float w, int n, float speed,
                            int vertical)
{
    int i;
    if (n < 1 || w < 0.04f)
        return;
    for (i = 0; i < n; i++) {
        float closeness = saver_frac(saver_hash((unsigned)i, 50) + tsec * speed);
        float s = 0.12f + closeness * closeness * 1.7f;
        float px = saver_hash((unsigned)i, 51) - 0.5f;
        float py = saver_hash((unsigned)i, 52) - 0.5f;
        int x, y, r;
        if (vertical) {
            x = (int)(saver_hash((unsigned)i, 51) * (float)W);
            y = (int)(closeness * (float)(H + 100)) - 50;
            saver_solid(d, x, y, 5 + (int)(closeness * 10.0f), 20 + (int)(closeness * 110.0f),
                        ink[i % 6], fade * w * (0.45f + 0.55f * closeness));
            continue;
        }
        x = W / 2 + (int)(px * s * (float)W * 1.5f);
        y = H / 2 + (int)(py * s * (float)H * 1.25f);
        r = 3 + (int)(closeness * closeness * 42.0f);
        if (x < -50 || y < -50 || x > W + 50 || y > H + 50)
            continue;
        saver_disc(d, x, y, r, ink[i % 6], (int)((90.0f + 160.0f * closeness) * w), fade, bg);
    }
}

/** @brief Two-strand twister down the screen. */
static void saver_helix(const oa_ui_engine_iface *d, const int bg[3], int ink[6][3], int cx, int W,
                        int H, float tsec, float fade, float w, int n, float radius, float spin)
{
    const float ta = 6.2831853f;
    int i;
    (void)W;
    if (n < 2 || w < 0.04f)
        return;
    for (i = 0; i < n; i++) {
        float p = (float)i / (float)(n - 1);
        float ang = tsec * spin + p * ta * 3.0f;
        int y = (int)(p * (float)(H + 40)) - 20;
        int r = 26 + (int)(22.0f * (0.5f + 0.5f * saver_sin(ang * 2.0f)));
        int x1 = cx + (int)(saver_cos(ang) * radius);
        int x2 = cx + (int)(saver_cos(ang + 3.1415927f) * radius);
        saver_disc(d, x1, y, r, ink[i % 6], (int)(210 * w), fade, bg);
        saver_disc(d, x2, y, r * 3 / 4, ink[(i + 3) % 6], (int)(180 * w), fade, bg);
    }
}

/** @brief Sine-sum plasma cells in the theme inks. */
static void saver_plasma(const oa_ui_engine_iface *d, int ink[6][3], int W, int H, float tsec,
                         float fade, float w)
{
    const int cols = 14;
    const int rows = 8;
    int cw = W / cols;
    int ch = H / rows;
    int x, y;
    if (cw < 4 || ch < 4 || w < 0.04f)
        return;
    for (y = 0; y < rows; y++) {
        for (x = 0; x < cols; x++) {
            float v = saver_sin((float)x * 0.65f + tsec * 1.8f) + saver_sin((float)y * 0.85f - tsec * 1.4f) +
                      saver_sin(((float)x + (float)y) * 0.45f + tsec * 0.9f);
            int ci;
            v = (v + 3.0f) / 6.0f;
            if (v < 0.0f)
                v = 0.0f;
            if (v > 1.0f)
                v = 1.0f;
            ci = (int)(v * 5.99f);
            if (ci > 5)
                ci = 5;
            saver_solid(d, x * cw + 2, y * ch + 2, cw - 4, ch - 4, ink[ci],
                        fade * w * (0.4f + 0.6f * v));
        }
    }
}

/** @brief Perspective floor grid scrolling toward the camera. */
static void saver_floor(const oa_ui_engine_iface *d, int ink[6][3], int W, int H, float tsec,
                        float fade, float w, float speed)
{
    const int rows = 12;
    const int cols = 10;
    int row;
    if (w < 0.04f)
        return;
    for (row = 0; row < rows; row++) {
        float z = saver_frac(((float)row / (float)rows) + tsec * speed);
        float depth = z * z;
        int y = H / 2 + (int)(depth * (float)H * 0.52f);
        int half = (int)((0.06f + depth) * (float)W * 0.58f);
        int thick = 3 + (int)(depth * 16.0f);
        int c;
        saver_solid(d, W / 2 - half, y, half * 2, thick, ink[row % 6],
                    fade * w * (0.4f + 0.55f * z));
        for (c = 0; c <= cols; c++) {
            float u = (float)c / (float)cols - 0.5f;
            int x = W / 2 + (int)(u * (float)half * 2.0f);
            int seg = 10 + (int)(depth * 48.0f);
            saver_solid(d, x, y, 3 + (int)(depth * 10.0f), seg, ink[(c + row) % 6],
                        fade * w * (0.5f + 0.45f * z));
        }
    }
}

/** @brief Two counter-rotating rings of chunky squares. */
static void saver_roto(const oa_ui_engine_iface *d, int ink[6][3], int W, int H, float tsec,
                       float fade, float w)
{
    const float ta = 6.2831853f;
    int ring;
    if (w < 0.04f)
        return;
    for (ring = 0; ring < 2; ring++) {
        int count = ring ? 10 : 16;
        float dir = ring ? -1.6f : 1.05f;
        float orbit = ring ? 0.16f : 0.36f;
        int base = ring ? 34 : 56;
        int i;
        for (i = 0; i < count; i++) {
            float ang = tsec * dir + (float)i * ta / (float)count;
            int s = base + (int)(20.0f * (0.5f + 0.5f * saver_sin(tsec * 2.4f + ang)));
            int x = W / 2 + (int)(saver_cos(ang) * orbit * (float)W) - s / 2;
            int y = H / 2 + (int)(saver_sin(ang) * orbit * (float)H * 0.7f) - s / 2;
            saver_solid(d, x, y, s, s, ink[(i + ring) % 6], fade * w * 0.88f);
        }
    }
}

/** @brief Bottom-up flame columns with bright tips. */
static void saver_fire(const oa_ui_engine_iface *d, const int bg[3], int ink[6][3], int W, int H,
                       float tsec, float fade, float w)
{
    int i;
    if (w < 0.04f)
        return;
    for (i = 0; i < 26; i++) {
        float wob =
            saver_sin(tsec * 3.4f + (float)i * 0.62f) + 0.55f * saver_sin(tsec * 5.2f + (float)i * 1.3f);
        int bh = (int)((float)H * (0.16f + 0.28f * (0.5f + 0.5f * wob)));
        int bw = 16 + (i % 5) * 12;
        int x = (int)(((float)i + 0.5f) / 26.0f * (float)W) - bw / 2;
        int ci = 4 + (i % 2); /* red, yellow */
        if (bh < 28)
            bh = 28;
        if (ci > 5)
            ci = 5;
        saver_solid(d, x, H - bh, bw, bh, ink[ci], fade * w * 0.92f);
        saver_disc(d, x + bw / 2, H - bh, 16 + (int)(12.0f * (0.5f + 0.5f * wob)), ink[5],
                   (int)(230 * w), fade, bg);
    }
}

/** @brief Shade-bobs chasing a Lissajous figure. */
static void saver_liss(const oa_ui_engine_iface *d, const int bg[3], int ink[6][3], int W, int H,
                       float tsec, float fade, float w)
{
    int i;
    if (w < 0.04f)
        return;
    for (i = 0; i < 9; i++) {
        float ph = tsec * 1.35f - (float)i * 0.24f;
        int x = W / 2 + (int)(saver_sin(ph * 2.0f) * (float)W * 0.36f);
        int y = H / 2 + (int)(saver_sin(ph * 3.0f + 0.7f) * (float)H * 0.30f);
        int r = 96 - i * 8;
        saver_disc(d, x, y, r, ink[i % 6], (int)((230 - i * 14) * w), fade, bg);
    }
}

struct saver_pt {
    float z;
    int x, y, rad, col[3];
};

/** @brief Far points first, so a spinning solid keeps its near face in front. */
static int saver_pt_far(const void *va, const void *vb)
{
    float za = ((const struct saver_pt *)va)->z;
    float zb = ((const struct saver_pt *)vb)->z;
    if (za < zb)
        return 1;
    if (za > zb)
        return -1;
    return 0;
}

/** @brief Perspective project. +z is away from the camera. */
static void saver_project(float x, float y, float z, int W, int H, int *sx, int *sy, float *scl)
{
    float d = 3.4f + z;
    float p;
    if (d < 0.65f)
        d = 0.65f;
    p = 2.8f / d;
    *sx = W / 2 + (int)(x * p * (float)W * 0.30f);
    *sy = H / 2 + (int)(y * p * (float)H * 0.30f);
    *scl = p;
}

static const oa_host_api *g_host;

/** @brief Submit copied vertices and release the display even without mesh support. */
static int saver_submit_mesh(const struct oa_mesh_vert *v, int n)
{
    const oa_display_iface *disp;
    int rc;
    if (!g_host || n < 3)
        return -1;
    disp = g_host->lookup(g_host->priv, OA_SVC_DISPLAY, 4);
    if (!disp)
        return -1;
    rc = disp->triangles ? disp->triangles(v, n) : -1;
    g_host->release(g_host->priv, OA_SVC_DISPLAY);
    return rc;
}

/** @brief Emit a flat-lit triangle from already transformed model coordinates. */
static void saver_tri(struct oa_mesh_vert *out, int *n, int cap, float ax, float ay, float az,
                      float bx, float by, float bz, float cx, float cy, float cz, int W, int H,
                      float scale, const int col[3], int alpha)
{
    float r[3][3] = {{ax, ay, az}, {bx, by, bz}, {cx, cy, cz}};
    float ux, uy, uz, vx, vy, vz, nx, ny, nz, len;
    int k;
    if (*n + 3 > cap || alpha <= 0)
        return;
    ux = r[1][0] - r[0][0];
    uy = r[1][1] - r[0][1];
    uz = r[1][2] - r[0][2];
    vx = r[2][0] - r[0][0];
    vy = r[2][1] - r[0][1];
    vz = r[2][2] - r[0][2];
    nx = uy * vz - uz * vy;
    ny = uz * vx - ux * vz;
    nz = ux * vy - uy * vx;
    len = sqrtf(nx * nx + ny * ny + nz * nz);
    if (len < 0.0001f)
        len = 1.0f;
    nx /= len;
    ny /= len;
    nz /= len;
    for (k = 0; k < 3; k++) {
        out[*n].x = (float)W * 0.5f + r[k][0] * scale;
        out[*n].y = (float)H * 0.5f + r[k][1] * scale;
        out[*n].z = r[k][2] * scale;
        out[*n].nx = nx;
        out[*n].ny = ny;
        out[*n].nz = nz;
        out[*n].rgba[0] = (unsigned char)col[0];
        out[*n].rgba[1] = (unsigned char)col[1];
        out[*n].rgba[2] = (unsigned char)col[2];
        out[*n].rgba[3] = (unsigned char)alpha;
        (*n)++;
    }
}

enum saver_object {
    SAVER_CUBE,
    SAVER_SPHERE,
    SAVER_PYRAMID,
    SAVER_DUCK,
    SAVER_TEAPOT,
    SAVER_TORUS,
    SAVER_KNOT,
    SAVER_OBJECTS
};
#define SAVER_PATCHES 32
#define SAVER_GRID 3
#define SAVER_MESH_VERTS (SAVER_PATCHES * 24 + 6)
_Static_assert(SAVER_MESH_VERTS <= 1536, "display v4 mesh budget");

struct saver_sample {
    float p[3];
    int ink;
};
static struct saver_sample saver_models[SAVER_OBJECTS][SAVER_PATCHES][SAVER_GRID][SAVER_GRID];
static unsigned saver_models_ready;

/** @brief Sample an ellipsoid in top-down model coordinates. */
static void saver_ball(float u, float v, const float center[3], const float radius[3], float p[3])
{
    float a = u * 6.2831853f, b = v * 3.1415927f;
    p[0] = center[0] + radius[0] * saver_sin(b) * saver_cos(a);
    p[1] = center[1] - radius[1] * saver_cos(b);
    p[2] = center[2] + radius[2] * saver_sin(b) * saver_sin(a);
}

/** @brief Evaluate the classic GLUT teapot's ten patches and their 32 reflections. */
static void saver_teapot(int patch, float u, float v, float p[3])
{
    int source = patch < 24 ? patch / 4 : 6 + (patch - 24) / 2;
    int reflect = patch < 24 ? patch % 4 : (patch - 24) % 2;
    float bu[4], bv[4], q[3] = {0};
    if (reflect == 1 || reflect == 2)
        u = 1.0f - u; /* One reflection reverses the surface winding. */
    bu[0] = (1 - u) * (1 - u) * (1 - u);
    bu[1] = 3 * u * (1 - u) * (1 - u);
    bu[2] = 3 * u * u * (1 - u);
    bu[3] = u * u * u;
    bv[0] = (1 - v) * (1 - v) * (1 - v);
    bv[1] = 3 * v * (1 - v) * (1 - v);
    bv[2] = 3 * v * v * (1 - v);
    bv[3] = v * v * v;
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++) {
            const float *cp = saver_teapot_points[saver_teapot_patches[source][i * 4 + j]];
            for (int k = 0; k < 3; k++)
                q[k] += bu[i] * bv[j] * cp[k];
        }
    }
    if (reflect & 1)
        q[1] = -q[1];
    if (reflect & 2)
        q[0] = -q[0];
    p[0] = (q[0] - 0.2f) * 0.55f;
    p[1] = (1.5f - q[2]) * 0.65f;
    p[2] = q[1] * 0.6f;
}

/** @brief Sample a torus or a tube around a (2,3) trefoil with an orthogonal frame. */
static void saver_toroid(float a, float b, int knot, float p[3])
{
    if (!knot) {
        float r = 0.78f + 0.28f * saver_cos(b);
        p[0] = r * saver_cos(a);
        p[1] = r * saver_sin(a);
        p[2] = -0.28f * saver_sin(b);
        return;
    }
    float r = 0.72f + 0.22f * saver_cos(3 * a), dr = -0.66f * saver_sin(3 * a);
    float c = saver_cos(2 * a), s = saver_sin(2 * a);
    float t[3] = {dr * c - 2 * r * s, dr * s + 2 * r * c, 0.84f * saver_cos(3 * a)};
    float n[3] = {c, s, 0}, bin[3], length;
    length = sqrtf(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
    for (int k = 0; k < 3; k++)
        t[k] /= length;
    bin[0] = -t[2] * s;
    bin[1] = t[2] * c;
    bin[2] = t[0] * s - t[1] * c;
    length = sqrtf(bin[0] * bin[0] + bin[1] * bin[1] + bin[2] * bin[2]);
    for (int k = 0; k < 3; k++)
        bin[k] /= length;
    n[0] = bin[1] * t[2] - bin[2] * t[1];
    n[1] = bin[2] * t[0] - bin[0] * t[2];
    n[2] = bin[0] * t[1] - bin[1] * t[0];
    p[0] = r * c;
    p[1] = r * s;
    p[2] = 0.28f * saver_sin(3 * a);
    for (int k = 0; k < 3; k++)
        p[k] += 0.16f * (n[k] * saver_cos(b) + bin[k] * saver_sin(b));
}

/** @brief Sample one of seven models on the same bounded patch grid; return its material. */
static int saver_object_sample(int object, int patch, float u, float v, float p[3])
{
    static const float origin[3] = {0}, unit[3] = {1, 1, 1};
    float a = ((float)(patch % 8) + u) / 8.0f;
    float b = ((float)(patch / 8) + v) / 4.0f;
    switch (object) {
        case SAVER_CUBE: {
            int face = patch < 16 ? patch / 8 : 2 + (patch - 16) / 4;
            int cols = patch < 16 ? 4 : 2, local = patch < 16 ? patch % 8 : (patch - 16) % 4;
            float s = 2.0f * ((local % cols + u) / cols) - 1.0f;
            float t = 2.0f * ((local / cols + v) / 2.0f) - 1.0f;
            switch (face) {
                case 0:
                    p[0] = 1;
                    p[1] = t;
                    p[2] = s;
                    break;
                case 1:
                    p[0] = -1;
                    p[1] = t;
                    p[2] = -s;
                    break;
                case 2:
                    p[0] = s;
                    p[1] = 1;
                    p[2] = t;
                    break;
                case 3:
                    p[0] = -s;
                    p[1] = -1;
                    p[2] = t;
                    break;
                case 4:
                    p[0] = -s;
                    p[1] = t;
                    p[2] = 1;
                    break;
                default:
                    p[0] = s;
                    p[1] = t;
                    p[2] = -1;
                    break;
            }
            return face;
        }
        case SAVER_DUCK: {
            static const struct {
                int first, count, cols, ink;
                float center[3], radius[3];
            } parts[] = {{0, 16, 4, 5, {-0.20f, 0.28f, 0}, {0.92f, 0.61f, 0.63f}},
                         {16, 8, 4, 5, {0.48f, -0.58f, 0}, {0.45f, 0.47f, 0.43f}},
                         {24, 4, 4, 4, {0.98f, -0.45f, 0}, {0.47f, 0.13f, 0.30f}},
                         {28, 2, 2, 6, {0.68f, -0.69f, 0.38f}, {0.09f, 0.10f, 0.07f}},
                         {30, 2, 2, 6, {0.68f, -0.69f, -0.38f}, {0.09f, 0.10f, 0.07f}}};
            for (unsigned i = 0; i < sizeof parts / sizeof parts[0]; i++) {
                if (patch < parts[i].first + parts[i].count) {
                    int local = patch - parts[i].first;
                    saver_ball(((float)(local % parts[i].cols) + u) / parts[i].cols,
                               ((float)(local / parts[i].cols) + v) /
                                   (parts[i].count / parts[i].cols),
                               parts[i].center, parts[i].radius, p);
                    return parts[i].ink;
                }
            }
            break;
        }
        case SAVER_TEAPOT:
            saver_teapot(patch, u, v, p);
            return patch < 24 ? 1 : 2;
        case SAVER_TORUS:
        case SAVER_KNOT:
            saver_toroid(a * 6.2831853f, b * 6.2831853f, object == SAVER_KNOT, p);
            return patch % 6;
        case SAVER_PYRAMID: {
            float ang = a * 6.2831853f, x = saver_cos(ang), z = saver_sin(ang);
            float edge = fmaxf(fabsf(x), fabsf(z));
            float r = b <= 0.75f ? b / 0.75f : (1.0f - b) * 4.0f;
            p[0] = r * x / edge;
            p[2] = r * z / edge;
            p[1] = b <= 0.75f ? -1.05f + 2.1f * r : 1.05f;
            return patch % 6;
        }
        default:
            break;
    }
    saver_ball(a, b, origin, unit, p);
    return patch % 6;
}

/** @brief Cache immutable model samples once per DSO lifetime, never per frame. */
static const struct saver_sample (*saver_model(int object))[SAVER_GRID][SAVER_GRID]
{
    if (!(saver_models_ready & (1u << object))) {
        for (int p = 0; p < SAVER_PATCHES; p++) {
            for (int y = 0; y < SAVER_GRID; y++) {
                for (int x = 0; x < SAVER_GRID; x++) {
                    struct saver_sample *sample = &saver_models[object][p][y][x];
                    sample->ink = saver_object_sample(object, p, x * 0.5f, y * 0.5f, sample->p);
                }
            }
        }
        saver_models_ready |= 1u << object;
    }
    /* C11 does not implicitly qualify nested arrays. */
    return (const struct saver_sample(*)[SAVER_GRID][SAVER_GRID])saver_models[object];
}

/** @brief Hold objects for 2.8 s, then continuously morph for 1.6 s; themes offset the cycle. */
static void saver_object_schedule(float tsec, int theme, int *a, int *b, float *blend)
{
    float clock = fmodf(fmaxf(0.0f, tsec - 33.6f) + (float)theme * 4.4f, SAVER_OBJECTS * 4.4f);
    float u;
    *a = (int)(clock / 4.4f);
    if (*a >= SAVER_OBJECTS)
        *a = SAVER_OBJECTS - 1;
    *b = (*a + 1) % SAVER_OBJECTS;
    u = (clock - (float)*a * 4.4f - 2.8f) / 1.6f;
    u = fminf(1.0f, fmaxf(0.0f, u));
    *blend = u * u * (3.0f - 2.0f * u);
}

/** @brief Build a morphing, twisted and tumbling object plus its stationary floor. */
static int saver_mesh_object(struct oa_mesh_vert verts[SAVER_MESH_VERTS], int ink[6][3], int W,
                             int H, float tsec, float fade, float w, int theme)
{
    const struct saver_sample(*from)[SAVER_GRID][SAVER_GRID], (*to)[SAVER_GRID][SAVER_GRID];
    static const int dark[3] = {12, 12, 16};
    /* All angular rates below are multiples of 0.01: wrap at 100 full turns. */
    float blend, motion = fmodf(tsec, 628.3185307f);
    float yaw = 0.35f + motion * 0.7f, pitch = 0.24f + 0.45f * saver_sin(motion * 0.43f);
    float roll = 0.22f * saver_sin(motion * 0.62f), cy = saver_cos(yaw), sy = saver_sin(yaw);
    float cp = saver_cos(pitch), sp = saver_sin(pitch), cr = saver_cos(roll), sr = saver_sin(roll);
    float stretch = 1.0f + 0.10f * saver_sin(motion * 1.6f), scale = (W < H ? W : H) * 0.24f;
    float bob = -0.12f * saver_sin(motion * 1.9f), twist_phase = saver_sin(motion * 0.8f);
    int a, b, n = 0, alpha = (int)(235.0f * w * fade);
    if (alpha < 8)
        return 0;
    if (alpha > 255)
        alpha = 255;
    saver_object_schedule(tsec, theme, &a, &b, &blend);
    from = saver_model(a);
    to = saver_model(b);
    saver_tri(verts, &n, SAVER_MESH_VERTS, -1.7f, 2.4f, -1.4f, 1.7f, 2.4f, -1.4f, 1.7f, 2.4f, 1.4f,
              W, H, scale, ink[2], alpha / 3);
    saver_tri(verts, &n, SAVER_MESH_VERTS, -1.7f, 2.4f, -1.4f, 1.7f, 2.4f, 1.4f, -1.7f, 2.4f, 1.4f,
              W, H, scale, ink[2], alpha / 3);
    for (int patch = 0; patch < SAVER_PATCHES; patch++) {
        float points[SAVER_GRID][SAVER_GRID][3];
        int col[3];
        /* 3D surfaces stay in the theme's three tones (accent,
         * accent2, bright); green/red/yellow inks are accents for
         * the 2D effects only. Per-patch value jitter keeps facets
         * readable without lighting math. */
        static const int surf[6] = {0, 1, 2, 1, 2, 0};
        int ia = from[patch][0][0].ink, ib = to[patch][0][0].ink;
        const int *ca = ia == 6 ? dark : ink[surf[ia]];
        const int *cb = ib == 6 ? dark : ink[surf[ib]];
        float burst = 0.35f * saver_sin(blend * 3.1415927f);
        float shade = 1.0f + 0.45f * saver_hash((unsigned)patch, 90u);
        for (int k = 0; k < 3; k++) {
            int v = (int)((ca[k] + (cb[k] - ca[k]) * blend) * shade);
            col[k] = v > 255 ? 255 : v;
        }
        for (int y = 0; y < SAVER_GRID; y++) {
            for (int x = 0; x < SAVER_GRID; x++) {
                float p[3], xr, zr, twist, xx, yy;
                for (int k = 0; k < 3; k++)
                    p[k] = from[patch][y][x].p[k] +
                           (to[patch][y][x].p[k] - from[patch][y][x].p[k]) * blend +
                           burst * (saver_hash((unsigned)patch, 80u + (unsigned)k) - 0.5f);
                xr = p[0];
                zr = p[2];
                if (burst > 0) {
                    twist = burst * p[1] * twist_phase;
                    xr = p[0] * saver_cos(twist) - p[2] * saver_sin(twist);
                    zr = p[0] * saver_sin(twist) + p[2] * saver_cos(twist);
                }
                p[0] = xr * stretch;
                p[1] /= stretch * stretch;
                p[2] = zr * stretch;
                xr = p[0] * cy - p[2] * sy;
                zr = p[0] * sy + p[2] * cy;
                xx = xr;
                yy = p[1] * cp - zr * sp;
                points[y][x][0] = xx * cr - yy * sr;
                points[y][x][1] = xx * sr + yy * cr + bob;
                points[y][x][2] = p[1] * sp + zr * cp;
            }
        }
        for (int y = 0; y < SAVER_GRID - 1; y++) {
            for (int x = 0; x < SAVER_GRID - 1; x++) {
                const float *p = points[y][x], *q = points[y + 1][x];
                const float *r = points[y + 1][x + 1], *s = points[y][x + 1];
                saver_tri(verts, &n, SAVER_MESH_VERTS, p[0], p[1], p[2], q[0], q[1], q[2], r[0],
                          r[1], r[2], W, H, scale, col, alpha);
                saver_tri(verts, &n, SAVER_MESH_VERTS, p[0], p[1], p[2], r[0], r[1], r[2], s[0],
                          s[1], s[2], W, H, scale, col, alpha);
            }
        }
    }
    return n;
}

/** @brief Draw the same morphing objects as triangles or depth-sorted point sprites. */
static void saver_solid3d(const oa_ui_engine_iface *d, const int bg[3], int ink[6][3], int W, int H,
                          float tsec, float fade, float w, int theme)
{
    struct oa_mesh_vert verts[SAVER_MESH_VERTS];
    struct saver_pt pts[SAVER_PATCHES * 4];
    int n, count = 0, fat = (theme == 3 || theme == 6) ? 16 : 9;
    float scale = (W < H ? W : H) * 0.24f;
    if (w < 0.04f)
        return;
    n = saver_mesh_object(verts, ink, W, H, tsec, fade, w, theme);
    if (!n || saver_submit_mesh(verts, n) == 0)
        return;
    for (int i = 6; i < n; i += 6) {
        float z = verts[i].z / scale, scl;
        struct saver_pt *p = &pts[count++];
        saver_project((verts[i].x - W * 0.5f) / scale, (verts[i].y - H * 0.5f) / scale, z, W, H,
                      &p->x, &p->y, &scl);
        p->z = z;
        p->rad = fat + (int)(scl * 12.0f);
        for (int k = 0; k < 3; k++)
            p->col[k] = verts[i].rgba[k];
    }
    qsort(pts, (size_t)count, sizeof pts[0], saver_pt_far);
    for (int i = 0; i < count; i++)
        saver_disc(d, pts[i].x, pts[i].y, pts[i].rad, pts[i].col, (int)(210 * w), fade, bg);
}

/** @brief One theme effect. w is the morph weight (0 hides it). */
static void saver_theme(const oa_ui_engine_iface *d, const int bg[3], int ink[6][3], int theme,
                        int mode, int W, int H, float tsec, float fade, float w)
{
    const float ta = 6.2831853f;
    int i;
    if (w < 0.04f)
        return;
    if (mode >= 3) {
        saver_solid3d(d, bg, ink, W, H, tsec, fade, w, theme);
        return;
    }
    switch (theme) {
        case 0: /* last-horizon: sunset coppers, planet twister, star rush */
            switch (mode) {
                case 0:
                    saver_disc(d, W / 2, H * 42 / 100, W / 6, ink[1], (int)(240 * w), fade, bg);
                    for (i = 0; i < 8; i++) {
                        float ang = tsec * 0.9f + (float)i * ta / 8.0f;
                        int dist = W / 10 + (i % 3) * (W / 14);
                        saver_disc(d, W / 2 + (int)(saver_cos(ang) * (float)dist),
                                   H * 42 / 100 + (int)(saver_sin(ang) * (float)dist * 0.45f),
                                   18 + i * 4, ink[i % 6], (int)(200 * w), fade, bg);
                    }
                    saver_coppers(d, ink, W, H, tsec, fade, w, 18, 1.4f, (float)H * 0.62f,
                                  (float)H * 0.16f);
                    break;
                case 1:
                    saver_helix(d, bg, ink, W / 2, W, H, tsec, fade, w, 18, (float)W * 0.22f, 1.7f);
                    break;
                default:
                    saver_starfield(d, bg, ink, W, H, tsec, fade, w, 70, 0.55f, 0);
                    break;
            }
            break;
        case 1: /* tokyo-night: tunnel+spokes, neon rain, rushing grid */
            switch (mode) {
                case 0:
                    /* Tunnel chase: rings rush along a bending tunnel
                     * whose vanishing point wanders (direction
                     * changes); far rings lag behind near ones along
                     * the path history so the tunnel visibly curves
                     * through turns. Radius follows perspective
                     * (loiter far, accelerate past); color grades
                     * accent2 (far) to bright (near). */
                    for (i = 0; i < 8; i++) {
                        float p = saver_frac(tsec / 3.4f + (float)i / 8.0f);
                        float persp = p * p * (2.0f - p);
                        float td = tsec - (1.0f - persp) * 2.4f;
                        float vx = (float)W * 0.5f +
                                   saver_sin(td * 0.83f) * (float)W * 0.20f +
                                   saver_sin(td * 1.91f + 1.7f) * (float)W * 0.11f;
                        float vy = (float)H * 0.46f +
                                   saver_cos(td * 1.27f + 0.5f) * (float)H * 0.19f +
                                   saver_sin(td * 2.9f) * (float)H * 0.07f;
                        int rx = (int)(persp * (float)W * 1.25f *
                                       (1.0f + 0.05f * saver_sin(tsec * 1.4f)));
                        int ry = (int)((float)rx * 0.52f);
                        if (rx < 14)
                            continue;
                        float fr = p < 0.82f ? 1.0f : 1.0f - (p - 0.82f) / 0.18f;
                        int cc[3];
                        for (int k = 0; k < 3; k++)
                            cc[k] = ink[1][k] +
                                    (int)((ink[2][k] - ink[1][k]) * persp);
                        saver_ring_shaded(d, (int)vx, (int)vy, rx, ry,
                                          6 + (int)(persp * 12.0f), cc,
                                          (int)(230.0f * fr * w), fade, bg);
                    }
                    {
                        float vx0 = (float)W * 0.5f +
                                    saver_sin(tsec * 0.83f) * (float)W * 0.20f +
                                    saver_sin(tsec * 1.91f + 1.7f) * (float)W * 0.11f;
                        float vy0 = (float)H * 0.46f +
                                    saver_cos(tsec * 1.27f + 0.5f) * (float)H * 0.19f +
                                    saver_sin(tsec * 2.9f) * (float)H * 0.07f;
                        for (i = 0; i < 10; i++) {
                            float ang = tsec * 0.85f + (float)i * ta / 10.0f;
                            int s;
                            for (s = 1; s <= 9; s++) {
                                float fr2 = (float)s / 9.0f;
                                float rad = fr2 * fr2 * (float)W * 0.52f;
                                saver_disc(d, (int)vx0 + (int)(saver_cos(ang) * rad),
                                           (int)vy0 + (int)(saver_sin(ang) * rad * 0.52f),
                                           5 + s * 4, ink[i % 6],
                                           (int)(140 * w), fade, bg);
                            }
                        }
                    }
                    break;
                case 1:
                    for (i = 0; i < 20; i++) {
                        float p = saver_frac(saver_hash((unsigned)i, 21) + tsec * 0.7f);
                        int x = (int)(saver_hash((unsigned)i, 22) * (float)W) +
                                (int)(saver_sin(tsec * 3.0f + (float)i) * 50.0f);
                        int y = (int)((1.0f - p) * (float)H) - 60;
                        saver_solid(d, x, y, 14, 200 + (i % 4) * 50, ink[i % 6],
                                    fade * w * (0.5f + 0.5f * p));
                    }
                    saver_coppers(d, ink, W, H, tsec, fade, w, 4, 2.8f, (float)H * 0.5f,
                                  (float)H * 0.4f);
                    break;
                default:
                    saver_floor(d, ink, W, H, tsec, fade, w, 0.35f);
                    break;
            }
            break;
        case 2: /* catppuccin: plasma, twin ripples, Lissajous bobs */
            switch (mode) {
                case 0:
                    saver_plasma(d, ink, W, H, tsec, fade, w);
                    break;
                case 1:
                    for (i = 0; i < 2; i++) {
                        int k;
                        float ox = (float)(W / 2) +
                                   saver_sin(tsec * (0.7f + (float)i * 0.2f)) * (float)W * 0.22f;
                        float oy = (float)(H / 2) +
                                   saver_cos(tsec * (0.5f + (float)i * 0.15f)) * (float)H * 0.2f;
                        for (k = 0; k < 5; k++) {
                            float p = saver_frac(tsec / 2.4f + (float)k / 5.0f + (float)i * 0.37f);
                            int rx = (int)(28.0f + p * (float)W * 0.36f);
                            saver_ring(d, (int)ox, (int)oy, rx, (int)((float)rx * 0.66f), 7,
                                       ink[(i + k) % 6], (int)(220.0f * (1.0f - p) * w), fade, bg);
                        }
                    }
                    break;
                default:
                    saver_liss(d, bg, ink, W, H, tsec, fade, w);
                    break;
            }
            break;
        case 3: /* gruvbox: fire, rotozoom, copper bars */
            switch (mode) {
                case 0:
                    saver_fire(d, bg, ink, W, H, tsec, fade, w);
                    break;
                case 1:
                    saver_roto(d, ink, W, H, tsec, fade, w);
                    break;
                default:
                    saver_coppers(d, ink, W, H, tsec, fade, w, 22, 1.6f, (float)H * 0.5f,
                                  (float)H * 0.42f);
                    break;
            }
            break;
        case 4: /* nord: aurora coppers, ice twister, polar stars */
            switch (mode) {
                case 0:
                    saver_coppers(d, ink, W, H, tsec, fade, w, 26, 0.85f, (float)H * 0.5f,
                                  (float)H * 0.4f);
                    break;
                case 1:
                    saver_helix(d, bg, ink, W / 2, W, H, tsec, fade, w, 16, (float)W * 0.28f, 0.9f);
                    break;
                default:
                    saver_starfield(d, bg, ink, W, H, tsec, fade, w, 64, 0.28f, 0);
                    saver_disc(d, W / 2, H / 2, W / 9, ink[0], (int)(160 * w), fade, bg);
                    break;
            }
            break;
        case 5: /* everforest: firefly plasma, forest floor, mist twister */
            switch (mode) {
                case 0: {
                    int cols = 10, rows = 6, x, y;
                    int cw = W / cols, ch = H / rows;
                    for (y = 0; y < rows; y++) {
                        for (x = 0; x < cols; x++) {
                            float v = saver_sin((float)x * 0.7f + tsec * 1.5f) +
                                      saver_sin((float)y * 0.9f - tsec * 1.1f) +
                                      saver_sin(((float)x + (float)y) * 0.4f + tsec);
                            int r;
                            v = (v + 3.0f) / 6.0f;
                            if (v < 0.0f)
                                v = 0.0f;
                            r = 18 + (int)(v * 78.0f);
                            saver_disc(d, x * cw + cw / 2, y * ch + ch / 2, r, ink[(x + y) % 6],
                                       (int)((140.0f + 90.0f * v) * w), fade, bg);
                        }
                    }
                    break;
                }
                case 1:
                    saver_floor(d, ink, W, H, tsec, fade, w, 0.22f);
                    break;
                default:
                    saver_helix(d, bg, ink, W / 2, W, H, tsec, fade, w, 14, (float)W * 0.34f, 0.7f);
                    break;
            }
            break;
        default: /* cumulus: cloud banks + sun, rushing rain, god rays */
            switch (mode) {
                case 0:
                    for (i = 0; i < 4; i++) {
                        int k;
                        float p = saver_frac(saver_hash((unsigned)i, 14) + tsec / 9.0f);
                        int gx = (int)((p - 0.15f) * (float)W * 1.3f);
                        int gy = (int)((float)H * (0.28f + 0.45f * saver_hash((unsigned)i, 15)));
                        for (k = 0; k < 3; k++) {
                            saver_disc(d, gx + (k - 1) * 140, gy + (k % 2) * 40 - 20, 110 + k * 60,
                                       ink[(i + k) % 6], (int)(180 * w), fade, bg);
                        }
                    }
                    saver_disc(d, W * 72 / 100, H * 22 / 100, W / 10, ink[5], (int)(230 * w), fade,
                               bg);
                    for (i = 0; i < 6; i++) {
                        float ang = tsec * 0.6f + (float)i;
                        saver_disc(d, W * 72 / 100 + (int)(saver_cos(ang) * (float)W * 0.08f),
                                   H * 22 / 100 + (int)(saver_sin(ang) * (float)H * 0.06f), 14 + i * 3,
                                   ink[i % 3], (int)(200 * w), fade, bg);
                    }
                    break;
                case 1:
                    saver_starfield(d, bg, ink, W, H, tsec, fade, w, 48, 0.8f, 1);
                    break;
                default:
                    for (i = 0; i < 9; i++) {
                        float sway = saver_sin(tsec * 0.9f + (float)i * 0.7f);
                        int bw = 36 + i * 8;
                        int x = (int)(((float)i + 0.35f) / 9.0f * (float)W + sway * 36.0f);
                        saver_solid(d, x, 0, bw, H, ink[i % 3], fade * w * 0.42f);
                        saver_disc(d, x + bw / 2,
                                   (int)(saver_frac(tsec * 0.25f + (float)i * 0.1f) * (float)H),
                                   22 + i, ink[5], (int)(210 * w), fade, bg);
                    }
                    break;
            }
            break;
    }
}

/** @brief Draw two crossfading effects over a plate with the shared entry/exit fade. */
static void saver_paint(const void *vd, const int bg[3], const int cols[3][3], int theme_idx, int W,
                        int H, float tsec, float fade)
{
    const oa_ui_engine_iface *d = vd;
    int theme = theme_idx;
    int ink[6][3];
    int mode_a, mode_b, i;
    float wa, wb;
    if (!d || !bg || !cols || W <= 0 || H <= 0 || !isfinite(tsec) || tsec < 0.0f ||
        !isfinite(fade) || fade <= 0.0f)
        return;
    if (fade > 1.0f)
        fade = 1.0f;
    if (theme < 0 || theme > 6)
        theme = 6;
    for (i = 0; i < 3; i++) {
        ink[i][0] = cols[i][0];
        ink[i][1] = cols[i][1];
        ink[i][2] = cols[i][2];
        ink[i + 3][0] = SAVER_EXTRA[theme][i][0];
        ink[i + 3][1] = SAVER_EXTRA[theme][i][1];
        ink[i + 3][2] = SAVER_EXTRA[theme][i][2];
    }
    saver_plate(d, theme, W, H, tsec, fade, bg);
    saver_schedule(tsec, &mode_a, &mode_b, &wa, &wb);
    saver_theme(d, bg, ink, theme, mode_a, W, H, tsec, fade, wa);
    saver_theme(d, bg, ink, theme, mode_b, W, H, tsec, fade, wb);
}

static const oa_saver_iface iface = {saver_paint};

static int m_init(const oa_host_api *api, void **out)
{
    if (!api || api->abi != OA_ABI_VERSION || api->size < sizeof *api)
        return -1;
    struct ctx *c = calloc(1, sizeof *c);
    if (!c)
        return -1;
    c->api = api;
    g_host = api;
    *out = c;
    return 0;
}

static int m_start(void *v)
{
    struct ctx *c = v;
    if (c->published)
        return -EBUSY;
    int rc = c->api->publish(c->api->priv, OA_SVC_SAVER, 1, &iface);
    c->published = rc == 0;
    return rc;
}

/* Stateless: unpublish synchronously; the gate can complete at once. */
static int m_quiesce(void *v)
{
    struct ctx *c = v;
    if (!c)
        return 0;
    if (c->published) {
        c->api->unpublish(c->api->priv, OA_SVC_SAVER);
        c->published = 0;
    }
    return 0;
}

static void m_stop(void *v)
{
    struct ctx *c = v;
    if (c->published) {
        c->api->unpublish(c->api->priv, OA_SVC_SAVER);
        c->published = 0;
    }
}

static void m_destroy(void *v)
{
    g_host = NULL;
    free(v);
}

static int m_suspend(void *v)
{
    (void)v;
    return 0;
}

static int m_resume(void *v)
{
    (void)v;
    return 0;
}

static const oa_module module = {
    .magic = OA_MODULE_MAGIC,
    .abi = OA_ABI_VERSION,
    .size = sizeof(oa_module),
    .name = "saver",
    .version = "0.1",
    .init = m_init,
    .start = m_start,
    .stop = m_stop,
    .destroy = m_destroy,
    .suspend = m_suspend,
    .resume = m_resume,
    .quiesce = m_quiesce,
};
OA_MODULE_EXPORT(module)
