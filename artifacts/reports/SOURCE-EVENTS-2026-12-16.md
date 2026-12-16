# SOURCE-EVENTS-2026-12-16 — stock HDMI guard/HPD events, switch bars, CSC on show

Status: current
Last verified: 2026-12-16
Supersedes: the pin-order and guard omissions in
[SOURCE-LOSS-FALLBACK-2026-11-12](SOURCE-LOSS-FALLBACK-2026-11-12.md) /
[DEV-GPIO-PROVIDER-2026-11-11](DEV-GPIO-PROVIDER-2026-11-11.md) listed in
Corrections below; the bars/timing addendum in
[SOURCE-LATCH-2026-12-15](SOURCE-LATCH-2026-12-15.md).
Evidence class: firmware (aurora.elf MD5 `64c252340d3af6c5d66072611b7bad7a`,
ntkdriver_nondovi.ko MD5 `fded7005651e37b8a1b5e8e89f73f4ff`, read-only
Ghidra) + host tests + on-TV runtime takeover (192.168.178.87).

Raw evidence: `artifacts/analysis/source-events-2026-12-16/`
(`ghidra-aurora.txt`, `ghidra-nondovi.txt`, `ghidra-tables.txt`,
`callers-flags.txt`).

## Docs-first gap

Preflight found `SOURCE-LOSS-FALLBACK`/`DEV-GPIO-PROVIDER` omitted
`DEV_SRC_HDMIHotPlugCtrl` entirely and gave the wrong
`PLAT_VIU_GET_HDMI_IDENT` pin order. This report records the gap and the
recovered contracts; the canonical corrections are in FINDINGS.

## Stock guard (`ICE_VideoSelectSource` @ `0x7d5a34`)

For internal HDMI types 14..17 the stock path queries
`PLAT_VIN_GetHDMIExtraInfo(path, 0x0e, buf={port})` and calls
`DEV_SRC_ConfigFrontEndDevice` @ `0x8fc6e0` only when

- `bIsSTRON` @ `0x1796994` is set (written only by
  `ICE_HardwareActiveStandby` @ `0x74c8b0` and `idtvResume`
  @ `0x752ba0`), or
- the global at `0x175d5c0` is set (read/cleared only in
  `ICE_VideoSelectSource` in the shipped binary; no setter found), or
- extra-info byte 2 == 1 (kernel mode-detect state
  `gstHDMI_Mode_Detect[port*0x10+0xc]`,
  `KER_HDMI_IF_Get_ExtraInfo_Entry` @ nondovi `0x1ace64`).

Both guards are cleared after the HDMI block. On this set byte2==1 for the
connected port, so switches re-handshake; an unconditional per-switch HPD
pulse is not stock behaviour and is not implemented.

`DEV_SRC_ConfigFrontEndDevice` (port = type-14): MHL CD_SENSE (GPIO 192)
high skips port 0; then `NDAL_VideoExt_Set_HDMI_ClrRatioScramble(port)`,
`PLAT_VIN_SetHDMIExtraCtrl(8, &port)`, HPD inactive via GPIO 204+port
(pins 274..277, active-low), `PLAT_VIN_SetHDMIClkByPort(port, 1)`,
500 ms, HPD active. `dev_src_init` @ `0x8fc654` also creates the one-shot
`DEV_SRC_HDMIHotPlug` task (all present HPD inactive → 500 ms → active),
modelled in `common/src_hotplug.c`.

## Stock HPD event path

`_ice_CheckHdmiPlugStatus` @ `0x7f56c8`, called from
`ice_externalCheckCbStatus` @ `0x7f58ec` (sleeps 1500 ms, then polls every
30 ms), polls `PLAT_VIU_GET_HDMI_IDENT` @ `0x901a38` indices 0..3 against a
saved byte. On a 0→1 transition whose index matches the active HDMI source
(`ice_video_hdmi_port() == index + 0x0e`) it calls
`DEV_SRC_HDMIHotPlugCtrl(type, 1)` @ `0x8fc898`.

`DEV_SRC_HDMIHotPlugCtrl`: port table `0x139ec44` maps viu 15→1, 16→2,
17→3; viu 14 (and the out-of-range path) uses port 0 with the MHL 192
check. It calls `NDAL_VideoExt_Set_HDMI_ClrRatioScramble(port)`; descriptor
204+port; enable → 100 ms delay + HPD active; disable →
`PLAT_VIN_SetHDMIClkByPort(port, 1)` + HPD inactive.

### Correction: ident pin table

The table at `0x139f448` is `{202, 200, 201}`; `PLAT_VIU_GET_HDMI_IDENT`
computes `(arg-1)&0xff`, so args 0..3 map to pins `{203, 202, 200, 201}`
(and index 0 uses the `0xcb` fallback 203). The 200,201,202 order in the
older reports is wrong. `common/source_hal_vendor.c` `hal_hpd_ident`
implements the real map via `Hal_Gpio_Read`.

## Switch bars: VIU unlocked garbage, hidden by stock mute

Owner symptom: switching showed vertical bars for ~1 s, then the source.
Timed `oa-vidcap frame` captures (160×90, BGRA) during a 17→18 switch
showed the old port's unlocked pattern uncorrelated with either source
(column correlations ≈0.1/0.25) while `oa-hdmistat` reported
`ready=0` with `w4=0xffffffff`, then black at lock, then the new source.
fb1 held only the 300×64 source toast in that window — the bars are the
video plane, not the OSD.

