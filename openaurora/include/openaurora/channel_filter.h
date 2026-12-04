#ifndef OPENAURORA_CHANNEL_FILTER_H
#define OPENAURORA_CHANNEL_FILTER_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stock channel filter/sort popup, recovered from
 * ChannelListFilterSortDialog::initialiseFields 0x00e8f1a4 and
 * DialogFilterSortSelector.svg (BinSVG 636):
 *   panel 60,117,666,467 fill #494949, border #DCDCDC, dialog name
 *   "ChannelListFilter"; filterSortTypeList covers the same rect.
 * The item labels/values are language keys resolved through mod_i18n
 * against the shipped langprofile (41 locales, current->eng->key fallback):
 * CHANNEL_TYPE with ALL/DVB_AERIAL_ONLY/DVB_CABLE_ONLY/DVB_SATELLITE_ONLY/
 * IPTV_ONLY/ANALOG_ONLY, FILTER_TV_RADIO_LABEL with TV_ONLY/RADIO_ONLY/
 * TEXT_ONLY, FREE_PAY_LABEL with FILTER_FREE/FILTER_ENCRYPTED,
 * FILTER_LETTER_LABEL (A-Z) and SORT_LABEL with SORT_NUMERIC/SORT_ALPHABETIC.
 * The GUIDE language keys for favourites/profiles/satellite rows are real
 * dictionary keys too (FILTER_FAVOURITES_LABEL, PROFILE_OPTIONS,
 * SATELLITE_LIST_TITLE). Literals remain only where the firmware passes
 * literals: the UHD/HD/SD quality label, its SD/HD/UHD values (plus the empty
 * first key modelled as ALL), the Reset label, and the dynamically built A-Z
 * letter values (listed explicitly as ALL plus A..Z, matching the firmware's
 * 0x41-0x5b construction).
 * "ALL"/"NONE" are real keys (dut "Alles"/"Geen"); the firmware passes an
 * empty first-value key (pool word 0x015435ff) whose vendor-side rendering as
 * "Alles" is recorded but not statically explained, so the model uses ALL.
 *
 * Row pitch 70 is the captured settings-list step (rows at 186+70*N in the
 * p0/03 panel); the popup list is 350 px tall, so 5 rows are visible. The
 * vendor's current filter values come from the CA/filter view at runtime and
 * are not recovered; the project defaults are the first value of each item.
 * This helper performs no UI or host I/O.
 */
typedef struct {
    int x, y, x1, y1;
} oa_channel_filter_rect;

typedef struct {
    const char *key;                 /* language key, NULL if literal label */
    const char *const *values;       /* language keys */
    unsigned value_count;
    /* Firmware SettingType from ChannelListFilterSortDialog::initialiseFields
     * 0x00e8f1a4: 2 = SVGSelectionBox selector row, 4 = button/action row.
     * All ten filter items are built in catalogue order (loop r6 = 0..9 over
     * the 0x00e8f1a4 tbh dispatch): nine type-2 items then the type-4 Reset.
     * Rows 7 and 8 (PROFILE_OPTIONS, SATELLITE_LIST_TITLE) use the 13-arg
     * SettingItemC1 overload (...iiibb) whose trailing bools carry the live
     * enabled state (operator-profile count r9, satellite-configured flag);
     * both are 0 on this set. */
    unsigned setting_type;
    /* Runtime enabled state. Profielopties is constructed only when operator
     * profiles are installed (initialiseFields case 7 gate at 0x00e8f1a4) and
     * Satellietlijst only with satellite support (case 8); the 2026-11-19
     * stock capture — re-examined zoomed 2026-11-30 — shows both rows greyed
     * (UFI textPos #AAAAAA from settingListSelectionBoxUFI record 507) while
     * Favorieten stays white. The project defaults keep rows 7 and 8 disabled
     * to match that captured no-profile/no-satellite state; a live provider
     * would enable them. */
    int enabled;
} oa_channel_filter_item;

typedef struct {
    int selected;                    /* item index */
    unsigned value[10];              /* value index per item */
} oa_channel_filter;

typedef struct {
    /* Authored BinSVG record 636 layout (not opaque paint): main_rectangle
     * 60,117,666,467 and filterSortTypeList, fill #494949, border #DCDCDC. */
    oa_channel_filter_rect panel;
    int row_pitch;                   /* 70, captured settings-list step */
    int row_height;                  /* 66, SettingListBoxRowFA art */
    int visible_rows;                /* 5 */
    unsigned char panel_rgb[3], border_rgb[3];
    unsigned char focus_rgb[3], text_rgb[3], focus_text_rgb[3];
    /* Live render, read-only on-TV fb1 capture 2026-11-19: the shared
     * SettingItemsListBox paints a 638x920 #3F0B13 panel at 142,160..780,1080
     * (the same panel as the edit pane), a 75 px row step and a 614x65 #FE9419
     * focus bar starting at 152,228. Ten rows are visible, including the
     * UHD/HD/SD, FAVOURITES, greyed PROFILE_OPTIONS/SATELLITE_LIST and RESET
     * rows that record 636 does not name. */
    oa_channel_filter_rect render_panel;
    oa_channel_filter_rect render_focus;
    int render_row_pitch;
    int render_rows;
    unsigned char render_panel_rgb[3];
    /* SettingType=2 selection box. RowItems460's authored selectionbox
     * (412,-9,805,51) is transformed by the 615/813 HorizontalMaskScale;
     * settingListSelectionBoxFA504 then supplies 18x24 select_left/right
     * images (IDs 12/13). The stock capture resolves the one-pixel mask edge:
     * origins (463,249)/(742,249), with the value ink centred at (608,258). */
    oa_channel_filter_rect selector_left;
    oa_channel_filter_rect selector_right;
    int selector_value_center_x, selector_value_center_y;
} oa_channel_filter_layout;

#define OA_CHANNEL_FILTER_ITEMS 10

/* Fill the recovered popup defaults. -EINVAL for NULL. */
int oa_channel_filter_layout_default(oa_channel_filter_layout *out);

/* The fixed item catalogue (length OA_CHANNEL_FILTER_ITEMS), or NULL. */
const oa_channel_filter_item *oa_channel_filter_catalogue(void);

/* First value of every item and selected 0. -EINVAL for NULL. */
int oa_channel_filter_default(oa_channel_filter *out);

/* Move the selected item by delta, clamped to 0..OA_CHANNEL_FILTER_ITEMS-1.
 * Returns the new index or -EINVAL for NULL. */
int oa_channel_filter_move(oa_channel_filter *f, int delta);

/* Change the selected item's value by delta (wrapping within its values).
 * Returns the new value index or -EINVAL for NULL. */
int oa_channel_filter_change(oa_channel_filter *f, int delta);

#ifdef __cplusplus
}
#endif

#endif
