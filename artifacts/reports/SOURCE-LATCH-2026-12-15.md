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
  after slot-connect holds an fd → code 4). Our outgoing connect
  now matches stock on code 7 and plane 0x37. Note: the tail magic
  is set by the kernel's `NDP_ExtSrc_g_ext_ctrls` handler on a
  successful fetch (nondovi 0x61cd84 `extraout_r2[0x68] =
  0x1234abcd`), not by stock's `plat_drm_get_dpsource`; our latest
  on-TV fetch log returned tail=0 as well as physY=0, so the
  fetched-desc fields (physY, w1b/devctx, tail) are all still
  divergent — the commit text claiming tail=0x1234abcd in our trace
  was from a different fetch and is not the latest observation.

Remaining: G_EXT_CTRLS fetch returns physY=0 (and w1b/devctx=0,
tail=0) in our process even after retries, while stock returns the
live carveout phys. Stock aurora keeps VIN streaming (its capture
activity populates devctx); ours only calls `SetStreamStart`.
Retry logic now alternates both slot fds and only waits 2 s on
connect (disconnect does a single fetch), but the root cause is
still open.
Next TV session (small probes only): `probevin` (select+start+poll
fetch on video21/video28, then REQBUFS/QBUF/DQBUF variants) to find
what makes physY land; then a VIN streaming thread in mod_source
if queueing is required. Panel stays blank on external select
until physY is live (kernel VIU has no frame buffer to scan).

## Kernel-side owners and seam fixes (2026-12-15, host/qemu; on-TV pending)

`NDP_ExtSrc_g_ext_ctrls_StringToUser` (nondovi 0x60cd4c) copies the
caller's buffer *into* a 420-byte kernel temp before calling the
handler; the handler writes only geometry, word0 and tail magic
0x1234abcd. Stock's physY/devctx values are uninitialized caller stack
(0x01791d68 is the `__stack_chk_guard` address in `plat_drm_get_dpsource`).
Code paths for the latch itself (codes 2/3/4/5/6/7/0xb) go through
`_VIU_CheckReconnect` → `NDP_ExtSrc_ChangeInput(path, source)`; for HDMI
(case 6/7) the target source/flag live in `ndp_SRC_ConnectInfo` fields
(+0x1c flag, +0x20 cached source, +0x24 path). `ntkndphdmi`'s
`tztv_hdmi_int_switch_connect_port` sets source ids 12..15 for ports 0..3.
Both HDMI and extin subdevs update `ndp_SRC_ConnectInfo` and call
`NDP_ExtSrc_ChangeInput` from their V4L2 `s_input` handlers, which is why
stock's userspace stack alone does not reproduce the latch state.

New thin kernel owners (built with the vendor patched loader;
`tools/boot/kernel/build-modules.sh`):

- `oa-viu` (`/dev/oa-viu`, uapi `include/openaurora/oa_viu_uapi.h`):
  resolves the exported nondovi entry points via kallsyms and exposes
  `INFO`, `GET_CONN`/`SET_CONN` (0x74-byte connect info snapshot/write),
  `GET_DESC` (kernel g_v4l2_drm[dev]), `SET_DP_SOURCE` (calls
  `NDP_VIDEO_SET_DP_SOURCE`) and `CHANGE_INPUT` (calls
  `NDP_ExtSrc_ChangeInput(path, source)`). `tools/boot/oa-viuctl.c`
  drives it from the shell for the next TV window.
- `oa-dummap` (`/dev/oa-dummap`, uapi `include/openaurora/oa_dummap_uapi.h`):
  single-load misc device; mmap offset = physical address (pfn,
  write-combine `remap_pfn_range`), and `OA_DUMMAP_IOC_PHYS` resolves a
  DRM fd + dumb GEM handle via `drm_gem_object_lookup` and
  `ndp_drm_gem_phyical_addr_device`. `mod_display` now uses this mapping
  for dumb GEM FBs when `/dev/oa-dummap` is present, falling back to the
  previous ladder/fbdev when absent (qemu/no-module path unchanged).
  Valid-handle PHYS + phys mmap verified on-TV 2026-12-15 after fixing
  the vendor `drm_gem_object_lookup` argument contract (see below).