Stock never shows this: VIU lost-signal (event 3) →
`ICE_VideoHide` @ `0x7d8cb0` → `_PLAT_VIU_EnableBlueScreen(path, 1)` →
`PLAT_VOUT_EnableBlueScreen` @ `0x8f965c` → `plat_drm_set_mute`
@ `0x92cec8` → `Hal_Video_Drm_Set_Mute(fd, plane, 1, on)` (libNDAL3
`0x4e7c4a88`, DRM ioctl `0xc00c6455` `{plane, enable, on}`); signal lock →
`ICE_VideoShow` @ `0x7d87b8` unmutes (`EnableBlueScreen(path, 0)`).

`mod_source` now does the takeover equivalent:

- On an HDMI select (viu 14..17), before disconnecting the old source,
  hide plane 55 via `drm_set_mute` on our own non-master card0 fd
  (`plat.drm_init=0` leaves `Get_DrmDeviceId` unset; plane from the plane
  record, fallback `0x37`). A standalone probe of the same ioctl
  `{55,1,1}` returned rc=0 and blacked `CaptureFrame`.
- A 50 ms timer polls the read-only VIN status (`0xa00967` on
  /dev/video21, w0==1 ready). Unhide only after two consecutive ready
  ticks (≈100 ms stable lock); re-hide on loss; after 10 consecutive
  status errors, show and stop flapping. Leaving HDMI (or stop/quiesce)
  shows the plane and deletes the timer.
- Bounded no-lock recovery (added after a startup regression): a select
  during startup/intro can leave the receiver unlocked indefinitely
  (ready=0 forever), which with the above alone meant permanent black
  with the UI transparent. Now: at ~4 s hidden-no-lock, re-run the HPD
  front-end pulse once; at ~12 s fail open (show + CSC) and latch so
  lost polls do not re-hide until signal returns (ready ticks then
  reapply CSC once) or a new select occurs. Verified on the empty
  HDMI3 socket: hidden → retry log → shown at ~12 s → stays shown;
  back to HDMI1 locks and shows normally.
- On-TV after the fix: frames are the new source, then pure black
  (`[0,0,0]`) through the unlock window, then the new source — no bars.
  Logs: `HDMI video hidden (plane 55)` … `HDMI video shown (plane 55)`.

## CSC must be reapplied at show

The connect-time VPLT `0x153` mode-1 send (see FULL-TAKEOVER addendum)
regressed to green `[44.9,160.4,41.8]` on a fresh 18 switch once the
hide/show cycle existed: the send happens while muted/unlocked and the
mode-detect lock overwrites it. Stock reapplies PQ at show/position time
(`ice_PQ_RestoreToDefault` @ `0x7766bc` →
`PLAT_PQ_SHELL_SetHdmiPC(path,1)` @ `0x90ac44` +
`PLAT_PQ_SHELL_SetIPCSC(path)` @ `0x90a6ac`, called from
`ICE_VideoPosition` @ `0x7d867e` among others).

`mod_source` now sends VPLT `0x153` path 0 mode 1 both at connect and
immediately after the signal-lock unmute (`hdmi_csc_apply`, rc logged).
On-TV after the fix, with no manual toggle: host (HDMI2) frame RGB mean
`[65.9,84.5,83.1]`, Deck (HDMI1) `[42.2,43.8,44.2]` — balanced, owner
confirms the picture looks normal; log shows `HDMI CSC path 0 mode 1
rc=0` at connect and at shown for both directions.

## Implementation / verification

- `openaurora/common/source_hal_vendor.c`: `hpd_ident` (real pin map) and
  `drm_set_mute` HAL slots; `include/openaurora/source_hal.h` seam.
- `openaurora/common/src_hotplug.c`: `oa_src_hdmi_hotplug_ctrl`
  (MHL/port-table/enable/disable) alongside the boot pulse.
- `openaurora/modules/source/source.c`: stock guard, boot pulse default
  on, HPD poll worker (1500 ms then 30 ms, `source.hpd_poll` default 1),
  video hide/show + VIN poll timer, CSC at connect and at show.
- `openaurora/modules/ui_omarchy/ui_omarchy.c`: 3 s source toast from
  `source/state` (verified on fb1: toast present, then transparent).
- Host: `make BUILD=build-strict check-source-path check-src-hotplug
  check-source-vin check-source-fake-ipc` — all `ok` (2026-12-16).
- ARM: `build-tv-v3/modules/mod_source.so` sha256
  `dc38ec17587968d2edc33a499f2a39f26babf19a5cd5bc63149875a0231c77dc`;
  `mod_ui_omarchy.so` sha256
  `7db0fc63af0227be53fe0e023b82e14f94b08cce927a3cc1e05ee55b21d0126a`.
  Both atomically installed on the TV; `sha256sum -c manifest.sha256`
  passes. Temporary captures/helpers removed from the TV afterwards.

## Limits

- Cold boot / arming `/conf/oa_boot` remains a separate gate (not done).
  A mid-session TV reboot during verification returned the set to stock
  (`/conf/oa_safe` present); the stack was brought back with
  `takeover-full.sh start` after restoring a truncated
  `modules/mod_source.so` (0 bytes at reboot) atomically and
  re-verifying the manifest. Reboot cause not established.
- Wallpaper intro now plays via the fb0 conversion bypass in
  `oa-introplay` (NV12 probe-side copy → NEON BT709→XR24 →
  `/dev/fb0` page pan, garbage-frame validation/drop); FR2IP
  desc-scan garbles under full-kill (see WP-INTRO-VIDEO
  2026-12-16 resolution). Deep FR2IP registration fix remains open.
- Per-source CSC for YUV/limited-range HDMI and non-HDMI sources is still
  open; mode 1 (RGB full) is correct for the Deck/host RGB sources here.
- HPD event hotplug-ctrl fires only for the active HDMI match, as stock.
