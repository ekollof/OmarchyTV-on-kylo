/* Model invariants supplement the real-DSO tests in saver.c. No TV access. */
#include <assert.h>
#include <float.h>
#include "../modules/saver/saver.c"
#ifdef OA_SAVER_MESA
#include "openaurora/scene_gles.h"
#endif

static int colors[6][3] = {{100, 200, 230}, {185, 150, 140}, {245, 235, 220},
                           {100, 180, 120}, {235, 125, 65},  {245, 205, 70}};

/** @brief Check model-specific geometry, reflected teapot data and toroid seams. */
static void check_models(void)
{
    for (unsigned i = 0; i < sizeof saver_teapot_patches / sizeof saver_teapot_patches[0]; i++)
        for (int j = 0; j < 16; j++)
            assert(saver_teapot_patches[i][j] <
                   sizeof saver_teapot_points / sizeof saver_teapot_points[0]);
    for (int object = 0; object < SAVER_OBJECTS; object++) {
        const struct saver_sample(*model)[SAVER_GRID][SAVER_GRID] = saver_model(object);
        float lo[3] = {FLT_MAX, FLT_MAX, FLT_MAX}, hi[3] = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
        int eye_patches = 0;
        for (int patch = 0; patch < SAVER_PATCHES; patch++) {
            if (object == SAVER_CUBE) {
                int planes = 0;
                for (int axis = 0; axis < 3; axis++) {
                    float plane = model[patch][0][0].p[axis];
                    int flat = fabsf(fabsf(plane) - 1) < 0.00001f;
                    for (int y = 0; y < SAVER_GRID; y++)
                        for (int x = 0; x < SAVER_GRID; x++)
                            flat &= fabsf(model[patch][y][x].p[axis] - plane) < 0.00001f;
                    planes += flat;
                }
                assert(planes); /* Whole patches are planar cube faces, not a bevelled sphere. */
            }
            if (object <= SAVER_PYRAMID) {
                const float *a = model[patch][0][0].p, *b = model[patch][1][0].p;
                const float *c = model[patch][1][1].p;
                float u[3], v[3], normal[3], dot = 0;
                for (int k = 0; k < 3; k++) {
                    u[k] = b[k] - a[k];
                    v[k] = c[k] - a[k];
                }
                normal[0] = u[1] * v[2] - u[2] * v[1];
                normal[1] = u[2] * v[0] - u[0] * v[2];
                normal[2] = u[0] * v[1] - u[1] * v[0];
                for (int k = 0; k < 3; k++)
                    dot += normal[k] * (a[k] + b[k] + c[k]);
                assert(dot >= -0.00001f); /* Closed convex poses face outward. */
            }
            eye_patches += model[patch][0][0].ink == 6;
            for (int y = 0; y < SAVER_GRID; y++) {
                for (int x = 0; x < SAVER_GRID; x++) {
                    const struct saver_sample *s = &model[patch][y][x];
                    float radius = 0, edge = 0;
                    assert(s->ink >= 0 && s->ink <= 6);
                    for (int k = 0; k < 3; k++) {
                        assert(isfinite(s->p[k]) && fabsf(s->p[k]) < 2);
                        lo[k] = fminf(lo[k], s->p[k]);
                        hi[k] = fmaxf(hi[k], s->p[k]);
                        radius += s->p[k] * s->p[k];
                        edge = fmaxf(edge, fabsf(s->p[k]));
                    }
                    switch (object) {
                        case SAVER_SPHERE:
                            assert(fabsf(radius - 1) < 0.00001f);
                            break;
                        case SAVER_CUBE:
                            assert(fabsf(edge - 1) < 0.00001f);
                            break;
                        case SAVER_TORUS: {
                            float r = hypotf(s->p[0], s->p[1]);
                            assert(r > 0.49f && r < 1.07f); /* A real hole, not a closed blob. */
                            assert(fabsf((r - 0.78f) * (r - 0.78f) + s->p[2] * s->p[2] -
                                         0.28f * 0.28f) < 0.00001f);
                            break;
                        }
                        default:
                            break;
                    }
                }
            }
        }
        assert(lo[0] < -0.5f && hi[0] > 0.5f && hi[1] - lo[1] > 1);
        assert(eye_patches == (object == SAVER_DUCK ? 4 : 0));
        if (object == SAVER_TEAPOT)
            assert(lo[0] < -1.5f && hi[0] > 1.5f && lo[1] < -1 && hi[1] > 0.9f);
    }
    {
        float a[3], b[3];
        saver_teapot(0, 0.2f, 0.3f, a);
        saver_teapot(1, 0.8f, 0.3f, b);
        assert(fabsf(a[0] - b[0]) < 0.00001f && fabsf(a[1] - b[1]) < 0.00001f);
        assert(fabsf(a[2] + b[2]) < 0.00001f && fabsf(a[2]) > 0.01f);
        for (int object = SAVER_TORUS; object <= SAVER_KNOT; object++) {
            saver_object_sample(object, 0, 0, 0.3f, a);
            saver_object_sample(object, 7, 1, 0.3f, b);
            for (int k = 0; k < 3; k++)
                assert(fabsf(a[k] - b[k]) < 0.00001f);
        }
        saver_object_sample(SAVER_PYRAMID, 0, 0, 0, a);
        saver_object_sample(SAVER_PYRAMID, 24, 0, 1, b);
        assert(fabsf(a[0]) + fabsf(a[2]) + fabsf(b[0]) + fabsf(b[2]) < 0.00001f);
        assert(a[1] < -1 && b[1] > 1); /* Distinct apex and closed base centre. */
    }
}

