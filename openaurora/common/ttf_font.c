/* TTF -> EF41 rasterizer; see ttf_font.h. Glyph geometry mapping:
 * stb boxes are baseline-relative (y up); EF41 metrics are
 * ascender-top-relative (y down), as in make_mono_pack.py:
 *   top = ascent_px - y1, bottom = ascent_px - y0, left = x0,
 *   right = x1, advance = advance_px. Coverage rows from stb are
 *   top-first, matching EF41 row order. */
#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"

#include "openaurora/ttf_font.h"

#include <dlfcn.h>
#include <errno.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- FreeType (hinted rasterization), minimal ABI declarations ----
 * The ARM sysroot has no FreeType headers; these prefix layouts are
 * the stable public struct prefixes (verified against host 2.15 and
 * the vendor 2.13 library layouts). Only the fields we touch are
 * declared. If the offsets ever diverge, per-glyph sanity checks
 * against the stb box fall back to unhinted stb rasterization. */
typedef int FT_Error_Alt;
typedef void *FT_Library_Alt;
typedef struct FT_FaceRec_Alt *FT_Face_Alt;
typedef struct FT_GlyphSlotRec_Alt *FT_GlyphSlot_Alt;
typedef struct FT_Bitmap_Alt {
    unsigned int rows, width;
    int pitch;
    unsigned char *buffer;
    unsigned short num_grays;
    unsigned char pixel_mode, palette_mode;
    void *palette;
} FT_Bitmap_Alt;
typedef struct FT_Generic_Alt {
    void *data;
    void (*finalizer)(void *);
} FT_Generic_Alt;
typedef struct FT_BBox_Alt {
    long xMin, yMin, xMax, yMax;
} FT_BBox_Alt;
typedef struct FT_FaceRec_Alt {
    long num_faces, face_index, face_flags, style_flags, num_glyphs;
    const char *family_name, *style_name;
    int num_fixed_sizes;
    void *available_sizes;
    int num_charmaps;
    void *charmaps;
    FT_Generic_Alt generic;
    FT_BBox_Alt bbox;
    unsigned short units_per_EM;
    short ascender, descender, height;
    unsigned short max_advance_width, max_advance_height;
    short underline_position, underline_thickness;
    FT_GlyphSlot_Alt glyph;
} FT_FaceRec_Alt;
typedef struct FT_Glyph_Metrics_Alt {
    long width, height, horiBearingX, horiBearingY, horiAdvance;
    long vertBearingX, vertBearingY, vertAdvance;
} FT_Glyph_Metrics_Alt;
typedef struct FT_Vector_Alt {
    long x, y;
} FT_Vector_Alt;
typedef struct FT_GlyphSlotRec_Alt {
    FT_Library_Alt library;
    FT_Face_Alt face;
    FT_GlyphSlot_Alt next;
    unsigned int glyph_index;
    FT_Generic_Alt generic;
    FT_Glyph_Metrics_Alt metrics;
    long linearHoriAdvance, linearVertAdvance;
    FT_Vector_Alt advance;
    int format;
    FT_Bitmap_Alt bitmap;
    int bitmap_left, bitmap_top;
} FT_GlyphSlotRec_Alt;
#if defined(__LP64__)
_Static_assert(offsetof(FT_FaceRec_Alt, glyph) == 152, "FT_FaceRec.glyph LP64");
_Static_assert(offsetof(FT_GlyphSlotRec_Alt, bitmap) == 152, "FT_GlyphSlotRec.bitmap LP64");
_Static_assert(offsetof(FT_GlyphSlotRec_Alt, bitmap_left) == 192, "FT_GlyphSlotRec.left LP64");
_Static_assert(sizeof(FT_Bitmap_Alt) == 40, "FT_Bitmap LP64");
#else
_Static_assert(offsetof(FT_FaceRec_Alt, glyph) == 84, "FT_FaceRec.glyph ILP32");
_Static_assert(offsetof(FT_GlyphSlotRec_Alt, metrics) == 24, "FT_GlyphSlotRec.metrics ILP32");
_Static_assert(offsetof(FT_GlyphSlotRec_Alt, advance) == 64, "FT_GlyphSlotRec.advance ILP32");
_Static_assert(offsetof(FT_GlyphSlotRec_Alt, bitmap) == 76, "FT_GlyphSlotRec.bitmap ILP32");
_Static_assert(offsetof(FT_GlyphSlotRec_Alt, bitmap_left) == 100, "FT_GlyphSlotRec.left ILP32");
_Static_assert(offsetof(FT_GlyphSlotRec_Alt, bitmap_top) == 104, "FT_GlyphSlotRec.top ILP32");
_Static_assert(sizeof(FT_Bitmap_Alt) == 24, "FT_Bitmap ILP32");
#endif

