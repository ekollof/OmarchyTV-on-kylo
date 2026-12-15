# Mockable qemu firmware harness (oa-mockdev + oa-nambroker)

Status: current
Last verified: 2026-12-15
Evidence class: firmware (Ghidra: ntkndpcodec.ko, libomxnvtvideodec.so,
libgstreamer-1.0.so.0, ntkndpdrm.ko, ntkdriver_nondovi.ko, libgstomx.so,
libnam/libnpc, libNDAL3.so, libdrm.so.2, libfusion-1.7.so.1,
aurora.elf) + qemu (ARM binaries on TV userland) + host + on-TV
read-only probe (SysV shm dump, 2026-12-14).

## What it is

`openaurora/tools/qemu-firmware-harness.py` runs the vendor firmware
stack offline under qemu-arm-static against mocks implemented from
recovered kernel/driver contracts (firmware-first; no guessing):

- `oa-mockdev` (LD_PRELOAD): `/dev/video10` MFC queue + descriptor
  fill, `/dev/dri/card0` plane ioctls, `/dev/fb0/1/2` memfd
  framebuffers. Contracts from `ntkndpcodec.ko` (`vidioc_dqbuf`,
  `ndp_mfc_fill_v4l2_drm`, `ndp_mfc_update_control_cb.part.5`,
  `vidioc_subscribe_event`) and `libomxnvtvideodec.so` `vdec_v4l2_*`
  wrappers (new Ghidra projects `ghidra_codec`, `ghidra_omxdec`,
  `ghidra_gstcore`, `ghidra_appmgrbin` in artifacts/workbench).
- `oa-nambroker`: NAM manager wire server (see NAM-REPLACEMENT).

## Stage results (2026-12-15 later run, harness rc=0, 15/15 PASS)

Update 2026-12-15 (full-set takeover preparation): added broker BWL
wire host/ARM stages, vendor libnpc `network_bwl` client vs ARM broker,
and the full-set jail takeover stage (fake stock fleet + real
oa-nambroker NAM+BWL, oa-dial HTTP, own keepalive; stock survivor
checks, DIAL/BWL probes, dwell and restore cleanup). See
[FULL-TAKEOVER-2026-12-15](FULL-TAKEOVER-2026-12-15.md).

| stage | result |
|---|---|
| mockdev probe (host + ARM/qemu) | PASS |
| nambroker fake wire client (host + ARM) | PASS |
| vendor libnam client vs broker (join/sendCommand/exit rc=0) | PASS |
| vendor libnpc `network_bwl` client vs broker (init/up/scan/present/connect/credential/disconnect) | PASS |
| broker BWL wire client (host + ARM) | PASS |
| gst-omx decode to EOS under mockdev (165-frame Eyes Wide clip, desc seq 164) | PASS |
| oa-introplay pad-probe replay under mock (165 frames, 165 DP_SOURCE, unmute ok) | PASS |
| nvtvideosink under mock (166 DP_SOURCE, EOS) | PASS |
| sim_display stack in jail sysroot (`qemu-omarchy-drive --expect-intro`, real `oa-introplay` + `oa-mockdev`, `display` v2) | PASS |
| Omarchy UI intro (jail env: boot skip -> 165 DP_SOURCE transparent canvas -> EOS status=0 -> opaque still; 22/24 frames) | PASS |
| full-set takeover offline (jail sysroot: fake stock fleet + real ARM oa-nambroker/oa-dial + keepalive; stock killed except access/network keep list, NAM/BWL/DIAL probes, dwell, restore) | PASS |
| aurora.elf deep init (PLAT/PQ/audio/NAM + Fusion + DirectFB/TDGA/Mali/SaWMan, alive at timeout) | PASS (TDGA layer-config limit, below) |

The original 2026-12-14 harness run used the old 420/421-frame placeholder
clip and had XFAILs later resolved/folded into the stages above; the
2026-12-15 clip is the upstream Eyes Wide intro converted to Annex-B
H.264 (165 frames/5.5 s, see WP-INTRO-VIDEO). Current logs:
`artifacts/analysis/qemu-firmware-harness/2026-12-15/` (including
`ui-intro/last.png`, `omarchy-intro.log`, `sim-display.log`).

