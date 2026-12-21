# Subsystems: recovered contracts and evidence

Each section is a starting point: the recovered contract, where it lives in the
replacement, and the report(s) with the full evidence. Addresses are virtual
unless marked section-relative. Read the report before reusing a claim.

## Boot init and recovery

**Chain (verified read-only):**

```text
kernel init=/init  ->  /etc/inittab ::sysinit:/etc/rc.local
  rc.local: mount_ramdisk, bootlogo/PreInit.ko, mount_ubifs
            ap1 -> /vendor2 ro, ap0 -> /vendor ro, apdat0 -> /conf rw,
            buffer -> /buffer rw, setup_network, /usr/script/startup.sh
  startup.sh -> /vendor/run.sh
  run.sh -> appmgr --applist=<nvt.app.ini | nvt.app.debug.ini>
  appmgr [idtv] -> /mtd_apexe/board/run_aurora.sh
  run_aurora.sh -> /conf/remotelf/aurora.elf if /conf/remote.txt (CIFS),
                   else /vendor/com.nvt.idtv/aurora.elf
```

- Bootlogo (BOOTSPLASH-FIRMWARE-2026-12-19): `nvt_bootlogo.sh`
  insmods PreInit.ko then runs `bootlogo`, whose args come from a
  kernel-held string via `/dev/ntklogo` ioctl 0x10 (built-in
  chrdev 255:0; argv ignored). The string's `-s 1048576` truncates
  the 1572864-byte mtd15 logo JPEG, so the firmware logo never
  displays on this set. Native boots are covered by `oa-splash`
  (private GEM + SETPLANE plane 60) from the hook instead.

- `/mtd_apexe/board` is a second mount of ap0 (same read-only squashfs as
  `/vendor`); `/mtd_rwarea` is a second mount of `/buffer`. Rootfs, `/vendor`
  and `/vendor2` are read-only; `/conf` (ubi13) and `/buffer` (ubi14) are the
  writable volumes.
- Shell tooling (SHELL-TOOLING-2026-12-17): vendor busybox
  1.29.3 has 343 applets (awk/sed/find/tar/hexdump/less/vi/
  lsof/wget-http/nc/ip/gdbserver; no curl/sqlite3/strace/
  tcpdump/jq/python). `/bin` is a 36 MB tmpfs copy we bind
  over (getty_neutralize keeps the symlink farm and swaps
  cttyhack for oa-idle); never replace vendor `/bin/busybox`.
  Static-musl gcc 11.2.1 builds work — optional toolbox of
  strace/sqlite3/curl under /buffer/openaurora/toolbox
  (ptrace available: sys_ptrace present, no Yama).
- Signed boot (SIGNED-BOOT-2026-12-17): BootROM→xboot→U-Boot 2016.07
  (legacy uImage, secure-boot command present) verifies per-image
  SHA-256 vhash from the TPS table (VTBL encrypted by master key;
  NAND primary, SPI backup via `nvt_vhash_backup_to_spi`); the kernel
  re-verifies xboot/uboot/secos/ker0/ker1/fs0/stbc (`nvt_vhash_check`,
  "VHASH: Quick check pass!") and UBI volumes against 3×RSA-2048
  signatures in `nvt_sign` via TEE (`get_signature_ubi` → SCM,
  failure = shutdown). No signing private key exists on the device
  (aurora PEMs are PolarSSL test artefacts; ota_keys.bin is public
  keys only). Kernel module signatures are NOT enforced
  (`sig_enforce=N`), and apdat0 is unsigned — the two surfaces the
  replacement already uses. Signed volumes/kernel/bootloader are
  never patched (owner constraint). kexec is unavailable:
  `sys_kexec_load`/`sys_kexec_file_load` are weak ENOSYS stubs
  (== `sys_ni_syscall` 0x800494b4 in /proc/kallsyms,
  CONFIG_KEXEC=n), so there is no warm-boot shortcut around
  the chain.
- The only writable program hook is the `/conf/remote.txt` CIFS path; the
  dwelf portal needs a missing `/vendor/data/nvt.app.dwelf.ini`.
- The installed local hook (`/conf/remotelf/aurora.elf`) gates native takeover
  on `/conf/oa_boot` + no `/conf/oa_safe`; its state files are `oa_boot`,
  `oa_safe`, `oa_fail`, `oa_try`, `oa_bootfail`, `oa_stage`, `oa_last_ok`.
  Boot logs are on `/buffer` (`tvhack-boot.log`, `openaurora-app.log`,
  `oa-boot-history.log`), so the apdat0 recovery does not erase them.
- MCU watchdog: `/proc/nvtstbcipc`, command `0xae` (`FIPC_set_watch_dog`); stock
  Aurora feeds it. `wdtctl set/disable` is the recovered lever; the replacement
  uses `oa-wdtfeed` + `oa-supervise --wdt-keep` for the staged cold path.
- Recovery: `/conf/coredumpnoreset` disables the crash-reset path; the tested
  USB pair rewrites only apdat0. Do not patch signed partitions or the
  bootloader.

**Cold hardware sequence** (instruction-verified; see
[COLD-START-SEQUENCE](../../artifacts/reports/COLD-START-SEQUENCE-2026-11-10.md)):

```text
ICE_HardwareInit @7551a0
  wait /tmp/ntkdriver_completed
  PLAT_DRV_INI_Init @89b6e4
    Hal_Audio_Protect_Init(0), Mixer_Ctrl_Init, Proxy_Init   (returns ignored)
    plat_common_init("DVIF")                                  (idempotent; byte src=1)
    Hal_Gpio_Init, Hal_Iic_Init, plat_vin_slot_init          (nonzero logged; continue)
    NDAL_VideoExt_OpenDevice(0,10)
  DEV_INI_Init @853a58                                       (each zero logged; continue)
    PCB layout 14, DEV_GPIO_Init, dev_src_init, DEV_PANEL_Init,
    DEV_NIM_Init, DEV_IIC_Init, DEV_AMP_Init, DEV_SPI_Init,
    DEV_SPI_Open(0), DEV_NIM_DTV_Init, DEV_MTD_Init
```

`mod_plat` implements the HAL half exactly (including the non-aborting
prelude). The `DEV_*` device half is not called: GPIO/IIC use the HAL,
`mod_panel` owns PWM/power, `mod_tuner` owns NIM/NIM-DTV, `mod_spi` owns the
SPI open, and source hotplug remain gated or missing. `DEV_AMP_ID`'s periodic
check is implemented in `common/amp_monitor.c` and wired into `mod_audio_amp`
behind default-off `audio_amp.monitor` (15 s/2.5 s timer, owner-worker I2C read
and retained-image compare with Init/Mute(0) recovery); opt-in
`audio_amp.monitor_vendor_returns=1` models the shipped
`_DEV_AMP_ReadIIC` nonzero-success/first-zero-retry convention while the
corrected 0-success path stays default. AMP-MONITOR records the evidence and
the live-read limit. Full vendor cold-start parity is not claimed; no UI is
cold-start evidence.

`openaurora-cold-hw.conf` + `stage-hw-profile.sh` provide the no-UI ladder
`hw0..hw4` (plat -> panel -> I2S MCLK -> SPI open -> NIM-DTV). The core's
`host.ready_after_autoload` writes the supervisor receipt only when every
autoload start succeeds. It is a host-tested sequence marker, not a hardware
acceptance.

Evidence: [COLD-START-STAGE-AUDIT](../../artifacts/reports/COLD-START-STAGE-AUDIT-2026-11-06.md),
[STAGED-COLD-BOOT-DESIGN](../../artifacts/reports/STAGED-COLD-BOOT-DESIGN-2026-11-09.md),
[BOOT-HOOK-COLD-ATTEMPT](../../artifacts/reports/BOOT-HOOK-COLD-ATTEMPT-2026-11-09.md),
[APP-MANAGER-ENTRY](../../artifacts/reports/APP-MANAGER-ENTRY-2026-11-07.md),
[APP-MANAGER-CONFIG](../../artifacts/reports/APP-MANAGER-CONFIG-2026-11-07.md),
[openaurora/docs/RECOVERY.md](../../openaurora/docs/RECOVERY.md).

## Display OSD DRM GPU

- OSD layers: `fb0` 1920×3240 (3 frames), `fb1` 1920×2160 (2×1080), stride
  7680, 32 bpp **BGRA**, pan 0,1080 on stock. Layers are OSD_NORMAL1/2/3 and
  OSD_CURSOR1/2; stock holds fb0–2, card0 and ntkgpu.
- OSD region ioctl: `0x8020c86c` reads 8×u32, `0x4020c86b` writes. Words
  `[2]/[3]` = source/window size, `[4]/[5]` = position, `[6]/[7]` =
  destination size. Stock: `[2,3]=1920,1080`, `[4,5]=0,0`,
  `[6,7]=3840,2160`. `NVTGA_OSD_SetRegion` (`libdirectfb_tdga.so` `0x152b8`)
  only writes `[2]/[3]`; a cold boot must program the destination itself (the
  2026-11-09 quadrant fix). `display.dst_width/dst_height` default 3840×2160.
- `FBIOPUT_VSCREENINFO` runs the vendor `SetPar`: `_ker_osd_fb_SetPar`
  `0x754ac`, `_ker_osd_fb_CheckVar` `0x754a8`, `gstOSDfbOps` `0x75494` in
  `ntkdriver_nondovi.ko`. `display.cold_init` repairs an invalid var;
  `display.osd_reinit` forces SetPar.
