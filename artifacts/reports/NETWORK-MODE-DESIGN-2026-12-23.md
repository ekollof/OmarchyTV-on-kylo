# Network (display-off) mode — design proposal — 2026-12-23

Status: implemented, deployed and on-TV tested 2026-12-23
(core subset suspend/resume, power iface v2 + WoL watcher, panel
standby-force, ui_omarchy Settings row + first-key wake);
gate `power.network_mode=1` live on the TV after tests passed
Last verified: 2026-12-23 (on-TV: entry/exit x10 with owner-visible
panel cycling, ssh/telnet/ping/MCP live in mode, key/WoL/ssh wakes,
RAM standby + WoL same-boot resume with correct picture)
Evidence class: firmware symbols + current tree inspection

## Goal

A soft-off mode where the panel, display planes, inputs and
audio output are off, but the SoC keeps running userspace:
networking (DHCP/DIAL), dropbear SSH, telnetd, oa-yt/mcpd and
the watchdog feeder all stay live. Wake returns to the exact
pre-mode picture (source, HDR state, UI screen) without a
reboot or reacquisition churn.

Non-goals: kernel RAM suspend (existing standby, unchanged),
WoL-only wake (network stack must stay *up*, not just armed),
any change while the mode is off.

Invariant: entering/exiting network mode must never drop
SSH/telnetd — they are stock-init processes in the takeover
keep-list (`init dropbear telnetd udhcpc wpa_supplicant`,
takeover-full.sh), outside the module graph, so module
suspends cannot touch them. The core loop, wdtfeed and
brokers also stay up; only the named subset suspends.

## Stock precedents (firmware)

- `SCREEN_OFF` is a stock energy-saving picture mode
  (`_ice_PQ_SetEnergySavingMode` @0x774120,
  `ICE_PictureControlSetEnergySavingMode` @0x778620): panel
  dark while the system runs — the concept exists in stock,
  as a picture setting rather than a power mode.
- `ice_Backlight_NotifySuspendMode` @0x7e57ec drives backlight
  notifications around suspend; `DEV_PANEL_PanelBackLightPowerSet`
  is the panel power primitive used on both suspend and resume.
- STR (`idtvSuspend`/`idtvResume`) is the wrong tool here:
  kernel-freeze by design, network stack frozen except MCU
  WoL. Network mode is userspace-only suspension.

## Module disposition

Suspend (via existing hooks, verified in tree):

| Module | Suspend effect today | Network-mode note |
|---|---|---|
| display | egl_stop, snapshot, black fill, FBIOBLANK, close layer | keep scene snapshot for resume paint |
| panel | PWM close; full power-off only if `panel.standby=1` (coldfull currently 0) | force panel_power_off for this mode (see below) |
| source | records resume_relock; watcher stops in quiesce | also drop HPD? see open question 2 |
| ui_omarchy | unregister skin, release engine | state blob already preserved (v9) |
| saver | stops idle paint | — |
| audio_amp | mute-down then teardown (2026-12-22) | reuse |
| audio / audio_source | ALSA session suspend hooks exist | amp already muted |
| tuner | LNB off (2026-12-22) | — |
| bluetooth | suspend hook exists | optional; keep if BT remote wake wanted |

Keep running: core/host, plat (idle PQ), network, power,
settings/service_db, channels/epg (harmless), ticker, ir
(wake source, below), cec (see open question 1), lua
(idle), spi, graphics/ui_engine (underpins suspended UI
resume), app_launch/bluetooth (idle).

External processes (untouched by design): dropbear, telnetd,
udhcpc, oa-yt, oa-mcpd, oa-dial, oa-wdtfeed, oa-nambroker,
audio broker. wdtfeed keeps beating because the SoC never
sleeps — watchdog risk is lower than in RAM standby. The
on-TV MCP server (oa-mcpd, port 8741) therefore stays active
in the mode; a `tv_network_mode` MCP tool (on/off) is its
remote entry/exit path alongside ssh/telnet. Note MCP key
injection in the mode acts as a wake-only press, and panel
captures have nothing to capture while suspended.

## Wake sources (entry/exit triggers)

Exit (any of):
1. IR: any key. mod_ir is *not* in the suspend subset; the
   core dispatch intercepts the first key while in network
   mode, exits the mode, and consumes the key (wake-only
   press, same convention as external-viewing keys).
2. WoL magic packet: AF_PACKET watcher thread in mod_power
   matching our MAC pattern (userspace, SoC awake — trivially
   reliable vs the STR path). Configurable stop.
3. Explicit: `oa-client network-mode off` over ssh/telnet
   (control verb on mod_power via core dispatch).
4. Optional failsafe timer (`power.network_mode_max_ms`,
   0 = none) so a forgotten mode cannot strand the panel.

Entry: Settings row "Power mode: Normal / Network (display
off)" in ui_omarchy (next to Sleep timer), plus the same
`network-mode on` control verb. No long-press heroics in v1.

## Implementation plan

1. Core: `oa_sleep_iface` gains `cycle_subset` (named module
   list, no kernel entry; enter callback is a no-op success).
   Reuses sleep_cycle suspend/restore ordering; modules
   without hooks in the subset are refused preflight like
   RAM standby. (services.h host.sleep v2, additive.)
