# Open questions and unverified contracts

This is a navigation aid, not a replacement for [TODO](../../TODO.md) and the
correction map in [FINDINGS](../../FINDINGS.md). A checkmark only closes the
stated, evidenced milestone; an unverified helper or a dated observation does
not close it.

## Cold boot, scanout and persistence

- Stage 0 reached a **full-screen vendor portal** on a real cold boot (2026-11-09);
  the OSD destination fix is proven by the log (`was dst 1920x1080 → 3840x2160`).
  Still unverified: the settle repaint for late icons/fonts and the 60 s `eth0`
  watcher (both committed in `bff29c5`, not yet boot-tested), the physical
  panel/scanout confirmation, the UI stages 1–5 and the no-UI `hw0..hw4`
  hardware ladder. The hw ladder and ready receipt are host-tested only.
- The vendor cold-start HAL order is now instruction-exact; the device-gap
  disposition is in [COLD-START-SEQUENCE](../../artifacts/reports/COLD-START-SEQUENCE-2026-11-10.md).
  Remaining real device effects: `dev_src_init` hotplug, `DEV_AMP_ID` (the
  periodic check is gated in `mod_audio_amp` behind `audio_amp.monitor`, with
  the shipped nonzero-success/double-read convention available behind
  `audio_amp.monitor_vendor_returns=1` since 2026-12-04, but a live amp
  read/ownership is untested), the GPIO earphone handler and
  non-layout-14 panel/TCON branches. PCB layout, DEV
  GPIO/IIC description state, NIM factories, SPI semaphore and MTD are not
  required for the HAL-only path.
- A **true power-on/persistent boot hook** remains a separate owner gate.
  The installed hook is disabled (`oa_safe` present, `oa_boot` absent); the
  last armed attempt required the USB `/conf` recovery. Do not re-arm without
  a guaranteed out-of-band recovery.
- The forced DRM/OSD reinit is isolated at stage 2 because it produced the
  top-left quadrant on a cold boot. The `plat` software/audio prelude,
  VPLTIO/V4L2/sharemem, GPIO/IIC and video-device calls still run in every
  stage; they are the next candidates to gate if a stage fails.

Reports: [STAGED-COLD-BOOT-DESIGN](../../artifacts/reports/STAGED-COLD-BOOT-DESIGN-2026-11-09.md),
[BOOT-HOOK-COLD-ATTEMPT](../../artifacts/reports/BOOT-HOOK-COLD-ATTEMPT-2026-11-09.md),
[COLD-OSD-PANEL-GATE](../../artifacts/reports/COLD-OSD-PANEL-GATE-2026-11-09.md),
[COLD-START-STAGE-AUDIT](../../artifacts/reports/COLD-START-STAGE-AUDIT-2026-11-06.md).

## Full-set takeover (offline prepared 2026-12-15)

- **Prepared offline (no TV activation):** own DIAL (`oa-dial`), BWL
  PRIVSERVER service in `oa-nambroker`, own access/network keepalive,
  no-fallback supervisor + optional own watchdog feeder, full-kill
  `takeover-full.sh`, Omarchy UI source/channel service calls and native
  `source.enable=1`; host `make check` rc=0 and qemu harness 15/15.
  See [FULL-TAKEOVER](../../artifacts/reports/FULL-TAKEOVER-2026-12-15.md).
- Still open: on-TV activation/cold-boot full-fleet startup (native hook
  skips stock DIAL and uses own keepalive, but `run-aurora.sh` does not yet
  start own broker/DIAL or kill stock at boot); real WiFi connect/WPS
  credential flow (backend returns ENOTSUP by design); BT native BSA server
  after `bsa_server` kill; TA/NAND daemon runtime effect; VIU latch/KMS
  panel/source/channel hardware acceptance. Owner keep list: init, dropbear,
  telnetd, udhcpc, WiFi helper/driver; all other stock vendor processes are
  killed by full takeover.
