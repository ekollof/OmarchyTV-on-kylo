#include <errno.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include "openaurora/scene_gles.h"
#include "openaurora/services.h"
#include "openaurora/ui_anim.h"
#include "openaurora/glyph_quad.h"

struct oa_scene_gles {
    EGLDisplay display;
    EGLSurface surface;
    EGLContext context;
    int initialized, bound, ready, window, uploaded;
    uint16_t native_window[2]; /* ICE_OsdPlaneOpen allocates width/height as four bytes */
    unsigned width, height;
    size_t bytes;
    pid_t pid;
    pthread_t thread;
    GLuint program, texture;
    GLint opacity;
    GLuint glyph_program,glyph_texture,glyph_buffer;
    GLuint text_framebuffer,text_texture,text_program,text_buffer;
    GLint text_opacity;
    GLint glyph_colour,glyph_image;
    unsigned max_texture;
    int glyph_ready;
    GLuint comp_program,comp_buffer,comp_framebuffer,comp_texture,comp_white,comp_scratch;
    GLuint comp_atlas_tex;
    int comp_atlas_w, comp_atlas_h;
    GLuint comp_texture2, comp_mix_program;
    GLint comp_mix_prev, comp_mix_curr, comp_mix_v;
    int comp_front; /* ping-pong: texture index of last committed comp frame, -1 none */
    GLint comp_tint,comp_image;
    int comp_ready;
    GLuint mesh_program;
    GLuint comp_depth;
    GLint mesh_view;
    int mesh_ready;
    const struct oa_mesh_vert *mesh_v;
    int mesh_n;
    struct { const uint8_t *key; int sw,sh; uint64_t hash; GLuint tex; }
        comp_cache[288]; /* 0..31 large tier, 32..287 small tier */
    GLuint video_program, video_y_tex, video_uv_tex;
    GLint video_y_loc, video_uv_loc, video_opacity_loc;
    unsigned video_w, video_h;
    float video_opacity;
    int video_active, video_ready;
    unsigned comp_cache_next, comp_small_next;
    float *comp_batch;              /* accumulated quad verts (24 floats each) */
    GLuint *comp_batch_tex;
    float *comp_batch_tint;         /* 4 floats per quad */
    unsigned char *comp_batch_replace;
    size_t comp_batch_n, comp_batch_cap;
    const char *operation;
    EGLint egl_error;
    GLenum gl_error;
};
static int fail(oa_scene_gles *s, const char *operation)
{
    s->operation = operation;
    s->egl_error = eglGetError();
    errno = EIO;
    return -1;
}
static int owned(const oa_scene_gles *s)
{
    if (!s) { errno = ENODEV; return -1; }
    if (s->pid != getpid() || !pthread_equal(s->thread, pthread_self())) {
        errno = EPERM; return -1;
    }
    return 0;
}
static int gl_ok(oa_scene_gles *s, const char *operation)
{
    s->gl_error = glGetError();
    return s->gl_error == GL_NO_ERROR ? 0 : fail(s, operation);
}
static GLuint shader(oa_scene_gles *s, GLenum kind, const char *source)
{
    GLuint object = glCreateShader(kind);
    if (!object) { (void)fail(s, "create shader"); return 0; }
    glShaderSource(object, 1, &source, NULL);
    glCompileShader(object);
    GLint compiled = 0;
    glGetShaderiv(object, GL_COMPILE_STATUS, &compiled);
    if (!compiled) {
        glDeleteShader(object);
        (void)fail(s, "compile shader");
        return 0;
    }
    return object;
}
static int open_scene(oa_scene_gles **out, unsigned width, unsigned height, int window)
{
    if (!out || !width || !height || width > INT_MAX || height > INT_MAX ||
        width > SIZE_MAX / 4 / height || (window && (width > UINT16_MAX || height > UINT16_MAX))) {
        errno = EINVAL; return -1;
    }
    if (*out) { errno = EBUSY; return -1; }
    if (eglGetCurrentContext() != EGL_NO_CONTEXT) { errno = EBUSY; return -1; }
    oa_scene_gles *s = calloc(1, sizeof *s);
    if (!s) return -1;
    s->display = EGL_NO_DISPLAY; s->surface = EGL_NO_SURFACE; s->context = EGL_NO_CONTEXT;
    s->width = width; s->height = height; s->bytes = (size_t)width * height * 4;
    s->window = window;
    s->native_window[0] = (uint16_t)width; s->native_window[1] = (uint16_t)height;
    s->pid = getpid(); s->thread = pthread_self(); s->operation = "allocate owner";
    *out = s; /* retain partial initialization until close succeeds */
    s->display = eglGetDisplay((EGLNativeDisplayType)(uintptr_t)1);
    if (s->display == EGL_NO_DISPLAY) return fail(s, "get display1");
    if (!eglInitialize(s->display, NULL, NULL)) return fail(s, "initialize display");
    s->initialized = 1;
    if (!eglBindAPI(EGL_OPENGL_ES_API)) return fail(s, "bind ES API");
    const EGLint attrs[] = {EGL_SURFACE_TYPE, window ? EGL_WINDOW_BIT : EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
        EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 0, EGL_STENCIL_SIZE, 0, EGL_NONE};
    EGLConfig config;
    EGLint count = 0;
    if (!eglChooseConfig(s->display, attrs, &config, 1, &count) || count != 1)
        return fail(s, "choose pbuffer config");
    const EGLint dimensions[] = {EGL_WIDTH, (EGLint)width, EGL_HEIGHT, (EGLint)height, EGL_NONE};
    if (window) {
        const EGLint surface_attrs[] = {EGL_NONE};
        s->surface = eglCreateWindowSurface(s->display, config,
            (EGLNativeWindowType)(uintptr_t)s->native_window, surface_attrs);
    } else {
        s->surface = eglCreatePbufferSurface(s->display, config, dimensions);
    }
    if (s->surface == EGL_NO_SURFACE) return fail(s, "create surface");
    EGLint actual_width = 0, actual_height = 0;
    if (!eglQuerySurface(s->display, s->surface, EGL_WIDTH, &actual_width) ||
        !eglQuerySurface(s->display, s->surface, EGL_HEIGHT, &actual_height) ||
        actual_width != (EGLint)width || actual_height != (EGLint)height)
        return fail(s, "surface dimensions");
    const EGLint version[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    s->context = eglCreateContext(s->display, config, EGL_NO_CONTEXT, version);
    if (s->context == EGL_NO_CONTEXT) return fail(s, "create ES2 context");
    if (!eglMakeCurrent(s->display, s->surface, s->surface, s->context))
        return fail(s, "make context current");
    s->bound = 1;
    /* Vsync-aligned swaps on the window surface: without an explicit
     * interval the driver default under MALI_MAU_SWITCH=0,0,0,0,0 can
     * flip mid-scanout (visible tearing on animated content). */
    if (window && !eglSwapInterval(s->display, 1))
        return fail(s, "set swap interval");
    GLint max_texture = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture);
    if (max_texture <= 0 || width > (unsigned)max_texture || height > (unsigned)max_texture)
        return fail(s, "texture dimensions");
    s->max_texture=(unsigned)max_texture;
    const char *vertex_source =
        "attribute vec2 position; attribute vec2 uv; varying mediump vec2 coord;"
        "void main(){gl_Position=vec4(position,0.0,1.0);coord=uv;}";
    const char *fragment_source =
        "precision mediump float; varying vec2 coord; uniform sampler2D image;"
        "uniform float opacity; void main(){gl_FragColor=texture2D(image,coord);"
        "gl_FragColor.a*=opacity;}";
    GLuint vertex = shader(s, GL_VERTEX_SHADER, vertex_source);
    if (!vertex) return -1;
    GLuint fragment = shader(s, GL_FRAGMENT_SHADER, fragment_source);
    if (!fragment) { glDeleteShader(vertex); return -1; }
    s->program = glCreateProgram();
    glAttachShader(s->program, vertex); glAttachShader(s->program, fragment);
    glBindAttribLocation(s->program, 0, "position"); glBindAttribLocation(s->program, 1, "uv");
    glLinkProgram(s->program);
    glDeleteShader(vertex); glDeleteShader(fragment);
    GLint linked = 0;
    glGetProgramiv(s->program, GL_LINK_STATUS, &linked);
    if (!linked) return fail(s, "link scene program");
    glUseProgram(s->program);
    s->opacity = glGetUniformLocation(s->program, "opacity");
    GLint image = glGetUniformLocation(s->program, "image");
    if (s->opacity < 0 || image < 0) return fail(s, "scene uniforms");
    glUniform1i(image, 0);
    glActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &s->texture); glBindTexture(GL_TEXTURE_2D, s->texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)width, (GLsizei)height,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glViewport(0, 0, (GLsizei)width, (GLsizei)height);
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
    glClearColor(0, 0, 0, 0);
    glEnableVertexAttribArray(0); glEnableVertexAttribArray(1);
    glPixelStorei(GL_PACK_ALIGNMENT, 4); glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (gl_ok(s, "initialize scene state")) return -1;
    s->ready = 1;
    return 0;
}
int oa_scene_gles_open(oa_scene_gles **out, unsigned width, unsigned height)
{ return open_scene(out, width, height, 0); }
int oa_scene_gles_open_window(oa_scene_gles **out, unsigned width, unsigned height)
{ return open_scene(out, width, height, 1); }
static void scene_state(oa_scene_gles *s)
{
    glUseProgram(s->program);glBindBuffer(GL_ARRAY_BUFFER,0);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,s->texture);
    glEnableVertexAttribArray(0);glEnableVertexAttribArray(1);
    glPixelStorei(GL_UNPACK_ALIGNMENT,4);
}
static int glyph_init(oa_scene_gles *s)
{
    if(s->glyph_ready)return 0;
    GLenum pending;
    s->gl_error=GL_NO_ERROR;
    const char *vs="attribute vec4 position;attribute vec2 uv;varying vec2 coord;"
                   "void main(){gl_Position=position;coord=uv;}";
    const char *fs="precision mediump float;varying vec2 coord;uniform sampler2D mask;"
                   "uniform ivec4 ink;void main(){gl_FragColor=vec4(float(ink.r)/255.0,"
                   "float(ink.g)/255.0,float(ink.b)/255.0,"
                   "texture2D(mask,coord).a*(float(ink.a)/255.0));}";
    GLuint v=shader(s,GL_VERTEX_SHADER,vs);if(!v)return -1;
    GLuint f=shader(s,GL_FRAGMENT_SHADER,fs);
    if(!f){glDeleteShader(v);return -1;}
    s->glyph_program=glCreateProgram();
    if(!s->glyph_program){glDeleteShader(v);glDeleteShader(f);goto failed;}
    glAttachShader(s->glyph_program,v);glAttachShader(s->glyph_program,f);
    glBindAttribLocation(s->glyph_program,0,"position");
    glBindAttribLocation(s->glyph_program,1,"uv");
    glLinkProgram(s->glyph_program);glDeleteShader(v);glDeleteShader(f);
    GLint linked=0;glGetProgramiv(s->glyph_program,GL_LINK_STATUS,&linked);
    if(!linked)goto failed;
    s->glyph_colour=glGetUniformLocation(s->glyph_program,"ink");
    s->glyph_image=glGetUniformLocation(s->glyph_program,"mask");
    if(s->glyph_colour<0 || s->glyph_image<0)goto failed;
    glGenTextures(1,&s->glyph_texture);glGenBuffers(1,&s->glyph_buffer);
    if(!s->glyph_texture || !s->glyph_buffer || gl_ok(s,"initialize glyph objects"))goto failed;
    s->glyph_ready=1;return 0;
failed:
    pending=glGetError(); /* preserve errors already consumed by gl_ok */
    if(pending!=GL_NO_ERROR)s->gl_error=pending;
    if(s->glyph_texture)glDeleteTextures(1,&s->glyph_texture);
    if(s->glyph_buffer)glDeleteBuffers(1,&s->glyph_buffer);
    if(s->glyph_program)glDeleteProgram(s->glyph_program);
    s->glyph_texture=s->glyph_buffer=s->glyph_program=0;
    return fail(s,"initialize glyph program");
}
static int draw_glyphs(oa_scene_gles *s,const struct oa_scene_glyph *glyphs,size_t count)
{
    int rc=glyph_init(s);
    if(rc){scene_state(s);return rc;}
    glUseProgram(s->glyph_program);glBindBuffer(GL_ARRAY_BUFFER,s->glyph_buffer);
    glActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,s->glyph_texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT,1);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glUniform1i(s->glyph_image,0);
    for(size_t i=0;i<count;++i) {
        const struct oa_scene_glyph *g=glyphs+i;
        struct oa_glyph_quad q;
        int error=oa_glyph_quad_make((int)s->width,(int)s->height,g->x,g->y,g->width,g->height,
                                    g->clipped?&g->clip:NULL,&q);
        if(error==ENOENT || !g->rgba[3])continue;
        if(error){errno=error;rc=-1;break;}
        glTexImage2D(GL_TEXTURE_2D,0,GL_ALPHA,g->width,g->height,0,GL_ALPHA,GL_UNSIGNED_BYTE,g->coverage);
        glBufferData(GL_ARRAY_BUFFER,sizeof q.vertex,q.vertex,GL_STREAM_DRAW);
        glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,6*sizeof(float),0);
        glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,6*sizeof(float),(const void *)(uintptr_t)(4*sizeof(float)));
        const GLint ink[4]={g->rgba[0],g->rgba[1],g->rgba[2],g->rgba[3]};
        glUniform4iv(s->glyph_colour,1,ink);glDrawArrays(GL_TRIANGLE_FAN,0,4);
        if(gl_ok(s,"draw glyph")){rc=-1;break;}
    }
    scene_state(s);
    return rc?rc:gl_ok(s,"restore scene state after glyphs");
}
/* ---- composited quads (display.renderer=egl-comp) ----
 * Quads are drawn into an FBO, then sampled through the same
 * fullscreen transition quad as render(). Large stable images are
 * texture-cached by (pointer,size,sampled hash); small/transient
 * images upload into a scratch texture per quad. */
