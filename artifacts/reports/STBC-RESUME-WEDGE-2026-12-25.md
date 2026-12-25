# Suspend/resume intermittent reboot (STBC IPC wedge) — 2026-12-25

Status: current — pattern quantified, kernel extracted,
driver analysis not yet done; no fix yet
Last verified: 2026-12-25 (TV logs + NAND dump extraction)
Evidence class: on-TV logs + firmware (kernel image)

## Pattern (from /buffer/oa-full.log, appends across boots)

RAM suspend cycles in the current log span:

- `[641085] entering RAM suspend` → resumed OK (panel reapplied, relock rc=0)
- `[780198] entering RAM suspend` → **lost**: that line is the
  last of the boot; next boot starts fresh (takeover-full
  Dec 24 06:57:56). Zero resume-side log lines.
- `[72834] entering RAM suspend` → resumed OK
- `[654921] entering RAM suspend` → **lost** (next boot)
- `[63272] entering RAM suspend` → resumed OK

2 of 5 lost ≈ 40%. The previous boot's log ends with a
successful resume, then `saver on (idle)`, then an abrupt
reboot with normal wdtfeed beats — a separate idle-time
reset (2026-12-23 23:27), cause undetermined, possibly the
same watchdog family.

## Where it wedges

A lost suspend's final line is `power: entering RAM suspend`
— no module-resume logging at all. The hang is therefore in
kernel resume (suspend_device_noirq/resume callbacks or an
early resume path), before the core loop runs again. The
MCU watchdog then resets the set; the gate counts the boot
as proven (it reaches stability and clears), so the next
boot is a normal cold native boot (~40 s to UI). Net user
effect: wake sometimes cold-boots instead of resuming.

## Driver location

`/proc/nvtstbcipc` exists; **no** loadable .ko in the rootfs
contains the string `nvtstbcipc` (41 modules searched) — the
STBC IPC driver is built into the kernel image. wdtfeed
feeds the MCU watchdog through this same IPC
(`oa-wdtfeed --node /proc/nvtstbcipc`), so a wedged channel
blocks the feeder too, consistent with the watchdog reset.

## Kernel extraction (done)

NAND dump `artifacts/dumps/tv_nand.bin`:

- uImage at 0xd40000, name `Linux-4.9.118+`, load/entry
  0x2808000, gzip payload 0x4c8a38 → 10,919,672 bytes raw
  vmlinux. Saved (gitignored) at
  `artifacts/workbench/kernel/vmlinux-4.9.118.raw`,
  sha256 `97924bea1a31b14ac6d294882c2c63d4…`.
- (The 0x6c0000 `secos` uImage's gzip stream breaks at
  0x140000 — different component/format; not the kernel.)
- Strings in the raw kernel: `nvtstbcipc` (proc name) at
  file+0x8d1dc8 (vaddr 0x30d9dc8), `nvtstbcipc_write` and
  `ipc_send_and_wait_reply` in the kallsyms area
  (file+0x75de3c / +0x75e0e4). Plain objdump xref greps only
  hit the .rodata bytes themselves — needs proper analysis.

## Next analysis steps

1. Decode kallsyms (token table) from the raw kernel to get
   symbol addresses for `ipc_send_and_wait_reply`, the
   receiver/IRQ handler, and resume callers.
2. Ghidra import of the raw kernel at load address
   0x2808000; decompile the send/wait/reply paths. Hypotheses
   to test: lost-wakeup race (reply before waiter sleeps),
   MCU-side state reset across suspend (sequence desync),
   or a resume-ordering call into IPC before the channel is
   re-opened.
3. Correlate lost vs OK suspends with wake source
   (IR POWER vs WoL magic): logs don't record the wake
   reason; may need a userspace marker (e.g. mod_power
   persists last wake cause — kernel exposes none obvious).

## Fix constraints

The kernel is on the signed chain — a kernel patch cannot
be persisted (same rule as PID1). Realistic outcomes:
(a) a userspace precondition fix (e.g. quiesce a specific
outstanding IPC transaction before suspend entry, if the
analysis shows one poisons resume), or (b) accept the
watchdog-reboot recovery (current behaviour: cold boot to
native, gate clean, ~40 s), possibly with wake-source
guidance if IR vs WoL reliability differs.
