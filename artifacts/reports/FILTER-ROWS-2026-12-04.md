# Filter rows 4–9 layout: SettingType map, Reset label, per-row text rows — 2026-12-04

Status: current (firmware recovery + host recorder + stock-capture comparison;
no TV operation)
Last verified: 2026-12-04
Evidence class: firmware (`initialiseFields` 0x00e8f1a4 tbh loop, `renderItems`
type-2/4 paths) + stock filter capture + host recorder.
Supersedes: the Reset-blanking in
[FILTER-TEXT-2026-12-04](FILTER-TEXT-2026-12-04.md) (stock shows white "Reset";
the type-4 path paints its label).

## Firmware SettingType map

`ChannelListFilterSortDialog::initialiseFields` builds the ten items in a
loop (r6 = 0..9 over the tbh dispatch at 0x00e8f1a8). Decoding the table
(base 0xe8f1ec) gives the execution order, which matches the catalogue and
the stock visual order:

| r6 | item | SettingType | ctor |
|---|---|---|---|
| 0 | CHANNEL_TYPE | 2 | d50174 |
| 1 | FILTER_TV_RADIO_LABEL | 2 | d50174 |
| 2 | FREE_PAY_LABEL | 2 | d50174 |
| 3 | FILTER_LETTER_LABEL (A-Z loop) | 2 | d50174 |
| 4 | SORT_LABEL | 2 | d50174 |
| 5 | UHD/HD/SD (computed label) | 2 | d50174 |
| 6 | FILTER_FAVOURITES_LABEL | 2 | d50174 |
| 7 | PROFILE_OPTIONS | 2 | d502f8 (`...iiibb`) |
| 8 | SATELLITE_LIST_TITLE | 2 | d502f8 (`...iiibb`) |
| 9 | Reset | 4 | d50174 |

Nine type-2 `SVGSelectionBox` rows, then the type-4 Reset button row. Rows 7
and 8 use the 13-arg `SettingItemC1` overload whose trailing bools carry the
live enabled state (r9 = operator-profile count at 0xe8fe62, fp =
satellite-configured flag at 0xe8fa3a); both are 0 on this set, hence the
captured disabled grey. `oa_channel_filter_item.setting_type` now encodes
this map and `check-channel-filter` asserts all ten entries. The painter
gates the centred value and the arrows on `setting_type == 2` (only type-2
rows own a selection box; behaviour unchanged for this catalogue).

## Stock row findings (all verified at 1:1 pixels)

- Row 9 Reset IS painted white ("Reset" ink y873..904). The previous
  suppression (unfocused action row blank) was wrong; the firmware type-4 path
  runs `setText(button, label)`.
- Rows 5–9 sit above the uniform 75 px grid. Same-string dense-ink tops:
  labels r5/r6/r7/r8/r9 at 593/671/732/802/873 (grid: 603/678/753/828/903),
  values r3–r8 at 461/530/610/680/753/833 (grid: 453/528/603/678/753/828).
  The painter now applies per-row capture-fit offsets (labels r4..r9:
  0/-5/-12/-9/-24/-28/-30; values r2..r8: +3/-2/-7/-3/-10/-13/-20, focused
  rows unchanged). The vendor row-position pass behind this drift (pitch-70
  grid fits 7/9 label rows uniformly, but breaks the verified rows 0–4) is
  unrecovered; the offsets are documented as fitted.
- Rows 4–7 carry dotted bottom-edge marks (white on rows 4/5, `#AAAAAA` on
  rows 6/7; rows 1–3/8/9 bottoms are clean panel). No drawing call for them
  was found in `SVGSelectionBox::renderBackground` (only surface resize and
  image/text children). They stay unpainted and open.

## Results

Host capture (1920x1080, real fonts), FILTER-TEXT baseline → now:

| region | before | after |
|---|---:|---:|
| filter full | 6.87096 | **6.44285** |
| panel | 7.22051 | **5.70809** |
| focus bar | 4.03399 | 4.03399 |
| rows | 9.03776 | **7.11001** |

Channel list, scrollbar and selector arrows unchanged. `check-channel-filter`
asserts the 10-item SettingType map; the capture gate is unchanged
(panel<7.5, focus<4.5, rows<9.5). ARM `mod_ui_vendor.so` SHA256
`6001d76d773a931e52ad7e5dd3ed3d16ce08351974da547d1fd675a4a6c68a39`;
`check-qemu-channel-scrollbar` still passes. Full host suite rc=0, docs
checks pass (368 reports).

## Row-position pass recovery (pitch-70 grid implemented)

`SettingItemsListBox`'s constructor hardcodes its skins
(`setSVGName(475..479)` for FA/UFA/FI/UFI plus row skins 480–482), and
records 475/477 give `mRowL` height **70** (`svg-rects`: top 16, row 70,
bottom 10) — so the vendor row step (+0x1f4, via `calculateHeight`
0x010bb7ec) is 70 and `renderBackground` places every row uniformly at
`step*index+yoff` (the `mla` at 0x010bd7b6). The render now uses this
pitch-70 grid. A first pitch-70 attempt with uniform +14/+13 offsets
rendered worse (rows MAE8 7.11 → 7.97), proving text placement also needs
the unrecovered per-row text-box/mask mapping; the committed per-row table
therefore keeps the MAE8-verified absolute text tops (candidate PNG
byte-identical to the 75-grid version). Same-string ink tops fit uniform
+13/+14 on this grid for most rows, with fitted deltas only where the
stock pixels deviate (labels r4/r6, values r6/r7/r8). The Reset row needs
no special case (858+13=871 vs measured 873). Still open: which container
supplies the filter listbox's slices (record 636 has none), the per-row
surface/text-box transform behind those deviations, and a live read or
static producer for +0x1f4/+0x1fc on this dialog.

## Limits

Per-row offsets are fitted, not derived; the vendor type-2 text-box/mask
transform and the dotted row-4–7 bottom marks (no drawing call found in
`renderBackground`) remain open. No on-TV comparison or scanout is claimed.