static uint64_t comp_hash(const uint8_t *p, size_t n)
{
    uint64_t h = 1469598103934665603ull ^ (uint64_t)n;
    size_t head = n > 4096 ? 4096 : n;
    for (size_t i = 0; i < head; i++) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    if (n > 4096) {
        const uint8_t *tail = p + n - 1024;
        for (size_t i = 0; i < 1024; i++) {
            h ^= tail[i];
            h *= 1099511628211ull;
        }
    }
    return h;
}
static int comp_init(oa_scene_gles *s)
{
    if (s->comp_ready) return 0;
    GLenum pending;
    s->gl_error = GL_NO_ERROR;
    const char *vs = "attribute vec4 position;attribute vec2 uv;varying vec2 coord;"
                     "void main(){gl_Position=position;coord=uv;}";
    const char *fs = "precision mediump float;varying vec2 coord;"
                     "uniform sampler2D image;uniform vec4 tint;"
                     "void main(){gl_FragColor=texture2D(image,coord)*tint;}";
    GLuint v = shader(s, GL_VERTEX_SHADER, vs); if (!v) return -1;
    GLuint f = shader(s, GL_FRAGMENT_SHADER, fs);
    if (!f) { glDeleteShader(v); return -1; }
    s->comp_program = glCreateProgram();
    if (!s->comp_program) { glDeleteShader(v); glDeleteShader(f); goto failed; }
    glAttachShader(s->comp_program, v); glAttachShader(s->comp_program, f);
    glBindAttribLocation(s->comp_program, 0, "position");
    glBindAttribLocation(s->comp_program, 1, "uv");
    glLinkProgram(s->comp_program); glDeleteShader(v); glDeleteShader(f);
    GLint linked = 0;
    glGetProgramiv(s->comp_program, GL_LINK_STATUS, &linked);
    if (!linked) goto failed;
    s->comp_tint = glGetUniformLocation(s->comp_program, "tint");
    s->comp_image = glGetUniformLocation(s->comp_program, "image");
    if (s->comp_tint < 0 || s->comp_image < 0) goto failed;
    glGenTextures(1, &s->comp_white);
    glGenTextures(1, &s->comp_scratch);
    glGenTextures(1, &s->comp_texture);
    glGenTextures(1, &s->comp_texture2);
    glGenFramebuffers(1, &s->comp_framebuffer);
    glGenBuffers(1, &s->comp_buffer);
    if (!s->comp_white || !s->comp_scratch || !s->comp_texture ||
        !s->comp_texture2 || !s->comp_framebuffer || !s->comp_buffer) goto failed;
    {
        const char *mvs = "attribute vec4 position;attribute vec2 uv;varying vec2 coord;"
                         "void main(){gl_Position=position;coord=uv;}";
        const char *mfs = "precision mediump float;varying vec2 coord;"
                         "uniform sampler2D previmg;uniform sampler2D currimg;"
                         "uniform float mixv;"
                         "void main(){gl_FragColor=mix(texture2D(previmg,coord),"
                         "texture2D(currimg,coord),mixv);}";
        GLuint mv = shader(s, GL_VERTEX_SHADER, mvs);
        if (!mv) goto failed;
        GLuint mf = shader(s, GL_FRAGMENT_SHADER, mfs);
        if (!mf) { glDeleteShader(mv); goto failed; }
        s->comp_mix_program = glCreateProgram();
        if (!s->comp_mix_program) { glDeleteShader(mv); glDeleteShader(mf); goto failed; }
        glAttachShader(s->comp_mix_program, mv);
        glAttachShader(s->comp_mix_program, mf);
        glBindAttribLocation(s->comp_mix_program, 0, "position");
        glBindAttribLocation(s->comp_mix_program, 1, "uv");
        glLinkProgram(s->comp_mix_program);
        glDeleteShader(mv); glDeleteShader(mf);
        GLint linked = 0;
        glGetProgramiv(s->comp_mix_program, GL_LINK_STATUS, &linked);
        if (!linked) goto failed;
        s->comp_mix_prev = glGetUniformLocation(s->comp_mix_program, "previmg");
        s->comp_mix_curr = glGetUniformLocation(s->comp_mix_program, "currimg");
        s->comp_mix_v = glGetUniformLocation(s->comp_mix_program, "mixv");
        if (s->comp_mix_prev < 0 || s->comp_mix_curr < 0 || s->comp_mix_v < 0)
            goto failed;
        glUseProgram(s->comp_mix_program);
        glUniform1i(s->comp_mix_prev, 0);
        glUniform1i(s->comp_mix_curr, 1);
    }
    glBindTexture(GL_TEXTURE_2D, s->comp_white);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    {
        const uint8_t white[4] = { 255, 255, 255, 255 };
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA,
                     GL_UNSIGNED_BYTE, white);
    }
    glBindTexture(GL_TEXTURE_2D, s->comp_scratch);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glBindTexture(GL_TEXTURE_2D, s->comp_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)s->width, (GLsizei)s->height,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindTexture(GL_TEXTURE_2D, s->comp_texture2);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)s->width, (GLsizei)s->height,
                 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glBindFramebuffer(GL_FRAMEBUFFER, s->comp_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           s->comp_texture, 0);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE || gl_ok(s, "allocate comp framebuffer"))
        goto failed;
    /* Depth is only for the mesh pass. A failed renderbuffer leaves the
     * color FBO as it was. */
    glGenRenderbuffers(1, &s->comp_depth);
    if (s->comp_depth) {
        glBindRenderbuffer(GL_RENDERBUFFER, s->comp_depth);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT16, (GLsizei)s->width,
                              (GLsizei)s->height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER,
                                  s->comp_depth);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
            gl_ok(s, "comp depth")) {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, 0);
            glDeleteRenderbuffers(1, &s->comp_depth);
            s->comp_depth = 0;
            while (glGetError() != GL_NO_ERROR)
                ;
        }
        glBindRenderbuffer(GL_RENDERBUFFER, 0);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    scene_state(s);
    s->comp_front = -1;
    s->comp_ready = 1;
    return 0;
