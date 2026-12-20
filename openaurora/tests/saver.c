/* Real saver DSO: no TV devices or firmware libraries. */
#include <assert.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "openaurora/module.h"
#include "openaurora/services.h"
#include "openaurora/ui_engine.h"

static const oa_saver_iface *saver;
static oa_display_iface display;
static int holds, calls, plates, meshes, overlay_alpha, have_plate = 1, mesh_result;
static uint64_t geometry;
static uint64_t tunnel_frame;
static uint64_t plasma_frame;
static unsigned plasma_alpha;
static uint64_t mesh_geometry;
static unsigned char plate_pixels[16];
static const oa_ui_icon plate = {.w = 2, .h = 2, .rgba = plate_pixels};

/** @brief Record rectangles without retaining borrowed sprite pixels. */
static int record(int x, int y, int w, int h, int r, int g, int b, int a)
{
    assert(w > 0 && h > 0 && a >= 0 && a <= 255);
    assert(r >= 0 && r <= 255 && g >= 0 && g <= 255 && b >= 0 && b <= 255);
    geometry = geometry * 31u + (uint32_t)x + (uint32_t)y * 7u + (uint32_t)w * 13u +
               (uint32_t)h * 17u + (unsigned)a;
    calls++;
    if (x == 0 && y == 0 && w == 1920 && h == 1080)
        overlay_alpha = a;
    return 0;
}

/** @brief Record a sprite or the plate and consume its pixels synchronously. */
static int blit(int x, int y, int w, int h, int sw, int sh, const unsigned char *rgba)
{
    assert(rgba && sw > 0 && sh > 0);
    if (sw == 256 && sh == 144) {
        int lit = 0, dark = 0;
        assert(x == 0 && y == 0 && w == 1920 && h == 1080);
        for (int i = 0; i < sw * sh; i++) {
            const unsigned char *p = rgba + i * 4;
            lit += p[0] > 45;
            dark += p[0] == 9 && p[1] == 8 && p[2] == 9;
            tunnel_frame = tunnel_frame * 31u + p[0];
        }
        assert(lit > sw * sh / 8 && dark > 100);
    }
    if (sw == 192 && sh == 108) {
        int gradients = 0;
        assert(x == 0 && y == 0 && w == 1920 && h == 1080);
        plasma_alpha = rgba[3];
        for (int i = 0; i < sw * sh; i++) {
            const unsigned char *p = rgba + i * 4;
            assert(p[3] == plasma_alpha);
            plasma_frame = plasma_frame * 31u + p[0];
            if (i % sw)
                gradients += p[0] != p[-4] || p[1] != p[-3] || p[2] != p[-2];
        }
        assert(gradients > sw * sh / 4);
    }
    plates += rgba == plate_pixels;
    return record(x, y, w, h, rgba[0], rgba[1], rgba[2], rgba[3]);
}

/** @brief Supply an optional theme plate. */
static const oa_ui_icon *icon(const char *name)
{
    assert(!strncmp(name, "saver", 5));
    return have_plate ? &plate : NULL;
}

/** @brief Check the fixed topology, finite positions and normalized face normals. */
static int triangles(const struct oa_mesh_vert *v, int n)
{
    assert(n == 774 && n <= 1536 && n % 3 == 0);
    for (int i = 0; i < n; i++) {
        uint32_t bits;
        float length;
        assert(isfinite(v[i].x) && isfinite(v[i].y) && isfinite(v[i].z));
        assert(isfinite(v[i].nx) && isfinite(v[i].ny) && isfinite(v[i].nz));
        length = v[i].nx * v[i].nx + v[i].ny * v[i].ny + v[i].nz * v[i].nz;
        assert(length < 0.0001f || fabsf(length - 1.0f) < 0.001f);
        memcpy(&bits, &v[i].x, sizeof bits);
        mesh_geometry = mesh_geometry * 31u + bits;
        memcpy(&bits, &v[i].y, sizeof bits);
        mesh_geometry = mesh_geometry * 31u + bits;
        memcpy(&bits, &v[i].z, sizeof bits);
        mesh_geometry = mesh_geometry * 31u + bits;
    }
    meshes++;
    return mesh_result;
}

/** @brief Publish the actual DSO interface. */
static int publish(void *priv, const char *name, uint32_t version, const void *iface)
{
    (void)priv;
    assert(!saver && !strcmp(name, OA_SVC_SAVER) && version == 1);
    saver = iface;
    return 0;
}

/** @brief Verify idempotent service removal. */
static int unpublish(void *priv, const char *name)
{
    (void)priv;
    assert(saver && !strcmp(name, OA_SVC_SAVER));
    saver = NULL;
    return 0;
}

/** @brief Model a display service hold, including a provider with no triangles. */
static const void *lookup(void *priv, const char *name, uint32_t version)
{
    (void)priv;
    assert(!strcmp(name, OA_SVC_DISPLAY) && version == 4 && !holds);
    holds++;
    return &display;
}

/** @brief Require every successful lookup to be released. */
static void release(void *priv, const char *name)
{
    (void)priv;
    assert(!strcmp(name, OA_SVC_DISPLAY) && holds == 1);
    holds--;
}

