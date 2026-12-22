# PICTURE-UI-2026-12-17 — Settings → Picture page + PQ application

Status: current
Last verified: 2026-12-18
Evidence class: firmware (aurora.elf / libNDAL3 / libNDAL_EX Ghidra) + on-TV

## What shipped

Omarchy Settings gained a **Picture** page (row 13): Picture mode
(Dynamic/Natural/Cinema/Game/Sport), Zoom, Energy saving, Backlight %,
Brightness, Contrast, Colour, Sharpness, Hue. Mode/zoom/energy persist
through the existing `picture.settings` service; levels persist through
the new **`picture.levels`** service (mod_settings, same blob); PQ
application goes through the new **`plat.pq`** service (mod_plat).

## Recovered contracts

- Blob fields (DB `Settings.m_picture_setting_configuration`, verified
  against shipped TV DB bytes): per-source 0x240 block; per-(mode,
  device3d) sub-block at `src*0x240 + mode*0x70 + 3d*0x38` with
  contrast +0x10, brightness +0x14, backlight +0x18, sharpness +0x1c,
  colour +0x20, hue +0x24, energy +0x44 (absolute). Anchored via
  UserPreferences getters/setters (aurora @0xf7e4d4..0xf7f801) and the
  energy setter (@0xf7e9e4, UP+0x4434 == DB+0x44, delta 0x43F0).
  HDR variants use separate blob bases (UP +0x9dc/+0xa14/+0xa1c...
  type-dependent); not yet modeled — UI writes SDR fields only.
- Application: `ICE_PictureControlSet*` (aurora @0x7754b9..) →
  `PLAT_PQ_SHELL_Set*` (@0x909598..) → `Hal_PQ_SetPictureQuality`
  (libNDAL3 @0x4e7c048c, ioctl 0xba87 on gs32Ndp_PQ_fd). Caller struct
  `{u32 pad[2]; u32 *payload}`; payload words: contrast type0 w9-11
  (R,G,B), brightness type1 w12=eSrc, w13=(G<<16)|R, w14=B,
  sharpness type6 w15 u16, hue type0xb byte64. Colour goes through
  `Hal_PQ_SetSaturation` (+Sub) directly. Picture mode through
  `Hal_PQ_SetPictureMode` (ioctl cmd 0xbf) with SPORT(4)→0 mapping
  (ICE_PictureControlSetPictureMode @0x778001).
- PQ fd: opened by `NDAL_VenderVideoExt_init` (libNDAL_EX
  @0x4db58338: `open64("/dev/ndppq", O_RDWR)` → gs32Ndp_PQ_fd).
  Our plat OpenDevice(0,10) path never reaches it (fd=-1 verified);
  mod_plat now opens lazily with identical flags.
- Scaling: stock converts UI values via FUN_00772548 using a
  PQF.bin-parsed per-mode table (BSS at 0x179a548+0x1088c, filled by
  ice_PQ_ParsingDBFile from /conf/PQF.bin). Exact table not yet
  recovered; we use clamped linear maps to the PQ debug register
  ranges (Contrast 0~63, Sharpness 0~31, Colour 0~63, Hue -32~32;
  brightness passed as raw u16 offset). Direction verified on-TV
  (brightness 50→20 visibly darker, 90 no visible lift vs 50 at our
  raw scaling — register domain is wider than UI 0..100).
  **Approximation, documented in plat.pq interface comment.**

## Deferred (stored, not yet applied)

- Zoom application (VIU scaling path not yet recovered).
- Energy-saving application (backlight curve in stock; our
  Backlight slider applies panel PWM directly).
- HDR mode variants (separate HDR blob fields, force-HDR key
  `m_force_hdr`, Dolby/HDR10+ toggles in ICE_PictureControl*).
- Colour-temperature/gains, microdimming, dynamic contrast,
  bluestretch, film mode, skin tone (accessors exist in
  NovoPictureSettings; UI rows not yet added).
- Boot-time application: stock applies EarlyApply at boot; we apply
  on change only (defaults remain firmware PQ until user adjusts).

## Verification

- Host: `check-picture-settings` (level offsets vs shipped DB +
  roundtrip + EINVAL bounds) and `check-ui-skin` pass (test row-count
  saturation adjusted 12→20/13 for the new row).
