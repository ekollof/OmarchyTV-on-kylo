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

Host capture (1920x1080, real fonts), FILTER-TEXT baseline → pitch-70 →
derived values:

| region | before | pitch-70 fitted | derived values |
|---|---:|---:|---:|
| filter full | 6.87096 | 6.44285 | **6.31205** |
| panel | 7.22051 | 5.70809 | **5.24601** |
| focus bar | 4.03399 | 4.03399 | 4.03399 |
| rows | 9.03776 | 7.11001 | **6.52103** |

Channel list, scrollbar and selector arrows unchanged. `check-channel-filter`
asserts the 10-item SettingType map; `check-filter-text-box` pins the slice
map, row skins and derived value offsets; the capture gate is unchanged
(panel<7.5, focus<4.5, rows<9.5). ARM `mod_ui_vendor.so` SHA256
`ae2c600324cb0c4bff2a9a871d8686b3b6ad935424ad6c54f2ad8208f5d872d4`;
`check-qemu-channel-scrollbar` still passes. Full host suite rc=0, docs
checks pass (368 reports).

Update, later 2026-12-04: the value *positions* above are superseded by
[FILTER-VALUE-CENTER-2026-12-04](FILTER-VALUE-CENTER-2026-12-04.md) — the
vendor centres the string origin with round-half-up plus the left bearing
(full 6.31205→6.03997 here, panel 5.24601→4.28483, rows 6.52103→5.29590
against the same baseline chain). SettingType map, pitch-70 grid, derived
13/15 value offsets, label bottom-alignment and the slice/text-box map
stand as stated.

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
no special case (858+13=871 vs measured 873). The slice-container chain is
now recovered (see below); the per-row surface/text-box transform behind
those deviations and a live read or static producer for +0x1f4/+0x1fc on
this dialog stay open.

## Derived values (implemented)

Screen-space values are uniform: base dy 13 for FA/FI skins, +2 for the UFI
textPos top shift (504->507: 94->96) on unfocused disabled rows 7/8.
`oa_filter_value_dy()` returns 13 when focused or enabled, 15 otherwise;
`check-filter-text-box` pins it and the painter uses it (old per-row
14/20/22/20 removed). Stock value tops give dy 13 across rows 1-6 and 16/15
on rows 7/8, so 13/15 matches within 1 px; dense-ink now 0/-1/-1/0 on rows
5-8 (was +1/+6/+6/+5). Evidence: `derived-values.txt`, capture table above.

## Derived labels (implemented, two font residuals)

Labels are bottom-aligned: top = rowBottom - offset - H + 1, offset 17 with
descenders/slashes (gjpqy/) else 21 (`oa_filter_label_bottom_offset()` +
`oa_filter_label_top()`, pinned by `check-filter-text-box`). The painter
measures H per row via `channel_text_crop()` and falls back to the fitted
dy table only when measurement fails (focused font16 keeps fitted 14: stock
bottom -8, not -17/-21). Dense-ink rows 5-8: +4/+7/-1/-1 was, -1/0/-3/-3 now
(row6 fixed, row5 improved; row7/8 -3 from our 1 px taller H on
"Profielopties"/"Satellietlijst"). Row5 top +4 is the shorter '/' glyph and
row6 bottom is now correct (-21); both are font-glyph residuals, not
positioning. Evidence: `derived-values.txt`, capture table above.

## Slice-container / text-box recovery (static map closed)

Source: aurora.elf MD5 `64c252340d3af6c5d66072611b7bad7a`, BinSVG
`telefunken18_svg` via `svg-rects`, `getWidgetStandardName 0x00eee798`
(double-deref DAT→0178dfXX/0178e0XX→string). Evidence:
`artifacts/analysis/filter-textbox-2026-12-04/`.

- Record 636 has only `background/main_rectangle/filterSortTypeList`
  (60,117,666,467); row slices come from the ctor-bound 475–479 skins
  (top 16, row 70, bottom 10, `rowPos 244,178,319,248`).
  `calculateHeight 0x010bb7ec` writes +0x1fc/+0x1f4/+0x200 from the
  2/14, 5/17, 11/23 slice pairs.
