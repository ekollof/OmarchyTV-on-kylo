/* Stock channel-list layout from DialogAdvancedChannelList.svg + p0/04.
 * Pure data/arithmetic; no UI or device I/O. */
#include "openaurora/channel_layout.h"

#include <errno.h>
#include <string.h>

int oa_channel_layout_default(oa_channel_layout *out)
{
    if (!out)
        return -EINVAL;
    memset(out, 0, sizeof *out);
    out->panel = (oa_channel_rect){ 0, 0, 780, 1080 };
    out->banner = (oa_channel_rect){ 0, 0, 780, 162 };
    out->title = (oa_channel_rect){ 51, 2, 698, 67 };
    out->filter_info = (oa_channel_rect){ 123, 50, 766, 95 };
    out->tabs[0] = (oa_channel_rect){ 12, 100, 262, 159 };
    out->tabs[1] = (oa_channel_rect){ 264, 100, 514, 159 };
    out->tabs[2] = (oa_channel_rect){ 516, 100, 766, 159 };
    out->list = (oa_channel_rect){ 19, 179, 769, 1090 };
    out->logo = (oa_channel_rect){ 610, 21, 766, 66 };
    out->row = (oa_channel_rect){ 19, 195, 767, 261 };
    out->row_pitch = 75;
    out->row_height = 66;
    out->row_text_height = 34;
    out->focus_text_height = 40;
    out->list_top_inset = 16;
    out->list_bottom_inset = 10;
    out->scroll_min_bar = 36;
    /* SVGListBoxBase::createScrollBars 0x010bbd38 builds the window as
     * x=+0x214, y=+0x1fc, right=+0x21c and bottom=visible*step+top
     * -(step-rowHeight). listboxFA.svg (record 28) has rowPos/mRowL height
     * 75 px, so calculateHeight 0x010bb7ec stores step=75 in +0x1f4 and
     * renderBackground 0x010bd304 stores rowPos height=75 in +0x1f8. With
     * visible=11 and the list's parent offset (x19, y179) plus top inset 16,
     * the absolute window is x768..771, y195..1019 (exclusive y1=1020,
     * 825 px). The 66 px
     * visible row background (listboxrowFA record 32) is not the listbox row
     * slot and must not shorten the scrollbar window. The stock capture puts
     * the track/grip in x768..771 (4 px), so the exclusive right edge is 772. */
    out->scroll = (oa_channel_rect){ 768, 195, 772,
        out->row.y + 11 * out->row_pitch };

    const uint8_t panel[3] = { 190, 30, 45 };      /* #BE1E2D */
    const uint8_t banner[3] = { 178, 29, 43 };     /* #811924 @ 2/10 */
    const uint8_t tab[3] = { 193, 71, 83 };        /* white @ 7/10 */
    const uint8_t tab_sel[3] = { 255, 255, 255 };
    const uint8_t focus[3] = { 254, 148, 25 };     /* #FE9419 */
    const uint8_t text[3] = { 255, 255, 255 };
    const uint8_t focus_text[3] = { 126, 0, 10 };  /* #7E000A */
    const uint8_t muted[3] = { 198, 198, 198 };    /* #C6C6C6 */
    /* Scrollbar track: SVGScrollBar::renderBackground paints the background
     * surface with the #811924 inner rectangle (records 61/62 caps), and the
     * stock capture shows a solid #811924 column x768..771 behind the white
     * grip (renderBar draws the moving bar on top). #811924 = (129,25,36). */
    const uint8_t track[3] = { 129, 25, 36 };      /* #811924 */
    memcpy(out->panel_rgb, panel, sizeof panel);
    memcpy(out->banner_rgb, banner, sizeof banner);
    memcpy(out->tab_rgb, tab, sizeof tab);
    memcpy(out->tab_selected_rgb, tab_sel, sizeof tab_sel);
    memcpy(out->focus_rgb, focus, sizeof focus);
    memcpy(out->text_rgb, text, sizeof text);
    memcpy(out->focus_text_rgb, focus_text, sizeof focus_text);
    memcpy(out->muted_rgb, muted, sizeof muted);
    memcpy(out->track_rgb, track, sizeof track);
    return 0;
}

int oa_channel_tab_at(const oa_channel_layout *layout, int x, int y)
{
    if (!layout)
        return -1;
    for (int i = 0; i < 3; i++) {
        const oa_channel_rect *r = &layout->tabs[i];
        if (x >= r->x && x < r->x1 && y >= r->y && y < r->y1)
            return i;
    }
    return -1;
}

int oa_channel_row_rect(const oa_channel_layout *layout, int index,
                        oa_channel_rect *out)
{
    if (!layout || !out || index < 0)
        return -EINVAL;
    int y = layout->row.y + index * layout->row_pitch;
    if (y < layout->row.y || y >= layout->panel.y1)
        return -ERANGE;
    *out = layout->row;
    out->y = y;
    out->y1 = y + layout->row_height;
    return 0;
}

int oa_channel_visible_rows(const oa_channel_layout *layout)
{
    if (!layout || layout->row_pitch <= 0)
        return -EINVAL;
    int usable = (layout->list.y1 - layout->list.y) -
                 layout->list_top_inset - layout->list_bottom_inset;
    if (usable <= 0)
        return 0;
    return usable / layout->row_pitch;
}
