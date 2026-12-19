---
name: openaurora
description: Maintain and develop the openaurora replacement stack for the Telefunken D65U546A TV (tvhack repo) — building ARM modules, deploying to 192.168.178.87, hot-reloading modules, recovering the boot gate, runtime takeover, screensavers, introplay, suspend/resume. Triggers on openaurora, tvhack, deploy to TV, reload module, boot gate, failsafe stock, screensaver, introplay, Miracast, cold boot.
license: MIT
---

# openaurora maintenance & development playbook

Workspace: `~/Work/tvhack` (repo root in AGENTS.md there is authoritative;
this skill is the operational recall layer). Target set is ONLY
`192.168.178.87` (Telefunken D65U546A / Vestel MB230, MAC
`70:54:b4:fe:70:c6`). Never touch other LAN hosts.

## Hard rules (owner standing constraints)

- Never patch signed fs0/ap0/ap1/kernel/xboot/U-Boot/SPI. Keep
  `/conf/coredumpnoreset`. Never remove dropbear SSH (owner keep-exception).
- No telemetry/ads/ACR/analytics/profiling/ad-IDs/sponsored content, ever,
  not even as optional modules.
- Preserve SSH/telnet/networking and USB recovery at all times. Stock
  `rc.local` stays: its UBIFS mounts + PreInit insmods are load-bearing.
- Work offline-first; on-TV tests only when the task requires it and the
  owner has the set available. Firmware is source of truth for hardware
  contracts (Ghidra before guessing) — see repo AGENTS.md "Firmware first".

## Read first (doc authority matters)

- `AGENTS.md` (repo root): standing constraints, style, recovery rules.
- `MEMORY.md`: last *verified* TV/deployment/build state (not a live poll).
- `TODO.md`: pending work/gates. `FINDINGS.md`: correction map.
- `HANDOFF.md`: entry points. Topic reports under `artifacts/reports/`
  (index in `artifacts/reports/README.md`); docs index `docs/README.md`.
- Update canonical entries in the same change that changes evidence;
  run `sh tools/docs/check-docs.sh` for docs changes.

## Build

```sh
# ARM (ABI 3) module/binary — always these flags:
make -C openaurora TARGET=tv BUILD=build-tv-v3 \
  CC=../artifacts/workbench/gcc-arm-10.2-2020.11-x86_64-arm-none-linux-gnueabihf/bin/arm-none-linux-gnueabihf-gcc \
  build-tv-v3/modules/mod_<name>.so build-tv-v3/oa-<tool>

# Host tests (relevant subset):
make -C openaurora TARGET=host BUILD=build-host check-ui-skin

# Full bundle (also runs the module symbol audit, see below):
make -C openaurora TARGET=tv BUILD=build-tv-v3 CC=... native-replacement-bundle
```

- Default CFLAGS: `-std=c11 -Wall -Wextra -Werror -pedantic`. Keep them.
- Format touched lines only: stage files first, then
  `git clang-format HEAD -- <files>` from repo root, re-add. Never
  whole-file reformat legacy code.
- Style: KNF-inspired (`.clang-format`), 4-space, Doxygen headers on
  new/changed functions, no new else-if ladders (switch/table/early
  returns), no unbounded string functions. Details in AGENTS.md.

## Preflight trap (burned us once — do not repeat)

Takeover preflight (`openaurora --check --modules ./modules` on the TV)
loads each module in a bare loader child: undefined symbols must resolve
from the module's **own DT_NEEDED closure**, not the running core's.
Runtime dlopen masks missing links (core links libm globally).

- Every module that uses libm functions (`sinf`, `sqrtf`, …) must link
  `-lm` explicitly. Same for any other library it references.
- `tests/check_module_symbols.py` audits this at bundle-build time
  (wired into `full-replacement-bundle`, fail-fast) and via
  `make check-module-symbols`. Negative-tested. Run it after any
  Makefile/link change. Manifests are verified at deploy time only.

## Deploy procedure (per file, sequential — no shortcuts)

1. Build ARM artifacts; record `sha256sum` of each.
2. Upload as `.new` staging copies with `tools/tvscp.sh`
   (e.g. `modules/mod_x.so.new` beside the target).