- MAU memory selection: `_IOR(0xc8,0xbd,uint32)`; primary vs alternate MAU.
- DRM/KMS: `Hal_Video_DrmInit(1)`; cold gate observed DRM card 13, fb 98,
  crtc 26, planes 40/54/55/56/59/60/61/62; VPLTIO command `0x302` (DVIF);
  `Hal_Video_Vpltio_Init/V4l2InfoInit/DrmShareMemCreate`. Boot-held master
  survives via inherited card0 fds (oa-closefd sweep); 4.9 fb_cmd2 has
  fb_id first; dumb SETPLANE works on plane 55 at dst=src=1920 (NDAL GEMs
  ENOSPC, dumb mmap EINVAL — fixed by `/dev/oa-dummap`: mmap offset = phys
  pfn with writecombine, `OA_DUMMAP_IOC_PHYS` resolves drm_fd+handle via
  `drm_gem_object_lookup(drm_file*,handle)` +
  `ndp_drm_gem_phyical_addr_device`; vendor file private_data is +0xb4
  and fops->open must equal drm_open; valid-handle PHYS + mmap verified
  on-TV 2026-12-15; mod_display uses it with fbdev fallback). VIU/DP latch state lives in
  `ndp_SRC_ConnectInfo` and is driven by kernel `NDP_ExtSrc_ChangeInput`;
  `/dev/oa-viu` (`oa-viu`, uapi `include/openaurora/oa_viu_uapi.h`)
  exposes connect info and direct kernel calls, `oa-viuctl` drives it.
  See SOURCE-LATCH-2026-12-15. `VIDIOC_S_INPUT` index 0 stores kernel
  source id 12; indexes 1..3 store 13..15
  (`_ndp_hdmi_switch_vidioc_s_input` @ `0x7ac`). HPD arguments are not
  this index. Panel check 2026-12-15: index 0 is the HDMI2 picture and
  index 3 (id 15) is 720x480 with zero totals and draws vertical
  bars. Types 17/18 select indexes 1/0 (ids 13/12). VPLT `0x4c4` still sends Aurora table A.
- EGL: display1, retained 4-byte uint16 width/height native window,
  `FRAMEBUFFER_2=/dev/fb1`, `MALI_MAU_SWITCH=0,0,0,0,0`; pbuffer readback is
  bottom-up premultiplied RGBA, native storage is BGRA. Cold profile uses
  `display.renderer=egl-comp` (2026-12-17): draw calls record quads and the
  Mali worker replays them into an FBO, then through the fullscreen
  transition quad (`oa_scene_gles_render_quads`); CPU scene present and
  `egl` texture-upload present remain fallbacks (`display.comp_cpu=1`
  forces CPU replay of the same command list). Owner-verified snappy;
  enables cheap per-quad animation later.

Evidence: [OSD-BUFFER-CONTRACT](../../artifacts/reports/OSD-BUFFER-CONTRACT-2026-10-31.md),
[OSD-KERNEL-INIT](../../artifacts/reports/OSD-KERNEL-INIT-2026-10-31.md),
[OSD-MAU-SELECTION](../../artifacts/reports/OSD-MAU-SELECTION-2026-10-31.md),
[COLD-DISPLAY-REPAIR](../../artifacts/reports/COLD-DISPLAY-REPAIR-2026-11-07.md),
[DISPLAY-RESUME-FRAME](../../artifacts/reports/DISPLAY-RESUME-FRAME-2026-11-06.md),
[EGL-WINDOW](../../artifacts/reports/EGL-WINDOW-2026-11-01.md).

## Panel TCON

- Stock power sequence values (read-only): panel-extra 30/580/220/30/100 ms,
  `+0x4a=0`; GPIO110 on=1, GPIO111 on=0; PWM108 channel0, high period 1000;
  TCON gate 0. `panel.power_on_start` replays the recovered sequence;
  `panel.standby`, `panel.start`, `panel.freq`, `panel.curve`, `panel.duty_max`
  are the exposed knobs. The stock Init mode byte is 1, so the off path sets
  PWM to `panel.off_pwm` (default 1000) **before** LVDS off, matching
  `DEV_PANEL_PowerSequence`; the timing halfwords at `0x019354b8..c0` are
  write-only. The GPIO 110/111 description copies are replaced by direct HAL
  pins for layout 14; other layout/TCON branches remain open.
- Backlight/TCON and the HAL error paths are separate from OSD/DRM ownership;
  a successful panel write is not visible-scanout proof.

Evidence: [PANEL-BACKLIGHT](../../artifacts/reports/PANEL-BACKLIGHT-2026-11-07.md),
[PANEL-TAKEOVER](../../artifacts/reports/PANEL-TAKEOVER-2026-10-31.md),
[PANEL-HAL-ERRORS](../../artifacts/reports/PANEL-HAL-ERRORS-2026-11-07.md),
[COLD-OSD-PANEL-GATE](../../artifacts/reports/COLD-OSD-PANEL-GATE-2026-11-09.md).

## Audio

- Vendor HAL lives in `libNDAL3.so` (`Hal_Audio_*`) and `libNDAL_EX.so`
  (`Hal_Audio_DualCmd`, PQ/EX). Recovered control ops used by the replacement:
  `0x11/0x40/0x1e` (AIN init), `0x37/0x4a` (VAUD init), `0x2e/0x3e` (101-entry
  AQ volume table), `0x2a` (PIP payload), `0x33` (decoder main volume),
  `0x3c/0x3d` (speaker mix gain 0x8000), `0x15/0x2b/0x2c/0x2d` (HP switch/DAC
  gains), plus `Hal_Audio_EasySelect/EasySet/KItem/SetControl/Send`.
- The main amplifier is **ESMT AD82587_D**, not AD82586C: I2C bus 3, address
  `0x34`, reset GPIO114, MCU mute GPIO208/STBC8, HP mute GPIO207/STBC7.
  Speaker gain, decoder volume and amp register volume are distinct scales.
  HP_Mute writes the normal level (1) for on and active (0) for off and
  ignores the GPIO result; the descriptor comes from the embedded DTB
  `func_pin_tbl` (AMP-BALANCE).
- AIN source table (56 entries), `AOUT` cache (612 B), `ICE_AudioStart`
  external branch, `audio.source` AIN/VAUD/AQ/AQuality/HP sequence, and the
  opt-in `audio.source.unmute` MM-path release are implemented in
  `mod_audio_source`. Cold-boot output routing (2026-12-17):
  `ICE_SoundControlSetSoundOutputMode` arms, SPDIF datatype EasySelect
  0x1b, dec0 full tab, SPDIF_OUT GPIO146 and the direct ALSA connect
  writes are implemented and owner-verified (TV speakers + SPDIF
  soundbar at cold boot); see AUDIO-COLD-SPDIF evidence below.
- `SetOPUGain` channel operands are `0..0x8000`; `GetOPUGain` remaps cached
  100 to 0x8000, so it cannot snapshot an exact rollback. AQ tables come from
  `/conf/AQ.bin` (101 entries, 1668-byte layout); the EQ/AVL post-params are
  partially recovered (`AQuality` send).

Evidence: [AUDIO-ROUTING](../../artifacts/reports/AUDIO-ROUTING-2026-11-01.md),
[AUDIO-VOLUME](../../artifacts/reports/AUDIO-VOLUME-2026-11-01.md),
[AUDIO-CURVE-MODULE](../../artifacts/reports/AUDIO-CURVE-MODULE-2026-11-01.md),
[AUDIO-GAIN-TRANSPORT](../../artifacts/reports/AUDIO-GAIN-TRANSPORT-2026-11-01.md),
[AUDIO-AMP-NATIVE](../../artifacts/reports/AUDIO-AMP-NATIVE-2026-11-04.md),
[AUDIO-AMP-PROFILE](../../artifacts/reports/AUDIO-AMP-PROFILE-2026-11-04.md),
[AUDIO-SOURCE-SERVICE](../../artifacts/reports/AUDIO-SOURCE-SERVICE-2026-11-09.md),
[AUDIO-COLD-SPDIF](../../artifacts/reports/AUDIO-COLD-SPDIF-2026-12-17.md),
[AUDIO-BROKER](../../artifacts/reports/AUDIO-BROKER-2026-11-01.md),
[AUDIO-NETLINK](../../artifacts/reports/AUDIO-NETLINK-2026-11-01.md).

## CEC

- Normal traffic is the private V4L2/kernel CEC path, not UART. The raw/VPL
  packet ABIs are 16-byte structs; the kernel copies 16 bytes to the VPL receive
  buffer even on rejected frames. Read CEC-TRANSPORT-CONTRACT before touching
  receive/filter/close.
- Authority: mirror word at physical `0xfc040200`; bit 1 clear means the
  replacement must fail closed. PreInit registers the cdev; the authority write
  path is not implemented (fail-closed).
- Owner model: blocking open/send/receive/close on a worker; 100 ms poll;
  policy/reply queue with a user TX ring (commit `b9269fc`); CEC 1.3a base +
  1.4 ARC/System Audio. The 2026-11-01 cache “LA8” was an array slot, not a
  proved wire LA: first-opener TX on 2026-11-12 NACKed LA8 and ACKed LA4 plus
  broadcast. LA4 accepted an LA0/PA 0.0.0.0 announcement, a poll and 83/46/8f
  but sent no reply. CEC-ASYNC/REPLY-QUEUE/QUIESCE cover the ownership and
  reload gates; CEC-MODULE-TRANSPORT adds the injectable raw-device/authority
  seam and a host fake; CEC-FIRST-OPENER records the boot-order/TX path.
