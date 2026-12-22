# PQ_MPFW_TASK waitqueue replacement — protocol recovery (milestone 1)

Status: current (phase 2 implemented and live-verified 2026-12-21; takeover persistence first-boot verified 2026-12-22)
Last verified: 2026-12-21
Evidence class: firmware (Ghidra, read-only) + on-TV read-only samples
Supersedes: nothing; extends [PQ-MPFW-TASK-2026-11-09](PQ-MPFW-TASK-2026-11-09.md)
Raw dumps: `artifacts/analysis/pq-mpfw-waitqueue-2026-12-19/`

## Decision and question

Owner decision 2026-12-19: pursue the **proper waitqueue replacement** for
the vendor D-state pollers (not the cosmetic interruptible-sleep patch, not
leave-it). This milestone recovers the MPFW command protocol well enough to
design the patch. Live re-measurement first (native cold stack, owner
watching HDMI2, all reads view-only):

```text
/proc/loadavg: 19.08 19.13 19.05 1/223      (runnable = 1)
PQ_MPFW_TASK (pid 2444): state D, wchan msleep, nice 0
  3 s sample: stime +4 jiffies (~40 ms, ~1.3% of one core at HZ=100)
CPU: ~98% idle over the same window; ~19 D-state threads system-wide
```

So yes: converting the sleeps to S-state (interruptible/waitqueue) drops
loadavg one-for-one per converted thread (~19 → ~1–2 if all vendor pollers
converted; PQ_MPFW_TASK alone is ~1 of that). Real CPU recovered is only the
pollers' wakeup cost (~1% of one core for this task). Stopping the threads
without replacement would also drop the number but PQ commands would never
be applied — hence the protocol-preserving design below.

## Source identification

- Module: `ntkdriver_nondovi.ko`, Ghidra project `ghidra_nondovi`
  (program MD5 `fded7005651e37b8a1b5e8e89f73f4ff`, matching the 2026-11-09
  report; the workbench file copy hashes differently but every symbol
  offset below was re-verified with `nm` on it).
- Thread: `PQ_OS_TaskCreate(PLAT_PQ_Mpfw_CtrlTask, 0, "PQ_MPFW_TASK")` in
  `PLAT_PQ_Mpfw_Init` @0x2515fc, after mutex create, module init, IRQ init
  and `PLAT_PQIF_VLIB_RegisterPQEventHandler(PLAT_PQ_Mpfw_SignalHandler)`.
- Init zeroes two per-entry structs (stride `0x174` at `g_stMpfwSysInfo`,
  BSS 0x8b5fc), sets entry bytes `[0x158..0x15b] = -1` (four bytes; the
  pending word at +0x158 therefore starts all-ones until first update),
  installs the module-callback table (`g_stMpfwObj`, count byte at
  `DAT_00b20e6c` init to 0x32 with 0x80 enable bytes set to 1 when < 0x81).

## Recovered loop (PLAT_PQ_Mpfw_CtrlTask @0x253d84)

20 ms tick, `t0` reset at each work block:

1. Debug path: while `PLAT_PQ_Mpfw_DbgMsgFilter(0)` (returns
   `gMpfwPollingMsgCount` state) is non-zero, print "Mpfw task running.."
   (level-gated) and sleep the remainder of the 20 ms tick.
2. Idle path: sleep `20 - elapsed` via `PQ_OS_TaskDelayInMS` (→ `msleep`),
   re-check the debug filter.
3. Work block (only when elapsed ≥ 20 ms):
   - Gate: `sysinfo[2] != 0 && sysinfo[3] == 0 &&
     PQ_COMMON_U32GetVal(pending_word @sysinfo+0x158, hi=0, lo=0) != 0`.
     `PQ_COMMON_U32GetVal` @0x379744 is a bitfield extract
     (asm-verified: `val[hi:lo]`, bounds-checked); CtrlTask passes
     r1=r2=0 (r2 is the just-checked zero `sysinfo[3]` byte), so the gate
     is **bit 0 of the pending word**.
   - `sysinfo[0x15c] = 0xff` (in-progress marker), then
     `PLAT_PQ_Mpfw_PollingSetPQ()`: for each of the 2 entries, decrement
     `countdown @entry+4`; on expiry to 0 (and test-pattern mode off) call
     `PLAT_PQ_Mpfw_SetPQ.part.12(idx)`.
   - If `sysinfo[0x112] == 0`: `PLAT_PQ_Mpfw_UpdateMeter(&g_stMpfwObj)`.
   - `sysinfo[0x15c] = 0`, then per-object callbacks from `g_stMpfwObj`
     (count from `DAT_00b20e6c`, per-object enable bytes; `sysinfo[0x15c]`
     doubles as the current index during the loop).
   - `PLAT_PQ_Mpfw_DbgMsgHandle()` + `PQ_DBG_DbgMsgHandle()`, debug prints.