- DIAL deviations: browserseturl/tvstate/launch are accepted/logged, no
  vendor browser and no WebSocket :7681 tvstate push; KeyChannels maps to
  project key 0xF1 for the native Channels screen.

## Module lifecycle and staging

- **Answered 2026-11-30:** the reported ui_vendor reload crash was an unsafe
  in-place overwrite of the mapped DSO, not a demonstrated quiesce defect.
  Atomic temp+rename of the identical module passed on TV with unchanged
  channel/filter parity; the bundled installer prevents repetition. See
  [RELOAD-MAPPED-DSO-2026-11-30](../../artifacts/reports/RELOAD-MAPPED-DSO-2026-11-30.md).
- Still open: transactional instance replacement/rollback after the old module
  has unloaded, live delayed-cleanup behavior for the remaining modules, and
  their hardware/worker lifetimes. Atomic file staging alone does not close
  those gates.

## Stock UI selector and filter i18n

- **Answered offline 2026-11-30:** filter selector arrows are the real
  SettingType2/SVGSelectionBox images12/13, implemented and host-pixel-regressed.
  See [FILTER-SELECTOR-2026-11-30](../../artifacts/reports/FILTER-SELECTOR-2026-11-30.md).
- **Answered offline 2026-11-30:** filter catalogue labels/values use real
  firmware keys (FILTER_FAVOURITES_LABEL, PROFILE_OPTIONS,
  SATELLITE_LIST_TITLE, ALL, NONE), langprofile-verified to the documented
  Dutch text; UHD/HD/SD, Reset and A-Z stay literals per firmware. Row 7 is
  disabled by default with UFI #AAAAAA grey ink. See
  [FILTER-I18N-2026-11-30](../../artifacts/reports/FILTER-I18N-2026-11-30.md).
- **Answered offline 2026-11-30:** filter quality row is the firmware-exact
  4-value list (ALL/SD/HD/UHD, UHD panel-conditional); compound keys removed,
  wrap order regressed. See
  [FILTER-VALUES-2026-11-30](../../artifacts/reports/FILTER-VALUES-2026-11-30.md).
- **Answered offline 2026-11-30:** mixed grey rows resolved by zoomed
  stock-pixel analysis — row 6 white (antialiased fringe, not ink), row 8 grey
  like row 7; row 8 disabled by default (case-8 gate). Captures improve;
  focus/arrows/channel unchanged. See
  [FILTER-GREY-ROWS-2026-11-30](../../artifacts/reports/FILTER-GREY-ROWS-2026-11-30.md).
- **Answered offline 2026-11-30:** filter letter row is the firmware-exact
  27-value list (ALL plus A-Z from the 0x41-0x5b loop); the "A-Z" placeholder
  was never a dictionary key. Wrap order regressed; captures pixel-identical.
  See [FILTER-LETTERS-2026-11-30](../../artifacts/reports/FILTER-LETTERS-2026-11-30.md).
- **Answered offline 2026-12-04:** the channel scrollbar window bottom/width.
  The listbox row slot is the 75 px `listboxFA` record 28 `rowPos`/`mRowL`,
  not the 66 px visible row background, so the window is x768..771,
  y195..1019 (4x825 px), bar 135. Host scrollbar MAE8 0.470281; the qemu ARM
  framebuffer check passes. See
  [CHANNEL-SCROLLBAR-WINDOW-2026-12-04](../../artifacts/reports/CHANNEL-SCROLLBAR-WINDOW-2026-12-04.md).
- **Answered offline 2026-12-04:** the filter row text metrics. Normal
  labels/values use font7 and the focused row font16 (stock ink widths match);
  the type-2 case sets the SVGSelectionBox font handle 0x1e at 0xd54ce4. The
  host panel/focus/rows MAE8 are 7.22051/4.03399/9.03776. See
  [FILTER-TEXT-2026-12-04](../../artifacts/reports/FILTER-TEXT-2026-12-04.md).