- Routing/power status: 0x82 Active Source is implemented behind
  `cec.active_source` by PA top nibble (HDMI1..4; `cec_active.cjs`); the stock
  path `selectSource` uses CEC logical addresses. The
  `NovoCECController::handleCECMessage` 0x9D path returns
  unless the TV is in the standby transition, but the separate
  `SvgAppCECEventsListener` handles 0x9D by posting `UIKeyPressMessage(597)`;
  0x36 Standby is accepted from the tracked active source or a sender
  whose learned PA (0x84/0x82/0x9d operands) maps to the displayed HDMI
  input — the Deck dock's directed `0x9d`+`0x36` suspend pair is
  verified live on the cold stack (TV RAM suspend; CEC wake arm IPC
  0xa6 returns `-2`, so wake stays remote/WoL). The owner's 2026-11-12
  Deck suspend/resume test left
  the TV on at a tuner input on sleep; this is CEC `0x9D Inactive Source`:
  `SvgAppCECEventsListener` posts `UIKeyPressMessage(597)`, and the UI selects
  DTV/tuner (`ICE_VideoSelectSource` source 8 →
  `TunerManager::selectServiceForDisplay(1)`). The VIU lost-signal/ICE_VideoHide
  lines follow the source change. The external-interface disconnect policy is
  the cable-unplug fallback in SOURCE-LOSS-FALLBACK. Resume-to-HDMI1 is
  consistent with 0x82/video ready. `mod_cec` routes broadcast 0x9D behind
  `cec.inactive_fallback` and 0x82 behind `cec.active_source`; 0x36 is behind
  `cec.standby` and accepted from the tracked active source or a
  PA-learned sender on the displayed HDMI input (`cec_standby.cjs`).
  Identity queries are behind `cec.identity`
  (0x83 -> 0x84, 0x85 -> 0x82 while tuner-owned; `cec_identity.cjs`).
  Power-status queries are behind `cec.power_status` (0x8F -> 0x90 "on",
  0x90 logged; `cec_power_status.cjs`). 0x80 Routing Change follows only a
  matching old active PA and selects the new PA's HDMI input behind
  `cec.active_source` (`cec_routing.cjs`). OSD names are behind
  `cec.identity` (0x46 -> 0x47 configured name, 0x47 logged;
  `cec_osd_name.cjs`). One-touch 0x04/0x0D selects the 0x84 device PA's HDMI
  input behind `cec.active_source` (`cec_image_view.cjs`). Active-source 0x44
  0x41..0x43 volume/mute is behind `cec.rcp` and uses `OA_SVC_AUDIO`;
  0x00..0x04/0x0D map to RC ids 53/20/19/21/22/10 as key events, and 0x45
  releases are logged. Other user-control codes are not forwarded
  (`cec_rcp.cjs`, `cec_rcp_keys.cjs`).

Evidence: [CEC-TRANSPORT-CONTRACT](../../artifacts/reports/CEC-TRANSPORT-CONTRACT-2026-10-31.md),
[CEC-OWNERSHIP](../../artifacts/reports/CEC-OWNERSHIP-2026-11-01.md),
[CEC-LIVE](../../artifacts/reports/CEC-LIVE-2026-11-01.md),
[CEC-SPEC](../../artifacts/reports/CEC-SPEC-2026-10-30.md),
[CEC-SPEC-VS-AURORA](../../artifacts/reports/CEC-SPEC-VS-AURORA-2026-10-30.md),
[CEC-AUDIO-CONTRACT](../../artifacts/reports/CEC-AUDIO-CONTRACT-2026-10-31.md),
[CEC-MODULE-TRANSPORT](../../artifacts/reports/CEC-MODULE-TRANSPORT-2026-11-09.md),
[CEC-FIRST-OPENER](../../artifacts/reports/CEC-FIRST-OPENER-2026-11-12.md).

## Source VIN V4L2

- HDMI receiver mode inventory, advertised HDMI2 modes and native scaler
  coverage are in [HDMI-MODE-AUDIT](../../artifacts/reports/HDMI-MODE-AUDIT-2026-12-21.md).

- `ICE_DeviceSource` table (56 entries) maps source → AIN device. External
  video types 15..22 map to audio devices (`15→0x23`, `16/20→0x29`,
  `17→0x25`, `18→0x26`, `19→0x27`, `22→0x28`).
- Connect path: per-type `Open(0/1/3+2/4)`, VPLT `0x4c4`, V4L2Info/FdCommon,
  `plat_drm_get/connect_dpsource`, `NDAL_VideoExt_OpenDevice`, and the
  `Hal_Audio_EasySelect` companion. `source.enable=0` gates the whole path;
  the replace-source probe fails fast when vendor DRM is not initialized.
- Source type mapping recovered 2026-12-16: `ICE_VideoSelectSource` @
  `0x7d5a34` maps ICE external video device -> internal PLAT_VIU source
  type via table `0x12d7244` default column (HDMI1 17→17, HDMI2 18→14,
  HDMI3 19→15, HDMI4 22→16, YPbPr 20→10, VGA 16→19, BACK AV 15→4,
  DTV 8→0); the internal type indexes table A `0x013b9e78` (14→0, 15→1,
  16→2, 17→3) for `/dev/video28` `VIDIOC_S_INPUT` (`0xc0045627`) ->
  kernel source ids 12..15 in `ndp_SRC_ConnectInfo+0x20`.
  `Hal_Video_Vpltio_SendCmd(0x4c4,...)` is kernel
  `PLAT_VIU_SetSRC_Type_Index(A,B)` with two user pointers (`&A`,`&B`).
  Stock also runs `DEV_SRC_ConfigFrontEndDevice` @ `0x8fc6e0` on HDMI
  select: clear ratio/scramble, extra ctrl 8=port, HPD inactive via
  `HDMI_HOTPLUG_1..4` (ids 204..207, pins 274..277 active-low) STBC GPIO,
  `NDAL_VideoExt_SetHDMIRXCLK(port,1)`, 500 ms, HPD active. On-TV
  2026-12-16: 17→conn `0x0f`, mux bits=3, Deck capture; 18→conn `0x0c`,
  mux bits=0, host capture; owner confirmed HDMI1 panel.
- HDMI colour CSC recovered 2026-12-16: stock `ice_PQ_RestoreToDefault`
  @`0x7766bc` runs `PLAT_PQ_SHELL_SetHdmiPC(path,1)` and
  `PLAT_PQ_SHELL_SetIPCSC(path)` → kernel `PLAT_PQIF_SetVIDSetupIPCSC`
  @`0x258498` (`VPL_SHL_SetCSCmode` + MPFW command). VPLT `0x153`
  (`_VPLT_IOC_TYPE_SCLR_CmdHandler` @`0x600c1c`) exposes
  `VPL_SCLR_SetCSCmodeHDR(path,mode)` → `DRV_SCLR_SetColorConversion`.
  Takeover's omitted PQ restore left the wrong default CSC (green tint;
  deterministic per-pixel, not YUV422/420 packing). `mod_source` now
  sends VPLT `0x153` path 0 mode 1 (RGB full range) on HDMI connects
  (viu 14..17). On-TV: reset CSC to green mode 0 → select 17 logs
  `HDMI CSC path 0 mode 1`, frame RGB mean `[53.3,44.1,39.8]` (was
  `[36.1,133.5,24.2]`); select 18 → `[7.1,58.1,135.3]`; owner confirms
  HDMI1 colours correct. Mode 2 is limited-range/crushed blacks.
  Extra-info kind 4 is zero even standalone after lock (old
  `01 00...` was kind 1). See FULL-TAKEOVER/SOURCE-LATCH 2026-12-15
  addenda.
- HDMI guard/events, switch bars and CSC-on-show recovered 2026-12-16
  (SOURCE-EVENTS-2026-12-16): `ICE_VideoSelectSource` runs
  `DEV_SRC_ConfigFrontEndDevice` only on the bIsSTRON / 0x175d5c0 /
  extra-info-0x0e-byte2 guard; `_ice_CheckHdmiPlugStatus` (1500 ms then
  30 ms) calls `DEV_SRC_HDMIHotPlugCtrl` on an active-match 0→1 ident
  transition (args 0..3 = pins 203,202,200,201 — older 200,201,202 order
  corrected). Switch bars were the unlocked VIU showing garbage:
  `mod_source` hides plane 55 via `Hal_Video_Drm_Set_Mute` ioctl
  `0xc00c6455` on HDMI select, polls VIN ready every 50 ms, unhides after
  two ready ticks, and reapplies VPLT `0x153` mode 1 at show (connect-only
  CSC regressed green after a mode-detect lock). Bounded recovery: HPD
  retry at ~4 s hidden-no-lock, fail-open show at ~12 s latched until
  signal returns or a new select (no permanent black/blink loop).
  On-TV 17↔18: black
  through unlock, then balanced colour, no bars.
