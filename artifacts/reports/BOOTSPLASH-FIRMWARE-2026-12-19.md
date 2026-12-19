# Firmware bootlogo never displays; native oa-splash covers the gap (2026-12-19)

Status: current
Last verified: 2026-12-19
Evidence class: firmware (bootlogo binary, kernel images) + on-TV (8 boots)

## Firmware bootlogo path (recovered)

Stock chain: `rc.local` -> `/usr/sbin/nvt_bootlogo.sh` -> insmod
`PreInit.ko`, then:

```
bootlogo -p 0@/dev/nvt-part-name/mtd_xbootdat -a 131070 \
  -f 0@/dev/nvt-part-name/mtd_logo -s 1572864 -t 3 -i 1 \
  -b2 0x82900000 0x34400000 -m 0
```

`bootlogo` (static, not stripped, MD5 `ce20bbf78dabbe70611c72c50a9e91dd`,
520644 bytes, rootfs `/usr/sbin/bootlogo`) main flow:
`FLC_Construct` -> `FLB_ChipFuncPreInit` -> `FLB_ParseArgs` ->
`FLB_InitMem` -> `FLC_InitPanelConfig` ->
`LogoImageBase_Load_File_From_Nand` -> `LogoImageBase_Logo_Parse` ->
`FLC_InitGraphic` -> `FLB_OSDShowLogo` (chip function pointer).

`FLB_ParseArgs` first calls `ParseArgs_from_dts` @0x131c0: it opens
`/dev/ntklogo` (chrdev 255:0, built into ker0/ker1; symbols
`ntklogo.gu32FastLogoPlaneID`, `ntklogo.gu32OSDPhyBaseAddr` in
`ker0_sym.elf`/`ker1_sym.elf`), issues ioctl `0x4001b410`
(_IOR 'd' 0x10, 436-byte buffer), prints the returned string as
`bootlogoargs = %s`, and strtok-tokenizes it into the global argv
array. On ioctl success (>= 0 tokens) `FLB_ParseArgs` parses those
tokens and returns; real argv is never consulted. On ioctl failure
it returns -1 and main proceeds with compiled-in defaults (size
1048576). Either way the effective `-s` is 1048576.

The kernel-held string (live-verified twice):

```
-p 0@/dev/nvt-part-name/mtd_xbootdat -a 131070 -f 0@/dev/nvt-part-name/mtd_logo -s 1048576 -t 3 -i 1 -m 0 -b 0x34400000 -d 0x83000000
```

But `/proc/mtd` shows mtd15 "logo" is `0x180000` = 1572864 bytes.
Reading only 1048576 truncates the logo JPEG, so
`Logo_Parse` fails (`jpeg check decode done fail!`), main prints
`Read logo file ERROR!` and exits 0 without displaying. Verified
live with both defaults and the exact stock rc.local arguments:
identical output, no display. **The firmware bootlogo therefore
never displays on this set**, on stock or native boots; the panel
stays dark from PreInit until aurora/core paints. This supersedes
the FINDINGS note (CEC-COLD-BOOT-2026-12-17) calling the logo flash
"cosmetic": there is no flash.

Fixing the firmware path would require correcting the kernel-held
string (exists a SET ioctl on /dev/ntklogo? RE not done; the sysfs
`ntklogo_parameter` attribute is read-only and empty) or making the
GET ioctl fail (argv is still not used then; defaults also fail).
Left as future work; `oa-splash` below covers the window natively.

Disassembly saved under `artifacts/analysis/bootlogo-2026-12-19/`
(main, parseargs, parseargs-dts, osdshowlogo).

## Native splash (oa-splash)

`tools/boot/oa-splash.c`, following Aurora's OSD path
(OSD-BUFFER-CONTRACT): private GEM create ioctl `0xc0106440`
(flags `0x40000` main pool -> phys `0x34400000`), `MAP_DUMB`
`0xc01064b3` + mmap fill (dark gradient, OMARCHY TV block wordmark
from boot_screen glyphs, accent rule; BGRA opaque), ADDFB2 XR24
1920x1080, plane enable `0xc00c6455` {60,0,1}, SETPLANE
`0xc03064b7` plane 60 / CRTC 26, dst=src=1920x1080.

- Plane 60 = main OSD (fb1/OSD_NORMAL2): NDAL discovery records are
  indexed by `plane_type` (main=0); record 0 holds plane 60 CRTC 26
  (live via `tools/boot/oa-planeprobe.c`, Hal_Video_DrmInit +
  Get_DrmPlaneInfo). Vendor GETPLANE reports zero bindings, and
  GETRESOURCES enumerates no CRTCs pre-core; 26 is the constant.
