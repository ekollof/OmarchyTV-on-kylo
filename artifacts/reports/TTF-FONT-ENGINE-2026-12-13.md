# TTF/OpenType font engine (EF41 synthesis) — 2026-12-13

Status: current (implemented, host-tested, qemu-verified; on-TV
pending takeover reopening)
Last verified: 2026-12-13
Evidence class: host (unit tests) + qemu-arm-static (ARM module
frame captures). No TV contact.

## Design

`common/ttf_font.{c,h}` rasterizes a TTF/OTF at an exact pixel size
into the vendor EF41 bitmap-font record (`oa_bitmap_font`), so every
existing consumer (`oa_font_text_draw`, both skins) works unchanged
— no skin API change. Rasterization uses the vendored single-header
**stb_truetype v1.28** (`common/third_party/stb_truetype.h`, public
domain, sha256 `428cfe93…`): chosen over dlopening the vendor's
libfreetype.so because FreeType's public structs are a large,
version-sensitive ABI to reproduce header-less, while stb is
deterministic on host and ARM alike. (Vendor FreeType remains an
option later if hinting is ever required; stb has no hinting.)

- Glyph set mirrors `tools/re/make_mono_pack.py`: ASCII 32–126
  always (absent codepoints become blank space-advance glyphs),
  plus Latin-1 0xA0–0xFF and the EXTRA_CPS punctuation present in
  cmap, keys sorted packed-UTF8 BE32.
- Geometry: stb bitmap box is baseline-relative (y down, negative
  above baseline); EF41 metrics are ascender-relative — converted
  via the font ascender. Coverage is 8-bit grayscale (real
  anti-aliasing: measured 67 distinct mid levels on 'A' at 27px),
  composited by the existing draw path (`alpha*coverage/255`),
  identical in model to the vendor `drawGreyScaleGlyph`.
- EF41 metrics are int8: pixel sizes whose extents overflow fail
  with ERANGE (validated range 4–200).
- stb_truetype does no bounds checking on its input (its header
  warns), so load pre-validates the SFNT table directory
  (tag, table count, every offset/length in range, required tables
  head/maxp/hhea/hmtx/cmap/glyf/loca present) before calling it.
  Garbage/short inputs are a clean EINVAL. Fonts are still trusted
  local files.

## Skin wiring

`ui_omarchy` fonts_load: when config `ui.omarchy.ttf` (path) is
set, body/title/small rasterize at `ui.omarchy.ttf_px` (default 34;
title = px*50/34, small = px*24/34 — the vendor 24/34/50 heights)
and take precedence over bitmap packs; any load failure logs a
warning and falls back to the packs. Default (unset): unchanged
bitmap-pack behavior. Text-scale changes re-rasterize at the scaled
size is a follow-up (today non-100% scales blit-scale the raster,
like the packs).

## Verification

- `make check-ttf-font` rc=0: EF41 synthesis opens through the stock
  loader, mono advances uniform, Latin-1 extra (é) resolves,
  unmapped codepoint ENOENT, AA mid-levels > 16 distinct, draw path
  non-blank, size scaling, bold face, ERANGE/EINVAL/ENOENT errors.
- ARM bundle rebuilt; under qemu-arm-static the module logs
  `fonts: TTF … at 34px` and home/settings render from the TTF with
  crisp AA text (evidence: `artifacts/analysis/qemu-omarchy-2026-12-13/ttf-*.png`).
- Full host suite: see commit.

## On-TV (2026-12-13, acc19–acc21, owner-authorized)

- acc19 (first TTF+boot on panel): supervisor fallback + reboot.
  Cause (boot, not TTF): the net live-probe re-ran the failing BWL
  HAL transact every tick, blocking the loop; 360 scanline blits per
  frame at 33 ms compounded it.
- Fixes: probe cached once at boot_start; scanlines pre-rendered
  into a bg buffer blitted once per frame; adaptive tick (frame
  >40 ms → 100 ms interval, logged); hard 20 s boot cap; lazy boot
  start on first paint so no home frame precedes the boot (engine
  enter-before-paint already held in dispatch, but the skin's own
  rebind paint bypassed it).
- acc21: TTF loads on panel (`fonts: TTF … at 34px`), boot plays
  (first frame 501 ms one-time bg pre-render, then slowed tick),
  control stays responsive, supervisor stable (no fallback), home
  renders with crisp AA CaskaydiaMono text, live weather/clock and
  launcher apps. Stock restored + reboot-verified after
  (2196/1765), staging removed. Evidence:
  `analysis/qemu-omarchy-2026-12-13/ttf-tv-*.png`.
- Note: on-TV present path is CPU canvas → fb1 copy (no GL in
  mod_display; EGL wiring remains a separate follow-up).
