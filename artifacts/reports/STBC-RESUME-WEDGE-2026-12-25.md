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

## Resume presentation artifact (fixed 2026-12-25)

Owner-visible on same-boot resume: a black rectangle in the
top-left quadrant for a few seconds. Root cause from code +
log timing: display's first frame commits (black-filled
scene) before source relock completes (~2.2 s later,
`resume re-lock rc=0`); meanwhile the video plane scans out
its unlocked default 1920x1080 window at top-left. Fix in
mod_source (8e05400c): `m_suspend` now hides the video plane
via the existing hdmi_video_set_hidden path; the watcher
re-shows it only after the post-relock ready streak (same
mechanism as hotplug/HDR masking). Deployed and activated
via reload-suite; owner visual confirmation on next natural
resume still pending (forced test cycles kept losing the
WoL race / watchdog, which is the wedge above, not this
artifact). Note: oa-mcpd was also found dead after one
same-boot resume (restarted manually; not yet root-caused —
suspect connection storm during resume).

## Kernel RE progress (2026-12-25, later)

Live `/proc/kallsyms` captured to
`artifacts/workbench/kernel/kallsyms-live.txt` (authoritative;
an offline decode of the raw kernel kallsyms also works but
name/offset pairing drifts — do not trust it for addresses).
VA base is 0x80000000 (`_text`/`stext` @0x80008000), not
0xc2808000. Key symbols: `ipc_send_and_wait_reply`
@0x803c7470, `ndp_stbc_ipc_receive` @0x803c71b4,
`KER_STBC_IPC_InterruptHandler` @0x803c6db0,
`nvtstbcipc_write` @0x803c63a8, `nvtstbcipc_read`
@0x803c5d14; STBC IRQ = GIC 82 (level).

Ghidra raw import (artifacts/workbench/ghidra_kernel2,
base 0x80000000) + kallsyms import (329 labels / 109
functions in 0x803c0000-0x803d0000 on a disposable copy)
still decompiles poorly: the STBC functions are
tail-merged — kallsyms entries point at shared tail blocks
(e.g. receive @71b4 is a mid-function block reached by
fallthrough/jumps from the body at 0x803c71d4+), so
per-symbol decompiles show only fragments. Next step is a
full-analysis pass on the labelled copy to recover merged
bodies, then identify the wait primitive (schedule_timeout
@0x80714624 exists; no exact-match wait callees in the
cluster disassembly) and the precise lost-wakeup/desync
condition. Owner has authorized live kernel patching
(2026-12-25): once the wait is identified, patch via
oa-peekpoke at runtime + boot-time reapply script (same
pattern as the PQ runtime patches), since the kernel is
signed and on-disk patching is prohibited.

Empirical status after the feeder mitigation: one clean
same-boot resume (12:38) and one more (IRQ-sampled cycle,
boot_id unchanged, no feeder timeouts); two test cycles
lost to early-WoL methodology (packet before suspend
completed — indistinguishable from wedge in logs). True
post-mitigation loss rate still unquantified; natural-use
observation needed. Feeder is currently healthy (beats
advancing at 30 s window, zero timeouts logged).

Deeper reading (same day): VA base is 0x80000000 (live
kallsyms `_text`/`stext` @0x80008000; literal-pool values
confirm). `ndp_stbc_ipc_receive` body at 0x803c71d4 is a
packet-ring processor: ctx fields +28/+32/+36 are
indices/count, per-packet call to local fn 0x803c5e08
(ring send), rollback via 0x803c6fb4 on error, queue list
manipulation under lock pair 0x8070b210/0x8070b428, wake
via 0x80202788 at the end. `ipc_send_and_wait_reply`
@0x803c7470 is tail-merged into the following function's
exit path (shared epilogue block; receive jumps into it).
The blocking primitive is inside 0x803c5e08 (per-packet
send; big frame, ring-index arithmetic) and/or the
0x8070d650/0x8070d780 lock/wait pair used by the send path
at 0x803c73e8/73f8 — neither is a kallsyms symbol (local
clones), so Ghidra needs manually created functions there.
STBC IRQ is GIC 82 level; counts sampled across one
same-boot resume were inconclusive (awk column drift).
Next: create+decompile 0x803c5e08, 0x800107fc (ctx getter,
called at every STBC entry), 0x8070d650/0x8070d780 on the
labelled Ghidra copy; find the wait (schedule_timeout
@0x80714624 is the likely primitive); then patch the wait
timeout/condition live via oa-peekpoke + boot reapply.