- Rows use rowItems460: `text1 (11,-16,393,34)` / `labelLong` for labels,
  `selectionbox (412,-9,805,51)` for values. `renderItems 0x00d54400` case 2
  looks up `"selectionbox"` (0x00d54e30→0x0178d5b8→0x014df0fe); the 619 alexa
  fallback needs an `"alexa"` rect the filter rows lack, so they use the
  initialiseFields 504+ skins.
- `renderBackground 0x010b3798`: `background` (ID 47) then `"addition"`;
  left `mRowL`/`gRowL` (17/5) + `"iconL"` (50) cap, right `mRowR`/`gRowR`
  (22/10) + `"iconR"` (51) cap, middle HorizontalMaskScaleTransform
  `mRowM`/`gRowM` (18/6) + `"textPos"` (42) value rect and `"alignment"`
  (53); font markers 65–70. Record 504: `mRowM h66`, `textPos h68`
  (−13/−11), `iconL/R` 18×26; 505/507 +2 top, 506 −2 bottom.
- `common/filter_text_box.c` + `check-filter-text-box` pin every rect and
  all 17 name IDs plus the static grid `228 + row*70 − 13`.

Negative result: the static grid is uniform (2 px skin variants aside), so it
cannot produce the +8 fitted deviations on labels r4/r6 and values r6/7/8.
A whole-row skin shift is also rejected: the ctor maps UFI rows to skin 482
(`setRowSVGName(2,0x1e2)`), whose middle is +12x/+10y and 6 taller than
481 (`row-skins-479-482.txt`, `ctor-00d518f0.txt`), but disabled rows 7/8
show labels −1 (candidate 1 above stock) versus values +6/+5 (candidate 6/5
below stock; `per-row-deltas.txt`). No single whole-row dy fits both, and
+10 goes the wrong way for the values, so content positioning is independent
of the row background skin. That per-row label/value-specific transform, the
live +0x1f4/+0x1fc producers and the dotted row-4–7 marks (no draw call in
`renderBackground`) remain open.

## Limits

Value offsets (13/15), unfocused label bottom-alignment and focused label
offset (14) are all wired through helpers; per-row fitted table is removed
(fallbacks are uniform 13/14 and change no pixels for the current catalogue
since measurement succeeds; focused centering rejected at 237-238 vs stock
242). Live font7 '/' is index 15 (left=-1 top=12 right=13 bottom=54,
advance=11, H42, bright pixels at both ends): wrong-glyph ruled out.
Residuals are font-glyph AA/coverage, not positioning: row5 '/' 4 px short at top, row7/8
H +1..3 (tops -3) with bottoms matching, row1/2 tops -1 within AA. Byte-
identical capture is blocked on AA H-definition/threshold (rounding ruled
out: b370ee/b37108 magic-divide truncation, b43f6a zero-skip only,
tests/font_draw.c every pair matches; live '/' 12/54/11 rules out
wrong-glyph; bottoms already match). Dotted row-4–7
marks: no draw call in `renderBackground` nor in row background
(`SVGListBoxRow::renderBackground 0x010bec08`: slice masks + row images
only), and not visible at uniform row bottoms in the 2026-11-19 capture
(`dots/` gap-scan/crops in filter-textbox-2026-12-04); the prior "recorded"
claim needs re-verification before any new background search. No on-TV
comparison or scanout is claimed. On-TV acceptance beyond filter
(tuner/audio/CEC/scanout) needs owner reauthorization; TV operation stays
off limits.

Update 2026-12-05: the "residuals are AA/coverage, not positioning"
[(FILTER-LABEL-ORIGIN-2026-12-05)](FILTER-LABEL-ORIGIN-2026-12-05.md)
supersedes that sentence for rows 1,2,5,7,8: slash-only offset 16,
disabled-row labels in font16, label origin+bearing, and value origin-Y
were placement defects (rows MAE8 5.29590→0.717971). AA coverage remains
only for the focused row and the "Geen" value x-offset.