failed:
    pending = glGetError();
    if (pending != GL_NO_ERROR) s->gl_error = pending;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (s->comp_framebuffer) glDeleteFramebuffers(1, &s->comp_framebuffer);
    if (s->comp_texture) glDeleteTextures(1, &s->comp_texture);
    if (s->comp_texture2) glDeleteTextures(1, &s->comp_texture2);
    if (s->comp_mix_program) glDeleteProgram(s->comp_mix_program);
    if (s->comp_scratch) glDeleteTextures(1, &s->comp_scratch);
    if (s->comp_white) glDeleteTextures(1, &s->comp_white);
    free(s->comp_batch); s->comp_batch = NULL;
    free(s->comp_batch_tex); s->comp_batch_tex = NULL;
    free(s->comp_batch_tint); s->comp_batch_tint = NULL;
    free(s->comp_batch_replace); s->comp_batch_replace = NULL;
    s->comp_batch_n = s->comp_batch_cap = 0;
    if (s->comp_buffer) glDeleteBuffers(1, &s->comp_buffer);
    if (s->comp_program) glDeleteProgram(s->comp_program);
    s->comp_framebuffer = s->comp_texture = s->comp_texture2 = s->comp_scratch = s->comp_white = 0;
    s->comp_buffer = s->comp_program = s->comp_mix_program = 0;
    s->comp_front = -1;
    scene_state(s);
    return fail(s, "initialize comp program");
}
static GLuint comp_texture_for(oa_scene_gles *s, const uint8_t *pixels,
                               int sw, int sh)
{
    size_t bytes = (size_t)sw * (size_t)sh * 4u;
    /* Two tiers so small-image churn (text strings) cannot evict the
     * large stable textures (wallpaper): large >256KiB use slots
     * 0..31, everything else slots 32..287. Hash validation makes
     * pointer reuse (arena copies, freed text buffers) safe: a stale
     * key with different sampled content misses and re-uploads. */
    unsigned lo, hi, slot;
    uint64_t hash = comp_hash(pixels, bytes);
    switch (bytes > 256u * 1024u) {
    case 1:
        lo = 0; hi = 32;
        break;
    default:
        lo = 32; hi = 288;
        break;
    }
    for (unsigned i = lo; i < hi; i++) {
        if (s->comp_cache[i].key == pixels && s->comp_cache[i].sw == sw &&
            s->comp_cache[i].sh == sh && s->comp_cache[i].hash == hash)
            return s->comp_cache[i].tex;
    }
    switch (lo) {
    case 0:
        slot = s->comp_cache_next++ & 31u;
        break;
    default:
        slot = 32u + (s->comp_small_next++ & 255u);
        break;
    }
    GLuint tex = s->comp_cache[slot].tex;
    if (!tex) glGenTextures(1, &tex);
    if (!tex) return 0;
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)sw, (GLsizei)sh, 0,
                 GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    s->comp_cache[slot].key = pixels;
    s->comp_cache[slot].sw = sw;
    s->comp_cache[slot].sh = sh;
    s->comp_cache[slot].hash = hash;
    s->comp_cache[slot].tex = tex;
    return tex;
}
static int video_init(oa_scene_gles *s)
{
    if (s->video_ready)
        return 0;
    const char *vs = "attribute vec4 position;attribute vec2 uv;varying vec2 coord;"
                     "void main(){gl_Position=position;coord=uv;}";
    const char *fs = "precision mediump float;varying vec2 coord;"
                     "uniform sampler2D yimg;uniform sampler2D uvimg;"
                     "uniform float opacity;"
                     "void main(){float y=texture2D(yimg,coord).r;"
                     "vec4 n=texture2D(uvimg,coord);vec2 uv=vec2(n.r,n.a);"
                     "float yy=y-0.0625;float u=uv.r-0.5;float v=uv.g-0.5;"
                     "vec3 c=vec3(yy+1.402*v,yy-0.344*u-0.714*v,yy+1.772*u);"
                     "gl_FragColor=vec4(clamp(c,0.0,1.0)*opacity,1.0);}";
    GLuint v = shader(s, GL_VERTEX_SHADER, vs);
    if (!v)
        return -1;
    GLuint f = shader(s, GL_FRAGMENT_SHADER, fs);
    if (!f) {
        glDeleteShader(v);
        return -1;
    }
    s->video_program = glCreateProgram();
    if (!s->video_program) {
        glDeleteShader(v);
        glDeleteShader(f);
        return fail(s, "video program");
    }
    glAttachShader(s->video_program, v);
    glAttachShader(s->video_program, f);
    glBindAttribLocation(s->video_program, 0, "position");
    glBindAttribLocation(s->video_program, 1, "uv");
    glLinkProgram(s->video_program);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint linked = 0;
    glGetProgramiv(s->video_program, GL_LINK_STATUS, &linked);
    if (!linked)
        return fail(s, "link video program");
    s->video_y_loc = glGetUniformLocation(s->video_program, "yimg");
    s->video_uv_loc = glGetUniformLocation(s->video_program, "uvimg");
    s->video_opacity_loc = glGetUniformLocation(s->video_program, "opacity");
    if (s->video_y_loc < 0 || s->video_uv_loc < 0 || s->video_opacity_loc < 0)
        return fail(s, "video uniforms");
    glGenTextures(1, &s->video_y_tex);
    glGenTextures(1, &s->video_uv_tex);
    if (!s->video_y_tex || !s->video_uv_tex)
        return fail(s, "video textures");
    for (int t = 0; t < 2; t++) {
        glBindTexture(GL_TEXTURE_2D, t ? s->video_uv_tex : s->video_y_tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    }
    s->video_ready = 1;
    return 0;
}

int oa_scene_gles_set_video(oa_scene_gles *s, const void *y_plane, const void *uv_plane,
                            unsigned width, unsigned height, unsigned stride_y, unsigned stride_uv)
{
    if (owned(s))
        return -1;
    if (!y_plane || !uv_plane || !width || !height || width > (unsigned)s->max_texture ||
        height > (unsigned)s->max_texture || stride_y < width || stride_uv < (width + 1) / 2) {
        errno = EINVAL;
        return -1;
    }
    if (!s->ready) {
        errno = ENODEV;
        return -1;
    }
    if (eglGetCurrentContext() != s->context) {
        errno = EBUSY;
        return -1;
    }
    if (video_init(s))
        return -1;
    unsigned cw = (width + 1) / 2, ch = (height + 1) / 2;
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (width != s->video_w || height != s->video_h) {
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, s->video_y_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE, (GLsizei)width, (GLsizei)height, 0,
                     GL_LUMINANCE, GL_UNSIGNED_BYTE, NULL);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, s->video_uv_tex);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_LUMINANCE_ALPHA, (GLsizei)cw, (GLsizei)ch, 0,
                     GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, NULL);
        glActiveTexture(GL_TEXTURE0);
        s->video_w = width;
        s->video_h = height;
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s->video_y_tex);
    for (unsigned row = 0; row < height; row++)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)row, (GLsizei)width, 1, GL_LUMINANCE,
                        GL_UNSIGNED_BYTE, (const unsigned char *)y_plane + (size_t)row * stride_y);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, s->video_uv_tex);
    for (unsigned row = 0; row < ch; row++)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, (GLint)row, (GLsizei)cw, 1, GL_LUMINANCE_ALPHA,
                        GL_UNSIGNED_BYTE,
                        (const unsigned char *)uv_plane + (size_t)row * stride_uv);
    glActiveTexture(GL_TEXTURE0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (gl_ok(s, "upload video planes"))
        return -1;
    s->video_active = 1;
    return 0;
}

