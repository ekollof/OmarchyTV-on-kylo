# Omarchy takeover bundle staged on the TV — 2026-12-12

Status: current (staged, then executed 2026-12-12 on owner "Start it":
native Omarchy UI ran on the panel, keys/menu/arrange exercised, stock
restored and reboot-verified; staging removed)
Last verified: 2026-12-12
Evidence class: on-TV (staged files, on-TV manifest verify, on-TV
`--check`, temporary takeover with fb1 captures, controlled restore).

## Authorization and scope

Owner: "Prepare the takeover. Don't do it yet. You can stage things on
the TV set" (and: use the SCP wrapper). Only `192.168.178.87` was
contacted (eth0 MAC verified `70:54:b4:fe:70:c6` on the set). Staging =
file copy under `/buffer` + hash verification + metadata-only
`--check`. `takeover-full.sh start` was **not** run; no keys were sent,
nothing was drawn, no device was opened by our code.

## Bundle

Built fresh at HEAD `b5c31a27` (long-press slice) with the documented
ABI-3 command (`TARGET=tv BUILD=build-tv-v3`, cross gcc from
`artifacts/workbench`), profile `tools/boot/openaurora-omarchy.conf`
(parity hardware base, `ui.skin = omarchy`, vendor fallback):

- Host: `openaurora/build-tv-v3/omarchy-replacement/`, 35 modules,
  67-entry `manifest.sha256` verified; `check-staged-bundle` rc=0
  (ARM EABI5 core+modules, risky gates off).
- Core `openaurora` `7dda60360eb1421c…`,
  `mod_ui_omarchy.so` `c692ae268c6ef610…`,
  `mod_ui_engine.so` `02ae338b77ae68a5…`,
  `mod_ui_vendor.so` `fa23929d966c278d…`,
  `mod_settings.so` `bf5297573dc1a978…` (after the fix below),
  `oa-supervise` `941b349ccae271bd…`, `oa-client` `f3d20a61a8a73e5f…`.
- Tarball `oa-omarchy-replacement-20261212.tar` (8,325,120 bytes)
  SHA256 `276da5ff9b397f97d57d7df35221c3d3f8fd886fbcf69f6b9e4c8e7023412627`.

## Staging defect found by the on-TV check (fixed)

The first staged copy failed on-TV `--check` (rc=1):
`mod_settings.so` had undefined `cosf/acosf/sin/sqrtf` and
`oa_satellite_lnb_config_apply_defaults`. Root causes, both in the
`mod_settings` Makefile rule:

- `common/satellite_lnb_config.c` was missing from the module sources
  (unit-test binaries link it directly, masking the gap; lazy binding
  hid it on host until called).
- The module was not linked with `$(LIBM)`: host glibc merged libm
  (so host `--check` noise grew around this), TV glibc 2.23 needs it.

Fix: both lists gain `common/satellite_lnb_config.c` (+ header dep),
link line gains `$(LIBM)`. Same defect class as the 2026-11-29
missing-source catches. Note: this also explains the long-standing
host `--check` FAILED line recorded as "pre-existing/conf-independent"
in earlier slices — host preflight now **PASSED** (rc=0).
The defective staged copy was removed from the TV and replaced.

Gotcha hit during the fix: make does not rebuild on rule edits, so the
ARM `mod_settings.so` silently stayed stale until its `.so` was
deleted; verifier must check the artifact, not the exit code.

## On-TV staging verification

Staged at `/buffer/oa-omarchy-20261212/omarchy-replacement/` (15.9 MB
with tarball) via `tools/tvscp.sh`, each step in a separate connection:

1. Tarball SHA256 on-TV == host (`276da5ff…`, size equal).
2. Extracted; `sha256sum -c manifest.sha256` rc=0, all 67 entries OK;
   `mod_settings.so`/`openaurora` hashes match host.
3. `./openaurora --check --modules ./modules` rc=0, 36 OK lines,
   "Runtime preflight PASSED"; same with `--config ./openaurora.conf`.

Stock state before/after (read-only): TV already awake, Aurora PIDs
`1928 1763` unchanged, fb1 `1920,2160`, `/conf/oa_safe` +
`/conf/coredumpnoreset` present, `/conf/oa_fail` absent, no
openaurora/supervise processes. Uptime ~11d23h, load ~15.

## Execution (2026-12-12, owner: "Start it")

Preflight re-verified in a separate connection: manifest rc=0 (all 67
OK), Aurora 1928/1763, fb1 1920×2160 pan 0,0, `oa_safe` +
`coredumpnoreset` present, `oa_fail` and `/tmp/oa-no-safe` absent.
USB recovery media found mounted at `/media/sdc1` (not sdb1 as in
November) with the recorded 584-byte `kylo_usb_update.scr`.

`takeover-full.sh start`: all modules started (`ui_omarchy` started,
`ui_vendor` loaded as fallback candidate), display 1920×1080 32bpp
2 frames, panel 100, audio enabled, tuner/CEC state responsive.
`skin` reported "active omarchy state ready fallback 0 error 0".
Captures (fb1 frame 0; frame 1 blank — double-buffer idle), preserved
under `artifacts/analysis/omarchy-takeover-2026-12-12/`:

- `home_0.png` (`167c69a8…`): native Omarchy home on the panel —
  workspace bar/clock, terminal + system/audio/inputs panes (source
  HDMI 2, volume `--`), dock TV/Netflix/Prime Video/YouTube/
  Canal Digitaal/TV Vlaanderen. First on-panel evidence for this
  profile; not pixel-parity against upstream 2.24.0.
- `menu_0.png` (`a7cd205e…`): 2 s held OK on Netflix opened the tile
  menu (Move/Hide/Cancel) — log `tile menu: Netflix`.
- `arrange_0.png` (`332a75c2…`): Move + Right swapped Netflix after
  Prime Video with the arrange banner; Back cancelled
  (`arrange cancel: Netflix`, saved order back to 0).

Key lessons: `oa-client` sends each argv token as its own command
line (quote `"emit-key 53 release"` as one argument). Short OK
launched on release (`action kind=0 index=0 name=Netflix`).

Restore: `bye`, optical control restore ok, OPU volume `0 0 0`,
stock Aurora 18873. Known leftovers recurred: fb1 left at 1280×1440
and `/conf/oa_fail` present; flag removed, `reboot -f` issued.
After reboot: Aurora 2348/1772, fb1 **1920×2160** pan 0,0, `oa_safe` +
`coredumpnoreset` present, `oa_fail` absent, no OA processes, full
stock stack up (appmgr 1635 → aurora 1772, 239 threads, browser
workers). All OSD framebuffers (fb0/fb1/fb2) read blank post-boot —
stock is on the hardware video plane (HDMI 2 input, no OSD drawn),
which is not evidence of a dead stock UI. The settings snapshot
values file was empty (no numeric reply captured); no
volume/source/CEC settings were changed during the run (navigation
keys only), and the DB copy remains at
`/buffer/oa-settings-before/settingsDB.db`. Bundle staging was
removed after verification; audio/settings snapshots retained.

Still unverified: audible output (volume read `--`/unknown), tuner
lock (no RF; state 0), CEC bus traffic (profile gates off,
`cec-state` supported 0/open 0), PVR, WiFi/BT daemons, cold-start
persistence/boot hook, and pixel parity vs pinned upstream.

## Second staging + volume diagnosis (2026-12-13)

