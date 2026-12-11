# Filter first-value key is literally "ALL" — 2026-12-05

Status: current (firmware correction; no code behavior change)
Last verified: 2026-12-05
Evidence class: firmware (initialiseFields instructions + ELF bytes +
Ghidra data dump) + langprofile. No TV operation.
Supersedes: the empty-key claim in
[FILTER-I18N-2026-11-30](FILTER-I18N-2026-11-30.md),
[FILTER-VALUES-2026-11-30](FILTER-VALUES-2026-11-30.md) and
[FILTER-LETTERS-2026-11-30](FILTER-LETTERS-2026-11-30.md).

## Correction

Those reports stated the first filter value passes an empty key `""`
(pool word `0x015435ff`) rendered "Alles" by an unexplained vendor path.
That is wrong. Three independent reads agree the word points at the
string `"ALL"`:

- `initialiseFields` @0x00e8f1a4 builds every first value with
  `r3` loaded from literal pools @0xe8f4e4 / @0xe8f80c;
- the ELF word there is `0x015435ff`, whose bytes are `41 4c 4c 00`
  ("ALL"), confirmed by the Ghidra `data:` dump and raw ELF reads;
- the shipped langprofile has `ALL` (eng "All", dut "Alles").

The render path needs no special case: `SettingValue`'s ctor
@0xd27cc0 stores `resourceManager->lookupString(key)`, and
`Dictionary::translate` @0x11fac40 returns the key itself for an empty
first byte — so an empty key could never have produced "Alles".

## Consequence

No behavior change: the catalogue already used the `ALL` key. Only the
comments/docs claiming an unexplained `""` mechanism were wrong; they
are corrected at their sources. The open-questions entry is closed.

Evidence: `artifacts/analysis/filter-all-key-2026-12-05/`.
