# Procedural screensaver review

Status: current
Last verified: 2026-12-19
Evidence class: host / qemu (implementation tests); on-TV status read only
Supersedes: no firmware contract; narrows the initial saver acceptance in MEMORY

The seven-theme `ui.saver` provider cycles four parts per theme, including
cube/globe meshes with a point-sprite fallback. This is native Omarchy UI work,
not evidence of stock Aurora UI parity. Earlier on-panel observations in MEMORY
predate this review and do not accept these changed artifacts.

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

The maintained host MCP `tv_status` reported the native stack running, no stock
Aurora, stage `full`, both gate counters zero and approximately 43 MB free on
`/buffer`. This was a read-only observation. No new binaries were staged,
installed or reloaded on the TV; on-panel acceptance of this revision is open.