Two sysroot variants (`ensure_sysroot(variant)`):
`stock` = pristine vendor rootfs + apdat /conf scratch (no
jailbreak artifacts; all pre-existing stages run here);
`jail` = stock + current-TV overlay (`/conf/oa_safe`,
`/conf/coredumpnoreset`, `/buffer/oa-acc24/acceptance-replacement`
bundle copy incl. `oa-nambroker`, wdtctl stub) for offline UI
intro and takeover tests. `stage_sim_display` and
`stage_omarchy_intro` run the real Omarchy UI in the jail root;
`stage_takeover` runs fake init/appmgr/omi/
aurora processes (`oa-takeover-stubs.c`) under the jail root and
executes the real `takeover-full.sh` start/restore: omi killed,
appmgr frozen (state T verified), broker binds NAM (vendor
libnam client joins), stack supervisor stub starts; restore
kills broker, SIGKILLs appmgr, init stub respawns it (new pid)
and omi; vendor client re-joins the respawned appmgr.
Qemu-user quirks worked around in-stage (documented in code):
chdir/mkdir paths are not sysroot-translated (relative script
invocation + mkdir/pidof shell-function shims, bundle copied
not symlinked, pre-created redirect targets, ELF wdtctl stub,
QEMU_LD_PREFIX for nested exec). The replacement stack itself
is stubbed in the staged bundle for this stage (the real UI stack is
covered by the sim_display and Omarchy UI intro stages above; both run
`qemu-omarchy-drive.py` with the jail sysroot, the latter exercising the
real `oa-introplay` + `oa-mockdev` wallpaper intro through boot skip,
transparent canvas, EOS and still repaint).

On-TV verification (2026-12-14, owner-authorized window):
staged the rebuilt bundle as /buffer/oa-acc25 (manifest rc=0,
hashes verified in a separate connection), ran takeover start:
stock aurora/omi killed, appmgr frozen (state T), broker bound
/tmp/.NPC.COM.NOVATEK.COMP.NAM, vendor libnam client
join/send/exit rc=0 against the broker (twice, incl. after a
15 s dwell with omi still dead), ui_omarchy presenting frames
with intro playing (unmute rc=0). Restore: broker killed,
appmgr SIGKILLed and respawned by init (new pid, state S),
omi respawned, supervisor exec'd stock aurora, vendor client
rc=0 against the real appmgr, per-app NAM socket rebound,
no broker/supervisor/our-stack leftovers, /conf/oa_safe
intact, oa_boot absent. Full cycle clean.

acc26/acc27 follow-up (2026-12-14, owner-watched): acc26 rebuilt the
acceptance bundle with openaurora-native.conf by mistake (no mono-font
keys; forced ui.omarchy.wallpaper=wallpaper broke intro asset
matching). Its restore also exposed a real defect: the SIGKILLed
appmgr never respawns — vendor run.sh sits in do_wait on its
memory-monitor loop and neither rc.local nor inittab respawns it, so
the acc25 "respawn" observation was a watchdog reboot in between;
stock aurora feeding the MCU watchdog also defeats a wdtctl arm
(uptime continued past set 10). Recovered with reboot -f. Fixes:
both confs corrected (native: mono keys, forced wallpaper key
removed; acceptance: own-app keys + app_launch autoload) and
takeover-full.sh restore now ends in reboot -f. acc27 (acceptance
conf, /buffer/oa-acc27): 19 vendor apps seeded hidden (log +
omarchy-state hidden 19), mono font in fb1 capture, Apps screen =
Show hidden (19) only (artifacts/analysis/omarchy-acc27-20261214/),
vendor client rc=0 vs broker, intro helper clean (380 frames, EOS
status=0, unmute rc=0) but panel BLACK during playback (owner) —
FR2IP scanout blocker unchanged. Restore reboot verified: fresh
stock boot (aurora 2217/1762, appmgr S, omi back, client rc=0).