- `mod_source` sends the full 420-byte desc through the `oa_source_hal`
  seam (`drm_dpsource_send`); the fake records the exact payload and
  validates firmware-correct codes (type 0→2, 17→7, 19→5). Fetch is one
  `G_EXT_CTRLS` like stock (no 2 s physY poll, which blocked the loop).
- `core/module.c` runtime quiesce wait is bounded to 100 ms with no
  post pumping, preserving the ABI 3 nonblocking/fail-fast contract and
  shutdown gate counts (`check-quiesce`, `check-source-fake-ipc`,
  `qemu-vin-real-check` pass; reload display's ~40 ms worker completes
  inside the bound).

Offline results: `make check` passes except pre-existing `check-ui-skin`;
qemu firmware harness 11/11 PASS, with new `oa-viu`/`oa-dummap` device
mocks in `oa-mockdev` exercised by the host and ARM mockdev probes.

On-TV module check (stock UI, read-only probes): `oa-viu.ko` loaded and
resolved all nondovi entry points; `oa-viuctl conn` on stock confirmed
the recovered connect-info layout: +0x1c flag=1, +0x20 cached source
0x0f, +0x24 path=0, +0x4c prev-input 0x0f, +0x50..0x68 defaults 0x16.
`oa-viuctl desc 0` showed stock's live desc: w0=7 (code), w1=0x37
(plane), w3=0x1130, w4=0x8ca, tail=0x1234abcd; `desc 1` zero.

Loading the newly built `oa-dummap.ko` next oopsed inside
`kallsyms_lookup_name` → `mod_find_symname` while scanning `oa_viu`
(garbage `strtab` pointer). Root cause: both modules were built after
the tree `.config` at 11:12 had enabled `CONFIG_KPROBES`'
default-y `KPROBE_EVENT` → `TRACING` → `TRACEPOINTS`/`EVENT_TRACING`
(and `CONFIG_KALLSYMS`), inflating `struct module` to 0x240 while stock
modules and the vendor kernel use 0x200. `patch_this_module.py` had
applied (relocs 0xe8/0x1e8) but cannot fix a shifted struct layout.
Relevant pitfall: external-module Kbuild does not regenerate stale
`include/generated/autoconf.h`; after fixing `.config` (disable
`KPROBE_EVENT`; `KPROBES` still selects `KALLSYMS`) one must run
`make olddefconfig modules_prepare`. Rebuilt `oa-viu.ko`/`oa-dummap.ko`
now match stock `ntkndphdmi.ko`: `.gnu.linkonce.this_module` size
0x200, relocs 0xe8/0x1e8, exact vermagic, no `__versions`.
`patch_this_module.py` now aborts if the section is not 0x200.
On-TV reload of the fixed modules remains pending (TV left untouched).

Update 2026-12-15 (later): rebuilt modules (historical header layout:
KALLSYMS stripped from generated headers, KPROBE_EVENT/TRACING off,
DEBUG_SPINLOCK off; section 0x200, patched relocs e8/1e8, verified vs
stock `ntkndphdmi.ko`) load and unload cleanly on the set — `oa-viu`
info/conn/desc probes correct, `oa-dummap` load/open/unload clean,
zero oopses, stock PIDs/uptime unchanged, staging removed. The
canonical build recipe (config traps, header regeneration, KALLSYMS
strip, verification gate, on-TV test procedure) is now documented in
`openaurora/tools/boot/kernel/README.md`. A full `/proc/kallsyms` scan
while `oa-viu` is loaded still segfaults the grep process (kernel oops
in module kallsyms iteration; clean after rmmod).

### oa-dummap valid-handle PHYS verified (2026-12-15)

The prior guessed `drm_device*` candidate watchdog-reset the set; the
vendor disassembly shows that was the wrong ABI. In ker0:

