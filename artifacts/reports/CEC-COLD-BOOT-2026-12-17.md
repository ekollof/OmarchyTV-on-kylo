# Cold-boot CEC: first-opener acquire, announcement, rc.local assessment

Status: current
Last verified: 2026-12-17
Supersedes: the "cec.enable remains 0 in every shipped profile" limit in
CEC-FIRST-OPENER-2026-11-12 (implementation/config only; live cold-boot
CEC traffic still requires a permitted takeover)
Evidence: firmware (aurora MD5 `64c252340d3af6c5d66072611b7bad7a`; dumps in
`artifacts/analysis/dpsource-2026-12-16/plat_cec_init.txt`,
`ice_cec_openmodule.txt`), host tests, and on-TV cold-boot runs under the
native takeover (2026-12-17 evening): cold acquire with the userspace
mknod fix, peer `0x84` replies, and a full Deck-suspend → TV RAM-suspend
cycle driven by directed CEC `0x9d`+`0x36` (see Open). Deck-side
corroboration from read-only SSH of `cecd`/`cec-DP-1` journal lines.

## Cold-boot sequence (native)

1. Stock PID 1 runs `/etc/rc.local` as sysinit on every boot, native or
   stock. Load-bearing parts: tmpfs `/tmp`, UBIFS mounts of
   vendor/vendor2/apdat, `mdev` hotplug, coredump pattern, and
   `show_bootlogo` → `/usr/sbin/nvt_bootlogo.sh`, which insmods
   `PreInit.ko` (registers the emulated device layer incl. the CEC
   cdev behind `/tmp/ntkcec`) and then displays the boot logo.
2. The boot hook replaces stock aurora, so stock `ICE_CECInit` never
   runs and the exclusive `KER_CEC` lock is free (first-opener boots
   2026-11-12 proved acquire in this position).
3. `mod_cec` (cec.enable=1) maps the authority mirror, submits the
   raw acquire on its owner worker, polls RX every 100 ms, and now
   queues a broadcast `<Report Physical Address>` (0x84, PA 0.0.0.0,
   device type 0) immediately after a successful acquire.

## Vendor init (recovered)

- `PLAT_CEC_Init` @0x88bde4: registers the debug menu, sets enable
  bytes, and builds the default PA table (malloc 0x20: entries
  0x1000/0x2000/0x3000/0x4000 with types 1/2/3/4), then parses the CEC
  config file if present.
- `ICE_CECInit` @0x806f4c → `ice_cec_OpenModule` @0x806ebc: opens CEC
  only when some HDMI ident is asserted (ports 0..3 polled), via
  `PLAT_CEC_Open({1, 300, ...})`. Our module opens unconditionally
  when enabled; harmless at cold boot and simpler (ident state is
  the source module's domain).

## Implemented in this change

- Boot announcement after acquire (`modules/cec/cec.c`,
  handle_completion ACQUIRE): queues `0f 84 00 00 00` on the reply
  queue. Regression: `check-cec-module-fake` asserts it is the first
  frame on the wire after open.
- Coldfull profile: `cec.enable=1`, `cec.active_source=1`,
  `cec.identity=1`, `cec.power_status=1`, `cec.standby=1`,
  `cec.rcp=1`, `cec.inactive_fallback=1`, `source.inactive_fallback=1`,
  `cec.auto_wake=1`. Cold takeover is the default boot state; boots
  verify acquire + announcement themselves.
- Acquire fix (`modules/cec/cec.c` `dev_open`): the vendor driver
  registers major 229 but creates no node, so on ENOENT the module
  looks the major up in `/proc/devices` and mknods `/tmp/ntkcec`
  minor 0, then retries; failed acquires retry every ~2 s in the poll.
- Standby authorization (`standby_authorized`): `<Standby>` directed
  to the TV or broadcast is accepted from the tracked `0x82` active
  source **or** from a sender whose learned PA (from `0x84`, `0x82`,
  or the `0x9d` operands) maps to the HDMI input currently displayed.
  The Deck dock sends directed `0x9d` (PA `0x1000`) then directed
  `0x36` on suspend, often with no prior `0x82`/`0x84` in that boot;
  before PA learning from `0x9d` the Standby was silently rejected.

## rc.local assessment

rc.local is retained deliberately: its UBIFS mounts and the PreInit
insmod inside `nvt_bootlogo.sh` are load-bearing for every boot mode
(CEC/GPIO nodes come from PreInit's emulation layer). Bind-mounting
over `nvt_bootlogo.sh` would skip the PreInit insmod and break CEC
and GPIO registration, so it must not be neutralized that way. The
only stock-visible side effect is the brief boot logo before the
hook's plane-55 cover; intercepting it would require acting before
sysinit, which no userspace hook position allows. `run.sh`'s own
telnetd/bootlogo branches never run under the hook (aurora.elf is
replaced).

## Live results (2026-12-17 cold boots)

- Cold acquire works at boot (`cec raw transport open`, announcement
  TX sent). The Deck peer claims LA4 or LA8 (boot-dependent),
  PA `0x1000`, type 4, vendor `e0 31 9e`, and answers polls/queries
  once its `cecd` has claimed the address (a Deck that only woke from
  suspend after the TV boot does not ACK until restarted docked).
- Deck suspend cycle verified twice: `4->0 op9d [10 00]`, then
  `4->0 op36`; directed `0x9d` is correctly ignored (broadcast-only
  action), directed `0x36` is accepted and the TV enters RAM suspend
  (`cec 0x36 standby: la accepted` → `entering RAM suspend`), then
  resumes cleanly on remote/WoL with HDMI1 re-locked.
- CEC wake from RAM suspend does **not** work: `DRV_STBC_CecAutoOn`
  IPC 0xa6 returns `-2` (ENOENT) on every transport (ext-ctrl on
  `/dev/video24` with the 2-control framing, direct
  `/proc/nvtstbcipc` packet, with/without the proc node held), while
  the channel-1 STBC GPIO query (`0xf170f10`) succeeds (`1,8,0,0`).
  No vendor userspace sender for `0xf170f21` exists in aurora/libNDAL_EX
  (only a kernel debug-menu caller besides the ext-ctrl handler).
  CEC wake on this platform is an MCU-poweroff mechanism; our standby
  is Linux RAM suspend, so wake stays remote/WoL. See
  SUSPEND-RESUME-2026-12-17.

## Open

- System Audio Mode / ARC session behavior with a real AVR/soundbar
  (policy handlers exist behind `cec.rcp`; no peer session recorded).