- HDCP/EDID bringup gap 2026-12-17 (HDCP-1080P-CAP): kernel
  HDCP22 auth completes and OTP HDCP_READY=1, but stock
  HardwareInit also loads the SPI 0x20400 key blob
  (`_ice_hdcp_init` → ExtraCtrl 9 / SetHDMI_HDCPKey) and
  derives+syncs SRAM EDID (`setVSVDB2RegularEDID` @0x778b00:
  remove 12B tag-7 block, insert HDR/HDR10+ blocks, ROFIX
  writeback, SetEdidProtocol(0), SyncMcuDB) — neither is
  replicated in cold bringup. Shipped 0x20d00 EDID copies
  lack the HF-VSDB (OUI d85dc4, 600MHz/SCDC) that 0x20c00
  copies carry. YouTube >1080p loss is the suspected
  symptom (keys/cert or served-EDID); A/B test pending.
- HDR receive 2026-12-17 (PICTURE-UI addenda): EDID ST2084 bit
  patched in SPI profile (permanent gated `plat.edid_hdr`
  bringup patch, idempotent); RX-edge desc refetch + HDRInfo
  apply + full PQF/PCF tail (VD/OffsetGain/NR/sharpness/
  white-black/DC/WB/DisplayInfo/HDRPara from runtime
  /conf/PQF.bin + PCF.pcf parsing) with `SetHDRMode(4)`
  renders colour. Non-HDMI switches reset PQ state
  (`pq_sdr_reset`) so HDR cannot bleed inputs; scaler
  relatch on format/size changes via reconnect. WB
  payload words are 20-25 (0-5 zero gains = black).
- `plat_vin_slot_init` is pure data (7 slots, defaults `{0,7,7,1,1,0,4,0,0}`
  plus `{7,0,25}`); `mod_source` drives slot 0 through `Hal_Vin_*`.
- External-interface disconnect fallback: navigator
  `handleExternalInterfaceDisconnected` @ `0xfb32f0` →
  `InputManager::handleExternalSourceDisconnected` @ `0xfb1fbc`. It matches the
  disconnected video group and selects the saved tuner service `this+0x90`
  (`requestSelectServiceForDisplay` @ `0xfb19f0`) or the previous external
  source `this+0x94` (`requestSelectExtSource` @ `0xfb1c50`). A pure policy
  helper (`common/source_loss.c`, `check-source-loss`) is tested but not wired.
  This is the **cable-unplug** policy. The Deck-sleep switch is CEC `0x9D
  Inactive Source`: `SvgAppCECEventsListener` posts `UIKeyPressMessage(597)`;
  the UI selects DTV/tuner (`ICE_VideoSelectSource` source 8 →
  `TunerManager::selectServiceForDisplay(1)`). The VIU lost-signal/ICE_VideoHide
  lines follow the source change. Stock provider entry: `AitHub` → `NEBULA_Register...` → `NEBULA_Handle...` →
  Nebula navigator; kernel status carrier `ndp_SRC_ConnectInfo` /
  `NDP_ExtSrc_Get/SetConnectInfo`. V4L2 event `0xc000001` on `/dev/video21` is
  a scaler update (source type `[0..3]`, `UpdateSCLR arg==6` at `[4]`,
  `VidSetting+0x0c` at `[5]`, `VidSetting+0x86` at `[6..7]`), not source loss;
  the decoder/adapter and the HPD model (`common/source_hpd.c`,
  HDMI1=pin203/byte0, level1=connected) are tested. HPD stayed high through Deck
  suspend. `Hal_Vin_GetHdmiStatus`/`0xa00967` works on `video21` (ignore the
  kernel `error_idx` sentinel) and captured `w0=1` active, `w0=0/5` during
  suspend, back to `1`; `source.video_status()` v2 behind `source.vin_status`
  exposes ready/lost (`check-source-vin`, fake-module `source_path`) and does
  not select a tuner. It is a no-signal detector, not the sleep trigger.
  `common/tuner_view.c` + `check-tuner-view` cover the recovered
  `TunerManager` view position→handle mapping
  (`(this+0x1c)->vtable+0x54`). The source service's gated
  `inactive_source(position)` v3 (`source.inactive_fallback`) resolves
  `OA_SVC_CHANNELS` or the stored `OA_SVC_SERVICE_LIST` fallback, connects DTV
  and calls `OA_SVC_TUNER.select(handle)`; `source_path` fake-service tests
  cover the runtime/stored order/gates. `mod_cec` routes broadcast 0x9D behind
  `cec.inactive_fallback` (`cec_inactive.cjs` covers both paths). 2026-11-16:
  the full `requestServiceSelectForDisplayInternal` @ `0xf771e0`
  mute/decoder/hide/show/authorization contract is recovered and modeled as a
  pure injected-effects helper `common/tuner_select.c`
  (`check-tuner-select`: gates, result-0-or-4 pre-mute gate with the
  cached-result/country split, ordered effects, post-select unmute/show,
  non-display path and deferral). 2026-11-16: a pure replacement EASI
  effect-state backend `common/easi_effects.c` consumes the model, emits the
  17 effects in firmware order and tracks mute/decoder/hide/show state; it is
  wired into `mod_source` as `OA_SVC_TUNER_SELECT` behind default-off
  `source.tuner_select_effects` (`check-easi-effects`, fake-service
  `source_path`). A real consumer `common/easi_sink.c` dispatches the emitted
  effects behind default-off `source.tuner_select_sink` (`check-easi-sink`,
  fake-service `source_path`): mute drives the HAL-backed speaker mute,
  other effects are counted unsupported. The mute mapping is a replacement
  policy (not proved firmware equivalence) and conflicts with mod_audio's
  CEC-SAM policy. A real video hide/show backend `common/video_mute.c` models
  the recovered `plat_drm_set_mute` @ `0x92cec8` chain (libNDAL3 Hal_Video_*
  calls, DRM ioctl `0xc00c6455`, main path 0) behind default-off
  `source.video_mute` (`check-video-mute`, fake-service `source_path`); it is
  not scanout proof. `common/effect_worker.c` now moves mute and DRM mute calls
  off the loop (bounded FIFO, loop-side service resolution, queued-not-applied
  status, collected completions; `check-effect-worker`, fake-service
  `source_path`); the copied set_mute pointer still needs TV acceptance, while
  `check-tuner-select-ipc` proves host reload/stop/unload and queued/completed
  effects over the control socket. Decoder-select is a state setter
  (`EASIControlTask::selectVideoDecoder` @ `0x98d37c`), not a HAL effect.
  Decoder/scart/SPDIF/headphone/teletext/subtitles backends and on-TV
  acceptance (TV in use) remain open. Do not substitute an always-switch-to-TV or HPD shortcut.
- A successful `change_input` emits `source/state` with the source type.
  `ui_vendor` maps it to the Bronlijst row, persists `m_current_source`, syncs
  the picture cards and repaints; `ui_omarchy` repaints. `common/source_map.c`
  + `check-source-map` cover the nine-row map; `source_path` asserts the event.

Evidence: [SOURCE-PATH](../../artifacts/reports/SOURCE-PATH-2026-11-09.md),
[SOURCE-LOSS-FALLBACK](../../artifacts/reports/SOURCE-LOSS-FALLBACK-2026-11-12.md),
[SOURCE-VIN](../../artifacts/reports/SOURCE-VIN-2026-11-06.md),
[SOURCES-CAPTURE](../../artifacts/reports/SOURCES-CAPTURE-2026-11-05.md),
[SOURCES-CEC](../../artifacts/reports/SOURCES-CEC-2026-10-30.md).

## Tuner NIM DTV

- ATV tables live in the TV's own `aurora.elf`; the option header records the
  region `0x017681c8`, length `0xab8`, CRC32 `0x93a05fff`
  (`include/openaurora/mxl661_atv.h`). NIM-DTV init requires the SPI stage and
  `tuner.hw_init=1`; `tuner.backend=hal` intentionally rejects `hw_init=0`
  with `-EACCES`.
- `tuner.pcb_layout=14`, `/conf/mb230_hwprofile.bin`, ATV analog scan,
  vendor-channel mode and `tuner.ts_path`/NDAL backend are the exposed knobs.
  SPI/NIM-DTV runs before tuner in the cold profile.

Evidence: [TUNER-BRINGUP](../../artifacts/reports/TUNER-BRINGUP-2026-11-06.md),
[TUNER-MXL661](../../artifacts/reports/TUNER-MXL661-2026-11-06.md),
[TUNER-NIM-MODULE](../../artifacts/reports/TUNER-NIM-MODULE-2026-11-05.md),
[TUNER-VENDOR-CHANNEL](../../artifacts/reports/TUNER-VENDOR-CHANNEL-2026-11-07.md),
[SPI-MTD-NIM-STAGE](../../artifacts/reports/SPI-MTD-NIM-STAGE-2026-11-06.md).

## GPIO I2C SPI

- GPIO function-name table: **208 entries, IDs 0..207**, `au8GPIOFuncName`
  `0x175f350`, `astPwmBasePin` `0x175f320`. The ioctl word 0 is the pin and
  word 1 the function id; `DEV_GPIO_GetDescription` returns `entry+8`, so
  descriptor[1] is the pin used by `DEV_PANEL_*`.
- The per-board pin/mode/normal/active values live in the embedded DTB's
  `func_pin_tbl` (NAND `0xac0040`, DTB MD5 `7cda0296…`). `func_pin_tbl` is
  authoritative offline: EARPHONE id 117 pin117 input normal-high/active-low
  and HDMI_HOTPLUG_1..4 pins 274..277 match live read-only queries. Parse with
  `openaurora/tools/re/dtb-func-pin.py`; do not call the live descriptor
  query when the same table answers the question.
