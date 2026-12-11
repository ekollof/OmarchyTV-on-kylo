# Filter quality value list corrected to the firmware list — 2026-11-30

Status: current (offline firmware recovery and host regression; first-key
claim corrected 2026-12-05 — see FILTER-ALL-KEY)
Last verified: 2026-12-05
Evidence class: firmware/Ghidra + objdump + langprofile + host recorder.
TV access: off limits at owner request; no TV contact or on-TV comparison.

## Correction

The old model gave the quality row five values (`ALL, UHD_HD_SD, UHD_HD, SD,
UHD`). The compound `UHD_HD_SD`/`UHD_HD` keys have no firmware basis.
`initialiseFields` case 5 builds at most four `SettingValue`s (ids 0-3):

| id | key | source |
|---|---|---|
| 0 | `ALL` (pool word `0x015435ff` → `"ALL"`) | DAT_00e8f80c, objdump `ldr` confirmed; corrected 2026-12-05 (FILTER-ALL-KEY) |
| 1 | `SD` | DAT_00e8f828 → 0x014fb987 |
| 2 | `HD` | DAT_00e8f82c → 0x015283b8 |
| 3 | `UHD` | DAT_00e8f830 → 0x014d5d67, only when the panel reports UHD capability |

The item label is the `UHD/HD/SD` literal (DAT_00e8f820), `HD/SD`
(DAT_00e8f824) on non-UHD panels. Label and SD/HD/UHD values are absent from
the langprofile, so i18n falls back to the literals, exactly as shipped. The
model is now `{"ALL", "SD", "HD", "UHD"}` (count 4); the first key is the
literal `"ALL"` (corrected 2026-12-05, FILTER-ALL-KEY).

## Regression and results

`check-channel-filter` asserts the four keys and the wrap order
(0→SD→HD→UHD→ALL→UHD). `check-ui-channels-stock` and both capture checks pass
pixel-identical to the FILTER-I18N baseline (channel panel MAE8 2.31351;
filter arrows 0.314815/0.242284; whole-filter full MAE8 7.29317), as expected:
the default row-0 rendering is untouched.

Full host suite: `rc=0`, zero errors. ARM `mod_ui_vendor.so` builds with the
pinned strict flags; SHA256
`79fa7b13edf2c5a2ed1b682794e510086ad0b579f833a8c9429571278bcdd76d`
(supersedes the on-TV `64b95c30` module, which did not have this fix).

## Limits and pause point

Panel-conditional UHD entry and the `HD/SD` label variant are unmodelled
(this set always takes the UHD branch). Provider-driven lists, the 27-value
letter model, mixed grey rows 6/8 and the vendor `""`→"Alles" mechanism stay
open. The new module has no on-TV evidence; its comparison is deferred until
TV access is reauthorized. No cold boot, CEC, RF tuner, audible amplifier,
full PVR/settings or transactional reload acceptance is claimed.

Evidence: `artifacts/analysis/filter-values-2026-11-30/`.
