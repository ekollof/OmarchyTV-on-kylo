# Geluid (SoundSettingsDialog) catalogue and tab — 2026-12-11

Status: current
Last verified: 2026-12-11
Evidence class: firmware instructions/decompile (Ghidra read-only +
ELF string pool) + host tests. No TV operation.

## Recovery

`SoundSettingsDialog::initialiseFields` @0xe1a2f0 loops slots 0..13,
building one `SettingItem` per slot when its feature flag (bytes in the
this+0x518 struct registered by the ctor @0xe19994) and predicates hold.
SVG name 0xb3. Full transcription:
`artifacts/analysis/geluid-dialog-2026-12-11/`.

Catalogue (slot: id, type, label, gate, values): id0 Dolby Atmos (type2,
OFF/ON/AUTO); id1 Dolby Audio/MODE type2 (OFF/SMART/MOVIE/MUSIC/
GENRE_CODE_NEWS); id2 DTS Virtual:X type2 (OFF, MUSIC(2), SPORT(1),
CINEMA(3) in vector order); id3 STR_SRS type2; id4 Surround Sound type2
(alternate of id3 by vt+0x114); id5 BT button type4; id6 SOUND_OUTPUT
type2 (DISPLAY/TV, SPDIF, HDMI_ARC?, HEADPHONE_ONLY, LINEOUT); id7/id8
AVL type2 alternates (OFF/NORMAL/NIGHT/AUTO vs OFF/ON, by dolby mode);
id9 SUBWOOFER; id10 DOLBY_DIGITAL_PREFER; id11 AUDIO_DELAY slider type9
(trailing 0xfa=250); id12 DIGITAL_AUDIO_OUTPUT (LPCM/DOLBY_D); id111
ADVANCE_SETTINGS button (unconditional).

## Implementation

- `common/geluid_dialog.{h,c}`: catalogue + feature-gate resolver with
  explicit flag inputs; documented default assumptions (all gates on,
  dolby_mode_nonzero=1 from the ctor default, surround_alt off, BT/ARC
  present, value0=DISPLAY). `check-geluid` pins ids/types/labels/values
  and alternate resolution.
- `mod_ui_vendor`: settings tab state (`ui.settings_tab`,
  `ui.screen=settings_geluid`, portal `open:settings_geluid`);
  Left/Right switch Beeld/Geluid when not lab-editing; Up/Down walks the
  visible Geluid rows (12 under defaults) with clamping; structural
  paint (panel, focus bar/art, shared selection chevrons, AUDIO_DELAY
  slider with the picture slider geometry). Labels/values are not
  painted yet — no stock Geluid capture exists and the text-blob
  machinery is picture-coupled; origins must be recovered from the
  shared row resources with a capture. `ui_settings_rows` pins tab
  switching + 12-row navigation; `ui_settings_text` lab-disabled
  sub-case updated for tab-switch semantics.

ARM `mod_ui_vendor.so` `063740fd…` (no on-TV evidence). Remaining:
Geluid labels/values paint + i18n resolution, current values from
providers (updatePreferences), value editing/sub-dialogs, on-TV
capture comparison, and the remaining vendor tabs (Netwerk,
Installation, System).
