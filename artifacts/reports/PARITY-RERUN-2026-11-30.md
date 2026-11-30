# On-TV channel/filter parity rerun with the i18n-keyed module — 2026-11-30

Status: current (on-TV comparison; stock restored)
Last verified: 2026-11-30
Evidence class: on-TV (temporary staged run + read-only fb1) + host recorder.

## Authorization and bundle

The owner reauthorized a single temporary staged takeover in this session
(the standing 2026-11-30 constraint had suspended TV access). The bundle was
rebuilt from committed source with no code changes for this run: tar SHA256
`230d58de…`, `mod_ui_vendor.so` SHA256 `64b95c30…` (selector arrows, i18n
keys, disabled-row grey), 35 modules. On-TV `sha256sum -c manifest.sha256`
passed and on-TV `--check` PASSED. No persistent replacement, boot-hook
change, or left-disabled watchdog.

## Channel result (identical to baseline)

11 p0/04 rows ingested as `type=255` (`ok channels 11`), ATV markers rendered.
Same-data comparison: full AE **0.3820%**, tabs MAE8 **0.1321**, banner
**1.4284**, list **2.5427**, focus row **1.5095**, row 2 **2.5813**, scrollbar
**14.04** — identical to PARITY-ATV-2026-11-29 to all printed digits. The
i18n-key swap changed no channel pixel.

## Filter result (host prediction confirmed on TV)

| region | on-TV MAE8 | host prediction | delta |
|---|---:|---:|---|
| full | 7.29536 | 7.29317 | +0.00219 (outside compared regions; capture noise) |
| panel | 8.71211 | 8.71211 | 0 |
| focus bar | 9.63076 | 9.63076 | 0 |
| rows | 10.939 | 10.939 | 0 |
| left arrow | 0.314815 (max 5) | identical | 0 |
| right arrow | 0.242284 (max 4) | identical | 0 |

The host recorder now predicts on-TV rendering of this screen exactly in every
compared region. Remaining filter difference is scrollbar-adjacent art, mixed
grey rows 6/8, and whole-popup background — not the selector, keys, or
disabled-row ink.

## Restoration

`takeover-full.sh restore` returned to stock Aurora; optical restore refused
as usual (standing issue) and `reboot -f` cleared it with OPU volume at
`0 0 0`. Staging and tar removed. Final verification: fb1 **1920,2160**,
vendor Aurora **1778**, **0** helpers, **0** staging dirs, `oa_safe` present,
`oa_boot`/`oa_fail` absent. TV access returns to suspended; further on-TV
work needs fresh owner authorization.

Evidence: `artifacts/analysis/parity-rerun-2026-11-30/`.
