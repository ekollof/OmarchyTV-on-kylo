/* Pure filter slice/text-box map. No UI or host I/O. */
#include "openaurora/filter_text_box.h"

#include <errno.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void set_rect(struct oa_filter_rect *out, int32_t l, int32_t t,
                     int32_t r, int32_t b)
{
    if (out) {
        out->left = l;
        out->top = t;
        out->right = r;
        out->bottom = b;
    }
}

int oa_filter_listbox_slices(struct oa_filter_rect *mTopL,
                             struct oa_filter_rect *mRowL,
                             struct oa_filter_rect *mRowM,
                             struct oa_filter_rect *mRowR,
                             struct oa_filter_rect *mBotL,
                             struct oa_filter_rect *rowPos)
{
    /* Records 475/477 via svg-rects: top 16, row 70, bottom 10. */
    set_rect(mTopL, 225, 153, 235, 169);
    set_rect(mRowL, 235, 176, 235, 246);
    set_rect(mRowM, 244, 178, 319, 248);
    set_rect(mRowR, 328, 178, 329, 248);
    set_rect(mBotL, 228, 251, 228, 261);
    set_rect(rowPos, 244, 178, 319, 248);
    return 0;
}

int oa_filter_row_containers(struct oa_filter_rect *filterSortTypeList,
                             struct oa_filter_rect *text1,
                             struct oa_filter_rect *labelLong,
                             struct oa_filter_rect *selectionbox)
{
    /* Record 636: dialog/list share 60,117,666,467. */
    set_rect(filterSortTypeList, 60, 117, 666, 467);
    /* rowItems460 via svg-rects. */
    set_rect(text1, 11, -16, 393, 34);
    set_rect(labelLong, 11, -16, 500, 34);
    set_rect(selectionbox, 412, -9, 805, 51);
    return 0;
}

int oa_filter_selectionbox_fa504(struct oa_filter_rect *mRowM,
                                 struct oa_filter_rect *textPos,
                                 struct oa_filter_rect *alignment,
                                 struct oa_filter_rect *iconL,
                                 struct oa_filter_rect *iconR)
{
    /* Record 504 via svg-rects. */
    set_rect(mRowM, 282, 107, 372, 173);
    set_rect(textPos, 286, 94, 367, 162);
    set_rect(alignment, 282, 107, 372, 173);
    set_rect(iconL, 261, 121, 279, 147);
    set_rect(iconR, 375, 121, 393, 147);
    return 0;
}

int oa_filter_selectionbox_textpos(int skin, struct oa_filter_rect *out)
{
    if (!out)
        return -EINVAL;
    /* 504 FA (286,94,367,162); 505 UFA +2 top; 506 +2 shorter bottom
     * (white #FFFFFF textPos); 507 UFA-shape grey #AAAAAA textPos. */
    switch (skin) {
    case 504:
        set_rect(out, 286, 94, 367, 162);
        return 0;
    case 505:
        set_rect(out, 286, 96, 367, 162);
        return 0;
    case 506:
        set_rect(out, 286, 94, 367, 160);
        return 0;
    case 507:
        set_rect(out, 286, 96, 367, 162);
        return 0;
    default:
        return -EINVAL;
    }
}

struct oa_name_id {
    const char *name;
    int id;
};

/* Non-mirror IDs from getWidgetStandardName 0x00eee798 switch. */
static const struct oa_name_id NAME_IDS[] = {
    { "background", 47 }, /* 0x2f -> DAT_00eeea60 -> background.png */
    { "mRowL", 17 }, /* DAT_00eee9fc -> mRowL */
    { "gRowL", 5 }, /* DAT_00eee9cc -> gRowL */
    { "iconL", 50 }, /* DAT_00eeea70 -> iconL */
    { "alignment", 53 }, /* DAT_00eeea78 -> alignment */
    { "mRowR", 22 }, /* DAT_00eee9e8 -> mRowR */
    { "gRowR", 10 }, /* DAT_00eee9b8 -> gRowR */
    { "iconR", 51 }, /* DAT_00eeea6c -> iconR */
    { "mRowM", 18 }, /* DAT_00eee9ec -> mRowM */
    { "gRowM", 6 }, /* DAT_00eee9bc -> gRowM */
    { "textPos", 42 }, /* DAT_00eeea4c -> textPos */
    { "fontRegular", 65 },
    { "fontBold", 66 },
    { "fontLight", 67 },
    { "fontItalic", 68 },
    { "fontBoldItalic", 69 },
    { "fontLightItalic", 70 },
    { "selectionbox", -1 }, /* literal UString, not a standard name */
    { "addition", -1 }, /* literal at 0x010b3ad8 */
};

