# Native standby contract — firmware recheck, 2026-10-31

Last verified: 2026-12-21 (host, ARM/qemu); original contract is firmware evidence.
Status: **current static evidence and offline cycle tests**, not hardware
acceptance or a complete native standby implementation. No TV access, device
calls, deployment or recovery changes.

Source: this TV's extracted vendor:/com.nvt.idtv/aurora.elf, MD5
64c252340d3af6c5d66072611b7bad7a. The saved Ghidra program reports the same hash.
DumpFirmware.java ran read-only/noanalysis with decompilation and ARM instructions.
Raw output: ../analysis/power-2026-10-31. Saved function prototypes are not trusted.

## Actual ordering and ownership

| function | address | role |
|---|---|---|
| ICE_HardwareSuspendToRam | 0x7531b4 | public wrapper, forwards two arguments |
| ice_hardware_SuspendToRam | 0x752f70 | outer preparation, RAM write, outer restoration |
| idtvSuspend | 0x752824 | device/network/app preparation before write |
| idtvResume | 0x752b88 | device/network/app restoration after write |
| PLAT_SYS_MCPU_MonitorTask_Reset | 0x8c5244 | changes internal monitor task state under mutex |
| PLAT_SYS_SetMcuWakeUpTime | 0x8c35dc | packs fields for NDAL STBC call |

The outer function parks CI, disables IR, conditionally disables remote reception
for the boot-logo path, and shuts down NVRAM. It converts/programs wake time,
syncs, opens/caches the power-state fd, sets monitor state, resets CI readiness,
then calls idtvSuspend **before** writing three bytes to the power fd. Immediately
after write it records video resume time and calls idtvResume. Finally it restores
monitor state, initializes NVRAM, cleans UART receive state, enables IR and sends
middleware key 0x21f. The write result is not checked on this path. Even open
failure goes through outer restoration, so reaching that restoration is not
proof that RAM sleep occurred.

Instruction anchors: idtvSuspend call 0x75308c; write setup/call
0x753090–0x753096; video timestamp and idtvResume 0x75309a/0x75309e.
The boot-logo remote enable counterpart is in the resume stage, not simply an
unconditional inverse immediately following write.

idtvSuspend also:

- Coordinates an app/network command on a conditional path and checks app state.
- Selects MCU Wi-Fi power policy from wake preference, dongle type and connection;
  the non-wake path can suspend and unload Wi-Fi components.
- Backs up picture settings, programs MCU WoL/WoW, ejects Bluetooth, selects PHY
  policy and conditionally enters Wi-Fi standby.
- Handles boot-logo/backlight state, powers down the amplifier and LNB, suspends
  demod/tuner, closes VBI, runs conditional commands and clears an OSD plane.
- Coordinates remote devices, IR simulation, UART send synchronization, Bluetooth
  shutdown and pending LED timing. A remote-device condition can keep it waiting.

idtvResume resumes UART send, updates wake reason/key, triggers tuner recovery,
resets Wi-Fi and processes conditional app/boot-logo paths. It restores PCR state,
HDMI hotplug/backlight/OSD state, amplifier, source-specific VBI/teletext, HDCP and
MCU read/write database state, remote devices and further app wake decisions.
These are real responsibilities, not empty middleware notification hooks.
Their internal state dependencies are not reusable independently merely because
dynamic symbols exist in Aurora. All non-telemetry/ad feature scope stays intact.

## Wake/network policy: preserve the distinctions

ICE_HardwareWakeOnNetworkSettings at 0x74e618 forwards its **second** argument to
_HW_EnableWoL (0x74e3d8) and its **first** argument to _HW_EnableWoW (0x74e538).
Those helpers update cached policy, not the MCU immediately. Defined globals are
_gb8EnWoL at 0x17964e4 and _gb8EnWoW at 0x17964e8. Getters at 0x74e4b8 and
0x74e654 read those policy values. Do not collapse the two arguments into one
undifferentiated wake flag.

Literal pools independently confirm the global association: 0x752b08 points to
_gb8EnWoW and 0x752b80 to _gb8EnWoL; the setters' corresponding pointers are at
0x74e5b8 and 0x74e458. Raw objdump bytes are in oa-power-policy-literals.txt.

