# On-TV parity rerun with the grey-row module — 2026-11-30

Status: current (on-TV comparison; stock restored)
Last verified: 2026-11-30
Evidence class: on-TV (temporary staged run + read-only fb1, pan-selected
frame) + host recorder.
Supersedes: nothing (confirms PARITY-VALUES-RERUN with the newer module).

## Authorization and bundle

Owner-reauthorized single temporary staged takeover, same pan-aware runbook.
Bundle rebuilt from the committed FILTER-GREY-ROWS source: tar SHA256
`7aace96e…`, `mod_ui_vendor.so` SHA256 `3c321000…`, 35 modules. On-TV
manifest check passed, on-TV `--check` PASSED.

## Results

11 p0/04 rows ingested as `type=255`; channel comparison identical to every
prior baseline (full AE **0.3820%**, tabs **0.1321**, focus **1.5095**).
Filter comparison: full **7.2556**, panel **8.57163**, focus **9.63076**,
rows **10.7599**, arrows **0.314815**/max 5 and **0.242284**/max 4 — matching
the FILTER-GREY-ROWS host prediction exactly in every compared region.
Visual check confirms both Profielopties and Satellietlijst grey with white
Favorieten above and Reset below.

This run gives the grey-row module its first on-TV evidence (it had only
host coverage in FILTER-GREY-ROWS).

## Restoration

`takeover-full.sh restore` returned to stock Aurora; optical restore refused
as usual; `reboot -f` cleared it with OPU at `0 0 0`. Staging and tar
removed. Final verification: fb1 **1920x2160**, vendor Aurora **1784**,
**0** helpers, **0** staging dirs, `oa_safe` present, `oa_boot`/`oa_fail`
absent. TV access returns to suspended; further on-TV work needs fresh owner
authorization.

Evidence: `artifacts/analysis/parity-grey-rerun-2026-11-30/`.