- **Answered offline 2026-12-05:** the filter first-value key is the literal
  `"ALL"` (pool word 0x015435ff points at "ALL"), not an empty key; the
  earlier `""`->"Alles" claim was a misread, corrected at source. See
  [FILTER-ALL-KEY-2026-12-05](../../artifacts/reports/FILTER-ALL-KEY-2026-12-05.md).
- Still open: the
  panel-conditional UHD entry and HD/SD label variant, provider-driven value
  lists (including provider-enabled white rows 7/8 on a configured set), the
  type-2 text-box/mask transform and per-row text offsets behind the rows
  5–9 upward drift. Recovered 2026-12-04: `SettingItemsListBox`'s constructor
  hardcodes skins 475–479 (mRowL height 70), so the vendor step is 70 and
  `renderBackground` places rows uniformly; the render uses this pitch-70
  grid (a first pitch-70 attempt with uniform offsets rendered worse,
  7.11 → 7.97, proving text placement also needs the unrecovered per-row
  box/mask mapping, so fitted per-row deltas remain: labels r4/r6, values
  r6/r7/r8). The static slice/text-box map is now closed and pinned by
  `check-filter-text-box`: record 636 has no row slices (slices come from
  475–479), rows use rowItems460 text1/selectionbox, type-2 looks up
  "selectionbox" (the 619 alexa fallback needs an absent "alexa" rect), and
  `renderBackground` 0x010b3798 draws value text through mRowL/gRowL +
  iconL, mRowR/gRowR + iconR, middle mRowM/gRowM + textPos (504: −13/−11;
  505/507 +2 top, 506 −2 bottom) with alignment and font markers 65–70.
  The uniform static grid cannot produce the +8 deviations, and a whole-row
  skin shift is rejected (ctor maps UFI to 482 at +10y, but rows 7/8 show
  labels −1 vs values +6/+5), values derived (base 13 + UFI +2 → 13/15
  within 1 px) and labels bottom-aligned (rowBottom - 17/21 - H + 1, per-row
  fitted removed; focused offset wired through helper as uniform 14 after
  centering rejected at 237-238 vs stock 242). Dense-ink rows 5-8 labels +4/+7/-1/-1 was, -1/0/-3/-3 now; values +1/+6/+6/+5 was, 0/-1/-1/0
  now. Byte-identical is blocked on AA coverage parity (bottoms match,
  low-coverage tops differ; live '/' 12/54/11 rules out wrong-glyph;
  rounding ruled out: b370ee/b37108 magic-divide truncation, b43f6a
  zero-skip only, tests/font_draw.c every pair matches). The
  live +0x1f4/+0x1fc producers stay open; the white dotted row-4–7 marks have
  no draw call in selectionbox `renderBackground` nor in row background
  (`SVGListBoxRow::renderBackground 0x010bec08`: slice masks + row images
  only) and are not visible at uniform row bottoms (gap scan clean,
  row-bottom crops flat), so the prior "recorded" claim needs re-verification
  before any new search. The
  Reset row needs no special case on the pitch-70 grid.
- On-TV filter comparison is deferred because the owner suspended TV access.
  Greyed/disabled row ink and other whole-popup differences remain open.

## Audio

- The HDMI external route is implemented and mixer-verified (`main out 2:HDMI ES`,
  mute 0, codec PCM) but **owner-audible confirmation is still pending**.
  `source.enable` and `audio.source_enable` remain 0.
- The DSP command surface (AIN, VAUD, AQ, AQuality, MuxInput, speaker release,
  corrected SwitchHP, mix gain) is covered behind the gate. The EQ/AVL
  post-param derivation and the ICE AudioIF/decoder transport are not fully
  ported; foreground/scart routing and speaker main gain remain.

Reports: [AUDIO-SOURCE-SERVICE](../../artifacts/reports/AUDIO-SOURCE-SERVICE-2026-11-09.md),
[AUDIO-ROUTING](../../artifacts/reports/AUDIO-ROUTING-2026-11-01.md),
[AUDIO-VOLUME](../../artifacts/reports/AUDIO-VOLUME-2026-11-01.md),
[AUDIO-AMP-NATIVE](../../artifacts/reports/AUDIO-AMP-NATIVE-2026-11-04.md).

