# Filter letter row: firmware-exact 27 values — 2026-11-30

Status: current (offline firmware recovery and host regression; first-key
claim corrected 2026-12-05 — see FILTER-ALL-KEY)
Last verified: 2026-12-05
Evidence class: firmware/Ghidra + objdump + langprofile + host recorder.
TV access: off limits at owner request; no TV contact or on-TV comparison.

## Correction

The old model gave the letter row two values (`ALL`, `"A-Z"` placeholder).
`initialiseFields` case 3 builds one `"ALL"`-key `SettingValue` (pool word
`0x015435ff` points at `"ALL"`; corrected 2026-12-05, FILTER-ALL-KEY)
followed by **26 letter values constructed in a `0x41`-`0x5b`
(`'A'`-`'Z'`) loop** (decompile lines 258-271; loop bounds objdump-confirmed).
`"A-Z"` is not a dictionary key (the documented dump tool throws), so the
placeholder could never translate. The model is now the explicit 27-entry
list `{"ALL", "A", ..., "Z"}`; `ALL` is the literal first key
(FILTER-ALL-KEY-2026-12-05).

## Regression and results

`check-channel-filter` pins the 27 count, the `A`/`Z` endpoints and the wrap
order (0→1 `A`, +25→`Z`, →0 `ALL`, -1→`Z`). `check-ui-channels-stock` and both
capture checks pass pixel-identical to every prior baseline (channel panel
MAE8 2.31351; filter arrows 0.314815/0.242284), as expected: the default row-0
rendering is untouched by the value-list change.

Full host suite: `rc=0`, zero errors. ARM `mod_ui_vendor.so` builds with the
pinned strict flags; SHA256
`b29fc5433db0c58be2555e2f8897d5cb8b5c3f81f4d55099f701b6e7eb34f8fb`
(supersedes `3c321000`; the new module has no on-TV evidence yet).

## Limits and pause point

Provider-driven value lists (TKGS categories, installed profiles including
white rows 7/8 on a configured set, transponder/satellite names), the
panel-conditional UHD entry and `HD/SD` variant, and the vendor `""`→"Alles"
mechanism stay open. The on-TV comparison is deferred until TV access is
reauthorized. No cold boot, CEC, RF tuner, audible amplifier, full PVR/settings
or transactional reload acceptance is claimed.

Evidence: `artifacts/analysis/filter-letters-2026-11-30/`.