void oa_scene_gles_set_video_opacity(oa_scene_gles *s, float opacity)
{
    if (!s)
        return;
    if (opacity < 0.0f)
        opacity = 0.0f;
    if (opacity > 1.0f)
        opacity = 1.0f;
    s->video_opacity = opacity;
}

void oa_scene_gles_clear_video(oa_scene_gles *s)
{
    if (!s)
        return;
    s->video_active = 0;
    s->video_opacity = 0.0f;
}

/** @brief Lambert mesh program. Failure leaves mesh_ready clear and comp intact. */
static int mesh_init(oa_scene_gles *s)
{
    const char *vs = "attribute vec3 position;attribute vec3 normal;attribute vec4 colour;"
                     "uniform vec2 view;varying vec4 vcol;"
                     "void main(){"
                     "float cx=position.x-view.x*0.5;float cy=position.y-view.y*0.5;"
                     "float d=max(980.0+position.z,120.0);float p=980.0/d;"
                     "float sx=cx*p+view.x*0.5;float sy=cy*p+view.y*0.5;"
                     "float nz=clamp(position.z/900.0,-1.0,1.0);"
                     "gl_Position=vec4(sx/view.x*2.0-1.0,1.0-sy/view.y*2.0,nz,1.0);"
                     /* +z is away from the camera: the key light sits
                      * camera-side, so L.z is negative or every front
                      * face shades dark and lit faces read reversed. */
                     "vec3 L=vec3(0.25,-0.45,-0.86);"
                     "float nd=normal.x*L.x+normal.y*L.y+normal.z*L.z;"
                     "float lit=0.28+0.72*max(nd,0.0);"
                     "vcol=vec4(colour.rgb*lit,colour.a);}";
    const char *fs = "precision mediump float;varying vec4 vcol;"
                     "void main(){gl_FragColor=vcol;}";
    GLuint v, f;
    GLint linked = 0;
    if (s->mesh_ready)
        return 0;
    v = shader(s, GL_VERTEX_SHADER, vs);
    if (!v)
        return -1;
    f = shader(s, GL_FRAGMENT_SHADER, fs);
    if (!f) {
        glDeleteShader(v);
        return -1;
    }
    s->mesh_program = glCreateProgram();
    if (!s->mesh_program) {
        glDeleteShader(v);
        glDeleteShader(f);
        return -1;
    }
    glAttachShader(s->mesh_program, v);
    glAttachShader(s->mesh_program, f);
    glBindAttribLocation(s->mesh_program, 0, "position");
    glBindAttribLocation(s->mesh_program, 1, "normal");
    glBindAttribLocation(s->mesh_program, 2, "colour");
    glLinkProgram(s->mesh_program);
    glDeleteShader(v);
    glDeleteShader(f);
    glGetProgramiv(s->mesh_program, GL_LINK_STATUS, &linked);
    if (!linked) {
        glDeleteProgram(s->mesh_program);
        s->mesh_program = 0;
        return -1;
    }
    s->mesh_view = glGetUniformLocation(s->mesh_program, "view");
    s->mesh_ready = 1;
    return 0;
}

