/* Direct framebuffer paint test for UI iteration without a takeover.
 *
 * Renders a test sheet (upstream logo glyph at several sizes, the
 * OMARCHY block wordmark, monospace sample lines) into both fb1
 * frames using the real font libs, flips to frame 0 for a hold
 * period, then restores the original pan. Stock Aurora keeps
 * running throughout; it will repaint over the sheet on its next
 * present. Capture with tools/tvshot.py during the hold (or just
 * look at the panel).
 *
 *   fbtest [DEV] [FONT_INDEX] [FONT_PACK] [HOLD_SEC]
 * defaults: /dev/fb1 ui/mono_font_index.txt ui/mono_font.bin 8
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "openaurora/canvas.h"
#include "openaurora/font_bitmap.h"
#include "openaurora/font_pack.h"
#include "openaurora/font_text.h"
#include "logo_glyph.h"

static void draw_bitgrid(oa_canvas *c, const char *const *rows, int cols,
                         int nrows, int x, int y, int w, int h,
                         const uint8_t rgba[4])
{
    for (int row = 0; row < nrows; row++) {
        int py0 = y + row * h / nrows;
        int py1 = y + (row + 1) * h / nrows;
        if (py1 <= py0) continue;
        int col = 0;
        while (col < cols) {
            if (rows[row][col] != '1') { col++; continue; }
            int start = col;
            while (col < cols && rows[row][col] == '1') col++;
            int px0 = x + start * w / cols;
            int px1 = x + col * w / cols;
            if (px1 > px0)
                oa_canvas_fill(c, px0, py0, px1 - px0, py1 - py0,
                               rgba[0], rgba[1], rgba[2]);
        }
    }
}

static void tile(oa_canvas *c, int x, int y, int s)
{
    static const uint8_t green[4] = { 158, 206, 106, 255 };
    static const uint8_t black[4] = { 0, 0, 0, 255 };
    oa_canvas_fill(c, x, y, s, s, green[0], green[1], green[2]);
    draw_bitgrid(c, LOGO_GLYPH_ROWS, LOGO_GLYPH_W, LOGO_GLYPH_H,
                 x, y, s, s, black);
}

int main(int argc, char **argv)
{
    const char *dev = argc > 1 ? argv[1] : "/dev/fb1";
    const char *index_path = argc > 2 ? argv[2] : "ui/mono_font_index.txt";
    const char *pack_path = argc > 3 ? argv[3] : "ui/mono_font.bin";
    int hold = argc > 4 ? atoi(argv[4]) : 8;

    int fd = open(dev, O_RDWR);
    if (fd < 0) { perror(dev); return 1; }
    struct fb_var_screeninfo v;
    memset(&v, 0, sizeof v);
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) != 0) { perror("FBIOGET_VSCREENINFO"); return 1; }
    if (v.bits_per_pixel != 32) {
        fprintf(stderr, "%s: want 32bpp, got %u\n", dev, v.bits_per_pixel);
        return 1;
    }
    int W = (int)v.xres, H = (int)v.yres;
    int stride = (int)v.xres_virtual * 4;
    size_t total = (size_t)stride * v.yres_virtual;
    unsigned char *map = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) { perror("mmap"); return 1; }

    struct oa_font_pack pack;
    if (oa_font_pack_init(&pack, index_path, pack_path)) {
        fprintf(stderr, "font pack %s/%s: %s\n", index_path, pack_path,
                strerror(errno));
        return 1;
    }
    struct oa_bitmap_font fonts[3];
    unsigned char *datas[3] = {0};
    for (int i = 0; i < 3; i++) {
        unsigned char *data = NULL;
        size_t size = 0;
        if (oa_font_pack_read(&pack, (unsigned)i, &data, &size) ||
            oa_bitmap_font_open(&fonts[i], data, size)) {
            fprintf(stderr, "font id %d open failed\n", i);
            return 1;
        }
        datas[i] = data;
    }

    unsigned char *pixels = calloc((size_t)W * H * 4, 1);
    if (!pixels) return 1;
    oa_canvas c = { pixels, W, H };
    oa_canvas_clear(&c, 12, 11, 12, 255);
    if (argc > 5 && !strncmp(argv[5], "cue:", 4)) {
        /* Cue mode: one big centered line for owner-timed actions
         * (e.g. sleep/wake the Deck during a CEC capture window). */
        const char *text = argv[5] + 4;
        static const uint8_t frame_col[4] = { 181, 151, 144, 255 };
        static const uint8_t white_col[4] = { 250, 252, 251, 255 };
        int adv = 0;
        if (oa_font_text_measure(&fonts[2], text, 0, &adv) != 0) {
            free(pixels);
            return 1;
        }
        for (int i = 0; i < 8; i++)
            oa_canvas_fill(&c, 40 + i * 6, 40 + i * 6, W - 80 - i * 12, 6,
                           frame_col[0], frame_col[1], frame_col[2]);
        for (int i = 0; i < 8; i++)
            oa_canvas_fill(&c, 40 + i * 6, H - 46 - i * 6, W - 80 - i * 12, 6,
                           frame_col[0], frame_col[1], frame_col[2]);
        oa_font_text_draw(&c, &fonts[2], text, (W - adv) / 2, H / 2 - 30,
                          white_col, 0, NULL);
    } else {
    static const uint8_t accent[4] = { 181, 151, 144, 255 };
    static const uint8_t ink[4] = { 250, 252, 251, 255 };

    tile(&c, 40, 40, 24);
    tile(&c, 120, 40, 96);
    tile(&c, 280, 40, 192);
    oa_font_text_draw(&c, &fonts[0], "24", 44, 72, ink, 0, NULL);
    oa_font_text_draw(&c, &fonts[0], "96", 150, 144, ink, 0, NULL);
    oa_font_text_draw(&c, &fonts[0], "192", 340, 240, ink, 0, NULL);

    int ww = 1200;
    int cell = ww / LOGO_WORD_W;
    int wh = cell * LOGO_WORD_H;
    draw_bitgrid(&c, LOGO_WORD_ROWS, LOGO_WORD_W, LOGO_WORD_H,
                 (W - cell * LOGO_WORD_W) / 2, 320, cell * LOGO_WORD_W, wh,
                 accent);
    oa_font_text_draw(&c, &fonts[2], "Title Mono 123 iW", 60, 320 + wh + 40, ink, 0, NULL);
    oa_font_text_draw(&c, &fonts[1], "Body Mono 123 iW", 60, 320 + wh + 110, ink, 0, NULL);
    oa_font_text_draw(&c, &fonts[0], "Small Mono 123 iW", 60, 320 + wh + 165, ink, 0, NULL);
    }

    /* Copy RGBA canvas into both frame slots as BGRA. */
    for (int frame = 0; frame < 2; frame++) {
        unsigned char *dst = map + (size_t)frame * H * stride;
        for (int y = 0; y < H; y++) {
            const unsigned char *src = pixels + (size_t)y * W * 4;
            unsigned char *row = dst + (size_t)y * stride;
            for (int x = 0; x < W; x++) {
                row[x * 4 + 0] = src[x * 4 + 2];
                row[x * 4 + 1] = src[x * 4 + 1];
                row[x * 4 + 2] = src[x * 4 + 0];
                row[x * 4 + 3] = src[x * 4 + 3];
            }
        }
    }
    if (msync(map, total, MS_SYNC)) perror("msync");
    struct fb_var_screeninfo orig = v;
    v.yoffset = 0;
    if (ioctl(fd, FBIOPAN_DISPLAY, &v) != 0)
        fprintf(stderr, "pan to 0 failed: %s (sheet still in memory)\n",
                strerror(errno));
    fprintf(stderr, "fbtest: sheet up, holding %ds\n", hold);
    sleep((unsigned)hold);
    v = orig;
    if (ioctl(fd, FBIOPAN_DISPLAY, &v) != 0)
        fprintf(stderr, "pan restore failed: %s\n", strerror(errno));
    munmap(map, total);
    free(pixels);
    for (int i = 0; i < 3; i++) free(datas[i]);
    oa_font_pack_free(&pack);
    return 0;
}