## CEC

- The raw/VPL transport, authority mirror, owner worker, reply queue, policy
  and module-level fake are implemented/tested. Raw first-opener TX is now
  hardware-ACKed (LA4 and broadcast), but the authority write path, RX replies
  and stock integration are not; hardware NACK/error behavior is only partly
  mapped. `cec.enable=0`.
- ARC/System Audio and the CEC 1.3a/1.4 clauses still need a live acceptance
  run. The 2026-11-01 cache “LA8” was an array slot, not a wire LA; on
  2026-11-12 LA8 NACKed while LA4 and broadcast ACKed, but LA4 answered no
  83/46/8f query. A raw receive consumes messages and is not a view-only query.
- Routing/power status: 0x82 Active Source is implemented behind
  `cec.active_source` by PA top nibble (HDMI1..4; `cec_active.cjs`); the vendor
  path `selectSource` uses logical addresses. The
  `NovoCECController::handleCECMessage` 0x9D path returns unless the TV is in
  the standby transition, but the separate `SvgAppCECEventsListener` handles
  0x9D by posting `UIKeyPressMessage(597)`; 0x36 is implemented behind
  `cec.standby` and accepted only from the tracked active source
  (`cec_standby.cjs`). Identity queries are behind `cec.identity`
  (0x83 -> 0x84, 0x85 -> 0x82 while tuner-owned; `cec_identity.cjs`).
  Power-status queries are behind `cec.power_status` (0x8F -> 0x90 "on",
  0x90 logged; `cec_power_status.cjs`). 0x80 Routing Change follows only a
  matching old active PA and selects the new PA's HDMI input behind
  `cec.active_source` (`cec_routing.cjs`). OSD names are behind
  `cec.identity` (0x46 -> 0x47 configured name, 0x47 logged;
  `cec_osd_name.cjs`). One-touch 0x04/0x0D selects the 0x84 device PA's HDMI
  input behind `cec.active_source` (`cec_image_view.cjs`). Active-source 0x44
  volume/mute is behind `cec.rcp` through `OA_SVC_AUDIO`; navigation
  0x00..0x04/0x0D maps to RC ids 53/20/19/21/22/10, and 0x45 releases are
  logged. Other key forwarding is open (`cec_rcp.cjs`, `cec_rcp_keys.cjs`). Stock observation
  2026-11-12: Deck
  sleep left the TV on at a tuner input; this is CEC `0x9D Inactive Source`:
  `SvgAppCECEventsListener` posts `UIKeyPressMessage(597)`, and the UI selects
  DTV/tuner (`ICE_VideoSelectSource` source 8 →
  `TunerManager::selectServiceForDisplay(1)`). The VIU lost-signal lines follow
  the source change. The external-interface disconnect policy (saved tuner
  service or previous external source) is the cable-unplug fallback. Resume
  switched to HDMI1. A pure policy helper is tested but not wired; the stock
  provider entry (`AitHub` → `NEBULA_Handle...` → navigator;
  `ndp_SRC_ConnectInfo`/`NDP_ExtSrc_Get/SetConnectInfo`) is traced.
  The V4L2 event `0xc000001` on `/dev/video21` is a scaler update, not source
  loss; its decoder/adapter and the HPD plug/unplug model are tested. HPD stayed
  high through Deck suspend. The HDMI RX status getter on `video21` captured
  `w0=1` active and `w0=0/5` during suspend. 2026-11-16: the full
  `requestServiceSelectForDisplayInternal` @ `0xf771e0` contract is recovered
  and modeled as a pure injected-effects helper `common/tuner_select.c`
  (`check-tuner-select`). A pure replacement EASI effect backend
  `common/easi_effects.c` consumes it and is wired into `mod_source` as
  `OA_SVC_TUNER_SELECT` behind default-off `source.tuner_select_effects`
  (`check-easi-effects`, fake-service `source_path`). A real consumer
  `common/easi_sink.c` dispatches the emitted effects behind default-off
  `source.tuner_select_sink` (`check-easi-sink`, fake-service `source_path`):
  mute drives the HAL-backed speaker mute, other effects are counted
  unsupported. The mute mapping is a replacement policy (not proved firmware
  equivalence) and conflicts with mod_audio's CEC-SAM policy. A real video
  hide/show backend `common/video_mute.c` models the recovered
  `plat_drm_set_mute` @ `0x92cec8` chain (libNDAL3 Hal_Video_* calls, DRM ioctl
  `0xc00c6455`, main path 0) behind default-off `source.video_mute`
  (`check-video-mute`, fake-service `source_path`); it is a real DRM ioctl but
  not scanout proof. `common/effect_worker.c` now moves mute and DRM mute calls
  off the loop (bounded FIFO, loop-side service resolution, queued-not-applied
  status, collected completions; `check-effect-worker`, fake-service
  `source_path`); the copied set_mute pointer still needs TV acceptance, while
  `check-tuner-select-ipc` proves host reload/stop/unload and queued/completed
  effects over the control socket. Decoder-select is a state setter
  (`EASIControlTask::selectVideoDecoder` @ `0x98d37c`), not a HAL effect.
  Decoder/scart/SPDIF/headphone/teletext/subtitles backends, on-TV acceptance
  (TV in use) and UI/timing remain open. The vendor EASI methods need live
  C++ objects and cannot be called directly. The source service
  now exposes the read-only `video_status()` v2 behind `source.vin_status`; it
  is host-tested but not wired to a tuner and is a no-signal detector, not the
  sleep trigger. `common/tuner_view.c` + `check-tuner-view` cover the recovered
  `TunerManager` view position→handle mapping. The source service's gated
  `inactive_source(position)` v3 resolves `OA_SVC_CHANNELS` with the stored
  `OA_SVC_SERVICE_LIST` fallback, connects DTV and calls
  `OA_SVC_TUNER.select(handle)`; `source_path` fake-service tests cover the
  runtime/stored order/gates. `mod_cec` routes broadcast 0x9D behind
  `cec.inactive_fallback`; `cec_inactive.cjs` covers both paths and gates.
  The source service now emits `source/state` after a switch; the vendor UI
  updates the Bronlijst row, `m_current_source` and picture cards, and both
  UIs repaint. The full stock CEC UI transition (dialog close/DTV screen)
  remains open.