- Read-only queries: `AMP-GPIO-QUERY` uses direct GET670d/670f on an
  already-open GPIO114. `Hal_Gpio_GetDirection` first issues 670a (marks the pin
  open) and ordinary `Hal_Gpio_Read` exports the pin first — neither is
  view-only. Do not initialize GPIO/claim pins under stock Aurora.
- I2C: `/dev/i2c-6` and `-7` were absent on this set; the amp is bus 3/0x34.
  SPI: `DEV_SPI_Init/Open` before NIM-DTV; `/conf/spi.bin`, `/dev/ntkspi`.

Evidence: [AMP-GPIO-QUERY](../../artifacts/reports/AMP-GPIO-QUERY-2026-11-04.md),
[AMP-I2C](../../artifacts/reports/AMP-I2C-2026-11-04.md),
[AMP-STBC](../../artifacts/reports/AMP-STBC-2026-11-04.md),
[VENDOR-INVENTORY](../../artifacts/reports/VENDOR-INVENTORY-2026-11-07.md).

## IR

- Separate code spaces: ICE, DIAL, NEC and DFB; the keymap CSV maps ICE
  IDs/KeyString to profile RC codes but does not settle the active UART
  encoding. The UART reader (`irkey`) consumes input and can disrupt the stock
  UI; it is not a view-only observation.
- BLAST uses `/dev/video28` protocol 4; `oa-ir-blast` is the helper. Repeat and
  helper argv are covered by IR-IPC/IR-HELPER/IR-BLAST-HELPER.

Evidence: [IR-KEYMAP](../../artifacts/reports/IR-KEYMAP-2026-10-30.md),
[IR-UART](../../artifacts/reports/IR-UART-2026-10-30.md),
[IR-IPC](../../artifacts/reports/IR-IPC-2026-11-05.md),
[IR-BLAST-HELPER](../../artifacts/reports/IR-BLAST-HELPER-2026-11-07.md).

## NAM manager (appmgr broker)

- `com.nvt.appmgr` is a thin loader (dlopen `libappmgr.so`, AMMGR_*
  entry points); the NAM manager server is `NAMMgrServer` in
  `libnam.so` (MD5 `0e8dcc4d…`), transport `libnpc.so`
  (MD5 `54754953…`). Wire: unix socket, one transact per connection,
  16-byte header `{pid, 0x35670889, code/result, size}` + NPCParam
  payload of raw align4-padded fields (no tags/lengths).
- Manager codes 1 join(name,pid) / 2 exit / 5 / 6 cookie-signal /
  11 / 13–23 map to AM_Class lifecycle events 0..0x15 via one
  callback; per-app instances bind `COM.NOVATEK.COMP.NAM<pid>`
  (no separator). App-side server codes 1/2/3 = command/getParam/
  setParam. OMX activation does not use NAM.
- Replacement `oa-nambroker` (`openaurora/tools/boot/`) implements
  the manager wire/registry and acks AM events without spawning
  apps; verified host + qemu (ARM broker, vendor libnam client).
  Evidence: [NAM-REPLACEMENT](../../artifacts/reports/NAM-REPLACEMENT-2026-12-14.md).
- Full-set takeover services (2026-12-15, offline): `oa-nambroker --bwl-path`
  also serves the PRIVSERVER endpoint through `oa-bwl.c` (all
  `common/network_bwl` ops; real mode uses WEXT/sysfs on existing
  eth1/wlan0 without disturbing association; real WPA connect/WPS/credential
  mutation returns ENOTSUP). `oa-dial` replaces dialserver (HTTP :56790
  dd.xml + :56789 /apps, SSDP, vk_keymapping_db → RC → control socket
  emit-key press/release; browserseturl/tvstate/launch accepted; no browser
  or WS :7681 push). `oa-keepalive.sh` keeps dropbear/telnet/eth0 DHCP,
  privacy hosts/iptables/settings while leaving WiFi untouched.
  `oa-supervise --no-fallback` refuses stock fallback; `takeover-full.sh`
  kills all stock vendors except explicit keep list (init, dropbear,
  telnetd, udhcpc, wpa_supplicant/wpa_cli), starts own broker/DIAL/keepalive
  and optional `oa-wdtfeed` feeder, with restore reboot. Native config
  enables `source.enable=1`, autoloads network/bluetooth, selects Omarchy;
  `ui_omarchy` ProgramUp/Down zaps via OA_SVC_CHANNELS/service.list →
  OA_SVC_SOURCE.select_type(0) → OA_SVC_TUNER.select(handle), Aux opens
  Sources, KeyChannels 0xF1 opens Channels screen; physical IR stays
  `mod_ir` + `oa-ir-blast`. Report:
  [FULL-TAKEOVER](../../artifacts/reports/FULL-TAKEOVER-2026-12-15.md).
  Limits: no on-TV activation; cold-boot full-fleet startup, WiFi hardware
  connect/WPS, BT native BSA server/TA boundary and VIU/KMS panel acceptance
  remain open.

## Mock hardware / qemu harness

- `oa-mockdev` (LD_PRELOAD) mocks `/dev/video10` (MFC: QBUF/DQBUF
  type2=ES/type1=frame with kernel EOF semantics, CAPTURE_DONE
  type6 + VIDEO_INFO type1 events gated on POLLPRI, desc via
  G_EXT_CTRLS 0xa40014, ctrl 0xa4001f queue entries), `/dev/dri/card0`
  (DP_SOURCE 0x51 logged, 0xb7 CRC writeback, SET_ONOFF, standard
  DRM mode ioctls with vendor libdrm layouts: ptrs-first res,
  68B ModeInfo, GETENCODER 0xa6, GETPLANERESOURCES 0xb5
  ptr@0/count@8, OBJ_GETPROPERTIES 0xb9, GETPROPERTY 0xaa plane_type),
  fb0/1/2 memfd framebuffers, generic eventfd nodes (other
  video/NVT/i2c/gpio/fusion/mali0), AF_NETLINK mixer fake, ftok
  "/dev/ntksys" + 0x1cd6 plane shm, boot barriers/semaphores,
  unaligned-MAP_FIXED pool emulation, Fusion pool-VA ioctls
  (0x400c0700/01), Mali GPUPROPERTIES (0x40108003) DDK blob,
  NDAL GEM ioctls on card0 (alloc/map-off/by-name/name/free),
  misaligned-LDRD/STRD SIGBUS fixup, __fxstat char-device
  presentation.
  Contracts from `ntkndpcodec.ko` (`vidioc_dqbuf`,
  `ndp_mfc_fill_v4l2_drm`, control callback) and
  `libomxnvtvideodec` wrappers. `oa-nambroker` covers NAM
  (+ generic extra-path service acks, e.g. PQMGR).
- Two sysroots: `stock` (pristine vendor + apdat /conf) and
  `jail` (stock + oa_safe/coredumpnoreset overlay + staged
  acceptance bundle with oa-nambroker + wdtctl stub) for
  offline takeover tests with fake init/appmgr/omi processes.
- Harness `tools/qemu-firmware-harness.py`: 15/15 PASS (2026-12-15 later) —
  mock probes, broker + vendor libnam client + vendor libnpc
  `network_bwl` client, broker BWL wire host/ARM, gst-omx decode EOS
  (165-frame Eyes Wide clip, seq164), introplay replay
  (165 DP_SOURCE), nvtvideosink (166 DP_SOURCE plane 0x37, EOS),
  sim_display stack + real Omarchy UI boot-skip -> intro -> EOS ->
  still in the jail sysroot (`qemu-omarchy-drive` with
  `oa-introplay` + `oa-mockdev`; transparent canvas and opaque
  still verified), full-set offline takeover (fake stock fleet +
  real ARM oa-nambroker/oa-dial + keepalive, stock survivors check,
  DIAL/BWL probes, restore), aurora.elf deep init (through
  PLAT/PQ/audio/Fusion/DirectFB/TDGA/Mali/SaWMan, alive at timeout;
  TDGA layer config is the current limit).
  Evidence: [QEMU-FIRMWARE-HARNESS](../../artifacts/reports/QEMU-FIRMWARE-HARNESS-2026-12-14.md)
  and [FULL-TAKEOVER](../../artifacts/reports/FULL-TAKEOVER-2026-12-15.md).

## Settings DB appmgr launcher

- `/conf/sqlite_db/settingsDB.db` is a single-row `Settings` table with one
  INTEGER column per setting, plus `HMCSettings` and `LauncherItem`. The
  replacement reads/writes via `mod_settings`; `settings.readonly=0` is the
  cold profile, and the live DB is writable.
