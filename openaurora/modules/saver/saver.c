/* Reloadable screensaver animation provider (ui.saver).
 *
 * Stateless: paint() draws the current theme's shapes from
 * (theme_idx, tsec) alone, so the module can be rebuilt and
 * hot-reloaded (tv_reload saver) without restarting anything.
 * ui_omarchy looks the service up per paint and falls back to
 * the static wordmark+clock saver when it is absent. */
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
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

/* Soft disc: six concentric scanline layers, source-over. */
static void saver_disc(const oa_ui_engine_iface *d, int cx, int cy, int r, const int col[3],
                       int alpha, float f, const int bg[3])
{
    static const float lr[6] = {1.0f, 0.85f, 0.7f, 0.55f, 0.4f, 0.26f};
    static const float la[6] = {0.1f, 0.22f, 0.36f, 0.52f, 0.7f, 0.9f};
    if (r <= 0 || !d->fill_rgba)
        return;
    int cc[3];
    saver_lerp(bg, col, f, cc);
    for (int l = 0; l < 6; l++) {
        int rr = (int)(r * lr[l]);
        if (rr <= 0)
            continue;
        int a = (int)(alpha * la[l] * f);
        if (a <= 0)
            continue;
        for (int dy = -rr; dy <= rr; dy += 2) {
            int hw = (int)sqrtf((float)(rr * rr - dy * dy));
            if (hw <= 0)
                continue;
            d->fill_rgba(cx - hw, cy + dy, hw * 2, 2, cc[0], cc[1], cc[2], a);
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

/* Per-theme realtime shapes (periodic in tsec: seamless loops). */
static void saver_paint(const void *vd, const int bg[3], const int cols[3][3], int theme_idx, int W,
                        int H, float tsec, float fade)
{
    const oa_ui_engine_iface *d = vd;
    const float ta = 6.2831853f;
    switch (theme_idx) {
        case 0: { /* last-horizon: orbiting soft orbs */
            int cx = W / 2, cy = H * 46 / 100;
            for (int i = 0; i < 14; i++) {
                float turns = (float)(1 + (i % 3));
                float ang = saver_hash(i, 1) * ta + tsec * ta * turns / 12.0f;
                int rx = (int)(W * (0.14f + 0.045f * (float)(i % 3)));
                int x = cx + (int)(cosf(ang) * (float)rx);
                int y = cy + (int)(sinf(ang) * (float)rx * 0.55f) +
                        (int)(sinf(ang * 3.0f + (float)i) * (float)H * 0.02f);
                int r = 20 + (i % 4) * 10 + (int)(sinf(tsec * 1.1f + (float)i * 1.7f) * 4.0f);
                saver_disc(d, x, y, r, cols[i % 3], 150, fade, bg);
            }
            break;
        }
        case 1: { /* tokyo-night: expanding tunnel rings */
            int cx = W / 2, cy = H / 2;
            for (int i = 0; i < 9; i++) {
                float p = saver_frac(tsec / 3.0f + (float)i / 9.0f);
                int rx = (int)(p * (float)W * 0.72f);
                int ry = (int)((float)rx * 0.62f);
                if (rx < 8)
                    continue;
                saver_ring(d, cx, cy, rx, ry, 2 + (int)(p * 4.0f), cols[i % 3],
                           (int)(200.0f * (1.0f - p)), fade, bg);
            }
            break;
        }
        case 2: { /* catppuccin: bobbing discs */
            for (int i = 0; i < 18; i++) {
                int x = (int)(saver_hash(i, 2) * (float)W);
                int y = (int)((float)H * (0.18f + 0.64f * saver_hash(i, 3)));
                y += (int)(sinf(tsec * 2.094f + saver_hash(i, 4) * ta) *
                           (24.0f + saver_hash(i, 5) * 44.0f));
                int r = 16 + (int)(saver_hash(i, 6) * 34.0f);
                saver_disc(d, x, y, r, cols[i % 3], 140, fade, bg);
            }
            break;
        }
        case 3: { /* gruvbox: falling blocks */
            for (int i = 0; i < 22; i++) {
                float p = saver_frac(saver_hash(i, 7) + tsec * (float)(1 + (i % 3)) / 12.0f);
                int bh = 10 + (int)(saver_hash(i, 8) * 12.0f);
                int bw = bh / 2 + 3;
                int x = (int)(saver_hash(i, 9) * (float)(W - bw));
                int y = (int)((1.0f - p) * (float)(H + 60)) - 30;
                int cc[3];
                saver_lerp(bg, cols[i % 3], fade, cc);
                d->fill(x, y, bw, bh, cc[0], cc[1], cc[2]);
            }
            break;
        }
        case 4: { /* nord: wave bars */
            for (int i = 0; i < 11; i++) {
                int y = (int)((float)H * (0.16f + 0.068f * (float)i)) +
                        (int)(sinf(tsec * 2.51f + (float)i * 0.7f) * 14.0f);
                int cc[3];
                saver_lerp(bg, cols[i % 3], fade, cc);
                d->fill(W * 8 / 100, y, W * 84 / 100, 5, cc[0], cc[1], cc[2]);
            }
            break;
        }
        case 5: { /* everforest: rising motes */
            for (int i = 0; i < 60; i++) {
                float p = saver_frac(saver_hash(i, 10) + tsec * (float)(1 + (i % 2)) / 9.0f);
                int x = (int)(saver_hash(i, 11) * (float)W) +
                        (int)(sinf(tsec * 1.05f + saver_hash(i, 12) * ta) * 18.0f);
                int y = (int)((1.0f - p) * (float)H);
                saver_disc(d, x, y, 2 + (int)(saver_hash(i, 13) * 4.0f), cols[i % 3], 200, fade,
                           bg);
            }
            break;
        }
        default: { /* cumulus: drifting cloud groups */
            for (int gi = 0; gi < 5; gi++) {
                float p = saver_frac(saver_hash(gi, 14) + tsec / 24.0f);
                int gx = (int)((p - 0.1f) * (float)W * 1.2f);
                int gy = (int)((float)H * (0.3f + 0.4f * saver_hash(gi, 15)));
                for (int k = 0; k < 3; k++) {
                    int r = 34 + k * 18;
                    saver_disc(d, gx + (k - 1) * 48, gy + (k % 2) * 16 - 8, r, cols[(gi + k) % 3],
                               70, fade, bg);
                }
            }
            break;
        }
    }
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
