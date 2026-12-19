/* Real GPU regression/benchmark; no native window, framebuffer, swaps or HAL.
 * Deliberately opt-in, never part of make check. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "openaurora/scene_gles.h"
#include "openaurora/services.h"

static double millis(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0;
    return (double)t.tv_sec * 1000 + (double)t.tv_nsec / 1000000;
}
static int report(oa_scene_gles *scene)
{
    char error[160];
    oa_scene_gles_error(scene, error, sizeof error);
    fprintf(stderr, "%s errno=%d\n", error, errno);
    return 1;
}
struct foreign_call { oa_scene_gles *scene; int rejected; };
static void *foreign_thread(void *arg)
{
    struct foreign_call *call = arg;
    unsigned char input[512] = {0}, output[512];
    oa_scene_gles *copy = call->scene;
    call->rejected = oa_scene_gles_render(copy, input, sizeof input, 0, 1, output, sizeof output) == -1 &&
                     errno == EPERM;
    call->rejected = call->rejected && oa_scene_gles_close(&copy) == -1 && errno == EPERM && copy == call->scene;
    return NULL;
}
static int pixel_tests(oa_scene_gles *scene)
{
    unsigned char input[8*16*4], output[sizeof input];
    for (unsigned y = 0; y < 16; y++)
        for (unsigned x = 0; x < 8; x++) {
            size_t at = (y*8+x)*4;
            input[at] = (unsigned char)(x*16); input[at+1] = (unsigned char)(y*16);
            input[at+2] = 80; input[at+3] = 255;
        }
    if (oa_scene_gles_render(scene, NULL, 0, 0, 1, output, sizeof output) != -1 || errno != ENODATA) return 1;
    struct foreign_call call = {.scene = scene};
    pthread_t thread;
    if (pthread_create(&thread, NULL, foreign_thread, &call)) return 1;
    if (pthread_join(thread, NULL) || !call.rejected) {
        /* A broken close guard could have freed the parent's owner. Do not
         * dereference it during failed-test cleanup or abandon a live join. */
        fputs("GPU thread-ownership regression failed\n", stderr);
        _Exit(1);
    }
    for (int type = 0; type <= 8; type++) {
        if (oa_scene_gles_render(scene, type ? NULL : input, type ? 0 : sizeof input,
                                  type, 1, output, sizeof output))
            return report(scene);
        for (unsigned y = 0; y < 16; y++)
            if (memcmp(output + (15-y)*8*4, input + y*8*4, 8*4)) {
                fprintf(stderr, "identity/orientation mismatch type=%d row=%u\n", type, y); return 1;
            }
    }
    if (oa_scene_gles_render(scene, input, sizeof input, 1, 0.5f, output, sizeof output))
        return report(scene);
    unsigned upper = output[((15-4)*8+3)*4+1], lower = output[((15-5)*8+5)*4+1];
    printf("keystone filtered green upper=%u lower=%u; CPU golden27/33\n", upper, lower);
    if (upper < 25 || upper > 29 || lower < 31 || lower > 35) return 1;
    if (oa_scene_gles_render(scene, input, sizeof input, 6, 0, output, sizeof output))
        return report(scene);
    for (unsigned i = 0; i < sizeof output; i++) if (output[i]) return 1;
    if (oa_scene_gles_render(scene, input, sizeof input, 6, 0.5f, output, sizeof output))
        return report(scene);
    /* Top-row red0, green0, blue80 at half alpha -> premultiplied blue40. */
    const unsigned char *top = output + 15*8*4;
    if (top[0] || top[1] || top[2] < 39 || top[2] > 41 || top[3] < 127 || top[3] > 128) return 1;
    if (oa_scene_gles_render(scene, input, sizeof input-1, 6, 0.5f, output, sizeof output) != -1 ||
        errno != EINVAL) return 1;
    /* Comp crossfade: the previous committed frame must stay frozen
     * for the whole fade. Two frames at progress 0.25 (red->blue)
     * must both read ~75% red / 25% blue; advancing the ping-pong
     * front per fade frame makes the second one pure blue. */
    {
        struct oa_scene_quad q;
        memset(&q, 0, sizeof q);
        q.w = 8; q.h = 16; q.replace = 1; q.rgba[3] = 255;
        q.rgba[0] = 255;
        if (oa_scene_gles_render_quads(scene, &q, 1, 0, 1, output, sizeof output))
            return report(scene);
        if (output[0] < 250 || output[1] > 5 || output[2] > 5) return 1;
        q.rgba[0] = 0; q.rgba[2] = 255;
        for (int rep = 0; rep < 2; rep++) {
            if (oa_scene_gles_render_quads(scene, &q, 1, 6, 0.25f, output, sizeof output))
                return report(scene);
            if (output[0] < 185 || output[0] > 197 || output[1] > 5 ||
                output[2] < 58 || output[2] > 70 || output[3] < 250) {
                fprintf(stderr, "comp crossfade rep=%d rgb=%u,%u,%u a=%u (want ~191,0,64,255)\n",
                        rep, output[0], output[1], output[2], output[3]);
                return 1;
            }
        }
        if (oa_scene_gles_render_quads(scene, &q, 1, 6, 0.75f, output, sizeof output))
            return report(scene);
        if (output[0] < 58 || output[0] > 70 || output[2] < 185 || output[2] > 197) return 1;
        if (oa_scene_gles_render_quads(scene, &q, 1, 0, 1, output, sizeof output))
            return report(scene);
        if (output[2] < 250 || output[0] > 5) return 1;
        q.rgba[1] = 255; q.rgba[2] = 0;
        if (oa_scene_gles_render_quads(scene, &q, 1, 6, 0.5f, output, sizeof output))
            return report(scene);
        if (output[0] > 5 || output[1] < 122 || output[1] > 133 ||
            output[2] < 122 || output[2] > 133) return 1;
        puts("comp crossfade prev-frame freeze passed");
    }
    /* A mesh before an opaque label must stay behind it. A second mesh
     * after that label must still draw, and the next quad must keep its UVs. */
    {
        struct oa_mesh_vert verts[6] = {{.x = -20, .y = -20, .nz = -1, .rgba = {255, 0, 0, 255}},
                                        {.x = 28, .y = -20, .nz = -1, .rgba = {255, 0, 0, 255}},
                                        {.x = 4, .y = 60, .nz = -1, .rgba = {255, 0, 0, 255}},
                                        {.x = -20, .y = -20, .nz = -1, .rgba = {0, 0, 255, 255}},
                                        {.x = 28, .y = -20, .nz = -1, .rgba = {0, 0, 255, 255}},
                                        {.x = 4, .y = 60, .nz = -1, .rgba = {0, 0, 255, 255}}};
        struct oa_scene_quad q[] = {{.mesh_count = 3},
                                    {.w = 8, .h = 16, .rgba = {0, 255, 0, 255}},
                                    {.mesh_first = 3, .mesh_count = 3},
                                    {.x = 4, .w = 4, .h = 16, .rgba = {0, 255, 0, 255}}};
        oa_scene_gles_set_mesh(scene, verts, 6);
        if (oa_scene_gles_render_quads(scene, q, 4, 0, 1, output, sizeof output))
            return report(scene);
        const unsigned char *left = output + ((15 - 8) * 8 + 1) * 4;
        const unsigned char *right = output + ((15 - 8) * 8 + 6) * 4;
        if (left[0] > 5 || left[1] > 5 || left[2] < 200 || right[0] > 5 || right[1] < 250 ||
            right[2] > 5) {
            fputs("mesh/quad command order or attribute restoration failed\n", stderr);
            return 1;
        }
        const int bad[][2] = {{-3, 3}, {0, -3}, {0, 4}, {3, 6}, {2147483646, 3}};
        for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            q[0].mesh_first = bad[i][0];
            q[0].mesh_count = bad[i][1];
            if (oa_scene_gles_render_quads(scene, q, 1, 0, 1, output, sizeof output) != -1 ||
                errno != EINVAL)
                return 1;
        }
        oa_scene_gles_set_mesh(scene, NULL, 0);
        q[0].mesh_first = 0;
        q[0].mesh_count = 3;
        if (oa_scene_gles_render_quads(scene, q, 1, 0, 1, output, sizeof output) != -1 ||
            errno != EINVAL)
            return 1;
        puts("ordered meshes/label overlays, attribute restoration and invalid ranges passed");
    }
    puts("small GPU identity/orientation, triangle/filter, fade, cached texture, bounds and thread ownership passed");
    return 0;
}
int main(void)
{
    oa_scene_gles *scene = NULL;
    int result = 1;
    unsigned char *input = NULL, *output = NULL;
    if (oa_scene_gles_open(&scene, 8, 16)) { (void)report(scene); goto cleanup; }
    if (pixel_tests(scene)) goto cleanup;
    if (oa_scene_gles_close(&scene)) { (void)report(scene); goto cleanup; }
    const size_t bytes = 1920u*1080u*4u;
    input = malloc(bytes); output = malloc(bytes);
    if (!input || !output) goto cleanup;
    for (unsigned y = 0; y < 1080; y++)
        for (unsigned x = 0; x < 1920; x++) {
            size_t at = ((size_t)y*1920+x)*4;
            input[at] = (unsigned char)((x/240)*32); input[at+1] = (unsigned char)((y/135)*32);
            input[at+2] = 80; input[at+3] = 255;
        }
    if (oa_scene_gles_open(&scene, 1920, 1080)) { (void)report(scene); goto cleanup; }
    for (int type = 0; type <= 8; type++) {
        double began = millis();
        for (int step = 0; step <= 4; step++)
            if (oa_scene_gles_render(scene, input, bytes, type, (float)step/4, output, bytes)) {
                (void)report(scene); goto cleanup;
            }
        printf("GPU type=%d five uploads/renders/readbacks elapsed_ms=%.2f\n", type, millis()-began);
        fflush(stdout);
    }
    result = 0;
cleanup:
    if (oa_scene_gles_close(&scene)) { (void)report(scene); result = 1; }
    free(input); free(output);
    puts(result ? "GPU scene test failed" : "GPU scene/reopen/cleanup passed");
    return result;
}