struct mesh_tri {
    float z;
    struct oa_mesh_vert v[3];
};

static int mesh_far_first(const void *va, const void *vb)
{
    float za = ((const struct mesh_tri *)va)->z;
    float zb = ((const struct mesh_tri *)vb)->z;
    if (za < zb)
        return 1;
    if (za > zb)
        return -1;
    return 0;
}

/** @brief Draw an ordered mesh range, restoring the quad program and reporting errors. */
static int mesh_draw(oa_scene_gles *s, int first, int n)
{
    struct mesh_tri *tris;
    struct oa_mesh_vert *packed;
    int nt, i;
    if (mesh_init(s) != 0)
        return fail(s, "initialize mesh program");
    nt = n / 3;
    tris = malloc((size_t)nt * sizeof *tris);
    packed = malloc((size_t)n * sizeof *packed);
    if (!tris || !packed) {
        free(tris);
        free(packed);
        return fail(s, "allocate mesh triangles");
    }
    for (i = 0; i < nt; i++) {
        tris[i].v[0] = s->mesh_v[first + i * 3];
        tris[i].v[1] = s->mesh_v[first + i * 3 + 1];
        tris[i].v[2] = s->mesh_v[first + i * 3 + 2];
        tris[i].z = (tris[i].v[0].z + tris[i].v[1].z + tris[i].v[2].z) / 3.0f;
    }
    qsort(tris, (size_t)nt, sizeof *tris, mesh_far_first);
    for (i = 0; i < nt; i++) {
        packed[i * 3] = tris[i].v[0];
        packed[i * 3 + 1] = tris[i].v[1];
        packed[i * 3 + 2] = tris[i].v[2];
    }
    free(tris);
    glUseProgram(s->mesh_program);
    glUniform2f(s->mesh_view, (float)s->width, (float)s->height);
    glBindBuffer(GL_ARRAY_BUFFER, s->comp_buffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)n * sizeof *packed), packed, GL_STREAM_DRAW);
    free(packed);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(struct oa_mesh_vert), 0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(struct oa_mesh_vert),
                          (const void *)(uintptr_t)(3 * sizeof(float)));
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(struct oa_mesh_vert),
                          (const void *)(uintptr_t)(6 * sizeof(float)));
    if (s->comp_depth) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LEQUAL);
        glClear(GL_DEPTH_BUFFER_BIT);
    }
    glDrawArrays(GL_TRIANGLES, 0, n);
    if (s->comp_depth)
        glDisable(GL_DEPTH_TEST);
    glDisableVertexAttribArray(2);
    glUseProgram(s->comp_program);
    return gl_ok(s, "draw mesh triangles");
}

void oa_scene_gles_set_mesh(oa_scene_gles *scene, const struct oa_mesh_vert *verts, int n)
{
    if (!scene)
        return;
    scene->mesh_v = verts;
    scene->mesh_n = verts && n > 0 ? n : 0;
}

/* Batched quad submission: accumulate verts/textures/tints in CPU
 * arrays and upload once per flush (per-quad glBufferData dominated
 * saver frames with thousands of rects). Flushes preserve draw
 * order; mesh quads flush the batch first. */
static int comp_batch_push(oa_scene_gles *s, const float verts[24], GLuint tex,
                           const float tint[4], int replace)
{
    if (s->comp_batch_n >= s->comp_batch_cap) {
        size_t ncap = s->comp_batch_cap ? s->comp_batch_cap * 2 : 256;
        float *nb = realloc(s->comp_batch, ncap * 24 * sizeof(float));
        if (!nb)
            return -1;
        s->comp_batch = nb;
        GLuint *nt = realloc(s->comp_batch_tex, ncap * sizeof(GLuint));
        if (!nt)
            return -1;
        s->comp_batch_tex = nt;
        float *nti = realloc(s->comp_batch_tint, ncap * 4 * sizeof(float));
        if (!nti)
            return -1;
        s->comp_batch_tint = nti;
        unsigned char *nr = realloc(s->comp_batch_replace, ncap);
        if (!nr)
            return -1;
        s->comp_batch_replace = nr;
        s->comp_batch_cap = ncap;
    }
    size_t i = s->comp_batch_n++;
    memcpy(s->comp_batch + i * 24, verts, 24 * sizeof(float));
    s->comp_batch_tex[i] = tex;
    memcpy(s->comp_batch_tint + i * 4, tint, 4 * sizeof(float));
    s->comp_batch_replace[i] = replace != 0;
    return 0;
}

static void comp_batch_flush(oa_scene_gles *s)
{
    size_t n = s->comp_batch_n;
    if (!n)
        return;
    glBindBuffer(GL_ARRAY_BUFFER, s->comp_buffer);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(n * 24 * sizeof(float)),
                 s->comp_batch, GL_STREAM_DRAW);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), 0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                          (const void *)(uintptr_t)(4 * sizeof(float)));
    for (size_t i = 0; i < n; i++) {
        if (s->comp_batch_replace[i])
            glDisable(GL_BLEND);
        glBindTexture(GL_TEXTURE_2D, s->comp_batch_tex[i]);
        glUniform4fv(s->comp_tint, 1, s->comp_batch_tint + i * 4);
        glDrawArrays(GL_TRIANGLE_FAN, (GLint)(i * 4), 4);
        if (s->comp_batch_replace[i])
            glEnable(GL_BLEND);
    }
    s->comp_batch_n = 0;
}