- On-TV (cold default boot): Picture page renders shipped defaults
  (Dynamic/Full/Off/100%/50/100/70/55/0); brightness slider persists
  across reboot; `plat.pq: type=1 rc=0 fd=25` in log; source-view
  captures at brightness 50 vs 20 show the expected darkening.
  Sound output was briefly flipped by stray test keys and restored
  to SPDIF (optical) unprompted-verified in capture.

## Addendum: HDR EDID advertisement restored (SPI patch)

Owner report: sources no longer see HDR capability (stock
advertised it). Stock flow (HardwareInit → setVSVDB2RegularEDID
@0x778b00): read EDID profiles from SPI (0x20c00 1.4-profile,
0x20d00 2.0-profile), remove DV VSDB for the regular profile,
insert/update HDR (FUN_0076f8ec: tag7 ext6 block) and HDR10+
(FUN_0076fa20: tag7 ext5) blocks, write back via
PLAT_ROFIX_UpdateSPIBlock, then _HW_MCU_SetEdidProtocol(0) +
SyncMcuDB (MCU serves EDID from SPI). `m_force_hdr=1` in shipped DB.

SPI transport recovered: Hal_SPI_Read/Write are raw
lseek/read/write on /dev/ntkspi (works for reads); the working
write path is the DEV ioctls — erase 0x40185320 {addr,len,0,0,0,0},
write 0x4018531f {addr,len,buf,0,0,0} (aurora _dev_spi_erase
@0x85a274 / _dev_spi_write @0x859bcc). Hal_SPI_EraseFlash
(ioctl 0x5320) and raw write() do not program this flash.

Applied empirically (full 64KB partition0 backup taken first to
/buffer/spi-part0-backup.bin and host-side): set ST2084 bit
(payload[7] 0x20→0x22) in the HDMI VSDB of the 0x20d00 profile
and fixed its extension checksum, via ioctl erase+write of the
whole partition. Readback: exactly 32 bytes differ from backup
(HDR byte + ext checksum in each of 16 replicated EDID copies),
partition1 untouched, cold reboot clean, HDMI1 picture normal.
Deck-side HDR check pending owner eyes. Permanent in-tree
implementation (mod_plat bringup patch, gated plat.edid_hdr)
TODO; SPI content persists across reboots meanwhile.

## Addendum: HDR receive path (same day)

With the EDID bit set, Deck HDR output initially showed "No
Signal": RX relocked and our HDR apply ran, but the VIU
descriptor stayed the SDR fetch (refetch was gated on poll-tick
stability that HDR lock flicker never reaches) and the HDR
sequence only ran at input switch. Fixes in mod_source/mod_plat:

- RX-ready *edge* (iface_video_status 0→1 transition) now triggers
  descriptor refetch + CSC + HDR apply from the poll tick, and
  emits a source event so the UI clears its no-signal dialog.
- plat.pq gained set_hdr_mode (SendSetCmd subcmd 0x1f),
  set_ipcsc (subcmd 3), set_hdmi_pc (Hal_PQ_SetHdmiPC),
  get_hdr_status (Hal_PQ_GetHDRStatus(0,&v), ioctl subcmd 0xb3).
- hdmi_hdr_apply() extracted from the switch path and also run
  on relock show transitions, mirroring ice_PQ_RestoreToDefault's
  HDMI branch (extra info → fix → SetHdmiHDRInfo → SetHDRMode(4)
  → SetHdmiPC(1) → SetIPCSC(0)).

Verified on-TV: Deck HDR on → log shows HDR metadata words +
status=1, edge refetch rc=0; SDR and HDR toggles both relock
cleanly. First HDR render was stretched/partial: the fetch
returns kernel 720x480 placeholder active-area even on live
relocks, and the cold overlay (fill-if-zero variant) preserved
it. Final overlay rule: timing/active words forced
unconditionally, depth/format words preserved when fetched
nonzero, defaulted only when zero; totals guard tolerates
lock-flicker (2248..2252) and forces exact 4400x2250 (a 2251
fetch otherwise skips the overlay and zooms). Descriptor after
fix: w07=3840 w08=2160, full-screen capture.

## Addendum 2: HDR PQ pipeline interim (same day, later)