idtvSuspend programs PLAT_SYS_SetMcuWoLOnOff/WoWOnOff from that policy and calls
PLAT_SYS_SetEth_PHY_Power_STR with the predicate **WoL == 0**. The PHY wrapper
(0x8c6ca8) opens AF_INET/SOCK_DGRAM, builds an eth0 ifreq whose data points at
four words {1, bool(argument), 0, 0}, and issues private ioctl 0x89f0. The target
driver follow-up below resolves this opcode's next-suspend policy and polarity;
it is not a generic immediate PHY power API.

The WoL/WoW platform wrappers call NDAL_VideoExt_STBC_*; the WoL wrapper at
0x8c7440 forwards its incoming r0 and returns the saved scalar result at
0x8c7458, despite Ghidra's void prototype. Wake-time packing likewise returns
the saved NDAL scalar at 0x8c363e. Do not import guessed prototypes from this
decompile, or invoke the cold STBC path: prior hardware resets remain relevant.

## Target Ethernet driver follow-up

vendor:/modules/ntkethmac.ko was extracted from the NAND-backed offline helper;
the extracted and imported copies both have MD5 2efe1ee138ee29c2d490f6e4a667a38d.
New Ghidra project /tmp/opencode/ghidra_eth, Eth / ntkethmac.ko. Its ELF .text
symbols map at +0x10028 in this import, not the offsets used for other drivers.

| symbol | ELF .text offset | Ghidra address |
|---|---|---|
| synopGMAC_linux_do_ioctl | 0x726c | 0x17294 |
| nvt_private_ioctl | 0x6ec0 | 0x16ee8 |
| synopGMAC_suspend | 0x6354 | 0x1637c |
| synopGMAC_resume | 0x5c90 | 0x15cb8 |

The ioctl dispatcher checks the device/private state and IFF_UP, then routes
0x89f0 to nvt_private_ioctl. The private handler reads ifreq.data at ARM offset
0x10 and copies 16 bytes from userspace. Opcode 1 accepts value 0 or 1 and stores
phy_pwd_down; invalid values return failure. It does not immediately power down
the link. Instruction anchors: copy length 0x16f3c, value compare 0x17034–0x17044;
the two value paths store the flag and log next-suspend policy.

During driver suspend, the running-interface path detaches the device, disables
IRQ/work/timers, stops DMA and reclaims descriptors. It enables PMT/magic-packet
detection and MAC power-down, then checks phy_pwd_down: zero keeps PHY power;
nonzero calls nvt_internal_PHY_power_down. Consequently Aurora's WoL==0 predicate
means a WoL-enabled standby programs {1,0,0,0}, preserving PHY power while the
driver arranges MAC wake detection.

Resume restores clocks, invokes SysPlat_Init_Ethernet_Phy, reinstalls MAC address
and DMA queues/configuration, refills RX, disables MAC power-down, reattaches the
device and restarts IRQ/timer handling. This is the kernel device-PM responsibility,
not an instruction to duplicate its register writes in userspace. Its return or
a successful private policy ioctl does not prove wake/network acceptance.

Other private opcodes are different: 2 immediately powers down PHY, 3 reads a
register, 4/5 write registers and 6 runs substantial MAC/DMA/clock shutdown. Do
not sweep them or treat all private ioctls as harmless queries. No private ioctl
was issued on the set for this investigation. __gnu_mcount_nc causes misleading
decompiled argument/prototype recovery here; entry register/offset/branch
instructions and symbol relocations were checked instead.

## Two misleading helper names

PLAT_SYS_MCPU_MonitorTask_Reset does not issue a watchdog-disable packet. With
its mutex available it sets an internal word at 0x197d828 to 0xff for a nonzero
argument and masks it with 0xf for zero. It logs if the mutex is absent. This is
distinct from the previously verified MCU watchdog packet/tool in AGENTS.

DEV_Uart_SuspendSend (0x85f404) increments a counter and waits on a semaphore;
DEV_Uart_ResumeSend (0x85f474) increments another counter and signals it. These
helpers synchronize the vendor sender; their names do not imply an MCU suspend
packet to replay. They are also distinct from the outer DEV_Uart_ResumeClean.

