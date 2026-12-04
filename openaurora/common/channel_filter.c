/* Channel filter/sort popup model. Pure; no UI or host I/O. */
#include "openaurora/channel_filter.h"

#include <errno.h>
#include <string.h>

static const char *const TYPE_VALUES[] = {
    "ALL", "DVB_AERIAL_ONLY", "DVB_CABLE_ONLY", "DVB_SATELLITE_ONLY",
    "IPTV_ONLY", "ANALOG_ONLY"
};
static const char *const TV_RADIO_VALUES[] = {
    "TV_ONLY", "RADIO_ONLY", "TEXT_ONLY"
};
/* ALL/NONE are real langprofile keys (dut "Alles"/"Geen", verified with
 * tools/re/langprofile-dump.cjs); the vendor passes an empty key for the
 * first value in several rows (literal pool word 0x015435ff at 0x00e8f4e4),
 * which the stock UI renders as "Alles" by a path not recovered from static
 * analysis (the shipped Dictionary has no "" entry). Using ALL renders the
 * documented Dutch text through the proven key path instead of a literal. */
static const char *const FREE_PAY_VALUES[] = {
    "ALL", "FILTER_FREE", "FILTER_ENCRYPTED"
};
/* The letter row builds its 26 values dynamically in firmware (chars
 * 0x41-0x5B appended as SettingValues after the empty first key); "A-Z" is
 * not a dictionary key. The model lists them explicitly. */
static const char *const LETTER_VALUES[] = { "ALL",
    "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M",
    "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z" };
static const char *const SORT_VALUES[] = {
    "SORT_NUMERIC", "SORT_ALPHABETIC"
};
/* The extra five rows are visible on live firmware. UHD/HD/SD is the
 * firmware's literal label (passed as const char*; not in the langprofile, so
 * i18n falls back to the literal, exactly as shipped). "Reset" is likewise
 * the firmware literal label (0x012c49f1). "A-Z" is not a dictionary key: the
 * firmware builds the 26 letter values dynamically. Favourites, profiles and
 * satellite rows use real keys (FILTER_FAVOURITES_LABEL, PROFILE_OPTIONS,
 * SATELLITE_LIST_TITLE), all langprofile-verified to the documented Dutch
 * text. Quality values are firmware-exact: SettingValue keys "", "SD", "HD"
 * and conditional "UHD" (initialiseFields case 5 DATs 0x015435ff/0x014fb987/
 * 0x014d5d67/0x015283b8; the UHD entry and the HD/SD label variant apply when
 * the panel reports UHD capability, as on this set). The empty first key is
 * modelled as ALL, which renders the documented dut "Alles" through the
 * proven key path; the vendor ""->"Alles" mechanism stays open. */
static const char *const QUALITY_VALUES[] = {
    "ALL", "SD", "HD", "UHD"
};
static const char *const FAVOURITES_VALUES[] = { "NONE", "ALL" };
static const char *const NONE_ALL_VALUES[] = { "NONE", "ALL" };
static const char *const ALL_ONLY_VALUES[] = { "ALL" };

/* Firmware SettingType per row from the 0x00e8f1a4 tbh loop (r6 = 0..9):
 * nine type-2 SVGSelectionBox rows, then the type-4 Reset button row.
 * Rows 7/8 use the ...iiibb overload: the first trailing bool is the live
 * enabled state (operator-profile count / satellite-configured flag), 0 on
 * this set, hence enabled 0 below. */
static const oa_channel_filter_item CATALOGUE[OA_CHANNEL_FILTER_ITEMS] = {
    { "CHANNEL_TYPE", TYPE_VALUES, 6, 2, 1 },
    { "FILTER_TV_RADIO_LABEL", TV_RADIO_VALUES, 3, 2, 1 },
    { "FREE_PAY_LABEL", FREE_PAY_VALUES, 3, 2, 1 },
    { "FILTER_LETTER_LABEL", LETTER_VALUES, 27, 2, 1 },
    { "SORT_LABEL", SORT_VALUES, 2, 2, 1 },
    { "UHD/HD/SD", QUALITY_VALUES, 4, 2, 1 },
    { "FILTER_FAVOURITES_LABEL", FAVOURITES_VALUES, 2, 2, 1 },
    { "PROFILE_OPTIONS", NONE_ALL_VALUES, 2, 2, 0 },
    { "SATELLITE_LIST_TITLE", ALL_ONLY_VALUES, 1, 2, 0 },
    { "Reset", NULL, 0, 4, 1 }          /* action row: no value */
};