The mode-4 render was **greyscale**, not correct HDR (earlier
"renders" claim corrected): kernel MPFW HDR pipeline
(`SetHDRMode(4)`, SendSetCmd 0x1f) needs stock's full
`ice_PQ_RestoreToDefault` push tail — VD params, OffsetGain,
white/black adjust, colour compensation etc. from the
PQF-parsed BSS table — which we do not replicate yet. Live
discriminators (Deck Home captures, owner eyes): CSC modes
1/3/4/6/15 all grey/red with HDRMode(4); explicit HDRModes
1/2/5/6 red-channel-only; Hal saturation, picture-mode and
SetPictureQuality(0,20) pushes do not fix it; RGBOnlyMode(1)
is a red-only debug latch. Kernel-side, auto mode 4 resolves
via detected type at HDR state+0xd8 (our extra-info lands in
the default-primaries branch, type 0); explicit modes write
DRV_PQ_HDR_SetRWMode indices but the MPFW colour tables stay
unloaded without stock's tail.

Interim shipped: `hdmi_hdr_apply` keeps SetHDRMode(0) (SDR
pipeline — correct colour, washed-out PQ gamma, owner
confirmed expected), always clears RGBOnly, and
`change_input` calls `pq_sdr_reset()` on non-HDMI switches so
global MPFW state cannot bleed into other inputs (owner
observed HDMI2 red tint from leftover state; fixed).

Zoom-after-AV-excursion (same day): BACK/AV -> HDMI1 returned
zoomed/cropped with VidSetting words correct. Discriminators:
kernel mode-detect on Deck relock rebuilds VidSetting
transposed (1080x1920) and latches scaler hardware; word
writes, SETPLANE commits, ConfigMode_HDMI and SetVID (rc=-38,
state-byte gated early return) do not relatch it; syncinfo/
modeparam dumps identical between zoomed and good states.
Fix shipped: `change_input` flags non-HDMI->HDMI excursions;
the poll tick then runs one full re-select sequence
(change_input after manual disconnect) once lock settles,
which reprograms the scaler. Verified on-TV: AV -> HDMI1
full-screen correct with final binary; HDMI2->HDMI1 cycles
unaffected (no excursion flag). Periodic crop re-check
(`cold_crop_fix`, ~2 s while shown) also retained.
Remaining: replicate RestoreToDefault tail from PQF.csv
(`artifacts/dumps/apdat_files/PQF.bin`, 156 cols = 6 picmodes
x 26 timings) incl. SetDisplayInfo (SendSetCmd 34) values,
HDR10+ VSDB block mirroring, DV path.

## Addendum 3: HDR tail stage 1+2 implemented (same day, later)

`plat.pq` gained raw setters (picture-mode raw, offset-gain,
BLE, sharpness raw) and `apply_hdr_tail(timing, picmode)`
parsing /conf/PQF.bin + the PQ_COLOR_HDR section of
/conf/PCF.pcf at runtime (stock parsers FUN_00771b20 /
FUN_00771a60): YCDelay, OffsetGain x6, VideoDecoder x8
(index 4 = PQF saturation item), FactoryNR, MpegNR,
sharpness (PQ_SR_GAIN), AdaptiveLuma/Chroma, BLE(200),
color compensation, CM4 skin data, plus DisplayInfo
(SendSetCmd 34: PCF primaries/Max/Min, eOETFMode=1,
luminance word computed per FUN_00772670 flag-0 path —
gamma PQ_1023 mode0 + .rodata weights table
round(1024*(i/255)^2.2), giving uVar36=214 for
Dynamic/HDMI_UHD) and HDRPara (SendSetCmd 36:
{Bratio, scaled-lum, OetfBlend, LightWgt},
{LightWgt, WhitePoint}, {GamutTarget, Power, ColorWgt,
next-Bratio}). `hdmi_hdr_apply` now runs stock order
(picture-mode map -> HDRInfo -> SetHDRMode(4) ->
SetPictureQuality(0,20) -> tail) when HDR is detected;
any tail failure falls back to SDR mode 0. On-TV: tail
applies fails=0, HDRMode(4) renders **colour** (was
greyscale); capture looks vivid/oversaturated vs SDR —
owner verdict pending. White/black adjust, dynamic
contrast and exact softpix sums remain TODO.