- `service_db` loaded 134 rows (54 dvb, 67 easi, 13 analog) from the DB.
- `LNBTable` is `db_tables[25]`; the read-only `common/lnb_db`
  adapter mirrors `readLNBTableFromNVRAM`'s 23-word row mapping
  without the vendor `syncMixTypeTable` schema repair, and
  `common/lnb_info` carries the error-word 0/6 `m_id` lookup.
  `mod_settings` publishes it as `settings.lnb` v1 (held list;
  same hold/quiesce lifetime as `settings.hotel`), and the
  satellite TS converter fetches `m_satellite_id` by RF word
  +0x20 through `oa_ts_from_rf_details_lnb`; the in-memory table
  ops (mex-assigning add capped at 20, modify/remove/clear,
  dirty byte) and the transactional `oa_lnb_db_write_all`
  persistence live in `common/lnb_db`; `settings.lnb` v2 exposes
  write/flush gated by `settings.readonly=0` (EROFS otherwise).
  `SatTable` (`db_tables[26]`) mirrors it read-only via
  `common/satellite_db` over the `NovoSatelliteInfo` 0x6c model,
  published as `settings.satellite` v1 by `mod_settings`, with
  gated v2 write/flush (`settings.readonly=0` required); the
  pure `SatelliteConfiguration` ops (mex add cap 100, modify,
  remove, clear) live alongside in `common/satellite_db`;
  `SatTxTable` (`db_tables[27]`) has the matching read/write
  adapter in `common/transponder_db` (record->info conversion),
  with the pure `TransponderConfiguration` ops alongside
  (add cap 5000, guarded modify, remove, clear) plus the OAD
  vector ops over `SatOADTxTable` (`db_tables[30]`); both tables
  are published as `settings.transponder` v1+v2 by `mod_settings`.
- `libappmgr.so` is unstripped: keyboard layout `0x52f50` (0x180c bytes,
  119 keys, 127 slots × 0x30), `KBL_findCode`, `KBL_mapExtKeycode`,
  `HID_CommandIrInput` `0x30f74`, `COM_SendKey` `0x3678c`,
  `MGR_SendCommand` `0x2a550`. Stock appmgr uses `nvt.app.debug.ini` (dial/
  Netflix/Amazon/YouTube disabled, `run_aurora.sh` as idtv); retail
  `nvt.app.ini` enables them. Hotkeys f1=idtv/f2=netflix/f3=demo1.

Evidence: [APP-MANAGER-KEYBOARD](../../artifacts/reports/APP-MANAGER-KEYBOARD-2026-11-07.md),
[APP-MANAGER-CONFIG](../../artifacts/reports/APP-MANAGER-CONFIG-2026-11-07.md),
[APP-MANAGER-ENTRY](../../artifacts/reports/APP-MANAGER-ENTRY-2026-11-07.md),
[SETTINGS-PANEL-CAPTURE](../../artifacts/reports/SETTINGS-PANEL-CAPTURE-2026-11-05.md).

## UI vendor and native

- Catppuccin's plasma blends moving waves into a continuous theme-color field.
  [UI-SAVER-PLASMA](../../artifacts/reports/UI-SAVER-PLASMA-2026-12-20.md)
  records host and ARM/qemu validation.

- Tokyo Night uses an inverse-depth rectangular tunnel with connected rails
  and moving ribs. [UI-SAVER-TUNNEL](../../artifacts/reports/UI-SAVER-TUNNEL-2026-12-20.md)
  records the host preview and ARM/qemu validation.

- Procedural Omarchy saver: seven theme palettes and four effect stages with
  mesh/sprite fallbacks. [UI-SAVER-OBJECTS](../../artifacts/reports/UI-SAVER-OBJECTS-2026-12-19.md)
  extends the source to seven polygon models with shared patch morphs and
  twist/explosion/tumble/squash. Real DSO/analytic/Mesa/sanitizer/ARM-qemu checks
  pass; the TV capture verifies the new pyramid. The older two-model install
  remains the bounded TV evidence in
  [UI-SAVER-REVIEW](../../artifacts/reports/UI-SAVER-REVIEW-2026-12-19.md), which
  records the plate fade, ordered mesh commands beneath later overlays,
  per-frame service release, activation clock and wake-fade corrections.
  Real DSO/host UI/Mesa/sanitizer and ARM/qemu checks are offline evidence.
  Owner-requested deployment passed native preflight and 124/124 manifest
  verification; MCP captures verify theme-0 globe layering, live saver reload
  and home restoration without reboot. Cadence, all-theme and cold-boot
  acceptance remain open; no stock-parity claim.
- Vendor portal: rail (5×121×126 tiles from y 211), cards 12, title
  “Startpagina” at 28,80, palette orange→dark red; capture is
  `artifacts/protocol/shot-launcher.png` (corrected BGRA).
- Theme assets: `/vendor2/dynamic_ui/telefunken18_svg.{txt,bin}` (702 resource
  IDs/names, CRC32 verified), font pack
  `/vendor2/dynamic_ui/telefunken18_font_byte_data.{txt,bin}` (30 MB bin),
  images `telefunken18_img.*`. Card thumbnails:
  `/buffer/downloaded_images/launcher_app_thumb<N>`.
- Animations: 39 named descriptors from the BinSVG pack; `svg-animations.c`
  walks the pack and `svg-names.c` resolves the 702 names. Theme geometry and
  localized string records are partly undecoded; do not treat category styles
  as generic tiles.
- Native shell: `ui_omarchy` over `ui.engine` (home grid, sources, apps,
  settings, clock); `ui_vendor` reproduces the stock portal. The production UI
  is native `ui_engine` drawing; do not embed or launch the browser app.
  The Omarchy skin default-hides vendor launcher.db portal apps (state v7
  one-time seed into hidden[]; nothing deleted, unhide via Hidden apps)
  and lists own apps from `oa_own_apps.map` (path-like programs only;
  `app_launch` spawns them directly, vendor NAM map is the fallback).
- Panel opacity (2026-12-17, PANEL-OPACITY): optional
  `display.blend` source-over fill (mod_display scene buffer via
  `oa_canvas_over`), forwarded by ui_engine v3 `fill_rgba`;
  ui_omarchy `panel_fill()` applies it to panel/panel2 fills at
  the configured opacity (Settings row 15, default 80%,
  `m_omarchy_panel_opacity`, clamped 20–100%). Borders/text
  stay opaque; absent blend service falls back to opaque fill.
