# Omarchy boot/start animation in the native shell — 2026-12-13

Status: current (implemented, host-tested, qemu-verified; on-TV
acceptance pending takeover reopening)
Last verified: 2026-12-13
Evidence class: host (unit tests mirroring upstream boot.test.js) +
qemu-arm-static (real ARM core/ui_engine/ui_omarchy frame captures).
No TV contact: takeovers are off-limits by owner ruling.

## What upstream does (pinned source)

OmarchyTV 2.24.0 (`556a9d95…`) ships a boot screen
(`webos/app/boot.js`, loaded before `app.js`): CRT power-on (520 ms:
bright line grows, then opens vertically with a flash), BIOS POST
with OTV badge (real version/model/RAM/display; memtest counts up in
64 MB steps; "Detecting ads … none" joke line), a 140 ms flicker
clear, systemd-style start jobs (`[ OK ]` / `[ WARN ]`, spinner frames
every 60 ms, network/PC lines hold on live probes up to 2.5 s), an
auto-login prompt typing `omarchy-tv`, the OMARCHY TV block wordmark
drawn row by row (accent/accent2 split at the space), an info line
`theme X · vY`, 900 ms hold, 400 ms fade. Total ~7 s; any key skips
(keys consumed). Mode setting `bootScreen`: "boot" (at start),
"wake" (also after ≥60 s hidden), "off" (default "boot"). Colours
come from the active theme. Upstream also has synthesised boot
sound cues and an optional QR block (shareQr=boot).

## Native implementation (modular split)

- `common/boot_screen.c` (+ header): pure script logic ported from
  boot.js — build/clock (live-probe hold), visibleAt, spinner,
  memtest counting, typed chars, flicker windows, CRT progress,
  blockRows/splitColumn, shouldPlay. Skin-agnostic and host-tested
  (`tests/boot_screen.c`, `make check-boot-screen`, asserts mirror
  upstream `boot.test.js`).
- `modules/ui_omarchy/ui_omarchy.c`: paints via existing engine
  primitives (fill, alpha blit_scaled, canvas text). Boot timer
  (33 ms), key-skip into the ease-out fade (home drawn underneath,
  boot overlaid with alpha), scanlines every 3rd row, CRT flash via
  colour mixes. Net probe reads the real network service
  (`is_up`); PC probe answers the upstream no-PC text immediately.
  BIOS data: model "TELEFUNKEN D65U546A", RAM from /proc/meminfo,
  display from engine info, theme name, module version.
- Settings: new "Boot screen" row (at start / start and wake / off),
  persisted in saved state v6 (`boot_mode`, v1–v5 migrated). Row
  spacing is now computed so all 10 rows fit at 1080p.
- Deviations: no boot sound cues, no QR block,
  plain truncation instead of ellipsis at 64 cols,
  host string "omarchy" (matches our About pane) instead of
  upstream "omarchytv", version shown is our module version.
  Embedder override `ui.omarchy.boot` (boot|wake|off) beats the
  saved setting (used by tests to skip the animation); the internal
  skin-switch key (240) is never swallowed by the boot screen; if
  the boot timer cannot be allocated the boot finishes immediately
  instead of stranding the UI on frame 0. Wordmark/badge glow
  (upstream 0.45em box-shadow) is drawn as two expanded translucent
  halo passes in the painter; a true GPU blur pass in scene_gles
  remains a follow-up. Logo rows bypass the 64-col fit (66 chars,
  else the V clips) and block cells are row-pitch tall (contiguous).

## Verification

- `make check-boot-screen` rc=0 (timings, memtest steps, live
  hold+timeout WARN, flicker, wordmark width 66, modes).
- qemu drive (tools/qemu-omarchy-drive.py harness): full boot
  captured — CRT band, BIOS with OTV badge + memtest, systemd lines
  with spinner and network WARN (no network module offline), typed
  prompt, block wordmark split accent/accent2, info line, fade to
  home. Key-skip and Settings "Boot screen" row verified by scripted
  keys. Evidence: `artifacts/analysis/qemu-omarchy-2026-12-13/`
  (boot-bios/boot-systemd/boot-wordmark/settings-boot-row PNGs).
- On-TV playback (real display backend alpha/scanline cost) remains
  unverified until takeovers reopen.

## Addendum 2026-12-17: boot sequence follows persisted theme

Verified on-TV across two cold boots (tv_reboot + serial
vidcap captures): BIOS boot screen renders in the persisted
theme (tokyo-night: "Loaded theme tokyo-night", accent/
green/dim colours from THEMES[] via theme_of(c) — already
the case in code), intro plays the theme's wallpaper clip
(`intro: playing ./ui/wp1intro.h264`), home chrome fades
in over it and the wp1 still lands after EOS. This only
works since the m_omarchy_theme settings column exists
(added by mod_settings; before that the DB read failed
silently and every cold boot fell back to the
last-horizon config default — see LOCALISATION report).
Remaining unthemed interval: the stock vendor boot logo
(mtd_logo via nvt_bootlogo.sh) shown before sysinit hands
over to the hook; replacing that image per theme (NAND
xbootdat write on theme change) is possible but not
currently done — seconds of vendor branding at power-on.
