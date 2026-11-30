# On-TV parity rerun with the firmware-exact letter list — 2026-11-30

Status: current (on-TV comparison; stock restored)
Last verified: 2026-11-30
Evidence class: on-TV (temporary staged run + read-only fb1, pan-selected frame) + host recorder.
Supersedes: nothing (confirms PARITY-GREY-RERUN with the FILTER-LETTERS module).

## Authorization and bundle

Owner-reauthorized single temporary staged takeover, same pan-aware runbook.
Bundle rebuilt from the committed FILTER-LETTERS source: tar SHA256
`83b4803d…`, `mod_ui_vendor.so` SHA256 `b29fc543…`, 35 modules. On-TV
manifest check passed, on-TV `--check` PASSED. This run gives the letter-list
module its first on-TV evidence (FILTER-LETTERS had only host coverage).

## Results

11 p0/04 rows ingested as `type=255`. Pan read `(0,1080)`, so the compared
candidates are the frame-1 captures (this run's painted scanout buffer).
Channel comparison identical to every prior baseline (full AE **0.3820%**,
tabs **0.1321**, focus **1.5095**). Filter comparison: full **7.2556**,
panel **8.57163**, focus **9.63076**, rows **10.7599**, arrows **0.314815**/
max 5 and **0.242284**/max 4 — identical to PARITY-GREY-RERUN and the host
prediction in every compared region. Visual check confirms the focused
selector row, Dutch labels and both grey rows. Letter cycling itself was not
driven on TV; the wrap order is covered by the host `check-channel-filter`
regression.

## Restoration

`takeover-full.sh restore` returned to stock Aurora; optical restore refused
as usual; `reboot -f` cleared it with OPU at `0 0 0`. Staging and tar
removed. Final verification: fb1 **1920x2160**, vendor Aurora **1763**,
**0** helpers, **0** staging dirs, `oa_safe` present, `oa_boot`/`oa_fail`
absent. TV access returns to suspended; further on-TV work needs fresh owner
authorization.

Evidence: `artifacts/analysis/parity-letters-rerun-2026-11-30/`.
