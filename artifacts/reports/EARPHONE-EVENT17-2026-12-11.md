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

`mod_audio_source` now subscribes to `OA_TOPIC_EARPHONE` in `m_start`
(unsubscribes in stop/quiesce). The handler updates `ep_plugged` and,
when `audio.source_enable=1`, runs the recovered SwitchHP mode
selection (plugout: 4→2, 3→1, else 3; plugin: 4→2, else 3) through the
existing `switch_hp()` — the modes 1/2 table branch is the existing
PLAT_VAUD_SwitchHP recovery. `check-audio-source` pins mode 3 (default
sound-output), mode 1 (plugout, sound-output 3), mode 2 (plugin,
sound-output 4) and the disabled gate (state-only, no HAL calls).

Still deferred (no HAL equivalents yet): the handler's speaker
mute/datatype steps, balance(0/1) and post-params(15/16) calls, and the
DEV_AMP mute/HP-mute loops (amp service `set_mute`/`hp_mute` exist but
the vendor loop semantics — per-amp iteration, flag bytes, speaker-
power delay — are not yet mapped). GPIO ownership and any audible
effect remain untested on hardware.

Update 2026-12-11 (bottoms): `PLAT_AOUT_SetSpeakerMute` applies through
KItem 0x43 / EasySet 0x4b etc. by speaker record type — identical to
`mod_audio_source`'s existing `speaker_mute()`; `SetSpeakerHWMute`
bottoms in `Hal_Audio_Ctrl(0x35,{devId,hw})` with devId = speaker index
(`PLAT_AOUT_Init` sets rec[2]=index, never overwritten);
`SetSpeakerDataType` bottoms in EasySelect 0x1b / Ctrl 0x15 tables.
`SetBalance` is a channel-indexed profile lookup
(`PLAT_VAUD_SetSpeakerVolumeBalance`), and `SetPostParamsValue` builds
the AQ block by index (15/16). The handler's speaker-pair globals are
runtime profile state (initial `{0x7fff,1,2,1}` at 0x175d8dc;
`ICE_AudioInit` stores pair[0]=0 on the 6Watt profile paths, then
`PLAT_VAUD_SetSpeakerMap(pair0,pair1,pair2)` — our spk_map0/1 defaults
come from the same stock profile words). Registration recovered below;
still blocking the remaining steps: the 0x18e9e10 mute-argument byte
and amp-count/loop flag semantics.
Full notes: `artifacts/analysis/plat-aout-records-2026-12-11/`.

Update 2026-12-11 (speaker steps implemented): registration recovered —
`PLAT_AOUT_SetPathConfig(spk,port)` sets type=port and found=1, and
`PLAT_Audio_Init` registers (0,1),(1,5),(2,6),(3,7),(5,8) statically.
The grounded steps are now wired in vendor order: plugout
pair-unequal `SetSpeakerMute(0,1)` + `HWMute(0,1)` (Ctrl 0x35) +
`SetSpeakerDataType(0,4)` (Ctrl 0x2f {0,3} for record type 1) before
SwitchHP; plugout-else `SetSpeakerMute(1,0)`; plugin-else
`HWMute(0,0)`. `check-audio-source` pins each sequence. Still deferred:
the pair0 mute-argument byte @0x18e9e10 (semantics unrecovered),
balance/post-params, and the amp-mute loops. ARM `mod_audio_source.so`
SHA256 `78839dcb9b48290c88df95d95d8309846ade99844f454363f9aebdc55a9b529b`
(no on-TV evidence).

No TV operation. ARM `mod_audio_source.so` SHA256
`2b9ff9f54e26e1c7c8de6a5aad1f659687f65068642b2a0a190f297068506237`
(previous build; since superseded above).