`SetPQ.part.12(idx)` @0x253714: takes `g_pSetPictureQualityMutex`,
`UpdateSysInfo` + `UpdateSetPQInfo` (sysinfo → `g_stSETPQ_Status` copy),
then — only if `(entry.mask @+0x118 & 0xffff00) == 0` — dispatches ~48
`FuncCmdHandle` category commands (0x100..0x83000 families) and returns 1;
otherwise returns 0 (deferred/retry next tick).

## Producers (who must wake the replacement)

- `PLAT_PQ_Mpfw_SignalHandler` (PQIF event callback registered in Init):
  on event indices 0/1 sets `entry[idx].countdown = 2` (decompiler boolean
  garbled; intent verified against the store offset +4). This is the
  countdown producer the timed-wait fallback must keep working for.
- `PLAT_PQ_Mpfw_SetPQ` (exported): **no internal callers** (FindCallers:
  EXTERNAL entry only) — invoked from another module/HAL side. It calls
  `SetPQ.part.12` directly (arg check `< 2` in asm; decompiler prototype
  is wrong, verified against PollingSetPQ's call passing the entry index).
- `PLAT_PQ_Mpfw_CmdHandle`: category dispatch via `GetHndler` table
  (IP/NR/SCL/VD/DP/COLOR/DEI/FRC/VEP… handlers) + optional per-category
  function pointer; called from `ShellCmdHandle` and `FuncCmdHandle.part.8`.
- **Open item:** the writer(s) of pending-word bit 0 @entry+0x158 and the
  countdown initial values outside SignalHandler were not pinned down
  (data-xref on the computed BSS VA returned no refs — VA base derivation
  needs section-correct mapping; `UpdateSysInfo` is the prime suspect).
  Phase 2 must identify these store sites; they become the `Notify` sites.

## Sync primitives already in the driver

- `PQ_OS_Waitqueue_init` @0x3788f4, `PQ_OS_Waitqueue_wait` @0x378928
  (`prepare_to_wait_event` + `schedule()` loop on a byte condition, **no
  timeout**), `PQ_OS_Waitqueue_Notify` @0x3789b8 (`__wake_up(wq, 1, 1, 0)`).
  Only consumer today: `PLAT_PQ_LDC_*` (duty-cycle code). Notify currently
  has **zero callers** in-module.
- Imports already present: `msleep`, `msleep_interruptible`,
  `schedule_timeout`, `schedule_timeout_interruptible`,
  `schedule_timeout_killable`, `prepare_to_wait_event`, `finish_wait`,
  `init_wait_entry` (all `U` in nm). No new imports needed for a timed
  waitqueue wait; a code cave still needs free executable space in the
  module (audit in phase 2, incl. candidate pre-existing
  `AnnowaitQueueHead` BSS @0x8ac84 as waitqueue storage).
- Unsigned modules load on this kernel (taint bit 12 observed set,
  2026-12-19 live read), so a patched copy loaded from /buffer is not
  signature-blocked in principle; boot-path integration (PreInit insmods
  the stock copy by path; module-name collision) is the real design
  problem for phase 2, covered by the 3-strike boot gate + USB recovery.

## Replacement design (phase 2, not yet implemented)

1. CtrlTask sleep → timed waitqueue wait: condition = pending bit0 or any
   countdown active; timeout = remaining 20 ms tick (preserves countdown
   and debug-print cadence exactly). Custom cave code:
   `prepare_to_wait_event` + `schedule_timeout_interruptible` +
   `finish_wait` (all imported); wakes in S state.
2. Notify sites (phase-2 mapping): SignalHandler countdown store,
   pending-word writers (TBD above), and SetPQ entry. Each becomes
   `PQ_OS_Waitqueue_Notify(wq)` after the state store.
3. Ship as patched copy of `ntkdriver_nondovi.ko` loaded instead of stock
   (mechanism TBD: early insmod from /buffer before stock PreInit load,
   with stock file shadowed; supervised boot test, gate failsafe intact).
   Never patch the signed on-flash image.
4. Acceptance: converted tasks show S (not D) in `ps`/wchan; loadavg drops
   by the converted count (~1 for this task, more if sibling pollers get
   the same treatment after per-driver protocol checks); PQ settings still
   apply with ≤20 ms + ε latency (picture mode/HDR switch spot-checks);
   per-task CPU ~0 between events. Other pollers (VPL_SCLR_CTRL_M,
   SRC_MonitorTask, TCON_ARM_TASK, PLAT_WDT…) each need their own
   protocol pass before any patch — `PLAT_WDT` in particular is the
   watchdog feeder path and stays untouched.

## Phase A prepared (2026-12-19, not yet applied)

Least-intrusive first step, prepared offline this session:

- **Relocation patch** (`patch_nondovi_msleep.py`): copies
  `ntkdriver_nondovi.ko` changing exactly one `R_ARM_CALL` relocation
  (at `PQ_OS_TaskDelayInMS`+0x14, .text offset 0x3788ec) from `msleep`
  to the already-imported `msleep_interruptible`. Verified: 2 bytes
  differ in the whole 18 MB file; patched readelf shows the site
  targeting `msleep_interruptible`; vermagic unchanged. Copy lives in
  `artifacts/workbench/pq-patch/` (ignored, never commit vendor
  binaries). Effect when loaded: every `PQ_OS_TaskDelayInMS` caller
  (25 refs: CtrlTask, PQ_SHELL_DBG_TA task, PQ debug/meter paths)
  sleeps interruptible — D→S, loadavg −1 for PQ_MPFW_TASK (more if
  sibling pollers share the helper in other modules; those are
  separate patches). Callers re-check clocks/conditions, and kthreads
  receive no signals in practice, so timing is unchanged.
- **Boot shadowing is the blocker, not the patch:** PreInit insmods
  the stock module inside `nvt_bootlogo.sh` during the first ~6 s,
  before our /conf hook userspace exists, and the file lives on the
  signed read-only vendor image. No pre-PreInit hook point is
  available to us today; loading the patched copy instead remains a
  supervised-boot design problem (phase 2), gate failsafe intact.
- **Runtime route (reversible, supervised-window only):**
  `pq-msleep-runtime-patch.sh` (this directory) retargets the same
  call live via `oa-peekpoke` amode=2: resolve runtime VAs from
  kallsyms, decode both PLT targets from existing call sites, verify
  the stock insn shape, write one word, read back. Rollback writes
  the saved original insn. Requires the hardened peekpoke build:
  `oa-peekpoke.c` now opens an RW window (`set_memory_rw`), writes,
  `flush_icache_range`, restores RO for raw-VA writes (stock build
  had no icache flush and would fault on ROX text). Rebuild is
  blocked on re-preparing the 4.9.118 kernel tree per
  `tools/boot/kernel/README.md` (tree was in /tmp/opencode and is
  gone; recipe is scripted there). **Not executed during owner
  viewing** — first live application belongs in a supervised window
  with recovery at hand, despite reversibility.

Acceptance for Phase A when tried: `PQ_MPFW_TASK` shows S not D,
loadavg drops by ≥1 within seconds, PQ picture/HDR switching still
applies (spot-check a picture-mode change), and `--restore` returns
stock behavior (loadavg back up, insn byte-identical).

## Phase A applied live (runtime route, 2026-12-19 evening)

Owner reviewed the design and directed the runtime route first.
Kernel tree re-prepared from a fresh 4.9.118 download per
`tools/boot/kernel/README.md` (multi_v7 base + `PHYS_OFFSET=0x02800000`
from the README direct-map delta evidence + recipe option flips;
`FUNCTION_TRACER=y` supplies the TRACING/TRACEPOINTS/EVENT_TRACING/
FTRACE_MCOUNT_RECORD blocks that land `struct module` at exactly
0x200 with init@0xdc/cleanup@0x1dc pre-patch). Bootlin GCC 5.4
(2017.05 tarball, now in workbench) built all seven helpers through
`build-modules.sh`; the Novatek loader's `.plt` requirement is now
satisfied by the objcopy marker-section step in that script.
`set_memory_rw/ro` turned out **not exported** by the vendor kernel
(kallsyms shows them, `__ksymtab` does not — live insmod error), so
the hardened peekpoke writes via raw VA + `flush_icache_range` only;
module text proved writable (same-value probe: write+readback exact,
zero new oopses).

Applied with the runbook after a clean `--check` (PLT decode:
msleep 0x8009dca0 vs msleep_interruptible 0x8009dce8, new insn
`eb486cfd`): both `PQ_MPFW_TASK` and `PQ_SHELL_DBG_TA` flipped
D→S immediately; loadavg 19.36 → 18.01 (70 s) → 17.51 (160 s),
exponentially settling toward ~17 (two threads converted; the
1/5/15-min averages lag accordingly). Oops count unchanged (1
pre-existing old trace). Panel captures throughout show the owner's
HDMI2 program uninterrupted. Original insn `eb486ceb` saved in
`/tmp/pq-msleep-orig.txt` on the TV; `--restore` rewrites it.
The patch is runtime-only (lost at reboot) until/unless the runbook
is wired into takeover startup — persistence decision tracked in
TODO. Remaining acceptance item: spot-check a PQ picture-mode/HDR
change applies with normal latency while patched (owner window).

## Batch 2 applied (2026-12-19 later): all pollers converted except Nerve

Same runtime technique (`pq-msleep-batch2.sh`, generalized:
PLT-decode mode for ntkdriver, direct-BL-to-kallsyms mode for
PreInit/ntkndpci which have no interruptible stub) applied to the
remaining identified sites after Ghidra loop audits:

- ntkdriver: `_mhl_mid_EvtThread` (50 ms `kthread_should_stop`
  loop), `drv_vd_ModeDetect_Timeout` (2 sites, deadline pattern),
  `ttx_Detect_Timeout` (6 poll sites), `_UTIL_ThreadUart` via its
  `get_cmd` poll site. All flipped D→S.
- PreInit: `_tcon_kthread_task` site (direct-BL).
- ntkndpci: `ndp_CI_TaskTimer` site (direct-BL; flag-guarded
  Detect+msleep(100) loop verified by objdump).

Result: every poller is S-state except `_NerveMTask_` — traced
in the exception section below to a never-started kthread
(creator never wakes it in native mode), not a poller at all.
Loadavg: 19.3 → 8.4 after batch 1 → 2.68 (1-min, ~160 s after
batch 2), settling at ~2 (Nerve D + runnable 1). Zero new oopses;
panel captures uninterrupted throughout. Rollback: per-module
state files `/tmp/pq-batch2-<mod>.txt` on the TV +
`pq-msleep-batch2.sh --restore <mod>`; all patches are
runtime-only and lost at reboot pending the persistence
decision in TODO. `PLAT_WDT` still enters D during its
`wdt_waitqueue` uninterruptible wait by design (untouched).

## Batch 1 applied + own kernel modules verified (2026-12-19 later)

Same runtime technique extended to the remaining nondovi pollers
whose sleep sites were mapped offline (`map_msleep_sites.py`:
185 msleep sites in the module, thread-loop sites identified by
enclosing function + Ghidra loop audit): `OS_SHL_TaskDelayInMS`
(shared helper — SRC_Mode/Monitor/KADC and SCLR delays),
`_TVADC_TaskRoutine`, `_WDT_Task` (deadline loop with
`kthread_should_stop` rechecks — structurally safe), via
`pq-msleep-multi-patch.sh` (per-site verify/decode/readback,
originals saved in `/tmp/pq-msleep-sites.txt` on the TV). All four
sites flipped their threads D→S (`SRC_ModeTask`, `SRC_MonitorTask`,
`VPL_SCLR_CTRL_M`, `DRV_TVADC`, `PLAT_WDT` in msleep phase);
`KER_CI_timer` stayed D (its loop sleeps elsewhere — site was in
`DRV_CI_TaskTimer`, apparently not the thread's own delay).
Loadavg 19.3 → 8.4 (1-min) within minutes, settling toward ~8
(7 D pollers remain). Also cleared 4 stuck `oa-stream` test
processes (2 D-state threads each in `do_exit` since the 19:50
direct tests; SIGKILL to the leaders completed exit instantly —
they were contributing 4 to loadavg).

Still D (next batch, fn identification via TaskCreate xrefs):
`_NerveMTask_` + `TCON_ARM_TASK` (PreInit module; Nerve sleeps via
kthread primitives, not msleep), `DRV_DBG_UART`, `MHL_MID_EvtThre`,
`DRV_VD`, `DRV_VBI`, `KER_CI_timer` (all ntkdriver). `PLAT_WDT`
also re-enters D during its `wdt_waitqueue` uninterruptible wait
when `wdt_status != 1` — by design, untouched.

Own kernel helpers re-verified with the rebuilt toolchain
(Bootlin GCC 5.4, 2017.05 tarball restored to workbench; tree prep
adds `FUNCTION_TRACER=y` + `PHYS_OFFSET=0x02800000` to reach the
0x200 layout): all seven (peekpoke/scan/trace/drmmaster/dummap/
viu/mem) pass the layout gate (0x200, init@e8/cleanup@1e8 after
patch, PLT sections via objcopy step, exact vermagic) and each
completed insmod → benign probe → rmmod on the TV with zero new
oopses and the panel program uninterrupted. `oa-viu` was already
loaded at boot; the test's rmmod unloaded it and the new build was
reloaded immediately (node + Live verified). The six previously
deployed helpers were installed to /buffer/openaurora (backups
kept as `.prev15`); oa-mem verified from staging only (not
previously deployed there).

## _NerveMTask_ exception (investigated 2026-12-19, left as-is)

The last D-state thread is not a poller: `_ker_nerve_msg_task_p`
(PreInit) has **never executed** — utime=stime=0 since boot. Its
creator in `KER_Nerve_Init` calls `kthread_create_on_node` for it
but only `wake_up_process`es the sibling task, so it sits in the
`kthread()` startup `TASK_UNINTERRUPTIBLE` schedule (wchan
`kthread`, syscall 0) forever. Its actual wait
(`prepare_to_wait_event(..., TASK_INTERRUPTIBLE)`, asm-verified
`mov r2,#1`) is already interruptible and unreachable. Waking it
would start the Novatek "Anderson@" UDP discovery agent
(broadcast sweep to port 5555, replies listened on 5050 —
protocol recovered 2026-12-19 below)
(sending broadcast traffic) for a cosmetic −1 loadavg — not
unintrusive. Accepted floor: loadavg ≈1.2 (Nerve + runnable),
1-min reading 1.23 after batch 2. Revisit only if a future
`prepare_to_wait_event` patch becomes desirable for other reasons.

Protocol as recovered (`_ker_nerve_msg_task_p` + `_ker_nerve_net_send_p` +
`_ker_nerve_cmd_net_p`, Ghidra PreInit):
- Arming: `_ker_nerve_cmd_net_p` sets `DAT_000933d0=1` and wakes the
  waitqueue at `DAT_000bb4d4`. Nothing in the native stack calls it
  (stock-side Nerve FS/net command path presumably does).
- Once armed and `eth0` exists (`dev_get_by_name`): creates a UDP
  socket, then sweeps `Anderson@` (9 bytes) to `<eth0 /24 host>.2..253`
  at UDP port 5555 (`sin_port` stored `0xb315` = htobe16(5555),
  destination from `in_aton` of the formatted host string), ~250 sends.
- Listens on UDP 5050 (`sin_port` word `0xba13` = htobe16(5050)):
  replies starting `Anderson@` (<=50 chars payload) are copied to a
  kmem_cache buffer and flagged (`DAT_000933d1=1`) for GermBeacon
  consumers. The UDP/1900 socket visible in `/proc/net/udp` is NOT
  this agent's (likely the native DIAL/SSDP listener).
- In prescriptive terms: Novatek's LAN discovery for their
  "Anderson" field tool — the TV announces itself across the subnet
  and collects Anderson@ replies. Dormant-by-design in native mode;
  stock aurora presumably arms it during service registration.

Resolution (2026-12-19, owner-directed "kill it anyway"): signals
cannot wake the startup TASK_UNINTERRUPTIBLE sleep (verified live).
Added `OA_VIU_CALL_WAKE_TASK` (fn 20) to oa-viu — kthread-only
guarded `wake_up_process(find_task_by_vpid(pid))` with the finder
resolved via kallsyms (not exported in 4.9) — rebuilt with Bootlin
GCC 5.4, redeployed, and woke pid 1369 via `oa-viuctl call 20`.
The thread function returned immediately (its PTSOCK handle
`DAT_000933d4` is null in native mode, so the whole body is
skipped) and the task exited cleanly: gone from /proc, zero new
oopses, no discovery traffic emitted. Loadavg 1-min settled to
0.93 (runnable floor). At reboot the task is again created
never-started (cosmetic +1 returns) until/unless the takeover
reapply (TODO) also wakes it.

## Vendor cleanup beyond pollers (assessed 2026-12-19)

Remaining vendor surface in native mode, assessed live (top/ps/
lsmod, all read-only): CPU is ~99% idle; the only userspace
processes are our own stack plus init/dropbear (no stock
aurora/appmgr/privserver). Candidates considered and disposition:

- **Debug shells** (`DRV_DBG_UART` thread = `_UTIL_ThreadUart`,
  `PQ_SHELL_DBG_TA`): SIGSTOP does not stop kernel threads mid-loop
  (verified live: wake, recheck, re-sleep; stays S). Both are
  already S-state with ~0 CPU after the interruptible patches;
  their only sleep sites (`get_cmd` poll, PQ helper) are scoped to
  the debug subsystem (FindCallers: all callers are DRV_DBG_*
  shell functions). Lengthening `get_cmd`'s poll sleep would be
  possible but saves nothing measurable — left running.
- **Vestigial-but-coupled tasks** (SRC_Mode/Monitor, SCLR, KADC,
  VD, VBI, MHL, CI timer, TCON): now S-state at negligible CPU.
  Stopping them risks vendor HAL state machines our picture/
  source paths still traverse; not attempted.
- **Unloadable refcount-0 modules**: `cifs` (408 KB; CIFS mounts
  would need autoload via missing modprobe helper — decline),
  `fusion` (117 KB, unused-appearing; benefit is RAM only, 273 MB
  free — decline), `btusb`/`bthid` (keep: native BT stack may use
  them), `ntklogo` (not loaded). `ntkdriver`/`PreInit` and their
  dependents are load-bearing throughout.
- **Debris cleared**: four `core_helper.sh` crash-dump helpers
  from the 19:50 oa-stream kills had exited on their own by the
  time of inspection; the stuck oa-stream processes themselves
  were SIGKILLed (see batch 1 note).

Conclusion: nothing further vendor-side is worth removing today;
the remaining surface is either load-bearing, already ~0-cost in
S-state, or cosmetic-only. Revisit only alongside the takeover
persistence wiring (one place to add any future reapply/stop steps).

## Persistence wired into takeover (2026-12-19, effective next reboot)

Owner directed boot-time reapplication same evening. The three
runbooks moved from `artifacts/analysis/` to `tools/boot/` (bundle +
manifest via Makefile `full-replacement-bundle`), multi/batch2
scripts taught to skip already-patched sites, and
`takeover-full.sh` now runs all three `--apply` steps (60 s timeout,
non-fatal WARNING on failure) right after the fb-wipe peekpoke use,
plus the `_NerveMTask_` wake via `oa-viuctl call 20` after the
oa-viu load. Deployed and syntax-checked on-TV; idempotent skip
verified live against the already-patched system. First-boot
verification pending the next natural reboot (expected: loadavg
starts at the ~1 floor instead of ~19, panel normal, gate clear).
The patched-.ko boot-shadowing route remains unnecessary.

## Phase 2 offline design (2026-12-21): writers pinned, cave audited

Raw dumps: `artifacts/analysis/pq-mpfw-waitqueue-2026-12-19/phase2/`
(Ghidra decompiles + xref listings). Module `ntkdriver_nondovi.ko`
(workbench copy MD5 `ae928bf0…`; Ghidra program `fded7005…`, offsets
re-verified by `nm`). All code is ARM mode, `.text` file offset 0x58.

Structural correction to the milestone-1 layout: `g_stMpfwObj`
(0x198 B) immediately precedes `g_stMpfwSysInfo` (BSS 0x8b5fc), and
several paths pass the *obj* base (`DbgInit(pcVar2 - 0x198)` in
`PLAT_PQ_Mpfw_Init` @0x2515fc), which is why asm offsets from obj
base are field+0x198 (pending word at obj+0x2f0, countdown word at
obj+0x19c, gate bytes at obj+0x19a/0x19b).

### Producer map (phase-2 deliverable 1)

- **Pending word bit0 (entry+0x158): no post-init writers.**
  `PLAT_PQ_Mpfw_Init` memsets both entries then stores `-1` to bytes
  [0x158..0x15b] of each; after that, no store exists in-module:
  capstone ARM sweep finds no `str [rn,#0x158]`/`#0x2f0`, no
  `add/movw #0x158/#0x2f0` materialization in the MPFW range
  (0x24f000–0x268000); every MPFW `PQ_COMMON_U32SetVal` caller is in
  `PLAT_PQ_Mpfw_UpdateSetPQInfo` and targets `g_stSETPQ_Status`;
  `UpdateSysInfo`/`RtUpdateSysInfo` (dumped) write only +0x94..+0x150
  fields. Readers: CtrlTask gate and
  `PLAT_PQ_Mpfw_IRQ_IP_Routine` @0x24f024 (bails when bit0 clear).
  `g_stMpfwSysInfo`/`GetSysInfo` have no `__ksymtab` exports, so no
  cross-module writers either. Treat bit0 as a static enable latch.
- **Countdown (@entry+4):** writers are exactly `SignalHandler`
  @0x24f0bc (=2 on events 0/1, asm-verified store), `PollingSetPQ`
  decrement, and Init memset (0). External `PLAT_PQ_Mpfw_SetPQ`
  @0x253cd4 applies synchronously via `SetPQ.part.12`.
- **Gate byte3 (entry+3):** `PLAT_PQ_Mpfw_Suspend` sets both entries
  to 1; `PLAT_PQ_Mpfw_Resume` clears both to 0 after per-object
  resume callbacks (+ `PQ_IRQ_Set_HLine_ReadClear(1)`). These are
  the pm hooks registered via `PQ_COMMON_pm_Init` in Init.
- **Gate byte2 (entry0+2): writer not found.** Not stored by Init,
  Module_Init*, IRQ_Init, category inits (capstone `strb` scan,
  obj- and entry-based forms), SignalHandler, Suspend/Resume, or
  either UpdateSysInfo. Remaining candidates: DP/HLINE IRQ routines
  (not dumped) or shell handlers via `GetSysInfo`. Consequence: do
  not sleep indefinitely on gate-open; the timed wait below is
  required until byte2 is pinned.

### Cave audit (phase-2 deliverable 2)

- `.text` (676048 B): exactly one ≥32 B zero/NOP run (32 B at
  .text+0xa8) — too small and too exposed for a wait+notify cave.
  A patched-.ko-shipped waitqueue is therefore not viable without a
  larger text surgery; the runtime route (Phase A precedent) is the
  phase-2 vehicle.
- `.init.text` (section 4, 0x33c0 B): dead after load. Best cave:
  `KER_OSD_DrvInit` (4676 B @ section+0x1904; sole caller
  `init_module`, verified by FindCallers). Other candidates:
  `KER_CI_DrvInit` (1412 B), `BRIG_Init` (740 B @+0). Overwriting a
  whole dead init function body at runtime is safe: entry is via
  our patched BL only, predecessor fallthrough is impossible
  post-load, and the tail is padded with a `b .` trap.
- Storage: `AnnowaitQueueHead` (BSS 0x8ac84, 24 B, exported but
  imported by no other module; `PQ_OS_Waitqueue_Notify` currently
  has zero callers). BSS around it is densely packed (no spare flag
  byte), so the cave lazy-inits by testing the zeroed list head
  (`next == NULL` ⇒ call `PQ_OS_Waitqueue_init` once; single waiter
  thread makes this race-free).

### Timed-wait design (phase-2 deliverable 3, not yet implemented)

1. Sleep site: replace the `PQ_OS_TaskDelayInMS(0x14 - elapsed)`
   BL in CtrlTask's idle loop (and the debug-path sleep) with a BL
   to the cave wait: lazy-init check → `prepare_to_wait_event(wq,
   wait, TASK_INTERRUPTIBLE)` → `schedule_timeout_interruptible(
   ticks)` → `finish_wait`. All symbols already imported by the
   module. HZ=100 ⇒ 20 ms = 2 ticks (compute as ms*HZ/1000 in cave
   or precompute in the trampoline). CtrlTask's existing loop
   rechecks clock/debug filter after every wake, so early wakeups
   from Notify preserve semantics exactly.
2. Notify site (required): `SignalHandler` after the
   `countdown = 2` store — trampoline (BL cave_notify, displaced
   insns replayed in cave, tail-call `PQ_OS_Waitqueue_Notify`).
   ARM BL range from MPFW sites to .init.text cave ≈ 4.2 MB,
   inside ±32 MB. Optional redundancy: notify at
   `PLAT_PQ_Mpfw_SetPQ` entry (its application is synchronous, so
   this is latency-only).
3. Explicitly not in v1: indefinite sleep when the gate is closed
   (byte3=1 is kernel-suspend territory anyway; byte2 writer
   unknown). Revisit after the byte2 writer is pinned.
4. Install/rollback: runtime peekpoke script in the Phase A style
   (verify original insns, write cave + trampolines, icache flush,
   readback; rollback restores saved words). Acceptance (supervised
   window): PQ_MPFW_TASK stays S with ~0 wakeups between PQ events
   (EPERM-free `/proc/<pid>/status` sampler), picture-mode/HDR
   changes apply with ≤20 ms + ε latency, loadavg unchanged from
   Phase A floor (this patch buys latency/CPU, not loadavg), zero
   new oopses, rollback byte-identical.

Open items for implementation: dump DP/HLINE IRQ routines for the
byte2 writer; confirm `msecs_to_jiffies` (or HZ arithmetic) against
the live kernel; assemble the cave with the Bootlin GCC 5.4
toolchain used for the other runtime helpers.

## Phase 2 implementation (2026-12-21, live)

Shipped as `tools/boot/pq-waitqueue-runtime-patch.sh` (runtime
peekpoke route, Phase A pattern: save all originals first, verify,
rollback restores). Cave (168→184 B across variants, assembled with
the workbench GCC 10.2 cross assembler from
`artifacts/analysis/pq-mpfw-waitqueue-2026-12-19/phase2/cave.s`)
lives in the first bytes of `PLAT_PQ_Mpfw_IRQ_Init` (.text+0x24f168,
428 B, sole caller `PLAT_PQ_Mpfw_Init` at load). Sites: CtrlTask's
single TaskDelayInMS BL (.text+0x253df0) retargeted to cave_wait;
SignalHandler tail `ldm` (.text+0x24f110) replaced with `B
cave_notify` (displaced epilogue executed at cave tail). All cave
calls go through literal-pool words patched from kallsyms at
install. Apply ≈15 s, restore ≈12 s (per-word peekpoke insmods).

Two failed variants, both root-caused live:

1. Cave in dead `.init.text` (`KER_OSD_DrvInit`): this kernel
   frees `.init.text` after load and the memory is reused by
   later modules — the cave landed on `ntkndp_pq` code, CtrlTask
   oopsed at cave+0x24 (`undefined instruction`) and died.
   Rollback restored both modules (saved originals were the
   pre-patch bytes at those addresses); owner power cycle
   resurrected the thread. Never cave in `.init.text` here.
2. Cave in IRQ_Init calling `PQ_OS_Waitqueue_init` for lazy init:
   thread oopsed again at cave+0x24 on re-entry; word9
   (`mov r6,sp`) was found clobbered with a code pointer
   (`0x7EE82900`) written during the first execution — writer
   inside the init call chain unidentified (avoided, not solved).
   A manual-head-init variant without `init_wait_entry` then
   reset the whole set (garbage wake-up function on Notify).

Final cave (variant C): manual `INIT_LIST_HEAD` stores (zeroed
`task_list.next` test at wq+0x10), then `init_wait_entry(&wait)`
single-arg exactly as `PQ_OS_Waitqueue_wait` asm does it
(@0x378970; `prepare_to_wait_event` does not init the entry in
this kernel), `prepare_to_wait_event(wq, &wait,
TASK_INTERRUPTIBLE)`, skip sleep on nonzero return (mirrors
driver), else `schedule_timeout_interruptible(
__msecs_to_jiffies(ms))`, `finish_wait`.

Live verification (owner present): after apply, `PQ_MPFW_TASK`
state S with `wchan=PLAT_PQ_Mpfw_IRQ_Init` (sleeping in cave),
stime ≈1.8% of one core (20 ms tick work unchanged), zero new
oopses, cave words intact after sustained execution, owner PQ
brightness spot-check applied promptly. `--restore` verified
(wchan back to `msleep_interruptible`, no oopses) and re-apply
verified. Persistence wired: script added to the takeover-full
pq loop + bundle/manifest lists (repo) and surgically to the TV
(manifest `sha256sum -c` clean). First-boot verification passed
2026-12-22: after reboot `PQ_MPFW_TASK` wchan resolves to the
cave (`PLAT_PQ_Mpfw_IRQ_Init`), gate 0. Residual risks: re-running
`PLAT_PQ_Mpfw_Init` via a debug shell would execute cave_wait as
IRQ_Init (garbage ms, then return — degraded, not corrupting);
gate byte2 writer still unknown (timed wait retained by design).
