/* Reloadable screensaver animation provider (ui.saver).
 *
 * Stateless: paint() draws the current theme's shapes from
 * (theme_idx, tsec) alone, so the module can be rebuilt and
 * hot-reloaded (tv_reload saver) without restarting anything.
 * Glows are one bilinear sprite each. On display.renderer=egl-comp
 * that is a single GPU quad, not a stack of scanline fills.
 * Each theme cycles four demo parts, the last a depth-sorted 3D solid
 * (cube or globe). 9 s hold, then a 2.2 s smoothstep crossfade.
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
    if (steps > 240)
        steps = 240;
    for (int i = 0; i < steps; i++) {
        float ang = ta * (float)i / (float)steps;
        int x = cx + (int)(cosf(ang) * (float)rx);
        int y = cy + (int)(sinf(ang) * (float)ry);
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
    float z = 1.10f + 0.04f * sinf(tsec * 0.11f);
    int dw = (int)((float)W * z);
    int dh = (int)((float)H * z);
    float u = 0.5f + 0.5f * sinf(tsec * 0.07f);
    float v = 0.5f + 0.5f * cosf(tsec * 0.05f);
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
        float y = y_mid + sinf(tsec * speed + (float)i * 0.55f) * amp +
                  sinf(tsec * speed * 2.3f + (float)i * 0.9f) * amp * 0.45f;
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
        int r = 26 + (int)(22.0f * (0.5f + 0.5f * sinf(ang * 2.0f)));
        int x1 = cx + (int)(cosf(ang) * radius);
        int x2 = cx + (int)(cosf(ang + 3.1415927f) * radius);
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
            float v = sinf((float)x * 0.65f + tsec * 1.8f) + sinf((float)y * 0.85f - tsec * 1.4f) +
                      sinf(((float)x + (float)y) * 0.45f + tsec * 0.9f);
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
            int s = base + (int)(20.0f * (0.5f + 0.5f * sinf(tsec * 2.4f + ang)));
            int x = W / 2 + (int)(cosf(ang) * orbit * (float)W) - s / 2;
            int y = H / 2 + (int)(sinf(ang) * orbit * (float)H * 0.7f) - s / 2;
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
            sinf(tsec * 3.4f + (float)i * 0.62f) + 0.55f * sinf(tsec * 5.2f + (float)i * 1.3f);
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
        int x = W / 2 + (int)(sinf(ph * 2.0f) * (float)W * 0.36f);
        int y = H / 2 + (int)(sinf(ph * 3.0f + 0.7f) * (float)H * 0.30f);
        int r = 96 - i * 8;
        saver_disc(d, x, y, r, ink[i % 6], (int)((230 - i * 14) * w), fade, bg);
    }
}

struct saver_pt {
    float z;
    int x, y, rad, ci;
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

static void saver_spin(float x, float y, float z, float yaw, float pitch, float *ox, float *oy,
                       float *oz)
{
    float cy = cosf(yaw), sy = sinf(yaw), cp = cosf(pitch), sp = sinf(pitch);
    float x1 = x * cy - z * sy;
    float z1 = x * sy + z * cy;
    *ox = x1;
    *oy = y * cp - z1 * sp;
    *oz = y * sp + z1 * cp;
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

static void saver_tri(struct oa_mesh_vert *out, int *n, int cap, float ax, float ay, float az,
                      float bx, float by, float bz, float cx, float cy, float cz, float yaw,
                      float pitch, int W, int H, float scale, const int col[3], int alpha)
{
    float r[3][3];
    float ux, uy, uz, vx, vy, vz, nx, ny, nz, len;
    int k;
    if (*n + 3 > cap || alpha <= 0)
        return;
    saver_spin(ax, ay, az, yaw, pitch, &r[0][0], &r[0][1], &r[0][2]);
    saver_spin(bx, by, bz, yaw, pitch, &r[1][0], &r[1][1], &r[1][2]);
    saver_spin(cx, cy, cz, yaw, pitch, &r[2][0], &r[2][1], &r[2][2]);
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

/** @brief Real GLES triangles. 0 submitted, -1 and the caller uses point sprites. */
static int saver_mesh_object(int ink[6][3], int W, int H, float tsec, float fade, float w, int cube,
                             int theme)
{
    static const float corner[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                       {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
    static const int face[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
                                   {3, 7, 6, 2}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    struct oa_mesh_vert verts[420];
    int n = 0, i, alpha;
    float scale = (float)(W < H ? W : H) * 0.24f;
    float yaw = tsec * (0.7f + (float)(theme % 3) * 0.15f);
    float pitch = tsec * (0.45f + (float)(theme % 2) * 0.18f);
    alpha = (int)(235.0f * w * fade);
    if (alpha < 8)
        return -1;
    if (alpha > 255)
        alpha = 255;
    saver_tri(verts, &n, 420, -1.7f, 2.4f, -1.4f, 1.7f, 2.4f, -1.4f, 1.7f, 2.4f, 1.4f, 0, 0, W, H,
              scale, ink[2], alpha / 3);
    saver_tri(verts, &n, 420, -1.7f, 2.4f, -1.4f, 1.7f, 2.4f, 1.4f, -1.7f, 2.4f, 1.4f, 0, 0, W, H,
              scale, ink[2], alpha / 3);
    if (cube) {
        for (i = 0; i < 6; i++) {
            float a[3], b[3], c[3], e[3], cx, cy, cz;
            int k;
            for (k = 0; k < 3; k++) {
                a[k] = corner[face[i][0]][k];
                b[k] = corner[face[i][1]][k];
                c[k] = corner[face[i][2]][k];
                e[k] = corner[face[i][3]][k];
            }
            /* Pull the face in so neighbouring faces do not share an edge. */
            cx = (a[0] + b[0] + c[0] + e[0]) * 0.25f;
            cy = (a[1] + b[1] + c[1] + e[1]) * 0.25f;
            cz = (a[2] + b[2] + c[2] + e[2]) * 0.25f;
            {
                float ctr[3] = {cx, cy, cz};
                for (k = 0; k < 3; k++) {
                    a[k] = ctr[k] + (a[k] - ctr[k]) * 0.96f;
                    b[k] = ctr[k] + (b[k] - ctr[k]) * 0.96f;
                    c[k] = ctr[k] + (c[k] - ctr[k]) * 0.96f;
                    e[k] = ctr[k] + (e[k] - ctr[k]) * 0.96f;
                }
            }
            saver_tri(verts, &n, 420, a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2], yaw,
                      pitch, W, H, scale, ink[i % 6], alpha);
            saver_tri(verts, &n, 420, a[0], a[1], a[2], c[0], c[1], c[2], e[0], e[1], e[2], yaw,
                      pitch, W, H, scale, ink[i % 6], alpha);
        }
    } else {
        for (i = 0; i < 6; i++) {
            int s;
            float v0 = 3.1415927f * (-0.5f + (float)i / 6.0f);
            float v1 = 3.1415927f * (-0.5f + (float)(i + 1) / 6.0f);
            for (s = 0; s < 10; s++) {
                float u0 = 6.2831853f * (float)s / 10.0f;
                float u1 = 6.2831853f * (float)(s + 1) / 10.0f;
                float x00 = cosf(v0) * cosf(u0), y00 = sinf(v0), z00 = cosf(v0) * sinf(u0);
                float x10 = cosf(v0) * cosf(u1), y10 = sinf(v0), z10 = cosf(v0) * sinf(u1);
                float x01 = cosf(v1) * cosf(u0), y01 = sinf(v1), z01 = cosf(v1) * sinf(u0);
                float x11 = cosf(v1) * cosf(u1), y11 = sinf(v1), z11 = cosf(v1) * sinf(u1);
                saver_tri(verts, &n, 420, x00, y00, z00, x10, y10, z10, x11, y11, z11, yaw, pitch,
                          W, H, scale, ink[(i + s) % 6], alpha);
                saver_tri(verts, &n, 420, x00, y00, z00, x11, y11, z11, x01, y01, z01, yaw, pitch,
                          W, H, scale, ink[(i + s) % 6], alpha);
            }
        }
    }
    return saver_submit_mesh(verts, n);
}

/** @brief Depth-sorted cube wire or latitude globe. cube=0 draws the globe. */
static void saver_solid3d(const oa_ui_engine_iface *d, const int bg[3], int ink[6][3], int W, int H,
                          float tsec, float fade, float w, int cube, int theme)
{
    static const float vert[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                     {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
    static const int edge[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
                                    {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    struct saver_pt pts[140];
    int n = 0, i, s;
    float yaw = tsec * (0.65f + (float)(theme % 3) * 0.18f);
    float pitch = tsec * (0.42f + (float)(theme % 2) * 0.2f);
    int fat = (theme == 3 || theme == 6) ? 16 : 9;
    if (w < 0.04f)
        return;
    if (saver_mesh_object(ink, W, H, tsec, fade, w, cube, theme) == 0)
        return;
    if (cube) {
        for (i = 0; i < 12; i++) {
            const float *a = vert[edge[i][0]];
            const float *b = vert[edge[i][1]];
            for (s = 0; s <= 6; s++) {
                float u = (float)s / 6.0f;
                float x, y, z, scl;
                int sx, sy;
                saver_spin(a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u,
                           a[2] + (b[2] - a[2]) * u, yaw, pitch, &x, &y, &z);
                saver_project(x, y, z, W, H, &sx, &sy, &scl);
                if (n < (int)(sizeof pts / sizeof pts[0])) {
                    pts[n].z = z;
                    pts[n].x = sx;
                    pts[n].y = sy;
                    pts[n].rad = fat + (int)(scl * 14.0f);
                    pts[n].ci = i % 6;
                    n++;
                }
            }
        }
    } else {
        for (i = 0; i < 7; i++) {
            float lat = ((float)i + 0.5f) / 7.0f * 3.1415927f - 1.5707963f;
            for (s = 0; s < 14; s++) {
                float lon = (float)s / 14.0f * 6.2831853f;
                float x, y, z, scl;
                int sx, sy;
                saver_spin(cosf(lat) * cosf(lon), sinf(lat), cosf(lat) * sinf(lon), yaw, pitch, &x,
                           &y, &z);
                saver_project(x, y, z, W, H, &sx, &sy, &scl);
                if (n < (int)(sizeof pts / sizeof pts[0])) {
                    pts[n].z = z;
                    pts[n].x = sx;
                    pts[n].y = sy;
                    pts[n].rad = fat + (int)(scl * (theme == 6 ? 22.0f : 12.0f));
                    pts[n].ci = (i + s) % 6;
                    n++;
                }
            }
        }
    }
    qsort(pts, (size_t)n, sizeof pts[0], saver_pt_far);
    for (i = 0; i < n; i++) {
        int a = (int)((150.0f + 40.0f * (1.2f - pts[i].z)) * w);
        if (a > 240)
            a = 240;
        if (a < 40)
            a = 40;
        saver_disc(d, pts[i].x, pts[i].y, pts[i].rad, ink[pts[i].ci], a, fade, bg);
    }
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
        int cube = theme == 1 || theme == 3 || theme == 4;
        saver_solid3d(d, bg, ink, W, H, tsec, fade, w, cube, theme);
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
                        saver_disc(d, W / 2 + (int)(cosf(ang) * (float)dist),
                                   H * 42 / 100 + (int)(sinf(ang) * (float)dist * 0.45f),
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
                    for (i = 0; i < 9; i++) {
                        float p = saver_frac(tsec / 1.7f + (float)i / 9.0f);
                        int rx = (int)(p * (float)W * 0.74f);
                        int ry = (int)((float)rx * 0.52f);
                        if (rx < 18)
                            continue;
                        saver_ring(d, W / 2, H * 46 / 100, rx, ry, 7 + (int)(p * 9.0f), ink[i % 6],
                                   (int)(240.0f * (1.0f - p) * w), fade, bg);
                    }
                    for (i = 0; i < 10; i++) {
                        float ang = tsec * 1.8f + (float)i * ta / 10.0f;
                        int s;
                        for (s = 1; s <= 7; s++) {
                            float rad = (float)s / 7.0f * (float)W * 0.42f;
                            saver_disc(d, W / 2 + (int)(cosf(ang) * rad),
                                       H * 46 / 100 + (int)(sinf(ang) * rad * 0.52f), 8 + s * 3,
                                       ink[i % 6], (int)(190 * w), fade, bg);
                        }
                    }
                    break;
                case 1:
                    for (i = 0; i < 20; i++) {
                        float p = saver_frac(saver_hash((unsigned)i, 21) + tsec * 0.7f);
                        int x = (int)(saver_hash((unsigned)i, 22) * (float)W) +
                                (int)(sinf(tsec * 3.0f + (float)i) * 50.0f);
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
                                   sinf(tsec * (0.7f + (float)i * 0.2f)) * (float)W * 0.22f;
                        float oy = (float)(H / 2) +
                                   cosf(tsec * (0.5f + (float)i * 0.15f)) * (float)H * 0.2f;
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
                            float v = sinf((float)x * 0.7f + tsec * 1.5f) +
                                      sinf((float)y * 0.9f - tsec * 1.1f) +
                                      sinf(((float)x + (float)y) * 0.4f + tsec);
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
                        saver_disc(d, W * 72 / 100 + (int)(cosf(ang) * (float)W * 0.08f),
                                   H * 22 / 100 + (int)(sinf(ang) * (float)H * 0.06f), 14 + i * 3,
                                   ink[i % 3], (int)(200 * w), fade, bg);
                    }
                    break;
                case 1:
                    saver_starfield(d, bg, ink, W, H, tsec, fade, w, 48, 0.8f, 1);
                    break;
                default:
                    for (i = 0; i < 9; i++) {
                        float sway = sinf(tsec * 0.9f + (float)i * 0.7f);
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