Zoom relatch generalised: overlay active size now follows
live syncinfo (4096x2160 PC on HDMI2 was cropped by the
hardcoded 3840 active; porch words fill-if-zero only);
relatch triggers on non-HDMI excursions, settled size
changes (edge + periodic syncinfo checks), syncinfo
word2/HDR-state flips, and any post-first-lock RX edge
(8 s cooldown). Reload bug fixed: m_start restores the
persisted input (m_current_source slot -> type) so the
poll watch/plane survive module reloads.

Source labels: `signal_info` (source iface v4) reports
syncinfo active size + refresh (word0 high16 = fps*100) +
HDR flag; Inputs tile for the current input and the
switch banner now show e.g. "3840x2160 · 60Hz · HDR10"
(verified on-TV for HDMI1 HDR and HDMI2 SDR). Host:
check-source-fake-ipc + check-ui-skin pass.

## Addendum 4: polish completion (same day, later)

Stage-2 pieces reintroduced one at a time after a
black-screen bisect (cold reboot cleared poisoned kernel
PQ state): PostSharpness/SRTI/TI/ScartUltraBlack (PQF
SHARP byte items), DC curves (PCF PQ_DC HDR10_LOW,
SendSetCmd 0x15) + dynamic contrast (Hal type2
payload[18]=1), WB param — **payload words 20-25**, not
0-5 (zero gains blacked both inputs; recovered from
SetWBParam asm copy offsets), HDRPara packed per
FUN_00772670 ({Bratio, scaled-lum, OetfBlend, LightWgt},
{LightWgt, WhitePoint}, {GamutTarget, Power, ColorWgt,
next-Bratio}), eOETFMode=1, computed luminance word
(uVar36=214 for Dynamic/HDMI_UHD via PCF gamma PQ_1023 +
.rodata weights round(1024*(i/255)^2.2), verified all
256 entries), white/black adjust (softpix-0 sums:
BlackAdjust(1, BLE), WhiteTone2(1, WHITETONE,
WHITETONE_Cr), WhiteAdjust(0,0)). All verified safe
on-TV (picture never blacked after WB fix); exact
colour verdict vs stock pending owner eyes.
Remainder: softpix!=0 sums, FUN_7710b0 gamma-table
swap on colour-temp change, HDR10+/DV paths.

EDID permanent: gated `plat.edid_hdr` in mod_plat
bringup (coldfull + native confs) — reads SPI partition
0 (0x20000/64KiB via oa_spi device backend), sets
ST2084 bit (VSDB OUI+7) in every replicated copy,
fixes CEA checksums, one-time backup, erase+write via
DEV ioctls, readback verified. Boot log on-TV:
"48 VSDB, 47 to patch" then next boot "0 to patch"
(idempotent); Deck HDR still detected after.

MCP state: oa-mcpd tv_status now includes source +
signal (new core `source-signal` verb), network,
memory; new tv_source / tv_network / tv_processes
tools. Verified via tools/list + calls on-TV.

## Addendum 5: live picture setters in HDR (same day, later)

Owner report: quick-pane values changed but nothing visibly
happened on the glass (HDMI1 HDR). Stock comparison run
(failsafe-stock boot, owner on remote, vidcap + PIL mean
luminance over the video area): stock brightness DOES work
live in HDR — 0 → lum 36.9, 50 → 54.6, 100 → 61.4 (−32% /
+12%); per-mode levels confirmed (Natural: Colour 60,
Sharpness 50, Energy Aangepast vs Dynamic 70/55/Uit;
stock menu shows HDR-variant values, e.g. Natural Contrast
100 where our SDR-field read gives 95 — HDR blob fields
still deferred).