Clone classification by disassembly (2026-12-25):
0x80336dac = atomic set_bit (ldrex/strex);
0x8002f6e4 = owner-list search (container_of walk via
-756 offsets, callback 0x8002f670, -3 on broken list);
0x8002f760 = mutex-wrapped owner search (global lock
0x809e8040 via 0x8070d850/0x8070da18 pair);
0x80429f7c = device init (list/waitqueue inits at
ctx+52/+112/+368, flag ctx+108 bit6);
0x8042bf9c = queue flush wrapper (init+submit pair
0x80429f7c/0x8042b9b4); 0x8042a03c = list-add thunk whose
callee 0x8033a470 is block-layer code (misleading proximity).
The send path at 0x803c74b8 is a RETRY LOOP: claim-check
via the mutex-wrapped owner search + set_bit, looping
back to the ctx getter at 0x803c7474 until owner==current
returns 0 (via 0x803c7478, r4=-512/-ERESTARTSYS on the
claim path). No sleep/timeout in the loop — the mutex is
the only blocking point. If the recorded owner (ctx+436)
is a task that suspended/died holding the claim, the loop
retries forever (feeder and any other STBC caller wedge
behind it; watchdog resets). The 0x803c7480 block prints
"PM: System core suspend callback %pF failed." — adjacent
PM-clone territory; the true blocking wait for replies
is likely in the queue-submit clones (0x8042b9b4 inner
flush) not yet read. Live-patch candidate: bound the
retry loop at 0x803c74e0 (branch to 0x803c7474) with an
iteration counter → -ETIMEDOUT, via oa-peekpoke + boot
reapply, once a safe register/counter site is confirmed
(r4 at that point holds 0xfffffe00 marker; a patch must
preserve r4-r11/callee-saved discipline and cache flush).

Clone classification (2026-12-25, manual disassembly):
0x80336dac = atomic set_bit (ldrex/strex loop);
0x8002f6e4 = owner-list search (container_of walk via
-756 offsets, callback 0x8002f670, -3 on broken list);
0x8002f760 = mutex-wrapped owner search (global lock
0x809e8040 via 0x8070d850/0x8070da18 pair);
0x80429f7c = device init (list/waitqueue inits at
ctx+52/+112/+368, flag ctx+108 bit6);
0x8042bf9c = queue flush wrapper (init+submit pair
0x80429f7c/0x8042b9b4); 0x8042a03c = list-add thunk.
The send path at 0x803c74b8 is a RETRY LOOP: claim-check
via the mutex-wrapped owner search + set_bit, looping
back to the ctx getter at 0x803c7474 until owner==current
returns 0. No sleep/timeout call in the loop — the mutex
acquisition is the only blocking point. If the recorded
owner (ctx+436) is a task that suspended/died holding the
claim, the loop retries forever (feeder and any other
STBC caller wedge behind it; watchdog resets). Live-patch
candidate: bound this retry (iteration/timeout → -ETIMEDOUT
return) via oa-peekpoke + boot reapply, once a safe patch
site (spare register/counter) is confirmed by full
disassembly of 0x803c7470-0x803c75b0. Ghidra per-symbol
decompiles remain fragmented (tail-merge + noreturn
veneer misclassification); manual reading is ahead.

