# Focused filter row is font20 bold — 2026-12-05

Status: current (stock-capture coverage measurement + font records + host recorder)
Last verified: 2026-12-05
Evidence class: stock fb1 capture + shipped font records + host recorder.
No TV operation; on-TV comparison deferred.
Supersedes: "focused row font16" in
[FILTER-TEXT-2026-12-04](FILTER-TEXT-2026-12-04.md) /
[FILTER-ROWS-2026-12-04](FILTER-ROWS-2026-12-04.md) for the filter popup.

## Finding

Alpha-coverage measurement on the focus bar (G-channel projection
#FE9419→#7E000A): stock "Zendertype" ink 223×45 with alpha-sum 2423.8,
"Alles" 90×36 / 1017.8. Font16 renders 220×47/1815 and 89×37/757 (the
33% coverage deficit behind focus_bar MAE8 4.03); font20 renders
223×45/2423.7 and 90×36/1017.5 — exact. No dx/dy shift improves the
font16 render: placement was right, the weight was wrong. This matches
the FA-skin bold-marker mechanism (UI-TEXTBOX-COMPOSE: FA488 → font20).

## Implementation

`ui_vendor` opens `ui.font_bold_id` (default 20) next to font16 in
`settings_text_load`, with the same cleanup handoff
(`font_bold_data` in `vendor_cleanup`); failure is non-fatal and the
focused row falls back to font16 (synthetic fixtures). Focused filter
label+value use it; value ref_top becomes 19. Channel-list focused
rows are unchanged.

## Results

Host recorder (not scanout): focus_bar **4.03399→0.0871127** (max
delta 5), panel **0.504313→0.235947**, rows **0.477199→0.135136**
(max delta 10), filter full 4.96985→4.89388 (remainder is the
underlying channel screen). Full host suite rc=0. ARM
`mod_ui_vendor.so` SHA256
`88fe356db65c179cdd6e8dc05db40d176b1598d88895a3c87f98f03c6831d7d9`
(no on-TV evidence yet).

Evidence: `artifacts/analysis/filter-bold-focus-2026-12-05/`.
