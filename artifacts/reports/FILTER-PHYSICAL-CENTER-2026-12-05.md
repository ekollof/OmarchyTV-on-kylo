# Filter value centring is by physical width, not advance — 2026-12-05

Status: current (stock-capture comparison + shipped font metrics + host recorder)
Last verified: 2026-12-05
Evidence class: stock fb1 capture + font records + host recorder.
No TV operation; on-TV comparison deferred.
Supersedes: the advance quantity in
[FILTER-VALUE-CENTER-2026-12-04](FILTER-VALUE-CENTER-2026-12-04.md) and the
"Geen 1 px AA residual" line in
[FILTER-LABEL-ORIGIN-2026-12-05](FILTER-LABEL-ORIGIN-2026-12-05.md).

## Finding

"Geen" values sat 1 px left of stock (ink 565 vs 566; dx search
4.51→0.105 at +1) while every other value matched. The vendor centres by
**physical width** (the line renderer's advance sum adjusted by the last
glyph's right bearing), not advance:

| string | advance | physical | origin | ink (stock) |
|---|---:|---:|---:|---:|
| Geen | 90 | 88 | 565 | 566 (566) |
| Alles | 82 | 81 | 568 | 568 (568) |
| Numeriek | 171 | 171 | 523 | 527 (527) |
| Alleen TV | 162 | 162 | 528 | 528 (~528) |

Advance-centring fit Alles/Numeriek only by ceil parity. The painter now
takes the origin from `oa_font_text_layout_line` alignment 3 over a
1218-wide viewport centred on 609 (fallback: advance formula).

## Results

Host recorder (not scanout): panel **0.69321→0.504313**, rows
**0.717971→0.477199**, full **5.02332→4.96985**, focus_bar unchanged
4.03399. Full host suite rc=0. ARM `mod_ui_vendor.so` SHA256
`65f587cd565e4fcd3ae67dd1d669efbd82d904032f2655d503a157ceb5fdd56b`
(no on-TV evidence yet).

## Limits

Focused-row (row0) label/value AA coverage remains (no dx/dy shift
improves it; placement is correct). No cold boot/CEC/RF/amp claims.

Evidence: `artifacts/analysis/filter-physical-center-2026-12-05/`.