Firmware (aurora.elf MD5 64c25234…): ICE_PictureControl-
SetBrightness @0x77560c scales via FUN_00772548 (entry =
parsed-PCF base+0x1088c + idx*0x10, idx by picmode
0/0xc/0x18) → _ice_LinearConvert @0x77247c, calls
PLAT_PQ_SHELL_SetBrightness(eSrc=(srcType==6), phy, phy),
then FUN_00772670 (DisplayInfo/HDRPara) when the stored
scaled value changes. The parsed table is PCF.pcf section
PQ_OSD_MAPPING (items in blocks of 12 per picmode;
brightness phy −634/0/+480 around logic 50, contrast
177/512/512, colour 0/60/100, sharpness 0/595/1000).
_ice_PQ_SetPictureMode @0x77465c is only the Hal mode map
(1→7, 2→2, else 1); ICE_PictureControlSetPictureMode
@0x778000 = store mode + CM mapping + RestoreToDefault +
_ice_PQ_SetPictureMode.

Experiments on-TV (each poisoned state cleared only by
reboot, sticky-dark like the earlier WB incident):
(a) standalone DisplayInfo/HDRPara re-push with
    brightness-scaled u36 — poisoned;
(b) picture-mode tail re-run (Hal direct mode) — poisoned;
(c) UI re-apply of per-mode levels right after Hal mode
    switch (5-field, 3-field, contrast+colour variants) —
    poisoned; Hal-only switching recovers cleanly.
Stock's standalone FUN_00772670/RestoreToDefault evidently
relies on panel-struct gamma state (DAT_0077294c fields:
+2 local_74, +4 gamma-index factor fed by the scaled
brightness store at DAT_00775718+4, +8, +0xc gamma mode)
and a consistent HDRPara scaled-lum byte (ours still 0);
exact replication is TODO (parser layout for TableC at
PCF+0x11054 + panel-struct writers).

Shipped fix: exact OSD_MAPPING scaling in the plat.pq
setters (pq_phy_convert = FUN_00772548 adjustments +
_ice_LinearConvert transcription; picmode tracked from
tail/set_picture_mode; CSV fallback = raw value). The
panel struct was never needed for the Hal payloads —
stock's brightness visibility in HDR comes from the
phy-scaled signed offsets (−634..480), not our raw 0..100.
Verified on-TV (HDMI1 HDR, vidcap luminance): brightness
0 → 39.4, 100 → 80.1 (live, monotonic); contrast 0 dims
to the phy-177 floor (not black); colour 0 clean
greyscale; sharpness phy pushes safe (rc=0, picture
normal after). All values restored to defaults
(50/100/70/55, Dynamic) after tests. Profile switching
stays Hal-only (visible change, clean recovery; tail
per-mode mismatch until next connect is documented).

MCP readiness: oa-mcpd gained tv_ready (core pid/age via
/proc stat monotonic age, supervisor-stable + intro-done
markers from this boot's oa-full.log, ui-state portal
screen, omarchy-state answer, ui module lines, READY
gate) and tv_status gained the same UI section. Verified
via curl tools/call + tools/list; used to gate the
post-reboot test sequence (READY at core age ~24 s,
intro_done at ~28 s).

## Addendum 6: live profile switching fixed (same day)

Correction to addendum 5's experiment (b): the tail re-run
itself is safe live — the poisoned attempts omitted the
SetHDRMode(4) + SetPictureQuality(0,20) re-send that
precedes the tail in the connect sequence (and inside
stock RestoreToDefault). pq_set_picture_mode now
replicates the full order: Hal mapped mode (sport→0,
1→7, 2→2, else 1 per _ice_PQ_SetPictureMode) →
SetHDRMode(4) → quality(0,20) → full tail (incl.
DisplayInfo), gated on the tracked HDR timing. Verified
on-TV: Dynamic→Natural→Dynamic and →Cinema round-trips
render correctly per mode (Natural natural, Cinema
filmic, Dynamic vivid) with clean recovery, no poisoning.
Level re-apply after the switch (brightness/contrast/
colour) is also safe under this order (contrast push
probed live first) and re-enabled in key_quick/
key_picture; sharpness/hue re-apply remains out.
Remaining: standalone FUN_00772670 brightness re-push
(panel-struct gamma replication) still TODO — brightness
works via the phy-scaled Hal offsets instead.

## Addendum 4: non-4K resolution-change zoom (2026-12-18)