Send-path loop read (2026-12-25): ipc_send_and_wait_reply
@0x803c7470 is a retry loop tail: claim/send attempt via
0x803c74b8 (clone 0x8002f760 with r4=0xfffffe00, clone
0x80336dac) loops back to 0x803c7474 (ctx getter + return 0
when owner==current). The 7480 block prints via printk
(0x8012eed4 confirmed printk by prologue) a
"...core suspend callback %pF failed" format — i.e. this
region also serves PM callback error reporting, consistent
with the wedge manifesting at suspend/resume boundaries.
Ghidra attempts (raw import @0x80000000, kallsyms label
import with and without TMode seeding, full analysis)
still fragment at the tail-merged blocks; manual objdump
reading remains ahead of the decompiler. Remaining:
identify clones 0x8002f760/0x80336dac (schedule/wake
candidates) by disassembly pattern, then live-patch the
wait via oa-peekpoke + boot reapply; or accept the feeder
mitigation + watchdog recovery.

Send-path read (2026-12-25, manual disassembly): the body
at 0x803c73a4 (tail-merges into ipc_send_and_wait_reply
@0x803c7470) does ctx-getter, spin_lock_irqsave(ctx+248)
via clone 0x8070d650 (CPSR save/cpsid/preempt_count++),
reads owner field ctx+436, unlocks via 0x8070d780
(msr CPSR_c restore), then: owner==0 → claim path @7480;
owner==current-task field → 7470 tail (return 0);
otherwise bit-test [ti+1000] bit (arg-1) and a per-cpu
array entry check ([ti+996] + (arg-1)*20 +4 == 1), both
gating an -5 (already-owned) error path via clone
0x80023a14. 0x803c5e08 is a hwmem descriptor builder
(ring-index math on ctx+28/+32/+36, kmalloc 0x1c0,
descriptor fills, queue submit via clones 0x8042a03c /
0x8042bf9c in the 0x8042xxxx command-queue region).
No schedule_timeout call exists in the cluster; the block
is likely a hardware poll in those queue clones or a
waitqueue in an unlisted local clone. Ghidra per-symbol
decompiles still fragment (tail-merge + noreturn
misclassification of the 0x800107fc veneer calls at every
entry); manual disassembly reading is currently ahead of
the decompiler. Live-patch candidate remains the wait
inside the queue-submit clones once identified (bound the
poll via oa-peekpoke + boot reapply).

