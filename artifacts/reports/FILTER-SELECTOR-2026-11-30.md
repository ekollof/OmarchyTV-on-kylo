# Channel-filter selector arrows: firmware path and offline implementation — 2026-11-30

Status: current (offline firmware/resource recovery and host regression)
Last verified: 2026-11-30
Evidence class: firmware/Ghidra + BinSVG/image-pack + stock capture + host recorder.
TV access: off limits at owner request; no TV contact or on-TV comparison.

## Correction

The earlier `0x92/0x93 = selector arrow` interpretation was wrong. Those values
belong to the type-5/6 launcher-button image path. The filter uses
`SettingType=2`, whose `SVGSelectionBox` creates the real arrow images with IDs
12/13: `select_left.png` and `select_right.png`, both 18×24. The reverted
font-glyph approximation is not used.

## Firmware chain

Aurora MD5 `64c252340d3af6c5d66072611b7bad7a`. Read-only Ghidra decompiles and
ARM instructions are saved under `artifacts/analysis/filter-selector-2026-11-30/`.

1. `ChannelListFilterSortDialog::initialiseFields` @`0x00e8f1a4` constructs the
   filter items with `SettingType=2`.
2. `SettingItemsListBox::drawRow` @`0x00d50f60` takes the type-2 path: copy the
   value vector, append each ID/text and select the current ID. Type 3 alone
   adds the separate row-level selection image.
3. `SettingItemsListBoxRow::setType` @`0x00d51e00` shows `row+0x1014`, the
   `SVGSelectionBox`.
4. `SettingItemsListBoxRow::renderItems` case 2 @`0x00d54c76` creates that box
   from `rowItems460`'s `selectionbox` rectangle. Constructor defaults
   `0x2e9c..0x2ea8 = 506/504/507/505` select the UFA/FA/UFI/FI
   `settingListSelectionBox` resources.
5. `SVGSelectionBox::renderBackground` @`0x010b3798` reads transformed `iconL`
   and `iconR` rectangles and creates its two `SVGImage` children with the IDs
   stored at `+0x114/+0x118`.
6. `SVGSelectionBox::updateArrows` @`0x010b4020` hides both images unless the
   box is visible, focused, enabled, wrapping and has more than one item.

The image-pack index lines 14/15 are `select_left.png` CRC32 `0xc7ca0fc6` and
`select_right.png` CRC32 `0x0cd169cc`, each 18×24. Their pack positions resolve
to IDs 12/13, matching the render path.

## Geometry

`rowItems460` authors `mRowM` width 813 and `selectionbox`
`(412,-9,805,51)`. The live row client is 615 px (the painted focus fill is 614
px), so `HorizontalMaskScaleTransform` produces selector window x=463 and
width=297. `settingListSelectionBoxFA504` has 18 px image caps, placing the
right image at `463+297-18=742`.

The stock filter capture independently template-matches the actual PNGs at:

| image | origin | size |
|---|---|---|
| left | `(463,249)` | 18×24 |
| right | `(742,249)` | 18×24 |

The value ink is centred at `(608,258)`. The one-pixel differences between the
raw 614 px fill/client edge and the final Y origin are retained as measured
runtime geometry, not fitted font shapes.

## Implementation

`common/channel_filter.c` now carries the selector rectangles and value centre.
`ui_vendor`:

- loads `select_left`/`select_right` and validates 18×24;
- centres every type-2 value between the caps instead of right-aligning it;
- blits both real images only for the focused multi-value row;
- suppresses them for the one-value Satellite row and the Reset action row;
- logs missing/wrong-sized assets rather than substituting glyphs.

The offline capture check converts the tracked vendor-derived PNGs to OAI1 and
uses them in the real ui_vendor recorder path.

## Regression and results

`check-channel-filter` asserts the transformed rectangles and centre.
`check-ui-channels-stock` asserts both 18×24 blits at `(463,249)/(742,249)`,
their 75 px movement on Down, and suppression on the one-value row.

`check-ui-channels-stock-capture` now compares the two arrow crops against the
independent stock capture:

```text
left_arrow:  MAE8=0.314815 max=5
right_arrow: MAE8=0.242284 max=4
ok filter selector capture
```

The broader host-recorder filter comparison also improves:

| region | before MAE8 | after MAE8 |
|---|---:|---:|
| full | 7.38139 | 7.33451 |
| panel | 9.01603 | 8.85815 |
| focus bar | 10.47710 | 9.63076 |
| rows | 11.32640 | 11.12510 |

Full host suite: `rc=0`, zero errors. ARM `mod_ui_vendor.so` builds with the
pinned strict flags; SHA256
`07fb4f7f4330c81f00c46c8ff6c7eeaf5a01f1845e9437f3eba78d048bb91d82`.

## Limits and pause point

This closes the offline selector-art/render-path item. It is not an on-TV
scanout comparison: the TV is off limits and that comparison is deferred until
reauthorized. Greyed/disabled row ink and other whole-popup differences remain.
No cold boot, CEC, RF tuner, audible amplifier, full PVR/settings or
transactional reload acceptance is claimed.

Evidence: `artifacts/analysis/filter-selector-2026-11-30/`.