static int render_quads_impl(oa_scene_gles *s, const struct oa_scene_quad *quads,
                               size_t count, int type, float progress,
                               uint8_t *pixels, size_t output_size, int capture)
{
    if (owned(s)) return -1;
    if ((capture ? (!pixels || output_size < s->bytes)
                  : (s->window ? pixels != NULL || output_size != 0
                               : !pixels || output_size < s->bytes)) ||
        type < 0 || type > 8 || !isfinite(progress) || progress < 0 || progress > 1 ||
        count > 8192 || (count && !quads)) {
        errno = EINVAL; return -1;
    }
    if (!s->ready) { errno = ENODEV; return -1; }
    for (size_t i = 0; i < count; i++) {
        const struct oa_scene_quad *q = quads + i;
        if (q->mesh_count || q->mesh_first) {
            if (!s->mesh_v || s->mesh_n > 1536 || q->mesh_first < 0 || q->mesh_count < 3 ||
                q->mesh_count > 1536 || q->mesh_first % 3 || q->mesh_count % 3 ||
                q->mesh_count > s->mesh_n || q->mesh_first > s->mesh_n - q->mesh_count) {
                errno = EINVAL;
                return -1;
            }
            continue;
        }
        if (q->pixels) {
            if (q->sw <= 0 || q->sh <= 0 ||
                (unsigned)q->sw > s->max_texture || (unsigned)q->sh > s->max_texture ||
                q->pixels_size < (size_t)q->sw * (size_t)q->sh * 4u) {
                errno = EINVAL; return -1;
            }
        }
    }
    if (eglGetCurrentContext() != s->context) { errno = EBUSY; return -1; }
    if (comp_init(s)) return -1;
    scene_state(s);
    /* Pass 1: quads into the back comp FBO (ping-pong with the last
     * committed frame in front). Zero quads keeps previous contents. */
    int back_idx = count ? (s->comp_front >= 0 ? 1 - s->comp_front : 0)
                         : (s->comp_front >= 0 ? s->comp_front : 0);
    GLuint back_tex = back_idx ? s->comp_texture2 : s->comp_texture;
    GLuint front_tex = s->comp_front == 1 ? s->comp_texture2 : s->comp_texture;
    if (count) {
    glBindFramebuffer(GL_FRAMEBUFFER, s->comp_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                           back_tex, 0);
    glViewport(0, 0, (GLsizei)s->width, (GLsizei)s->height);
    glEnable(GL_BLEND);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glUseProgram(s->comp_program);
    glBindBuffer(GL_ARRAY_BUFFER, s->comp_buffer);
    glActiveTexture(GL_TEXTURE0);
    glUniform1i(s->comp_image, 0);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    s->comp_batch_n = 0; /* discard leftovers from an aborted frame */
    int atlas_uploaded = 0; /* one upload per render call is enough */
    for (size_t i = 0; i < count; i++) {
        const struct oa_scene_quad *q = quads + i;
        if (q->mesh_count) {
            comp_batch_flush(s);
            if (mesh_draw(s, q->mesh_first, q->mesh_count) != 0) {
                glBindFramebuffer(GL_FRAMEBUFFER, 0);
                scene_state(s);
                return -1;
            }
            continue;
        }
        if (q->w <= 0 || q->h <= 0) continue;
        int cx0 = q->x < 0 ? 0 : q->x, cy0 = q->y < 0 ? 0 : q->y;
        int64_t rx = (int64_t)q->x + q->w, ry = (int64_t)q->y + q->h;
        int cx1 = rx > s->width ? (int)s->width : (int)rx;
        int cy1 = ry > s->height ? (int)s->height : (int)ry;
        if (cx0 >= cx1 || cy0 >= cy1) continue;
        float nx0 = (float)cx0 * 2.0f / (float)s->width - 1.0f;
        float nx1 = (float)cx1 * 2.0f / (float)s->width - 1.0f;
        float ny0 = 1.0f - (float)cy0 * 2.0f / (float)s->height;
        float ny1 = 1.0f - (float)cy1 * 2.0f / (float)s->height;
        float u0 = 0.0f, u1 = 1.0f, v0 = 0.0f, v1 = 1.0f;
        GLuint tex;
        float tint[4];
        if (q->atlas) {
            if (!s->comp_atlas_tex)
                glGenTextures(1, &s->comp_atlas_tex);
            if (!s->comp_atlas_tex) { scene_state(s); glBindFramebuffer(GL_FRAMEBUFFER, 0); return fail(s, "comp atlas gen"); }
            if ((q->atlas_refresh && !atlas_uploaded) || s->comp_atlas_w != q->sw || s->comp_atlas_h != q->sh) {
                atlas_uploaded = 1;
                glBindTexture(GL_TEXTURE_2D, s->comp_atlas_tex);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, (GLsizei)q->sw, (GLsizei)q->sh, 0,
                             GL_RGBA, GL_UNSIGNED_BYTE, q->pixels);
                if (gl_ok(s, "comp atlas upload")) { scene_state(s); glBindFramebuffer(GL_FRAMEBUFFER, 0); return -1; }
                s->comp_atlas_w = q->sw;
                s->comp_atlas_h = q->sh;
            }
            tex = s->comp_atlas_tex;
            {
                float fu0 = (float)(cx0 - q->x) / (float)q->w;
                float fu1 = (float)(cx1 - q->x) / (float)q->w;
                float fv0 = (float)(cy0 - q->y) / (float)q->h;
                float fv1 = (float)(cy1 - q->y) / (float)q->h;
                u0 = q->uv[0] + (q->uv[2] - q->uv[0]) * fu0;
                u1 = q->uv[0] + (q->uv[2] - q->uv[0]) * fu1;
                v0 = q->uv[1] + (q->uv[3] - q->uv[1]) * fv0;
                v1 = q->uv[1] + (q->uv[3] - q->uv[1]) * fv1;
            }
            tint[0] = (float)q->rgba[0] / 255.0f;
            tint[1] = (float)q->rgba[1] / 255.0f;
            tint[2] = (float)q->rgba[2] / 255.0f;
            tint[3] = (float)q->rgba[3] / 255.0f;
        } else if (q->pixels) {
            tex = comp_texture_for(s, q->pixels, q->sw, q->sh);
            if (!tex) { scene_state(s); glBindFramebuffer(GL_FRAMEBUFFER, 0); return fail(s, "comp texture"); }
            u0 = (float)(cx0 - q->x) / (float)q->w;
            u1 = (float)(cx1 - q->x) / (float)q->w;
            v0 = (float)(cy0 - q->y) / (float)q->h;
            v1 = (float)(cy1 - q->y) / (float)q->h;
            tint[0] = tint[1] = tint[2] = 1.0f;
            tint[3] = (float)q->rgba[3] / 255.0f;
        } else {
            tex = s->comp_white;
            tint[0] = (float)q->rgba[0] / 255.0f;
            tint[1] = (float)q->rgba[1] / 255.0f;
            tint[2] = (float)q->rgba[2] / 255.0f;
            tint[3] = (float)q->rgba[3] / 255.0f;
        }
        float verts[24] = {
            nx0, ny1, 0, 1, u0, v1,
            nx1, ny1, 0, 1, u1, v1,
            nx1, ny0, 0, 1, u1, v0,
            nx0, ny0, 0, 1, u0, v0
        };
        if (comp_batch_push(s, verts, tex, tint, q->replace) != 0) {
            scene_state(s);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            return fail(s, "comp batch alloc");
        }
    }
    comp_batch_flush(s);
    if (gl_ok(s, "draw comp quads")) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        scene_state(s);
        return -1;
    }
    }
    if (capture) {
        /* Read back the just-rendered back FBO without presenting:
         * the panel keeps showing the previously committed frame.
         * Output is top-down RGBA (flipped from GL bottom-up). */
        glBindFramebuffer(GL_FRAMEBUFFER, s->comp_framebuffer);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                               GL_TEXTURE_2D, back_tex, 0);
        glPixelStorei(GL_PACK_ALIGNMENT, 4);
        glReadPixels(0, 0, (GLsizei)s->width, (GLsizei)s->height, GL_RGBA,
                     GL_UNSIGNED_BYTE, pixels);
        if (gl_ok(s, "capture readback")) {
            scene_state(s);
            return -1;
        }
        {
            size_t row = (size_t)s->width * 4u;
            unsigned char *tmp = malloc(row);
            if (!tmp) {
                scene_state(s);
                errno = ENOMEM;
                return -1;
            }
            for (unsigned y = 0; y < s->height / 2u; y++) {
                unsigned char *a = pixels + (size_t)y * row;
                unsigned char *b = pixels + (size_t)(s->height - 1u - y) * row;
                memcpy(tmp, a, row);
                memcpy(a, b, row);
                memcpy(b, tmp, row);
            }
            free(tmp);
        }
        scene_state(s);
        return 0;
    }
    /* Pass 2: fullscreen transition quad sampling the comp FBO.
     * UNIFORM_ONLY crossfades current over the previous committed
     * frame (ping-pong) so alpha ramps never expose the video plane
     * behind the UI; other types warp the current frame as before. */
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    /* During a crossfade the previous committed frame must stay
     * frozen in front: advancing comp_front per presented fade frame
     * would make the next frame blend the new scene against itself
     * (a snap after one blended frame). Advance only on the
     * completing frame (progress>=1 or a non-uniform transition). */
    int xfading = type == OA_FS_UNIFORM_ONLY && progress < 1.0f &&
                  s->comp_front >= 0 && count;
    switch (xfading) {
    case 1: {
        scene_state(s);
        float verts[24] = { -1, -1, 0, 1, 0, 0, 1, -1, 0, 1, 1, 0,
                            1, 1, 0, 1, 1, 1, -1, 1, 0, 1, 0, 1 };
        glUseProgram(s->comp_mix_program);
        glBindBuffer(GL_ARRAY_BUFFER, s->comp_buffer);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, front_tex);
        glActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D, back_tex);
        glActiveTexture(GL_TEXTURE0);
        glBufferData(GL_ARRAY_BUFFER, sizeof verts, verts, GL_STREAM_DRAW);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), 0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                              (const void *)(uintptr_t)(4 * sizeof(float)));
        glUniform1f(s->comp_mix_v, progress);
        glDisable(GL_BLEND);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
        glEnable(GL_BLEND);
        scene_state(s);
        break;
    }
    default: {
        scene_state(s);
        float x[4] = { -1, 1, 1, -1 }, y[4] = { -1, -1, 1, 1 };
        oa_fs_apply(type, progress, x, y, 4);
        /* FBO texture is already bottom-up (rendered, not uploaded):
         * do not flip V, unlike the CPU-input path in render(). */
        float verts[16] = { x[0], y[0], 0, 0, x[1], y[1], 1, 0,
                            x[2], y[2], 1, 1, x[3], y[3], 0, 1 };
        glBindTexture(GL_TEXTURE_2D, back_tex);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), verts);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), verts + 2);
        glUniform1f(s->opacity, type ? progress : 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (s->video_active && s->video_opacity > 0.0f && s->video_program) {
            /* External video layer under the scene: cover-fit quad,
             * color faded by opacity over the cleared black. */
            float par = (float)s->width / (float)s->height;
            float var = (float)s->video_w / (float)s->video_h;
            float u0 = 0.0f, u1 = 1.0f, v0 = 0.0f, v1 = 1.0f;
            if (var > par) {
                float f = par / var;
                u0 = (1.0f - f) / 2.0f;
                u1 = u0 + f;
            } else {
                float f = var / par;
                v0 = (1.0f - f) / 2.0f;
                v1 = v0 + f;
            }
            /* Uploaded rows are top-first (texture v=0 at row 0):
             * flip V so the image stands upright. */
            float vverts[24] = {-1, -1, 0, 1, u0, v1, 1,  -1, 0, 1, u1, v1,
                                1,  1,  0, 1, u1, v0, -1, 1,  0, 1, u0, v0};
            glUseProgram(s->video_program);
            glBindBuffer(GL_ARRAY_BUFFER, s->comp_buffer);
            glBufferData(GL_ARRAY_BUFFER, sizeof vverts, vverts, GL_STREAM_DRAW);
            glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 6 * sizeof(float), 0);
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 6 * sizeof(float),
                                  (const void *)(uintptr_t)(4 * sizeof(float)));
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, s->video_y_tex);
            glUniform1i(s->video_y_loc, 0);
            glActiveTexture(GL_TEXTURE1);
            glBindTexture(GL_TEXTURE_2D, s->video_uv_tex);
            glUniform1i(s->video_uv_loc, 1);
            glActiveTexture(GL_TEXTURE0);
            glUniform1f(s->video_opacity_loc, s->video_opacity);
            glDisable(GL_BLEND);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            /* Restore the scene program/attribs for the FBO quad. */
            glUseProgram(s->program);
            glBindBuffer(GL_ARRAY_BUFFER, 0);
            glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), verts);
            glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), verts + 2);
            glBindTexture(GL_TEXTURE_2D, back_tex);
            glEnable(GL_BLEND);
        }
        glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
        break;
    }
    }
    if (s->window) {
        if (gl_ok(s, "draw comp frame")) return -1;
        if (!eglSwapBuffers(s->display, s->surface)) return fail(s, "swap comp window");
        if (!xfading)
            s->comp_front = back_idx;
        return 0;
    }
    glReadPixels(0, 0, (GLsizei)s->width, (GLsizei)s->height, GL_RGBA,
                 GL_UNSIGNED_BYTE, pixels);
    {
        int rc = gl_ok(s, "render comp quads");
        if (!rc && !xfading)
            s->comp_front = back_idx;
        return rc;
    }
}

