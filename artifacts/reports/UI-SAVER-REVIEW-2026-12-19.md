# Procedural screensaver review

Status: current
Last verified: 2026-12-19
Evidence class: host / qemu / on-TV (loader, runtime and framebuffer captures)
Supersedes: no firmware contract; narrows the initial saver acceptance in MEMORY

The seven-theme `ui.saver` provider cycles four parts per theme, including
cube/globe meshes with a point-sprite fallback. This is native Omarchy UI work,
not evidence of stock Aurora UI parity. Earlier on-panel observations in MEMORY
predate this review and do not accept these changed artifacts.

Source extension: [UI-SAVER-OBJECTS](UI-SAVER-OBJECTS-2026-12-19.md) replaces the
cube/sphere-only generator with seven morphing objects. This report's installed
hashes/captures remain the last verified TV version; they do not accept the new
object extension, which is currently offline only.

## Corrections

- `saver_plate` previously ignored the entry/exit fade. The plate is now blended
  against the cleared theme background with the same visibility as the effects;
  zero visibility submits no plate or effects.
- Display v4 copied meshes into a separate list and drew all of them after the
  wordmark/clock quads. Each submission now records a bounded vertex range at its
  position in the quad stream. Later overlays stay on top, and multiple meshes
  can be interleaved with quads. Range validation precedes drawing. GLES failures
  propagate instead of being silently cleared.
- CPU compositing and builds without the EGL worker reject mesh submission, so
  the saver selects its existing sprite fallback. Successful display lookups
  are released even when a replacement provider has no triangle callback;
  the skin also releases an incomplete saver provider with no paint callback.
- Saver time is elapsed time since activation, rather than system uptime. Entry
  therefore starts with the first effect. Repeated wake presses do not hard-stop
  an exit fade already in progress. Existing fade durations remain 700/550 ms.
- `saver` is included in normal builds and the UI-stage/module inventory, not
  solely the full replacement bundle.
- The wallpaper picker previously had twelve slots for ten wallpapers plus
  Follow theme, Plain and dimming (thirteen entries). Its dimming row was
  silently dropped. The list storage now derives its size from `WP_COUNT + 3`;
  the regression reaches dimming by wrapping up from the first row and reaches
  asset zero by wrapping down, independently of the wallpaper count.
- Display fixtures now require service v4, model the documented EINVAL from
  FBIOBLANK, and assert opaque black across both suspended framebuffer pages.
  The first failing display test was the stale version assertion; the subsequent
  failures exposed missing FBIOBLANK modeling and the obsolete restored-pixel
  expectation. Production suspend behavior was not changed by this correction.
- The socket quiesce fixture expected the v7 state size (3176), but the existing
  `ui_omarchy.h` v8 adds `int32_t theme_idx` (3180). The fixture now checks v8.
  The long-press fixture sent an extra OK after each warm reload, assuming boot
  replay. `enter()` already suppresses boot for a restored state: that OK
  activated the TV tile and derailed the next reordered-app assertion. Those
  extra inputs were removed; the launch/order/persistence assertions remain.
  Settings navigation also accounts for the existing Troubleshooting row
  before Hidden apps. The same test now loads the real saver DSO for its menu
  start and dismissal checks.

## Verification

Commands run from the repository root, with host artifacts isolated in `/tmp`:

```sh
make -C openaurora CC=cc BUILD=/tmp/tvhack-saver-review check-saver check-display check-ui-skin
make -C openaurora CC=cc BUILD=/tmp/tvhack-saver-review scene-gles-mesa
make -C openaurora CC=cc BUILD=/tmp/tvhack-saver-review check-stage-profiles check-hw-stage-profiles
make -C openaurora CC=cc BUILD=/tmp/tvhack-saver-sanitize \
  CFLAGS='-std=c11 -O1 -g -Wall -Wextra -Werror -pedantic -fsanitize=address,undefined -fno-omit-frame-pointer' \
  LDFLAGS=-fsanitize=address,undefined check-saver
```

Host saver, display, UI-skin and Mesa checks pass. The saver DSO test exercises
all seven themes at hold and morph times in all four stages, deterministic
geometry across two dlopen lifetimes, actual mesh vertex lists, missing plates,
no-blitter fallback, missing/rejecting triangle callbacks, zero/half visibility,
invalid time/visibility, repeated quiesce and suspend/resume. The real host
module loader additionally reloads/unloads the saver while the Omarchy skin is
active and verifies that repeated wake keys preserve the exit timer.

Mesa readback checks two mesh submissions interleaved with opaque overlays,
attribute restoration for the following quads, negative/misaligned/oversized
vertex ranges and missing vertex storage. Existing transition/orientation and
crossfade freeze tests pass. Sanitizer execution initially failed because the
sandbox prevents LeakSanitizer process inspection; the same executable passed
outside the sandbox with ASan, UBSan and leak detection enabled.

The three changed DSOs and the saver test also build with the documented ARM
glibc compiler under `openaurora/build-tv-v3/saver-review`. The actual ARM saver
DSO passes the same test under `qemu-arm-static -L artifacts/workbench/rootfs/root`.
`check_module_symbols.py` passes for the three DSOs (no core in this directory).
The saver requires only GLIBC_2.4 symbols from libc/libm.

ARM artifact SHA256 identities (paths relative to that isolated build):

| Artifact | SHA256 |
|---|---|
| `modules/mod_saver.so` | `2dcfd6098b8e0d310cf798947c7da8b9e8c6dabafc9d82ac05aae673591cce65` |
| `modules/mod_display.so` | `30b52fd45d5950468dcdef3560face24d2db2c8184877da1ef75fe4c34499f01` |
| `modules/mod_ui_omarchy.so` | `5bbdfc0a9d96b6c76df4124d307254ba0a3e3ae706c00a084ee8c9f64d2e9daf` |
| `tests/saver` | `5eff09d8495e901769ba63217fccc1db4c72f525857d6ac76dd40bb8d51c335a` |