typedef FT_Error_Alt (*ft_init_fn)(FT_Library_Alt *);
typedef FT_Error_Alt (*ft_new_mem_face_fn)(FT_Library_Alt, const unsigned char *,
                                           long, long, FT_Face_Alt *);
typedef FT_Error_Alt (*ft_set_pixel_fn)(FT_Face_Alt, unsigned int, unsigned int);
typedef FT_Error_Alt (*ft_set_char_size_fn)(FT_Face_Alt, long, long, unsigned int, unsigned int);
typedef FT_Error_Alt (*ft_done_face_fn)(FT_Face_Alt);
typedef unsigned int (*ft_get_char_index_fn)(FT_Face_Alt, unsigned long);
typedef FT_Error_Alt (*ft_load_glyph_fn)(FT_Face_Alt, unsigned int, int);
typedef FT_Error_Alt (*ft_render_glyph_fn)(FT_GlyphSlot_Alt, int);
typedef void (*ft_lib_version_fn)(FT_Library_Alt, int *, int *, int *);

struct ft_api {
    FT_Library_Alt library;
    ft_new_mem_face_fn new_mem_face;
    ft_set_pixel_fn set_pixel_sizes;
    ft_set_char_size_fn set_char_size;
    ft_done_face_fn done_face;
    ft_get_char_index_fn get_char_index;
    ft_load_glyph_fn load_glyph;
    ft_render_glyph_fn render_glyph;
    int tried, available;
};
static struct ft_api ftapi;

static int ft_ensure(void)
{
    if (ftapi.tried)
        return ftapi.available;
    ftapi.tried = 1;
    void *lib = dlopen("libfreetype.so.6", RTLD_LAZY);
    if (!lib)
        return 0;
    /* memcpy casts: ISO C forbids object->function pointer casts
     * under -pedantic (same idiom as oa-ir-blast). */
    ft_init_fn init = NULL;
    ft_lib_version_fn version = NULL;
    {
        void *p;
        p = dlsym(lib, "FT_Init_FreeType");
        memcpy(&init, &p, sizeof p);
        p = dlsym(lib, "FT_Library_Version");
        memcpy(&version, &p, sizeof p);
        p = dlsym(lib, "FT_New_Memory_Face");
        memcpy(&ftapi.new_mem_face, &p, sizeof p);
        p = dlsym(lib, "FT_Set_Pixel_Sizes");
        memcpy(&ftapi.set_pixel_sizes, &p, sizeof p);
        p = dlsym(lib, "FT_Set_Char_Size");
        memcpy(&ftapi.set_char_size, &p, sizeof p);
        p = dlsym(lib, "FT_Done_Face");
        memcpy(&ftapi.done_face, &p, sizeof p);
        p = dlsym(lib, "FT_Get_Char_Index");
        memcpy(&ftapi.get_char_index, &p, sizeof p);
        p = dlsym(lib, "FT_Load_Glyph");
        memcpy(&ftapi.load_glyph, &p, sizeof p);
        p = dlsym(lib, "FT_Render_Glyph");
        memcpy(&ftapi.render_glyph, &p, sizeof p);
    }
    if (!init || !version || !ftapi.new_mem_face || !ftapi.set_char_size ||
        !ftapi.done_face || !ftapi.get_char_index || !ftapi.load_glyph ||
        !ftapi.render_glyph)
        return 0;
    if (init(&ftapi.library) != 0)
        return 0;
    int maj = 0, min = 0, patch = 0;
    version(ftapi.library, &maj, &min, &patch);
    /* Prefix layouts above are verified for 2.13 (vendor) .. 2.15
     * (host); anything else stays on the stb path. */
    switch (maj == 2 && min >= 13 && min <= 15) {
    case 1:
        ftapi.available = 1;
        break;
    default:
        break;
    }
    return ftapi.available;
}