- Localisation (2026-12-17, LOCALISATION-2026-12-17): `tr()` in
  `ui_omarchy` resolves vendor Dictionary keys via `OA_SVC_I18N`
  (41 locales from `/vendor2/mb230_langprofile.bin`) →
  built-in en/nl/de/fr/es/it table → English literal. Language
  picker is Settings row 14, persisted as `m_omarchy_language`
  (locale-list index; column added once by mod_settings — the
  same mechanism fixes theme's previously silent DB writes).
  Settings list scrolls (focused row kept in view). Lua pane
  strings and strftime clock format stay English.
- Wallpaper intro: `common/wp_intro` spawns the `oa-introplay`
  helper (`filesrc ! h264parse ! omx_nvt_video_dec`, pad-probe
  descriptor replay) which submits per frame via DRM 0x51 (KER
  state 9 SwDec) + constant 0xb7 from a paced worker thread with
  ring backpressure, while `ui_omarchy` clears fb1 transparent;
  a 25 s watchdog falls back to the still. Panel-verified
  2026-12-15 (381/381 submits, drop=0; color test clip seen
  full-screen). The real upstream last-horizon Eyes Wide MP4 is
  kept in `launcher/omarchy/wallpapers/` and converted offline by
  `tools/re/make_wallpapers.py` to `ui/wp0intro.h264` (1080p30
  High@L4.0 all-intra, 165 frames), replacing the generated wordmark
  placeholder; firmware `libgstlibav` has no usable standalone MP4
  demuxer (`avdemux_mov` needs LD_PRELOAD librt and fails without NVT
  callback state) and no `avdec_*`. Jail-env qemu UI verified the
  boot-skip -> intro (165 DP_SOURCE, transparent canvas) -> EOS
  status=0 -> opaque still flow. See WP-INTRO-VIDEO-2026-12-13.
- Kernel analysis modules: `openaurora/tools/boot/kernel/`
  (`oa-peekpoke`, `oa-scan`, `oa-trace`, `oa-drmmaster`, `oa-dummap`,
  `oa-viu`) load on the vendor kernel via a `__this_module`
  relocation patch (init@+0xe8/exit@+0x1e8, section 0x200; generic
  builds wedge `module_mutex`). Build-tree config must keep
  KALLSYMS/TRACEPOINTS/EVENT_TRACING/TRACING/DEBUG_SPINLOCK out of
  the generated headers (KPROBES selects KALLSYMS; KPROBE_EVENT
  selects TRACING) — see the kernel README build recipe and
  verification gate there. Used for takeover fb wipes, display-path
  tracing, and VIU/dumb-GEM ownership (all six built modules
  load/unload verified on-TV 2026-12-15; `oa-dummap` valid-handle
  PHYS + phys mmap also verified on-TV 2026-12-15).
- Live module staging: overwriting a mapped `.so` in place caused SIGSEGV
  (wait status 0x8b); same-filesystem temp+rename of the identical ui_vendor
  module reloaded cleanly with `cleanup_pending 0` and unchanged channel/filter
  metrics. The bundle's `atomic-install-module.sh` enforces changed-inode
  replacement and is covered by host/TV-shell regressions. This protects the
  old mapping, not transactional instance reload or rollback. Evidence:
  RELOAD-MAPPED-DSO-2026-11-30 and UI-VENDOR-QUIESCE-2026-11-06.
- Stock channel list: `DialogAdvancedChannelList.svg` (BinSVG 80) panel
  0,0,780,1080, banner 0,0,780,162, tabs 12..262/264..514/516..766 at
  y100..159 and list 19,179,769,1090; the p0/04 capture gives rows 19,195
  748x66 pitch75, focus #FE9419, 40 px #7E000A focused text and 34 px white
  normal text. `common/channel_layout.c` + `check-channel-layout`; a
  default-off `ui.channels_stock=1` mode renders it with vendor font records
  7/12/4/16/18/1, the `channel_small` header icon and a capture check (panel
  MAE8 2.750); Up/Down/Select/Exit is tested, portal rail 3
  (monitor/Zenders) opens the screen, renderer/input prefer the ingested
  runtime active list, and the scrollbar is wired from createScrollBars
  (x768..771, y195..1019, 4x825 px, 11 visible, min 36; 67-row fixture bar
  135 px vs the capture's 134 + 1 px edge). The stock capture shows a solid
  #811924 track column behind the white grip (renderBackground background
  paint, x768..771 down to y1018); ui_vendor fills it. The 2026-12-04 field
  audit found the listbox row slot is the 75 px `listboxFA` record 28
  `rowPos`/`mRowL`, not the 66 px visible row background, so the window is
  4x825 px, not 3x816. Stock capture scrollbar MAE8 is now 0.470281 (panel
  2.20524, full 0.89588). Evidence:
  [CHANNEL-SCROLLBAR-WINDOW](../../artifacts/reports/CHANNEL-SCROLLBAR-WINDOW-2026-12-04.md).
Tabs use captured ink anchors and the 1 px border
  (MAE8 0.132), subtitle font 5. Key path: Left/Right move the watch/edit/
  filter tab focus (onLeftRightPress 0x00e7e23c), Up/Down the list, Select
  dispatches per pane (0x00e7e2e4), digits open GotoServiceDialog
  (0x00e7cb18), MENU exits to portal 0x29a and GUIDE to the EPG 0x0b; the
  edit pane and GotoServiceDialog are open; the filter tab opens the record-636
  ChannelListFilter popup (60,117,666,467 #494949, 70 px rows, 5 visible;
  CHANNEL_TYPE/TV-RADIO/FREE-PAY/A-Z/SORT items) behind `ui.channels_filter=1`,
  with `common/channel_filter.c` + `check-channel-filter` and the Dutch
  `stock-filter.png`; applying it is open. The selector arrows are
  SettingType2/SVGSelectionBox images12/13 (`select_left/right.png`, 18x24):
  rowItems460's 813 px mask on the 615 px row client gives origins
  (463,249)/(742,249), and updateArrows0x010b4020 gates both on focus/count/wrap.
  The real assets and centered value are implemented; host arrow crops pass at
  MAE8 0.314815/0.242284 (max5/4). Catalogue labels/values use real firmware
  language keys (FILTER_FAVOURITES_LABEL, PROFILE_OPTIONS, SATELLITE_LIST_TITLE,
  ALL, NONE) verified against the langprofile dut text; UHD/HD/SD, Reset and
  A-Z stay literals per firmware, and the vendor ""→"Alles" first-value path
  stays an open question. Rows 7 and 8 (Profielopties/Satellietlijst) are
  disabled by default with UFI #AAAAAA grey ink, matching the captured
  no-profile/no-satellite state; row 6 stays white (its grey counts were
  antialiased fringe). 2026-12-04: the row text uses font7 for normal
  labels/values and font16 for the focused row (stock ink widths match); the
  type-2 case sets the SVGSelectionBox font handle 0x1e at 0xd54ce4.
  2026-12-04: the ten items' SettingTypes are recovered from the
  initialiseFields tbh loop (nine type-2 + the type-4 Reset; rows 7/8 via the
  `...iiibb` overload with live enabled bools); the white Reset label is
  painted at its measured position and rows 4–9 carry per-row capture-fit
  text offsets on the firmware pitch-70 grid (mRowL height 70 from
  SettingListBoxFA475/UFA477, bound by the SettingItemsListBox constructor;
  the 75-grid equivalent renders byte-identical). The static slice/text-box
  map is pinned by `check-filter-text-box` (636 dialog/list, 460
  text1/selectionbox, type-2 "selectionbox" lookup, renderBackground
  mRow/gRow + iconL/R, middle mRowM + textPos, alignment, fonts 65–70).
  Host filter panel/focus/rows MAE8 8.57163/9.63076/10.7599 → 0.235947/0.0871127/0.135136
  (values 13/15 origin-Y centred by physical width, unfocused labels bottom-aligned: slash-only
  offset 16, disabled labels font16 at origin panel+39, enabled labels at
  origin panel+37 plus first-glyph bearing, focused row font20 bold at
  offset 14; per-row fitted removed; values centred on the string origin with
  round-half-up plus the left bearing — FILTER-VALUE-CENTER-2026-12-04,
  FILTER-LABEL-ORIGIN-2026-12-05, FILTER-BOLD-FOCUS-2026-12-05). Dotted row-4–7 bottom marks: no draw call in
  `renderBackground`, and not visible at uniform row bottoms in the 2026-11-19
  capture (gap scan clean, row-bottom crops flat); prior "recorded" claim
  needs re-verification. The live slice
  producers stay open. TV comparison is deferred while access is off
  limits. On-TV acceptance beyond filter (tuner/audio/CEC/scanout) needs
  owner reauthorization. Evidence: FILTER-SELECTOR-2026-11-30,
  FILTER-I18N-2026-11-30, FILTER-GREY-ROWS-2026-11-30, FILTER-TEXT-2026-12-04,
  FILTER-ROWS-2026-12-04. A digit opens the record-116
  GotoServiceDialog (entry mode 11 with conditional setFont(15); the
  default-path finder (type 0, height>=80 across all skins/windows)
  selects record 18 and the painter centre-aligns digits by physical width in the
  box (draw surface = textPos rect, centre = box centre; align 5 =
  centre/centre); 1500 ms timeout, numeric lookup,
  result selects the list item) behind `ui.channels_goto=1` with an explicit
  `ui.goto_digit_base` (Select id 53 collides with ASCII '5'); the empty-list
  guard and the live render were confirmed on TV 2026-11-19: a 167x167 #481730
  box at 41,45 with white centred ink, not a white 540x239 panel (the named
  rectangle is layout metadata). Firmware-exact: record 116 tag-2 =
  `../png/volume_bg.png` at matrix(1 0 0 1 15 23); opaque core image
  26,22..193,188 -> screen 41,45..208,211 (168x167). `common/goto_service.c` +
  `check-goto-service`, candidate `stock-goto.png`; multi-digit entry remains
  open. The edit tab opens the record-100
  ChannelEditOptions pane (ADD_TO_HOME/MOVE/DELETE|REMOVE/EDIT_NAME/LOCK/
  FAVOURITE/TAG/TAG_ALL with the recovered conditions) behind
  `ui.channels_edit=1` (`common/channel_edit.c` + `check-channel-edit`, Dutch
  `stock-edit.png`); its actions are open. Live EASI, paging and scanout
  remain open. Evidence: CHANNEL-LIST-GEOMETRY.
- Stock EPG timeline: `DialogEPG.svg` (BinSVG 101) with
  `MultiServiceTimelineScheduleDialog`: title key `PROGRAM_GUIDE`, date
  `<weekday-short> %02u/%02u/%u`, start/middle/end `%02u:%02u`; list
  3,319..1920,1043 split at 644 into the service column and timeline (width
  1276); event `x = width*(start-windowStart)/interval` with a 7200 s default
  window (zoom 3600..14400). `common/epg_layout.c` + `check-epg-layout`; a
  default-off `ui.epg_stock=1` renders chrome/i18n/rows/bars, rows only under
  an explicit `ui.epg_row_pitch` (`check-ui-epg-stock`). Event bars use the
  recovered serviceBFA/UFA/FI/UFI fills (BinSVG 456..459); `ui.epg_synopsis=1`
  renders record 102 (title/time/duration/description) and keeps the bottom
  timeline split at 641. Header fill is a
  family inference; no stock capture, exact tab font/icons/selection/synopsis image/
  wrapping/live EIT/scanout. Evidence: EPG-STOCK-LAYOUT.
- Stock PVR list: `DialogPlayList.svg` (BinSVG 692) panel 0,0,1920,1080
  `#DCDBDA`, header 0,0,1921,162 `#481730` 9/10, rows 26,222 1860x66 pitch75,
  name/time/duration 181/815/1307 and five action-glyph tabs
  (`HLP_PLAY_OPTIONS/EDIT/DELETE/SORT/SETTINGS`, text buttons through
  UIResourceManager::lookupString; TabButton 522..525); title from `LIBRARY`.
  `common/pvr_layout.c` + `check-pvr-layout`; default-off `ui.pvr_stock=1`
  lists `OA_SVC_PVR` rows (`check-ui-pvr-stock`). Row indicators follow
  updateRecordingIndicators 0x00df7788 (recording +0x1c, new +0x1c==0 &&
  +0x1f==0, lock +0x1d==0, play-disallowed +0x1e==0, radio/TV +0x24==2),
  read through optional `pvr.meta` v1 and tinted #111111; the stub publishes
  no meta. Space labels follow refreshSpaceUsage 0x00df14e8 (KiB-as-MB
  used/reserved/free) via `common/pvr_space.c` + optional `pvr.stats` v1,
  painted on a #481730 band (inference). `ui.pvr_synopsis=1` renders record
  693 (setSynopsisSVGName) with the selected name/`pvr.meta` synopsis,
  headers, tabs and space labels. The scrollbar uses the record tracks
  (1910,217..974 / 404..984) with the shipped calculateBarSizeAndPosition and
  20+16 px caps (12-job fixture 630 px); exact skin art is open. LIBRARY
  resolves to
  "Opnamebibliotheek"; columns use NAME_TITLE/START_TITLE/DURATION_TITLE
  (Naam/Start/Lengte). Row icons: recording 0x36 `icon_record_small` (painted
  for OA_PVR_RECORDING), new 0x116, locked 0x1e, playback 0x115, partial
  0x114 (no rect in 692), serviceType 99/6/8. USED/RESERVED/FREE_SPACE_INFO_TITLE
  + " MB" recovered; no disk stats. No stock capture, action glyphs, other
  indicators, space values or scrollbar art; recorder only.
  Evidence: PVR-STOCK-LAYOUT.
- Stream playback (`play:` actions, Cinemarchy/IPTV/dhh): the
  esplayer srv video pipeline (`ESPLAYERSRV_Video_*` ->
  appsrc -> omx_nvt_video_dec -> nvtvideosink) is a dead path
  on this firmware — it presents only the preroll frame then
  stalls at omx output-port renegotiate ("Empty caps",
  GST_DEBUG-verified 2026-12-20), and no stock binary calls
  `Video_*`. The shipped player is `oa-player`: in-process
  demux, gstomx MFC decode fed by appsrc (wrapped buffers
  only — `gst_buffer_new_allocate` segfaults in-process),
  fb0 present via the introplay-proven probe/worker, esplayer
  audio, one shared PTS anchor with a first-frame present
  offset for the audio feeder. The srv audio pipeline needs
  GLib main-context iteration (demux thread) to leave
  preroll. `oa-introplay` remains boot intro + Miracast only.
  Audio codecs: AAC (ADTS+ASC) plus AC-3/E-AC-3 via the srv caps
  mapper fourccs (AUDIO-AC3, live-verified tone decode 2026-12-21);
  no TrueHD/Atmos decode exists in the firmware paths.
  Cinemarchy has the reference's third details pane (live
  selection details + key hints) and resume positions
  (pos-only store; player reports position and seeks by
  drop-to-IDR with PTS rebased at the seek point; EOS
  deletes the entry). Evidence: MEMORY.md (2026-12-20
  entries).