- `drm_gem_object_lookup` (`0x8040f170`) takes `struct drm_file *filp`
  as its first argument, not `drm_device *`: it locks
  `filp->table_lock` at +0x44 (`add r6,r0,#0x44`) and looks up
  `filp->object_idr` at +0x1c (`ldr r3,[r5,#0x1c]`), matching the 4.9
  source signature `drm_gem_object_lookup(struct drm_file *, u32)`.
- The vendor `struct file` layout differs from the build tree because
  the vendor kernel has `CONFIG_DEBUG_SPINLOCK=y`: `private_data` is at
  +0xb4, not +0x90. `drm_open` stores the allocated `drm_file` there
  (`0x8040dea0: str r4,[r6,#0xb4]`) and `drm_read` reads it there
  (`0x8040e19c: ldr r6,[r0,#0xb4]`). `drm_open` also stores the file
  back-pointer at `drm_file+0x54` (`0x8040dea4`), and `file->f_op` at
  +0x14 has `.open` at +0x30 pointing to `drm_open` (ntkndpdrm
  `ndp_drm_driver_fops+0x30` relocation).
- For a CMA dumb object (magic at +0xb0 not `0xff512345`),
  `ndp_drm_gem_phyical_addr_device` returns the `paddr` stored at
  object+0x90 (`0x13944`), matching `drm_gem_cma_create` writing the
  dma address there (`0x8042eaa0`).

`oa-dummap` now validates a caller file by `fops->open == drm_open` and
`private_data->filp == file`, then passes that `drm_file*` to
`drm_gem_object_lookup`, calls
`ndp_drm_gem_phyical_addr_device(obj)` and
`drm_gem_object_unreference_unlocked(obj)` with the original
fd ref/fput handling. Module md5 `7f356f0e7354144fb020cbcb49fa0872`
(0x200 layout, patched relocs e8/1e8, exact vermagic, no `__versions`;
built against the existing tree config without changing any config
option).

On-TV result (stock TV, temporary `/buffer/oa-ktest` staging,
md5-verified in a separate connection, removed afterwards):
`insmod oa-dummap.ko` rc=0 (`open=8040ddc4`); probe opened
`/dev/oa-dummap` + `/dev/dri/card0`, non-master 32×32 CREATE_DUMB
returned handle=1 pitch=128 size=4096, `OA_DUMMAP_IOC_PHYS` rc=0
`phys=2c0a0000`, `/dev/oa-dummap` mmap of that physical range readback
0 mismatches, non-DRM fd rejected EINVAL (errno 22), bogus handle
ENOENT (errno 2), DESTROY_DUMB rc=0; `rmmod` rc=0, zero oopses, stock
PIDs (Aurora 2222/1773, priv 1666) and uptime unchanged, staging
removed.

### All six modules load/unload verified (2026-12-15)

After the `oa-dummap` fix, all six built modules were staged together
(md5 verified in a separate connection) and exercised one at a time
with safe parameters/probes; kernel module names use underscores in
`/proc/modules`:

| module (md5) | load / safe check | unload |
|---|---|---|
| `oa-peekpoke` (`b9a5db1e…`) | mode=1 amode=1 delta=0x7d800000 addr=0x30000000 count=4; Live; r0=65519 | rmmod rc=0 |
| `oa-scan` (`67944204…`) | amode=1 base=0x30000000 delta=0x7d800000 bytes=0x1000 mask=0 thresh=1; dense 30000000-30001000, done ranges=1 | rmmod rc=0 |
| `oa-trace` (`682eb01d…`) | mode=0 interval_ms=50 max_samples=1; regs ioremap ok, poll done after 1 sample | rmmod rc=0, exit samples=1 setfb=0 kerdp=0 |
| `oa-drmmaster` (`8bc0345a…`) | mode=0 report; ndp-drm.0 drvdata=80a31808 master(+0x2c)=NULL, drv+0x00..0x30 printed | rmmod rc=0 |
| `oa-dummap` (`7f356f0e…`) | load + `/dev/oa-dummap`; probe: handle=1 -> phys=2c0a0000, phys mmap readback 0 mismatches, non-DRM fd EINVAL, bad handle ENOENT, DESTROY_DUMB | rmmod rc=0, dev gone |
| `oa-viu` (`4d426e70…`) | load + `/dev/oa-viu`; oa-viuctl info/conn/desc 0 read-only probes correct | rmmod rc=0, dev gone |