- SETPLANE returns ENOSPC (-1) pre-core yet the commit is visible
  (owner-confirmed quadrant flash, then sustained wordmark). The
  tool therefore holds regardless of rc until TERM/self-timeout.
- Lifecycle: hook waiter (bounded wait for
  `/tmp/ntkdriver_completed`, then exec in place) spawns it at
  ~t+5s on native boots only (`/conf/no_splash` disables);
  takeover skips planemute and the closefd sweep for it;
  `ui_omarchy` stops it at first paint (`splash_stop`, cmdline
  verified); self-bound 50 s alarm as backstop. Every failure
  mode observed (no DRM yet, empty enumeration, ENOSPC) degraded
  to the previous plain black boot with the gate clearing.

Boot #10 timeline (monotonic s): splash committed 6.35, held to
17.36 (ui_omarchy TERM at first paint), display up 16.53, intro
26.03. Remaining black: 0-6.35 (xboot/kernel/PreInit; firmware
logo broken as above).

Deployed (final, after handoff iterations below): oa-splash
`b4eef596...`, hook `c731d43c...` (both copies), takeover
`ca516d52...`, ui_omarchy `64d2fac2...`, plat `91ef8643...`
(dormant marker-skip); manifest 125/125. Fallback = `touch
/conf/no_splash`, or redeploy pre-splash scripts from git
(b69359e3).

## Handoff iterations (#11-#17, same day)

Owner reported a short black period at splash->boot-screen
handover on #10. Iterations, each boot-verified (gate cleared
every time):

- #11: splash exits without unbinding on TERM (pidfile release +
  1 s grace instead of SIGTERM restore). Black remained.
- #12/#13: splash re-asserts enable+SETPLANE every 100 ms until
  release. Black remained; setplane rc never flipped (always
  ENOSPC), so binding ownership is not the visible cause.
- #14: + fb1 dual-write (wordmark also written to both fb1 pages
  at 2 Hz for the EGL-bound interval). Black remained: wordmark
  visible, then black for a few seconds, then boot screen —
  coinciding with plat's cold SetPanel (12.7-15.3 s tick varies)
  and first present. SetPanel reprograms panel timing (DE
  0->2160, required; plat.c comment) — a TCON resync blank no
  userspace image can cover.
