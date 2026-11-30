# On-TV parity rerun with the quality-fixed module — 2026-11-30

Status: current (on-TV comparison; stock restored)
Last verified: 2026-11-30
Evidence class: on-TV (temporary staged run + read-only fb1 with pan-offset frame selection) + host recorder.
Supersedes: nothing (confirms PARITY-RERUN-2026-11-29 with the FILTER-VALUES module).

## Authorization and bundle

Owner-reauthorized single temporary staged takeover, same runbook as
PARITY-RERUN. Bundle rebuilt from the committed FILTER-VALUES source: tar
SHA256 `de8e7ecf…`, `mod_ui_vendor.so` SHA256 `79fa7b13…`, 35 modules.
On-TV manifest check passed, on-TV `--check` PASSED. This gives the
quality-fixed module its first on-TV evidence (FILTER-VALUES had none).

## Results

11 p0/04 rows ingested as `type=255`; channel comparison identical to
PARITY-ATV/PARITY-RERUN (full AE **0.3820%**, tabs **0.1321**, focus
**1.5095**). Filter comparison: full **7.29536**, panel **8.71211**, focus
**9.63076**, rows **10.939**, arrows **0.314815**/max 5 and **0.242284**/
max 4 — identical to PARITY-RERUN and to the host prediction in every
compared region. Visual check confirms the focused selector row, Dutch
labels, greyed Profielopties and Reset row.

## Frame selection correction (harness runbook fix)

`tvshot` splits raw fb1 into `_0` (offset 0) and `_1` frames without
accounting for the pan offset. This run's `_1` file held a frozen stock
"Geen signaal" buffer (no-RF banner; stock Aurora already stopped), while
`/sys fb1/pan` read `(0,0)` — scanout showed raw frame 0, which holds our
paint. Prior runs compared `_1` and matched; which raw buffer holds the
paint varies with the pan offset at takeover time. The runbook now selects
the capture frame by the current fb1 pan offset (the scanout buffer), not by
fixed suffix. No product code changed for this; the UI painted correctly
throughout.

## Restoration

`takeover-full.sh restore` returned to stock Aurora; optical restore refused
as usual; `reboot -f` cleared it with OPU at `0 0 0`. Staging and tar
removed. Final verification: fb1 **1920x2160**, vendor Aurora **1784**,
**0** helpers, **0** staging dirs, `oa_safe` present, `oa_boot`/`oa_fail`
absent. TV access returns to suspended; further on-TV work needs fresh owner
authorization.

Evidence: `artifacts/analysis/parity-values-rerun-2026-11-30/`.