/** @brief Check smooth boundaries, full-cycle return and the fixed service budget. */
static void check_morphs(void)
{
    struct oa_mesh_vert left[SAVER_MESH_VERTS], right[SAVER_MESH_VERTS];
    const float boundaries[] = {36.4f, 38, 40.8f, 42.4f, 44.8f, 46.8f, 64.4f, 628.3185307f};
    int a, b;
    float blend;
    saver_object_schedule(33.6f, 0, &a, &b, &blend);
    assert(a == SAVER_CUBE && b == SAVER_SPHERE && blend == 0);
    saver_object_schedule(37.2f, 0, &a, &b, &blend);
    assert(a == SAVER_CUBE && b == SAVER_SPHERE && fabsf(blend - 0.5f) < 0.00001f);
    saver_object_schedule(64.4f, 0, &a, &b, &blend);
    assert(a == SAVER_CUBE && b == SAVER_SPHERE && blend < 0.00001f);
    for (int theme = 0; theme < 7; theme++) {
        for (unsigned i = 0; i < sizeof boundaries / sizeof boundaries[0]; i++) {
            int n =
                saver_mesh_object(left, colors, 1920, 1080, boundaries[i] - 0.001f, 1, 1, theme);
            assert(n == SAVER_MESH_VERTS && n <= 1536);
            assert(saver_mesh_object(right, colors, 1920, 1080, boundaries[i] + 0.001f, 1, 1,
                                     theme) == n);
            for (int j = 0; j < n; j++) {
                assert(fabsf(left[j].x - right[j].x) < 2 && fabsf(left[j].y - right[j].y) < 2 &&
                       fabsf(left[j].z - right[j].z) < 2);
                assert(isfinite(right[j].nx) && isfinite(right[j].ny) && isfinite(right[j].nz));
                assert(right[j].rgba[3] > 0 && right[j].rgba[3] <= 235);
            }
        }
    }
    assert(!saver_mesh_object(left, colors, 1920, 1080, 35, 0, 1, 0));
    assert(!saver_mesh_object(left, colors, 1920, 1080, 35, 1, 0, 0));
}

#ifdef OA_SAVER_MESA
/** @brief Render seven held models and a duck/teapot morph through the production GLES path. */
static void preview(const char *path)
{
    enum { W = 400, H = 400, COLS = 4, ROWS = 2 };
    oa_scene_gles *scene = NULL;
    unsigned char *sheet = malloc((size_t)W * H * COLS * ROWS * 3);
    unsigned char *pixels = malloc((size_t)W * H * 4);
    struct oa_mesh_vert verts[SAVER_MESH_VERTS];
    FILE *file;
    assert(sheet && pixels && !oa_scene_gles_open(&scene, W, H));
    for (int object = 0; object < 8; object++) {
        struct oa_scene_quad q[] = {{.w = W, .h = H, .rgba = {9, 8, 9, 255}, .replace = 1},
                                    {.mesh_count = SAVER_MESH_VERTS}};
        assert(saver_mesh_object(verts, colors, W, H, object < 7 ? 0 : 37.2f, 1, 1,
                                 object < 7 ? object : SAVER_DUCK) == SAVER_MESH_VERTS);
        oa_scene_gles_set_mesh(scene, verts, SAVER_MESH_VERTS);
        assert(!oa_scene_gles_render_quads(scene, q, 2, 0, 1, pixels, (size_t)W * H * 4));
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                size_t dst =
                    ((size_t)(object / COLS * H + y) * COLS * W + object % COLS * W + x) * 3;
                memcpy(sheet + dst, pixels + ((size_t)(H - 1 - y) * W + x) * 4, 3);
            }
    }
    assert(!oa_scene_gles_close(&scene));
    file = fopen(path, "wb");
    assert(file);
    assert(fprintf(file, "P6\n%d %d\n255\n", W * COLS, H * ROWS) > 0);
    assert(fwrite(sheet, 1, (size_t)W * H * COLS * ROWS * 3, file) ==
           (size_t)W * H * COLS * ROWS * 3);
    assert(!fclose(file));
    free(sheet);
    free(pixels);
}
#endif

/** @brief Run analytic model checks; the optional Mesa build also writes a contact sheet. */
int main(int argc, char **argv)
{
    check_models();
    check_morphs();
#ifdef OA_SAVER_MESA
    assert(argc == 2);
    preview(argv[1]);
#else
    (void)argc;
    (void)argv;
#endif
    puts("saver meshes: seven model invariants, continuous morphs, bounds and fade endpoints "
         "passed");
    return 0;
}