Volume `--` diagnosis (offline, docs-first; no code change): the
`audio` service contract (`services.h`) defines `get_volume` as
"last accepted request; -1 unknown, not a hardware readback", and
`mod_audio` initializes its cache to -1, updated only by an accepted
`set_volume` or a reload restore blob. Seeding from settingsDB
`m_volume` was rejected: the stored value is `0` with unresolved
sentinel/profile-layer semantics (EARPHONE-EVENT17-2026-12-11:
"m_volume=0 sentinel unresolved", "No code change"). Amp reg3
(0..255) and ALSA speaker-gain readbacks are different scales/
caches and cannot be mapped to UI percent without inventing an
inverse curve. So `--` before the first volume key is
contract-correct; audibility evidence must come from an actual
volume key during an authorized run (overlay percent + owner
listening), not from a seeded cache.

Fresh bundle at HEAD `f820f14f` (Settings rows included:
`mod_ui_omarchy` `7d270e30…`, `mod_settings` `bf529757…`, core
`7dda6036…`) staged at `/buffer/oa-omarchy-20261213/` (tarball
`oa-omarchy-replacement-f820-20261212.tar` SHA256
`8e8b6aade323d812…`, 8,325,120 bytes): uploaded via `tvscp.sh`,
hash-verified in a separate connection, manifest rc=0 (67 entries),
on-TV `--check --config` PASSED (36 modules). Stock untouched
(Aurora 2348/1772, `oa_fail` absent). Takeover **not** started.

Authorized-window deltas vs the first run: (1) Settings rows —
digit 4, Down×4 to Hidden apps (hide via long-press menu first),
OK shows the list; Down to Reset order, OK clears `order`;
screenshot + `omarchy-state` checks. (2) Volume — one Vol+ key
(`emit-key 16`): expect overlay percent to appear and a log
`volume -> N`; owner confirms audibility change. Note the native
fallback when cache is unknown starts from 50±2 (existing
behavior), so the first-step delta is not evidence of the stock
level. Restore/reboot/verify as in the first run.

### Second execution (2026-12-13, owner: "start it")

Preflight: manifest rc=0, Aurora 2348/1772, fb1 1920×2160 pan 0,1080,
flags clean, USB recovery at `/media/sdb1` this time. Start: skin
active omarchy ready. Sequence with log/state evidence at each step:

- Move+save Netflix right (`arrange save`), then long-press Hide
  (`app hidden: Netflix`, state `order 19 hidden 1`).