Every `insmod` returned rc=0 and appeared `Live` in `/proc/modules`;
every `rmmod` returned rc=0. `dmesg` oops count stayed 0, Aurora PIDs
2222/1773 and priv 1666 stayed unchanged, uptime was continuous
(19:29:37–19:30:24), all `oa_*` modules were unloaded and
`/buffer/oa-ktest` was removed afterwards (rechecked 19:30:39). No
kernel config options were changed.

## TV state at close

The kernel-module check below restored stock (Aurora 2222/1773, priv
1666, no `oa_*` modules, `/buffer/oa-ktest` removed). That close is not
the later full takeover. Kernel module load/unload of `oa-viu` and
`oa-dummap` was verified then, including `oa-dummap` valid-handle PHYS
+ phys mmap. The full `/proc/kallsyms` scan issue with loaded modules
remains open.

## HDMI switch index under the runtime takeover

`_ndp_hdmi_switch_vidioc_s_input` @ `0x7ac` (`VIDIOC_S_INPUT`
`0xc0045627`) stores kernel source id 12 for an index outside 1..3, and
`CSWTCH.112` = {13, 14, 15} for indexes 1..3, at
`ndp_SRC_ConnectInfo+0x20`. Index 3 is id 15 (`0x0f`). Aurora table A
uses id 3 for both HDMI1 and HDMI2, so both used to leave `+0x20` at
`0x0f`. A first pass sent indexes 0/1/2 for types 17/18/19 (kernel ids
12/13/14). `oa-viuctl conn` read `+0x20` `0000000c` / `0000000d` /
`0000000e`. The panel then showed the HDMI2 device on the HDMI1
control (index 0). Index 3 remains the HDMI1 picture. Types 17/18
now select indexes 3/0. VPLT `0x4c4` still sends table A.
`oa_dummap` was `Loading` and was left alone. Details:
FULL-TAKEOVER-2026-12-15.

2026-12-16 addendum: the bars after the 3/0 switch are a fetch
race, not the port map — the fetch returns the previous port's
htotal/vtotal (4400x2250 from the 2160p host) for the first
latch on a new port, and the kernel builds that port's modeinfo
from it. `mod_source` now zeroes desc words 2..8 before
`Set_DPSource` (manual zero-desc latch verified on the glass:
Deck full-screen, correct geometry, green tint remains as the
step-2 PQ item). A poisoned modeinfo clears only on reboot;
the set was rebooted to stock at pause, fresh-boot select
verification pending.

## Corrected source mapping + HDMI front-end config (2026-12-16)

The earlier paragraph mixed the external ICE video device with the
internal PLAT_VIU source type. Stock `ICE_VideoSelectSource` @
`0x7d5a34` maps the external video device through the 16-byte row
table at `0x12d7244` (default column; selector global `0x1796a2c`,
written by `ICE_HardwareInit`: 0 default, 1 `Profile_IsHDMISwapped()`,
2 `Profile_BoardType()==12`):
HDMI1 (17)->17, HDMI2 (18)->14, HDMI3 (19)->15, HDMI4 (22)->16,
YPbPr (20)->10, VGA (16)->19, BACK AV (15)->4, DTV (8)->0.
The internal type then indexes aurora table A `0x013b9e78`:
14->0, 15->1, 16->2, 17->3 for `Hal_Vin_SelectInput` on
`/dev/video28` and VPLT `0x4c4`. That is why table A has 3 for both
17 and 18 — stock never passes 18 to the VIN slot.