struct oa_ttf_font {
    unsigned char *blob;
    size_t blob_len;
    struct oa_bitmap_font font;
    FT_Face_Alt ft_face; /* NULL when FreeType hinting unavailable */
};

struct glyph_rec {
    int top, left, bottom, right, advance;
    unsigned char *cov; /* owned, w*h bytes (may be NULL if empty) */
    size_t cov_len;
    uint32_t key;       /* packed UTF-8 for extras; 0 for ASCII slots */
};

static int fits_s8(int v)
{
    return v >= -128 && v <= 127;
}

static unsigned char s8(int v)
{
    return (unsigned char)(v & 0xff);
}

static void put_be32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static void put_be16(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 8);
    p[1] = (unsigned char)v;
}

static int rasterize_stb(const stbtt_fontinfo *info, float scale, int ascent_px,
                         int cp, int space_advance, struct glyph_rec *g)
{
    int gi = stbtt_FindGlyphIndex(info, cp);
    memset(g, 0, sizeof *g);
    g->advance = space_advance;
    if (gi == 0)
        return 0;
    int adv_units = 0;
    stbtt_GetGlyphHMetrics(info, gi, &adv_units, NULL);
    /* Bitmap box (rasterizer rounding), baseline-relative y-up. */
    int x0, y0, x1, y1;
    stbtt_GetGlyphBitmapBox(info, gi, scale, scale, &x0, &y0, &x1, &y1);
    /* Bitmap box is baseline-relative, y down (negative above the
     * baseline): shift by the ascender to get EF41's top-relative. */
    g->left = x0;
    g->right = x1;
    g->top = ascent_px + y0;
    g->bottom = ascent_px + y1;
    g->advance = (int)((float)adv_units * scale + 0.5f);
    if (g->right <= g->left || g->bottom <= g->top) {
        g->left = g->right = g->top = g->bottom = 0;
        return 0;
    }
    int w, h, xo, yo;
    unsigned char *bmp = stbtt_GetGlyphBitmap(info, scale, scale, gi, &w, &h, &xo, &yo);
    if (!bmp)
        return ENOMEM;
    /* stb bitmap covers exactly the scaled box; trust but verify. */
    if (w != g->right - g->left || h != g->bottom - g->top) {
        stbtt_FreeBitmap(bmp, (void *)info);
        return EIO;
    }
    g->cov = bmp; /* stbtt_FreeBitmap-compatible allocation */
    g->cov_len = (size_t)w * (size_t)h;
    return 0;
}

/* Hinted rasterization via FreeType (FT_LOAD_DEFAULT applies the
 * font's native hinting; FT_RENDER_MODE_NORMAL gives 8-bit grayscale
 * coverage, same AA semantics as stb). Returns 0 done (including
 * blank glyphs), 1 = fall back to stb for this glyph. Every field
 * read is sanity-checked against the stb bitmap box first, so an
 * ABI mismatch degrades to unhinted rendering instead of corrupt
 * glyphs. */
