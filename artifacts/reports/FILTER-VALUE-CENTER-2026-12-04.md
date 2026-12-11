# Filter value centring: string origin with round-half-up — 2026-12-04

Status: current (firmware font records + stock-pixel comparison + host recorder)
Last verified: 2026-12-04
Evidence class: firmware (shipped font7/16 advances) + stock filter capture
+ host recorder. No TV operation; on-TV comparison deferred.
Supersedes: the value-position residuals in
[FILTER-ROWS-2026-12-04](FILTER-ROWS-2026-12-04.md) (rows 6.52103/6.35627).

## Finding

Old code centred the CROPPED value ink with floor division
(`centre + 1 - advance/2`). Stock pixels prove the vendor centres the
STRING ORIGIN with round-half-up (`origin = centre - ceil(advance/2)`)
and draws the full string, so ink starts at origin plus the left bearing:

| string | advance | bearing | old ink left | stock ink left | new |
|---|---:|---:|---:|---:|---:|
| Alles | 82 | 0 | 568 | 568 | 568 |
| Alleen TV | 162 | 0 | 528 | 528 | 528 |
| Numeriek | 171 | 4 | 524 | 527 | 527 |
| Geen | 90 | 1 | 564 | 566 | 565 |

Even-advance zero-bearing strings are unaffected, which is why only rows
4/6/7 moved. "Numeriek" is now pixel-identical to stock on every
scanline. "Geen" kept a 1 px residual then attributed to AA
coverage/bearing; resolved 2026-12-05 as physical-width centring
(FILTER-PHYSICAL-CENTER-2026-12-05).

## Implementation

`channel_text_crop` gains nullable `left`/`top` outputs (crop offset from
the (32,32) draw origin). The filter value path blits the crop at
`centre + 1 - ceil(advance/2) + left` instead of via `channel_text_at`.
Labels (left-aligned, matching) and all other callers are untouched.

## Regression and results

`check-ui-channels-stock` pins the "Alles" blit (568,451,81,32) and the
"Numeriek" blit (527,521,167,32) under the real-font fixture only.

Host capture (not scanout): filter full **6.27546 → 6.03997**, panel
**5.11674 → 4.28483**, focus_bar 4.03399 unchanged, rows
**6.35627 → 5.29590**. Channel list, scrollbar, arrows unchanged. Full
host suite `rc=0`, zero errors. ARM `mod_ui_vendor.so` SHA256
`abdd9fee343ef9f69590ed337d64577c020dd0530d5d4ab26f52a4c973dcf5c4`
(no on-TV evidence yet).

## Limits

Same-origin question open for labels (currently matching) and the
GotoServiceDialog `cx - advance/2` centring. 1 px AA/bearing, '/' height
and UFI grey thresholds remain. No cold boot, CEC, RF tuner, audible
amplifier, full PVR/settings or transactional reload acceptance.

Evidence: `artifacts/analysis/filter-value-center-2026-12-04/`.
