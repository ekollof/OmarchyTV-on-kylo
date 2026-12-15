# SOURCE-LATCH-2026-12-15 — DRM master, KMS present, VIU latch

Status: current
Last verified: 2026-12-15
Evidence class: on-TV + host/qemu + firmware (Ghidra)

## DRM master: inherited fds (fixed)

`plat.drm_init=1` boot hung in `Hal_Video_DrmInit` → `_hal_video_drm_open`:
`SET_MASTER` (ioctl 0x641e) failed EINVAL because the boot-time master
drm_file stays alive via inherited card0 fds in early daemons
(`load_ta.sh`, `nand_tps_daemon`, `udhcpc` — debugfs `clients` showed
master pid 1686/1707 with no live owner process). The HAL then falls
into its NIPC-client path and blocks forever reading a handshake from
a listener kept alive only by inherited fds (nobody serves it).

`oa-drmmaster` mode=1 does **not** fix this: it reads `drvdata+0x2c`
which is 0 while a master exists — `drm_device` is embedded in the
NDP private struct at an unrecovered `base_off` (runtime
`drm_setmaster_ioctl` disasm confirms master at dev+0x2c, mutex at
+0x60; the drvdata base is not the drm_device base). Its scan modes
(mode=2/3) oopsed once on a wild pointer deref; never use them.

Working fix, now in `takeover-full.sh` start (after full-kill, before
stack launch): `oa-closefd` (new `tools/boot/oa-closefd.c`, ptrace
syscall injection: attach, run `close(fd)` via a Thumb `svc 0` gadget
in the target's libc, restore regs, detach) drops every inherited
`/dev/dri/card0` fd in surviving processes (two passes + recount).
Processes never use those fds. After privserver dies, the kernel
drops the master; our `SET_MASTER` succeeds (debugfs: openaurora
`master=y`) and DrmInit takes the server path. Verified on-TV:
`plat.drm_init=1` boots to skin. `oa-drmmaster` insmod remains as a
harmless no-op belt-and-braces.

## Hot reload: quiesce wait (fixed)

`reload display --force` wedged at `cleanup_pending=1` forever: the
cleanup worker finished in ~40ms (instrumented logs: egl_stop,
restore_snapshot rc=0, close_layer rc=0) but runtime reload/stop/unload
are one-shot calls that abort on the first `-EAGAIN` and require a
manual retry nobody issues (shutdown drives retries; runtime didn't).
Fix in `core/module.c`: `quiesce_module_wait()` — bounded synchronous
drive (250 × 20ms) pumping `oa_host_dispatch_posts` between
`quiesce_module` retries, used by `stop_module` and `oa_module_unload`.
Verified on-TV (`reload display --force` → ok) and by host
`check-reload-suite`. Iteration loop is now kill/swap/relaunch or
hot-reload; no reboots.

## KMS present (display.renderer=drm): partial

- `drm_mode_fb_cmd2` on 4.9 has `fb_id` **first** (linux-4.9.118
  drm_mode.h); our struct had it last → every ADDFB2 EINVAL'd. Fixed.
- Standalone probe (`drmiter`, becomes master itself): dumb
  4096×2304 ADDFB2 + SETPLANE on plane 55 works **only** at
  dst=src=1920×1080; dst 3840×2160 (any src) ENOSPCs. NDAL GEMs
  (ioctl 0x40) mmap fine but SETPLANE ENOSPCs on every plane —
  driver plane check rejects NDAL GEMs; dumb GEMs are the only
  plane source.
- Dumb mmap: map-off, prime, and handle<<PAGE_SHIFT all EINVAL even
  as master. `ndp_drm_gem_dumb_create` → `_ndp_drm_gem_cma_dumb_create_4k`
  (ntkndpdrm.ko) apparently never registers a vma offset (vanilla
  CMA calls `drm_gem_create_mmap_offset`; the vendor variant's
  MAP_DUMB returns a phys-like token whose mmap lookup fails).
  Vendor never mmaps dumb buffers (DrmInit's is a placeholder).
- Next step: `oa-dummap` kernel module exposing `mmap` via
  `remap_pfn_range` on the CMA phys (build route proven by
  oa-peekpoke/oa-drmmaster: vendor-matched 4.9.118 tree +
  `patch_this_module.py`). Until then `display.renderer=drm` falls
  back to fbdev, which composites correctly under `drm_init=1`.

## VIU latch: desc contract recovered, physY fetch open

Stock trace (`oa-trace` mode=2 on `ndp_drm_crtc_set_dp_source_ioctl`,
owner switching sources in stock UI): every switch is
close `w0=0x0e` → connect `w0=0x02`/`0x07`, plane word(+4)=0x37,
tail word 0x68 = `0x1234abcd`, HDMI physY(+0x70) = `0x01791d68`
constant, devctx word 0x66 = type id (0x11=17).

Handler chain (firmware): `ndp_drm_crtc_set_dp_source_ioctl`
(ntkndpdrm) → plane-info lookup by desc[1] (word1=0 → -1/ENOENT,
which was our HAL-path failure) → code 0xe =
`NDP_ExtSrc_ChangeInput` → else `NDP_VIDEO_SET_DP_SOURCE`
(ntkdriver) → `NDP_ExtSrc_CheckDPSource`: codes 2/3/0xb and 6/7 →
`_VIU_CheckReconnect` → `NDP_ExtSrc_ChangeInput(devid, mode)`;
codes 0/1/9/10/0xc are display submits via
`KER_FR2IP_DRM_SET_DP_SOURCE`.

Our bugs fixed in `mod_source`:
- HAL 3-word `Set_DpSource` sent plane word = fetched word1 = 0 →
  kernel ENOENT. Now always raw 420B fetched struct with
  word1 = `pinfo[0]` (plane id), word0 = code from `info[3]`
  (stock switch keys on info[3]=type; ours used info[2] which
  after slot-connect holds an fd → code 4). HDMI1 now traces
  identical to stock (code 7, plane 0x37, tail magic).

Remaining: G_EXT_CTRLS fetch returns physY=0 (and w1b/devctx=0) in
our process even after retries, while stock returns the live
carveout phys. Stock aurora keeps VIN streaming (its capture
activity populates devctx); ours only calls `SetStreamStart`.
Next TV session (small probes only): `probevin` (select+start+poll
fetch on video21/video28, then REQBUFS/QBUF/DQBUF variants) to find
what makes physY land; then a VIN streaming thread in mod_source
if queueing is required. Panel stays blank on external select
until physY is live (kernel VIU has no frame buffer to scan).

## TV state at close

Stock restored by reboot (aurora+appmgr up, no stack/broker/modules).
Owner uses the set; all further work offline until a scoped probe
window (probevin + oa-dummap verification).
