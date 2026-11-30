# Filter mixed grey rows resolved: row 8 grey, row 6 white — 2026-11-30

Status: current (offline stock-pixel analysis and host regression)
Last verified: 2026-11-30
Evidence class: stock fb1 capture (zoomed re-examination) + host recorder.
TV access: off limits at owner request; no TV contact or on-TV comparison.

## Finding

The earlier coarse sampling left rows 6/8 ambiguous ("mixed white/grey").
A zoomed re-examination of the stock capture rows 5-8 settles it:

| row | stock rendering | model |
|---|---|---|
| 5 UHD/HD/SD | white | white (unchanged) |
| 6 Favorieten/Geen | **white** — the grey count was antialiased fringe on white glyphs | white (unchanged, correct) |
| 7 Profielopties/Geen | fully grey | grey (FILTER-SELECTOR, unchanged) |
| 8 Satellietlijst/Alles | **grey** | was white → now grey |
| 9 Reset | white | white (unchanged) |

This matches the documented live state (STOCK-UI-LIVE-CAPTURES:
"Profielopties=Geen (greyed), Satellietlijst=Alles (greyed)") and the
firmware gates (case-7 operator profiles, case-8 satellite support): this
set has neither configured, so both rows render UFI `#AAAAAA`
(`settingListSelectionBoxUFI` record 507).

## Implementation

One catalogue field: row 8 `enabled 1 → 0`. The existing disabled-row path
covers ink (`#AAAAAA` unfocused, `#7E000A` focus) and arrow suppression.
`check-channel-filter` asserts the flag; the row-8 recorder case comment now
names the case-8 gate.

## Regression and results

All captures improve or hold; focus and selector crops are untouched:

| region | before MAE8 | after MAE8 |
|---|---:|---:|
| filter full | 7.29317 | 7.25341 |
| filter panel | 8.71211 | 8.57163 |
| filter focus bar | 9.63076 | 9.63076 |
| filter rows | 10.93900 | 10.75990 |
| arrows | 0.314815/0.242284 | unchanged |
| channel screen | unchanged | unchanged |

Full host suite: `rc=0`, zero errors. ARM `mod_ui_vendor.so` builds with the
pinned strict flags; SHA256
`3c321000f78fea7bf19ee9111b2101a964c94d53ed78f81ffa196457a6c18f07`
(supersedes `79fa7b13`; the new module has no on-TV evidence yet).

## Limits and pause point

Provider-enabled rows (a set with configured profiles/satellite would show
rows 7/8 white) are unobserved. Panel-conditional UHD, the `HD/SD` variant,
provider lists, the 27-value letter model and the vendor `""`→"Alles"
mechanism stay open. The on-TV comparison is deferred until TV access is
reauthorized. No cold boot, CEC, RF tuner, audible amplifier, full
PVR/settings or transactional reload acceptance is claimed.

Evidence: `artifacts/analysis/filter-grey-rows-2026-11-30/`.