HDMI2 resolution-change test (owner host as source): switching
3840x2160 -> 1920x1080 locked cleanly (1920x1080 readbacks) but
picture was corner-zoomed (top-left quadrant enlarged); crop
relatch/reconnect cycles could not repair it. Discriminator:
fetched descriptor totals are live at 1080p (2200x1125) but
active words are the same kernel 720x480 placeholders as at 4K
(logged `fact=720x480` on every fresh RX-edge fetch). The cold
timing overlay forced syncinfo active words only under the
4400x2250 totals guard, so 1080p descriptors were sent with
placeholder active and latched a wrong scaler window. Fix:
`cold_overlay_timing` now reads live RX syncinfo (word 6) first
for all resolutions and forces active words (7/8 + 0x1b/0x1c +
0x53/0x54) unconditionally; the 4400x2250 totals/porch forcing
remains 4K-only, fetched timing block otherwise untouched.
Verified on-TV: 1080p picture correct after fix (overlay applied
at 2200x1125, locked 1920x1080), back-to-3840x2160 correct,
HDMI1 Deck 4K unaffected. SDR<->HDR flip on HDMI1 also
owner-verdict "looks right" same day (no zoom/glitch).

## Addendum 5: SDR common tail / skin tones (2026-12-22)

HDMI2 (PC, 3840x2160@60 SDR) showed a pink/magenta cast and off
skin tones on the panel while capture frames were neutral.
Readbacks via new oa-viu direct calls (fn21 SetCSCmodeHDR,
fn22 GetModeInfo word, fn23/24 VIDSetup cache; oa-viu.ko
4c2fdad5) proved the scaler CSC innocent: enColorSpace=1,
VIDSetup enCSCMode=1, syncinfo word2=1, and a live
SetCSCmodeHDR(0,1) trial left the panel unchanged. Root cause:
the SDR apply path never ran stock RestoreToDefault's common
tail (VD/NR/sharpness, white/black, colour compensation, skin
data, dynamic contrast, WB, DisplayInfo), so the MPFW bank kept
the last HDR session's values. Fix: plat `apply_sdr_tail`
(common tail with SDR dynamic-contrast curves, PQ_DC base 0
cols 0-2 vs HDR base 6 cols 18-20 per
`_ice_PQ_SetDynamicContrast`) run from mod_source's SDR branch
(mod_plat cdcce4a4, mod_source e099723e; manifest clean).
Owner-verified skin tones correct live and after a watchdog
cold reboot (gate oa_bootfail=0; SDR tail applied at boot,
fails=0; picmode readback 0 for the HDMI2 slot).

Sleep/resume (same day): PQ data grabbed from /conf
(PQF.bin 70b0cac3…, PCF.pcf d646cf25…, wb.txt a4510013…;
identical to the firmware-dump copies in
artifacts/dumps/apdat_files). Stock resume PQ order recovered
from ICE_APMRun's tail + RestoreToDefault: SetHDRMode ->
SetPictureQuality(0,20) -> common tail (VD/NR/sharpness,
white/black, colour-comp, skin, DisplayInfo FUN_00772670,
dynamic contrast, WB). Our m_resume already re-runs the full
connect (frontend rehandshake = stock bIsSTRON guard) which
reaches the same applies on RX relock; added the missing
SetPictureQuality(0,20) before the SDR tail (mod_source
66d04722). Verified with a standby + WoL cycle: suspend
[280331], resume re-lock type 18 rc=0 [288596], SDR tail
fails=0 after wake, owner-verified colours correct on the
panel. Incident:
hot-reloading plat reported failed and the following source
reload wedged the core during start (heartbeat lost, supervise
no-fallback exit); manual supervise restart recovered the UI,
a second restart ended in a watchdog reboot to a clean cold
boot. Do not hot-reload plat+source together until that wedge
is understood.

## Addendum 6: acquisition churn + HDR extra-info path (2026-12-22)

Owner had to select a source several times before it grabbed,
and Deck HDR stopped engaging after toggles. Log forensics on
the 361216-incarnation acquisition showed three churn sources,
all fixed in mod_source e65d8c88 (oa-viu fn25 readback used for
the HDR diagnosis):

1. Module-start hotplug pulse raced the persisted-source
   restore: pulse thread started, restore connected ~30 ms
   later, pulse then dropped HPD ~1.6 s after a successful
   connect (RX lost -> no-lock retry -> relock). Stock creates
   the task in dev_src_init long before first select. Now the
   pulse is joined before restore, and skipped on same-boot
   reloads via a /tmp marker (stock pulses once per boot).