/** @brief Paint through the published interface, resetting observations. */
static void paint(const oa_ui_engine_iface *d, int theme, float time, float fade)
{
    const int bg[3] = {9, 8, 9};
    const int cols[3][3] = {{181, 151, 144}, {221, 175, 135}, {255, 245, 230}};
    calls = plates = meshes = 0;
    overlay_alpha = -1;
    geometry = 0;
    tunnel_frame = 0;
    plasma_frame = 0;
    mesh_geometry = 0;
    saver->paint(d, bg, cols, theme, 1920, 1080, time, fade);
    assert(!holds);
}

/** @brief Exercise all effects and both mesh fallback branches across DSO reloads. */
int main(int argc, char **argv)
{
    const oa_host_api api = {.size = sizeof api,
                             .abi = OA_ABI_VERSION,
                             .publish = publish,
                             .unpublish = unpublish,
                             .lookup = lookup,
                             .release = release};
    oa_ui_engine_iface d = {.blit_scaled = blit, .fill_rgba = record, .icon = icon};
    uint64_t before[7] = {0};
    uint64_t mesh_before[32] = {0};
    assert(argc == 2);
    memset(plate_pixels, 255, sizeof plate_pixels);
    for (int reload = 0; reload < 2; reload++) {
        void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL), *ctx = NULL;
        oa_module_entry_fn entry;
        void *symbol;
        assert(lib);
        symbol = dlsym(lib, OA_MODULE_SYMBOL);
        assert(symbol && sizeof entry == sizeof symbol);
        memcpy(&entry, &symbol, sizeof entry);
        const oa_module *m = entry();
        assert(m->abi == OA_ABI_VERSION && !m->init(&api, &ctx));
        assert(!m->start(ctx) && m->start(ctx) == -EBUSY);
        display.triangles = triangles;
        mesh_result = 0;
        paint(&d, 1, 1, 1);
        uint64_t tunnel_first = tunnel_frame;
        assert(tunnel_first);
        paint(&d, 1, 1.1f, 1);
        assert(tunnel_frame && tunnel_frame != tunnel_first);
        paint(&d, 2, 1, 1);
        uint64_t plasma_first = plasma_frame;
        assert(plasma_first && plasma_alpha == 255);
        paint(&d, 2, 1.1f, 0.5f);
        assert(plasma_frame && plasma_frame != plasma_first && plasma_alpha == 127);
        d.blit_scaled = NULL;
        paint(&d, 2, 1, 1);
        assert(calls > 100 && !plasma_frame);
        d.blit_scaled = blit;
        for (int theme = 0; theme < 7; theme++) {
            for (int part = 0; part < 4; part++) {
                const float times[] = {part * 11.2f + 1.0f, part * 11.2f + 10.1f};
                for (unsigned j = 0; j < 2; j++) {
                    paint(&d, theme, times[j], 1.0f);
                    assert(calls > 0 && plates == 1);
                    assert(meshes == (part >= 2 && j == 1 ? 1 : part == 3));
                }
            }
            paint(&d, theme, 1, 1);
            if (!reload)
                before[theme] = geometry;
            assert(before[theme] == geometry);
            paint(&d, theme, 2, 1);
            assert(before[theme] != geometry);
        }
        for (int cycle = 0; cycle < 32; cycle++) {
            float t = 33.7f + cycle * 44.8f;
            paint(&d, cycle % 7, t, 1);
            assert(meshes == 1 && mesh_geometry);
            if (!reload)
                mesh_before[cycle] = mesh_geometry;
            assert(mesh_before[cycle] == mesh_geometry);
            for (int step = 1; step <= 16; step++) {
                paint(&d, cycle % 7, t + step * 0.5f, 1);
                assert(meshes == 1 && mesh_geometry != mesh_before[cycle]);
            }
        }
        paint(&d, 0, 1, 0);
        assert(!calls && !meshes);
        paint(&d, 0, 1, 0.5f);
        assert(plates == 1 && overlay_alpha >= 127 && overlay_alpha <= 128);
        paint(&d, 0, 1, NAN);
        assert(!calls);
        paint(&d, 0, INFINITY, 1);
        assert(!calls);
        have_plate = 0;
        paint(&d, 0, 1, 1);
        assert(calls && !plates);
        have_plate = 1;
        display.triangles = NULL;
        paint(&d, 1, 35, 1);
        assert(calls > 1 && !meshes);
        display.triangles = triangles;
        mesh_result = -1;
        paint(&d, 1, 35, 1);
        assert(calls > 1 && meshes == 1);
        d.blit_scaled = NULL;
        paint(&d, 0, 1, 1);
        assert(calls > 1 && !plates);
        d.blit_scaled = blit;
        assert(!m->suspend(ctx) && !m->resume(ctx));
        assert(!m->quiesce(ctx) && !m->quiesce(ctx) && !saver);
        m->stop(ctx);
        m->destroy(ctx);
        assert(!dlclose(lib));
    }
    puts("saver: seven themes, holds/morphs, fades, mesh/sprite fallbacks and DSO reload passed");
    return 0;
}