## Implementation consequence and remaining work

The earlier mod_power slept inside its ordinary suspend callback, bypassed
quiescence from the service path, left host state suspended after return and
announced ON before other modules restored. Those software integration defects
are now corrected; device-specific preparation/restoration still remains open.

The host now has an internal oa_module_sleep_cycle engine: a final entry callback
after preparation, transition ledger, provider-first restoration after wake or
entry/preparation failure, separate phase results and mutation/nesting guards.
It preserves modules already suspended, handles pending shutdown cancellation
and refuses active modules without paired hooks before any preparation callback.
Nine added real-DSO/fake-entry groups pass host, ASan/UBSan and ARM/qemu; details
are in MODULE-SAFETY and raw ../analysis/sleep-cycle-2026-10-31.

The host now publishes host.sleep v1 through the existing service registry;
mod_power holds/requires it, preserving public module ABI. Its service and CLI
standby command run the notified cycle. Ordinary power hooks do not write RAM
state or emit ON. Final entry performs sync/open/write(mem)/close once; failed
or short writes do not increment the accepted-request counter. A publication
failure retains an existing peer service and releases the coordinator hold.

STANDBY is emitted before preparation; ON follows restoration of prior state.
Failed restoration emits RESUMING instead. Notifications run while the cycle
still pins lifecycle mutations; recursive standby is refused. Preflight rejection
emits no events. Manual suspend/resume run hooks only, never the RAM entry; manual
repair after a failed cycle does not yet emit a new ON notification.

Seven new integration groups in tests/power_cycle.c link actual mod_power with
wrappers for power-state open/write/close and sync, plus real dependency DSOs.
They assert all modules are suspended at entry, exercise both service/CLI and
manual hooks, preparation/open/short-write/write/restore failures, notification
order and recursion, disabled/incomplete-hook refusal, preexisting suspended
state and failed-publication/missing-coordinator cleanup. Full strict host suite,
ASan/UBSan regressions and ARM/qemu power/phase tests pass. No power-state syscall
or sync reached the host or TV. Logs: ../analysis/power-service-2026-10-31.

Modules without hooks still need explicit quiescence/ownership decisions,
especially workers and HAL owners, rather than guessed no-op hooks. Local
power.is_available reflects the enable/target guard plus coordinator availability,
not full-system hardware readiness. Config parsing is global/append-only across
host init; multi-case integration fixtures override config_get to isolate the
enable guard. They do not claim to validate parser reinitialization semantics.

Next: establish the native wake-setting source/MCU ownership without relying on
live Aurora; map device prep/restore to modules, implement remaining hooks and
complete frontend recovery-state signaling. Independent RAM/wake/
network/hardware acceptance remains a future authorized test. This research does
not authorize standby on the in-use set or full system migration.

## Wired wake preparation, 2026-12-21

OpenAurora previously entered RAM suspend without selecting the Ethernet PHY
policy described above. On the target, the power service now applies
`0x89f0` to an administratively up `eth0` with words `{1, 0, 0, 0}` after
module quiescence and before sync or opening the power-state node. A driver
error aborts RAM entry and the coordinator restores the modules. Missing or
down Ethernet permits standby with a warning.

Host and ARM/qemu power-cycle tests verify the request layout and ordering,
driver-error rollback, and standby with Ethernet absent or down. The reported
TV was unreachable after a WoL attempt. This does not distinguish failure to
wake from failure to recover networking. Deployment and live acceptance of
this change remain pending.

## WakeOn / PowerUpMode setting keys recovered, 2026-12-21

Source: aurora.elf MD5 64c252340d3af6c5d66072611b7bad7a, Ghidra
read-only/noanalysis (DumpFirmware/FindCallers), instructions checked
at the cited addresses.