2. mod_power: `oa_power_iface` v2 adds `network_mode(int)`;
   owns the WoL watcher thread + mode flag; idempotent
   entry/exit, refuses while a RAM standby cycle is active.
3. mod_panel: force full panel power-off for network mode
   without flipping the permanent `panel.standby` config
   (which also governs RAM standby): set the ctx standby
   flag around the subset cycle from mod_power via a small
   panel iface addition, or a control verb. Resume already
   replays the recovered power-on sequence.
4. mod_ir/core dispatch: first-key wake intercept while the
   host is in network mode (host flag set by mod_power).
5. ui_omarchy: Settings row + paint suppression is automatic
   (module suspended). On resume, m_resume re-registers skin
   and paints pre-mode screen (state blob), source relocks
   through the existing m_resume path (pulse + frontend +
   fetch-stable + tails).
6. Config: `power.network_mode = 0|1` master gate (default 0
   until tested), `power.network_mode_max_ms` failsafe.

## Risks / open questions

1. CEC: keep the worker running as a wake source (CEC power
   key) or suspend it with keep-open semantics? v1 proposal:
   suspend with keep-open (existing machinery), wake via
   IR/WoL/ssh only; CEC wake can follow once tested.
2. HDMI RX while "inputs off": sink still sends TMDS into a
   suspended scaler. Stock SCREEN_OFF keeps the pipeline
   configured. Options: leave RX locked (simplest, tiny power)
   vs HPD-low all ports (sinks standby, but reacquire churn on
   wake — the thing this design exists to avoid). v1: leave
   locked; source watcher is suspended so no churn.
3. EGL stop/start on display resume is the riskiest step
   (display reload has wedged before at egl cleanup; suspend
   uses the same stop path but resume reopens cleanly in RAM
   standby tests). Mitigation: test entry/exit 10x in the
   session below before leaving it enabled.
4. Panel power sequencing on soft-exit must replay the
   recovered order (PWM restore before backlight), which
   panel_power_on already does.
5. Audio pop on amp mute-down/up: bounded by the existing
   mute job; verify audibly in test.

## Test plan (later today, owner present)

1. Enter via Settings row; confirm panel dark within ~2 s,
   no HPD churn in log, HDMI devices stay locked (no
   reacquire bursts in oa-full.log).
2. While in mode: ping, ssh login, telnet login, DIAL
   discovery, oa-yt `/favicon` or stream probe — all live.
3. Wake via IR key: picture returns on the pre-mode source
   (HDMI2 SDR colours; repeat once on HDMI1 HDR), UI screen
   restored, no reselect needed.
4. Wake via WoL magic packet; wake via ssh
   `oa-client network-mode off`.
5. Entry/exit x10 stress (watch for EGL/display wedges);
   then a normal RAM standby + WoL cycle to confirm the
   existing path is unaffected.
6. Leave mode off (`power.network_mode=0` default) until
   steps 1-5 pass; only then consider default-on.

## Implementation note (2026-12-23)

As built, `ui_omarchy` is *not* in the suspend subset: it stays
live with paint/clock suppressed (`net_mode` flag from the
`OA_POWER_NETWORK_ON/OFF` events) so the first IR key can wake
and be consumed in `skin_key_ex`/`skin_key`. Suspended subset:
display, panel, source, saver, audio_amp, audio, audio_source,
tuner, bluetooth, cec. Entry is refused unless
`power.network_mode=1`; exit via any IR key press, WoL magic
packet (AF_PACKET watcher in mod_power), `network-mode off`
control verb, or the `power.network_mode_max_ms` failsafe.

## Universal suspend-contract audit (2026-12-23)

Owner proposal: every module should serialize state, release
resource holds, and sleep in `suspend`, for network mode and
for complete suspend/wake alike. Audit of the cold-boot set
(30 modules): every module already registers suspend+resume
(the RAM-standby preflight requires both), and all but plat,
power and app_launch register quiesce. Depth varies:

- Real release/restore: display, panel, source, ir, audio,
  audio_source, tuner, bluetooth, cec, audio_amp, ui_engine,
  ui_omarchy, ui_anim, ui_clock, ticker, lua (save/restore on
  panel/audio/cec/ticker/ui_clock/lua/ui_omarchy/power).
- Passive flag-only: image_decode (sets `suspended`).
- No-op stubs: settings, service_db, channels, epg, i18n,
  audio_curve, network, saver, plat, power, app_launch.

The stubs are defensible only where the module is provably
stateless or its holds are quiesce-managed: settings/
service_db/epg/i18n/audio_curve run bounded cleanup threads
joined via quiesce, then serve read-only data; plat/power
holds (vendor HAL/STBC) must *not* be released across RAM
suspend. Genuine gaps:

1. app_launch keeps a reap timer across a no-op suspend (and
   has no quiesce): suspend should delete it, resume re-add.
2. plat/power lack quiesce (acceptable today: no workers, but
   undocumented — a future worker would silently break the
   ABI3 gate).
