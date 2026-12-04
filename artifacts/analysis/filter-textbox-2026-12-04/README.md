# Filter text-box / slice-container recovery — 2026-12-04

Firmware source of truth: `artifacts/workbench/rootfs/vendor/com.nvt.idtv/aurora.elf`
MD5 `64c252340d3af6c5d66072611b7bad7a` (ghidra_proj, Aurora, read-only).
BinSVG `telefunken18_svg.txt/.bin` via `svg-rects` (offline, no TV).
Owner constraints: no TV operation; this is firmware + host evidence only.

## Slice-container chain (recovered)

- Dialog record 636 carries only `background (0,0,1920,1080)`,
  `main_rectangle (60,117,666,467)` and `filterSortTypeList (60,117,666,467)`.
  It has no row slices (`svg-rects.txt`).
- `SettingItemsListBox` ctor binds SettingListBoxFA/UFA skins 475-479.
  Records 475/477 give `mTopL h16`, `mRowL h70 w0`, `mRowM 75x70`,
  `mRowR w1 h70`, `mBotL h10`, `rowPos (244,178,319,248)`.
  `calculateHeight 0x010bb7ec` stores top→+0x1fc, row→+0x1f4,
  bottom→+0x200 (`calculateHeight-010bb7ec.txt`; IDs 2/14, 5/17, 11/23).
  `renderBackground 0x010bd304` places rows uniformly at step*index+yoff
  (`mla` at 0x010bd7b6, pitch 70).
- Each row uses rowItems460: `text1 (11,-16,393,34)` and
  `labelLong (11,-16,500,34)` for the label, `selectionbox (412,-9,805,51)`
  for the type-2 value box (`svg-rects.txt`).
  `SettingItemsListBoxRow::renderItems 0x00d54400` case 2 looks up
  `"selectionbox"` (0x00d54e30 → 0x0178d5b8 → 0x014df0fe) in the row
  container and creates the box with the initialiseFields skins (FA/UFA
  504/505 etc). The 619 `alexaSettingListSelectionBoxFA` fallback applies
  only when the row container holds an `"alexa"` rect (absent in rowItems460),
  so filter rows use the custom path (`row-renderItems-00d54400.txt`).

## Selectionbox text-box / mask (recovered)

`SVGSelectionBox::renderBackground 0x010b3798`
(`renderBackground-010b3798.txt`, objdump `aurora.dis`):

- MaskPositioningTransform `background` (ID 47) on container +0xfc, then
  literal `"addition"` → +0x33c.
- Left: mask `mRowL` (ID 17) + image `gRowL` (ID 5), then `getRectangle
  "iconL"` (ID 50) creates the 18x26 left cap at +0x11c.
- Right: mask `mRowR` (ID 22) + image `gRowR` (ID 10), then `"iconR"`
  (ID 51) creates the right cap at +0x200.
- Middle: HorizontalMaskScaleTransform mask `mRowM` (ID 18) + image `gRowM`
  (ID 6), then `"textPos"` (ID 42) → +0x310 value rect and `"alignment"`
  (ID 53) state. Font markers 65..70 select +0xd8
  (fontRegular/Bold/Light/Italic/BoldItalic/LightItalic).
- Record 504: `mRowM (282,107,372,173) h66`, `textPos (286,94,367,162) h68`
  (top −13, bottom −11 vs the middle), `alignment` = middle,
  `iconL/iconR` 18x26. Variants: 505/507 top 96, 506 bottom 160 (2 px).
  IDs decoded by double-deref DAT→0178dfXX/0178e0XX→string
  (`getWidgetStandardName-00eee798.txt`).

`common/filter_text_box.c` + `check-filter-text-box` pin all of the above:
475/477 slices, 636/460 containers, 504 boxes, all 17 name IDs and the
static grid `228 + row*70 - 13`.

## Negative result (still open)

The static grid is uniform, so it cannot produce the stock +8 deviations on
rows 5–8 by itself; the 2 px skin variants do not cover them either.
A whole-row 482 shift is rejected with host pixels: ctor `00d518f0` maps UFI
to row skin 482 (`setRowSVGName(2,0x1e2)`), whose middle is +12x/+10y and 6
taller than 481 (`row-skins-479-482.txt`), but disabled rows 7/8 show labels
−1 (candidate 1 above stock) versus values +6/+5 (candidate 6/5 below stock;
`per-row-deltas.txt`). No single whole-row dy fits both, and +10 goes the
wrong way for the values, so content positioning is independent of the row
background skin. The remaining per-row label/value-specific transform, the
+0x1f4/+0x1fc live producers on this dialog and the dotted row-4–7 marks (no
draw call in `renderBackground`) stay unrecovered. The painter keeps its
MAE8-verified fitted offsets; no pixels changed.

Evidence: `host-check.txt` (check-filter-text-box ok), full host `make check`
rc=0, filter panel/focus/rows MAE8 5.70809/4.03399/7.11001 full 6.44285,
ARM `mod_ui_vendor.so` 6001d76d773a931e52ad7e5dd3ed3d16ce08351974da547d1fd675a4a6c68a39,
qemu scrollbar pass. Report: FILTER-ROWS-2026-12-04.