- WoL: single writer chain `_gb8EnWoL` (0x17964e4, extern) ←
  `_HW_EnableWoL` (0x74e3d8, WRITE @0x74e416) ←
  `ICE_HardwareWakeOnNetworkSettings` (0x74e618; arg2 → WoL, arg1 →
  WoW) ← `EASIControlInterface::setWakeOnNetworkSettings` (0x97ef14)
  ← `setSelectedNetworkDevice` / `enterStandbyMode`. Value source:
  `Profile_IsWakeOnEnabled` (0xc67f14) caches (BSS init −1) the
  swprofile int at category `Config/Connectivity/WakeOn`
  (literal 0x14c0e1f), key `WakeOn` (0x14c0e33), profile
  `swprofile` (0x12907a0). Semantics: 1 = WoL enabled.
- PowerUpMode: `Profile_GetPowerUpMode` (0xc6597c) reads swprofile
  category `Config/PowerUpMode` (0x14be9ad), key `PowerUpMode`
  (0x14be9b4), default-on-read 1; `ICE Powerup Mode(0-off/1-last/2-on)`
  string confirms enum; Nebula map table at 0x155159d is identity
  [0,1,2]. Shipped dump profile values: WakeOn=1, PowerUpMode=0.
- EFSL encoding correction: shipped profiles mix ROMProfile entries
  (type byte 2..4, value by file offset — TunerType string) with
  AnyProfile entries (type 0x105/0x205/0x305, small values inline
  at +12; `ROMProfile::readValue` uint& overload @0xc5e304 checks
  byte4 == 5 and loads [entry+12]). Our parser previously rejected
  byte-5 entries outright (tuner_identity only worked via its
  MXL661 fallback); `oa_efsl_read_value` now accepts both forms.
- Native wiring: mod_power reads WakeOn from
  `/conf/mb230_swprofile.bin` (config `power.wol` 0/1 overrides;
  unreadable/missing keeps PHY powered, preserving deployed
  behavior) and writes stock predicate word1 = (WakeOn == 0).
  Socket/close failures in the preparation now warn and proceed
  (stock's caller ignores the wrapper result entirely; only a
  driver policy-ioctl error still aborts entry + rollback).
  Host check-efsl (incl. synthetic + corpus WakeOn/PowerUpMode)
  and check-power (incl. power.wol=0 override row) pass.
  Deployment and live WoL acceptance remain pending: the set is
  suspended on the pre-fix module with PHY unpowered (magic
  packets get no response; Steam Deck WoL→CEC wake also did not
  fire), so live test waits for a physical POWER wake.

## Live WoL deployment and post-wake wedge, 2026-12-21

Deployed to the set (atomic rename + manifest update, separate-connection
hash verification each time; backups retained in /tmp until reboot):

- `mod_power 5519d406…` (PHY policy only): suspend/IR-resume clean, but
  WoL never fired (packets at entry+1 s and entry+80 s both missed).
  Missing half recovered from firmware: stock `idtvSuspend` @0x7528d0
  calls `PLAT_SYS_SetMcuWoLOnOff` (aurora.elf 0x8c7420; arg forwarded
  unchanged @0x8c7440, return ignored by caller) before the PHY ioctl,
  reaching `NDAL_VideoExt_STBC_SetMcuWoLOnOff` (libNDAL_EX.so MD5
  `e6a465861d1869b8b138b3f299c89f87` @0x4db5aaa0, V4L2 ext-ctrl
  0xc0185648 to the STBC device plat already opens). The other
  `SetMcuWoLOnOff(0)` caller is long-press power-off
  (`ice_LocalKeyEventGetThread` @0x77d3ac), not a resume ack;
  `idtvResume` has no WoL/STBC call.
- `mod_power 4dfdc0e8…` (NDAL call in the entry path): WoL wake fires
  and the kernel resumes (pre-opened SSH connection survives and
  completes key exchange on the same boot; `RAM entry write returned 3`
  in clean cycles), but roughly half the cycles reset seconds later
  (boot_id changes; gate stays 0 because each reset boot proves
  itself). Live beat watching shows `oa-wdtfeed` beats cease after
  the WoL wake in failing cycles while continuing in clean ones.
- `mod_power 76cbb848…` (current): MCU programming moved to module
  start/`wol_program_mcu` (setting persists across suspend; entry
  path keeps only the local PHY ioctl). Still alternating ~3/6 clean
  WoL resumes. A 30 s wdtfeed window did not change the rate, and
  `cec.auto_wake=0` A/B did not either (arm already fails EIO via the
  raw ext-ctrl; stock `_HW_MCU_SetCECAutoPwrOnOff` @0x74fd4c only
  writes the persisted DB policy bit).