Logs: `artifacts/analysis/qemu-firmware-harness/2026-12-14/`.

## MFC mock semantics (recovered)

- Queue model (`vidioc_dqbuf`): type2 = ES reclaim (`dq-es`, only
  after the frame was produced), type1 = frame dequeue (`dq-fb`,
  sequence = dev counter, buffer recycled); empty frame queue at
  input-EOS returns success with `flags |= 0x80000000` and index
  untouched (-1), subsequent calls -EIO. Component checks
  `index == -1` for this EOF buffer.
- Events (subscribe handler): type1 VIDEO_INFO (first: w/h at
  event+8/+12 → BufferFlag), type6 CAPTURE_DONE (frame ready;
  produced at DQEVENT delivery in the mock), type7 NOT_SUPPORT
  (seq byte 2..5 → vendor EventError codes 0x90000011..14 in
  gstomx — not used for frames). Poll must raise POLLPRI only
  while events are pending, else the component reprocesses a
  stale event in a spin loop.
- Descriptor (420B, `ndp_mfc_fill_v4l2_drm`): w/h at [3..6]/[0x11/12],
  strides [0x13/14], phys [0x1c..1e] (mock: memfd offsets
  0x70000000+idx*16MB), counter [0xc], cookie [0x66], tail magic
  0x1234abcd [0x68]; fetched via G_EXT_CTRLS 0xa40014 after DQBUF.
- Ctrl 0xa4001f queue entry: [0]=4, [2]=status (byte checked
  2..5), [7]@+28 = payload size (gstomx gates fill on it).
- Buffers are mmap-able on the video10 fd at desc phys offsets
  (component `mmap64(fd, phys&~0xfff)`), backed by a sparse memfd.

## Stage analyses

### gstomx push gate (resolved 2026-12-14)

Initial symptom: component dequeues all 421 frames and gstomx
logs `Finished frame: ok` ×421, yet filesink receives 0 bytes
and every frame is dropped by `gst_video_decoder_drop_frame`.
Localized to a single drop call site (return-address interposer:
fileoff 0x133b5 in libgstomx, the `dec+0x250 != 0` branch of
`gst_omx_video_dec_loop`). `dec+0x250` is cleared in
`gst_omx_component_handle_messages` only when a filled buffer
arrives with the OMX SyncFrame flag (nFlags & 0x20) — which the
component derives from descriptor keyflag `desc[0x1a]`. The mock
sent keyflag=0 always, so the gate never cleared. Fix: mock sets
`desc[0x1a]=1` on IDR cadence (seq%30==0, mirroring kernel fill
`bufinfo field==0`). Result: gstomx pushes 420×140B metadata
buffers (filesink 58800 bytes), introplay probe fires per frame
(421 counted, 420 DP_SOURCE commits at 3000fps pacing, unmute
rc=0, no ioctl errors).

### nvtvideosink NDAL3 init (resolved 2026-12-14)

Sink crashed in NDAL3 `render_drm_init` after acked ioctls. Root
causes, all firmware-recovered:

- Vendor libdrm `drm_mode_res` is ptrs-first (ptrs@+0..24,
  counts@+32..44, ids@+48..60) and `drmModeModeInfo` is 68B
  (u16 timings, name@+36); earlier counts@+16 layout made pass 2
  never issue. `MODE_GETENCODER` (0xa6) fields are
  id/crtc_id/possible_crtcs/possible_clones (crtc_id must be the
  real CRTC id or NDAL derefs NULL+0x39).
  `MODE_GETPLANERESOURCES` (0xb5): ptr@+0, count@+8 (swapped
  offsets corrupted libdrm's malloc pointer → tcmalloc abort in
  `drmFree`).
- `read_drm_share_mem` (libgstnvtsink): `shmget(0x1cd6, 440, 0666)`
  + unchecked `memcpy` from shmat — crashes when the segment is
  absent. On-TV read-only dump (owner-authorized probe) showed
  the privserver-published plane table: 48B entries
  `{plane_id, 26, 63}`, entry5 plane_id=55 (0x37). Mock ctor
  pre-creates the segment with those words.