static int rasterize_ft(const stbtt_fontinfo *info, float scale,
                        FT_Face_Alt face, int ft_ascent, int mono_advance,
                        int cp, int space_advance, struct glyph_rec *g)
{
    memset(g, 0, sizeof *g);
    g->advance = space_advance;
    unsigned int idx = ftapi.get_char_index(face, (unsigned long)cp);
    if (!idx)
        return 0;
    if (ftapi.load_glyph(face, idx, 0) != 0)
        return 1;
    FT_GlyphSlot_Alt slot = face->glyph;
    if (!slot || ftapi.render_glyph(slot, 0) != 0)
        return 1;
    FT_Bitmap_Alt *bmp = &slot->bitmap;
    long adv = (slot->advance.x + 32) >> 6;
    if ((int)bmp->width <= 0 || (int)bmp->rows <= 0) {
        /* Blank glyphs (space) have no outline for the hinter to snap;
         * their raw advance stays fractional while letters snap to
         * the mono cell. Use the probed cell when the font proved
         * monospaced ('A'/'M' hinted advances equal). */
        if (mono_advance > 0)
            g->advance = mono_advance;
        else if (adv > 0)
            g->advance = (int)adv;
        g->left = g->right = g->top = g->bottom = 0;
        return 0;
    }
    if (bmp->pixel_mode != 2 /* FT_PIXEL_MODE_GRAY */ || !bmp->buffer)
        return 1;
    int apitch = bmp->pitch < 0 ? -bmp->pitch : bmp->pitch;
    if (apitch < (int)bmp->width || apitch > (int)bmp->width + 128 ||
        slot->bitmap_left < -128 || slot->bitmap_left > 127 ||
        slot->bitmap_top < -128 || slot->bitmap_top > 127)
        return 1;
    {
        int gi = stbtt_FindGlyphIndex(info, cp);
        int bx0, by0, bx1, by1;
        stbtt_GetGlyphBitmapBox(info, gi, scale, scale, &bx0, &by0, &bx1, &by1);
        int bw = bx1 - bx0, bh = by1 - by0;
        if (bw < 0 || bh < 0 ||
            ((int)bmp->width - bw > 2 || (int)bmp->width - bw < -2) ||
            ((int)bmp->rows - bh > 2 || (int)bmp->rows - bh < -2))
            return 1;
    }
    int w = (int)bmp->width, h = (int)bmp->rows;
    unsigned char *cov = malloc((size_t)w * (size_t)h);
    if (!cov)
        return 1;
    for (int y = 0; y < h; y++) {
        const unsigned char *src = bmp->pitch >= 0
            ? bmp->buffer + (size_t)y * (size_t)bmp->pitch
            : bmp->buffer + (size_t)(h - 1 - y) * (size_t)(-bmp->pitch);
        memcpy(cov + (size_t)y * (size_t)w, src, (size_t)w);
    }
    if (adv > 0)
        g->advance = (int)adv;
    g->left = slot->bitmap_left;
    g->right = g->left + w;
    g->top = ft_ascent - slot->bitmap_top;
    g->bottom = g->top + h;
    g->cov = cov;
    g->cov_len = (size_t)w * (size_t)h;
    return 0;
}

static int rasterize_any(const stbtt_fontinfo *info, float scale, int ascent_px,
                         FT_Face_Alt face, int ft_ascent, int mono_advance,
                         int cp, int space_advance, struct glyph_rec *g)
{
    switch (face != NULL) {
    case 1:
        if (rasterize_ft(info, scale, face, ft_ascent, mono_advance,
                         cp, space_advance, g) == 0)
            return 0;
        break;
    default:
        break;
    }
    return rasterize_stb(info, scale, ascent_px, cp, space_advance, g);
}

/* Hinted advance (rounded pixels) for one codepoint, 0 on failure. */
static int ft_probe_advance(FT_Face_Alt face, unsigned long cp)
{
    unsigned int idx = ftapi.get_char_index(face, cp);
    if (!idx || ftapi.load_glyph(face, idx, 0) != 0 || !face->glyph)
        return 0;
    return (int)((face->glyph->advance.x + 32) >> 6);
}

static int cmp_key(const void *a, const void *b)
{
    uint32_t ka = ((const struct glyph_rec *)a)->key;
    uint32_t kb = ((const struct glyph_rec *)b)->key;
    return ka < kb ? -1 : ka > kb ? 1 : 0;
}

/* stb_truetype does no bounds checking, so validate the SFNT table
 * directory (offsets/lengths within the buffer, required tables
 * present) before handing it the buffer. Fonts are still trusted
 * local files; this keeps garbage/short inputs a clean EINVAL. */