The socket tests require permission to create local Unix sockets. Their build
path must retain the repository nesting assumed by the long-press asset lookup;
`openaurora/build-saver-review` was a temporary symlink to the host build above.
Run with `make -C openaurora CC=cc BUILD=build-saver-review
check-ui-omarchy-quiesce check-ui-omarchy-longpress`. Both checks pass, including
menu saver start/dismiss and wallpaper dimming. These checks do not contact the TV.

## Limits and hardware state

The full repository suite was not run. No firmware behavior or new hardware API
was inferred. Effect morph weights retain their existing twelve-step
quantization; GPU allocation/shader failure can still switch the display to its
existing CPU replay path. These checks do not establish panel cadence, visual
quality, cold display ownership or firmware parity.

Before deployment, the maintained host MCP `tv_status` reported the native stack running, no stock
Aurora, stage `full`, both gate counters zero and approximately 43 MB free on
`/buffer`. This initial observation was read-only; the deployment below supersedes
the earlier not-deployed gate for these three artifacts.

## Deployment, 2026-12-19

Owner instruction: "deploy to the TV". Only `192.168.178.87` was accessed;
`/sys/class/net/eth0/address` confirmed `70:54:b4:fe:70:c6`. The existing native
core PID was 5303, cwd `/buffer/openaurora`, with display v4, ui.engine v3 and
ui.saver v1 already running. All seven theme plates were present.

The initial manifest audit passed 121/124 entries. Exactly the three modules
being replaced had stale manifest hashes. Their actual previous installed
SHA256 values were:

| Module | Previous installed SHA256 |
|---|---|
| saver | `bf3f1e8ef57e960c55fccb55c3ce366d931ca423f88b734fa8312779c3b303e1` |
| display | `a8c1258bad688d367590db6ec3c2ef939bdf0903fff4f2940b82b903bb4a5980` |
| ui_omarchy | `992c860de7e73a472784111fa8ac531bbf18d999d9575ec7b63b8813ecfe6de4` |

Those files and the original manifest were backed up under
`/buffer/oa-saver-backup-20261219-6010bf8a/` before installation. The replacement
hashes are the isolated ARM identities above. Each file was uploaded as `.new`
using `tools/tvscp.sh`, then hash-verified in a separate SSH connection. The
running core's `--check --modules /tmp/oa-saver-preflight-6010bf8a` passed for
the three staged DSOs and the core: no module init/start or hardware access.

`atomic-install-module.sh` installed the files with inode changes:
saver 71182→71192, display 71181→71194, ui_omarchy 71173→71196. A locally edited
manifest changed only those three entries, was uploaded and separately
hash-verified, then renamed into place. A separate complete manifest check
passed **124/124**. The manifest SHA256 is
`209c41fadad932b7794e1dabf30499a9fd0e6c23a75e7247fd3ec251a40b81dc`.

Activation used `stop-batch ui_omarchy ui_engine`; both were observed loaded,
with no pending cleanup. `reload saver`, `reload display`, and
`reload ui_omarchy` each returned `ok`, followed by
`start-batch ui_engine ui_omarchy`. The UI restored 3180 bytes of state and the
Mali window worker initialized. All four modules were started, the skin reported
`ready`, fallback/error were zero, and `/proc/5303/maps` referenced the newly
installed inodes rather than deleted prior mappings. No reboot, boot-hook
change, watchdog change or stock-Aurora takeover was needed.

Local evidence is under
[`artifacts/analysis/ui-saver-deploy-2026-12-19`](../analysis/ui-saver-deploy-2026-12-19/):
the before/after manifests preserve the exact three-entry change. Captures use
the maintained host `oa-tv` MCP (`tv_capture`), which decodes the OACAP1 BGRA
capture to PNG. These PNGs are already converted; do not swap their channels.

Captured verification:

- `home.png`: the reloaded native home screen, source label HDMI 1, volume 60.
- `saver-part0.png`: Netflix-key activation, moving copper bars/glows and the
  animated wordmark/clock in the last-horizon theme.
- `saver-mesh.png`: captured around 35 seconds after activation; the lit globe
  is behind the animated wordmark and clock, demonstrating the corrected layer
  order in the real EGL compositor.
- `saver-reloaded.png`: the saver remains visible after a successful MCP
  `tv_reload` of `saver` while active. Log entries show service removal,
  unload/load, publication and successful restart; no forced reload was used.
- `home-restored.png`: Exit2 dismisses the saver through the fade-out path and
  returns to home. Source and volume labels remain HDMI 1 / 60.

`runtime-after.log` records final module states, hashes and the live reload /
dismissal log. Core PID 5303, supervisor PID 1777 and watchdog feeder PID 2742
remain unchanged; no stock Aurora is running. Both gate counters remain zero,
`oa_last_ok` is `ok`, the skin is ready with no fallback/error, and all four
modules have no pending cleanup or rejected activation. Free `/buffer` space is
45,420 KiB at the final check. The three `.new` files and temporary preflight
symlinks/directory were removed and their absence verified; MCP capture staging
was also removed by the maintained helper. The rollback backup is retained.

This closes deployment, loader compatibility, visible theme-0 mesh layering,
live saver reload and return-to-home for this revision. Still open: independently
observed animation cadence/quality, measured on-TV fade/interruption timing,
all other themes/effect stages on-panel, cold-boot acceptance of these specific
artifacts, and stock-UI parity. Single framebuffer captures do not close those
gates. No audible/audio-output acceptance was attempted.
