# Channel scrollbar track: dark #811924 background under the white grip — 2026-11-30

Status: current (offline firmware/pixel recovery and host regression)
Last verified: 2026-11-30
Evidence class: firmware (renderBackground 0x10c3658 + records 61/62) + stock
fb1 pixel analysis + host recorder. TV access off limits at owner request; no
TV contact or on-TV comparison.

## Correction

The 2026-11-17 analysis claimed "no visible track" for the channel
scrollbar. Re-examined stock pixels show a solid `#811924` column at exactly
x768..771, from y195/196 (behind the grip) down to a crisp bottom edge at
y1018 (panel `#BE1E2D` resumes at 1020). This is
`SVGSelectionBox`-style background painting applied to scrollbars:
`SVGScrollBar::renderBackground` resizes the background surface to the whole
window rect, and the record 61/62 caps carry the dark red `#811924` inner
rectangle. The white grip is the renderBar moving bar drawn on top. The old
sentence is corrected at its source.

## Implementation

`ui_vendor` now mirrors the two-step sequence inside the existing
`total > visible && bar_size > 0` gate (an empty bar clears both surfaces per
the shipped body, so no track paints without a bar): fill the scroll window
with new `track_rgb` `#811924` (129,25,36), then the white grip at `y+pos`
with the unchanged bar size. At the time the window was believed to be
x768..770 / 3 px and y195..1011 (816 px, 133 px bar); the 2026-12-04 audit
corrected it to x768..771 / 4 px and y195..1019 (825 px, 135 px bar) using
the 75 px `listboxFA` row slot. See
[CHANNEL-SCROLLBAR-WINDOW-2026-12-04](CHANNEL-SCROLLBAR-WINDOW-2026-12-04.md).

## Regression and results

Recorder comparison (not scanout), before → after:

| region | before MAE8 | after MAE8 |
|---|---:|---:|
| scrollbar | 8.31893 | 3.93726 (changed px 3728 → 1688) |
| panel | 2.31351 | 2.25307 (column lies inside panel) |
| focus row / row 2 / tabs / arrows / filter | unchanged |

`check-channel-layout` pins the new `track_rgb`; `check-ui-channels-stock`
pins the track fill and the grip fill. Full host suite: `rc=0`, zero errors.
ARM `mod_ui_vendor.so` builds with the pinned strict flags; SHA256
`13ef6c0ced63953bca3b29921553a600c4a4575d441c2fc7b96334471cf748dd`
(supersedes `b29fc543`; the new module has no on-TV evidence yet).

## Limits and pause point

The stock track runs to y1018 while the instruction-verified
`createScrollBars` window ended at y1011 at the time. **2026-12-04:** the
field audit resolved it: the listbox `rowPos`/`mRowL` slot is 75 px, not the
66 px visible row background, so the window is y195..1019 (825 px) and the
4 px column is x768..771. The host scrollbar MAE8 is now 0.470281. See
[CHANNEL-SCROLLBAR-WINDOW-2026-12-04](CHANNEL-SCROLLBAR-WINDOW-2026-12-04.md).
Grip edge antialiasing, cap art and min-bar clamping also remain. The on-TV
comparison is deferred; no cold boot, CEC, RF tuner, audible amplifier, full
PVR/settings or transactional reload acceptance is claimed.

Evidence: `artifacts/analysis/channel-scrollbar-track-2026-11-30/`.