3. Most modules lack save/restore. Not needed while RAM (or
   the running process) persists across suspend; needed only
   for state that resource release invalidates — those
   modules rebuild it in resume instead (source relock,
   display snapshot, panel sequence).

Proposed contract — three suspend classes, declared per
module: KEEP (plat, network, power, core-adjacent: suspend is
refused or no-op by design), RELEASE-RESTORE (owns threads/
fds/handles: quiesce joins workers, suspend releases holds
and clears transient state, resume re-acquires in phase
order), PASSIVE (stateless/read-only: flag-only suspend,
explicitly asserted to hold no timers/threads/fds). The
network-mode subset is then exactly the RELEASE-RESTORE set
minus what the mode needs live, and RAM standby's preflight
gains meaning beyond hook presence.

Implemented offline 2026-12-23 (not deployed): app_launch is
RELEASE-RESTORE — quiesce/suspend delete the reap timer,
resume re-arms it (suspended flag makes repeats safe), host
test extended to assert timer counts across suspend/resume;
plat is KEEP with an immediate-return quiesce documenting the
process-global HAL (m_stop rationale updated); power is KEEP
with a quiesce that stops the network-mode WoL watcher and
vetoes -EAGAIN until it exits (~500 ms poll bound), after
which m_stop joins synchronously. check-app-launch,
check-power and check-phases pass; ARM build clean. The
PASSIVE-class assertion test (tests/passive_suspend.c,
check-passive-suspend) then landed: fresh host per module,
asserts zero owned timers after start and identical counts
across suspend/resume (repeat-safe) for settings, service_db,
channels, epg, i18n, audio_curve — all pass (fixtures:
synthetic service-db schema, real langprofile via
$(LANGPROFILE), synthetic AQ pattern from
tests/audio_curve_module.c). Remaining follow-up: per-module
class comments beyond the three fixed here.

## On-TV test results (2026-12-23, deployed via deploy-netmode.sh)

Deployed hashes: core 8fbc6ec6, oa-mcpd 93583bcd, mod_power
e512a100 (after link fix below), mod_panel 1ffde38f,
mod_ui_omarchy 09915130, mod_app_launch 73a5a00b, mod_plat
6e3fc0a4. Backups on deployment host:
~/tv-backups/netmode-20261223-200531 (full pre-deploy set) and
…-200833 (mod_power delta). TV manifest fully verified after
install; on-TV `--check` PASSED.

Two deploy incidents, both caught live and fixed:

1. Streamed installs land mode 600; the new core lost +x, exec
   failed (127) at reload-suite, supervise exited no-fallback,
   watchdog rebooted and the gate booted stock (oa_fail=1).
   Recovery: chmod 755 core/oa-mcpd, oa_fail:=0, reboot -f
   (stock ignores plain reboot — documented). deploy-netmode.sh
   now chmods 755/644 after install. Note: forced reboot also
   dropped a just-appended conf line (UBIFS not yet synced);
   append + sync.
2. mod_power's WoL watcher needs pthread/dl symbols; its link
   rule lacked -pthread -ldl (on-TV --check FAIL undefined
   symbol). Fixed in the Makefile (mirrors mod_cec); rebuilt
   mod_power deployed as a changed-only delta.

Activation that worked: reboot -f into native (gate 0/0), then
core config is parsed at core start — appending
power.network_mode to the conf needs sync + a core relaunch
(reload-suite) or reboot, not just a mod_power reload.

Test outcomes (all pass):
- Entry via MCP tv_network_mode: panel dark, subset suspended
  (display/panel/audio/audio_source/source/tuner/bluetooth/
  audio_amp/cec/saver), ui_omarchy+ir+power+network live.
- In mode: ssh, telnet (2323), ping, MCP tv_status all live;
  oa-dial/wdtfeed/mcpd processes present.
- Wake by injected key (MCP tv_key; same core dispatch path as
  the physical remote): wake-only press, rc=0, subset restored.
- Wake by WoL magic packet (userspace watcher): restored.
- Wake by ssh control verb: ok (also the x10 stress verb).
- Entry/exit x10 via ssh: 10/10 ok, owner saw the panel turn
  off and back on every cycle; no EGL/display wedges; UI home
  capture clean afterwards.
- Regression: POWER-key RAM standby + WoL wake resumed
  same-boot (boot_id unchanged), HDMI2 SDR tail re-applied,
  fullscreen video resumed with correct colours.

Open follow-ups: physical-remote wake not separately pressed
(MCP injection shares the dispatch path); HDMI1 HDR entry/exit
cycle not yet exercised; amp pop on mute-down/up not audibly
checked; CEC wake from network mode intentionally not in v1.

## Alternatives considered

- Kernel STR with wake-on-LAN only: fails the requirement
  (network stack frozen, no ssh/telnet while in mode).
- Panel-backlight-off only (SCREEN_OFF clone): display/EGL,
  HDMI RX polling and UI paint all keep running — burns the
  power this mode exists to save and keeps acquisition churn.
- Display-layer blanking without module suspends: leaves
  source watcher/front-end pulses live behind the UI.
