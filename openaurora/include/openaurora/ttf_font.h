/* TTF/OpenType -> EF41 bitmap font, built at load time.
 *
 * Rasterizes a TrueType/OpenType font (via the vendored single-header
 * stb_truetype, common/third_party/) into the same EF41 record the
 * vendor packs use, then validates it with oa_bitmap_font_open().
 * The result is a drop-in oa_bitmap_font for every existing consumer
 * (font_text/font_draw, both skins) at an exact pixel size, with the
 * font's real bold/roman faces instead of blit-scaled bitmaps.
 *
 * Glyph set mirrors tools/re/make_mono_pack.py: ASCII 32..126 always
 * (missing codepoints become blank space-advance glyphs), plus
 * Latin-1 0xA0..0xFF and the EXTRA_CPS punctuation present in cmap.
 * EF41 metrics are int8, so oversized pixel sizes fail with ERANGE.
 * The input buffer is only needed during load (eager rasterization);
 * the returned font owns its EF41 blob. */
#ifndef OPENAURORA_TTF_FONT_H
#define OPENAURORA_TTF_FONT_H

#include <stddef.h>

#include "openaurora/font_bitmap.h"

typedef struct oa_ttf_font oa_ttf_font;

/* pixel_size is the em height in pixels (ascent+descent), 4..200.
 * Returns 0 on success (and *out set), an errno otherwise. */
int oa_ttf_font_load(oa_ttf_font **out, const void *data, size_t size,
                     int pixel_size);
int oa_ttf_font_load_file(oa_ttf_font **out, const char *path, int pixel_size);
const struct oa_bitmap_font *oa_ttf_font_get(const oa_ttf_font *f);
void oa_ttf_font_free(oa_ttf_font *f);

#endif
