# Mapped-DSO overwrite caused the ui_vendor reload crash — 2026-11-30

Status: current
Last verified: 2026-11-30
Supersedes: the hot-reload diagnosis in PARITY-ATV-2026-11-29
Evidence class: on-TV controlled A/B + host regression; stock restored.

## Correction

The 2026-11-29 crash was **not a ui_vendor quiesce defect**. The staging
command used `cat candidate.so > modules/mod_ui_vendor.so`, truncating and
rewriting the inode while the running core had it mapped with `dlopen`.
Replacing that pathname by same-filesystem temp+rename allowed the exact same
module, state and reload command to complete.

The tested module was the non-speculative build, SHA256
`0984ba5807dcbe901888358cffa83523819a4458d0d56b75f1c4e85ddcb93ac1`.
The tested parity tar SHA256 was
`150933b33e2e0ba3cc13f275c9207bf2bf8c5d9ee3e23ede88b7bdd1508a79c3`.
Manifest and on-TV `--check` passed before takeover.

## Unsafe in-place overwrite: reproduced SIGSEGV

With 11 ATV rows ingested and the filter popup open, a byte-identical copy of
the mapped module was written over its live pathname, then reloaded:

```text
cat ./mod_ui_vendor.same.so > ./modules/mod_ui_vendor.so
reload ui_vendor -> client rc=0, empty reply
oa-supervise: child 4571, startup 75000 ms, heartbeat timeout 5000 ms
oa-supervise: host loop alive, first present acknowledged
oa-supervise: stable; failure streak cleared
oa-supervise: child exited (wait status 0x8b)
oa-supervise: failure streak 1/3
oa-supervise: exec vendor fallback /vendor/com.nvt.idtv/aurora.elf
```

`0x8b` has `WIFSIGNALED` set and signal 11 (SIGSEGV). The socket vanished and
the supervisor restored stock. The log was copied to durable evidence before
cleanup; no kernel fault PC/backtrace was available, so none is claimed.

## Atomic replacement: reload and parity pass

After a fresh takeover, the same filter state was recreated. The candidate was
copied to `modules/.mod_ui_vendor.so.new`, hash-verified, chmodded and renamed
over the target:

```text
old inode 55487
0984ba5807dcbe901888358cffa83523819a4458d0d56b75f1c4e85ddcb93ac1  modules/.mod_ui_vendor.so.new
new inode 55668
reload ui_vendor -> ok
name ui_vendor / state started / cleanup_pending 0 / activation_rejected 0
services ui.portal:v2
oa-supervise: child 4451, startup 75000 ms, heartbeat timeout 5000 ms
oa-supervise: host loop alive, first present acknowledged
oa-supervise: stable; failure streak cleared
```

No child exit or fallback followed. Post-reload fb1 comparisons against the
same stock references were unchanged:

| screen / region | AE | MAE8 |
|---|---:|---:|
| channel full | 0.3820% | 0.9741 |
| channel tabs | 0.0518% | 0.1321 |
| channel list | 0.9971% | 2.5427 |
| channel focus row | 0.5920% | 1.5095 |
| channel row 2 | 1.0123% | 2.5813 |
| filter full | 2.8947% | 7.3814 |
| filter panel | 3.5357% | 9.0160 |
| filter focus bar | 4.1087% | 10.4771 |
| filter rows | 4.4417% | 11.3264 |

This reruns the end-to-end channel/filter acceptance path after a successful
live reload. It does not close the remaining scrollbar/selector-art or larger
platform gates.

## Prevention and regression

`openaurora/tools/boot/atomic-install-module.sh` now performs the safe sequence:
require regular candidate/target `.so` paths, create a unique temporary file
beside the target, copy/chmod/hash it, rename it over the target, then verify
the installed hash and changed inode. It is bundled and manifest-covered;
`check-staged-bundle.sh` requires it.

`make check-atomic-module` passes:

```text
ok atomic module install: same-directory rename preserves bytes/mode and changes inode
ok atomic module install: identical-byte replacement still changes the mapped inode
ok atomic module install: missing/non-.so/symlink inputs fail without touching the target
all atomic module install tests passed
```

The script SHA256
`516383c21d7efdb4f3db236fdcae45216011cd1fff6daa2bece2ef0a9e7f0a12`
was separately verified on the TV before execution. A disposable `/tmp` test
using the TV shell passed (`inode 19650 -> 19311`, bytes/mode/no-temp verified),
and the script plus fixture were removed. This was not a takeover or hardware
test.

## Repository verification

```text
make -j4 check: rc=0, errors=0
ok atomic module install: same-directory rename preserves bytes/mode and changes inode
ok atomic module install: identical-byte replacement still changes the mapped inode
ok atomic module install: missing/non-.so/symlink inputs fail without touching the target
all atomic module install tests passed
sh tools/docs/check-docs.sh: docs checks passed (354 reports)
ARM full-replacement bundle: 35 modules
check-staged-bundle: 67 manifest entries verified; ARM EABI5; risky gates off
mod_ui_vendor.so: 0984ba5807dcbe901888358cffa83523819a4458d0d56b75f1c4e85ddcb93ac1
bundled atomic-install-module.sh: 516383c21d7efdb4f3db236fdcae45216011cd1fff6daa2bece2ef0a9e7f0a12
```

## Limits

- Atomic **file staging** protects the old mapping. It does not make
  `oa_module_reload` transactional: the host still unloads before loading the
  replacement, and a candidate restore/start failure can leave the module
  absent. Backup/rollback remains separate. The installer does not rewrite the
  bundle manifest; a changed candidate must be rebuilt/restaged before a later
  manifest-checked start. The A/B used identical bytes, so its manifest stayed
  valid.
- The A/B clears the previously reported ui_vendor steady-state reload path
  only. Other modules, delayed cleanup workers and cold-start ownership still
  need their own live evidence.
- The core's non-atomic instance-reload contract remains documented in
  `openaurora/docs/ARCHITECTURE.md`.

## Restoration

The takeover was stopped with `takeover-full.sh restore`; the known optical
restore refusal was followed by staging removal and `reboot -f`. Final stock
verification: fb1 `1920,2160`, vendor Aurora PID 1769, no
openaurora/supervisor/helper, no `/buffer/oa-reload*` or `/buffer/oa-parity*`,
`oa_safe` present and `oa_boot`/`oa_fail` absent.

Evidence: `artifacts/analysis/reload-mapped-dso-2026-11-30/`.