int oa_filter_selectionbox_name_id(const char *name, int *out)
{
    size_t i;
    if (!name || !out)
        return -EINVAL;
    for (i = 0; i < sizeof NAME_IDS / sizeof NAME_IDS[0]; i++) {
        if (!strcmp(name, NAME_IDS[i].name)) {
            *out = NAME_IDS[i].id;
            return 0;
        }
    }
    return -ENOENT;
}

int oa_filter_static_value_top(int row, int *out)
{
    if (!out || row < 0 || row > 9)
        return -EINVAL;
    /* Focus bar top 228 is row 0's Y; vendor step 70; skin offset -13. */
    *out = 228 + row * 70 - 13;
    return 0;
}

int oa_filter_value_dy(int focused, int enabled, int *out)
{
    if (!out)
        return -EINVAL;
    /* Focused rows use FA/FI (top 94); unfocused disabled rows use UFI 507
     * (top 96, +2). Unfocused enabled rows share the base 13 with focused:
     * stock dy 13 across rows 1-6, 16/15 on rows 7/8, so 13/15 is within
     * 1 px. */
    if (!focused && !enabled)
        *out = 15;
    else
        *out = 13;
    return 0;
}

int oa_filter_focused_label_dy(int *out)
{
    if (!out)
        return -EINVAL;
    *out = 14;
    return 0;
}

int oa_filter_label_bottom_offset(const char *label, int *out)
{
    if (!label || !out)
        return -EINVAL;
    /* Descenders (gjpqy) reach font7 metric bottom 57 and align 17 below
     * the row bottom; slashes reach only 54 and align 16; plain glyphs
     * (bottom 49) align 21. Stock ink bottoms: plain rowY+45, slash
     * rowY+50, descender main body rowY+49 (FILTER-SLASH-OFFSET-2026-12-05). */
    int slash = 0;
    for (const char *p = label; *p; p++) {
        char c = *p;
        if (c == 'g' || c == 'j' || c == 'p' || c == 'q' || c == 'y') {
            *out = 17;
            return 0;
        }
        if (c == '/')
            slash = 1;
    }
    *out = slash ? 16 : 21;
    return 0;
}

int oa_filter_disabled_label_bottom_offset(const char *label, int *out)
{
    if (!label || !out)
        return -EINVAL;
    /* Disabled (UFI) row labels render in font16 (stock ink matches
     * font16 metrics exactly: Profielopties 232x47, Satellietlijst
     * 215x47), unlike their font7 values. Font16 descenders (metric
     * bottom 65) put the full ink bottom at rowY+59, i.e. offset 7 from
     * rowBottom (rowY+66); both catalogue disabled labels have
     * descenders. Other classes have no stock evidence and delegate to
     * the font7 rule. */
    for (const char *p = label; *p; p++) {
        char c = *p;
        if (c == 'g' || c == 'j' || c == 'p' || c == 'q' || c == 'y') {
            *out = 7;
            return 0;
        }
    }
    return oa_filter_label_bottom_offset(label, out);
}

int oa_filter_label_top(int rowBottom, int bottomOffset, int h, int *out)
{
    int64_t top;
    if (!out || h < 1)
        return -EINVAL;
    top = (int64_t)rowBottom - bottomOffset - h + 1;
    if (top < INT32_MIN || top > INT32_MAX)
        return -EOVERFLOW;
    *out = (int)top;
    return 0;
}

int oa_filter_row_skins(struct oa_filter_rect *fa479,
                        struct oa_filter_rect *ufa481,
                        struct oa_filter_rect *ufi482)
{
    /* svg-rects: 479/481 share the 66 px middle; 482 is +12x/+10y. */
    set_rect(fa479, 54, 61, 174, 127);
    set_rect(ufa481, 54, 61, 174, 127);
    set_rect(ufi482, 66, 71, 162, 143);
    return 0;
}

int oa_filter_row_skin_delta(struct oa_filter_rect *out)
{
    if (!out)
        return -EINVAL;
    /* 482 minus 481 middle slice: narrower, 10 lower, 6 taller. */
    out->left = 12;
    out->top = 10;
    out->right = -12;
    out->bottom = 6;
    return 0;
}
