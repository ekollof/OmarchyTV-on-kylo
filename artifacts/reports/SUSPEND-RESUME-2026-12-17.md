# Suspend/resume quiescence: cycle audit, resume re-lock, wake sources

Status: current
Last verified: 2026-12-17
Supersedes: the resume-gap notes in the 2026-12-17 standby milestone
(MEMORY) for source/plat (implemented here, host-verified; live
re-test needs a permitted takeover boot)
Evidence: firmware + driver symbol analysis (offline), host tests,
on-TV suspend cycle 2026-12-17 (native boot, owner present).

## The cycle today

Core `sleep_cycle` (core/module.c): every STARTED module must have
suspend+resume hooks or the cycle refuses before any callback.
Suspend runs in reverse dependency order, then the entry write
(`mem` to /sys/power/state via mod_power's RAM-suspend primitive),
then resume in dependency order; a failed resume is logged and the
remaining restores continue.

Hook inventory after the 2026-12-17 fixes (all 28 coldfull modules
have hooks):

- Real work: display (snapshot restore, layer close/reopen, region
  re-set, EGL stop/start, scene recommit), panel (PWM close /
  reapply, optional power cycle), audio (owner teardown/recreate),
  audio_amp (I2C session teardown/reopen via generation reset),
  audio_mixer (broker child reap with bounded poll), cec (owner
  release/reacquire), power (the cycle itself).
- No-op by design (state survives RAM freeze in-kernel or is
  re-derived per use): settings (DB fd), network (NPC reconnect on
  failure), bluetooth (lazy HAL), app_launch (per-launch helpers),
  i18n/channels/epg/pvr/service_db (data only), ui_* (repaint on
  resume), ticker/clock/anim (timers), ir (fd + reader thread
  freeze/resume with the system), tuner (state re-derived on
  select), image_decode (stateless per call).
- plat: resume re-applies the cold panel set when plat.drm_init=1
  (panel timing registers can reset across suspend — the same
  failure class as the cold DE-height-0 bug). Runtime profile
  (drm_init=0) unchanged.
- source: suspend records a live slot; resume drops the slot cache,
  forces the HDMI frontend rehandshake (stock's bIsSTRON resume
  guard, ICE_VideoSelectSource @0x7d5a34) and re-runs the full
  connect path for the same type (including the cold VIU mode
  rebuild when cold_bringup is on). This replaces the observed
  post-wake failures (garbage video plane, inputs stuck until
  `reload source`).

## Observed on-TV (2026-12-17 cycle, before these fixes)

- Cycle entered RAM suspend and resumed (WoL wake). Post-resume:
  framebuffer/video garbage until a re-select; VIU input switching
  stuck (both HDMI selects showed the pre-suspend port) until
  `reload source`; amp silent until amp-init + re-select. All three
  are addressed by the resume hooks above (source re-lock, plat
  panel reapply, audio_source amp_init_done reset); live re-test of
  the exact post-wake state still needs a permitted native boot.

## Wake sources

Proven on this set: Ethernet WoL (magic packet woke the suspended
system during the 2026-12-17 cycle, after our tvssh helper sent it).
IR power, RTC alarm, and CEC are the remaining candidates:

- RTC: `NDAL_VideoExt_STBC_SetMcuWakeUpTime` (libNDAL_EX) arms an MCU
  wake timer (stock hotel/timer wake). Available to us via the same
  NDAL call if a timed wake is ever needed.
- WoL: `NDAL_VideoExt_STBC_SetMcuWoLOnOff` / `SetMcuWoWOnOff` exist;
  WoL worked without us arming it (NIC PME/MCU default on).
- CEC: **hardware/MCU wake, exists in stock.** There is no Linux
  IRQ-wake path (ntkdriver_nondovi imports no
  enable_irq_wake/device_init_wakeup, only waitqueue wakes; the
  kcec platform device exposes no power/wakeup attribute; no DT
  node carries wakeup-source). Instead the STBC standby MCU
  monitors the CEC line: `DRV_STBC_CecAutoOn` (ntkdriver_nondovi
  @0x5333a0) sends IPC 0xa6 to the MCU, reached from userspace via
  V4L2 ext ctrl `0xf170f21` (value byte nonzero = on) handled by
  `EX_PLAT_VBI_ext_ctrls` @0x61a138 in the same driver. Our
  `oa_cec_device_set_auto_wake` sends exactly that control
  (via /dev/video10, the NDAL OpenDevice(0,10) node), armed from
  mod_cec suspend (`cec.auto_wake=1`) and disarmed on resume.
  Live wake-from-CEC-packet proof still needs a permitted native
  suspend test with a CEC host attached.
- IR (USB/UART receiver) wake from RAM suspend is untested; the
  stock remote power key goes through the MCU/STBC path in standby
  (NDAL_VideoExt_STBC_PowerOffByKeypad/GetPowerOnEvent), which our
  direct Linux `mem` suspend bypasses. Verifying IR wake needs a
  permitted native suspend test with the owner pressing Power.

## State lockdown checklist (for future hook work)

- Kernel fds (DRM master, VIN, GPIO/I2C, netlink) survive RAM
  suspend; anything with a hardware sequencer (VIU mode rebuild,
  panel timing, amp register image, Mali EGL context) must be
  re-applied or recreated on resume — EGL stop/start already does
  this in display; amp via audio_source flag; VIU via source
  re-lock; panel via plat.
- Worker threads freeze with the system; synchronous joins in
  suspend hooks must be bounded (audio_mixer reap poll, audio_amp
  drain-first) or the prepare phase stalls past the watchdog.
- The MCU watchdog feeder (oa-wdtfeed) freezes during suspend; the
  2026-12-17 cycle survived a short suspend, but long suspends
  need the stock answer (STBC/SetWDT handling while asleep) before
  standby is declared safe for unattended use.