- The sink then polls NAM service `COM.NVT.NPC.PQMGR` (codes
  1/7 acked 0 by the broker's `--extra-path` generic ack) and the
  privserver path; with those bound it prerolls, plays all 420
  frames (421 DP_SOURCE plane 0x37), EOS, rc=0.

### aurora.elf deep init (resolved to DirectFB/Fusion limit)

Aurora advanced from "hangs after banner" to full early init and
clean exit (rc=0, ~2 s), through: boot barriers
(`/tmp/change_permission_ready`, `/tmp/install_mali_ready`,
`/tmp/bootlogo_displayed`, `/tmp/ntkdriver_completed` — verified
present on TV; mock ctor creates them), `semaphore_appmgr`
posted by the mock ctor (appmgr normally posts it), PLAT_DRV
init (DRM/KMS via mock card0), audio mixer init (needs
`socket(AF_NETLINK, SOCK_RAW, 2)` — qemu/host returns
EPROTONOSUPPORT, mock interposes fake netlink fd; sendmsg
dropped), NIM create, PQMGR/PRIVSERVER NAM clients (broker
extra-path acks), OSD drv init (needs `ftok("/dev/ntksys",100)`
shm — mock interposes key + pre-creates segment; plane_type
property via MODE_OBJ_GETPROPERTIES 0xb9 / MODE_GETPROPERTY 0xaa,
value 0), PLAT_INI_Init sub-inits (demux needs `/dev/ntktspu` +
`/dev/ndp_hwmem` generic nodes; PQ shell, TVOUT, PQNPCSERVER,
CEC, Samba2, ROFIX/SPI-DB all tolerate mock failures), then
`eclipseStart` → DirectFB 1.7.1 init: system=fbdev found via
sysroot-materialized baked-prefix `.directfbrc`
(`/vendor/etc/mp/.directfbrc`: module-dir under
`/vendor/lib/dfb/directfb-1.7-1`), Fusion ENTER ioctl
`0x80100000` acked with world id 1 at struct+8.

Fusion/Mali/TDGA layers (resolved 2026-12-14, later):

- The pool mmap EINVAL was only the first fault; the SIGBUS
  after rounding was misaligned `STRD/LDRD` in libfusion
  (`fusion_enter` world struct at pool+0x3b): the TV kernel
  emulates alignment faults, qemu raises SIGBUS. Mock now
  installs a SIGBUS fixup handler emulating immediate-offset
  LDRD/STRD (Thumb+ARM) byte-wise, strips SIGBUS from thread
  signal masks (DirectFB threads block it → handler was never
  invoked), and chains app SIGBUS/SIGSEGV handlers (also adds a
  crash logger). Reproducers in /tmp/opencode/fusiontest*.c
  confirm each layer.
- Fusion ENTER #2 (0x80040008) returns the VA window base —
  mock returns 0x60000000 (reserved PROT_NONE in ctor so guest
  stacks cannot land inside and be replaced by pool mmaps).
  Pool allocation ioctls 0x400c0700 (id@+4, VA@+8 out),
  0x400c0701 (VA@+4), 0x40200003 acked with a 16MB-stride VA
  cache. Unaligned MAP_FIXED emulation in the mmap interposer
  (align down, size file, return exact hint) retained.
- Mali: `/dev/mali0` generic node + fstat presentation as
  S_IFCHR (libmali checks `(mode & 0xf000)==0x2000` via
  `__fxstat` PLT — interposed along with __xstat/__lxstat);
  its tracking-handle mmap goes through `mmap64` (interposed,
  aliased to mmap logic); DDK check needs GPUPROPERTIES
  (0x40108003) TLV blob with word0=0x7000, u16@+6=1, u16@+8=1
  (format/table recovered from libmali parser + DDK checker
  `FUN_4780abc8`). Base context then creates successfully.
- TDGA: layer buffers allocate (0x7E9000 = 1920x1080x4 ✓);
  card0 GEM memfd is sparse-sized 256MB (was 0 bytes → SIGBUS).
  NDAL GEM ioctls implemented from libNDAL3 `HAL_AllocBuffer`
  etc.: alloc 0x40 (phys@+8, handle@+12), map-off 0xb3, by-name
  0x0b, name 0x0a, free 0x09 — palette buffers now get real
  phys/IPC names. `NVTGA_OSD_SetRegion` succeeds (GET_LAYER_INFO
  0x8020c86c w/h state implemented in fb handler).
  Layer-config format root cause (found via TDGA's
  `nvtga_osd_convert_var_to_pixelformat`): it returns
  DSPF_ARGB (0x418c04) only for **BGRA** bitfields
  (red.offset=16, green.offset=8, blue.offset=0,
  transp.offset=24 — matching the TV's B,G,R,A fb bytes);
  our mock wrote RGBA bitfields, so conversion yielded 0.
  Mock FBIOGET_VSCREENINFO now writes BGRA bitfields;
  gdb capture confirms config pixelformat=0x418c04 and
  `dfb_layer_region_set_configuration`'s driver call
  succeeds (no more "Could not set primary region config"
  from that path). `PANEL_WIDTH/HEIGHT` env (TDGA
  InitScreen override, set in harness) fixes the
  screen-size print to 1920x1080.
  Resolution: slot+0x28 = NVTGA_OSD_TestRegion confirmed
  by `dfb_layers_register` dump; per-layer device_data
  fields at +0x40/+0x44 = smem_len/(yres_virtual/yres)
  were already correct. The actual failure was in
  `fusion_ref_stat`: libfusion copies the ioctl
  **return value** as the refcount (kernel path), and
  the mock acked 0 → `get_primary_region` saw count 0
  → "Temporarily unavailable". Mock fusion ref ioctls
  now maintain the count at +0x40 and STAT returns it.
  Result: `CoreLayerContext_GetPrimaryRegion -> 0`,
  SaWMan initializes both layers (1920x1080 RGB32/ARGB),
  **DirectFB/Main: Initialization End** — DirectFBCreate
  succeeds; aurora's main thread then blocks in a futex
  wait (event-loop idle, no input under harness).

Mock integration notes (all in `oa-mockdev`): generic
eventfd-backed nodes (`/dev/videoNN`≠10, `/dev/nvt/*`,
`/dev/ntktspu*`, `/dev/ndppq`, `/dev/ntkiic0`, `/dev/ntgpio`,
`/dev/i2c-*`, `/dev/ntksys`, `/dev/ntkvplt*`) with ack-0 ioctls
(VIDIOC_QUERYCAP filled); AF_NETLINK socket/bind/sendmsg/recvmsg
interposers; ftok interposer; mmap interposer (anonymous for
fusion/generic fds; trylock + no logging to avoid recursion via
fopen/malloc); ctor pre-creates barriers, semaphores
(unlink-first: stale semaphore value aborts `sem_post` on host),
sink shm (0x1cd6), ntksys shm.

## introplay fixes landed with the harness

- GstState enum is standard (jump table in
  `gst_element_state_get_name`): 3=PAUSED, 4=PLAYING. Helper now
  requests PLAYING (4); PAUSED flowed on TV only accidentally
  (preroll-only decode under qemu clock behaviour differs).
  Re-verify on TV at next reopened window.
- Pad-probe discrimination by probe-type bit (BUFFER=0x10 per
  `gst_pad_probe_info_get_buffer`) instead of GstBuffer GType
  compare (fragile across libgstreamer instances).
- Descriptor acquisition handles both native mode (word0 =
  descriptor pointer) and copy mode (word0 = small enum,
  descriptor at buffer start).
- Main context is iterated in the wait loop (pipeline clock /
  async state completion); libgstreamer dlopened by soname.

## Repro

`python3 openaurora/tools/qemu-firmware-harness.py` (~4 min).
Requires artifacts/workbench/rootfs extract + cross toolchain +
qemu-arm-static. TV is not touched.