Reports: [CEC-TRANSPORT-CONTRACT](../../artifacts/reports/CEC-TRANSPORT-CONTRACT-2026-10-31.md),
[CEC-OWNERSHIP](../../artifacts/reports/CEC-OWNERSHIP-2026-11-01.md),
[CEC-LIVE](../../artifacts/reports/CEC-LIVE-2026-11-01.md),
[CEC-MODULE-TRANSPORT](../../artifacts/reports/CEC-MODULE-TRANSPORT-2026-11-09.md),
[SOURCE-LOSS-FALLBACK](../../artifacts/reports/SOURCE-LOSS-FALLBACK-2026-11-12.md).

## Tuner, source and broadcast

- `tuner`/NIM-DTV, ATV tables and the SPI stage are recovered but the hardware
  bring-up and channel tuning are not TV-accepted.
- The source connect/disconnect path is implemented behind `source.enable=0`
  with a HAL seam and probe guard; full switching and its audio companion on
  the TV remain open. `source.enable=0`.
- Broadcast/EPG/PVR: persistence, now/next, conflict state and vendor fields
  are partly implemented/tested; recording/playback and full broadcast UI
  remain. The stock EPG selection/focus (Up/Down service, Left/Right event,
  first-end-after-focus rule, FA/FI vs UFA/UFI), the INFO synopsis toggle and
  the record-102 event-image draw path are recovered and gated; the
  `GuideEventOptionsDialog` actions, the runtime reposition anchor/background,
  and the real event-image and option-input backends remain open.

