# Cold-boot TV-speaker and SPDIF audio, sound-output setting

Status: current
Last verified: 2026-12-17
Supersedes: the cold-silence state recorded in AUDIO-SOURCE-TRANSPORT-2026-11-09
Evidence: firmware (aurora MD5 `64c252340d3af6c5d66072611b7bad7a`, libNDAL3 MD5
`c842bad804302ec822076c3d9d3ce31d`; raw dumps in
`artifacts/analysis/dpsource-2026-12-16/`), on-TV (cold boots on
192.168.178.87, owner ear tests), host tests.

## Result

Cold native boot now produces audio on both routes, selected live from
Settings → Sound output (persisted `m_sound_output_mode`):

- `1` SPDIF: soundbar only (owner-confirmed, twice incl. final boot).
- `0` TV speakers: TV speakers only (owner-confirmed).

TV speakers work at cold boot; the SPDIF optical soundbar works at cold
boot. HDMI ARC (`2`) routes like SPDIF but the ARC port enable is not
modelled (below).

## Firmware chain (recovered)

- `ICE_SoundControlSetSoundOutputMode` @0x78e664 takes the persisted
  Geluid enum directly (applyUserPreferencesSettings @0xf1fd04 passes
  `getSoundOutputMode` straight in): 0=TV, 1=SPDIF, 2=HDMI ARC,
  3=HEADPHONE, 4=LINEOUT. The SPDIF/ARC arm (LAB_0078e702): mute TV
  speaker (type 0), SetBalance(0), EnableEffect(0),
  `_ice_AudioSetDigitalOut`, SPDIF delay reset, unmute speaker 3,
  `ice_SPDIFGPIOEnable(1)`. The TV arm (param 0): SPDIF GPIO off, ARC
  off, speaker 3 muted, TV speaker unmuted.
- `_ice_AudioSetDigitalOut` @0x7e1d64 ends in
  `PLAT_AOUT_SetSpeakerDataType(3, datatype)`.
- `PLAT_AOUT_SetSpeakerDataType` @0x88a620, id=3:
  `Hal_Audio_EasySelect(0x1b, datatype==5 ? 2 : 1, DAT_017694e0)`.
  Table (stride 0x2c): {4 NEO ES DTS} {3 ES DTS} {2 ES DolbyDigital}
  {1 PCM} {5 ES AAC} {7 ES DDPlus} then copy-protection names.
  PCM input selects id 1; stock end state `spdif out format=PCM`
  confirms the PCM arm for HDMI PCM.
- `ice_SPDIFGPIOEnable` @0x78f018 → `DEV_GPIO_SetSPDIFOUT` @0x852ac4:
  description 146 = `SPDIF_OUT` (name table @0x175f350 + 146*24);
  on: `DEV_GPIO_SetAltMode(pin, fun0)`, off: altmode 0 + direction 0.
  On-TV ntgpio description read: word0 pin=146, word1 fun0=1.
  `DEV_GPIO_SetAltMode` @0x851b44: pin<200 →
  `Hal_Gpio_PinctrlWrite(pin, mode)` @NDAL3 0x4e7beb90, which ioctls
  0x670a then 0x6710 on the ntgpio fd; a 0x670a failure (“pin has been
  opened”) is non-fatal and falls through to 0x6710. Helper processes
  must call `Hal_Gpio_Init()` first or the HAL fd is invalid.
- `plat_adec_connect` @0x9233dc (dec 0, type 2):
  EasySelect(0,1,adc tab @0x177280c), EasySelect(2, decoder0 tab
  @0x1772ff4), EasySelect(3, hdmirx tab @0x1772de4),
  EasySelect(0x32,1,dec0 tab), EasySelect(0x32,2,dec0 tab).
  Dec0 tab @0x1772acc (stride 0x2c): {1 dec0 open} {2 dec0 start}
  {5 dec0 pause} {3 dec0 stop}.

## Replacement bugs found and fixed

1. `speaker_volume_apply` guard: our `spk_out==0` early-return blocked
   speaker 0 forever (its connected output unit is 0; unconnected is
   >=3), so the main EasySet 0x42 never applied at cold and ALSA
   `speaker out gain` stayed 0. Vendor FUN_00887154 has no such guard.
2. Truncated dec0 tab: our `g_dec0_open_tab` held only {1 "dec0 open"},
   so EasySelect(0x32,2) could not start dec0 (cold readback
   `audio dec0 control = dec0 open`). Full vendor tab fixes it;
   readback is now `dec0 start` with no direct ALSA write.
3. State-only SpeakerConnect: cold ALSA outputs stayed
   `Main disconnect` (speaker/spdif/hp enables) — the HAL attach
   EasySelect tables were not modelable, so the coldfull profile uses
   verified direct ALSA connect writes (`audio.source.output_connect`,
   after ain_connect so dec0 is opened first).
4. `sound_output_apply` mirrors the vendor SPDIF/TV routing arms:
   TV mute via KItem 0x43, speaker-3 gain EasySet 0x4a
   (`audio.source.spdif_volume`, default 100) + unmute EasySet 0x4b,
   datatype EasySelect 0x1b id 1, SPDIF GPIO via new HAL op.
   `m_sound_output_mode` is read from the settings DB at start
   (conf fallback) and persisted by the new audio-source iface v3
   `set_sound_output`/`get_sound_output`; ui_omarchy Settings gained
   row 12 “Sound output” cycling all five enum values.

## Traps recorded

- `netflix ease` int[4] (driver default 0x3fffffff) must not be zeroed
  via ALSA: audio went fully silent; an ALSA restore write did not
  stick (only the HAL session’s writes are accepted) and a cold reboot
  reset it. Stock runtime value 0 is HAL-session state, not a target.
- Direct ALSA `audio dec0 control=1` returns -1 before dec0 is opened
  and once already started; use the EasySelect open→start sequence.
- Hal_Audio_EasySet from a helper process without the core session
  fails (`Parameter is NULL`); in-core module calls work (speaker and
  SPDIF gains verified in ALSA readbacks).

## Verification

- Host: `check-source-path`, `check-ui-skin`, `check-audio-session`,
  `check-audio-netlink`, `check-audio-client`, `check-boot-gate`,
  `check-deploy-staged-cold` pass.
- ARM `mod_audio_source.so` md5 `866bf451f81ec6b66cf2c2857fe88e68`,
  `mod_ui_omarchy.so` md5 `e6fdb176dda69dbfb2d2cbddd8c3ad99` deployed
  to both bundles with manifest refresh; cold boots gate-cleared
  (`oa_bootfail=0`, `oa_last_ok` present).
- ALSA readbacks at cold: dec0 start, spdif out gain 100, speaker/
  spdif enables Main connect. Owner ear tests: SPDIF → soundbar only;
  TV speakers → TV only.

## Not done / limits

- HDMI ARC port enable (`PLAT_VIN_Set_HDMI_ARC`, port from
  `ice_external_GetHDMIARCPort`) not modelled; mode 2 routes like SPDIF.
- SPDIF datatype always PCM (id 1); Dolby/DTS bitstream datatype 5
  selection from stream type is not implemented.
- VAUD post-params PP block (`load_pp`) still unavailable; not required
  for PCM passthrough (verified audible without it). ANALOG-source
  SPDIF routing is unverified.