- #15 (experiment, owner-approved): splash issued the identical
  NDAL_VideoExt_OpenDevice(0,10)+SetPanel at ~6.6 s (42 ms) and
  wrote /tmp/oa-panel-set; plat skipped its call. Result: panel
  permanently black that boot (UI presenting per logs, vidcap
  truncated to 22 rows) — plat's Hal_Video_DrmInit in common init
  evidently resets panel/DE state after the early set and expects
  SetPanel after it. Rolled back same session via /conf/no_splash
  + reboot (#16 picture restored, #17 splash in #14 form).
  plat keeps the dormant marker-skip check (marker now never
  written; resume path untouched).

Final state (#17): splash = #14 form (GEM commit + fb1 dual-write
+ 100 ms re-asserts, pidfile release, no unbind) at `b4eef596...`
(byte-identical rebuild confirms clean revert of the experiment);
plat `91ef8643...` with dormant marker-skip; manifest 125/125.
Remaining black: 0-6.9 s (xboot/kernel/PreInit; firmware logo
broken above) and ~2 s at plat SetPanel resync. The SetPanel
blank is a hardware floor for any userspace splash on this
chain.

## Earlier start (#18/#19) and the DT args source

Owner asked about starting earlier / setting up EGL in the splash
for handover. EGL windows are per-process (core creates its own
lazily at first present), so an EGL handoff across processes does
not exist; the splash's GEM+fb1 coverage is the practical form.

Measured starts (commit monotonic): marker-wait 7.15 s (#17),
card0-wait 6.47 s (#18), enumeration gate dropped (constants +
alloc retry) 6.52 s (#19) — no further gain; the floor is DRM
init completing at ~5.4 s (dmesg) plus alloc/render time. Hook
spawn itself is at ~5.5 s; nothing in userspace can act before
the hook.

The kernel args string source (ker1 `ntklogo_unlocked_ioctl`
@0xc03685cc): GET (`0x4001b410`) does `of_find_node_by_name` +
`of_get_property` on node `bootlogo_param_info` property
`bootlogoargs` **live on every call** (handler @0xc03693f0,
512-byte copy). Live value at
`/proc/device-tree/bootlogo_param_info/bootlogoargs` confirms
`-s 1048576`. There is no setter for the string (GET reads DT
directly). A firmware-logo revival would need an in-RAM DT
digit patch (`1048576`->`1572864`, same length) applied by the
hook plus a bootlogo re-run (~5.2 s, stock artwork) — not
implemented: physical DT copy location is unlocated, /dev/mem
patching is a new risk class, and the gain over the current
6.5 s wordmark is ~1 s of stock logo. Recorded as an option.

Final deployed: oa-splash `452cb782...`, hook `8f46526f...`
(card0-poll waiter), manifest 125/125, gate clear #19.

## Holder contention and fd-close (#23)

Owner asked about pre-running plat init. Per-step plat logs
(kept permanently) pinpointed `Hal_Video_DrmInit(1)` as the only
slow step: intermittently exactly ~3.003 s (sharemem-done ->
drminit-done), everything else milliseconds. Decompiled
`Hal_Video_DrmInit` @0x4e7c3bec (libNDAL3): retries
`_hal_video_drm_open` 500x10 ms; the helper returns -1 only when
`open64("/dev/dri/card0", O_RDWR|O_CLOEXEC)` fails (NIPC
client/server branches both fall through to success). Splash
prewarm (#22) absorbed its own 3.026 s but core still paid
3.004 s — the retry is per-process.

Live holder experiments (no reboot): a bare held O_RDWR fd on
card0 (zero ioctls, `exec 9<>/dev/dri/card0; sleep`) makes a
fresh DrmInit take 3 s; killing the holder restores instant.
**The splash's open DRM fd was taxing core plat init.** Fix:
splash closes its card0 fd right after the initial commit (fb
stays alive via the plane binding; loop thereafter only rewrites
fb1 pages) and drops the 100 ms re-asserts (they never helped
visibly — the handoff black is SetPanel resync, below).

Boot #23: splash commit 6.77 s, fd closed; core DrmInit
sharemem->drminit = 3 ms (was 3003 ms); SetPanel 12.26 s; owner
visual: wordmark ~5.5 s, then ~3 s black (SetPanel TCON resync
plus EGL window modeset at first present), then boot screen.
Remaining black is panel-level resync — no userspace image can
show through it; removing it would require deferring plat's
cold SetPanel to first source lock (touches the HDMI path) or
eager EGL window creation in mod_display (modeset during splash
hold instead of at present). Not attempted.

Final deployed: oa-splash `9f4f9daf...`, plat `3af5f8c9...`
(per-step logs, dormant marker-skip), takeover `6d7a60b5...`;
manifest 125/125, gate clear #23.

## Plat init timing (#21/#22): the 3 s DrmInit open retry

Owner asked whether plat init can run before core/splash.
Per-step plat logs (kept permanently) pinpoint boot variance:
everything in plat m_start is milliseconds except
`Hal_Video_DrmInit(1)` inside common_init, which intermittently
blocks exactly ~3.003 s (sharemem-done -> drminit-done ticks;
other boots ~0 ms).

Decompiled `Hal_Video_DrmInit` @0x4e7c3bec (libNDAL3, logs in
`artifacts/analysis/bootlogo-2026-12-19/`): it retries
`_hal_video_drm_open(0)` up to 500x10 ms. The open helper
returns -1 only when `open64("/dev/dri/card0", O_RDWR|O_CLOEXEC)`
fails (the NIPC client/server branches both fall through to
success 0). So the 3 s is ~300 failed opens of card0 — per
process: splash prewarm (#22, DrmInit at 5.7 s took 3.026 s)
did not make core's own DrmInit at 11.2 s any faster (still
3.004 s, boot #22). Pre-running plat init in a helper therefore
cannot remove the wait from core plat; the retry condition is
per-open (device busy/state), not a clock. Prewarm removed
(splash back to byte-identical `452cb782...`).

Other plat steps cannot move earlier in any case: audio
prelude/common-init HALs talk to the privserver broker
(oa-nambroker starts at ~11 s in takeover; at 5-7 s there is no
broker), and NDAL discovery state is per-process. The 3 s also
overlaps the splash window, so UI start shifts by it only in
slow boots (first paint ~14.5-17.5 s monotonic across boots).
Takeover tail was trimmed meanwhile (keepalive scan grep-based,
exec supervisor at 11.90 s in #21 vs 12.35 s earlier).