static int validate_sfnt(const unsigned char *d, size_t size)
{
    if (size < 12)
        return EINVAL;
    uint32_t tag = ((uint32_t)d[0] << 24) | ((uint32_t)d[1] << 16) |
                   ((uint32_t)d[2] << 8) | d[3];
    if (tag != 0x00010000u && tag != 0x4F54544Fu /* OTTO */ &&
        tag != 0x74727565u /* true */ && tag != 0x74797031u /* typ1 */)
        return EINVAL;
    unsigned num = ((unsigned)d[4] << 8) | d[5];
    if (num < 1 || num > 64 || 12 + (size_t)num * 16 > size)
        return EINVAL;
    int have_head = 0, have_maxp = 0, have_hhea = 0, have_hmtx = 0,
        have_cmap = 0, have_glyf = 0, have_loca = 0;
    for (unsigned i = 0; i < num; i++) {
        const unsigned char *r = d + 12 + (size_t)i * 16;
        uint32_t off = ((uint32_t)r[8] << 24) | ((uint32_t)r[9] << 16) |
                       ((uint32_t)r[10] << 8) | r[11];
        uint32_t len = ((uint32_t)r[12] << 24) | ((uint32_t)r[13] << 16) |
                       ((uint32_t)r[14] << 8) | r[15];
        if ((size_t)off > size || (size_t)len > size - off)
            return EINVAL;
        if (!memcmp(r, "head", 4)) have_head = 1;
        else if (!memcmp(r, "maxp", 4)) have_maxp = 1;
        else if (!memcmp(r, "hhea", 4)) have_hhea = 1;
        else if (!memcmp(r, "hmtx", 4)) have_hmtx = 1;
        else if (!memcmp(r, "cmap", 4)) have_cmap = 1;
        else if (!memcmp(r, "glyf", 4)) have_glyf = 1;
        else if (!memcmp(r, "loca", 4)) have_loca = 1;
    }
    if (!have_head || !have_maxp || !have_hhea || !have_hmtx ||
        !have_cmap || !have_glyf || !have_loca)
        return EINVAL;
    return 0;
}