- Settings capture (`artifacts/analysis/omarchy-takeover2-20261213/
  settings.png` `9d8446dd…`): Theme/CEC on/Source switching/About/
  **Hidden apps 1**/**Reset order** all render on-panel.
- Hidden row OK opened the show list (`hidden.png` `ef42789c…`,
  Netflix focused); OK showed it (`app shown: Netflix`); Back in
  Settings, Reset order OK (`app order reset`, state
  `order 0 hidden 0`). Settings rows verified on-TV.
- Volume: one Vol+ (`emit-key 16`). `audio-state` queried in the
  same batch still read -1 (key dispatch is async; the query raced
  it), then log `volume -> 52` (HAL accepted: cache updates only on
  rc=0) and a follow-up `audio-state` read **volume 52**. The
  overlay (1.5 s) expired before the fb1 capture could confirm it
  visually. This proves the decoder-volume HAL path accepts and
  caches; it does **not** prove audible change (no programme audio
  was playing on HDMI 2, and the 52 came from the unknown-cache
  50+2 fallback, not the stock level). Owner listening confirmation
  still outstanding.

Restore: `bye`; optical restore failed (`Operation not permitted`,
the known sticky state — reboot clears it as before); OPU volume
restored `0 0 0`; stock Aurora 7343. Leftovers again: fb1 1280×1440
and `/conf/oa_fail`; flag removed, `reboot -f`. Post-reboot stock
verified: appmgr 1581, Aurora 1785/2208, fb1 1920×2160 pan 0,1080,
`oa_safe` + `coredumpnoreset` present, `oa_fail` absent, no OA
processes. Staging `/buffer/oa-omarchy-20261213` removed.

## Third staging (2026-12-13, for the recorded volume/text-scale run)

Bundle rebuilt at HEAD `90e068e5` (text scale state v3 + 2600 ms
overlay; core `f75c3d32…`, `mod_ui_omarchy` `623a13cd…`,
`mod_settings` `bf529757…`), tarball
`oa-omarchy-replacement-90e0-20261213.tar` SHA256
`2c9a9e94e7037952…` (8,325,120 bytes), staged at
`/buffer/oa-omarchy-run3-20261213/` via `tvscp.sh`: hash verified in
a separate connection, manifest rc=0 (67 entries), on-TV
`--check --config` PASSED (36 modules). Stock untouched (Aurora
2208/1785, `oa_fail` absent; the set was asleep and `tvssh.sh` woke
it via WoL per its standing behavior). Takeover **not** started —
blocked on the owner signaling readiness with programme audio
playing.

Planned run deltas: `tools/tvrec.py` recording across (a) one Vol+
key — 2600 ms overlay on video + HAL log + owner audibility
confirmation; (b) Text size cycling (OK/Left through all four
scales) on camera + `omarchy-state` textscale checks. Then
restore, remove `oa_fail`, `reboot -f`, verify stock, remove
staging — as in the previous runs.

### Acceptance preparation (2026-12-13, offline)

For the next authorized window (audibility confirmation with
programme audio, then gate-by-gate acceptance):

- `tools/boot/openaurora-acceptance.conf`: omarchy base +
  `network,bluetooth` autoloaded + `cec.enable = 1` with **all CEC
  sub-gates 0** (identity/power/active-source/standby/rcp/inactive).
  In takeover mode the exclusive KER_CEC lock survives the stock
  stop (CEC-RAW-ACQUIRE-2026-11-11), so acquire is expected to fail
  cleanly (`open 0`); real CEC acceptance needs the first-opener
  boot window (CEC-FIRST-OPENER-2026-11-12: LA8 NACK / LA4 ACK, no
  reply captured) — a separate gated authorization, not this run.
- `network`/`bluetooth` added to `FULL_REPLACEMENT_MODULES`
  (37 modules; they were absent from every bundle). ARM builds
  verified clean (no undefined-symbol class defects; vendor libs
  present on the set read-only: `/vendor/lib/libbsa.so`,
  `/vendor/lib/nlib/libnpc.so`). Host `--check` with the acceptance
  conf PASSED. Acceptance bundle assembled host-side
  (`build-tv-v3/acceptance-replacement`, 69-entry manifest rc=0,
  checker reports `cec on-acceptance`); **not staged** yet.
- `check-staged-bundle.sh`: default module count 35 → 37; the CEC
  gate assertion now accepts exactly `cec.enable = 0` (parity) or
  `= 1` (acceptance, printed), all other risky gates stay strict.
  Previous parity bundle re-verifies rc=0 under the new checker.
- Tuner/RF remains blocked on the absence of an antenna signal;
  PVR acceptance needs a recording-media window; cold-start
  persistence remains behind the boot-hook gate. None of these are
  claimed by the acceptance bundle.

Staged same day at `/buffer/oa-acceptance-20261213/` (tarball
`oa-acceptance-11a0-20261213.tar` SHA256 `625d6cf254794c63…`,
8,499,200 bytes): uploaded via `tvscp.sh`, hash-verified in a
separate connection, extracted, 69-entry manifest rc=0, on-TV
`--check --config` PASSED (38 OK incl. `mod_network`/
`mod_bluetooth` relocations). Stock untouched (Aurora 2189/1778,
`oa_fail` absent; set was asleep, `tvssh.sh` WoL per standing
behavior). Run **not** started — blocked on the owner signaling
programme audio + start. Planned queries in-window:
`network-state`/`bluetooth-state` equivalents (module status +
control probes), `cec-state` (acquire outcome; clean failure
expected), one Vol+ under `tvrec.py`, Text size cycle on camera,
then restore/reboot-verify and remove staging.

### Acceptance execution (2026-12-13, owner: audio playing, "start it")

Preflight rc=0 (manifest, Aurora 2189/1778, fb1 1920×2160 pan 0,0,
flags clean, recovery script at `/media/sdb1`). `tvrec.py` ran
across the whole window (~1 fps, 70 frames preserved; manually
encoded after stopping it at restore — evidence in
`artifacts/analysis/omarchy-acceptance-20261213/`):

- Start: network/bluetooth/cec all `started`
  (services `network:v6`, `bluetooth:v2`, `cec.owner:v1` +
  `cec.audio:v1`); skin active omarchy ready.
- Network log: `state 0, 1 device(s), wifi 1 (config-driven, no HAL)`;
  bluetooth log: `audio 0 remote 0, paired 0/0, discovered 0 config;
  libbsa HAL lazy`. No HAL operation was invoked (no scan/connect),
  so daemon acceptance remains open — module start + service
  publication only.
- CEC: `cec-state` = owner 1, audio 1, **supported 1**, local 1,
  enabled 1, **open 0, error 2**, rx/tx 0; log `cec acquire failed
  (2)` (ENOENT for the `/tmp/ntkcec` node in takeover mode),
  exactly the predicted clean failure. No CEC traffic occurred.
- Vol+: overlay frame `volume-overlay-home.png` (`9049b717…`) —
  Home showing source TV (programme broadcast), terminal/audio
  panes at 52%, bar VOL 52, "Volume 52%" overlay; log
  `volume -> 52` (HAL-accepted). The owner did not separately
  attest soundbar audibility in-thread; per the owner's own note
  the TV-side level is not the soundbar level. Recorded as
  HAL-accept + programme-audio-present, not subjective audibility.
- Text size: full cycle 115% → 130% → 90% → 100% logged and
  state-verified on camera (`rec.mp4` `f68c5c2c…` at encode time;
  re-encoded 70-frame `rec.mp4` `8eb8b051…`).

Restore: `bye`; optical restore failed (`Operation not permitted`,
known sticky state); OPU `0 0 0`; stock Aurora 5453; fb1 1280×1440 +
`/conf/oa_fail` leftovers cleared via rm + `reboot -f`.
Post-reboot verified: appmgr 1587, Aurora 1808/2329, fb1 1920×2160
pan 0,0, flags clean, no OA processes. Staging
`/buffer/oa-acceptance-20261213` removed.

## Third execution (2026-12-13, owner: "Audio is playing. Start it")

Owner note before the run: audio goes through the soundbar, TV
volume itself will not do much — accepted; the Vol+ press was for
the overlay recording, and audibility evidence is "programme audio
keeps playing through the soundbar under the replacement", not a
level change.

Two recorder passes (`tvrec.py`, ~1 fps effective): pass 1 was cut
at 28 frames by a 30 s tool timeout (my setting), pass 2 then
re-captured the Vol+ and a full text-scale cycle. Evidence in
`artifacts/analysis/omarchy-run3-20261213/`:

- `volume-overlay.png` (`28292706…`): Vol+ frame with the
  "Volume 54%" overlay and bar VOL 54 (overlay present 3 sampled
  frames ≈ the 2600 ms window). Log `volume -> 54`, `audio-state`
  volume 54 (HAL-accepted set from the 52 cache).
- `rec1-textsize-large.png` (`33f3f1f2…`): Settings at Large 115%
  with visibly scaled text; log/state cycled
  115% → 130% → 90% → 100% (twice: pass 1 and pass 2), ending
  Normal 1000.
- `rec2.mp4` (`8eb8b051…`, 75 frames @ ~1 fps, manually encoded
  from PNGs after the recorder process ended without its index):
  full pass-2 sequence including the stock transition at restore.

Audibility honestly: programme audio was playing per the owner
throughout; the owner did not report any interruption, but no
explicit "still audible" confirmation was recorded in-thread, and
per the owner's own note the TV-volume change is not expected to
alter soundbar level. HAL accept + overlay are proven; subjective
audibility remains owner-attested only by absence of complaint.

Restore: `bye`, optical restore **ok** this time, OPU `0 0 0`,
stock Aurora 7453; usual fb1 1280×1440 + `/conf/oa_fail` leftovers
cleared via rm + `reboot -f`. Post-reboot verified: Aurora
2189/1778, fb1 1920×2160, `oa_safe` + `coredumpnoreset` present,
`oa_fail` absent, no OA processes. Staging
`/buffer/oa-omarchy-run3-20261213` removed.

## Runbook for the authorized window (executed above)

From `/buffer/oa-omarchy-20261212/omarchy-replacement/` on the TV:

1. Re-verify: `sha256sum -c manifest.sha256` (separate connection),
   baseline PIDs/fb1/flags, USB recovery media still present.
2. `./takeover-full.sh start` (checks manifest + `--check`, snapshots
   audio/settings, disables watchdog for the window, stops stock,
   starts under `oa-supervise` with `--safe /tmp/oa-no-safe`).
3. `list`, `display-info`, status queries; `emit-key` navigation;
   `tvshot` captures (fb1 pan selects the frame).
4. `./takeover-full.sh restore`; remove `/conf/oa_fail` if created;
   `reboot -f` if fb1 geometry is left wrong; verify stock PIDs,
   fb1 1920×2160, helpers gone; remove staging and confirm.

Still unverified until that window: cold-start persistence, fb1
scanout acceptance of this profile, tuner/CEC/audio audibility,
PVR, WiFi/BT daemon acceptance, and pixel parity of the menu/banner
paints added today.

## Monospace font pack (2026-12-13, owner font question)

Owner noted the native font is not the monospace font the GitHub
project uses. Verified by measurement: the web reference sets
CaskaydiaMono (`@font-face` in `index.html`; upstream 2.24.0 ships
`CaskaydiaMonoNerdFontMono-Regular.ttf`), while every font in the
vendor telefunken18 pack is proportional (font 10 advances span
0–28 over 27 distinct values; a scan of all 39 pack fonts found no
monospace candidate).

Fix: `openaurora/tools/re/make_mono_pack.py` rasterizes
CaskaydiaMono (20/28/42 px ≈ vendor heights 24/34/50) into the
EF41 pack format the existing loader consumes (ASCII slots +
packed-UTF8 keys for Latin-1/punctuation/arrows, uniform advance,
signed-byte metrics). Generated `openaurora/ui/mono_font.bin`
(203,024 bytes, SHA256 `957d20df…`) + index. `ui_omarchy` gained
`ui.omarchy.font_index`/`font_pack` override keys (shared `ui.*`
keys unchanged, so the vendor fallback keeps its pack); the
acceptance conf selects the mono pack (ids 0/1/2). New
`check-font-mono` loads the pack through the real C loader,
asserts uniform advances, packed-UTF8 lookup (U+00B7) and drawn
coverage; a decoded sample render was eyeballed correct.

Rebuilt acceptance bundle (71-entry manifest incl. mono files,
`mod_ui_omarchy` `ee186490…`) staged at
`/buffer/oa-acceptance2-20261213/` (tar `6ee9bb3d…`): hash +
manifest + on-TV `--check` all PASSED (38 OK).

### Mono run execution (2026-12-13, owner: "start it")

Owner challenged the audio precondition for a font test; the run
proceeded on start authorization alone. Preflight rc=0; `tvrec.py`
recorded across the window (stopped early at restore once key
frames were captured). Results: skin active omarchy ready,
network/bluetooth started, CEC clean-fail (ENOENT/open 0) as
predicted, Vol+ HAL-accepted (52). On-panel mono home capture
(`artifacts/analysis/omarchy-mono-run-20261213/mono-home.png`
`7b0a61c7…`) confirms CaskaydiaMono rendering on the panel.

Defect found in the mono capture: the bar VOL indicator was
dropped entirely — mono advance (16 px/char) overflowed its fixed
90 px slot and `text_at` drops over-wide text. Fixed host-side
after the run: VOL slot widened (x W-215, max 120) and
`text_fit_permille()` steps the scale down (×0.75 steps, floor
600‰) before any drop, used by both `text_at` and `text_center`.
Other tight slots (e.g. long app names in tiles) now shrink
instead of vanishing. Restore: optical failed (known sticky),
OPU ok; fb1/`oa_fail` leftovers cleared via rm + `reboot -f`;
stock verified (Aurora 1945/1772, fb1 1920×2160, flags clean);
staging acceptance2 removed.

## Logo menu + wallpaper functionality (2026-12-13, owner feedback)

Owner notes: the Omarchy icon glyph differs from the reference and
is misaligned, there is no theme wallpaper, and these carry
functionality (not just looks); TV widgets can be built with the
embedded Lua support.

- Glyph: reference logo is hollow nested rects (18px at inset 3,
  8px at inset 8, stroke 2, fg; accent when focused). Native drew
  a full 24px frame + solid 12px inner fill, always accent. Fixed
  to the reference geometry/colors (panel2 highlight when focused).
- Functionality: bar logo OK now opens a generic list modal
  (reference `activateBarItem(0)` → Omarchy Menu). Implemented
  entries are the natively backed subset: Walker → Apps screen,
  Themes → theme picker (pick applies + closes, cf.
  `openThemesModal`), Wallpaper → wallpaper picker, All settings
  → Settings screen, About → About screen. Cinemarchy / Plugins /
  Weather / Screensaver / AI meter have no native subsystem and
  are omitted pending Lua-pane implementations (`oa.pane` +
  `oa.fetch` in `lua/omarchy.lua` are the sanctioned path for
  widget-style content) — recorded deviation, not fake entries.
- Wallpaper: state v4 (`wp_pick` −2 follow-theme / −1 plain /
  ≥0 global asset, `wp_dim` 0/25/50%). Snapshot WebPs are converted
  at bundle-build time (`tools/re/make_wallpapers.py` → OAI1
  960×540 + pre-darkened dim variants, since the engine has no
  alpha fill); `background()` resolves config override → state
  pick → follow-theme asset → procedural gradient.
  `takeover-full.sh start` now copies bundle `ui/*.rgba` into the
  engine asset dir. Settings gains a Wallpaper row opening the
  picker (Follow theme / Plain / per-theme assets / dimming cycle).
- Mono pack regenerated with › (U+203A) and ● (U+25CF) glyphs
  (`0532d86f…`).

Verified host-side: extended `check-ui-omarchy-longpress`
(logo menu → theme apply; wallpaper picker dim cycle 0→25→50→0
and asset pick, via state probe), `check-font-mono` again on the
regenerated pack, `check-ui-skin`, quiesce (3164-byte blob).
Acceptance bundle rebuilt (77-entry manifest,
`mod_ui_omarchy` `f1ebb514…`) and staged at
`/buffer/oa-acceptance3-20261213/` (tar `0f5e0956…`): hash +
manifest + on-TV `--check` PASSED (38 OK).

### Acc6 execution (2026-12-13, owner: "You can use the TV (also takeovers)")

First attempt (acc4 bundle) exposed two defects, both fixed and
re-verified on-TV in the acc6 bundle:

1. **Module table full:** `MAX_MODULES` was 32, but the acceptance
   profile autoloads 37 — `mod_lua`/`mod_ui_navigation` failed to
   load (`module table full`, 34 loaded). Raised to 64; all 34
   autoload entries now load. Host suites never caught this
   because they load ≤10 modules explicitly.
2. **Logo-menu paint heartbeat trip:** opening the Omarchy menu
   froze the loop; supervisor fell back to stock. Stage markers
   localized it to `background()`+home paint on the menu paint:
   per-frame `blit_scaled` of the 960×540 wallpaper cost
   1.6–3.2 s/paint on the TV Mali, pushing a paint past the 5 s
   supervisor heartbeat. Fixes: wallpapers generated at
   1920×1080 and drawn with the unscaled `blit` when sizes match;
   `takeover-full.sh` now passes `--timeout-ms 30000`. Debug
   markers were removed after localization.
   (Owner also directed bypassing the SSH connection manager:
   `tvssh.sh`/`tvshot.py`/`tvrec.py` now pass
   `-o ControlMaster=no -o ControlPath=none` explicitly on top of
   `-F /dev/null`, and diagnostics used a direct-ssh wrapper.)

Acc6 evidence (`artifacts/analysis/omarchy-acc6-20261213/`):
wallpaper home (eyes-wide follow-theme, mono text, hollow logo
glyph), Lua widget detail modal over live `/proc` panes
(system load/memory/uptime from the real `lua/omarchy.lua`),
Plain pick restoring the gradient with Settings reading
"Wallpaper — Plain", plus the first attempt's recording
(`rec-first-try.mp4`). State/log evidence: skin ready, CEC
clean-fail ENOENT (supported 1/open 0), network/bluetooth
started, Vol+ HAL-accepted 52→54 across runs. Restore clean
(optical ok), fb1/`oa_fail` leftovers cleared via rm +
`reboot -f`; stock verified (Aurora 1925/1773, fb1 1920×2160,
flags clean); staging acc6 removed. Audibility: programme audio
was playing per owner at the first acc6 attempt; no explicit
soundbar confirmation was recorded — still open as a subjective
attestation, with HAL accept proven.

## First-opener CEC monitor preparation (2026-12-13, staged not installed)

Prepared the fixed-window raw-RX monitor from
CEC-FIRST-OPENER-2026-11-12's Next step 1, applying its hard-won
rules (no SSH-dependent armed wait — the boot-6 failure; no
blocking trap/wait — the boot-2 hang; one-shot guard; feeder +
independent reaper; unconditional fallthrough to stock):

- `tools/boot/run-cec-monitor2.sh`: acquire → immediate 60 s
  capture (polls `cec-state`, exits early once both `82` and
  `9d`/`36` frames are seen) → SIGKILL cleanup, `sync`. No TX.
- `tools/boot/cec-first2.conf`: `cec.enable=1`, identity replies
  only (all other sub-gates 0), device `/tmp/ntkcec`.
- `tools/boot/cec-first2-hook.sh`: candidate hook = current
  stock hook (`c3943712…`, verified identical to the set's) plus
  one branch: `timeout -t 100 -s KILL sh
  /buffer/oa-cec-first2/run-cec-monitor2.sh --boot` before the
  native/stock exec. **Not installed.**
- Bundle (core + `mod_cec` + `oa-client` + `oa-wdtfeed` + conf +
  script, 6-entry manifest) staged at
  `/buffer/oa-cec-first2-20261213/` (tar `829ea7b0…`): hash +
  manifest + on-TV `--check` PASSED; stock hook hash unchanged
  after staging.

Authorized-window runbook (not executed): verify USB recovery
media present; back up current hook to
`/conf/remotelf/aurora.elf.pre-cec-first2-<date>` (hash
`c3943712…`); install candidate; reboot; owner sleeps the Deck
and resumes it inside the 60 s window after power-on; stock boots
after the branch; collect `/buffer/oa-cec-first2/cec.log`
(look for `cec rx ... op 82` and `op 9d`/`36` lines); restore the
original hook hash; reboot-verify stock; remove staging. If the
set becomes unreachable, the tested USB `/conf` recovery path is
the fallback (boots 2/6 precedent) — do not improvise.

## Glyph correction (2026-12-13, owner feedback + acc11 verification)

Owner: the Omarchy glyph is not the project's, and at bar size ours
looked inverted with the outer rim missing. Root cause: I had copied
the snapshot web port's simplified nested-rect bar SVG and extracted
the upstream icon trimmed to its ink bounding box, then drew only
the ink cells in the foreground color. The upstream mark
(`pulse/omarchy.png`, piermark/omarchytv 556a9d95) is a black
square-spiral on a green field with a 1-cell rim.

Fix: `tools/re/make_logo_glyph.py` extracts the full 15×15 cell
grid (20 px pitch, no trimming) plus the upstream
`omarchy_logo.txt` block wordmark into `logo_glyph.h`. The bar now
renders the tile properly (brand green `#9ECE6A` sampled from the
PNG + black spiral); the screensaver draws the OMARCHY block
wordmark instead of nested rects. Acc11 on-panel side-by-side
(upstream icon scaled to 24px vs ours,
`artifacts/analysis/omarchy-acc11-20261213/glyph-compare.png`)
matches. Stock restored/reboot-verified after the run (Aurora
2163/1770); staging acc11 removed.

Owner tip adopted same day: UI iteration without takeover via
direct framebuffer paints (the stock-UI test pattern in older
reports). New `tools/display/fbtest.c` (ARM build
`build-tv-v3/fbtest`, TV-libm linked via `$(LIBM)`) mmaps fb1,
renders a sheet (glyph tile at 24/96/192px, OMARCHY wordmark,
mono sample lines from the real font libs), flips to frame 0,
holds, then restores the original pan. Verified under stock
Aurora with no takeover: sheet captured via `tvshot.py`
(`artifacts/analysis/fbtest-20261213/sheet.png`), stock pids/fb1
unchanged after. Tool + mono pack staged at `/buffer/fbtest/`
for fast visual iteration of glyph/text changes; full UI
behavior still needs takeover runs.

## Weather widget via Lua (2026-12-13, host-verified + restaged)

`lua/omarchy.lua` now implements the reference weather widget
through the embedded runtime: `oa.fetch` against Open-Meteo
(no key; default Alessandria 44.913/8.615 like the reference
defaults, editable constants at the top of the weather section),
pattern-parsed JSON (Lua sandbox has no JSON library), cached in
flat `oa.state` scalars (the state table rejects tables *and*
floats — temperatures are stored as integer tenths), TTL refresh
3600 s, stale data kept on error, `loading...`/`unavailable`
panes otherwise. The pane publishes as id `weather` with
temp/cond/range lines in the reference formats
(`fmtTemp` rounding, WMO condition words), so it appears both in
the home widget row and in Omarchy menu → Widgets (Lua) → detail.

Verification (no TV contact): `tests/ui_lua.c` gained a weather
section that copies the real script, points its endpoint at a
local fixture server (textual base-URL replacement, since
`oa.state` is reset by `reload_script`), drives paint/fetch/paint
turns, and asserts the published pane:
`temp=12°`, `cond=Alessandria · rain`, `range=min 9° · max 16°`
from a 12.34°/code61/9.1/15.6 fixture; the no-server branch
asserts the `unavailable` pane. `check-ui-lua` rc=0 (incl. the
downstream aurora-bridge section, which previously caught the
float-state defect), longpress/quiesce rc=0, full suite rc=0.

Acceptance bundle rebuilt with the new script and restaged at
`/buffer/oa-acc7-20261213/` (tar `ff81c143…`): hash + manifest +
on-TV `--check` PASSED (38 OK); stock untouched (Aurora
1925/1773). Not started — on-panel weather capture awaits the
owner's start signal (the fetch needs the TV network stack,
which the takeover provides).

### First-opener execution (2026-12-13, owner: "ok let's go")

Two boots with the candidate hook installed (backup verified
`c3943712…` before install; USB recovery pair verified present
`/media/sda1`), owner sleeping/waking the Deck around the early
boot window each time:

- Run 1 and run 2 both: raw acquire succeeded first-opener
  (`open 1 error 0`, identity replies enabled), full fixed 60 s
  capture ran, **rx 0 in both** — no frames logged
  (`artifacts/analysis/cec-first2-20261213/cec.log.run1/run2`).
  Run 2 used the tighter protocol (Deck asleep before reboot,
  woken ~20 s after screen-on per owner report).

So first-opener acquire is re-proven with the current module,
but raw RX capture in the pre-stock window remains empty —
consistent with boots 3–5/6 in 2026-11. Whether the cause is
wake-event timing/Deck behavior (no 82 emitted on resume when
not becoming active source) or the raw RX path needing stock
initialization is unresolved; ACK-level TX was proven in 2026
boots 4–5 but no reply was ever captured. A further attempt
should combine the fixed window with the boot-5 TX sequence
(announce + poll + `0483`) and/or Deck-side CEC verification —
not more passive windows.

Original hook restored and hash-verified after run 2
(`c3943712…`), reboot-verified stock (Aurora 2198/1735, fb1
1920×2160, `oa_boot` absent, `oa_safe` present); stagings
`/buffer/oa-cec-first2*` removed. No hook remains installed.

### Acc12 execution (2026-12-13, owner: "sitting in front of the set, go ahead")

Restaged the acc11 tarball (identical code) at
`/buffer/oa-acc12-20261213/` and ran the full pass under
`tvrec.py` (75 frames, manually encoded at restore stop):
skin ready, network/bluetooth started, CEC clean-fail ENOENT as
predicted, Vol+ HAL-accepted (52). On-panel captures in
`artifacts/analysis/omarchy-acc12-20261213/`:

- `home.png` (`42043748…`): mono home over the eyes-wide
  wallpaper; Lua panes live (system load/memory/uptime, clock,
  weather 6° overcast updated since acc8), VOL 52 in bar.
- `omarchy-menu.png` (`df6d20f2…`): logo-button Omarchy Menu modal
  (Walker/Themes/Wallpaper/Widgets (Lua)/Screensaver/All
  settings/About) over the wallpaper.
- `saver.png` (`d2545169…`): screensaver OMARCHY block wordmark +
  clock, started from the menu and dismissed by key (logs
  `saver on (menu)` / `saver off`).
- `rec.mp4` (`a6c588d7…`): the full window at ~1 fps.

Restore clean (optical ok); fb1/`oa_fail` leftovers cleared via
rm + `reboot -f`; stock verified (Aurora 2184/1754, fb1
1920×2160, flags clean); staging acc12 removed. Audibility: the
owner was present and authorized the run with programme audio
context from earlier runs, but no explicit in-thread soundbar
confirmation was recorded for this pass either — HAL accept +
overlay remain the hard evidence; subjective attestation still
open at that point.

Owner attestation (2026-12-13, in-thread): "I never noticed a drop
in audio, only during reboots, which is expected." Recorded as the
subjective soundbar-audibility confirmation across the takeover
runs: programme audio via the soundbar continued under the
replacement, with interruptions only at the expected reboot
boundaries. HAL-accepted volume sets + this attestation together
close the audibility item at subjective-evidence level (no
microphone/meter measurement exists).

## Screensaver (2026-12-13, host-verified + restaged)

Reference semantics implemented natively: idle timeout
(`saverIdleMin` options 1/2.5/5/10 min/never, default 2.5) starts
the saver only when no modal is open; any key dismisses it and is
swallowed. State v5 adds `saver_idle_idx` (3168-byte blob,
v1–v4 migrated). Drawing is the reference *logo* mode: big hollow
nested-rect logo (65% width fraction per `OmarchySaver`) in theme
accent + clock below, fullscreen over the theme background. The
reference default *aquarium* fractal slideshow is not implemented
(no fractal assets shipped) — recorded subset. Entry points:
Omarchy menu → Screensaver (immediate) and Settings →
Screensaver after (cycles the idle option). Settings rows moved
to 92 px pitch so all 9 rows fit 1080p.

Verification: extended `check-ui-omarchy-longpress` cycles the
idle option (state probe `saver 300`), starts the saver from the
menu and dismisses with a key (log-asserted); quiesce updated for
the 3168-byte blob; full suite rc=0. ARM `mod_ui_omarchy`
`d1bcd134…`, core `8ca9acb1…`. Acceptance bundle rebuilt and
restaged at `/buffer/oa-acc9-20261213/` (tar `a995e235…`):
hash + manifest + on-TV `--check` PASSED (38 OK); stock untouched
(Aurora 2232/1794). Not started — on-panel saver capture awaits
the owner's start signal.

### Acc8 execution (2026-12-13, owner: "ok go")

Preflight caught an environment gap before starting: the TV has
no `curl` (busybox `wget` only, whose TLS stack fails modern
handshakes; plain HTTP works). Fixes landed host-side first:
`lua_skin` fetch now falls back to busybox `wget` when curl is
absent (argv-spawned, `--timeout=10`), and the script default
endpoint is `http://` (public weather data; https remains
available via `wx_base` where curl exists). Host fixture test
still passes through the curl path.

Acc8 bundle (tar `1224833f…`) staged at
`/buffer/oa-acc8-20261213/` (note: `/buffer` had filled to 100%
from superseded stagings — acc7/acceptance3 removed to free
space). Manifest rc=0, `--check` PASSED (38 OK). Run: skin ready,
network/bluetooth started, CEC clean-fail, Vol+ HAL-accepted.
Weather pane fetched live over the TV network via wget fallback:

- `weather-home.png` (`1500791b…`): home row shows the weather
  pane — temp 5°, cond "Alessandria · partly cloudy",
  range min −3° · max 7° (live values at 13:23 CET).
- `weather-detail.png` (`90759b03…`): Widgets (Lua) → weather
  detail modal with the same live lines over the wallpaper.
- `rec.mp4` (`1bc50ac3…`, 70 frames @ ~1 fps, manually encoded
  after stopping the recorder at restore).

Restore clean (optical ok); fb1/`oa_fail` leftovers cleared via
rm + `reboot -f`; stock verified (Aurora 2232/1794, fb1
1920×2160, flags clean); staging acc8 removed. Audibility: the
owner authorized takeover use generally; no explicit soundbar
confirmation was recorded in-thread for this run either — HAL
accept + live programme path remain the evidence, subjective
attestation still open.

### First-opener TX+RX execution (2026-12-13, monitor5, owner present)

Monitor5 added on-panel fbtest cues (SLEEP/WAKE DECK NOW painted
by the monitor script itself; pre-stock plane visibility is
best-effort per the bootsplash lesson, fixed-schedule fallback
retained) and replaced fixed-LA4 queries with a full LA scan
(poll 0–15, query ACKed unicast peers). Result
(`artifacts/analysis/cec-first5-20261213/cec.log.run5`): acquire
ok; broadcast announce ACKed; **every directed poll NACKed**
(512) except LA15 — which is the broadcast address, a false
positive the scan then queried as broadcast `0f83/46/8f` (all
ACKed, still rx 0). No unicast peer ACKed this boot, unlike
2026-11 boot 4/5 LA4. Whether the Deck was asleep through the
scan, its CEC stack does not ACK polls while not active source,
or cue timing missed remains unresolved; RX stayed empty
throughout. Script fixed post-run to exclude LA15 from ACKED.
Owner correction (2026-12-13): the soundbar is connected via
optical only and takes no part in CEC, so it cannot have been
the 2026-11 LA4 ACK peer either. The Deck is on HDMI 2 (the
tested input throughout). Remaining hypotheses for the
consistent directed NACKs: the Deck's USB-C HDMI path does not
pass CEC poll ACKs to a raw first-opener TV, or ACKs require
the stock stack's routing session. Next diagnostic: identify
bus peers via stock shared-owner observation (CEC-LIVE-2026-11-01
method) instead of more first-opener scans.
Owner confirmed the cues WERE visible on-panel, confined to the
upper-left quadrant (pre-stock OSD region is quarter-screen, cf.
BOOTSPLASH-2026-10-30) but clearly legible — so cue timing was
not the failure; the Deck simply did not ACK directed polls or
emit captured frames in either window.

Original hook restored + hash-verified, reboot-verified stock
(Aurora 2206/1813, fb1 1920×2160, `oa_boot` absent); stagings
removed. Next attempt needs the Deck awake and CEC-active
(mirror/content playing) during the scan, not sleep-cued —
or a Deck-side CEC settings check first.

Run 3 (2026-12-13, soundbar-on scan): identical outcome —
broadcast ACK only, all directed polls NACKed, rx 0
(`cec.log.run8`). Owner confirms the soundbar was always in
the loop (watching YouTube throughout, interruptions consented
to), so soundbar power state does not explain the missing
ACKs either: across four first-opener windows the raw scan
has never reproduced the 2026-11 LA4 ACKs. Remaining
hypotheses: the LA4 ACKer responds only within the stock
stack's routing/ARC session (not a raw first-opener poll),
or its CEC address/behavior differs under the stock driver
path. Next diagnostic should observe the bus under stock
(shared-owner queries, CEC-LIVE style) rather than repeat
first-opener scans. Hook restored again after run 3.

Correction + run 2 (2026-12-13): the Deck is on HDMI 2 — the
input used throughout testing (on-panel captures show source
HDMI 2) — so the earlier active-source explanation was wrong
and is withdrawn. Run 2 repeated monitor6 with the Deck woken
at screen-light and kept awake: identical outcome (broadcast
ACK only, all directed polls NACKed, rx 0;
`cec.log.run7`). The Deck-side CEC check (enabled, but set not
to react to TV suspend) plus these results suggest the Deck
simply does not ACK polls/queries from a raw first-opener TV
in this state, or its CEC transceiver stays off until the
stock stack's routing handshake. Hook restored again and
reboot-verified (Aurora 1962/1774); further first-opener
attempts should first identify the 2026-11 LA4 ACK peer
(possibly the soundbar) by elimination, not repeat scans.

Owner confirmation (2026-12-13): the Deck screen came on while
the TV was down during run 2 — i.e. the Deck was awake through
the scan and still ACKed nothing. Sleep/timing explanations are
thereby eliminated for run 2; the Deck's CEC path (USB-C HDMI
adapter) apparently does not ACK directed polls from a raw
first-opener TV. The 2026-11 LA4 ACK peer was most likely the
soundbar. Next identification attempt: soundbar powered during
the scan with directed queries to whichever LA ACKs, aiming
for a captured `84` Report Physical Address reply.

Owner check (2026-12-13): the Deck has CEC enabled but is set
not to react when the TV gets suspended. Combined with the TV
sitting on HDMI 2 (Deck on HDMI 1, not active source) during
both monitor5/6 scans, that explains the universal directed
NACKs: the Deck's CEC transceiver is inactive while it is not
the active source. Corrected next-attempt protocol: switch the
TV to the Deck's HDMI input and confirm mirroring BEFORE the
reboot, keep it awake through the scan (no sleep/wake cues
needed), then restore as usual.

### Monitor6 execution (2026-12-13, Deck awake protocol)

Monitor6 replaced the sleep/wake cues with a single SCAN START
cue (fbtest paint) and kept the Deck awake/mirroring per the
owner's protocol. Result (`cec.log.run6`): acquire ok, broadcast
announce ACKed, **every directed poll LA0–LA14 NACKed (512)**,
LA15 broadcast ACK only (now correctly excluded from ACKED, so
no directed queries were sent), rx 0 throughout. Even with the
Deck awake and mirroring, no unicast peer ACKed a poll this
boot — contrast 2026-11 boots 4–5 where LA4 ACKed. Whether
that peer was the soundbar (power/state dependent), the Deck
CEC stack does not ACK polls while mirroring, or LA allocation
differs per boot is unresolved; Deck-side CEC settings/peer
identification is the next diagnostic, not more passive windows.

Original hook restored + hash-verified after the run, reboot-
verified stock (Aurora 1951/1774, fb1 1920×2160, `oa_boot`
absent); stagings removed.

Stock shared-owner probe (2026-12-13, read-only staging in /tmp,
hash-verified, removed after): controller object found in live
Aurora (pid 1764), TV LA=0 via `/dev/video28`, but the device
cache is completely empty (all slots seen=0, PA=ffff) and
Give-Physical-Address queries to LA1–14 all returned
`driver_accepted=0` (2026-11-01 under the same method: LA8
accepted=1 with a populated Steam Deck cache entry). So under
stock right now no peer is announcing or answering either —
consistent with the first-opener NACKs and independent of
which stack transmits. Whoever ACKed LA4 in 2026-11 boots 4–5
is not responding on the bus today (Deck CEC path/adapter
state differs, or that peer is gone/asleep). No further
first-opener scans until a peer is demonstrably present on
the bus under stock.

Owner correction 2 (2026-12-13): the dock is using its official
cable as well, eliminating the cable hypothesis. Remaining
variables: (1) the TV's HDMI 2 port CEC line, (2) a Deck OS /
firmware CEC behavior change since 2026-11. Isolation: swap
ports (Deck→HDMI 1, host→HDMI 2), switch TV to HDMI 1, re-probe
the stock cache — a PA1000 Steam Deck entry incriminates the
HDMI 2 port; still empty incriminates Deck-side CEC.

Owner fact (2026-12-13): the Deck was recently moved from HDMI 1
to HDMI 2 (the current tested input). In 2026-11 it sat on
HDMI 1 (cache PA1000 = 1.0.0.0) when LA4 ACKed. The move itself
should not affect link-level poll ACKs, but if it involved a
different cable/adapter (dock vs handheld USB-C adapter), CEC
pass-through may have been lost in the change. Next diagnostic:
confirm Desk connection method (official dock vs third-party
adapter) and whether the current adapter passes the CEC line;
stock cache re-dump after an input switch to HDMI 2 under stock
would show whether stock sees the Deck at PA2000 now.

Re-dump result (2026-12-13, owner switched inputs HDMI1↔HDMI2
under stock; HDMI1 is the workstation host, Deck on HDMI 2 with
its screen dark while outputting to TV): cache still
completely empty immediately and again after 35 s — neither
peer announces to stock in the current cabling. Most likely
the Deck's current USB-C→HDMI adapter/cable does not pass the
CEC line (official dock does). Next step is physical: try the
official dock or a CEC-pass adapter, or swap the Deck back to
HDMI 1 with the host cable moved, then re-probe the cache —
stock seeing a PA2000/PA1000 Deck entry is the go/no-go signal
for any further CEC acceptance work.

CEC restored + run 3 (2026-12-13): owner reports CEC works
again (TV wakes with Deck). Read-only cache re-probe confirms:
slot LA4 seen=1, PA=1000, power=0, name "Steam Deck" — the
identical entry to 2026-11-01. Monitor6 re-run with the Deck
awake on HDMI 1: acquire ok, broadcast ACK, **LA4 ACKed its
poll and the directed 83/46/8f queries** (tx 2→6, error 0),
but still **rx 0** — no replies captured
(`cec.log.run9`). So the peer ACK pattern is reproduced
exactly as in 2026-11 boots 4–5: link-level ACKs from LA4,
zero message replies to raw first-opener queries. Whether
replies require the stock routing session or the Deck stack
only answers via its stock-side path remains the open
question; ACK-level peer presence at LA4 is now firmly
established in both eras. Hook restored + hash-verified,
stock reboot-verified (Aurora 2212/1779); stagings removed.

Port-swap result (2026-12-13): owner moved the Deck back to
HDMI 1 (host cable to HDMI 2; a loose network cable briefly
took the TV off-line mid-test, then fixed). Cache re-dump on
HDMI 1: still completely empty. Owner also reports CEC wake
no longer works at all (TV does not turn on when the Deck
wakes). Port fault eliminated — the Deck's CEC transceiver
is currently inactive regardless of port/cable/dock, i.e. a
Deck-side OS/settings change since 2026-11. CEC acceptance
is blocked Deck-side until that changes; no further
first-opener windows are justified until stock cache shows a
peer again.

Owner correction (2026-12-13): the Deck has **always** used the
official dock and is already on HDMI 2 — the adapter hypothesis
is withdrawn. Remaining variables vs the 2026-11 working setup:
(1) the dock→TV HDMI cable (some cables omit the CEC pin; a
cable change during the move would kill CEC while video keeps
working), (2) the HDMI 2 port's CEC line on the TV, (3) a Deck
OS/firmware change to CEC behavior since November. Isolation
order: swap only the HDMI cable first (re-probe cache after
switching to HDMI 2), then swap ports (Deck→HDMI 1, host→HDMI 2)
if the cache stays empty.

Stock shared-query confirmation (2026-12-13, read-only staging):
baseline cache already held LA4/PA1000/power 0/Steam Deck from
the Deck's own announcement. `cec-probe shared-query
/dev/video28 4 {83,46,8f}` each returned `driver_accepted=1`
(stock controller transmitted; cache unchanged after each, as
its fields were already populated by the announcement). So
under stock the Deck at LA4 accepts directed queries at the
driver level; reply payloads remain uncaptured by any method
tried (first-opener raw RX empty, stock cache static).
CEC acceptance evidence ceiling without bus hardware:
acquire + ACK-level presence + stock-accepted queries.

## WiFi/BT HAL diagnostic runs (2026-12-13, acc14–acc16)

Three takeover attempts invoking the new scan commands:

- acc14/15: `network-scan` rc=-5 (EIO), `bluetooth-scan` rc=-19
  (ENODEV) both modes. Explicit `bluetooth.libbsa` path made no
  difference in acc15.
- acc16 (stage-distinguishing codes added): network
  `BrcmInit failed (-74)` = daemon replied nonzero status
  (transact/routing fine, privserver alive pid 1702 since boot);
  bluetooth `open failed (-5)` = libbsa loads (explicit path)
  but `BSA_OpsEnable` rejects the enable params (bsa_server
  daemon pid 3025 runs independently under both stacks).
  Core stayed alive throughout; restore clean each time
  (optical ok on final restore), reboot-verified stock
  (2293/1769), stagings removed.
- `/buffer` filled to 100% mid-acc16-staging (superseded acc15
  staging + parity-ui wallpaper copies); cleared and restaged —
  watch staging hygiene, wallpapers at 1920px are ~8 MB each.

Next step is firmware recovery, not more blind retries: the
stock init sequences before `BrcmInit` (NICMGRNPCSERVER side)
and before `BSA_OpsEnable` (ice_bluetooth_start_ops params/
prerequisites) in aurora/libnpc/libbsa, via Ghidra per the
firmware-first rule. Until those sequences are replicated,
WiFi scan and BT discovery remain unaccepted under takeover
(modules start and publish services only).

## WiFi/BT HAL invocation surface (2026-12-13, host-verified + restaged)

`network`/`bluetooth` modules publish services but had no control
surface to invoke HAL operations (scan/discovery) — only module
status was observable. Added `network-scan` and
`bluetooth-scan [0|1]` control commands (`core/control.c`):
bounded 10 s polls of `scan_count`/`discovered_count`, results
printed (AP SSIDs from record byte 121 with RSSI, discovered
names), discovery stopped afterwards, clean ENODEV replies when
no HAL is present. Host smoke (no HAL): both commands return
`rc=-19` lines, invalid mode EINVAL, core exits cleanly.

Acceptance bundle rebuilt (core `3df008d1…`) and restaged at
`/buffer/oa-acc13-20261213/` (tar `12377c96…`): hash + manifest +
on-TV `--check` PASSED (38 OK); stock untouched. Not started —
the HAL pass itself (scan/discovery against the real libnpc/
libbsa daemons) needs the owner's start signal for a takeover
window, since `scan_start` brings the WiFi HAL up under our
process.

## Firmware recovery: stock BWL/BSA init sequences (2026-12-13, acc17)

Ghidra dumps in `artifacts/analysis/wifi-bt-init-2026-12-13/`
(Aurora MD5 `64c252340d3af6c5d66072611b7bad7a`):

- `ICE_WiFi_BRCM_Init` @0x7b604c → `PLAT_PRIVCTRL_BWL_Init(ctx+0x20)`
  → `_getClient` (per-thread NPC client table keyed by tid,
  thread name via prctl) → `NPCClientInterface("COM.NVT.PRIVSERVER",0)`
  — identical to ours — → `PrivctrlBwlInit`: transact cmd 0x15,
  CString "BrcmInit", reply CString+status+handle. Wire format
  matches our `oa_network_bwl_init` exactly. Callers:
  `ice_WiFiHotplugAdd` (memset ctx + Init only, no pre-steps) and
  the WPS path. **No missing pre-sequence exists.**
- `ice_bluetooth_start_ops` @0x7cfe34: param base r7+4; bytes
  +0/+1=0, +2=0x7f, name "Object Push Server Service" at +3,
  **callback at +0x9c** (`str [r7+0xa0]` @0x7cfebc). Ours wrote
  +0x98 → BSA_OpsEnable rejection. Fixed.
- `ICE_BluetoothOpen` @0x7c81ac calls
  `ice_BluetoothConnectToDeamon` @0x7c7ad0 first:
  `BSA_MgtOpenInit`, path "/tmp/" at +0, byte +99=0, callback
  (`bluetooth_server_callback`) at +100, `BSA_MgtOpen` ×5 retries.
  We never opened the mgmt channel. Added exactly this sequence.
  On ops success stock creates `/tmp/bluetooth_images/` (added).
- `ICE_BluetoothStartDiscovery` layout (word0 mode, word1 cb,
  word2 0x14) matches ours; stock ignores DiscStart's return.

acc17 on-TV: **Bluetooth open now succeeds** (MgtOpen + OpsEnable
accepted; failure moved to `BSA_DiscStart` rc=-EIO, both modes) —
first BT HAL acceptance beyond module start. Network unchanged:
BrcmInit still status-rejected (-EBADMSG) and the BwlUp probe
also fails (-EIO). Consistent with persistent privserver session
state from stock Aurora's boot-time init (daemon survives
takeover; second Init from a new client rejected, handle owned
by stock's session). If so, WiFi Init is only provable at the
cold-start gate where our stack is first. BT DiscStart -EIO
(next diagnostic: log raw BSA status; possibly orphaned daemon
discovery state) also remains open. Stock restored/reboot-
verified after acc17 (1960/1773), staging removed.

## BT DiscStart status 200 root-caused; owner pauses takeovers (acc18)

acc18 (raw-status logging): `bluetooth-scan` rc=-200 in both
modes. libbsa disassembly (`libbsa-discstart.txt`): status 200 is
bsa_server's reply word, not a client-local failure (client codes
are 104/105/108/109/114...). bsa_server `bsa_sv_disc_hdlr`
(`bsa-server-disc-hdlr.txt`, MD5s libbsa `08194c4a…`, bsa_server
`a7a33942…`): DISC_START (msg 200) checks BT-enabled (else 208),
disc-active (else 900), param byte28≤2 and byte29∈[-70,20], then
mode word0: `r2=(mode>48)|(mode==0)` — nonzero → status_stop +
**200**. Valid durations are **1..48**. Our word0 values 0 (audio)
and 0x8c (remote) are both invalid — the 0/0x8c mapping was
misapplied from getPairedDevices. Stock COD/AI discovery
(`ICE_BluetoothStartDiscovery_AI` @0x7c8584) uses word0=0x14 (20),
byte12=1; the plain-path UI value is vtable-dispatched and
unrecovered. Module now maps both UI modes to the stock constant
20 in `bt_start_discovery` (host tests updated/pass). NOT yet
re-verified on-TV: **owner ruled the TV off-limits for takeovers**
(2026-12-13) — the HAL pass pauses here with stock clean
(2211/1769 after acc18 restore+reboot, staging removed). Resume
point when takeovers reopen: acc19 = current tree, expect
DiscStart accepted and discovery callbacks flowing.

## acc24/25: BT mode-20 verified rc=0; intro appsink probes exhausted

Takeovers reopened in owner-authorized windows. acc24 staging
(`/buffer/oa-acc24`, manifest-verified, preflight GO) with current
modules (`mod_ui_omarchy` watchdog build `1ce09fe2…`,
`mod_bluetooth` `45a0ebf9…` = commit `40e3a5f6`):

- `bluetooth-scan 0` and `bluetooth-scan 1` both return
  `bluetooth scan mode=N rc=0 count=0` — BSA_DiscStart duration 20
  is accepted by bsa_server (acc18 status 200 gone). Count 0: no
  advertising devices in range during the windows; discovery
  *results*/callbacks remain unproven (needs a known advertiser
  in range).