- Apps-grid focused labels use the firmware single-line centre rule
  (`physicalWidth` + first bearing, not the ink bbox):
  `common/apps_label.c` + `check-apps-label`. Stock Twitter ink is 919..999;
  the replacement is 918..998 after the 2026-11-17 correction. The last pixel
  needs the BinSVG 377 `text`/`mRowM` mask transform; do not fit it.

Evidence: [UI-PARITY](../../artifacts/reports/UI-PARITY-2026-10-31.md),
[UI-ANIMATIONS](../../artifacts/reports/UI-ANIMATIONS-2026-10-31.md),
[UI-REVIEW](../../artifacts/reports/UI-REVIEW-2026-11-04.md),
[STOCK-APPS-GRID-PARITY](../../artifacts/reports/STOCK-APPS-GRID-PARITY-2026-11-05.md),
[NATIVE-OMARCHY-UI](../../artifacts/reports/NATIVE-OMARCHY-UI-2026-11-08.md),
[NATIVE-UI](../../artifacts/reports/NATIVE-UI-2026-11-07.md).

## EPG PVR channels

- `epg`: EIT/EASI persistence, now/next and the persistent cache; `pvr`:
  conflict state and playback; `channels`: 134-row service list, LCN and
  visibility are not fully exposed by `ACTIVECHANNELLIST` (see the report).
  `CHANNEL-RUNTIME-ORDER` records the stock order.

Evidence: [EPG-EIT-MODULE](../../artifacts/reports/EPG-EIT-MODULE-2026-11-05.md),
[EPG-NOWNEXT](../../artifacts/reports/EPG-NOWNEXT-2026-11-05.md),
[EPG-PERSISTENCE](../../artifacts/reports/EPG-PERSISTENCE-2026-11-05.md),
[PVR-MODULE](../../artifacts/reports/PVR-MODULE-2026-11-05.md),
[PVR-CONFLICT-STATE](../../artifacts/reports/PVR-CONFLICT-STATE-2026-11-05.md),
[CHANNEL-RUNTIME-ORDER](../../artifacts/reports/CHANNEL-RUNTIME-ORDER-2026-11-05.md).

## Power standby

- `POWER-STANDBY-CONTRACT` recovers standby/wake/network/UART and the target
  `ntkethmac` PHY/PM policy. The native power service now selects keep-PHY for
  an up eth0 before RAM entry, gated by the recovered swprofile key
  `Config/Connectivity/WakeOn` (`power.wol` config overrides; EFSL parser
  handles both ROM offset entries and AnyProfile inline-int entries).
  Live 2026-12-21: keep-PHY alone never woke the set; stock also
  programs MCU WoL (`PLAT_SYS_SetMcuWoLOnOff` → NDAL_EX STBC), now
  called at module start. WoL wakes reliably; same-boot resume is
  intermittent (~50%) with a post-wake STBC IPC stall the watchdog
  recovers by reset — root cause open in the contract's live section.
  Do not treat a write/return code as a hardware effect.

Evidence: [POWER-STANDBY-CONTRACT](../../artifacts/reports/POWER-STANDBY-CONTRACT-2026-10-31.md).
The board-level Vestel MB230 (17MB230-r2) service manual is archived
locally (`artifacts/manuals/`, gitignored); identity matches this set
(NT72671, MxL661 + AV2018 tuners, AD82587D/AD82586C amps, MT29F4G08
NAND, RMII MAC + `WOWL_DET` into STBC on the ETH/SPI schematic).
Service menu: MENU + `4725`. See
[MANUAL-VESTEL-MB230](../../artifacts/reports/MANUAL-VESTEL-MB230-2026-12-21.md).

## PQ MPFW and kernel tasks

- `PQ_MPFW_TASK` is a vendor kthread from `ntkdriver_nondovi.ko`, function
  `PLAT_PQ_Mpfw_CtrlTask` at section-relative `0x253d84`. It polls the PQ/MPFW
  firmware every **20 ms** (`PQ_OS_GetClockDiff`/`PQ_OS_TaskDelayInMS(20-diff)`)
  and `PQ_OS_TaskDelayInMS` calls `msleep`.
- On Linux 4.9 `msleep` is uninterruptible, so ~15 vendor polling kthreads
  (`PQ_MPFW_TASK`, `PQ_SHELL_DBG_TA`, VPL/TCON/SRC/DRV/PLAT_WDT …) sit in D
  state and the load average reads ~15 while the CPU is ~89% idle. It is a
  load-average accounting artifact, not CPU saturation. Do not kill the
  driver or use load average as a health metric.

Evidence: [PQ-MPFW-TASK](../../artifacts/reports/PQ-MPFW-TASK-2026-11-09.md),
[VENDOR-INVENTORY](../../artifacts/reports/VENDOR-INVENTORY-2026-11-07.md).

2026-12-19 (owner-approved direction): proper waitqueue replacement.
Protocol recovered by Ghidra dumps: work gate is pending-word bit 0
(@entry+0x158, stride 0x174, 2 entries), countdowns @entry+4 set (=2) by
the PQIF `SignalHandler`, `PollingSetPQ` → `SetPQ.part.12` category
dispatch under `g_pSetPictureQualityMutex`; the driver already ships
`PQ_OS_Waitqueue_*` primitives (used only by LDC) and imports
`schedule_timeout*`/`msleep_interruptible`, so a timed-waitqueue patch
needs no new imports. Converting D-state sleeps to S drops loadavg
one-per-thread (PQ task measured ~40 ms CPU/3 s; CPU ~98% idle,
runnable 1 at loadavg 19). Phase-2 design and open items (pending-word
writer sites, code-cave audit, stock-insmod shadowing) in
[PQ-MPFW-WAITQUEUE](../../artifacts/reports/PQ-MPFW-WAITQUEUE-2026-12-19.md).

## Vendor inventory

VENDOR-INVENTORY-2026-11-07 hashed/dumped 461 ELF files (389 in `/vendor`,
72 outside), 41 kernel modules, 15 platform modules. Recovered call-site
inventories: 208 GPIO names, 45/45 VPLTIO immediates (39 unique), 58
`Hal_Audio_Ctrl` immediates (37 unique), 132 NDAL3 + 36 NDAL_EX distinct ioctl
immediates. Nine platform modules lacked a Ghidra project but have
objdump/relocation inventories.

Evidence: [VENDOR-INVENTORY](../../artifacts/reports/VENDOR-INVENTORY-2026-11-07.md),
[VENDOR-BROADCAST-ABI](../../artifacts/reports/VENDOR-BROADCAST-ABI-2026-11-05.md),
[VENDOR-DECODER-DIFF](../../artifacts/reports/VENDOR-DECODER-DIFF-2026-11-04.md).

## Privacy and telemetry

The replacement must not port telemetry, advertising, ACR, analytics,
profiling, advertising IDs, sponsored placements or ad delivery. The local
hook/keepalive blocks telemetry/portal/search/ACR endpoints (hosts bind,
iptables for the CID range), keeps internet consent at 1 and preserves local
SSH/telnet access. Evidence lives in the hook and `artifacts/privacy/`; do not
weaken these blocks for convenience.