int oa_ttf_font_load(oa_ttf_font **out, const void *data, size_t size,
                     int pixel_size)
{
    static const int EXTRA_CPS[] = {
        0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026,
        0x2030, 0x203A, 0x20AC, 0x2190, 0x2191, 0x2192, 0x2193, 0x25B6,
        0x25C0, 0x25CF, 0x2713
    };
    if (!out || !data || size < 12 || pixel_size < 4 || pixel_size > 200)
        return EINVAL;
    *out = NULL;
    int vrc = validate_sfnt((const unsigned char *)data, size);
    if (vrc)
        return vrc;
    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, (const unsigned char *)data, 0))
        return EINVAL;
    float scale = stbtt_ScaleForPixelHeight(&info, pixel_size);
    int ascent_units, descent_units, linegap;
    stbtt_GetFontVMetrics(&info, &ascent_units, &descent_units, &linegap);
    int ascent_px = (int)((float)ascent_units * scale + 0.5f);
    int space_gi = stbtt_FindGlyphIndex(&info, ' ');
    int space_adv_units = 0;
    if (space_gi)
        stbtt_GetGlyphHMetrics(&info, space_gi, &space_adv_units, NULL);
    int space_advance = (int)((float)space_adv_units * scale + 0.5f);
    if (!fits_s8(space_advance))
        return ERANGE;
    /* Optional hinted rasterization via system/vendor FreeType; any
     * failure leaves ft_face NULL and every glyph uses stb. */
    FT_Face_Alt ft_face = NULL;
    int ft_ascent = ascent_px;
    int mono_advance = 0;
    if (ft_ensure() &&
        ftapi.new_mem_face(ftapi.library, (const unsigned char *)data,
                           (long)size, 0, &ft_face) == 0) {
        /* Match stb's scale (pixel_size per ascent-descent, not per
         * em): FT char size in 26.6 fixed point = scale * upem * 64. */
        long sz26 = ft_face->units_per_EM
            ? (long)(scale * (float)ft_face->units_per_EM * 64.0f + 0.5f) : 0;
        if (!sz26 || ftapi.set_char_size(ft_face, sz26, sz26, 72, 72) != 0) {
            ftapi.done_face(ft_face);
            ft_face = NULL;
        } else {
            ft_ascent = ascent_px;
            int adv_a = ft_probe_advance(ft_face, 'A');
            int adv_m = ft_probe_advance(ft_face, 'M');
            switch (adv_a > 0 && adv_a == adv_m) {
            case 1:
                mono_advance = adv_a;
                break;
            default:
                break;
            }
        }
    }

    /* Extra codepoints: Latin-1 supplement + EXTRA_CPS, cmap-present. */
    struct glyph_rec extras[160];
    int n_extra = 0;
    int rc = 0;
    for (int pass = 0; pass < 2 && !rc; pass++) {
        int lo = pass == 0 ? 0xA0 : 0x100;
        int hi = pass == 0 ? 0x100 : 0x100 + (int)(sizeof EXTRA_CPS / sizeof EXTRA_CPS[0]);
        for (int i = lo; i < hi && n_extra < 160; i++) {
            int cp = pass == 0 ? i : EXTRA_CPS[i - 0x100];
            if (!stbtt_FindGlyphIndex(&info, cp))
                continue;
            struct glyph_rec *g = &extras[n_extra];
            rc = rasterize_any(&info, scale, ascent_px, ft_face, ft_ascent,
                               mono_advance, cp, space_advance, g);
            if (rc)
                break;
            if (!g->cov && cp != 0xA0)
                continue; /* blank render for mapped cp: skip (mono pack) */
            unsigned char u[4];
            int n = 0;
            uint32_t key = 0;
            if (cp < 0x80) { u[n++] = (unsigned char)cp; }
            else if (cp < 0x800) {
                u[n++] = (unsigned char)(0xC0 | (cp >> 6));
                u[n++] = (unsigned char)(0x80 | (cp & 0x3F));
            } else if (cp < 0x10000) {
                u[n++] = (unsigned char)(0xE0 | (cp >> 12));
                u[n++] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
                u[n++] = (unsigned char)(0x80 | (cp & 0x3F));
            } else {
                u[n++] = (unsigned char)(0xF0 | (cp >> 18));
                u[n++] = (unsigned char)(0x80 | ((cp >> 12) & 0x3F));
                u[n++] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
                u[n++] = (unsigned char)(0x80 | (cp & 0x3F));
            }
            for (int k = 0; k < n; k++)
                key = (key << 8) | u[k];
            g->key = key;
            n_extra++;
        }
    }
    struct glyph_rec ascii[95];
    for (int i = 0; i < 95 && !rc; i++)
        rc = rasterize_any(&info, scale, ascent_px, ft_face, ft_ascent,
                           mono_advance, 32 + i, space_advance, &ascii[i]);
    if (!rc)
        qsort(extras, (size_t)n_extra, sizeof extras[0], cmp_key);
    /* Validate int8 metrics before assembling anything. */
    for (int i = 0; i < 95 && !rc; i++) {
        struct glyph_rec *g = &ascii[i];
        if (!fits_s8(g->top) || !fits_s8(g->left) || !fits_s8(g->bottom) ||
            !fits_s8(g->right) || !fits_s8(g->advance))
            rc = ERANGE;
    }
    for (int i = 0; i < n_extra && !rc; i++) {
        struct glyph_rec *g = &extras[i];
        if (!fits_s8(g->top) || !fits_s8(g->left) || !fits_s8(g->bottom) ||
            !fits_s8(g->right) || !fits_s8(g->advance))
            rc = ERANGE;
    }

    size_t pixel_bytes = 0;
    int min_top = 0, min_left = 0, max_bottom = 0, max_adv = 0;
    int glyph_count = 95 + n_extra;
    if (!rc) {
        for (int i = 0; i < 95; i++) {
            pixel_bytes += ascii[i].cov_len;
            if (ascii[i].top < min_top) min_top = ascii[i].top;
            if (ascii[i].left < min_left) min_left = ascii[i].left;
            if (ascii[i].bottom > max_bottom) max_bottom = ascii[i].bottom;
            if (ascii[i].advance > max_adv) max_adv = ascii[i].advance;
        }
        for (int i = 0; i < n_extra; i++) {
            pixel_bytes += extras[i].cov_len;
            if (extras[i].top < min_top) min_top = extras[i].top;
            if (extras[i].left < min_left) min_left = extras[i].left;
            if (extras[i].bottom > max_bottom) max_bottom = extras[i].bottom;
            if (extras[i].advance > max_adv) max_adv = extras[i].advance;
        }
        if (!fits_s8(min_top) || !fits_s8(min_left) || !fits_s8(max_bottom) ||
            !fits_s8(max_adv) || pixel_bytes > 0xFFFFFFu)
            rc = ERANGE;
    }

    oa_ttf_font *f = NULL;
    if (!rc) {
        f = calloc(1, sizeof *f);
        if (!f)
            rc = ENOMEM;
    }
    if (!rc) {
        size_t blob_len = 8 + pixel_bytes + 5 + (size_t)n_extra * 4 + 5 +
                          (size_t)glyph_count * 9 + 9;
        f->blob = malloc(blob_len);
        if (!f->blob)
            rc = ENOMEM;
        else
            f->blob_len = blob_len;
    }
    if (!rc) {
        unsigned char *p = f->blob;
        memcpy(p, "EF41", 4);
        put_be32(p + 4, (uint32_t)pixel_bytes);
        unsigned char *pix = p + 8;
        unsigned char *at = pix + pixel_bytes;
        memcpy(at, "UTF", 3);
        put_be16(at + 3, (unsigned)n_extra);
        at += 5;
        for (int i = 0; i < n_extra; i++) {
            put_be32(at, extras[i].key);
            at += 4;
        }
        memcpy(at, "DIM", 3);
        put_be16(at + 3, (unsigned)glyph_count);
        at += 5;
        unsigned char *met = at;
        uint32_t off = 0;
        for (int i = 0; i < 95; i++) {
            struct glyph_rec *g = &ascii[i];
            unsigned char *m = met + (size_t)i * 9;
            m[0] = s8(g->top); m[1] = s8(g->left);
            m[2] = s8(g->bottom); m[3] = s8(g->right); m[4] = s8(g->advance);
            put_be32(m + 5, off);
            if (g->cov_len) {
                memcpy(pix + off, g->cov, g->cov_len);
                off += (uint32_t)g->cov_len;
            }
        }
        for (int i = 0; i < n_extra; i++) {
            struct glyph_rec *g = &extras[i];
            unsigned char *m = met + (size_t)(95 + i) * 9;
            m[0] = s8(g->top); m[1] = s8(g->left);
            m[2] = s8(g->bottom); m[3] = s8(g->right); m[4] = s8(g->advance);
            put_be32(m + 5, off);
            if (g->cov_len) {
                memcpy(pix + off, g->cov, g->cov_len);
                off += (uint32_t)g->cov_len;
            }
        }
        unsigned char *ex = met + (size_t)glyph_count * 9;
        ex[0] = s8(min_top); ex[1] = s8(min_left);
        ex[2] = s8(max_bottom); ex[3] = s8(max_adv); ex[4] = s8(max_adv);
        ex[5] = ex[6] = ex[7] = ex[8] = 0;
        rc = oa_bitmap_font_open(&f->font, f->blob, f->blob_len);
    }
    /* Both stb and FreeType-path coverage buffers are malloc-owned. */
    for (int i = 0; i < 95; i++)
        free(ascii[i].cov);
    for (int i = 0; i < n_extra; i++)
        free(extras[i].cov);
    if (ft_face) {
        switch (rc) {
        case 0:
            f->ft_face = ft_face;
            break;
        default:
            ftapi.done_face(ft_face);
            break;
        }
    }
    if (rc) {
        if (f) {
            free(f->blob);
            free(f);
        }
        return rc;
    }
    *out = f;
    return 0;
}

int oa_ttf_font_load_file(oa_ttf_font **out, const char *path, int pixel_size)
{
    if (!out || !path)
        return EINVAL;
    *out = NULL;
    FILE *f = fopen(path, "rb");
    if (!f)
        return ENOENT;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return EIO;
    }
    long len = ftell(f);
    if (len < 12 || len > 16 * 1024 * 1024) {
        fclose(f);
        return EINVAL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return EIO;
    }
    unsigned char *buf = malloc((size_t)len);
    if (!buf) {
        fclose(f);
        return ENOMEM;
    }
    if (fread(buf, 1, (size_t)len, f) != (size_t)len) {
        free(buf);
        fclose(f);
        return EIO;
    }
    fclose(f);
    int rc = oa_ttf_font_load(out, buf, (size_t)len, pixel_size);
    free(buf);
    return rc;
}

const struct oa_bitmap_font *oa_ttf_font_get(const oa_ttf_font *f)
{
    return f ? &f->font : NULL;
}

void oa_ttf_font_free(oa_ttf_font *f)
{
    if (!f)
        return;
    if (f->ft_face && ftapi.done_face)
        ftapi.done_face(f->ft_face);
    free(f->blob);
    free(f);
}