int oa_scene_gles_render_quads(oa_scene_gles *s, const struct oa_scene_quad *quads,
                               size_t count, int type, float progress,
                               uint8_t *pixels, size_t output_size)
{
    return render_quads_impl(s, quads, count, type, progress,
                             pixels, output_size, 0);
}

/* Capture variant: renders quads into the comp FBO and reads it
 * back top-down, without presenting (panel unchanged). */
int oa_scene_gles_render_quads_capture(oa_scene_gles *s, const struct oa_scene_quad *quads,
                                       size_t count, uint8_t *pixels,
                                       size_t output_size)
{
    return render_quads_impl(s, quads, count, 0, 1.0f, pixels, output_size, 1);
}

/* Aurora createFrameBufferObject/onRenderCompleted: render the UI into RGBA,
 * then sample it with linear filtering and the same separate blend factors.
 * The second SRC_ALPHA blend intentionally attenuates translucent RGB again. */
static int text_target(oa_scene_gles *s)
{
    if(s->text_framebuffer)return 0;
    GLenum pending;
    s->gl_error=GL_NO_ERROR;
    GLuint v=0,f=0;
    const char *vs="attribute vec4 position;attribute vec2 uv;varying vec2 coord;"
                   "void main(){gl_Position=position;coord=uv;}";
    const char *fs="precision mediump float;varying vec2 coord;uniform sampler2D image;"
                   "uniform float opacity;void main(){gl_FragColor=texture2D(image,coord);"
                   "gl_FragColor.a*=opacity;}";
    v=shader(s,GL_VERTEX_SHADER,vs);if(!v)goto failed;
    f=shader(s,GL_FRAGMENT_SHADER,fs);if(!f)goto failed;
    s->text_program=glCreateProgram();if(!s->text_program)goto failed;
    glAttachShader(s->text_program,v);glAttachShader(s->text_program,f);
    glBindAttribLocation(s->text_program,0,"position");
    glBindAttribLocation(s->text_program,1,"uv");glLinkProgram(s->text_program);
    GLint linked=0;glGetProgramiv(s->text_program,GL_LINK_STATUS,&linked);
    if(!linked)goto failed;
    s->text_opacity=glGetUniformLocation(s->text_program,"opacity");
    GLint image=glGetUniformLocation(s->text_program,"image");
    if(s->text_opacity<0 || image<0)goto failed;
    glUseProgram(s->text_program);glUniform1i(image,0);
    glGenTextures(1,&s->text_texture);
    glGenFramebuffers(1,&s->text_framebuffer);
    glGenBuffers(1,&s->text_buffer);
    if(!s->text_texture || !s->text_framebuffer || !s->text_buffer)goto failed;
    glBindTexture(GL_TEXTURE_2D,s->text_texture);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,(GLsizei)s->width,(GLsizei)s->height,
                 0,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
    glBindFramebuffer(GL_FRAMEBUFFER,s->text_framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,s->text_texture,0);
    GLenum status=glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if(status!=GL_FRAMEBUFFER_COMPLETE ||
       gl_ok(s,"allocate text framebuffer"))goto failed;
    glDeleteShader(v);glDeleteShader(f);
    glBindFramebuffer(GL_FRAMEBUFFER,0);scene_state(s);return 0;
failed:
    pending=glGetError();
    if(pending!=GL_NO_ERROR)s->gl_error=pending;
    glBindFramebuffer(GL_FRAMEBUFFER,0);
    if(s->text_framebuffer)glDeleteFramebuffers(1,&s->text_framebuffer);
    if(s->text_texture)glDeleteTextures(1,&s->text_texture);
    if(s->text_buffer)glDeleteBuffers(1,&s->text_buffer);
    if(s->text_program)glDeleteProgram(s->text_program);
    if(v)glDeleteShader(v);
    if(f)glDeleteShader(f);
    s->text_framebuffer=s->text_texture=s->text_buffer=s->text_program=0;
    scene_state(s);return fail(s,"allocate text framebuffer");
}
int oa_scene_gles_upload(oa_scene_gles *s, const uint8_t *rgba, size_t input_size,
                         unsigned x, unsigned y, unsigned width, unsigned height)
{
    if (owned(s)) return -1;
    if (!rgba || !width || !height || x >= s->width || y >= s->height ||
        width > s->width - x || height > s->height - y ||
        input_size != (size_t)width * (size_t)height * 4u) {
        errno = EINVAL; return -1;
    }
    if (!s->ready) { errno = ENODEV; return -1; }
    if (eglGetCurrentContext() != s->context) { errno = EBUSY; return -1; }
    if (!s->uploaded && (x || y || width != s->width || height != s->height)) {
        errno = ENODATA; return -1;
    }
    scene_state(s);
    glTexSubImage2D(GL_TEXTURE_2D, 0, (GLint)x, (GLint)y, (GLsizei)width,
                    (GLsizei)height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    if (gl_ok(s, "upload scene region")) return -1;
    s->uploaded = 1;
    return 0;
}

static int render(oa_scene_gles *s, const uint8_t *rgba, size_t input_size,
                   int type, float progress, uint8_t *pixels, size_t output_size,
                   const struct oa_scene_glyph *glyphs,size_t count,int text_pipeline)
{
    if (owned(s)) return -1;
    if ((rgba ? input_size < s->bytes : input_size != 0) ||
        (s->window ? pixels != NULL || output_size != 0 : !pixels || output_size < s->bytes) ||
        type < 0 || type > 8 || !isfinite(progress) || progress < 0 || progress > 1) {
        errno = EINVAL; return -1;
    }
    if (!s->ready) { errno = ENODEV; return -1; }
    if (!rgba && !s->uploaded) { errno = ENODATA; return -1; }
    if(count>4096 || (count && !glyphs)){errno=EINVAL;return -1;}
    size_t total=0;
    for(size_t i=0;i<count;++i) {
        const struct oa_scene_glyph *g=glyphs+i;
        struct oa_glyph_quad q;
        int error=oa_glyph_quad_make((int)s->width,(int)s->height,g->x,g->y,g->width,g->height,
                                    g->clipped?&g->clip:NULL,&q);
        if(error && error!=ENOENT){errno=error;return -1;}
        if((unsigned)g->width>s->max_texture || (unsigned)g->height>s->max_texture ||
           (size_t)g->width>SIZE_MAX/(size_t)g->height){errno=E2BIG;return -1;}
        size_t bytes=(size_t)g->width*(size_t)g->height;
        if(!g->coverage || g->coverage_size<bytes){errno=EINVAL;return -1;}
        if(bytes>64u*1024u*1024u-total){errno=E2BIG;return -1;}
        total+=bytes;
    }
    if (eglGetCurrentContext() != s->context) { errno = EBUSY; return -1; }
    scene_state(s);
    if(text_pipeline && text_target(s))return -1;
    float x[4] = {-1, 1, 1, -1}, y[4] = {-1, -1, 1, 1};
    oa_fs_apply(type, progress, x, y, 4);
    /* CPU input is top-down; invert texture v, preserving clip-space geometry.
     * glReadPixels below remains bottom-up. No framebuffer format is implied. */
    float vertices[16] = {x[0], y[0], 0, 1, x[1], y[1], 1, 1,
                          x[2], y[2], 1, 0, x[3], y[3], 0, 0};
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), vertices);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), vertices + 2);
    glUniform1f(s->opacity, type ? progress : 1.0f);
    if (rgba) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)s->width, (GLsizei)s->height,
                        GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        if (gl_ok(s, "upload scene")) return -1;
        s->uploaded = 1;
    }
    if(text_pipeline)glBindFramebuffer(GL_FRAMEBUFFER,s->text_framebuffer);
    glClear(GL_COLOR_BUFFER_BIT);
    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
    if(count && draw_glyphs(s,glyphs,count)) {
        glBindFramebuffer(GL_FRAMEBUFFER,0);return -1;
    }
    if(text_pipeline) {
        /* FBO texture is already bottom-up; unlike the CPU input, do not flip V. */
        const float screen[24]={-1,-1,0,1,0,0, 1,-1,0,1,1,0,
                                1,1,0,1,1,1, -1,1,0,1,0,1};
        glBindFramebuffer(GL_FRAMEBUFFER,0);
        glUseProgram(s->text_program);glBindBuffer(GL_ARRAY_BUFFER,s->text_buffer);
        glBindTexture(GL_TEXTURE_2D,s->text_texture);
        glBufferData(GL_ARRAY_BUFFER,sizeof screen,screen,GL_STREAM_DRAW);
        glVertexAttribPointer(0,4,GL_FLOAT,GL_FALSE,6*sizeof(float),0);
        glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,6*sizeof(float),(const void *)(uintptr_t)(4*sizeof(float)));
        glUniform1f(s->text_opacity,1);
        glClear(GL_COLOR_BUFFER_BIT);glDrawArrays(GL_TRIANGLE_FAN,0,4);
        scene_state(s);
    }
    if (s->window) {
        if (gl_ok(s, "draw scene")) return -1;
        if (!eglSwapBuffers(s->display, s->surface)) return fail(s, "swap window");
        return 0;
    }
    glReadPixels(0, 0, (GLsizei)s->width, (GLsizei)s->height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    return gl_ok(s, "render/read scene");
}
int oa_scene_gles_render(oa_scene_gles *s,const uint8_t *rgba,size_t input_size,
                         int type,float progress,uint8_t *pixels,size_t output_size)
{ return render(s,rgba,input_size,type,progress,pixels,output_size,NULL,0,0); }
int oa_scene_gles_render_glyphs(oa_scene_gles *s,const uint8_t *rgba,size_t input_size,
                               const struct oa_scene_glyph *glyphs,size_t count,
                               uint8_t *pixels,size_t output_size)
{ return render(s,rgba,input_size,0,1,pixels,output_size,glyphs,count,1); }
int oa_scene_gles_finish(oa_scene_gles *s)
{
    if (owned(s)) return -1;
    if (!s->ready) { errno = ENODEV; return -1; }
    if (eglGetCurrentContext() != s->context) { errno = EBUSY; return -1; }
    glFinish();
    return gl_ok(s, "finish scene");
}
int oa_scene_gles_close(oa_scene_gles **out)
{
    if (!out) { errno = EINVAL; return -1; }
    oa_scene_gles *s = *out;
    if (!s) return 0;
    if (owned(s)) return -1;
    EGLContext current = eglGetCurrentContext();
    if (current != EGL_NO_CONTEXT && current != s->context) { errno = EBUSY; return -1; }
    s->ready = 0;
    if (s->bound) {
        if (!eglMakeCurrent(s->display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT))
            return fail(s, "unbind context");
        s->bound = 0;
    }
    /* Destroying this unshared context releases its shaders/textures too. */
    if (s->context != EGL_NO_CONTEXT) {
        if (!eglDestroyContext(s->display, s->context)) return fail(s, "destroy context");
        s->context = EGL_NO_CONTEXT;
    }
    if (s->surface != EGL_NO_SURFACE) {
        if (!eglDestroySurface(s->display, s->surface)) return fail(s, "destroy pbuffer");
        s->surface = EGL_NO_SURFACE;
    }
    if (s->initialized) {
        if (!eglTerminate(s->display)) return fail(s, "terminate display");
        s->initialized = 0;
    }
    if (!eglReleaseThread()) return fail(s, "release EGL thread");
    free(s); *out = NULL;
    return 0;
}
void oa_scene_gles_error(const oa_scene_gles *s, char *out, size_t size)
{
    if (out && size) snprintf(out, size, "%s EGL=0x%x GL=0x%x", s ? s->operation : "no owner",
                              s ? s->egl_error : 0, s ? s->gl_error : 0);
}
