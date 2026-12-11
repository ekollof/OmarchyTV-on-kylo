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

Still deferred at that point: the handler's speaker
mute/datatype steps, balance(0/1) and post-params(15/16) calls, and the
DEV_AMP mute/HP-mute loops (amp service `set_mute`/`hp_mute` exist but
the vendor loop semantics — per-amp iteration, flag bytes, speaker-
power delay — are not yet mapped). GPIO ownership and any audible
effect remain untested on hardware. Speaker steps were wired later
the same day (see updates below).

Update 2026-12-11 (balance/amp bottoms): `SetBalance` is a
channel-indexed lookup into the runtime ICE volume/balance table
@0x18e9e10 (BSS; only `ICE_AudioVolume` writes it — live UI state, not
static data), calling `PLAT_VAUD_SetSpeakerVolumeBalance` (clamps
vol≤100, bal∈[−50,50], `SetSpeakerBalance(bal+50)`,
`SetSpeakerVolume` if changed) plus DRC/DB/DAP-post-gain when bal≠0.
`DEV_AMP_GetAmpCount` returns the runtime registration count
@0x192fa5c; `DEV_AMP_Mute` dispatches via amp vtable+0x70.
`SetPostParamsValue(15/16)` builds the AQ block by index. These steps
need ICE sound-control state modeling (per-channel volume/balance,
amp count) — not derivable from the static ELF. Full notes:
`artifacts/analysis/earphone-balance-amp-2026-12-11/`.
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

Update 2026-12-11 (volume sentinel + apply chain): `Profile_GetStartupVolumeLevel`
reads hwprofile `AudioSettings/VolumeLevel` with default **15**;
`ICE_AudioVolume` itself has no zero-sentinel branch (clamp only), so
whether settingsDB `m_volume=0` maps to 15 or literal 0 is decided in
the profile/settings-apply layer. `UserPreferences::applyDefaults`
seeds the volume field (+1000) from `getStartupVolumeLevel()`; all
archived settingsDB copies agree (m_volume=0, m_headphone_volume=20,
sound-output 1). The apply block reads a populated profile struct (no
field stores in the apply function), and the hwprofile walker desyncs
on kind-2 entries before VolumeLevel. Loader traced further:
`getVolume()` returns +1000 directly, headphone volume is +0x1e8, and
the loader shell shows no zero substitution. MemberAccess traced:
m_volume maps to +1000 (descriptor offset slot stores this+1000);
setVolume is a plain store; applyDefaults' only caller is the Fransat
defaults path. Boot order resolved: `doInitialNVRAMOperations` runs
`applyUserPreferencesDefaultSettings` only on DB-read failure paths —
a successful DB load wins, so on this set the ICE table defaults are
the DB values (main vol 0, headphone vol 20, balances 0). The balance
step is now wired with that modeled state (Ctrl 0x16 {chan,bal+50} +
volume-if-changed, apply gated outUnit≠0); `check-audio-source` pins
Ctrl 0x16 {4,50}/{0,50}. Still deferred: post-params(15/16) and the
amp-mute loops. ARM `36d2db68…` (no on-TV evidence). See
`artifacts/analysis/volume-sentinel-2026-12-11/`,
`artifacts/analysis/volume-apply-trace-2026-12-11/` and
`artifacts/analysis/memberaccess-volume-2026-12-11/`.

Update 2026-12-11 (volume apply): `FUN_00887154` applies speaker volume
by devId — EasySet 0x42 (main) / 0x45 (HP lineout) / 0x4f (SCART) /
0x4a (SPDIF) with the stored L volume; `ICE_AudioVolumeCorrection`
±15-adjusts the two table channel volumes. (Balance step since wired
— see update above.) See
`artifacts/analysis/aout-volume-apply-2026-12-11/`.

Update 2026-12-11 (profile defaults): archived settingsDB copies agree
— m_volume=0, m_balance=0, m_headphone_volume=20, m_headphone_balance=0,
m_audio_lineout_headphone=0, m_sound_output_mode=1 (dated copies;
m_volume=0 sentinel semantics unresolved). Bottoms:
`PLAT_AOUT_SetSpeakerBalance` = Ctrl(0x16,{devId==1?4:devId==2?1:0, bal});
`SetSpeakerVolume` stores L/R then applies via FUN_00887154 when
outUnit≠0. Wiring needs live/default confirmation first. See
`artifacts/analysis/ice-profile-defaults-2026-12-11/`.

Update 2026-12-11 (lineout toggle surface): the ICE setter contract is
implemented as the openaurora analogue of the nebula toggle surface —
`oa_audio_source_iface` v2 appends `set/get_lineout_headphone`
(published v2; v1 prefix unchanged). `set_lineout` persists
best-effort via the settings service (`m_audio_lineout_headphone`,
checked first as in NovoSoundSettings), then runs the vendor path:
already-desired shortcut (return 0, no HAL), else teardown
(speaker-mute + HP-mute when finished && EP plugged), headphone-volume
char (`'d'` when on) via the recovered `_ice` clamp/balance rules,
mode select (so3+EP: PostParams(15)+SwitchHP(1); so3+!EP: neither;
so4: 2; so0/!on: 3; else 4), setup unmutes, finished=1.
`FROST_Sleep(50)` delays skipped (timing only); SeFTO stores are
VAUD-state-only. CLI `audio-source-lineout <0|1>` /
`audio-source-lineout-state` added in core/control.c.
`check-audio-source` + `check-control` pin all paths. ARM
`mod_audio_source.so` `9753818b…`, app `6c750965…` (no on-TV evidence).