- Decisive variation: with the MCU watchdog disarmed (`wdtctl
  disable`, `oa-wdtfeed` stopped) one WoL cycle wedged hard —
  userspace frozen, panel dark, further WoL packets inert, owner
  power cycle required — proving the post-wake reset under the
  armed watchdog is recovery from a real stall, not the cause.
  Kernel log capture (`artifacts/analysis/wol-2026-12-21/`) shows the
  STBC IPC layer NACKing `DRV_STBC_CecAutoOn/Off` (cmds 0xA6/0xA7,
  `ipc_send_and_wait_reply` reply mismatches) around suspend/resume
  in both clean and failing cycles.

Current status: WoL wake works (magic packet always wakes the set;
`ensure_awake` succeeds on every attempt, by clean resume or by
reset-to-proven-boot). Clean same-boot resume is intermittent
(~50%, often alternating). Open root-cause thread: STBC IPC reply
desync on the WoL resume path wedging IPC waiters (wdtfeed writes
included); next steps are kernel-driver (`nvt-stbc-ipc` /
`ipc_send_and_wait_reply`) timeout/queue analysis, not more
userspace timing tweaks.

## 2026-12-22 firmware-proper entry sequence

Recovered stock order from `idtvSuspend` @0x752824 /
`idtvResume` @0x752b88 and implemented the missing pieces
(no suspend cycles run on the TV for this change):

- PHY policy (`0x89f0` opcode 1, ntkethmac @0x16ee8: word1=1
  powers PHY down next suspend) + MCU WoL **and WoW**
  (`PLAT_SYS_SetMcuWoLOnOff` @0x8c7420 is a thin forward to
  `NDAL_VideoExt_STBC_SetMcuWoLOnOff`; WoW counterpart exists)
  now run in `iface_standby` *before* module suspends, matching
  stock (before RmDev_Suspend). Previously: MCU at start only,
  PHY ioctl at entry after suspends — the entry-time NDAL STBC
  call is the one that stalled the shared MCU IPC live
  (2026-12-21). Policy failure now aborts before anything
  suspends (test expectation updated: empty sequence, no write).
- fb0 zero-fill + sync in `enter_ram` (stock:
  `cat /dev/zero > /dev/fb0` + `sync` before RmDev_Suspend).
- Tuner suspend/resume: LNB_EN off/on via RT5047 GPIO ops
  (stock `PLAT_NIM_SetLNBVoltage(0)` sends NIM cmd 0/Dval=0 to
  the NIM thread @0x8a3320; our backend is GPIO-only). Demod
  needs nothing: nim_tune already leaves it in standby.
- Amp suspend: bounded mute-down job before teardown (stock
  `DEV_AMP_PowerDown(amp,1)` @0x84f904 vtable op; register-level
  standby not recovered — hardware mute GPIO is our backend
  equivalent).
- `ice_PQ_BackupSettings` @0x775360 is a RAM-to-RAM snapshot
  of the 0x58-byte PQ settings struct (suspend: save; wake
  key 0x21f in KeyEventDispatch: restore). Ours is equivalent
  via settings DB + PQ tails re-pushed on relock.

Host: check-power (updated wraps/sequences), check-tuner-*,
check-audio-amp pass. ARM mod_power b05b8a8e / mod_tuner
e09b78fb / mod_audio_amp 989c9d6b deployed by reload only
(WoL start-programming verified in log, rc=1).

Live cycle 2026-12-22 (owner-authorized test): standby +
WoL magic packet -> clean same-boot resume (boot_id
ef597e6f unchanged, gate fail 0, HDMI2 relocked rc=0,
owner-verified colours with no reselect needed). Log shows
the new order end-to-end: PHY policy + MCU WoL + MCU WoW
disabled at [29190] before entering RAM suspend [29365],
all-ports hotplug pulse finished [36716] and resume re-lock
rc=0 [38278] after wake. One clean cycle does not by itself
prove the ~50% stall fixed (baseline could pass by chance);
the STBC IPC reply desync above remains open pending further
cycles.
