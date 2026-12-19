/* MB230 private EGL/GLES owner; EGL-SCENE records the initial pbuffer contract.
 * open_window is an explicit hardware-changing extension; open stays offscreen.
 * Neither path initializes platform HAL. All calls
 * must stay on the creating process/thread. No shared contexts or callbacks.
 */
#ifndef OPENAURORA_SCENE_GLES_H
#define OPENAURORA_SCENE_GLES_H
#include <stddef.h>
#include <stdint.h>
#include "openaurora/font_draw.h"
typedef struct oa_scene_gles oa_scene_gles;
/* *scene must be NULL. Failure can retain a partially initialized owner there;
 * call close until successful before releasing its code/library dependencies. */
int oa_scene_gles_open(oa_scene_gles **scene, unsigned width, unsigned height);
/* Native fbdev display1 window; affects real scanout. Caller must establish the
 * FRAMEBUFFER_2 and MALI_MAU_SWITCH profile from firmware and preserve/restore
 * hardware state. Not a harmless query. Dimensions are retained internally. */
int oa_scene_gles_open_window(oa_scene_gles **scene, unsigned width, unsigned height);
/* Input: tightly packed, top-down straight RGBA scene. Output: tightly packed
 * bottom-up premultiplied RGBA from glReadPixels, not framebuffer BGRA.
 * Pbuffer output needs width*height*4 bytes. A window requires NULL output/size0
 * and commits through eglSwapBuffers instead. Nonnull input needs full size;
 * NULL input/size0 reuses a previously uploaded texture. Input is borrowed only through this
 * synchronous call. Types0..8 use the recovered quad;0 is identity, others fade
 * by progress0..1. A return0 proves readback, not scanout or audible/TV parity. */
int oa_scene_gles_render(oa_scene_gles *scene, const uint8_t *rgba, size_t input_size,
                         int type, float progress, uint8_t *bottom_up, size_t output_size);
/* Upload a full or partial top-down RGBA region into the retained scene
 * texture. A partial region requires a prior full upload; the first upload
 * must cover 0,0,width,height. Does not draw or swap. */
int oa_scene_gles_upload(oa_scene_gles *scene, const uint8_t *rgba, size_t input_size,
                         unsigned x, unsigned y, unsigned width, unsigned height);
/* Direct coverage textures, not CPU-precomposited glyph RGBA. Input is borrowed
 * through the synchronous render/readback/swap. Caller owns text layout and
 * supplies absolute top-down glyph rectangles (bearings already included).
 * Tight width*height coverage bytes; optional clip is copied, never followed.
 * This lower API does not yet add glyph commands to the broker/UI service ABI. */
struct oa_scene_glyph {
    int x,y,width,height;
    const uint8_t *coverage;
    size_t coverage_size;
    uint8_t rgba[4];
    int clipped;
    struct oa_font_clip clip;
};
/* Identity base scene plus ordered glyphs, then the vendor's RGBA FBO sampling
 * pass. Its second SRC_ALPHA blend attenuates translucent RGB again; output
 * retains bottom-up RGBA storage, but is not ordinary single-pass premultiplication.
 * Existing output sizes and owner checks apply. NULL base reuses the cached
 * RGBA image. Maximum4096 glyphs,64MiB total coverage per call (project limits).
 * Validation precedes drawing.
 * Generic full-scene effects remain in render(); text/effects integration in
 * the broker/service pipeline is still pending. */
int oa_scene_gles_render_glyphs(oa_scene_gles *scene,const uint8_t *rgba,size_t input_size,
                               const struct oa_scene_glyph *glyphs,size_t count,
                               uint8_t *bottom_up,size_t output_size);
/* Composited quads (display.renderer=egl-comp): textured/colored
 * rectangles in top-down pixel coordinates, drawn in order into an
 * FBO, then sampled through the same fullscreen transition quad as
 * render() (types 0..8). pixels!=NULL draws a textured quad sampled
 * from the sw×sh RGBA image (rgba[3] is the alpha tint); pixels==NULL
 * draws a solid rgba quad. replace!=0 draws without blending (exact
 * replacement, matching display.patch semantics). Large stable
 * images (>256KiB) are texture-cached by (pointer,size,sampled hash);
 * smaller/transient images upload into a scratch texture per quad.
 * Output/window rules match render(). Synchronous: borrowed pixels
 * are consumed before return. */
struct oa_scene_quad {
    int x, y, w, h;
    uint8_t rgba[4];
    const uint8_t *pixels;
    size_t pixels_size;
    int sw, sh;
    int replace;
    /* Glyph-atlas quads: pixels is the whole atlas image (sw/sh are
     * atlas dimensions), uv is the glyph sub-rect (u0,v0,u1,v1 with
     * v0 at the glyph top), rgba is the ink tint. atlas_refresh=1 on
     * the first atlas quad of a frame after the atlas changed makes
     * the worker re-upload the atlas texture once. */
    float uv[4];
    int atlas;
    int atlas_refresh;
    /* Ordered mesh command: a range in the vertices supplied by set_mesh.
     * Zero mesh_count keeps the ordinary quad semantics. */
    int mesh_first, mesh_count;
};
int oa_scene_gles_render_quads(oa_scene_gles *scene,
                               const struct oa_scene_quad *quads, size_t count,
                               int type, float progress,
                               uint8_t *bottom_up, size_t output_size);
/* Capture variant: like render_quads but renders into the back comp
 * FBO and reads it back as top-down straight RGBA, WITHOUT the
 * transition/present pass (no swap, comp_front not advanced, panel
 * unchanged). Window scenes are allowed; output_size must cover
 * width*height*4. Zero quads reads back the retained front frame. */
int oa_scene_gles_render_quads_capture(oa_scene_gles *scene,
                                       const struct oa_scene_quad *quads, size_t count,
                                       uint8_t *top_down_rgba, size_t output_size);
/* Borrowed until the next render_quads on this scene. NULL clears it.
 * Drawn at mesh commands in the quad stream, before the transition pass. */
struct oa_mesh_vert;
void oa_scene_gles_set_mesh(oa_scene_gles *scene, const struct oa_mesh_vert *verts, int n);
/* External video layer under the comp scene (screensaver/intro):
 * uploads one frame of YUV420 planes (borrowed through the call;
 * stride >= active width, chroma rows are interleaved UV). The
 * layer is drawn cover-fit in render_quads pass 2 under the scene
 * FBO; opacity (0..1) multiplies the converted color (fade). */
int oa_scene_gles_set_video(oa_scene_gles *scene, const void *y_plane, const void *uv_plane,
                            unsigned width, unsigned height, unsigned stride_y, unsigned stride_uv);
void oa_scene_gles_set_video_opacity(oa_scene_gles *scene, float opacity);
void oa_scene_gles_clear_video(oa_scene_gles *scene);
/* Blocking completion of preceding work on this owned context. Does not prove
 * physical scanout. Separate process uses this before releasing frame input. */
int oa_scene_gles_finish(oa_scene_gles *scene);
/* NULL is idempotent. Failure retains the owner and unfinished EGL handles;
 * retry on the same thread. Success releases all handles and sets *scene=NULL. */
int oa_scene_gles_close(oa_scene_gles **scene);
void oa_scene_gles_error(const oa_scene_gles *scene, char *out, size_t size);
#endif
