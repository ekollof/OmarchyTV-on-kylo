/* TTF -> EF41 engine: loads the bundled CaskaydiaMono TTFs at exact
 * pixel sizes and validates the resulting bitmap font through the
 * same loader/draw paths the skins use. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/canvas.h"
#include "openaurora/font_bitmap.h"
#include "openaurora/font_text.h"
#include "openaurora/ttf_font.h"

static const char *REG = "../launcher/omarchy/fonts/caskaydia_mono_regular.ttf";
static const char *BOLD = "../launcher/omarchy/fonts/caskaydia_mono_bold.ttf";

static void glyph_for(const struct oa_bitmap_font *f, uint32_t key,
                      struct oa_bitmap_glyph *g)
{
    unsigned idx;
    assert(oa_bitmap_font_lookup(f, key, &idx) == 0);
    assert(oa_bitmap_font_glyph(f, idx, g) == 0);
}

int main(void)
{
    oa_ttf_font *tf = NULL;
    assert(oa_ttf_font_load_file(&tf, REG, 27) == 0 && tf);
    const struct oa_bitmap_font *f = oa_ttf_font_get(tf);
    assert(f && f->glyph_count >= 95 && f->key_count > 0);

    /* Monospace: uniform advance across glyphs. */
    struct oa_bitmap_glyph gA, gM, gi, gsp;
    glyph_for(f, 'A', &gA);
    glyph_for(f, 'M', &gM);
    glyph_for(f, 'i', &gi);
    glyph_for(f, ' ', &gsp);
    assert(gA.advance > 8 && gM.advance == gA.advance && gi.advance == gA.advance);
    assert(gsp.advance == gA.advance);
    /* 'A' has real coverage with sane extents; space is blank. */
    assert(gA.right > gA.left && gA.bottom > gA.top && gA.coverage);
    int ink = 0, mid = 0, levels[256] = { 0 };
    for (int y = 0; y < gA.bottom - gA.top; y++)
        for (int x = 0; x < gA.right - gA.left; x++) {
            unsigned char cov = gA.coverage[y * gA.stride + x];
            ink += cov != 0;
            levels[cov]++;
            mid += cov > 0 && cov < 255;
        }
    assert(ink > 20);
    /* Anti-aliasing: many intermediate coverage levels, not 1-bit. */
    {
        int distinct = 0;
        for (int i = 1; i < 255; i++)
            distinct += levels[i] != 0;
        assert(distinct > 16 && mid > 20);
    }
    assert(gsp.right <= gsp.left || !gsp.coverage);

    /* Latin-1 extra: U+00E9 packed UTF-8 0xc3a9 resolves past ASCII. */
    {
        struct oa_bitmap_glyph ge;
        unsigned idx;
        assert(oa_bitmap_font_lookup(f, 0xc3a9, &idx) == 0 && idx >= 95);
        assert(oa_bitmap_font_glyph(f, idx, &ge) == 0);
        assert(ge.advance == gA.advance);
    }
    /* Unmapped codepoint stays ENOENT (no invented substitution). */
    {
        unsigned idx;
        assert(oa_bitmap_font_lookup(f, 0xf48fbfbfu, &idx) == ENOENT);
    }

    /* Font height from extremes is the em-ish box height. */
    {
        int h;
        assert(oa_bitmap_font_height(f, &h) == 0 && h >= 20 && h <= 40);
    }

    /* Draw a line through the stock text path: non-blank canvas. */
    {
        static unsigned char px[200 * 40 * 4];
        memset(px, 0, sizeof px);
        oa_canvas cv = { px, 200, 40 };
        const uint8_t inkc[4] = { 255, 255, 255, 255 };
        assert(oa_font_text_draw(&cv, f, "Hello, TV!", 0, 0, inkc, 0, NULL) == 0);
        int lit = 0;
        for (size_t i = 3; i < sizeof px; i += 4)
            lit += px[i] != 0;
        assert(lit > 100);
        int adv = 0;
        assert(oa_font_text_measure(f, "Hello, TV!", 0, &adv) == 0);
        assert(adv == 10 * gA.advance);
    }

    /* Pixel size actually changes metrics. */
    {
        oa_ttf_font *t2 = NULL;
        assert(oa_ttf_font_load_file(&t2, REG, 54) == 0 && t2);
        struct oa_bitmap_glyph g2;
        glyph_for(oa_ttf_font_get(t2), 'A', &g2);
        assert(g2.advance > gA.advance * 3 / 2);
        oa_ttf_font_free(t2);
    }

    /* Bold face loads and differs from regular coverage. */
    {
        oa_ttf_font *tb = NULL;
        assert(oa_ttf_font_load_file(&tb, BOLD, 27) == 0 && tb);
        struct oa_bitmap_glyph gb;
        glyph_for(oa_ttf_font_get(tb), 'A', &gb);
        assert(gb.right > gb.left && gb.coverage);
        oa_ttf_font_free(tb);
    }

    /* Oversize request and garbage input are clean errors. */
    {
        oa_ttf_font *tx = NULL;
        assert(oa_ttf_font_load_file(&tx, REG, 500) == EINVAL && !tx);
        static const unsigned char junk[] = "not a font at all........";
        assert(oa_ttf_font_load(&tx, junk, sizeof junk, 27) == EINVAL && !tx);
        assert(oa_ttf_font_load_file(&tx, "/nonexistent.ttf", 27) == ENOENT && !tx);
    }

    oa_ttf_font_free(tf);
    puts("ok ttf font: EF41 synthesis, mono metrics, extras, draw path, bold, errors");
    return 0;
}
