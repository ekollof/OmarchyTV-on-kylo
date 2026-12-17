# Cold-boot CEC: first-opener acquire, announcement, rc.local assessment

Status: current
Last verified: 2026-12-17
Supersedes: the "cec.enable remains 0 in every shipped profile" limit in
CEC-FIRST-OPENER-2026-11-12 (implementation/config only; live cold-boot
CEC traffic still requires a permitted takeover)
Evidence: firmware (aurora MD5 `64c252340d3af6c5d66072611b7bad7a`; dumps in
`artifacts/analysis/dpsource-2026-12-16/plat_cec_init.txt`,
`ice_cec_openmodule.txt`), host tests, on-TV view-only checks under stock.
No takeover was performed for this report (owner instruction).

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
  `cec.rcp=1`; `cec.inactive_fallback=0` (0x9D → tuner switch stays
  off until the tuner path is married to the source-loss policy).
- Staged `mod_cec.so` + coldfull to both bundles (manifests verify);
  the set was **not** armed or rebooted (stock continues via
  `/conf/oa_safe`).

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

## Open (needs a permitted takeover boot)

- Live cold acquire + `<Report Physical Address>` on the wire, and a
  peer `<84>` reply (the LA4 peer ACKed but never answered in
  2026-11-12 boots; ACK ≠ reply).
- Logical-address claim on the wire: first-opener test frames used
  initiator 8 (driver-assigned); our module sends initiator 0. Verify
  which initiator the driver actually emits and whether peers accept
  the TV at LA0.
- CEC wake from RAM suspend (IR and WoL wakes are proven; CEC packet
  wake is untested).
- System Audio Mode / ARC session behavior with a real AVR/soundbar
  (policy handlers exist behind `cec.rcp`; no peer session recorded).
