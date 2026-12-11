#ifndef OPENAURORA_FILTER_TEXT_BOX_H
#define OPENAURORA_FILTER_TEXT_BOX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Pure filter slice/text-box map, recovered read-only from firmware.
 *
 * aurora.elf MD5 64c252340d3af6c5d66072611b7bad7a (ghidra_proj, Aurora).
 * BinSVG telefunken18_svg.txt/.bin via svg-rects (offline, no TV).
 * Standard names via SVGWindow::getWidgetStandardName 0x00eee798,
 * double-deref DAT->0178dfXX/0178e0XX->0153XXXX/0149XXXX/012AXXXX.
 *
 * Chain:
 * - Dialog record 636 carries only background/main_rectangle/
 *   filterSortTypeList (60,117,666,467); it has no row slices.
 * - SettingItemsListBox ctor binds SettingListBoxFA/UFA skins 475-479;
 *   records 475/477 supply top 16 / row 70 / bottom 10 and rowPos.
 * - Each row uses rowItems460: text1/labelLong for the label,
 *   selectionbox (412,-9,805,51) for the type-2 value box.
 * - Type-2 rows (SettingType 2, renderItems 0x00d54400 case 2) look up
 *   "selectionbox" in the row container (0x00d54e30 -> 0x0178d5b8 ->
 *   0x014df0fe) and create the SVGSelectionBox with the per-state skins
 *   from initialiseFields (FA/UFA 504/505 etc, not the 619 alexa fallback
 *   used when the row container holds an "alexa" rect).
 * - SVGSelectionBox::renderBackground 0x010b3798 draws the value through
 *   MaskPositioningTransform (mRowL/gRowL, mRowM/gRowM, mRowR/gRowR),
 *   HorizontalMaskScaleTransform (mRowM mask) and the textPos rectangle
 *   (+0x310), with alignment and font markers 65..70. No UI/host I/O here.
 */
struct oa_filter_rect {
    int32_t left, top, right, bottom;
};

/* Listbox slices from records 475/477 (svg-rects, untransformed). */
int oa_filter_listbox_slices(struct oa_filter_rect *mTopL,
                             struct oa_filter_rect *mRowL,
                             struct oa_filter_rect *mRowM,
                             struct oa_filter_rect *mRowR,
                             struct oa_filter_rect *mBotL,
                             struct oa_filter_rect *rowPos);

/* Row containers: record 636 dialog/list and rowItems460 label/value boxes. */
int oa_filter_row_containers(struct oa_filter_rect *filterSortTypeList,
                             struct oa_filter_rect *text1,
                             struct oa_filter_rect *labelLong,
                             struct oa_filter_rect *selectionbox);

/* Selectionbox skin 504 (FA): middle mask, value box, caps, alignment. */
int oa_filter_selectionbox_fa504(struct oa_filter_rect *mRowM,
                                 struct oa_filter_rect *textPos,
                                 struct oa_filter_rect *alignment,
                                 struct oa_filter_rect *iconL,
                                 struct oa_filter_rect *iconR);

/* UFA/FI/UFI textPos variants (505/506/507): 2 px top/bottom differences. */
int oa_filter_selectionbox_textpos(int skin, struct oa_filter_rect *out);

/* Row background skins from the SettingItemsListBox ctor
 * (setRowSVGName states 1/0/3/2 → 479/481/480/482). Records 479/481 share
 * the 66 px row (mRowM 54,61,174,127); 482 is shifted and taller
 * (mRowM 66,71,162,143, h72). 480 is the grey-filled 66 px row. */
int oa_filter_row_skins(struct oa_filter_rect *fa479,
                        struct oa_filter_rect *ufa481,
                        struct oa_filter_rect *ufi482);

/* UFI-vs-UFA middle-slice delta (482 minus 481): dx/dy/dw/dh. */
int oa_filter_row_skin_delta(struct oa_filter_rect *out);

/* renderBackground 0x010b3798 mask/rect standard-name IDs (non-mirror). */
int oa_filter_selectionbox_name_id(const char *name, int *out);

/* Static value-text origin on the firmware pitch-70 grid: row Y =
 * render_focus.y (228) + row*70, plus the skin textPos->mRowM offset
 * (textPos.top - mRowM.top = -13). This is the derived static grid without
 * the capture-fitted per-row deltas; rows 4/6 labels and 6/7/8 values sit
 * ~+8 lower in stock pixels by an unrecovered per-row transform. */
int oa_filter_static_value_top(int row, int *out);

/* Derived screen-space value offset: base 13 for FA/FI skins, +2 for the
 * UFI textPos top shift (504->507: 94->96) on unfocused disabled rows.
 * Stock dense-ink tops give dy 13 for rows 1-6 and 16/15 for rows 7/8, so
 * 13/15 matches within 1 px. Firmware sources: renderBackground 0x010b3798
 * textPos rects, ctor skins, initialiseFields SettingType map. */
int oa_filter_value_dy(int focused, int enabled, int *out);

/* Focused label offset: fitted 14 (stock top 242 = 228+14). Centering in
 * the 65 px focus bar is rejected: our any-ink H47 gives 228+(65-47)/2=237,
 * stock any-ink H45 gives 238, main-ink H36 gives 242 only when faint AA is
 * excluded by threshold. The threshold-dependent H makes centering fragile;
 * the uniform 14 matches stock and focus_bar MAE8 4.03399. */
int oa_filter_focused_label_dy(int *out);

/* Label bottom-alignment rule (recovered from stock ink bottoms):
 * ink bottom = rowBottom - offset; offset 17 for true descenders
 * (gjpqy), 16 for slash-only labels (font7 '/' metric bottom 54 vs
 * descenders 57), else 21. Stock bottoms match on every row
 * except row6 ("Favorieten", should be -21 but paints -17); row5 top +4 is
 * the shorter '/' glyph, not positioning. rowBottom is rowY + 66. */
int oa_filter_label_bottom_offset(const char *label, int *out);

/* Disabled-row (font16) label offset: 7 for descender labels (stock ink
 * bottom rowY+59), else delegates to oa_filter_label_bottom_offset. */
int oa_filter_disabled_label_bottom_offset(const char *label, int *out);

/* Bottom-aligned label top: top = rowBottom - bottomOffset - h + 1.
 * h is the measured ink height (>=1). Range failures leave output alone. */
int oa_filter_label_top(int rowBottom, int bottomOffset, int h, int *out);

#ifdef __cplusplus
}
#endif

#endif
