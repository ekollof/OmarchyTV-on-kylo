# Channel scrollbar window: 75 px listbox row slot and 4 px track — 2026-12-04

Status: current (offline firmware/pixel recovery, host recorder and qemu
framebuffer; no TV operation)
Last verified: 2026-12-04
Evidence class: firmware (listboxFA record 28, `calculateHeight` 0x010bb7ec,
`renderBackground` 0x010bd304, `createScrollBars` 0x010bbd38) + stock p0/04
pixels + host recorder + qemu ARM framebuffer.
Supersedes: the open track-bottom item in
[CHANNEL-SCROLLBAR-TRACK-2026-11-30](CHANNEL-SCROLLBAR-TRACK-2026-11-30.md);
corrects the 816 px/3 px window in
[CHANNEL-LIST-GEOMETRY-2026-11-17](CHANNEL-LIST-GEOMETRY-2026-11-17.md).

## Correction

The 2026-11-30 report left the stock track bottom (y1018) unexplained against
the recovered window bottom y1011. The missing term was the listbox row
**slot**, not the visible row background.

- `listboxFA.svg` (BinSVG record 28) has `rowPos` and `mRowL` at
  `(244,178,325,253)` and `(235,178,235,253)`: both are **75 px** high. The
  visible row background (`listboxrowFA.svg`, record 32) is 66 px high; that
  value was wrongly used as the scrollbar's final `rowHeight` term.
- `SVGListBoxBase::calculateHeight` `0x010bb7ec` stores `mRowL.height` (75) in
  `+0x1f4` and `mTopL.height` (16) in `+0x1fc`.
  `SVGListBoxBase::renderBackground` `0x010bd304` stores the painted
  `rowPos.height` (75) in `+0x1f8`.
- `SVGListBoxBase::createScrollBars` `0x010bbd38` builds the child rect from
  `+0x214` (x), `+0x1fc` (top), `+0x21c` (right) and
  `bottom = visible*step + top - (step - rowHeight)`. With `visible=11`,
  `step=rowHeight=75`, the relative bottom is `16 + 11*75 = 841`; the
  `channelListBox` parent at y179 gives absolute `y1=1020`, i.e. pixels
  y195..1019 (825 px).
- The stock capture pins the column to x768..771 inclusive (4 px); x767 and
  x772 are panel. The exclusive right edge is 772. The old model used a 3 px
  window and left x771 unpainted.
- The grip is `825*11/67 = 135` (integer), matching the stock white-threshold
  134 px grip plus its 1 px antialiased edge.

## Implementation

`common/channel_layout.c` now builds the scroll window from the 11-row slot:
`{768, 195, 772, 1020}` using `row_pitch` (75) for both the step and the final
row term. The 66 px `row_height` remains the visible row background only.
`tests/channel_layout.c` and `tests/ui_channels_stock.c` assert the new
track/grip; `tools/channel-stock-check.sh` re-runs the stock capture.

A new qemu framebuffer check (`tools/qemu-channel-scrollbar-check.sh`,
`make check-qemu-channel-scrollbar`) runs the real ARM `ui_vendor` over
`sim_display`, ingests a 67-row runtime list, repaints with a Down key and
asserts the track spans x768..771, y195..1019 and the grip is 135 px. It does
not use the TV or fbdev.

## Cross-check

`tools/re/rea.sh objdump` (REA 6.9.0, ARM cross-binutils) returned the same
`createScrollBars` loads/formula at `0x010bbd38` as the canonical
`artifacts/workbench/aurora.dis`: `+0x1f0` visible, `+0x1f4` step, `+0x1f8`
row height, `+0x1fc` top. REA's fresh Ghidra import of `aurora.elf` timed out
at its 900 s startup deadline, so the canonical Ghidra project and the
instruction dump remain the authority.

## Results

Host recorder (not scanout), scrollbar region MAE8:

| step | scrollbar | panel |
|---|---:|---:|
| before any track fill | 8.31893 | 2.31351 |
| 816 px window, 3 px track (2026-11-30) | 3.93726 | 2.25307 |
| 825 px window, 3 px track (height audit) | 3.79277 | 2.25107 |
| **825 px window, 4 px track (this change)** | **0.470281** | **2.20524** |

The whole-channel capture MAE8 is 0.89588. The arrow/focus/row metrics are
unchanged (0.314815/0.242284, 1.5095, 2.58131). The qemu framebuffer check prints
`ok channel scrollbar framebuffer: track 768..771 y195..1019, grip 135px`.

ARM `mod_ui_vendor.so` SHA256
`2c58502c18ed29e8a7e9cb3dac7d224ce47a86a0181e869a6e2c4328d1b71cfc`
(previous `13ef6c0c…`).

## Limits

On-TV comparison is deferred; the TV is not to be operated. The 1 px
antialiased bottom edge at y1019, bar edge antialias, exact cap art and the
scrollbar skin's edge pixels remain. This is recorder/qemu evidence, not
scanout.