Update 2026-12-11 (setter runtime caller): the runtime toggle path is
fully recovered — JS-bound `nebula::SoundSettings::
setDigitalAudioLineoutHeadphoneStatus(bool)` @0x127eb98 (meta table
@0x160b30, no native callers) → `NEBULA_SoundSettingsEnableDigital-
AudioLineoutHeadphone` @0x11ad878 → `NebulaSoundSettings::
setDigitalAudioLineoutHeadphoneStatus` @0x1194d00 (virtual
`[vtable,#0x134]`) → `NovoSoundSettings::
enableDigitalAudioLineoutHeadphone` @0xf453f8 (persists pref byte
+0x7c, then EASI setter) → SoundController → ICE setter. Both the
boot-apply and runtime paths end with `finished=1` (shortcut or full
path), so modeling `lineout_finished=1` at start is correct; no
toggle surface exists in openaurora yet (lands with the
sound-settings/nebula UI). ARM `c96014cd…` (comment-only change).

Update 2026-12-11 (plugin post-params(16)): case 0x10 decoded from
instructions @0x78cc60..0x78cd90. Profile struct @0x175a9a8 static words
(word0=1, word1/2/4=0, word6=1, word18=5, word25=0) drive the stores;
gates on this set: NTSMode off (no devprofile file → int-read default
0), DTSVirtualX off (swprofile type-5 inline value 0), DAP gate
word18=5 outside 1..4 (else-branch stores only), SurroundType="DTS" but
word4=0. SetSurroundSoundPara byte stores and the +0x4d8 derivation from
captured-block words +0x4dc/+0x734 are reproduced in
`postparams16_step`, wired after balance/mute/HWMute in the plugin
else-branch; the case-15 +0x48 word now also uses word6 (so==4?0:1).
`check-audio-source` pins the resend position. ARM `1eb65eca…` (no
on-TV evidence). Remaining deferred: setter runtime UI caller
(superseded by the setter-runtime update above: chain recovered,
toggle surface lands with the sound-settings UI).

Update 2026-12-11 (flagA lifecycle + gated steps): boot apply calls the
setter with the DB bool (already-desired shortcut sets finished=1;
full path also ends finished=1), so `lineout_finished` is modeled 1
after start. FlagA-gated steps wired: plugout so3/4 `HP_Mute(0)` when
finished && pair4==0 (before Mute(1); strcmp 100ms delay skipped,
timing only), plugin tail `Mute(0)` when finished (before HP_Mute(1)).
`check-audio-source` pins both. Still deferred: plugin post-params(16)
(superseded by the post-params(16) update above) and the setter's
runtime UI caller (superseded by the setter-runtime update above).
ARM `fe12ce73…` (no on-TV evidence).

Update 2026-12-11 (mute-arg byte + setter): the handler's pair0
SetSpeakerMute argument is ICE table entry0 word0 low byte = main
volume low byte (0 at DB defaults) — now wired in plugout-else and
plugin-else order. The flagA setter (`ICE_SoundControlSetLineoutFromHeadphone`)
is fully recovered (teardown/setup sleeps, mode select, finished=1)
but has no caller in our modules (UI lineout setting unported), so
flagA stays 0 matching the default-off DB state (superseded by the
flagA-lifecycle update above: boot apply sets it 1). ARM `2ebb8b7c…`.

Update 2026-12-11 (flag globals): flagA is
`gb8LineOutFronHeadPhoneFinished` @0x18e9e08 (written only by the
unported `ICE_SoundControlSetLineoutFromHeadphone`; stays 0 here, matching
the default-off DB state, so flagA-gated HP/Mute steps skip). pair[4]
@0x175d8ec starts 1 and `ICE_AudioStart` clears it (HP_Mute(0) first when
EP plugged); modeled as `pair4` in mod_audio_source, with plugout-else
`amp_hp_mute(0)` when clear — pinned by `check-audio-source`. ARM
`fc2594df…` (no on-TV evidence).

Update 2026-12-11 (amp loops): amp count global @0x192fa5c is
runtime registration (`DEV_AMP_Init` only starts MCLK + the ID task);
the live descriptor on this set is count **1** (ESMT AD82587_D), so
vendor loops run once. The unconditional mute steps are now wired via
the `audio.amp` service (per-event lookup; hp_mute needs v3):
plugout so3/4 `set_mute(1)` after post-params, plugout-else
`set_mute(0)`, plugin so4 `set_mute(1)`, plugin so0/3 tail
`hp_mute(1)` — pinned by `check-audio-source`. Flag-gated HP steps
(flag bytes @0x7de098/9c semantics unrecovered) remain deferred.
ARM `b6b5a0c9…` (no on-TV evidence).

Update 2026-12-11 (post-params plugout): case 15 tweaks decoded from
instructions (constant stores at block offsets +0x44..+0x169c; +0x48
from an unrecovered profile word, stored 0 here) and wired on the
captured pp block when `pp_loaded`, in vendor order after balance.
`check-audio-source` pins the AQuality resend (struct consistency;
the host fake cannot dereference the 32-bit block pointer). Plugin
index 16 is profile-dependent (DAP/DTSVX/surround helpers) and the
amp-mute loops remain deferred. ARM `0ddedf0c…` (no on-TV evidence).
