/* Filter slice/text-box map: exact resource rects, standard-name IDs and the
 * static pitch-70 value grid. Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>

#include "openaurora/filter_text_box.h"

int main(void)
{
    struct oa_filter_rect mTopL, mRowL, mRowM, mRowR, mBotL, rowPos;
    assert(oa_filter_listbox_slices(&mTopL, &mRowL, &mRowM, &mRowR, &mBotL,
                                    &rowPos) == 0);
    /* Records 475/477: top 16, row 70, bottom 10 (svg-rects). */
    assert(mTopL.bottom - mTopL.top == 16);
    assert(mRowL.bottom - mRowL.top == 70);
    assert(mRowM.right - mRowM.left == 75);
    assert(mRowR.right - mRowR.left == 1);
    assert(mBotL.bottom - mBotL.top == 10);
    assert(rowPos.left == 244 && rowPos.top == 178 && rowPos.right == 319 &&
           rowPos.bottom == 248);

    struct oa_filter_rect list, text1, labelLong, selectionbox;
    assert(oa_filter_row_containers(&list, &text1, &labelLong,
                                    &selectionbox) == 0);
    /* Record 636 has the dialog/list rect but no row slices. */
    assert(list.left == 60 && list.top == 117 && list.right == 666 &&
           list.bottom == 467);
    /* rowItems460: label top +1 over mRowM top, value box 412..805. */
    assert(text1.left == 11 && text1.top == -16 && text1.right == 393 &&
           text1.bottom == 34);
    assert(labelLong.left == 11 && labelLong.right == 500);
    assert(selectionbox.left == 412 && selectionbox.top == -9 &&
           selectionbox.right == 805 && selectionbox.bottom == 51);

    struct oa_filter_rect sm, st, sa, il, ir;
    assert(oa_filter_selectionbox_fa504(&sm, &st, &sa, &il, &ir) == 0);
    assert(sm.left == 282 && sm.top == 107 && sm.right == 372 &&
           sm.bottom == 173);
    /* Value textPos extends 13 above and 11 into the 66 px middle. */
    assert(st.left == 286 && st.top == 94 && st.right == 367 &&
           st.bottom == 162);
    assert(st.top - sm.top == -13 && st.bottom - sm.bottom == -11);
    assert(sa.left == sm.left && sa.top == sm.top && sa.right == sm.right &&
           sa.bottom == sm.bottom);
    assert(ir.left - il.left == 114 && ir.right - il.right == 114);
    assert(il.right - il.left == 18 && il.bottom - il.top == 26);

    struct oa_filter_rect tp;
    assert(oa_filter_selectionbox_textpos(504, &tp) == 0 && tp.top == 94 &&
           tp.bottom == 162);
    assert(oa_filter_selectionbox_textpos(505, &tp) == 0 && tp.top == 96 &&
           tp.bottom == 162);
    assert(oa_filter_selectionbox_textpos(506, &tp) == 0 && tp.top == 94 &&
           tp.bottom == 160);
    assert(oa_filter_selectionbox_textpos(507, &tp) == 0 && tp.top == 96);
    assert(oa_filter_selectionbox_textpos(503, &tp) == -EINVAL);
    assert(oa_filter_selectionbox_textpos(504, NULL) == -EINVAL);

    /* renderBackground 0x010b3798 standard names (non-mirror). */
    int id = -999;
    assert(oa_filter_selectionbox_name_id("background", &id) == 0 &&
           id == 47);
    assert(oa_filter_selectionbox_name_id("mRowL", &id) == 0 && id == 17);
    assert(oa_filter_selectionbox_name_id("gRowL", &id) == 0 && id == 5);
    assert(oa_filter_selectionbox_name_id("iconL", &id) == 0 && id == 50);
    assert(oa_filter_selectionbox_name_id("alignment", &id) == 0 &&
           id == 53);
    assert(oa_filter_selectionbox_name_id("mRowR", &id) == 0 && id == 22);
    assert(oa_filter_selectionbox_name_id("gRowR", &id) == 0 && id == 10);
    assert(oa_filter_selectionbox_name_id("iconR", &id) == 0 && id == 51);
    assert(oa_filter_selectionbox_name_id("mRowM", &id) == 0 && id == 18);
    assert(oa_filter_selectionbox_name_id("gRowM", &id) == 0 && id == 6);
    assert(oa_filter_selectionbox_name_id("textPos", &id) == 0 && id == 42);
    assert(oa_filter_selectionbox_name_id("fontRegular", &id) == 0 &&
           id == 65);
    assert(oa_filter_selectionbox_name_id("fontBold", &id) == 0 && id == 66);
    assert(oa_filter_selectionbox_name_id("fontLight", &id) == 0 &&
           id == 67);
    assert(oa_filter_selectionbox_name_id("fontItalic", &id) == 0 &&
           id == 68);
    assert(oa_filter_selectionbox_name_id("fontBoldItalic", &id) == 0 &&
           id == 69);
    assert(oa_filter_selectionbox_name_id("fontLightItalic", &id) == 0 &&
           id == 70);
    assert(oa_filter_selectionbox_name_id("nope", &id) == -ENOENT);
    assert(oa_filter_selectionbox_name_id(NULL, &id) == -EINVAL);
    assert(oa_filter_selectionbox_name_id("textPos", NULL) == -EINVAL);

    /* Static grid: 228 + row*70 - 13. Uniform for every row, so it cannot
     * produce the fitted +8 deviations on labels r4/r6 and values r6/7/8 by
     * itself; that per-row transform stays open. */
    for (int row = 0; row < 10; row++) {
        int top = 0;
        assert(oa_filter_static_value_top(row, &top) == 0);
        assert(top == 228 + row * 70 - 13);
    }
    assert(oa_filter_static_value_top(-1, &id) == -EINVAL);
    assert(oa_filter_static_value_top(10, &id) == -EINVAL);
    assert(oa_filter_static_value_top(0, NULL) == -EINVAL);

    /* Row background skins (ctor setRowSVGName 1/0/3/2 → 479/481/480/482):
     * 479/481 share the 66 px middle; 482 is shifted and taller. The
     * whole-row +10 hypothesis is rejected by the stock pixels: disabled
     * rows 7/8 show labels -1 (candidate 1 above stock) but values +6/+5
     * (candidate 6/5 below stock), so no single whole-row dy fits both, and
     * +10 goes the wrong way for the values. Content positioning is
     * independent of the row background skin; fitted offsets stay. */
    struct oa_filter_rect fa, ufa, ufi, delta;
    assert(oa_filter_row_skins(&fa, &ufa, &ufi) == 0);
    assert(fa.left == 54 && fa.top == 61 && fa.right == 174 &&
           fa.bottom == 127);
    assert(ufa.left == 54 && ufa.top == 61 && ufa.right == 174 &&
           ufa.bottom == 127);
    assert(ufi.left == 66 && ufi.top == 71 && ufi.right == 162 &&
           ufi.bottom == 143);
    assert(ufi.bottom - ufi.top == 72);
    assert(fa.bottom - fa.top == 66);
    assert(oa_filter_row_skin_delta(&delta) == 0);
    assert(delta.left == 12 && delta.top == 10 && delta.right == -12 &&
           delta.bottom == 6);
    assert(oa_filter_row_skin_delta(NULL) == -EINVAL);
    /* No single whole-row dy fits labels (-1) and values (+6) together. */
    for (int dy = -12; dy <= 12; dy++) {
        int label_res = dy - (-1);
        int value_res = dy - 6;
        assert(label_res < -1 || label_res > 1 || value_res < -1 ||
               value_res > 1);
    }

    /* Derived screen-space value offsets: base 13, +2 UFI shift. */
    int dy = 0;
    assert(oa_filter_value_dy(1, 1, &dy) == 0 && dy == 13);
    assert(oa_filter_value_dy(0, 1, &dy) == 0 && dy == 13);
    assert(oa_filter_value_dy(0, 0, &dy) == 0 && dy == 15);
    assert(oa_filter_value_dy(1, 0, &dy) == 0 && dy == 13);
    assert(oa_filter_value_dy(0, 1, NULL) == -EINVAL);
    /* Focused label offset is uniform 14 (centering rejected). */
    assert(oa_filter_focused_label_dy(&dy) == 0 && dy == 14);
    assert(oa_filter_focused_label_dy(NULL) == -EINVAL);

    /* Label bottom-alignment rule: 17 with true descenders, 16 for
     * slash-only labels (font7 '/' metric bottom 54 vs descenders 57),
     * else 21. */
    int off = 0;
    assert(oa_filter_label_bottom_offset("Zendertype", &off) == 0 &&
           off == 17);
    assert(oa_filter_label_bottom_offset("TV/Radio", &off) == 0 &&
           off == 16);
    assert(oa_filter_label_bottom_offset("Gratis/Betalen", &off) == 0 &&
           off == 16);
    assert(oa_filter_label_bottom_offset("A-Z", &off) == 0 && off == 21);
    assert(oa_filter_label_bottom_offset("Sorteren", &off) == 0 &&
           off == 21);
    assert(oa_filter_label_bottom_offset("UHD/HD/SD", &off) == 0 &&
           off == 16);
    assert(oa_filter_label_bottom_offset("a/bp", &off) == 0 && off == 17);
    assert(oa_filter_label_bottom_offset("Favorieten", &off) == 0 &&
           off == 21);
    assert(oa_filter_label_bottom_offset("Profielopties", &off) == 0 &&
           off == 17);
    assert(oa_filter_label_bottom_offset("Satellietlijst", &off) == 0 &&
           off == 17);
    assert(oa_filter_label_bottom_offset("Reset", &off) == 0 && off == 21);
    assert(oa_filter_label_bottom_offset("", &off) == 0 && off == 21);
    /* Disabled-row labels use font16: descenders align at offset 7
     * (stock full ink bottom rowY+59); other classes delegate. */
    assert(oa_filter_disabled_label_bottom_offset("Profielopties", &off) == 0 &&
           off == 7);
    assert(oa_filter_disabled_label_bottom_offset("Satellietlijst", &off) == 0 &&
           off == 7);
    assert(oa_filter_disabled_label_bottom_offset("TV/Radio", &off) == 0 &&
           off == 16);
    assert(oa_filter_disabled_label_bottom_offset("A-Z", &off) == 0 && off == 21);
    assert(oa_filter_disabled_label_bottom_offset(NULL, &off) == -EINVAL);
    assert(oa_filter_disabled_label_bottom_offset("x", NULL) == -EINVAL);
    assert(oa_filter_label_bottom_offset(NULL, &off) == -EINVAL);
    assert(oa_filter_label_bottom_offset("x", NULL) == -EINVAL);
    /* Bottom-aligned tops: rowBottom - offset - H + 1. */
    int top = 0;
    assert(oa_filter_label_top(714, 21, 29, &top) == 0 && top == 665);
    assert(oa_filter_label_top(644, 17, 36, &top) == 0 && top == 592);
    assert(oa_filter_label_top(0, 17, 1, NULL) == -EINVAL);
    assert(oa_filter_label_top(0, 17, 0, &top) == -EINVAL);

    puts("ok filter text box: 475/477 slices, 636/460 containers, "
         "504 textPos, renderBackground names, static grid, row skins, "
         "derived values/labels/focus");
    return 0;
}