int oa_channel_filter_layout_default(oa_channel_filter_layout *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->panel = (oa_channel_filter_rect){ 60, 117, 666, 467 };
    out->row_pitch = 70;
    out->row_height = 66;
    out->visible_rows = 5;
    const unsigned char panel[3] = { 73, 73, 73 };      /* #494949 */
    const unsigned char border[3] = { 220, 220, 220 };   /* #DCDCDC */
    const unsigned char focus[3] = { 254, 148, 25 };     /* #FE9419 */
    const unsigned char text[3] = { 255, 255, 255 };
    const unsigned char focus_text[3] = { 126, 0, 10 };  /* #7E000A */
    const unsigned char rendered[3] = { 63, 11, 19 };     /* #3F0B13 */
    memcpy(out->panel_rgb, panel, sizeof panel);
    memcpy(out->border_rgb, border, sizeof border);
    memcpy(out->focus_rgb, focus, sizeof focus);
    memcpy(out->text_rgb, text, sizeof text);
    memcpy(out->focus_text_rgb, focus_text, sizeof focus_text);
    out->render_panel = (oa_channel_filter_rect){ 142, 160, 780, 1080 };
    out->render_focus = (oa_channel_filter_rect){ 152, 228, 766, 293 };
    /* Row pitch stays 75 with per-row capture-fit text offsets below.
     * Firmware note: SettingItemsListBox's constructor hardcodes the
     * SettingListBoxFA/UFA skins (records 475/477, mRowL height 70), so the
     * vendor row step (+0x1f4) is 70 and renderBackground places rows at
     * step*index+yoff uniformly. A pitch-70 grid fits 7/9 label rows with a
     * uniform offset and predicts the Reset y exactly, but renders worse
     * through our font path (rows MAE8 7.11 -> 7.97) because text placement
     * also needs the unrecovered per-row text-box/mask mapping. Keep the
     * MAE8-verified 75 grid until that mapping is recovered; see
     * FILTER-ROWS-2026-12-04. */
    out->render_row_pitch = 75;
    out->render_rows = 10;
    memcpy(out->render_panel_rgb, rendered, sizeof rendered);
    /* HorizontalMaskScaleTransform: the row client is 615 px (the painted
     * focus fill is 614 px) over rowItems460's mRowM width 813. selectionbox
     * x=412/w=393 becomes x=463/w=297; FA504's 18 px caps place the right
     * image at 463+297-18=742. */
    const int row_width = out->render_focus.x1 - out->render_focus.x + 1;
    const int selector_x = out->render_focus.x + (412 * row_width) / 813;
    const int selector_w = (393 * row_width) / 813;
    const int selector_y = out->render_focus.y + 21;
    out->selector_left = (oa_channel_filter_rect){ selector_x, selector_y,
                                                  selector_x + 18, selector_y + 24 };
    out->selector_right = (oa_channel_filter_rect){ selector_x + selector_w - 18, selector_y,
                                                   selector_x + selector_w, selector_y + 24 };
    out->selector_value_center_x = 608;
    out->selector_value_center_y = out->render_focus.y + 30;
    return 0;
}

const oa_channel_filter_item *oa_channel_filter_catalogue(void)
{
    return CATALOGUE;
}

int oa_channel_filter_default(oa_channel_filter *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    return 0;
}

int oa_channel_filter_move(oa_channel_filter *f, int delta)
{
    if (!f)
        return -EINVAL;
    int selected = f->selected + delta;
    if (selected < 0)
        selected = 0;
    if (selected >= OA_CHANNEL_FILTER_ITEMS)
        selected = OA_CHANNEL_FILTER_ITEMS - 1;
    f->selected = selected;
    return selected;
}

int oa_channel_filter_change(oa_channel_filter *f, int delta)
{
    if (!f || f->selected < 0 || f->selected >= OA_CHANNEL_FILTER_ITEMS)
        return -EINVAL;
    unsigned count = CATALOGUE[f->selected].value_count;
    if (count == 0)
        return -EINVAL;
    int value = (int)f->value[f->selected] + delta;
    int wrapped = value % (int)count;
    if (wrapped < 0)
        wrapped += (int)count;
    f->value[f->selected] = (unsigned)wrapped;
    return wrapped;
}