3. **Separate connection**: verify hashes of the `.new` files on the TV.
   (Silent scp failures happen; never install unverified bytes. Never
   combine an upload with async work in one shell AND-list.)
4. Install: `.so` via on-TV `atomic-install-module.sh <cand> <target>`
   (never `cat >` a live `.so`); binaries/assets via `chmod` + `mv -f`
   rename on the same filesystem. Back up replaced files first.
5. Manifest: edit `/buffer/openaurora/manifest.sha256` content locally
   (replace changed hashes, append new files), upload as
   `manifest.sha256.new`, `mv` over, then **separate connection**
   `sha256sum -c manifest.sha256` must be all-OK.
6. Activate: reload affected modules (below) or reboot for core/display.
7. Verify on-panel (capture/logs), update MEMORY.md deployed hashes.

Deletion safety: full cold re-stage (`deploy-staged-cold.sh`) needs
~bundle-size free space on /buffer — check `df` first; incremental
deploys are the norm.

## Reload semantics (modularity rules that actually bite)

- `lookup()` marks the caller as a service **holder**; `release()` drops
  it. Provider reload is refused while held ("service still held").
  Never cache a lookup across stop; never `--force` past a holder.
- Reloadable provider pattern: lookup + release **per use** (e.g.
  saver's paint in ui_omarchy). Hold spans one call only.
- Swapping a held provider (display): 
  `stop-batch ui_omarchy ui_engine` → `reload display` →
  `start-batch ui_engine ui_omarchy`. Single `tv_reload` refuses while
  held — that refusal is correct protection, not a bug.
- `reload-batch` reloads sequentially and re-acquires holders early —
  do not use it for held providers; use stop/reload/start-batch.
- `cec` reload can wedge in cleanup-pending; display suite reloads via
  `tv_restart_oa` wedged historically. Prefer targeted stop/reload/start
  or a cold reboot for display/cec-adjacent changes.
- Verified reloadable today: saver (per-paint), ui_omarchy (warm state
  restore), display (via stop/start-batch), most leaf modules.
  `oa-client` syntax: `./oa-client /tmp/openaurora.sock "verb arg" …`
  (socket path first; each command is ONE quoted argument).

## Boot gate (strikes — respect the budget)

- `oa_bootfail` increments at prepare when the previous boot left
  `oa_try` (started but never cleared). Supervisor clears it after
  ~120 s startup allowance + 30 s continuous heartbeat+ready.
- **Never power-cycle inside the stability window (~70 s).** Rapid
  reboot cycles burn all 3 strikes → stock failsafe (oa_boot removed).
  After any reboot, wait ≥2 min undisturbed and confirm
  `oa_bootfail=0` + fresh `oa_last_ok` before rebooting again.
- Re-arm (stock SSH works): zero `oa_bootfail`/`oa_fail`, remove
  `oa_safe`/`oa_wdt_stop`/`oa_try`, touch `oa_boot`, stage=`full`, sync,
  reboot once, then leave it alone and verify the clear.
- Runtime takeover (no power cycle, no gate burn): launch
  `oa-supervise` manually from stock (`takeover-full.sh start` is the
  packaged version but its preflight can abort on unrelated modules;
  manual supervisor launch with coldfull config works). Runtime mode
  uses `/tmp` gate files; stock processes keep running unless you kill
  them (takeover-full does). Hourly watchdog resets on cold boots come
  from supervisor kill → feeder stop → MCU watchdog; root-cause any
  recurrence via preserved logs before burning strikes diagnosing.

## TV access toolkit

- MCP `oa-tv-direct`: `tv_exec`, `tv_key`, `tv_goto`, `tv_reload`,
  `tv_modules`, `tv_logs`, `tv_status`, `tv_capture` (panel),
  `tv_vcapture` / `tv_vvideo` (off-screen virtual framebuffer, see
  below). `tv_capture` on the direct server sometimes misroutes to
  the host desktop — use the `oa-tv` namespace capture instead.
  Note: agent sessions cache `tools/list` at connect — a freshly
  deployed tool appears only in new sessions; verify anytime with
  `curl -X POST http://192.168.178.87:8741/ -d '{"jsonrpc":"2.0",
  "id":2,"method":"tools/list"}'`.

### Off-screen virtual captures (`tv_vcapture` / `tv_vvideo`)

The UI can render to a virtual framebuffer instead of the panel
(display v5 `render_to(MEMORY)`, engine v4 `present_to(VIRTUAL)`,
`ui_omarchy paint_frame(c, target, ...)`): no swap, panel keeps
its last frame — safe to test while the set is in use (WAF).

- `tv_vcapture {source="virtual", keys?}` — capture any
  framebuffer as PNG image content (~6 MB at 1080p, stored
  blocks). Sources: `virtual` = UI scene rendered off-screen
  (full 1920×1080, `keys` pressed first); `screen`/`input` =
  oa-vidcap composite / raw scaler frame (1280×720); `fb0`..`fb9`
  = raw visible page of that `/dev/fbN` layer at native res,
  not composited (fb1 = 1920×1080 OSD; fb0 reads black while
  HDMI plays — the scaler doesn't stage through the fb0 page,
  use `input` for scaler content). Failures name the fbdev
  var/fix values.
- `tv_vvideo {source="virtual", seconds=3, fps=5, w=960, keys?}`
  — multi-frame grab to `/buffer/oa-vvid.raw` (`OASHOT1 <w> <h>`
  header + RGBA frames), returns stats + remux hint; file is
  KEPT for fetch (delete after fetching; /buffer has only
  ~44 MB free). `source=fbN` reads raw layer frames directly
  in oa-mcpd; screen/input video is not supported.
  Caps: frames ≤120 (seconds×fps, each ≤30s/10fps),
  total ≤40 MB enforced in ui_omarchy — use `w=640|960` for
  clips (1080p frame = 8.3 MB). Fetch via `tools/tvscp.sh`,
  strip header (`sed '1d' f > pixels.raw`), remux:
  `ffmpeg -f rawvideo -pix_fmt rgba -s WxH -r FPS -i pixels.raw
  -c:v libx264 -pix_fmt yuv420p out.mp4`.
- Direct trigger (no MCP): write `/tmp/oa-shot` —
  line 1 output path (`/tmp/` or `/buffer/`), rest tokens =
  key ids plus `frames=N fps=F w=W`. Output appears atomically
  (`<path>.part` renamed when complete). Poll interval is the
  1 Hz clock tick, so allow ~2 s for stills.
- Refusals (ui_omarchy logs `oa-shot: refused (...)`; MCP tools
  surface the last such line): keys while an external source
  shows (any key wakes the UI — zero-key shots then capture a
  transparent frame, plumbing check only), boot/stream/
  miracast/intro active, saver with keys, and hardware keys
  (power 12, volume 13/16/17, channels 32/33, saver 39, skin
  0xf0). Zero-key saver captures ARE allowed — the animated
  saver is the prime video subject (panel freezes on its last
  presented frame during the grab). Nav+settings snapshot/
  restore wraps every sequence; settings-adjusting keys can
  still apply live hardware values — navigation captures only.
- Agent REPL: `tv_lua_eval {code}` runs Lua in the live `ui.lua`
  state (needs `ui.lua.control>=1`; coldfull sets 1 — core config
  activates at reboot/relaunch, deployed 2026-12-19 pending first
  reboot). Use it for component status (`aurora.query('source-state')`
  etc — full allowlist in `openaurora/docs/LUA.md`), `oa.state`
  inspection, and script-side control; errors return `ERR` with model
  rollback, print + returns come back as text. Scripts also get
  `oa.host()` (cpu_pct/mem/load/uptime/disk integers) for monitors.
  Pair with
  `tv_vcapture {source:"virtual", keys:...}` for off-screen
  drive-and-verify loops. Direct file form: write `/tmp/oa-lua-eval`,
  read `/tmp/oa-lua-eval.out`. Scripts also gained `oa.every(ms, fn)`
  periodic timers; the shipped omarchy.lua polls source/audio state
  into its system pane (arms on first paint).
- Pending owner-present checks: key-driven UI stills/video and
  a saver animation grab (need panel on the UI, not external).
- Redeploying `oa-mcpd`: install binary, then
  `kill $(cat /buffer/oa-mcpd.pid); cd /buffer/openaurora &&
  ./oa-mcpd >/dev/null 2>&1` (daemonizes; verify via tools/list
  curl above). Virtual capture needs the matching
  display v5 / engine v4 / ui_omarchy build deployed together.
- Host fallback: `tools/tvssh.sh '<cmd>'` (WoL-aware, `-F /dev/null`),
  `tools/tvscp.sh` for transfers (verify hashes in a *separate*
  connection afterwards). BusyBox quirks: `ps -o pid,args`, no GNU
  `timeout` semantics, `sleep` accepts fractions.
- Wake from suspend: WoL magic packet to `192.168.178.255:9` for
  `70:54:b4:fe:70:c6`, or remote Power. MCP dies with the suspend —
  expect timeouts mid-suspend.
- Logs (append across boots now): `/buffer/oa-full.log` (core +
  supervisor lines; separator `=== takeover-full … ===` per boot,
  4 MB rotation to `.prev.log`), `/buffer/openaurora-app.log`
  (run-aurora + stock browser), `/buffer/tvhack-boot.log` (hook,
  2 rotated generations), `/buffer/oa-boot-history.log` (gate).
  `GST_DEBUG=1` in core env floods `oa-full.log` with GST_NVT_PRE
  lines — grep around them.

## Screensaver (mod_saver)

- Procedural realtime animation in `modules/saver/saver.c`, published
  as `ui.saver` v1. `ui_omarchy` paint_saver does lookup+release per
  paint; absent module → static wordmark+clock fallback.
- Per-theme variants keyed by theme index (orbs / tunnel rings /
  bobbing discs / falling blocks / wave bars / motes / clouds), all
  periodic in elapsed time. Palette from `THEMES[]` in ui_omarchy.
- Triggers: idle timer (Settings → Screensaver after), long-press menu
  item, Netflix button (rc 39). Any key dismisses (550 ms fade-out);
  fade-in 700 ms. 33 ms paint timer while active.
- The Blender `.h264` saver clips in `ui/` are **unused** (kept in
  bundle). The EGL dmabuf-carveout video layer in mod_display/
  scene_gles (receiver thread, ack backpressure, worker video-only
  presents) is **dormant** — it measured ~12 fps with present stalls.
  Do not revive without reading its code paths end-to-end first.

## introplay (oa-introplay) — handle with care

- **Reverted to commit 95ea1c47** (hash `a9a75408…`, byte-identical to
  the long-deployed build). It broke the boot intro twice via
  queue/sampler/invalidate experiments (1 frame then stall). Do not
  re-add pipeline queues, validity-sampler, or cache-syscall changes
  without a boot-intro test on the set.
- Boot intro: prime-copy path (black prime prepended), all-intra
  clips, ready-byte gating with 6 s timeout in wp_intro. Verify after
  any introplay change: log counters `done frames≈94 submit≈93`.
- Miracast decode-to-panel reuses the same binary via FIFO (fb0
  present, PTS-paced worker). FIFO mode must run until stall/EOF.

## Suspend/resume

- Stock goes to black screens; we match by opaque black fill
  (`0xFF000000`, alpha matters — zero-fill is transparent and lets
  scaler garbage show through).
- `FBIOBLANK` is EINVAL in all modes on ntk fbdev — probed, don't retry
  ioctls. Fill blacks both frames on suspend (after snapshot restore)
  and on resume (before first present commits); unblank is a no-op.
- Hooks live in mod_display `m_suspend`/`m_resume`; plat reapplies
  panel timing on resume in the cold profile.

## Verification checklist (every deploy)

1. Hashes verified in a separate connection; manifest `sha256sum -c` OK.
2. Relevant module `status` shows started; service published.
3. On-panel capture or log evidence of the changed behavior.
4. Boot gate still `bootfail=0` after ≥2 min uptime (if rebooted).
5. `check-ui-skin` / relevant host checks pass after ui changes.
6. MEMORY.md updated (hashes + verified claims only); dated reports
   carry Status/Last-verified when corrected; commit with evidence,
   push to `origin main` (only remote).
