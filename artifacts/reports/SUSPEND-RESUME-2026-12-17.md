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

## Power button handling (stock vs ours)

Stock has two distinct standby entries, both ending in MCU-owned
power state rather than a Linux suspend of the UI process:

- Remote (IR) power while on: UART IR → aurora input →
  StandbyController → `ICE_HardwareStandby` @0x74c625
  (NonVolatile shutdown, RTC sync, optional MCU wake timer via
  `PLAT_SYS_SetMcuWakeUpTime`) → `PLAT_SYS_PowerOffNow` @0x8c6e84:
  panel power sequence off, eth PHY down, unmount /conf +
  /mtd_rwarea + /buffer, sync, `reboot(LINUX_REBOOT_CMD_POWER_OFF)`
  (0x4321fedc). The kernel powers off; the STBC MCU keeps IR
  receiver, keypad ADC, LAN and RTC alive and re-powers the SoC on
  a wake event — a full cold boot follows, and aurora reads the
  wake reason via `PLAT_SYS_GetPowerOnEvent` @0x8c4240
  (NDAL_VideoExt_STBC_GetPowerOnEvent event table).
- Set keypad button: the ADC keypad is wired to the MCU
  (`DRV_STBC_GetAdcValue`); the MCU owns the press in every power
  state. While on, aurora's `PLAT_SYS_PowerOffByKeypad` @0x8c3d50
  (panel off + `NDAL_VideoExt_STBC_PowerOffByKeypad`) hands the
  shutdown to the MCU handshake instead of the reboot path.
  While off, the MCU powers the SoC directly — Linux never sees
  the press.
- A lighter `PLAT_SYS_PowerSavingNow` @0x8c61c4 (panel off +
  `NDAL_VideoExt_STBC_PowerSavingNow`, V4L2 ctrl 0xf170f19) also
  exists for low-power/quick standby; it is driver-level power
  saving rather than the full poweroff above.

Ours differs deliberately: remote Power (IR id 12) and CEC 0x36
enter **Linux RAM suspend** via `OA_SVC_POWER.standby()` (fast
resume, kernel wake sources restarted by the frozen drivers), not
MCU poweroff. Remote Power was previously unhandled in the UI and
is now wired in `skin_key` (host scenario asserts the routing).
Set-keypad presses while suspended/off are MCU events our Linux
cannot see; wake-from-keypad under RAM suspend depends on the MCU
wake path and is untested. If exact stock semantics are ever
required, the replacement is: arm MCU wake sources (WoL/RTC/CEC
auto), unmount, sync, `reboot(POWER_OFF)` — i.e. PowerOffNow —
instead of the RAM-suspend cycle.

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
  `oa_cec_device_set_auto_wake` sends that control with the kernel
  handler's 2-control framing (result in controls[0], value in
  controls[1]) via `/dev/video24` (the NDAL OpenDevice(0,10) node;
  `/dev/video10` is the MFC decoder and returns EINVAL), armed from
  mod_cec suspend (`cec.auto_wake=1`) and disarmed on resume.
  **Live result (2026-12-17): the arm does not take.** Both arm and
  disarm return driver result 0; dmesg shows
  `[DRV_STBC_CecAutoOn]ipc ret error(-2)`. Direct `/proc/nvtstbcipc`
  packets for 0xa6/0xa7 fail the same way, with/without holding the
  proc node, awake or at suspend-prep — while the channel-1 STBC
  GPIO query (`0xf170f10`) succeeds (`1,8,0,0`). No vendor userspace
  sender for `0xf170f21` exists in aurora/libNDAL_EX. CEC wake here
  is an MCU-poweroff mechanism; from Linux RAM suspend the Deck
  power button does not wake the set (verified: Deck `cecd` TX
  retries abort with the SoC asleep). Wake remains remote/WoL.
  The suspend entry side is proven: Deck suspend → directed
  `0x9d`+`0x36` → TV RAM suspend (see CEC-COLD-BOOT).
- IR (USB/UART receiver) wake from RAM suspend is untested; the
  stock remote power key goes through the MCU/STBC path in standby
  (NDAL_VideoExt_STBC_PowerOffByKeypad/GetPowerOnEvent), which our
  direct Linux `mem` suspend bypasses. Verifying IR wake needs a
  permitted native suspend test with the owner pressing Power.

## Idempotency audit (2026-12-17 follow-up)

Goal: any suspend/resume call sequence that the framework can
produce — including retries after partial failure and
resume-without-suspend — ends in a stable state.

Framework level is already sound: `suspend_order` only calls hooks
on STARTED modules, `resume_all`/`resume_module` only on SUSPENDED
ones, a failed prepare restores only successful transitions, and a
second resume after success is a no-op in `oa_module_resume_all`
(pending==0). The phases host test now asserts the public verbs
under repetition: resume-without-suspend, double suspend and
double resume all return 0 and end STARTED (`check-phases`).

Module hook fixes from the audit (direct double-calls were not all
safe):

- ticker/ui_clock: resume unconditionally re-added the timer
  (leaking the previous one on double resume) → early return when
  a timer already exists.
- ui_engine: resume re-bound the display and re-entered the skin
  unconditionally → early return unless suspended.
- ir / audio_amp: resume delegated to start, which refuses
  double-publish/double-start with EBUSY → early return when
  already published/live.
- audio_mixer: resume returned EBUSY when a broker child was
  already live (the already-resumed state) → return 0 when active
  with a child; EBUSY only for a child without active service.
- cec: resume re-ran acquire when a session was already open →
  early return when session_open/opening.
- Already safe: display (fd/snapshot/EGL guards), panel (PWM
  close guarded, register reapplies idempotent), audio (owner
  NULL checks + recreate-on-resume), audio_amp teardown
  (NULL-guarded), lua (arm_pump timer guard), ui_anim (arm
  guard), and all no-op data modules.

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