Reports: [TUNER-BRINGUP](../../artifacts/reports/TUNER-BRINGUP-2026-11-06.md),
[SOURCE-PATH](../../artifacts/reports/SOURCE-PATH-2026-11-09.md),
[EPG-PERSISTENCE](../../artifacts/reports/EPG-PERSISTENCE-2026-11-05.md),
[PVR-CONFLICT-STATE](../../artifacts/reports/PVR-CONFLICT-STATE-2026-11-05.md),
[VENDOR-BROADCAST-ABI](../../artifacts/reports/VENDOR-BROADCAST-ABI-2026-11-05.md).

## Stock-UI parity and native shell

- The seven-model procedural saver extension has offline real-DSO, geometry,
  Mesa, sanitizer and ARM/qemu coverage, but still needs native reload/visual
  checks, cadence/CPU measurements and owner quality acceptance. Existing
  two-model deployment captures do not accept it. Backface culling is still
  disabled for the opening/inverting morphs. See
  [UI-SAVER-OBJECTS](../../artifacts/reports/UI-SAVER-OBJECTS-2026-12-19.md).
- The procedural saver review has host/Mesa/sanitizer and ARM/qemu coverage,
  including plate fading, ordered meshes beneath the wordmark/clock and reload
  holds. The changed artifacts are deployed, with theme-0 globe layering,
  live saver reload and home restoration captured. All-theme/effect, measured
  fade, cadence/quality and cold-boot acceptance remain open; see
  [UI-SAVER-REVIEW](../../artifacts/reports/UI-SAVER-REVIEW-2026-12-19.md).

- The vendor portal geometry, palette, rail/cards, SVG pack (702 resources) and
  39 animation descriptors are recovered, but timing/easing, interruption
  behavior, localized string records and some theme geometry remain partly
  undecoded. A single-frame similarity is not animation parity.
- The native Omarchy shell (`ui_omarchy`) paints screens and handles logical
  actions; actual process launch, hardware input and physical scanout are not
  accepted. Do not use the native skin as evidence of platform/stock-UI parity.
- Channel `GotoServiceDialog` is modelled from record 116 (numeric entry,
  lookup, result -> `setSelectedItem`) and gated. A 2026-11-19 read-only live
  sample confirmed the ~1500 ms lifetime, the empty-list guard and the
  rendered entry box (168x167 #481730 at 41,45, white centred ink) and its
  firmware transform (record 116 tag-2 = volume_bg.png at matrix(1 0 0 1
  15 23), opaque core image 26,22..193,188 -> screen 41,45..208,211);
  multi-digit entry and the animation remain open.
  The edit/filter option actions and the keys-shortcut branch also remain open,
  as do populated EPG/PVR stock captures (EIT/RF needed).

Reports: [UI-PARITY](../../artifacts/reports/UI-PARITY-2026-10-31.md),
[UI-ANIMATIONS](../../artifacts/reports/UI-ANIMATIONS-2026-10-31.md),
[STOCK-APPS-GRID-PARITY](../../artifacts/reports/STOCK-APPS-GRID-PARITY-2026-11-05.md),
[NATIVE-OMARCHY-UI](../../artifacts/reports/NATIVE-OMARCHY-UI-2026-11-08.md).

## Power, standby and PQ/network

- Physical standby/wake with the explicit wired PHY policy, MCU watchdog
  authority and suspend/resume ownership remain open. The new wired policy
  write and rollback pass host and ARM/qemu tests.
- The ~15 load average is a D-state `msleep` artifact, not CPU load. Do not use
  the load average as a health metric. The cold-boot `eth0` watcher is committed
  but not yet verified on a boot.

Reports: [POWER-STANDBY-CONTRACT](../../artifacts/reports/POWER-STANDBY-CONTRACT-2026-10-31.md),
[PQ-MPFW-TASK](../../artifacts/reports/PQ-MPFW-TASK-2026-11-09.md).

## Explicitly excluded

Telemetry, advertising, ACR, analytics, profiling, advertising IDs, sponsored
placements and ad delivery are out of scope, including as optional modules.
Local diagnostics and ordinary TV/network functions remain in scope.