2. HPD poll baseline: restore selects before the poll thread's
   first sample (1.5 s), whose 0->1 transition then fired
   HotPlugCtrl on the live input. Primed from current levels
   in m_start (stock's baseline precedes any select).
3. Crop relatch fired on any RX relock (was_locked generic
   edge) and on syncinfo w2 transients through 0 during
   unlock. Narrowed to real format changes (active size, w2
   with w2>0, HDR state); same-format relocks need no
   reconnect (refetch + crop fix already applied).

HDR path bug: hdmi_hdr_apply passed viu-14 (3 for HDMI1) to
GetHDMIExtraInfo mode 4. The kernel entry bool-collapses path
and searches gaKerPortMuxMapping; Disconnect clears the entry
to 0xff, so stock's main-path 0 resolves to the currently
connected port. Live probe (oa-viu fn25): path0 returns the
Deck HDR block on HDMI1, path1/3 return zeros — HDR had never
applied in native cold boot (it worked under stock-populated
mapping). Fixed to path 0 (scaler set_ipcsc still viu-14).
Verified: Deck HDR->SDR->HDR toggle re-engages (HDR rc words,
tail applied, status=1, source-signal hdr 1), and input
switching grabs first-try after the churn fixes.

## Addendum 7: acquisition hold + stock sleep timer (2026-12-22)

Two owner-reported behaviours fixed (mod_source f7a10f17,
mod_ui_omarchy a9f1fe14, deployed; host source/UI tests pass):

- Inputs-list hold: while SCREEN_SOURCES is open and no source
  is being viewed, ui_omarchy holds watcher acquisition via
  new source iface v5 `set_acquire_hold` — RX-edge refetch,
  crop relatch and HDR retries defer (edge stays latched)
  until the user selects or leaves the list; synchronous
  selects still acquire through change_input. Earlier same-day
  fix: source_changed no longer flips source_external on
  same-type events, and the watcher no longer emits
  source/state per HDR-retry tick — BACK out of a source view
  now sticks first press (owner-verified).
- Stock sleep timer implemented (distinct from the idle/no-signal
  ui.autostandby_ms already deployed): firmware recovery —
  DemoApp::setSleepTimerValue @0xcd8e78 (minutes*60-1 seconds,
  per-second onCheckSleepTimerSecondsTimer @0xcf8a14: warning
  dialog at 60 s remaining, keypress 0x21f standby at 0 unless
  VCR active), SubLauncherDialog::updateSleepTimerSelection
  @0xee370c (30-min steps, range 1..120, presets 30/120,
  0x2da key = off), SleepTimerDialog::updateSleepTimerValue
  @0xe18f64 (SLEEP cycle Off->30->...->120->Off). No boot
  restore exists in stock (RAM state; upgrade dialogs clear
  it), so ours is session-only and clears on suspend. UI:
  Settings > Sleep timer row (Left/Right/OK adjust), final-minute
  pill with any-key cancel, expiry -> ui_power_standby (stream
  playback cancels instead — no VCR in native stack).
  Owner-verified: row cycles Off->0:30->1:00->1:30->2:00.
- Resume pulse (mod_source a5c6b197): m_resume now runs the
  all-ports HPD pulse synchronously before relock, mirroring
  stock DEV_SRC_HDMIHotPlugAfterResume @0x8fca20 (idtvResume
  @0x752b88 order: UART resume, tuner trigger, backlight,
  HDMIHotPlugAfterResume, then UI re-select). Stock
  ice_PQ_BackupSettings @0x775360 is RAM-to-RAM snapshot/
  restore of the 0x58-byte PQ settings struct on suspend/
  wake-keypress; ours is equivalent via settings DB + tails
  re-pushed on relock, so no backup implemented. Verification
  of the pulse itself is blocked by the known WoL stall: the
  2026-12-22 ~22:35 cycle rebooted via watchdog during kernel
  resume (prev log ends at entering RAM suspend [933578];
  gate fail cleared to 0 after the resulting cold boot, HDMI2
  reacquired first-try on owner reselect). The ~50% STBC IPC
  post-wake stall remains the open root cause (POWER-STANDBY
  CONTRACT live section).
