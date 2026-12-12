/* Generated CaskaydiaMono EF41 pack (tools/re/make_mono_pack.py):
 * every record opens under the firmware loader rules, advances are
 * uniform (monospace), non-ASCII packed-UTF8 lookup works, and glyphs
 * draw real coverage. Usage: font_mono <index> <bin> */
#include "openaurora/canvas.h"
#include "openaurora/font_bitmap.h"
#include "openaurora/font_pack.h"
#include "openaurora/font_text.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    const char *index = argc > 1 ? argv[1] : "ui/mono_font_index.txt";
    const char *bin = argc > 2 ? argv[2] : "ui/mono_font.bin";
    struct oa_font_pack pack;
    assert(!oa_font_pack_init(&pack, index, bin));
    assert(pack.count == 3);
    const uint8_t ink[4] = { 255, 255, 255, 255 };
    for (unsigned id = 0; id < pack.count; id++) {
        unsigned char *data = NULL;
        size_t size = 0;
        assert(!oa_font_pack_read(&pack, id, &data, &size));
        struct oa_bitmap_font f;
        assert(!oa_bitmap_font_open(&f, data, size));
        int height = 0;
        assert(!oa_bitmap_font_height(&f, &height) && height > 0);
        int cell = -1;
        for (const char *p = "iWM.8"; *p; p++) {
            char s[2] = { *p, 0 };
            int adv = 0;
            assert(!oa_font_text_measure(&f, s, 0, &adv) && adv > 0);
            if (cell < 0) cell = adv;
            assert(adv == cell);
        }
        int total = 0;
        assert(!oa_font_text_measure(&f, "Mono 123", 0, &total));
        assert(total == cell * 8);
        unsigned gi = 0;
        assert(!oa_bitmap_font_lookup(&f, 0xc2b7, &gi)); /* U+00B7 middle dot */
        /* Draw a sample line and require real coverage. */
        unsigned char pix[512 * 128 * 4];
        memset(pix, 0, sizeof pix);
        oa_canvas canvas = { pix, 512, 128 };
        assert(!oa_font_text_draw(&canvas, &f, "Mono 123", 4, 4, ink, 0, NULL));
        long lit = 0;
        for (size_t i = 3; i < sizeof pix; i += 4)
            if (pix[i]) lit++;
        assert(lit > 100);
        free(data);
    }
    oa_font_pack_free(&pack);
    puts("ok mono font pack: 3 EF41 records open, uniform advances, "
         "packed-UTF8 lookup, glyph coverage draws");
    return 0;
}
