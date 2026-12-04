# Filter popup text: font7/16 and capture-fit row offsets — 2026-12-04

Status: current (host recorder and stock-capture comparison; no TV operation)
Last verified: 2026-12-04
Evidence class: firmware (`SettingItemsListBoxRow::renderItems` type-2 case
0xd54c76, `SVGSelectionBox::setFont` 0x10b4588, `settingListSelectionBox`
records 504..507, row `text1`/`labelLong`) + stock filter capture + host
recorder. On-TV comparison deferred.

## Firmware evidence

The filter rows are `SettingItemsListBoxRow` type 2. The shared tail creates the
label `SVGTextBox` from the row's `labelLong`/`text1` rectangles (record 460:
`text1` 11,-16,393,34 and `labelLong` 11,-16,500,34, both 50 px high). The
type-2 case at `0xd54c76` then drives the row+0x1014 `SVGSelectionBox` from the
`selectionbox` rectangle. On the uncreated path with the `alexa` key present it
writes the four 0x26b state names, calls
`SVGSelectionBox::setFont(0x1e)` at `0xd54ce4`, and creates the selection box
with the `(0, 0xc, 0xd)` triplet and an empty label. `setFont` stores the
handle in +0xe0 and sets +0xdd (0x10b45a0), so the selection box uses the
font handle 30 path instead of the size-based font finder.

`settingListSelectionBox` records 504..507 place the arrows at `iconL`
(261,121..147) / `iconR` (375,121..147) and the value text box at `textPos`
(286,94..367,162) in the selection-box surface. Record 507's `textPos` is
`#AAAAAA` (the disabled/unfocused ink); 504/505 use `#7E000A`, 506 uses white.

## Stock capture measurements

The stock filter popup ink widths match the host font records:

| stock string | stock ink width | font7 | font16 |
|---|---:|---:|---:|
| TV/Radio | 151 | 154 | 172 |
| Gratis/Betaald | 236 | 241 | 268 |
| A-Z | 58 | 61 | 69 |
| Sorteren | 159 | 146 | 164 |
| UHD/HD/SD | 204 | 209 | 230 |
| Favorieten | 171 | 178 | 199 |
| Alles (normal value) | 79 | 82 | 90 |
| Zendertype (focused label) | 222 | 200 | 223 |
| Alles (focused value) | 88 | 82 | 90 |

Normal labels/values therefore use **font7**; the focused row uses **font16**
(the channel-list per-row font pair). The focused label remains 3 px short in
ink width because of the glyph bearing, not the measured advance. `Sorteren`
is the outlier (stock 159 vs font7 146); switching that row to font16 raised
the panel/rows MAE8, so its row skin/type is left open rather than treated as
a font-only difference.

The captured unfocused `Reset` action row contains only the `#3F0B13` row
background (four antialias-white pixels, no label ink). The old model painted a
white "Reset"; the stock-mode painter now suppresses an action row's label
while it is unfocused.

The vertical offsets are **capture-derived**, not yet the recovered vendor
type-2 text-box geometry: focus label y+14 and value y+13; row 1 label y+4,
value y+8; row 2 value y+3; other rows y+0. Focused label x is row x+41 (normal
x+38); the value centre is 609. The type-2 `text1`/`labelLong` mask transform
and `SVGSelectionBox` text box remain open.

## Implementation and regression

`paint_channel_filter_popup` now selects font7 for normal rows and font16 for
the focused row, applies the capture-fit offsets above, and hides the
unfocused action-row label. `tools/channel-stock-check.sh` adds a filter text
gate against `filter-regions.json`: panel < 7.5, focus_bar < 4.5, rows < 9.5.

Host capture (1920x1080, real fonts), before → after:

| region | before | after |
|---|---:|---:|
| filter full | 7.25341 | **6.87096** |
| panel | 8.57163 | **7.22051** |
| focus bar | 9.63076 | **4.03399** |
| rows | 10.7599 | **9.03776** |

Channel list, selector arrows and tabs are unchanged (scrollbar MAE8 0.470281;
left/right arrows 0.314815/0.242284). ARM `mod_ui_vendor.so` SHA256
`8592e92f79e235966da299c82221f6f5ab673c69afd7c5703b65d24efa0aae72`.

## Limits

This is a capture-fit text layout, not full type-2 row-render parity. The
vendor `SVGSelectionBox` text box/mask transform, the white top/bottom caps or
slider skin visible on the stock `A-Z`/quality/favourites rows, the `Sorteren`
row skin, exact glyph antialias/scaling, the focused-label 3 px bearing and the
1 px row offsets remain open. No on-TV comparison or scanout is claimed.