- Intro appsink-helper probes (standalone ARM helper in
  `artifacts/analysis/intro-helper/`, iterated without UI
  restarts): pull mode deadlocks after the preroll frame;
  `pull_preroll` works but each GstBuffer payload is a 32-byte
  dmabuf descriptor (ring reuse visible); callback mode yields
  ~6 descriptor frames then wedges. Pixels are not reachable via
  the public GStreamer API on this vendor OMX. Details in
  WP-INTRO-VIDEO.

Stock restored + reboot-verified after the window (Aurora
2177/1775, `/conf/oa_safe` present, `/conf/oa_boot` absent);
acc24 staging left manifest-clean with the temporary
`ui.omarchy.intro=off` override removed; probe binary and frame
dump removed from `/buffer`.

## acc26: intro descriptor-plane blit attempt (false colors)

Short takeover windows for standalone introprobe iteration
(appsink callback mode + descriptor deref + direct fb1 blit; no
skin changes). Planes located via the 32-byte metadata buffer's
word0 descriptor pointer, but the MFC plane layout is tiled, not
raster: on-panel result was moving false-color artifacts
(owner-confirmed), offline dumps inconclusive between cache and
layout causes. Details in WP-INTRO-VIDEO (descriptor recovery
section). Stock restored + reboot-verified after (Aurora
1956/1775, `oa_safe` present); staging manifest-clean, probe and
plane dumps removed from `/buffer`.
