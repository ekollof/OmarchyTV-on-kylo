# Filter label origin, disabled-row font16 labels, value origin-Y — 2026-12-05

Status: current (stock-capture comparison + shipped font metrics + host recorder)
Last verified: 2026-12-05
Evidence class: stock fb1 capture pixels + font records + host recorder.
No TV operation; on-TV comparison deferred.
Supersedes: the label/value placement residuals in
[FILTER-ROWS-2026-12-04](FILTER-ROWS-2026-12-04.md) (dense-ink
+4/+7/−1/−1 was, AA-blocked claim for rows 5–8).

## Findings (all measured against the stock capture)

1. **Slash offset 16.** Stock ink bottoms: plain rowY+45, slash
   rowY+50, descender-main rowY+49. Font7 metric bottoms: plain 49,
   `/` 54, descenders 57. Slash-only labels (TV/Radio,
   Gratis/Betalen, UHD/HD/SD) sat 1 px high (dy search: row2 label
   MAE8 8.018→0.297 at +1). `oa_filter_label_bottom_offset`: descender
   17, slash-only 16, plain 21.
2. **Disabled labels are font16; their values stay font7.** Stock
   Profielopties ink 232×47 and Satellietlijst ~213×47 match font16
   probe values exactly (font7: 210×41/194×40); Geen/Alles values
   match font7 (87×31/81×32). Disabled labels draw in font16 with
   descender bottom offset 7 (stock ink bottom rowY+59).
3. **Label origin + bearing.** Unfocused enabled rows share origin
   panel.x+37 (stock ink left − first-glyph bearing = 179 on all
   seven rows); the painter blitted the crop at ink x, losing the
   bearing (Favorieten off by 3). Disabled rows sit at panel.x+39
   (dx search MAE8 13.3→0.22 at +2).
4. **Value origin-Y.** The vendor draws at a fixed string origin
   (rowY−4 enabled, rowY−2 UFI — the +2 skin shift): ink top =
   originY + string top-offset. "Geen" (top_off 18) sits 1 px below
   "Alles" (17) at the same dy. Values now blit at
   `y + dy − refTop + top_off`.

## Results

Host recorder (not scanout): filter full **6.03997→5.02332**, panel
**4.28483→0.69321**, rows **5.29590→0.717971**, focus_bar unchanged
4.03399. Per-row labels now ≤0.30 MAE8 except the focused row.

## Limits

Focused row0 label/value AA coverage (no shift improves it — placement
is right, coverage differs). "Geen" values sat 1 px left of stock
(origin/advance mechanism since resolved by physical-width centring,
FILTER-PHYSICAL-CENTER-2026-12-05). ARM
`mod_ui_vendor.so` SHA256
`824d5ee4cd438ace020475a745431322e9510dc3bcf05f61172d0f61021ca8d1`
(no on-TV evidence yet). No cold boot/CEC/RF/amp claims.

Evidence: `artifacts/analysis/filter-label-origin-2026-12-05/`.