Kernel VPLT `0xc0245604` cmd `0x4c4` dispatch: `(0x4c4-0x100)>>6=15`
-> 0x605460 -> sub-index 3 -> `PLAT_VIU_SetSRC_Type_Index` at
0x605980/0x5fa730. `Hal_Video_Vpltio_SendCmd` packs w0=cmd,w1=r2,
w2=r3,w3..w7=stack,w8=r1; the handler get_user_4's `*w1` and `*w2`
separately, so stock passes `&tableA[type]` and `&tableB[type]`
(two pointers, not one `{A,B}` buffer). Our old `r3=0` was fixed.

Stock also calls `DEV_SRC_ConfigFrontEndDevice` @ `0x8fc6e0` for
HDMI internal types 0x0e..0x11 (ports 0..3) before
`PLAT_VIU_ChangeInput`: `NDAL_VideoExt_Set_HDMI_ClrRatioScramble(port)`,
`DEV_GPIO_GetDescription(0xcc+port)` (HDMI_HOTPLUG_1..4 = ids
204..207, pins 274..277, active-low), `PLAT_VIN_SetHDMIExtraCtrl(8,&port)`
(-> `NDAL_VideoExt_SetHDMIExtraCtrl`), set HPD inactive (high),
`PLAT_VIN_SetHDMIClkByPort(port,1)` (-> `NDAL_VideoExt_SetHDMIRXCLK`),
500 ms, set HPD active (low). MHL CD_SENSE high skips port 0 (absent
on this TV). `mod_source` now performs this sequence through the HAL
seam and `dev_gpio`. Without it, changing the TMDS mux left the new
source un-locked until a manual DPMS toggle/replug; with it, selects
re-handshake automatically.

On-TV 2026-12-16: type 17 -> conn +0x20=0x0f, mux word
(`aHDMI_PortReg+0x54` pointer -> +0xa4, read with oa-peekpoke) bits0..2=3,
log `Toggle HDMI4 HPD Successfully`, RX status ready=1, input capture =
Deck YouTube; type 18 -> conn +0x20=0x0c, mux bits0..2=0, `Toggle HDMI1
HPD Successfully`, RX ready=1, input capture = host lock screen.
Both switch back and forth without manual intervention. Owner
confirmed the HDMI1 source shows on the panel; green tint remains
open. `check-source-path` and `check-source-fake-ipc` pass.

## HDMI colour CSC fix (2026-12-16)

The green tint was the missing stock PQ input-CSC setup. Stock
`ice_PQ_RestoreToDefault` @0x7766bc runs `PLAT_PQ_SHELL_SetHdmiPC(path,1)`
and `PLAT_PQ_SHELL_SetIPCSC(path)`; kernel `PLAT_PQIF_SetVIDSetupIPCSC`
@0x258498 calls `VPL_SHL_SetCSCmode` and `PLAT_PQ_Mpfw_FuncCmdHandle`.
VPLT cmd 0x153 (`_VPLT_IOC_TYPE_SCLR_CmdHandler` @0x600c1c) calls
`VPL_SCLR_SetCSCmodeHDR(path, mode)` -> `DRV_SCLR_SetColorConversion`.
Live sweep: mode 1 = RGB full range (correct colours), mode 2 = RGB
limited (crushed blacks), mode 0/3/4 = green. `mod_source` now sends
VPLT 0x153 path=0 mode=1 on HDMI connect (viu 14..17). Verified after
resetting CSC to green: select 17 -> log `source: HDMI CSC path 0 mode
1`, CaptureFrame RGB mean [53.3,44.1,39.8] (green [36.1,133.5,24.2]);
select 18 -> [7.1,58.1,135.3]; switches preserve good colour; owner
confirmed HDMI1 colours correct. Extra-info kind=4 is zero even
standalone after RX lock (old `01 00...` observation was kind=1).
Follow-up: per-source CSC for YUV/limited HDMI and non-HDMI sources.
