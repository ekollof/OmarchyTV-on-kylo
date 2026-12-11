# Event-17 earphone consumer recovered — 2026-12-11

Status: current (firmware recovery; implementation deferred)
Last verified: 2026-12-11
Evidence class: firmware instructions (objdump cache + Ghidra
FindCallers, read-only) + raw ELF words. No TV operation.
Supersedes: "the exact event-17 handler remains open" in
[EARPHONE-DETECTOR-2026-11-11](EARPHONE-DETECTOR-2026-11-11.md).

## Chain

`ICE_AudioInit` @0x7e1164 registers PLAT_OS event 17 (0x11) with handler
@0x7ddd45 (`PLAT_OS_RegisterCallback(0x11, DAT_0x7e18ac)` @0x7e1754;
events 9/7 share another handler). `PLAT_OS_SendEvent` @0x8aa9b4
dispatches to the subscriber list at 0x197d5a4 by event id. The handler
(Ghidra has no function there; transcribed from instructions
0x7ddd44..0x7de046) takes the plugin flag in r2:

- **Plugout (0):** sound-output 3 → `SwitchHP(1)` (2 if re-read gives
  4) + balance(1) + post-params(15) + amp loop (HP_Mute 0, amp Mute 1
  under flag conditions); sound-output 4 → same path (mode 2);
  otherwise `SwitchHP(3)` + speaker mutes + amp Mute(0) loop.
- **Plugin (1):** sound-output 4 → `SwitchHP(2)`, amp0 Mute(1), then
  the amp loop when output is 0/3; otherwise `SwitchHP(3)`, speaker
  datatype/mute selections, balance(0), post-params(16), then the
  same amp-loop tail.

Full transcription: `artifacts/analysis/earphone-event17-2026-12-11/`.

## Implementation status

Not yet wired: our detector already emits `OA_TOPIC_EARPHONE`
(`mod_source`, `source.earphone=1`), and `mod_audio_source` has
`switch_hp()` + the amp service exposes mute/hp_mute, but the handler's
speaker mute/datatype/balance/post-params steps have no HAL equivalents
in `mod_audio_source` (state-only today) and the amp loops need the
amp-owner service. Wiring SwitchHP alone would misrepresent the vendor
sequence, so the consumer is deferred to a dedicated slice.

No behavior change this slice; docs only. No TV operation.
