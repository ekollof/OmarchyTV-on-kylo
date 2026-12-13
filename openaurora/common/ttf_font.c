/* TTF -> EF41 rasterizer; see ttf_font.h. Glyph geometry mapping:
 * stb boxes are baseline-relative (y up); EF41 metrics are
 * ascender-top-relative (y down), as in make_mono_pack.py:
 *   top = ascent_px - y1, bottom = ascent_px - y0, left = x0,
 *   right = x1, advance = advance_px. Coverage rows from stb are
 *   top-first, matching EF41 row order. */
#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"

#include "openaurora/ttf_font.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct oa_ttf_font {
    unsigned char *blob;
    size_t blob_len;
    struct oa_bitmap_font font;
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

static int rasterize(const stbtt_fontinfo *info, float scale, int ascent_px,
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
            rc = rasterize(&info, scale, ascent_px, cp, space_advance, g);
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
        rc = rasterize(&info, scale, ascent_px, 32 + i, space_advance, &ascii[i]);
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
    for (int i = 0; i < 95; i++)
        if (ascii[i].cov)
            stbtt_FreeBitmap(ascii[i].cov, &info);
    for (int i = 0; i < n_extra; i++)
        if (extras[i].cov)
            stbtt_FreeBitmap(extras[i].cov, &info);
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
    free(f->blob);
    free(f);
}
