/* Channel filter/sort popup model: record-636 rects, item catalogue and
 * navigation. Pure host test. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "openaurora/channel_filter.h"

int main(void)
{
    oa_channel_filter_layout l;
    assert(oa_channel_filter_layout_default(&l) == 0);
    assert(l.panel.x == 60 && l.panel.y == 117 && l.panel.x1 == 666 &&
           l.panel.y1 == 467);
    assert(l.row_pitch == 70 && l.row_height == 66 && l.visible_rows == 5);
    assert(l.panel_rgb[0] == 73 && l.border_rgb[0] == 220 &&
           l.focus_rgb[0] == 254 && l.focus_text_rgb[0] == 126);
    /* Live render (fb1 capture 2026-11-19): record 636's rects are layout
     * metadata; the shared list box paints at 142,160..780,1080. */
    assert(l.render_panel.x == 142 && l.render_panel.y == 160 &&
           l.render_panel.x1 == 780 && l.render_panel.y1 == 1080);
    assert(l.render_focus.x == 152 && l.render_focus.y == 228 &&
           l.render_focus.x1 == 766 && l.render_focus.y1 == 293);
    /* Live pitch 70: SettingItemsListBox ctor binds SettingListBoxFA/UFA
     * skins (records 475/477, mRowL height 70); the vendor row loop places
     * rows at step*index+yoff. record 636 has no row slices. */
    assert(l.render_row_pitch == 70 && l.render_rows == 10);
    assert(l.render_panel_rgb[0] == 63 && l.render_panel_rgb[1] == 11 &&
           l.render_panel_rgb[2] == 19);
    /* SettingType=2 selector: rowItems460 scaled 615/813, FA504's 18 px
     * image caps, and the live capture's one-pixel mask-edge resolution. */
    assert(l.selector_left.x == 463 && l.selector_left.y == 249 &&
           l.selector_left.x1 == 481 && l.selector_left.y1 == 273);
    assert(l.selector_right.x == 742 && l.selector_right.y == 249 &&
           l.selector_right.x1 == 760 && l.selector_right.y1 == 273);
    assert(l.selector_value_center_x == 608 && l.selector_value_center_y == 258);
    assert(oa_channel_filter_layout_default(NULL) == -EINVAL);

    const oa_channel_filter_item *items = oa_channel_filter_catalogue();
    assert(items);
    assert(OA_CHANNEL_FILTER_ITEMS == 10);
    assert(!strcmp(items[0].key, "CHANNEL_TYPE") &&
           items[0].value_count == 6);
    assert(!strcmp(items[0].values[0], "ALL"));
    assert(!strcmp(items[0].values[5], "ANALOG_ONLY"));
    assert(!strcmp(items[1].key, "FILTER_TV_RADIO_LABEL") &&
           items[1].value_count == 3);
    assert(!strcmp(items[1].values[2], "TEXT_ONLY"));
    assert(!strcmp(items[2].key, "FREE_PAY_LABEL") &&
           items[2].value_count == 3);
    assert(!strcmp(items[2].values[0], "ALL"));
    assert(!strcmp(items[2].values[2], "FILTER_ENCRYPTED"));
    assert(!strcmp(items[3].key, "FILTER_LETTER_LABEL") &&
           items[3].value_count == 27);
    assert(!strcmp(items[3].values[0], "ALL"));
    assert(!strcmp(items[3].values[1], "A"));
    assert(!strcmp(items[3].values[26], "Z"));
    assert(!strcmp(items[4].key, "SORT_LABEL") &&
           items[4].value_count == 2);
    assert(!strcmp(items[4].values[0], "SORT_NUMERIC"));
    /* Live-only rows (fb1 capture 2026-11-19), literals pending i18n keys. */
    assert(!strcmp(items[5].key, "UHD/HD/SD") &&
           items[5].value_count == 4);
    assert(!strcmp(items[5].values[0], "ALL"));
    assert(!strcmp(items[5].values[1], "SD"));
    assert(!strcmp(items[5].values[2], "HD"));
    assert(!strcmp(items[5].values[3], "UHD"));
    assert(!strcmp(items[6].key, "FILTER_FAVOURITES_LABEL") &&
           !strcmp(items[6].values[0], "NONE") && items[6].enabled == 1);
    assert(!strcmp(items[7].key, "PROFILE_OPTIONS") && items[7].enabled == 0);
    assert(!strcmp(items[8].key, "SATELLITE_LIST_TITLE") && items[8].enabled == 0);
    assert(!strcmp(items[9].key, "Reset") && items[9].value_count == 0 &&
           items[9].values == NULL);
    /* Firmware SettingType map from initialiseFields 0x00e8f1a4 (loop r6 =
     * 0..9 over the tbh dispatch): nine type-2 SVGSelectionBox rows, then the
     * type-4 Reset button row. Rows 7/8 use the ...iiibb overload whose first
     * trailing bool is the live enabled state (operator-profile count /
     * satellite-configured flag), 0 on this set. */
    for (int i = 0; i < 9; i++)
        assert(items[i].setting_type == 2);
    assert(items[9].setting_type == 4);

    oa_channel_filter f;
    assert(oa_channel_filter_default(&f) == 0);
    assert(f.selected == 0 && f.value[0] == 0);
    assert(oa_channel_filter_move(&f, 1) == 1);
    assert(oa_channel_filter_move(&f, 10) == 9);
    assert(oa_channel_filter_move(&f, -10) == 0);
    assert(oa_channel_filter_move(NULL, 1) == -EINVAL);

    assert(oa_channel_filter_change(&f, 1) == 1);       /* DVB_AERIAL_ONLY */
    assert(oa_channel_filter_change(&f, -1) == 0);      /* ALL */
    assert(oa_channel_filter_change(&f, -1) == 5);      /* ANALOG_ONLY wrap */
    assert(oa_channel_filter_change(&f, 1) == 0);       /* ALL wrap */
    f.selected = 3;                                     /* ALL + A-Z */
    assert(oa_channel_filter_change(&f, 1) == 1);       /* A */
    assert(oa_channel_filter_change(&f, 25) == 26);     /* Z */
    assert(oa_channel_filter_change(&f, 1) == 0);       /* ALL wrap */
    assert(oa_channel_filter_change(&f, -1) == 26);     /* Z wrap */
    f.selected = 4;
    assert(oa_channel_filter_change(&f, 1) == 1);       /* ALPHABETIC */
    f.selected = 5;                                     /* UHD/HD/SD */
    assert(oa_channel_filter_change(&f, 1) == 1);       /* SD */
    assert(oa_channel_filter_change(&f, 1) == 2);       /* HD */
    assert(oa_channel_filter_change(&f, 1) == 3);       /* UHD */
    assert(oa_channel_filter_change(&f, 1) == 0);       /* ALL wrap */
    assert(oa_channel_filter_change(&f, -1) == 3);      /* UHD wrap */
    f.selected = 9;
    assert(oa_channel_filter_change(&f, 1) == -EINVAL); /* Reset: no value */
    assert(oa_channel_filter_change(NULL, 1) == -EINVAL);

    puts("ok channel filter: record-636 popup, 10-row live catalogue, "
         "SettingType map, move/change");
    return 0;
}
