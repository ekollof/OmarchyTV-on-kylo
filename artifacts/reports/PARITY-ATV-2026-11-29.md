# Exact p0/04 ATV parity run — 2026-11-29

Status: mixed (ATV parity current; selector/reload follow-ups superseded)
Last verified: 2026-11-30
Superseded-by: FILTER-SELECTOR-2026-11-30 and RELOAD-MAPPED-DSO-2026-11-30
Evidence class: on-TV (temporary staged run + read-only fb1) + host tests.

## Preparation

Owner-authorized temporary takeover. USB recovery remained mounted from the
prior window; `/conf/coredumpnoreset` retained. The parity bundle was rebuilt
with the 16448-byte control input and runtime ATV mapping, 68 OAI1 assets,
manifest verified on the TV and `--check` PASSED. Tar SHA256:
`6fb06740ab8e38f04c197f6d4cf5a7bcab6d10de3d26de2bfd0e7c6c2bc7199b`.

## Exact channel comparison

`channel-ingest` accepted the full 11-row p0/04 XML with every row
`type='255'` (`ok channels 11`, `mode runtime count 11`). A key repaint selected
row 1 and rendered C12/C07/BBC2/C21/CHANNEL 4/C04/C39/C43/BBC1/S15/ZDF with
**ATV** markers. Against the stock p0/04 reference:

| region | AE | MAE8 |
|---|---:|---:|
| full | 0.382% | 0.974 |
| panel | 0.940% | 2.398 |
| banner | 0.560% | 1.428 |
| tabs | 0.052% | **0.132** |
| list | 0.997% | 2.543 |
| focus row | 0.592% | **1.510** |
| row 2 | 1.012% | **2.581** |
| scrollbar | 5.507% | 14.042 |

This is the first same-data/same-marker on-TV comparison. It confirms the
recorder candidate and shows the earlier large banner/tab differences were a
service-data/capture-frame artifact, not a renderer defect. The remaining
channel difference is principally scrollbar art/edges.

## Filter selector finding

The filter popup metrics stayed deterministic (panel AE 3.536%, focus MAE8
10.477, rows 11.326). A speculative font-glyph `<`/`>` selector patch was
implemented and tested on a fresh TV start; it slightly worsened every metric
(panel 9.022, focus 10.559, rows 11.334). The vendor code uses image IDs
0x92/0x93, but those resolve to launcher strip assets rather than the visible
chevrons. The speculative patch was **fully reverted**. The exact path was
subsequently recovered as SettingType2/SVGSelectionBox images12/13 and
implemented offline in FILTER-SELECTOR-2026-11-30; its on-TV comparison remains
deferred while TV access is off limits.

## Reload diagnosis superseded

The original conclusion that this exposed a live reload/quiesce defect was
incorrect. A preserved-log A/B on 2026-11-30 reproduced SIGSEGV (`wait status
0x8b`) after truncating the mapped `.so` in place, while same-filesystem
temp+rename replacement of the identical module returned `ok`, stayed started
with `cleanup_pending 0`, and preserved the channel/filter parity metrics.
See [RELOAD-MAPPED-DSO-2026-11-30](RELOAD-MAPPED-DSO-2026-11-30.md). The ATV
measurements above remain current; transactional instance reload/rollback is
still a separate open contract.

## Restoration

Stock was restored with `reboot -f`; cleanup and final verification completed
2026-11-30: fb1 1920×2160, Aurora 1769, no openaurora/supervisor/helper, no
`/buffer/oa-parity*` staging, `oa_safe` present and `oa_boot`/`oa_fail` absent. Evidence:
`artifacts/analysis/parity-atv-2026-11-29/`.
