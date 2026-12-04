# Filter '/' glyph vs stock tops — 2026-12-04

Question: is the row5 top residual (+4 stock above ours, bottoms matching)
a wrong '/' glyph or a coverage-threshold effect?

Firmware font source: `telefunken18_font_byte_data` pack, font ID 7
(same pack/ID the painter loads; widths match stock per FILTER-TEXT).

Live font7 '/' (U+002F) from the shipped pack (`slash-font7.txt`,
`slash-coverage.txt` via `oa_font_pack_read`/`oa_bitmap_font_lookup`):
- index 15, bearings left=-1 top=12, right=13 bottom=54, advance=11,
  stride 14, H = 54-12 = 42, W = 14.
- Every one of the 42 rows carries 3-4 non-zero coverage pixels; top rows
  gy12-15 peak at 128/255/255/255, bottom rows gy52-53 at 255/232.
  So the glyph data itself spans 42 rows with bright (255) pixels at both
  ends — not a truncated record. Wrong-glyph is ruled out: lookup uses the
  packed UTF-8 key 0x2f and returns index 15 with the expected advance 11.

Stock vs ours for "UHD/HD/SD" (row5, offset -17, bottoms match at 627):
- stock white>450 top 588, H40; ours white>450 top 592 (derived 587, measured
  587-592 across runs), H36-41 depending on threshold/AA.
- Same bottom, taller stock top by ~4 with identical 4px-wide tip counts:
  the tips exist in both renders, but ours fall below the white threshold
  (dimmer low-coverage AA) while stock's clear it (brighter).
- Composite integer math already matches the vendor formula for every
  alpha/coverage pair (`check-font-draw`); the remaining gap is the
  coverage→white mapping at low coverage (vendor brighter) and/or the H
  definition (any-ink alpha>0 vs main-ink vs white>450), not positioning
  (bottoms match) and not a wrong glyph (metrics above).

No painter change: positioning is derived-correct; byte-identical needs the
coverage-to-white parity above. Do not re-fit row tops to compensate.