Findings from that read (2026-12-25): 0x8070d650 is a
spin_lock_irqsave-style entry (mrs CPSR, cpsid i,
preempt_count++ via thread_info) and 0x8070d780 its
irqrestore pair (msr CPSR_c). The send-path body at
0x803c73a4 (the function whose tail merges into
ipc_send_and_wait_reply @0x803c7470) does: ctx getter,
spin_lock_irqsave(ctx+248), owner check
(ctx+436 vs current-task field from thread_info),
bitmask test on a per-cpu array ([r0,#1000] bit r7-1),
error -5 path (mvn r4,#4) when owner/bit mismatch, then
the 7470 block. 0x803c5e08 is a large hwmem descriptor
builder (ring-index math, kmalloc 0x1c0, descriptor fills),
not obviously the wait itself. Most callees are local
cross-jumped clones (mid-symbol targets, absent from
kallsyms) — Ghidra needs manually created functions at
0x803c73a4, 0x803c5e08, 0x8070d650, 0x8070d780 on the
labelled copy to decompile the merged bodies properly.
No schedule_timeout call exists in the STBC cluster
disassembly; the block is likely a spin/poll on a mailbox
register or a waitqueue in a local clone. Live patch
candidate once identified: bound that wait (counter/timeout
in registers) via oa-peekpoke + boot reapply script.

## Fix constraints

The kernel is on the signed chain — a kernel patch cannot
be persisted (same rule as PID1). Realistic outcomes:
(a) a userspace precondition fix (e.g. quiesce a specific
outstanding IPC transaction before suspend entry, if the
analysis shows one poisons resume), or (b) accept the
watchdog-reboot recovery (current behaviour: cold boot to
native, gate clean, ~40 s), possibly with wake-source
guidance if IR vs WoL reliability differs.

## Userspace mitigation deployed 2026-12-25

Ground truth from live /proc/kallsyms (saved to
artifacts/workbench/kernel/kallsyms-live.txt): kernel VA
base 0x80000000; `ipc_send_and_wait_reply` @0x803c7470,
`ndp_stbc_ipc_receive` @0x803c71b4, IRQ handler @0x803c6db0,
`nvtstbcipc_write` @0x803c63a8. (An offline kallsyms decode
of the raw kernel also works but pairing drift makes live
kallsyms authoritative; raw-import Ghidra decompiles at
wrong bases were discarded.)

oa-wdtfeed's beat is a blocking write() into this IPC with
no bound: a wedged kernel transaction wedges the feeder,
the 10 s watchdog expires, reset. Mitigation in oa-wdtfeed
(33450e16): each write runs under a 5 s alarm (handler
without SA_RESTART, so an interruptible wedged write
returns EINTR); on timeout the fd is closed and reopened
(fresh session) and beating resumes inside the armed
window. Launch sites (takeover-full.sh, run-aurora.sh,
oa-service-restart.sh) now program a 30 s watchdog instead
of 10 s, widening the recovery window across resume.
Host tests (tests/wdtfeed.sh) pass; deployed with backups
at ~/tv-backups/wdtfix-20261225/. First live cycle after
deploy: suspend via control verb + WoL wake resumed
same-boot (boot_id unchanged, panel reapplied, relock rc=0,
no feeder timeouts logged). One sample only — if losses
continue at the old rate, the wedge is kernel-side at
resume (before userspace runs) and this mitigation cannot
help those cases; the analysis then continues in
ndp_stbc_ipc_receive/IRQ handler disassembly with correct
kallsyms labelling in Ghidra.

Ghidra attempts (2026-12-25): raw import at correct base
0x80000000 + live-kallsyms label/function import (329 labels,
109 functions in STBC range) + repeated auto-analysis passes
still fragment at the tail-merged blocks (per-symbol
decompiles stop at shared epilogues; the 0x800107fc veneer
calls at every entry misclassify as noreturn; ArmAnalyzer
context conflicts from mixed ARM/Thumb stubs). Manual
objdump reading is currently ahead of the decompiler.
Projects: canonical artifacts/workbench/ghidra_kernel2
(base 0x80000000, import analysis only); labelled working
copies under /tmp/opencode/ghidra_kernel{2,3,4}_copy.
Remaining to pinpoint the wait: manual reading of the
7480 block onward (claim path when owner==0) and the
queue-submit clones 0x8042a03c/0x8042bf9c, or a Ghidra
session that seeds entry at _text (0x80008000) and runs
full analysis on a fresh copy (custom AutoAnalysisManager
scripting hit API friction; plain headless analysis
without -noanalysis bails in ~150 s without reaching the
STBC cluster). Empirically the feeder mitigation is
holding (zero timeouts, beats clean) and same-boot
resumes now succeed at least sometimes; true loss rate
still unquantified pending natural-use observation.

Correction (2026-12-25, later): VA base is 0x80008000 for
fileoff 0 (live word at ipc_send+0x54 is 0xe2484030 at
fileoff 0x3bf4c4), so earlier objdump readings at
adjust-vma 0x80000000 were shifted by 0x8000 — the
"retry loop" above was a mirage from misaligned
disassembly. At the correct base, ipc_send_and_wait_reply
@0x803c7470 is a full function: mutex_lock (0x80713210,
exact live symbol) on ctx-48 global, drain loop
{ ringbuf_count(0x803c7140) >= 0 → dequeue (0x803cb478) },
pack 4-byte header (args r7/sl/r6/stack byte), dsb,
ring write, call ndp_stbc_ipc_receive(0x803c71b4) to push,
reply-header checks (>>24 == 0xf1, ubfx #16 seq match),
error returns -2/-3/-4/-5 via mvn immediates, common tail
packs reply header, mutex_unlock (0x80713428), return r5.
The drain loop at 0x803c74e0 runs WITH THE MUTEX HELD:
if ringbuf_count never goes negative (stale entry the
dequeue can't retire, e.g. after suspend), it spins
forever holding the STBC mutex — every other caller
(feeder included) blocks behind it, watchdog resets.
That is the wedge mechanism. Patch candidate: bound the
drain loop (iteration cap → error return through the
existing r5 error tail at 0x803c7600), via oa-peekpoke +
boot reapply; exact counter site still to confirm from
ringbuf_count/dequeue semantics (next read: 0x803c7140
and 0x803cb478). The earlier -ETIMEDOUT script
(stbc-claim-timeout-patch.sh) is WRONG for this layout
and must not be applied — site word verified live is
0xe2484030 (sub r4,r8,#0x30), not the file-offset word
it was built from.

Drain-bound patch applied (2026-12-25):
stbc-drain-bound-patch.sh rewrites the drain-loop compare
at ipc_send_and_wait_reply+0x78 (cmp r0,#0 → cmp r0,#1,
word e3500000→e3500001, verified live via oa-peekpoke
--check/--apply/readback). Loop now exits unless pop
returns >0 (never; returns are 0/-1): one pop per send,
stale entries self-heal one per transaction, no spin
holding the mutex. Wired into takeover-full.sh boot
reapply loop (with the PQ runtime patches) + bundle
manifest. First post-patch test cycle still lost (new
boot_id) — but the WoL packet was sent before suspend
fully entered (ssh log check froze mid-entry), so that
loss is indistinguishable from a missed wake; a clean
discriminating test needs log-confirmed entry, then WoL,
or an IR wake. Owner natural-use cycles will tell.

Update (owner IR cycle #2, same day): LOST again —
entering RAM with patch active (boot reapply verified via
site word e3500001; an early --check had raced the loop).
So the drain bound alone does not fix every cycle: either
the IR wake was not delivered (watchdog reset is then
expected behaviour) or the wedge is elsewhere in kernel
resume (caller-side -ERESTARTSYS retry in receive/write
paths, or another driver's resume callback doing sync
STBC IPC). Next discriminating test: owner cycle while
watching feeder wchan/beats + IRQ82 live — feeder stuck
in write (D state) implicates STBC transaction retry;
feeder idle + reboot implicates wake delivery or an
earlier resume callback.

Update (2026-12-25, later): suspend-without-wake test —
TV entered RAM suspend and stayed down >90 s with no
watchdog reboot, then WoL-woke same-boot. So the MCU
watchdog DOES pause in STR (the 30 s expiry theory is
dead); all losses are wake-path: the wake attempt itself
(whether IR or WoL) sometimes wedges in kernel resume
before userspace logging, watchdog resets ~30 s after
the wake attempt. PM-ops search: exit_idle/power_off/
stay_in_sram pointers exist only in __ksymtab (exported);
no dev_pm_ops/syscore table references them by pointer —
their PM callers are local clones still to identify.
Owner cycle #2 (IR, patch active) also lost; cycle #1
(IR) and two WoL cycles resumed. Loss rate still
unquantified; feeder mitigation + drain bound remain
the deployed protections.

Platform-driver dump (2026-12-25): struct at VA
0x80a2cf28 (name@+0, store_tskpid@+0xc, probe@+0x10,
remove@+0x14, of_match@+0x3c) has NULL
suspend/resume/shutdown fields — the STBC IPC driver
registers NO PM callbacks (probe inits spinlock@+32,
mutex@+48, waitqueue@+92, threaded IRQ82). The wake
wedge therefore sits in a CALLER'S resume path: modules
resolving ipc_send_and_wait_reply via find_symbol
(PreInit.ko, ntkndpalsa.ko, ntkndpcodec.ko,
ntkndpdrm.ko) whose PM resume callbacks issue sync STBC
transactions before userspace resumes. Next: inspect
those modules' dev_pm_ops (PreInit first — early resume
order).

PreInit PMI read (2026-12-25): _ker_pmi_early_resume_p sets a
flag and calls the early-resume cmd handler, which walks a
linked list (node+16 next) calling KER_PMI_Notify per node,
then _ker_pmi_auto_readyQue_p. _ker_pmi_resume_cmd_p iterates
a fixed 51-entry table calling the ready-queue remover.
KER_PMI_Notify itself: spin_lock, key-list walk, unlock,
message-group check — no STBC IPC sync call seen in its head.
Candidate wedge: the early-resume list walk has no bound
other than NULL termination — a next-pointer cycle created
across suspend would spin forever in early resume (before
any userspace logging), matching the wedge signature.
Confirming needs runtime list inspection at resume time
(peekpoke dump of the list head/global) or a cycle-guard
patch in the walk. STBC-side drain bound + feeder
mitigation remain deployed meanwhile.

PMI suspend timing (2026-12-27): in the successful
cycle #1 trace, kpmi PMI bus suspend takes 1439 ms
(4473.808→4475.247) while its cmd handler (list notify
walk + bounded 51-entry readyQ frees, no I2C, no STBC
IPC) is fast — the time sits in KER_PMI_Notify client
callbacks (PMIC I2C per client). List head read at
runtime (LANCHOR0+0x10a44 via section base from busInit)
= 0 (empty) in awake steady state. Drain-loop patch
discriminating test (2026-12-27): fresh boot, patch
restored OUT (orig insn e3500000, boot reapply entry
removed on TV), owner IR cycles: #1 resumed same-boot,
#2 rebooted on sleep — identical to patched behaviour.
Patch REVERTED permanently (repo+TV loop entry removed,
manifest cleaned; script kept for reference). Feeder
mitigation retained (zero timeouts ever logged).
Remaining wedge: cycle-count kernel state (first resume
after boot always works; second suspend always loses
across 3+ boots SRS/SRS/SR in oa-full segments). Next
options: (a) accept (first-after-boot suspend always
works; second costs a watchdog cold boot), (b) userspace
workaround: route subsequent POWER presses to network
mode instead of RAM standby after first resume since
boot (mod_power resume counter), (c) continue RE into
PMI notify clients / resume-phase tracing with a
surviving capture path.

Cycle #2 trace (2026-12-25, owner IR): lost again
(watchdog reboot, new boot_id). Trace tail ends at
suspend entry: feeder beats normal, then core's
prepare_wol STBC calls (DRV_STBC_SwitchWakeupOnLan /
OnWiFi / CecAutoOn via ipc_send_and_wait_reply) all
complete, then freeze. No STBC entries during the wake
attempt — but resume-phase trace events sit in the ring
buffer behind the frozen trace_pipe reader and are lost
at reset, so absence is not proof the wedge is pre-STBC.
Owner's pattern (first wake after boot works, second
breaks) points at state accumulated by the first resume:
candidates are ring stale entries interacting with the
second suspend's drain/receive processing, or a deferred
resume work item from cycle #1 blocking cycle #2 entry.
No pstore on this kernel for cross-reset trace capture.
Next capture improvement: larger ring + trace only
device_pm_callback events (low volume, drains faster
post-thaw if wedge is late), or accept the watchdog
recovery as the designed fallback.

Discriminating test (2026-12-27): drain patch restored
to original insn (e3500000 verified live, boot reapply
entry removed on TV) after owner reported cycle-2 loss
with patch active. Fresh boot, owner two IR cycles:
cycle #1 resumed same-boot, cycle #2 rebooted on sleep
— identical to patched behaviour. Conclusion: cycle-2
wedge is PRE-EXISTING kernel state (first resume after
boot always works, second suspend always loses across
3+ boots in oa-full log segments SRS/SRS/SR), not caused
or cured by the drain bound. Patch REVERTED permanently
(removed from boot reapply loop repo+TV, manifest line
dropped; script kept in tree for reference). Feeder
bounded-write mitigation retained (harmless, zero
timeouts ever logged). Remaining wedge mechanism is
cycle-count state in kernel resume (deferred/async resume
work or ring state from cycle #1) — pinpointing needs
resume-phase tracing that survives reset (pstore absent)
or full Ghidra analysis of the merged bodies. Until then:
first suspend after each boot is safe; second suspend
costs a watchdog cold boot (~40 s to UI, gate clean).

PMI list runtime check (2026-12-25): list head at
PreInit .bss global (LANCHOR0+0x10a44, computed from
section base via busInit) reads 0 — the early-resume list
is EMPTY in steady state, so the walk is a no-op and the
cycle theory is dead unless nodes appear only during
suspend (no evidence). Next empirical step deployed
instead: function-graph ftrace filtered to the five STBC
functions, streaming via trace_pipe to
/buffer/ftrace-stbc.log (survives watchdog reboot). One
owner IR cycle with tracing armed resumed same-boot
clean (all calls balanced ~250 us, no long durations);
the next losing cycle will leave the hanging entry
without its exit in the trace tail — that pins the wedge
to a specific function. Tracing left armed pending that
capture (log grows ~200 KB/15 min; stop after capture).

Trace capture of a losing cycle (2026-12-25 later):
owner suspend → wake lost (watchdog reboot). Trace tail
shows NO unmatched ipc_send entry: last transactions
complete, including two 40-59 ms ipc_send/write calls
straddling the suspend entry (marked preempted `*`),
then the trace ends at suspend entry. No STBC entries
appear during/after the wake attempt — the wedge is
before any traced STBC entry on resume (earlier kernel
resume callback, or wake delivery itself), or in the
final ring-buffer chunk lost at reset (cat drains
continuously; loss window is small). Counts: 205
ipc_send entries vs 184 receive entries (21 short-circuit
claim/error exits before push). Conclusion: STBC send
path itself completes even when slow; the resume wedge
is upstream of it. Next: ftrace with timestamps +
mutex_lock included only around the cycle window, or
syscore/resume-callback tracing (dpm trace events) to
name the blocking callback.

PMI list runtime check (2026-12-25): list head at
PreInit .bss global (LANCHOR0+0x10a44, computed from
section base via busInit) reads 0 — the early-resume list
is EMPTY in steady state, so the walk is a no-op and the
cycle theory is dead unless nodes appear only during
suspend (no evidence). Next empirical step deployed
instead: function-graph ftrace filtered to the five STBC
functions, streaming via trace_pipe to
/buffer/ftrace-stbc.log (survives watchdog reboot). One
owner IR cycle with tracing armed resumed same-boot
clean (all calls balanced ~250 us, no long durations);
the next losing cycle will leave the hanging entry
without its exit in the trace tail — that pins the wedge
to a specific function. Tracing left armed pending that
capture (log grows ~200 KB/15 min; stop after capture).

Discriminating test (2026-12-25, owner IR cycle): remote
POWER suspend + remote POWER wake resumed SAME-BOOT
(boot_id 7ec739d1 unchanged): entering RAM → panel
reapplied → resume re-lock rc=0 → video shown (plane-hide
fix also exercised: hidden at suspend, shown post-relock).
Feeder beats clean at 30 s window, no timeouts. This is
the first IR-wake same-boot resume logged since the patch
and is consistent with the drain-loop bound being the
fix; owner visual check for the black-rectangle artifact
on this resume pending. Further natural cycles will firm
up the loss rate; if a future cycle still cold-boots,
capture the log tail (wedge would be elsewhere in kernel
resume, before drain loop).
