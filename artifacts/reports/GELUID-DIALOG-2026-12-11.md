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
  slider with the picture slider geometry). `ui_settings_rows` pins tab
  switching + 12-row navigation; `ui_settings_text` lab-disabled
  sub-case updated for tab-switch semantics.

Update 2026-12-11 (labels/values paint): 22 Geluid text entries appended
(tab-filtered; storage 39). Origins derive from the shared row
resources, not a capture: labels at the picture row x (49 type-2/4, 79
slider), y=row_y−2; type-2 values centered at x=577 by shipped font7
advance (x = 577 − advance/2; "Uit" advance 48 reproduces the fitted
Beeld x=553 exactly), y=row_y−3; AUDIO_DELAY digits font16 at x=659,
y=row_y−6. Strings are dut langprofile resolutions (probe in
`artifacts/analysis/geluid-dialog-2026-12-11/`); initial values are the
dated settingsDB currents (atmos 0, sound-mode-digital 1, dtsvx 0,
surround 0, sound-output 1, AVL mode 1, subwoofer 1, digital-out 1,
delay 0). Non-default `ui.geluid_flags` masks shift visible rows and
misalign these static blobs (documented limitation). `ui_settings_text`
pins Geluid label/value/digits blits in the synthetic-font trace.

Update 2026-12-11 (live currents + value editing): currents initialize
from dated-DB defaults, overridden by the settings service
(`m_atmos_mode`, `m_sound_mode_digital`, `m_dts_virtual_x_mode`,
`m_surround_mode_on`, `m_sound_output_mode`, `m_dap_avl_mode`,
`m_avl_on`, `m_sound_sub_woofer`, `m_digital_audio_out`; validated
against the catalogue), then value blobs are re-rendered centered by
measured advance. Left/Right on a focused Geluid row cycles type-2
values (wrap, base-dialog semantics from `onRightLeftPress`
@0xe1b5e0; the ids 1/7 confirmation-modal flow is not ported) and
persists best-effort via the settings service; the AUDIO_DELAY slider
adjusts 0..250 (range from the 0xfa ctor arg, assumed). Tab switching
moved to tab-bar focus (sel<0; Up from row 0 reaches it on the Geluid
tab). Select still logs only (BT/Advanced sub-dialogs unported).
`ui_settings_rows` pins the tab-bar flow; `ui_settings_text` pins the
SMART→MOVIE edit re-render and restored lab-disabled inertness.

Update 2026-12-11 (advanced sub-dialog): `AdvancedSoundSettingsDialog::
initialiseFields` @0xe0ea24 recovered (10 slots: EQUALIZER button,
DYNAMIC_BASS, BASS_GAIN type10 −6..6, DTS_DRC alternate, SOUND_MODE
MONO/STEREO/DUAL_I/DUAL_II conditional list, DIGITAL_OUT
PCM/AUTO/PASSTHROUGH, HEADPHONE_LINEOUT/LINEOUT, HEADPHONE slider
0..100, BALANCE type10, RESET button) in `common/advanced_sound` +
resolver; `SCREEN_ADVANCED_SOUND` in ui_vendor (Select on the Geluid
ADVANCE_SETTINGS row opens it, Exit returns): structural paint,
16 tab-2 text entries (dut probe + dated-DB currents), Left/Right
editing with persist (lineout row also calls the audio_source v2
setter). `check-advanced-sound` + settings tests pin catalogue,
navigation and labels. Evidence:
`artifacts/analysis/advanced-sound-2026-12-11/`.

Update 2026-12-11 (System tab): `TabDialog::showSubMenu` @0xd6f140 maps
tab 4 to `SettingsListMenuDialog`; its catalogue (@0xeacde5, 12 type-4
button rows: CONDITIONAL_ACCESS, LANGUAGE, PRIVACY,
PARENTAL_SETTINGS, DATE_TIME_SETTINGS, SOURCES, ACCESSIBILITY,
Netflix, PRIVACY_SETTINGS_SAMBA_ACR, DEVICE_SETTINGS,
VOICE_ASSISTANT, MORE_STR) is implemented in `common/system_menu` +
resolver, with tab 4 in ui_vendor (Right from the Geluid tab bar,
12-row navigation, 12 tab-3 labels; ACCESSIBILITY dut truncated to
the label box). Tabs 2 (IPMultipleDeviceSettingsDialog, wifi-gated)
and 3 (InstallationSettingsListDialog) remain unbuilt and clamp.
`check-system-menu` + settings tests pin catalogue and tab flow.
Evidence: `artifacts/analysis/system-tab-2026-12-11/`.

Update 2026-12-11 (Installation tab): `InstallationSettingsListDialog::
initialiseFields` @0xd2a5cd recovered (15 gated loop slots + appended
FIRST_TIME_INSTALLATION; outer DemoApp predicate gates the loop) in
`common/installation_menu` + resolver; ui_vendor tab 3 (Right
Geluid→Installation→System, Left back; 16-row navigation; 16 tab-4
labels; rows past the panel bottom overflow — scrolling deferred).
`check-installation-menu` + settings tests pin catalogue and flow.
Evidence: `artifacts/analysis/installation-tab-2026-12-11/`.

Update 2026-12-11 (equalizer + reset; tab 2 deferred): the EQUALIZER
row now opens `EqualizerSettingsDialog` (catalogue in
`common/equalizer_dialog`: MODE MUSIC/MOVIE/SPEECH/FLAT_EQ/CLASSIC/
USER + five type-10 band sliders −12..+12; band edits apply only in
USER mode per `updateBand` @0xec346d; preset band values come from
ProfileConfiguration and are modeled 0 pending profile recovery).
RESET runs the modeled subset of `resetSoundSettings` @0xe0e35c
(adv/geluid/eq currents to dated defaults, persisted per column).
Tab 2 (`IPMultipleDeviceSettingsDialog`) catalogue recovered
(8 slots, connectivity-state gates) but **not implemented**: it needs
a WiFi/network provider that does not exist in this tree; semantics
recorded in `artifacts/analysis/network-tab-2026-12-11/`.

Update 2026-12-11 (AI-sound modal): `onRightLeftPress` @0xe1b5e0 gates
ids 1/7 edits behind an `AutoMessagePrompt`
(`AI_ON_SOUND_DISABLE_CONFIRMATION_MSG`) when the dialog AI latch
(this+0x542) is set and the current source is TV: id 1 prompts only
on Left-from-mode-1 / Right-from-mode-4, id 7 (AVL) always prompts;
result 0x28 confirms (latch cleared), anything else aborts the edit.
Implemented in ui_vendor (latch assumed set at start, source==TV
assumed not wired; Select confirms, other keys cancel; prompt painted
as a panel-red box + dut blob — vendor prompt pixels unrecovered).
`ui_settings_text` pins arm → confirm → OFF application.

Update 2026-12-11 (Netwerk tab + provider): the tab-2 catalogue above
is implemented in `common/network_dialog` (state/device-gated
resolver; slot-3 label resolved from instructions as WPS_EASY_SETUP)
behind a new config-driven `mod_network` provider (`OA_SVC_NETWORK`
v1: state/devices/wifi/saved/WPS/wake with vendor-style device
filtering, no HAL). ui_vendor tab 2 joins the chain (0→1→2→3→4):
structural paint (tab-7 labels/values, chevrons), Left/Right edits
through the provider setters. Scan/WPS/speed-test/clear flows are
deferred pending a real WiFi HAL. `check-network-dialog` +
`check-network-provider` pin catalogue and provider; settings tests
pin the tab flow and label paint. Evidence:
`artifacts/analysis/network-tab-2026-12-11/`.

ARM `mod_ui_vendor.so` `f94a0c32…`, `mod_network.so` `bf3f7ee7…`
(no on-TV evidence). Remaining: WiFi HAL (scan/WPS/IP flows),
Bluetooth device select, installation sub-flows, on-TV capture
comparison. All five vendor settings tabs now exist in ui_vendor.

Update 2026-12-11 (EQ presets): preset band values recovered from
hwprofile `AudioSettings/EqualizerSettings/<Mode>` (type-5 inline
ints via `Profile_GetEqualizerBandValue` @0xc64e5c): Music
6,3,−3,4,6; Movie 5,4,4,−4,−4; Speech −5,−5,3,3,5; Flat all 0;
Classic 5,2,−2,3,5. `oa_eq_band_display` now returns real presets
(was modeled 0); knob/digit positions follow. Evidence:
`artifacts/analysis/equalizer-dialog-2026-12-11/`.

Update 2026-12-11 (WiFi HAL contract): the dialog's connectivity
object is `NovoNetworkSettings` (vtable @0x150d1b0: +0x20
getSelectedNetworkDevice → UserPreferences pref, +0x18 device array,
+0xe8 device count, +0x3c isDongleDetected, +0x8c getWPSFunctional,
+0x90 getWiFiDirectFunctional, +0xfc updateIPSettings), delegating to
a WiFiHelper sub-object whose daemon/socket boundary is not yet
recovered (no WiFi symbols in libNDAL3). Dated DB evidence:
`m_selected_network_device=0`, `m_wifi_profile_num=1`,
`m_wake_on_settings=1`. `mod_network` defaults now fall back to those
settings currents when `network.*` config is absent. Evidence:
`artifacts/analysis/network-provider-2026-12-11/`.

ARM `mod_ui_vendor.so` `c6daf7fa…`, `mod_network.so` `e10f1a8b…`
(no on-TV evidence).

Update 2026-12-11 (BWL client): `common/network_bwl.c` implements
Init/Up/Down/IsUp/Scan/GetScannedApNum/GetScanResults/ConnectAp over
libnpc (dlsym-resolved, opaque NPCParam, client
"COM.NVT.PRIVSERVER"/0; cmd ids 0x15/0x16/0x21/0x20/0x1c/0x1d/0x1e/
0x2d recovered per op). `OA_SVC_NETWORK` v2 appends
scan_start/scan_count/scan_results (vendor RSSI-descending sort)/
connect_ap/is_up with lazy Init+Up bring-up. Fake-libnpc byte tests
pin every request/reply layout. Remaining BWL ops (link status,
connected info, credential, auth, WPS, IP setters) unwrapped.

ARM `mod_network.so` `f4a00237…` (no on-TV evidence).

Update 2026-12-11 (remaining BWL ops): GetLinkStatus (0x22),
GetConnectedInfo (0x2b), GetCredential (0x2a, reply lengths from the
Ints), GetSupAuthStatus (0x23), DisconnectAp (0x1f), IsPresent
(0x27), WpsStart (0x2f, writes the Init handle), WpsConnectByPb
(0x25)/ByPin (0x26), SetAp (0x2e) implemented in
`common/network_bwl` behind `OA_SVC_NETWORK` v3, with fake-libnpc
byte-level tests pinning every request/reply layout (WPS arg order
verified from instructions; the PB op's second string arg is unused
by the vendor writes).

ARM `mod_network.so` `fc33725c…` (no on-TV evidence).

Update 2026-12-11 (event registration): the daemon callback channel
is recovered — `PLAT_PRIVCTRL_Init` creates
`NPCServerInterface("COM.NVT.PRIVSERVER.CB", 5)` whose onTransact
dispatches cmds 1–4 (MTK/BCM P2P, WiFi state, WPS) to registered
callbacks and ack-writes the flag. Implemented in
`common/network_bwl` as a vtable-slot-2 shim over libnpc's server
ctor (word-size-relative copy), exposed as `OA_SVC_NETWORK` v4
`register_event`; fake-libnpc tests pin ctor args and dispatch/ack.
ARM `mod_network.so` `a4d03f7e…` (no on-TV evidence).

Update 2026-12-11 (WPS session): recovered the session flow above
the BWL events — `EASIWiFiInterface::startWPS` → `WiFiController::
startWPS` → `ICE_WiFi_BRCM_StartWPS` (type 2 = PIN thread, type 1 =
PBC path) with `PrivctrlBwlWpsStart` writing the Init handle, type
and pin, and `PrivctrlBwlWpsAbort` (cmd 0x24) for stop. Implemented
`oa_network_bwl_wps_abort` and provider session state behind
`OA_SVC_NETWORK` v5 (`wps_stop/wps_state/wps_last_pin`): local-call
driven transitions (PBC/PIN active, pin stored); daemon cmd4 event
codes are forwarded raw to the registered callback (event-code
decode into session transitions not recovered — documented).
`check-network-bwl`/`check-network-provider` pin wire bytes and
session transitions. Evidence:
`artifacts/analysis/wifi-wps-2026-12-11/`.

ARM `mod_network.so` `f0b4aa13…` (no on-TV evidence).

Update 2026-12-11 (WPS connect replies): `PrivctrlBwlWpsConnectByPb`
writes only CString(a) + Int32(outLen) (its second string arg is
never written — objdump-verified) and copies the reply CString into
the caller buffer; ByPin likewise (two CStrings, Int32, Int32).
Corrected behind `OA_SVC_NETWORK` v6, byte-pinned.

ARM `mod_network.so` `9e623050…` (no on-TV evidence).

Update 2026-12-11 (WPS session flow): the vendor session order is
WPS_Init (0x2c) then the connect op from the session task (PIN task
for type 1, PBC task for type 2 — the earlier PBC/PIN mapping was
inverted and is corrected); type 1 generates its PIN locally
(8-digit Dijkstra checksum). `oa_network_bwl_wps_init`/`wps_abort`
(0x24) added; provider `wps_start` follows the vendor order and
records session state (PBC/PIN active + last pin). cmd4 event-code
decode into transitions remains deferred (raw events forward).

ARM `mod_network.so` `1950ac4d…` (no on-TV evidence).

Update 2026-12-11 (BT select screen): `modules/bluetooth` publishes
`OA_SVC_BLUETOOTH` v1 (per-mode enabled prefs, config-driven
paired/discovered name lists, connect/disconnect -ENODEV pending the
EASI BT HAL). `SCREEN_BLUETOOTH_SELECT` in ui_vendor (entered from
the Geluid BT row in audio mode or System DEVICE_SETTINGS in remote
mode): enable row toggles via the provider with centered value
re-render, device rows rendered dynamically at enter, discovery and
options flows deferred. `check-bluetooth-provider` + settings tests
pin provider, entry and label paint.

ARM `mod_ui_vendor.so` `5414f17a…`, `mod_bluetooth.so` `0e0b37be…`
(no on-TV evidence).

Update 2026-12-11 (BT HAL): the EASI BT chain below the controller
resolves to the vendor Broadcom BSA stack (`libbsa.so`), recovered
through the ICE wrappers: ops-enable bring-up (service string +
0x7f byte), `BSA_DiscStart` param (mode word, callback, 20s timeout)
with the discovery callback's record layout and COD/name skip rules,
`BSA_DiscAbort`, `BSA_SecBond` (pair), `BSA_AvOpen` and `BSA_HhOpen`
(param byte layouts incl. HID subtype flags 0/0x12/0x36/1/0x37).
Implemented as `common/bluetooth_hal.c` (dlopen/dlsym client, zeroed
params + vendor Init defaults) behind `OA_SVC_BLUETOOTH` v2
(discovery clears and refills the discovered list from callbacks,
pair bonds by address, connect when a paired address is known;
disconnect still `-ENODEV`). `check-bluetooth-hal` pins layouts and
the filter; `check-bluetooth-provider` pins the v2 flow. Deferred:
BSA close ops, paired-DB persistence, server-side name filter,
daemon acceptance. Evidence:
`artifacts/analysis/bt-hal-2026-12-11/`.

ARM `mod_bluetooth.so` `4a18da45…`, `mod_ui_vendor.so` `eb2bd942…`
(services.h change; no on-TV evidence).

Update 2026-12-11 (installation Select routing):
`InstallationSettingsListDialog::onSelectPress` forwards the item id
via `DemoApp::handleInstallationMenuResult` to
`DialogNavigator::handleInstallationMenuResult` (@0xd124f4), whose
full routing is now recovered: navigate arms (auto-search 0x55,
first-time 0x50, network-search 0x5a, manual-search 0x5f,
signal-info 0x60 with module-state toggles, installation-settings
0x61, fine-tune 0x62, TKGS 0xd2, Fransat 0xd4, PIN change 0xe6) with
per-arm `logSelectedItem` codes 0x18..0x1e; navmsg arms (clear
services 0x4e, network-list 0x24, satellite family 0x3b/0x3c/0x3d/0x3e
and Polsat 0x87 gated by the navigator's 0x4d byte, with a
recording-busy modal prompt for 0xa6); USB export/import (0x8e/0x8f)
behind a device probe. Implemented as the pure resolver
`oa_installation_menu_action()` plus tab-3 Select wiring that logs
the resolved vendor action; the sub-dialogs themselves are deferred
(tuner-dependent, no RF here; navmsg targets not yet recovered, so
no guessed routing). `check-installation-menu` pins every arm;
`ui_settings_rows` pins TKGS-row Select. Evidence:
`artifacts/analysis/installation-subflows-2026-12-11/`.

ARM `mod_ui_vendor.so` `d79fccbf…` (no on-TV evidence).

Update 2026-12-11 (BT close ops): `ICE_BluetoothAVClose` recovered
(AvClose entry byte at +0, status-0x2be busy-retry ×11 @100 ms),
`ICE_BluetoothHIDDisconnect` (HhClose byte + unconditional
SecRemoveDevice) and `ICE_BluetoothDeviceRemove`
(SecRemoveDevice + HhRemoveDev). Implemented as
`oa_bluetooth_hal_av_close/hh_close/remove_device`; provider
disconnect now closes AV/HID when a paired address is known instead
of returning `-ENODEV`. `check-bluetooth-hal` pins layouts and the
retry budget; provider test pins disconnect (HhClose+SecRemove).
Deferred: paired-DB persistence, server name-filter list, daemon
acceptance.

ARM `mod_bluetooth.so` `fd2ce3d3…`, `mod_ui_vendor.so` `419c69f1…`
(comment-only services.h change; no on-TV evidence).

Update 2026-12-11 (paired-DB persistence): the vendor DB is
`/conf/BTPairedDevicesDB.xml` (`writeBluetoothPairedDeviceDBToXml`
@0x9ce27c / `readBluetoothPairedDeviceDBFromXml` @0x9ce8a0) — a
`bt_devices`/`device` list with bd_addr, device_name,
class_of_device, services, flags, link_key (13 slots in the vendor
format), key_type, io_cap, pid/vid/version, features, lmp_version.
The audio/remote split is the controller's COD predicate
(`cod[2]&0xfc` / `cod[1]&0x1f` vs param 0 / 0x8c). Implemented in
`common/bluetooth_db.c` (vendor-format load/save, atomic rename;
fields our HAL cannot know — link key, services — written zero);
the provider loads it at start (winning over config seeds when
nonempty) and saves the merged paired lists on every successful
pair. `check-bluetooth-db` pins round trip + vendor fixture parse +
predicate; provider test pins save-on-pair. Deferred: HHDB.xml,
link-key capture, daemon acceptance. Evidence:
`artifacts/analysis/bt-paired-db-2026-12-11/`.

ARM `mod_bluetooth.so` `525770f1…` (no on-TV evidence).

Update 2026-12-11 (signal information dialog):
`InstallationDialogNavigator::doNavigateSignalInformationMenu`
(@0xd24ccc) opens `SignalInformationSelectionDialog` (glyph 0x32f,
title `SIGNAL_INFORMATION`, MEDION title override) after
recording/profile preconditions. Its TS list rows are built by
`getTransportStreamText` (@0xe17eac) with per-delivery formats
(terrestrial CH/band letter, cable modulation literals, analogue
bands, satellite polarization/MHz) over `frequencyToString`
(@0xe17c38, `XXX.XX MHz` in [40000,900000] kHz else the
`000.00 MHz` template); Select starts the live SignalInfoWindow
timer. Implemented as `common/signal_info.c` (pure builder, all
branches pinned by `check-signal-info`) plus `SCREEN_SIGNAL_INFO`
entered from the Installation SIGNAL_INFORMATION row — rows are
snapshot (onid,tsid) groups with placeholder values until a
TS-address provider exists; live stats deferred. Evidence:
`artifacts/analysis/installation-signal-2026-12-11/`.

Also fixed: WPS PIN generation could draw a leading zero and flake
`check-network-provider`; added the vendor first-digit rejection.

ARM `mod_ui_vendor.so` `fa2ed14c…`, `mod_network.so` `a969f42e…`
(no on-TV evidence).

Update 2026-12-11 (fine-tune / manual search catalogue):
`doNavigateFineTuneMenu` (@0xd26b54) opens the manual dialog only
for analogue current service (0xff) behind two unidentified vt
state checks, else an AutoMessagePrompt. `ManualInstallationDialog::
initialiseFields` (@0xe02c80) recovered: five selection boxes
(search type with customer/language gates and the DIXONS literal
overrides, satellite band, analogue standard with PHILIPS/MB100
L/LP extras, cable modulation literals, DISABLED/ENABLED toggle),
the initial-selection mapping from the current TS type (including
the type-4 fallthrough quirk), and the fine-tune-only satellite
item. Implemented as `common/manual_search.c` (catalogue + gate +
initial selection, pinned by `check-manual-search`); the screen
itself (frequency textbox/slidebar/live values) is the next slice.
Evidence: `artifacts/analysis/installation-finetune-2026-12-11/`.
ARM unchanged.

Update 2026-12-11 (manual-search screen): `SCREEN_MANUAL_SEARCH`
(14) renders the Box A search-type rows (dut-labelled, all-present
gate defaults) under the settings panel; entered from Installation
MANUAL_SEARCH, or ANALOGUE_FINE_TUNE in fine-tune mode when an
analogue snapshot entry exists (approximation of the vendor vt
gate). Frequency textbox, slidebar and live tuning remain
deferred. `ui_settings_rows` pins entry/exit.

ARM `mod_ui_vendor.so` `9e256a11…` (no on-TV evidence).

Update 2026-12-11 (installation settings):
`InstallationSettingsMenuDialog` (@0xd297e0) is a two-row binary
dialog — STANDBY_SEARCH (OFF/ON, DemoApp-predicate + flag gate) and
DYNAMIC_CHANNEL_UPDATE (DISABLED/ENABLED, flag gate), each persisted
through a DemoApp vt setter with the value cached in item+0x20; the
navigator has no recording/profile preconditions. Implemented as
`common/installation_settings.c` plus `SCREEN_INSTALLATION_SETTINGS`
(tab-11 dut texts, Left/Right toggle with centered re-render and
settings-service persistence under our keys; vendor vt DB names
unrecovered). `check-installation-settings` pins the catalogue;
`ui_settings_rows` pins entry/toggle/exit. Evidence:
`artifacts/analysis/installation-settings-2026-12-11/`.

ARM `mod_ui_vendor.so` `99cb526c…` (no on-TV evidence).

Update 2026-12-11 (auto search): `AutoInstallationMenuDialog`
recovered — VCR-timer-gated navigator (menu id 0x1c, DVDIR
disable/revert), four type-4 items (terrestrial/digital 0x56,
cable 0x59, analogue 0x57, satellite 0x5d) with feature-flag gates,
DIXONS literal overrides, country/UPC-dependent ordering, and the
navigator's id→SearchType dispatch (0/1/3-or-6/7 via
`doNavigateAutoSearchDialog(type,1)`). Implemented as
`common/auto_search.c` + `SCREEN_AUTO_SEARCH` (Select logs the
SearchType; tuning deferred). `check-auto-search` pins
catalogue/dispatch; `ui_settings_rows` pins entry/exit. Evidence:
`artifacts/analysis/installation-autosearch-2026-12-11/`.

ARM `mod_ui_vendor.so` `6aa36b49…` (no on-TV evidence).

Update 2026-12-11 (network search): `NetworkInstallationMenuDialog`
recovered — VCR-timer-gated navigator (menu 0x23) dispatching
0x56→SearchType 5, 0x59→6, 0x5e→satellite manual search behind a
configured-check (else warning + parent replay); three type-4 rows
(terrestrial/cable with DIXONS literals, satellite raw-string row
gated on both satellite-info queries). Implemented as
`common/network_search.c` + `SCREEN_NETWORK_SEARCH` (satellite
Select enters manual search). `check-network-search` pins
catalogue/gate/dispatch; `ui_settings_rows` pins entry/exit.
Evidence: `artifacts/analysis/installation-netsearch-2026-12-11/`.

ARM `mod_ui_vendor.so` `6bc04780…` (no on-TV evidence).

Update 2026-12-11 (first-time installation):
`doNavigateFirstTimeInstallationDialog` (@0xd23d4c) recovered —
parental PIN gate (PasswordDialog results 1 proceed / 3 silent
abort / other parent-menu abort), three confirm-prompt text
variants (no-tuner / standard / DVR by DemoApp predicate +
navigator flag), and result handling (0x28 reinitialises the
system destructively; 0x32/others only reset module state).
Implemented as `common/first_install.c` plus
`SCREEN_FIRST_INSTALL` (STANDARD dut texts; PIN modelled pass;
OK logs a warning and never reinitialises). `check-first-install`
pins the resolver; `ui_settings_rows` pins entry/exit. Evidence:
`artifacts/analysis/installation-fti-2026-12-11/`.

ARM `mod_ui_vendor.so` `d3ec73d8…` (no on-TV evidence).

Update 2026-12-11 (TKGS settings): `TkgsSettingsMenuDialog`
recovered — VCR/recording-gated navigator (menu 0x35), five rows
(start-update button, operating-mode choice AUTOMOTIC/CUSTOMIZABLE/
OFF, update-frequency button, preferred-list button gated on a
downloaded list, reset-list-version button), and Select dispatch
(navmsgs 0x2f/0x30/0x31, version reset to "0"; all suppressed
while a TKGS scan runs). Implemented as
`common/tkgs_settings.c` + `SCREEN_TKGS` (mode cycle + persist;
list/version values config-driven). `check-tkgs-settings` pins
catalogue/dispatch; `ui_settings_rows` pins entry/mode-edit/exit.
Evidence: `artifacts/analysis/installation-tkgs-2026-12-11/`.

ARM `mod_ui_vendor.so` `e7bface7…` (no on-TV evidence).

Update 2026-12-11 (Fransat menu): `FransatMenuDialog` recovered —
five ungated type-4 rows (PARENTAL_CONTROL, SYSTEM_INFORMATION,
RECEPTION_INFORMATION, CAS_MODULE, UPGRADE) behind a
recording-gated navigator (menu 0x2f) dispatching to parental
control / system information / channel list / conditional access /
upgrade-options targets. Implemented as `common/fransat.c` +
`SCREEN_FRANSAT` (tab-16 dut labels; Select logs the target).
`check-fransat` pins catalogue/dispatch; `ui_settings_rows` pins
entry/exit. Evidence:
`artifacts/analysis/installation-fransat-2026-12-11/`.

ARM `mod_ui_vendor.so` `2d5d5a23…` (no on-TV evidence).

Update 2026-12-11 (PIN change): `doCGVPasswordChange` (@0xd23c5c)
recovered — silent no-op when no parental PIN is set, otherwise a
PasswordDialog gate (1 proceed / 0x32 silent / other parent-menu)
into `PasswordChangeDialog` (NEW_PIN/CONFIRM_PIN text entries);
digit semantics from `comparePasswords`/`checkPassword`
(per-char atoi, 4-digit compare over the new PIN's length).
Implemented as `common/pin_change.c` + `SCREEN_PIN_CHANGE`
(masked digit entry via goto-digit-base ids, config pin.set gate,
old-PIN check modelled pass, match persists `m_parental_pin`).
`check-pin-change` pins parse/match/flow; `ui_settings_rows` pins
entry/exit. Evidence:
`artifacts/analysis/installation-pinchange-2026-12-11/`.

ARM `mod_ui_vendor.so` `936d6bce…` (no on-TV evidence).

Update 2026-12-11 (satellite settings): the satellite chain
recovered — Installation 0xa6 → navmsg 0x3d →
`SatelliteSettingsDialog` (four type-4 rows: SATELLITE_LIST,
ANTENNA_INSTALLATION, SATCODX gated by dialog flag +0x11b,
SATELLITE_TUNER_CONFIGURATION gated by multi-tuner support)
dispatching to navmsgs 0x3b/0x3c/0x3e/0x3f (0xa8 splitting on the
ready check into navmsg vs inline antenna-type flow).
Implemented as `common/satellite_settings.c` + `SCREEN_SATELLITE`
(Select logs dispatch; targets deferred). `check-satellite-settings`
pins catalogue/gates/dispatch; `ui_settings_rows` pins entry/exit.
Evidence: `artifacts/analysis/installation-satellite-2026-12-11/`.

ARM `mod_ui_vendor.so` `0c461461…` (no on-TV evidence).

Update 2026-12-11 (satellite list): navmsg 0x3b target recovered —
`DialogNavigator::handleNavigationMessage` case 0x3b →
`doNavigateSatelliteListDialog`; `SatelliteListDialog` is a
fullscreen Name/Position/Reference-TP list fed by the tuner
configuration, with `orbitalPositionToString` (angle + WEST/EAST)
and `transponderInfoToString` (`freq/pol/symrate`, H/V vs R/L by
satellite-info flag, TRANSPONDER_NOT_DEFINED when absent).
Implemented as `common/satellite_list.c` (config parser +
formatters) + `SCREEN_SATELLITE_LIST` entered from the satellite
settings SATELLITE_LIST row (entries config-driven until a
tuner-config provider exists). `check-satellite-list` pins
parse/formatters; `ui_settings_rows` pins the 22→23→22 chain.
Evidence: `artifacts/analysis/installation-satlist-2026-12-11/`.

ARM `mod_ui_vendor.so` `55ec0a79…` (no on-TV evidence).

Update 2026-12-11 (antenna installation): navmsg 0x3c chain
recovered — `doNavigateAntennaInstallationDialog` dispatches on
the antenna-type word (0 Direct / 1 Unicable / 2 DiSEqC-switch /
else SatelliteAutoSearch with profile exit/select), and
`InstallationAntennaTypeDialog` carries ANTENNA_TYPE
(DIRECT/UNICABLE-gated/DISEQC_SWITCH, non-renumbered value ids)
and VERSION (1.0/1.1, vt-gated) choice rows. Implemented as
`common/antenna_type.c` + `SCREEN_ANTENNA` (cycle + persist;
Select logs the dispatch dialog). `check-antenna-type` pins
catalogue/gates/dispatch; `ui_settings_rows` pins entry/exit.
Evidence: `artifacts/analysis/installation-antenna-2026-12-11/`.

ARM `mod_ui_vendor.so` `95a942dc…` (no on-TV evidence).

Update 2026-12-11 (dual satellite cable): navmsg 0x3e chain
recovered — multi-tuner-gated navigator whose pre-check
(ready && type==1 && !dual-selected) decides the changed-path to
navmsg 0x3c; `InstallationDualSatelliteCableSelectionDialog`
(SINGLE/DUAL selection box seeded from the pref, info text
ONE_RECORDING_AT_A_TIME / TWO_RECORDINGS_ALLOWED following the
selection, Select enables/disables tuner network type 0x22 and
persists + NVRAM). Implemented as `common/sat_cable.c` +
`SCREEN_SATCABLE` (toggle + persist; network-type deferred;
info entry is a `-` placeholder because the text loader aborts
on any glyph failure and synthetic fonts lack É — real text
renders at enter). `check-sat-cable` pins resolvers;
`ui_settings_rows` pins entry/exit. Evidence:
`artifacts/analysis/installation-satcable-2026-12-11/`.

ARM `mod_ui_vendor.so` `1e71d97e…` (no on-TV evidence).

Update 2026-12-11 (SATCODX): navmsg 0x3f chain recovered —
ready-gated navigator (prompt path when the vt+0x50 check
fails) into `SatcoDxDialog` whose two ungated rows
(UPLOAD_SATCODX / DOWNLOAD_SATCODX) end the dialog with their
index: 0 → `uploadSatcoDXData(false)`, 1 → `displaySatcodxList`,
0x29a back to satellite settings (menu 0x39). Implemented as
`common/satcodx.c` + `SCREEN_SATCODX` (ready gate via
`satellite.ready`; helper deferred, logged). `check-satcodx`
pins catalogue/dispatch; `ui_settings_rows` pins the
22→26→22 chain. Evidence:
`artifacts/analysis/installation-satcodx-2026-12-11/`.

ARM `mod_ui_vendor.so` `3711c7e9…` (no on-TV evidence).

Update 2026-12-11 (Polsat transponders): navmsg 0x87 chain
recovered — `doNavigatePolsatHomeTransponders` runs
`TransponderListEditDialog(-1, edit=true)` ungated; in edit mode
its rows come from `getPolsatHomeTransponders` over the shared
fullscreen list (Frequency/Polarisation/SymbolRate columns,
`TRANSPONDER_LIST_TITLE`). Implemented as
`common/transponder_list.c` (config parser + row text) +
`SCREEN_TRANSPONDER_LIST` entered from the Installation POLSAT
row (entries config-driven; add/edit/delete deferred).
`check-transponder-list` pins parse/formatting;
`ui_settings_rows` pins entry/exit. Evidence:
`artifacts/analysis/installation-polsat-2026-12-11/`.

ARM `mod_ui_vendor.so` `9b529a84…` (no on-TV evidence).

Update 2026-12-11 (clear service list): navmsg 0x4e chain
recovered — recording-bailed two-prompt flow
(`CLEAR_SERVICES_PROMPT` → clear sequence incl.
`setStartInClearServiceMode` → `SERVICE_LIST_CLEARED_PROMPT`),
no dialog class. Implemented as `common/clear_services.c` +
`SCREEN_CLEAR_SERVICES` (dut prompt texts; destructive steps
logged, not executed). `check-clear-services` pins gate/dispatch;
`ui_settings_rows` pins entry/exit. Evidence:
`artifacts/analysis/installation-clearlist-2026-12-11/`.

ARM `mod_ui_vendor.so` `e75bf33e…` (no on-TV evidence).

Update 2026-12-11 (channel-list USB): `doChannelListUsbOperations`
(@0xcfd678) recovered — export gate (DVR status/removable count →
`LOADING_MEDIA_BROWSER_NO_DRIVE`, empty list →
`NO_CHAN_AVAILABLE`), DVR_PLEASE_WAIT during the XML write to
`<mount>/channelTable.xml` (PHILIPS: numbered
`channelTable-%05d.xml` by scanning existing files with the
strtok/atoi parse, +`sync` on nonzero result, then
`EXPORT_SUCCESS`); import gated on the vt+0x48 branch with the
FTI reset prompt + `systemReset` on success. Implemented as
`common/usb_channel_list.c` + `SCREEN_USB_OP` (file writes and
reset logged, never executed). `check-usb-channel-list` pins
gate/indexing/dispatch; `ui_settings_rows` pins entry/exit.
Evidence: `artifacts/analysis/installation-usbchannellist-2026-12-11/`.

ARM `mod_ui_vendor.so` `ea9794a0…` (no on-TV evidence).

Update 2026-12-11 (antenna settings dialogs): Direct/Unicable/
DiseqcSwitch internals recovered — Direct is one SATELLITE_SEARCH
choice row (all-satellites branch by tuner-index mask 0x2b022),
DiseqcSwitch is per-port rows labeled `DISEQC_SWITCH<n>)` with
all-names+NONE values under its tuner mask, Unicable has ≥7
mask-gated slots (labels extracted; value construction deferred).
Implemented as `common/antenna_dialogs.c` + `SCREEN_ANT_DIALOG`
(mode rows by antenna type). `check-antenna-dialogs` pins
mask/labels; `ui_settings_rows` pins entry/exit. Evidence:
`artifacts/analysis/installation-antenna-dialogs-2026-12-11/`.

ARM `mod_ui_vendor.so` `5ce548ee…` (no on-TV evidence).

Update 2026-12-11 (antenna-dialog internals, subagent-integrated):
Direct (seeded current satellite, optional info text,
SignalInfoWindow, 1000 ms tune/signal timers, index-only tune,
in-memory edit + deferred LNB-configure save) and DiSEqC (per-port
stored vector with count sentinel, mask/default value branches,
per-port switch-type mapping on save) pinned in
`common/antenna_dialogs` (save-branch mask 0x66002, DiSEqC
offer-all mask, timer constants); Unicable's full 7-slot model
(masks 0x22b022/0x2b022/0x95409, S={1,13,15,17}, dual gate for
slots 5/6, per-slot persistence fields) likewise integrated and
screen-ordered vendor-faithfully. Evidence:
`artifacts/analysis/installation-direct-diseqc/`,
`artifacts/analysis/installation-unicable-full/`.

ARM `mod_ui_vendor.so` `b918fa40…` (no on-TV evidence).

Update 2026-12-11 (satellite auto-search, subagent-integrated):
`SatelliteAutoSearchDialog` has no SettingItems — it is a
fullscreen scan-progress dialog (welcomeText/foundList/progressBar/
percentage/statistics inherited from AutoSearchDialog; 50 ms init
timer recording poll; plain `startChannelScan(...,0x22,...)` vs
operator-controller dispatch by bool2; scan messages 0x1011/0x1012
with the asm-verified foundListInfo separator bug; results
5/59/1/0/−1). Implemented as `common/satellite_autosearch.c`
(welcome/percentage/scanning/found-entry builders, pol-key table)
with progress rows in the antenna-dialog screen's auto-search
mode. `check-satellite-autosearch` pins the builders. Evidence:
`artifacts/analysis/installation-satautosearch/`.

ARM `mod_ui_vendor.so` `ba7e6615…` (no on-TV evidence).

Update 2026-12-11 (transponder edit): `TransponderEditDialog`
recovered — freq (max-5 numeric) / polarisation (H-V vs R-L label
sets by satellite-info flag) / symrate fields, add-mode zero
defaults, and save dispatch (edit-unchanged end 0, saved end 1,
Polsat add-failed end 2) behind the warning validation gate.
Implemented as `common/transponder_edit.c` + `SCREEN_TP_EDIT`
(list Select edits, Left adds; list persists via settings ints).
`check-transponder-edit` pins the model; `ui_settings_rows` pins
the 27→31→27 chain. Evidence:
`artifacts/analysis/installation-tpedit-2026-12-11/`.

ARM `mod_ui_vendor.so` `cd6a3678…` (no on-TV evidence).

Update 2026-12-11 (transponder delete): delete flow recovered —
edit-mode last-entry refusal (`CAN_NOT_DELETE_LAST_TRANSPONDER`),
confirm prompt (`TRANSPONDER_CONFIRM_DELETE`, result 0x28),
Polsat index removal vs helper remove with a second
reference-transponder confirm in non-edit mode. Implemented as
`oa_tp_delete_action` plus list-screen Right-key arm-then-remove
with settings persistence (exact vendor delete ICE key not
isolated; Right documented as approximation).
`check-transponder-edit` pins the dispatch; `ui_settings_rows`
pins the delete key path. Evidence:
`artifacts/analysis/installation-tpdelete-2026-12-11/`.

ARM `mod_ui_vendor.so` `3ba658b5…` (no on-TV evidence).

Update 2026-12-11 (TS-address provider): the
`TransportStreamAddress` fill chain recovered —
`getCurrentTransportStreamAddress` → EASI
`getRFChannelDetails` → per-delivery converters (terrestrial
freq/name/band words, cable modulation table
{4,1,2,3,5..12}, satellite freq/1000 + pol^1 + LNB word, analogue
verbose-name/w9/w10/TV-system words). Implemented as
`common/ts_address.c` (converters; UK index-map, fullband band
mapping, LNB fetch and verbose analogue names deferred) plus a
config parser; the signal-info screen now prefers
`transport_streams` entries over snapshot grouping.
`check-ts-address` pins all converters/table/parse. Evidence:
`artifacts/analysis/ts-address-provider-2026-12-11/`.

ARM `mod_ui_vendor.so` `7561d1c4…` (no on-TV evidence).

Update 2026-12-11 (TS name mapping): `mapIndexToChannelName`
(packed RF word2 designation bytes formatted `%c`/`%c%c`/`%c%c%c`
by leading-zero bytes) and `mapIndexToChannelAndBand` (D/S/K/Z
band letters → enum 0/1/2/3, 1- and 2-digit channel extraction,
untouched outputs on no-match) recovered and wired into
`common/ts_address.c` as `oa_ts_from_rf_details_ex` (UK range
path + fullband path; base converter unchanged).
`check-ts-address` pins formatting/branches/converter paths.
Evidence: `artifacts/analysis/ts-name-mapping-2026-12-11/`.

ARM `mod_ui_vendor.so` `45c6ea1f…` (no on-TV evidence).

Update 2026-12-11 (LNB fetch): the satellite converter's LNB
fetch recovered — `NovoLNBInfo(bandType=1)` stack object filled
by helper vt+0xa4(satId), with TS word7 = LNB word +0x3c;
`applyDefaultSettings` defaults pinned per band type
(1: 10600/9750/9550, 0: 5150, 2: 21200; +0x3c/+0x24 = −1).
Implemented as `common/lnb_info.c`; the TS converter now
defaults word7 to −1 (fetch itself deferred).
`check-lnb-info` pins defaults/accessor. Evidence:
`artifacts/analysis/lnb-fetch-2026-12-11/`.

ARM `mod_ui_vendor.so` `1221a637…` (no on-TV evidence).

Update 2026-12-11 (LNB helper fetch): fetch chain recovered —
`NovoSatelliteHelper::getLNBWithId` (vt+0xa4) → ApplicationLNB-
Configuration linear-search memcpy of 0x60-byte rows loaded from
SQLite via `NvramStorage::readLNBTableFromNVRAM`; the 23-column
MemberAccess map pinned (TS word7 = `m_satellite_id` at +0x3c).
Implemented as the column table in `common/lnb_info.c`
(fetch itself deferred pending a helper/DB provider).
`check-lnb-info` pins the map. Evidence:
`artifacts/analysis/lnb-helper-fetch-2026-12-11/`.

ARM `mod_ui_vendor.so` `160cfe5e…` (no on-TV evidence).

Update 2026-12-11 (LNB SQLite provider): the fetch provider is
recovered and implemented read-only — table binding
`db_tables[25]` (`+100`) = `LNBTable` from the NvramStorage ctor
literal @0xf565bc; `readLNBTableFromNVRAM` @0xf5b1a4 loads rows
through `SequentialQuery::getNextRow` @0xbd2f2c (23 type-4 words
via `sqlite3_column_int` into one band-type-1 template), with
`syncMixTypeTable` schema repair left out of the companion.
Implemented as `common/lnb_db.c` (single named-column SELECT,
dynamic list, missing table/column = error) plus
`oa_lnb_find_index`/`oa_lnb_get_with_id` error-word 0/6 lookup
semantics in `common/lnb_info.c`. `check-lnb-db` pins synthetic
rows/NULL words/lookup/failures and the saved 2-row probe
(size/mtime unchanged); `check-lnb-info` pins lookup edges.
Evidence: `artifacts/analysis/lnb-provider-2026-12-11/`.

ARM `mod_ui_vendor.so` `f501a6f7…`, `lnb_db` test `391f2120…`
(no on-TV evidence; lnb_db not yet linked into a consumer).

Update 2026-12-12 (settings.lnb wiring): supersedes the
not-yet-linked note above. `mod_settings` now publishes
`settings.lnb` v1 (`OA_SVC_SETTINGS_LNB`) with the same
provider/hold lifetime as `settings.hotel`: `read_all` returns a
held `oa_lnb_list` from the read-only adapter (negative errno on
DB failure, no schema sync), and `count`/`get`/`get_with_id`/
`release` operate on that held list (`-EINVAL` on bad args,
vendor error word 0/6 otherwise). Published/unpublished with the
other settings companions in start, ABI3 quiesce and stop.
`check-settings-lnb` pins synthetic reads, missing-table/no-sync
failure, restart republish and consumer-hold pinning. Evidence:
`artifacts/analysis/lnb-provider-2026-12-11/service-wiring.txt`.

ARM `mod_settings.so` `70cb33bb…`, `mod_ui_vendor.so`
`17e528ca…` (services.h include only; no on-TV evidence).

Update 2026-12-12 (satellite TS LNB fetch): the satellite
converter's deferred fetch is implemented —
`getSatelliteConfigurationFromRFChannelDetails` @0xf0d2d0
(asm-verified) fetches the LNB row by signed RF word +0x20 via
helper vt+0xa4 into a band-type-1 stack template and stores
LNB+0x3c (`m_satellite_id`) as TS word7, ignoring fetch errors
(miss keeps -1). Implemented as `oa_ts_from_rf_details_lnb` in
`common/ts_address.c` over a caller-supplied snapshot (a held
`settings.lnb` list in production); the plain converter keeps
the -1 default. `check-ts-address` pins hit/signed-id/miss/
non-satellite cases. Evidence:
`artifacts/analysis/ts-lnb-consumer-2026-12-12/`.

ARM `mod_ui_vendor.so` `ecbe92f7…` (no on-TV evidence; no
production RF-details source feeds the converter yet).

Update 2026-12-12 (LNB table ops): the in-memory
`ApplicationLNBConfiguration` operations are recovered and
implemented on `oa_lnb_list` (new `dirty` field mirroring
object byte +0x14): `maxLNBs` = 20, `getNextAvailableLNBId`
sorts by signed `m_id` then mexes, `addLNB` (asm-verified)
overwrites the copy's id with the mex, caps at 20 (error 3,
return −1) and sets dirty, `modifyLNBWithId` replaces wholesale
only on change, `removeLNBWithId` (bool arg asm-verified
unused) shifts left, `clearLNBTable` empties with dirty set,
`getLNBAtIndex` reports error 7. Implemented as
`oa_lnb_list_next_id/add/modify/remove/clear/get_at_index` in
`common/lnb_db.c`; `check-lnb-db` pins every case. Evidence:
`artifacts/analysis/lnb-table-ops-2026-12-12/`.

ARM `mod_settings.so` `d7dc0c1a…` (linked but not yet exposed
over `settings.lnb` v1, which stays read-only; no on-TV evidence).

Update 2026-12-12 (LNB write path): persistence recovered —
`ApplicationLNBConfiguration::writeLNBTableToNVRAM` @0x1080220
(dirty-gated wrapper) → `NvramStorage::writeLNBTableToNVRAM`
@0xf58d1c: BEGIN, `DELETE FROM LNBTable` when present,
schema sync + per-row literal INSERT (`%d` words) only for
count>0, COMMIT; storage always returns 0 (asm), leaving the
wrapper's dirty-clear branch dead. Implemented as
`oa_lnb_db_write_all` in `common/lnb_db.c` (read-write open
without CREATE, one IMMEDIATE transaction, PRAGMA column sync,
rollback + negative errno on any failure instead of the
vendor's ignored SQL errors). `check-lnb-db` pins roundtrip,
signed storage, empty-write, create/sync and rollback cases.
Evidence: `artifacts/analysis/lnb-write-2026-12-12/`.

ARM `mod_settings.so` `66830d65…` (no on-TV evidence;
`settings.lnb` v1 stays read-only pending a gated write design).

Update 2026-12-12 (settings.lnb v2): the write path is now
exposed gated — `settings.lnb` publishes v2 (v1 prefix retained)
with `write_all`/`flush` returning positive errno: ENODEV when
unpublished, **EROFS while `settings.readonly=1`** (checked
before any DB access), EINVAL on bad args. `flush` returns 1
without touching the DB on a clean list and clears dirty after
a successful write (documented deviation from the dead stock
dirty-clear branch). `check-settings-lnb` pins the gate,
roundtrip, dirty/clean flush and invalid args. Evidence:
`artifacts/analysis/lnb-write-2026-12-12/service-v2.txt`.

ARM `mod_settings.so` `388c2eeb…` (no on-TV evidence; no write
unless `settings.readonly=0`).

Update 2026-12-12 (LNB satellite queries): the remaining pure
helpers are recovered and implemented —
`getLNBsWithSatelliteId` @0x1080468 (row-order pointer collect
on +0x3c, error always 0), `getTunerTypeForLNBWithId`
@0x10801c8 (asm: word +0x50 on hit, error 6 untouched on miss),
and the satellite-index chain @0xfe3e70/@0xfe66d4 (first LNB
for the indexed satellite, −1 fallback fetching an `m_id=-1`
row — vendor quirk preserved). Implemented as
`oa_lnb_count/collect_with_satellite_id`,
`oa_lnb_get_tuner_type` and `oa_lnb_get_with_satellite_index`
in `common/lnb_info.c`. `check-lnb-info` pins all cases.
Evidence: `artifacts/analysis/lnb-queries-2026-12-12/`.

ARM `mod_ui_vendor.so` `54f97ece…`, `mod_settings.so`
`3d08a2bc…` (no on-TV evidence).

Update 2026-12-12 (SatTable provider): the satellite side of
the index chain is recovered — `NovoSatelliteInfo` is 0x6c
bytes (m_id/m_oad/orbital/reference at +0x04..+0x10, 80-byte
name blob at +0x14; defaults −1/−1/0/−1);
`readSatelliteTableFromNVRAM` @0xf5c834 reads `db_tables[26]`
= `SatTable` (sync always, query only if pre-existing);
`getSatelliteAtIndex` @0xfe9240 reports error 7 out of range.
Implemented as `common/satellite_info.c` (model + at-index/id)
and read-only `common/satellite_db.c` (named-column SELECT,
missing table = error, no sync). `check-satellite-info`/
`check-satellite-db` pin synthetic rows and the saved 28-row
probe. Evidence: `artifacts/analysis/satellite-table-2026-12-12/`.

ARM tests `d5fa7954…`/`436e0657…` (common-only; no on-TV evidence).

Update 2026-12-12 (settings.satellite v1): `mod_settings` now
publishes the SatTable adapter as `settings.satellite` v1 with
the same hold/quiesce lifetime as `settings.lnb`:
held-list `read_all`/`count`/`get_at_index` (vendor error 7)/
`id_at`/`release`. `check-settings-satellite` pins synthetic
reads, missing-table no-sync failure and restart lifecycle.
Evidence: `artifacts/analysis/satellite-table-2026-12-12/service-v1.txt`.

ARM `mod_settings.so` `c4cf4cc7…` (no on-TV evidence; write
exposure remains a separate gated slice).

Update 2026-12-12 (SatTable write + settings.satellite v2):
persistence recovered — storage @0xf58df8 mirrors the LNB
write (BEGIN/DELETE/sync/insert/COMMIT, 80-byte name strncpy,
always-0 return), wrapper @0xfe9438 dirty-gated on byte +0x18.
Implemented `oa_satellite_db_write_all` (transactional,
rollback on error) and gated `settings.satellite` v2
`write_all`/`flush` (EROFS while `settings.readonly=1`, clean
flush = 1 without DB access). `check-satellite-db` and
`check-settings-satellite` pin roundtrip/sync/rollback/gate.
Evidence: `artifacts/analysis/satellite-write-2026-12-12/`.

ARM `mod_settings.so` `7c1c28fd…` (no on-TV evidence; no write
unless `settings.readonly=0`).

Update 2026-12-12 (SatelliteConfiguration table ops): the
remaining pure ops are recovered and implemented —
`maxSatellites`=100, sort+mex next-id, `addSatellite` (forces
oad/reference −1, mex id, cap error 2), `modifySatelliteWithId`
(forces id word; stock miss writes OOB — modeled safely as
error 5), `removeSatelliteWithId` (returns removed index;
UserPreferences slot adjustment documented, not modeled),
`clearSatelliteTable` (no dirty), plus with-id (error 5),
length-gated substring existence and exact-name id queries.
Implemented in `common/satellite_info.c`/`common/satellite_db.c`;
`check-satellite-info`/`check-satellite-db` pin them. Evidence:
`artifacts/analysis/satellite-table-ops-2026-12-12/`.

ARM `mod_settings.so` `baeba150…` (no on-TV evidence).

Update 2026-12-12 (TS dispatch consumer): `getChannel-
Configuration` @0xf0e888 recovered — EASI RF fill, then branch
order terrestrial `(type&0x11)` > cable `type==4` > satellite
`(type&0x22)` > analogue `type==8` > default. Implemented as
the production entry `oa_ts_get_channel_configuration` in
`common/ts_address.c` (terrestrial via the ex converter,
satellite via the LNB-aware fetch over a held snapshot).
`check-ts-address` pins overlapping-bit priorities and
routing. Evidence: `artifacts/analysis/ts-dispatch-2026-12-12/`.

ARM `mod_ui_vendor.so` `24566bc0…` (no on-TV evidence; the
EASI RF-details producer remains unimplemented).

Update 2026-12-12 (RF inverse producer): the TS->RF direction
is recovered at the dispatch level —
`EASIControlInterface::getRFChannelDetails` @0x972c84 →
`EASIControlTask::setRFChannelDetailsFromAddress` @0x98aea0 →
`MultiNetworkHelper::constructRFChannelDetails` @0xa76900
(per-network `AnyNetworkHelper` selected by network type;
concrete helpers are not exported from aurora.elf).
Implemented `oa_ts_rf_from_address` in `common/ts_address.c`
as the converter-inverse producer (satellite LNB id via first
`m_satellite_id` match, −1 fallback), documented as such.
`check-ts-address` pins per-delivery RF->TS->RF roundtrips.
Evidence: `artifacts/analysis/rf-producer-2026-12-12/`.

ARM `mod_ui_vendor.so` `9030246d…` (no on-TV evidence).

Update 2026-12-12 (network-type selection): `getNetworkType`
@0x95b9c0 (validated type-word set) and `selectHelper`
@0xa76870 (first intersecting mask; registrations 0x19
terr/analogue, 0x22 satellite, 4 cable in ctor asm) are
recovered and implemented as `oa_ts_network_type` +
`oa_ts_select_helper_kind` in `common/ts_address.c`.
Concrete `AnyNetworkHelper` fills were searched in
aurora.elf/appmgr/vendor libs and are absent from the
extracted corpus (documented boundary; producer stays
converter-inverse). `check-ts-address` pins the set/routing.
Evidence: `artifacts/analysis/network-type-2026-12-12/`.

ARM `mod_ui_vendor.so` `f598daee…` (no on-TV evidence).

Update 2026-12-12 (int-keyed RF producer): the cached-channel
chain is recovered to its external boundary —
`NovoTunerConfiguration::getCachedChannelDetails` @0xf4e874 →
EASI task @0x98ad68 → `MultiNetworkHelper::getRFChannelDetails`
@0xa76a24 (ServiceList handle→TS lookup, terrestrial key
replaced by `channelNumber()` @0x95b720, network defaulting to
0x11 on failure, helper slot +0x14 fill). The ServiceList store
and concrete fills are external to aurora.elf (documented);
implemented the pure piece `oa_ts_channel_number` in
`common/ts_address.c`. `check-ts-address` pins it. Evidence:
`artifacts/analysis/rf-cache-2026-12-12/`.

ARM `mod_ui_vendor.so` `f3594682…` (no on-TV evidence).

Update 2026-12-12 (LNB defaults-for-satellite): the last
satellite-helper LNB path is recovered —
`getLNBInfoWithDefaultSettings` @0xfe4398 (asm) fetches the
satellite's reference transponder, classifies its frequency
word (+8) via `getBand` @0xfe4bec (Ku [10700,12750]→1,
Ka [19700,20200]→2, C [3400,4200]→0, else 3) and applies those
band defaults wholesale (miss → band 3). Implemented as
`oa_lnb_band_for_frequency` +
`oa_lnb_apply_defaults_for_satellite` in `common/lnb_info.c`
over the new `common/transponder_info.c` model
(`getTransponderWithId` error 4). `check-lnb-info`/
`check-transponder-info` pin edges and hit/miss. Evidence:
`artifacts/analysis/lnb-defaults-helper-2026-12-12/`.

ARM `mod_ui_vendor.so` `0b896517…`, `mod_settings.so`
`3599c1c2…` (no on-TV evidence).

Update 2026-12-12 (SatTxTable provider): read/write recovered
— `db_tables[27]` = `SatTxTable`; the read @0xf5b3e0 syncs and
queries unconditionally, converting record fields
(freq/id/pol/sat/sym) into info words (id/sat/freq/pol/sym)
per row; the write @0xf58ef0 mirrors the LNB storage shape
(returns 1 when the DB is present). Implemented as
`common/transponder_db.c` (read-only SELECT; transactional
write with rollback) plus the column table in
`common/transponder_info.c`. `check-transponder-db` pins
roundtrip/sync/rollback and the saved 1364-row probe.
Evidence: `artifacts/analysis/satx-table-2026-12-12/`.

ARM tests `ddb7f4a0…` (common-only; no on-TV evidence).

Update 2026-12-12 (TransponderConfiguration ops): the pure
table ops are recovered — `addTransponder` (cap 5000/error 1,
mex id, dirty), sort+mex next-id, guarded modify (forces id,
error 4 miss), remove (asm: OAD scan is dead code, main-only
erase; stock miss erase is UB, modeled safely as −1),
clear (no dirty), plus `transponderAlreadyExists` word-match.
Implemented in `common/transponder_info.c`/
`common/transponder_db.c` (`oa_transponder_list_*`, dirty
field). `check-transponder-info`/`check-transponder-db` pin
them. Evidence: `artifacts/analysis/transponder-table-ops-2026-12-12/`.

ARM `mod_settings.so` `cc76850a…` (no on-TV evidence).

Update 2026-12-12 (transponder satellite collect):
`getTranspondersWithSatelliteId` @0xfeb03c mirrors the LNB
collect (word +4 match, row order, error always 0);
implemented `oa_transponder_count/collect_with_satellite_id`
in `common/transponder_info.c`. The helper-level
`removeSatelliteWithId` cascade and `lookupLNBForSatellite`
were also examined and bottom out in external
ApplicationServiceList/CA legs — documented boundary, not
modeled. `check-transponder-info` pins counts/caps/order.
Evidence: `artifacts/analysis/transponder-table-ops-2026-12-12/collect.txt`.

ARM `mod_settings.so` `0281893e…`, `mod_ui_vendor.so`
`292c3ff7…` (no on-TV evidence).

Update 2026-12-12 (satellite helper modify): the helper
validation leg @0xfe50cc is recovered — id −1 → error 5,
dangling reference transponder → error 4, otherwise the
config modify runs (success leaves the helper error word
untouched); implemented as `oa_satellite_helper_modify` in
`common/satellite_db.c` over a transponder snapshot, plus
the pure `oa_satellite_find_index`/`get_with_id` pair
(error 5). `check-satellite-db`/`check-satellite-info` pin
all branches. Evidence:
`artifacts/analysis/satellite-helper-ops-2026-12-12/`.

ARM `mod_settings.so` `26c2a341…` (no on-TV evidence).

Update 2026-12-12 (transponder helper wrappers): the helper
validation/cascade legs are recovered — add/modify gate on
satellite existence (error 5), remove refuses a reference
transponder without force (error 8) and clears satellite
reference/OAD fields on forced removal (error 4 on miss).
Implemented `oa_transponder_helper_add/modify/remove` in
`common/satellite_db.c` over held snapshots, plus the pure
`oa_satellite_find_index`/`get_with_id` pair.
`check-satellite-db`/`check-satellite-info` pin all branches.
Evidence: `artifacts/analysis/transponder-helper-2026-12-12/`.

ARM `mod_settings.so` `af02dc28…` (no on-TV evidence).

Update 2026-12-12 (removeSatelliteWithId cascade): the helper
cascade @0xfe6784 is reconstructed at asm level — id −1 →
error 5; installed-in-selected-slot → error 10; force removes
the satellite's transponders; remaining transponders → errors
9/0x11 by services flag; services with no transponders →
error 0x12; success removes the first LNB (when flagged),
the satellite, and adjusts selected slots. Implemented as
`oa_satellite_helper_remove` in `common/satellite_db.c` with
services_installed/selected slots as explicit caller inputs
(the ApplicationServiceList leg stays caller-side).
`check-satellite-db` pins every branch. Evidence:
`artifacts/analysis/remove-satellite-cascade-2026-12-12/`.

ARM `mod_settings.so` `175a3ed1…` (no on-TV evidence).

Update 2026-12-12 (lookupLNBForSatellite core): the loop
@0xfe48d4 is asm-reconstructed — orbital match per satellite
index, candidate via the index chain, transponder temp
(-1, index, freq/1000, pol, sym) offered to vt+0xe4 check /
vt+0x90 action hooks, break on first candidate ≠ −1. The CA
`returnLNBConfigId` leg stays caller-side. Implemented as
`oa_lnb_lookup_for_satellite` in `common/lnb_info.c`;
`check-lnb-info` pins match/no-match/hooks. Evidence:
`artifacts/analysis/lnb-lookup-2026-12-12/`.

ARM `mod_settings.so` `8f4c5082…`, `mod_ui_vendor.so`
`9653200a…` (no on-TV evidence).

Update 2026-12-12 (default satellite preferences):
`applyDefaultSatellitePreferences` @0xfe42a0 recovered —
country 44 selects "Turksat (42.0E)", countries
{9,29,42,11} select "Thor (0.8W)" (slot0 = name index,
rest −1); `finishSatelliteConfigurationSetup` @0xfe460c's
pure fast-turn-on bool extracted (empty list → 0, service
type 2 → 1, else userData+0x48). Implemented
`oa_satellite_index_for_name`,
`oa_satellite_apply_default_preferences` and
`oa_satellite_fast_turn_on` in `common/satellite_info.c`;
`check-satellite-info` pins all branches. Evidence:
`artifacts/analysis/sat-defaults-load-2026-12-12/`.

ARM `mod_settings.so` `c982a815…` (no on-TV evidence).

Update 2026-12-12 (composite satellite writes):
`writeSatelliteConfigurationsToNVRAM` @0xfe409c recovered —
LNB → Satellite → Transponder dirty-gated writes in that
order, first failure stops (our addition), transponder
dirty clears on success while LNB/satellite dirty stays set
(dead clear branches). Implemented as
`oa_satellite_write_configurations` in
`common/satellite_db.c`; `check-satellite-db` pins order,
asymmetry, and rollback isolation. Evidence:
`artifacts/analysis/sat-defaults-load-2026-12-12/composite-write.txt`.

ARM `mod_settings.so` `4e960b11…` (no on-TV evidence).

Update 2026-12-12 (swap reference + valid range):
`swapReferenceTransponderWithSatelliteInfo` @0xfe5d74 (first
freq/pol/sym match sets the satellite reference before the
helper modify) and `isInValidRange` @0xfe4700 (satellite/
transponder miss errors 5/4, band-3 untouched, 0xd/0xe/0xf by
reference band, 0x10 sym-band, 0xc sym) are recovered and
implemented as `oa_satellite_swap_reference` /
`oa_satellite_is_in_valid_range` in `common/satellite_db.c`.
`check-satellite-db` pins both. Evidence:
`artifacts/analysis/swap-ref-2026-12-12/`.

ARM `mod_settings.so` `fecac8e7…` (no on-TV evidence).

Update 2026-12-12 (helper init composition): `init`
@0xfe4c54 (LNB read, orbital clear, thread-or-sync
initLater) and `initLater` @0xfe5384 (sat/tx/oad reads plus
the four gated fastscan blocks — Fransat/Tivibu/Polsat/
Dsmart names resolved from ctor-region string literals) are
recovered; implemented `oa_satellite_fastscan_block` +
`oa_satellite_helper_init` over held lists (profile/EASI/
tuner legs caller-side). `check-satellite-db` pins clearing,
block pairs and reader failure. Evidence:
`artifacts/analysis/helper-init-2026-12-12/`.

ARM `mod_settings.so` `76485c45…` (no on-TV evidence).

Update 2026-12-12 (makeLNBConfiguration): the tuner-side
conversion @0xfea274 is recovered field-for-field —
frequency ×1000 copies, lnb_type pool-literal selection at
+0x2c, tone/voltage overrides, diseqc mode map, motor/USALS
block (angle caller-supplied). Implemented
`oa_lnb_configuration_make` in `common/lnb_db.c` with the
caller preset; `check-lnb-db` pins the map. Evidence:
`artifacts/analysis/tuner-lnb-config-2026-12-12/`.

ARM `mod_settings.so` `3f5eb4d2…` (no on-TV evidence).

Update 2026-12-12 (USALS angle): `UsalsCalculator::
calculate` @0x112ca48 recovered with bit-exact float
constants (R=6378, geo 42164.199…, rad2deg, pool literals)
and the vendor sign/wrap rules; implemented
`oa_usals_calculate` in `common/lnb_info.c` (the caller in
`calculateUsalsAngle` @0xfea07c adds the satellite fetch).
`check-lnb-info` pins −68/+68 symmetry, wrap flip, and
range gates. Evidence:
`artifacts/analysis/usals-angle-2026-12-12/`.

ARM `mod_settings.so` `444e9cdc…`, `mod_ui_vendor.so`
`ac2cef04…` (no on-TV evidence).

Update 2026-12-12 (USALS site storage): the lon/lat inputs of
`calculateUsalsAngle` come from `NovoUSALSInfo` persisted in
the `USALSLongitude`/`USALSLatitude` int tables
(`db_tables[28]/[29]`, single `value` column, exact-one-row
read semantics; absent in the saved DB). Implemented
read-only-safe `oa_usals_db_read` and transactional
`oa_usals_db_write` in `common/usals_db.c`;
`check-usals-db` pins absent/malformed/roundtrip. Evidence:
`artifacts/analysis/usals-site-2026-12-12/`.

ARM test `a50cb021…` (common-only; no on-TV evidence).

Update 2026-12-12 (USALS city table): `createCityLocationTable`
@0x109d8b0 recovered instruction-by-instruction — 29 entries
("Custom" (0,0) first, incl. negative-longitude cities via
`mvn.w`, New York/Santiago longitudes as pool words, Madrid's
positive +37 vendor quirk, "Starsbourg"/"Edinburg" spellings);
size/entry/lookup accessors asm-verified; `customLocation`
@0x109d5ac is an unconditional return-0 stub. Implemented
`common/usals_city` (count/entry/lookup/custom); entry access
returns NULL out of range where stock is unchecked (documented
deviation). `check-usals-city` pins all 29 entries and lookup
hits/misses. Evidence:
`artifacts/analysis/usals-city-2026-12-12/`.

ARM test `8d34981a…` (common-only; no on-TV evidence).

Update 2026-12-12 (lookupLNBForSatellite CA leg): the tail
@0xfe48d4 is asm-recovered — `conditionalAccess` @0x9909ec
returns 1 iff task+0x268 is non-NULL (storing it as the
iface); on nonzero, `returnLNBConfigId(caller_id, candidate)`
@0x9f8810 posts a 12-byte AnyMessage {type, caller@+4,
candidate@+8} via `caReceiveLNBConfigId` @0x9913b0, on hit
and on exhausted-loop miss (−1) alike. Stock is effectively
void (epilogue r0 = 0 or postMessage's canary word); the
candidate is delivered only via the message. Implemented
`oa_lnb_lookup_for_satellite_ca` wrapping the core with
available/return hooks (returns candidate — documented
deviation). `check-lnb-info` pins post/no-post/-1 cases.
Evidence: `artifacts/analysis/ca-leg-2026-12-12/`.

ARM `mod_settings.so` `68ec85ac…` (no on-TV evidence).

Update 2026-12-12 (ApplicationServiceList satellite legs):
`isAnyServiceInstalledFromSatellite` @0xefc804 and
`removeServicesInstalledFromSatellite` @0xefc898 recovered
from asm — forward scan returning the matching query result
verbatim, reverse scan with `removeIndex` on match (void;
cascade ignores r0). `getLNBConfigID` @0x95b900 reads byte
+0x18, which converters fill with pol^1 (LNB word is +0x1c)
— quirk preserved via `oa_ts_get_lnb_config_id`. Implemented
`common/app_service_list` over held handles + query hook,
feeding the cascade's `services_installed` input.
`check-app-service-list` pins passthrough, +0x18
discrimination, and reverse removal order. Evidence:
`artifacts/analysis/service-leg-2026-12-12/`.

ARM test `44abe520…` (common-only; no on-TV evidence).

Update 2026-12-12 (default table provider dispatch): the
`DefaultSatelliteAndTransponderTableProvider` load
@0x109d3f8 is recovered — clear Tx/Sat/OAD in that order,
then `isGCCCountryEnabled` selects the 69-loader GCC list
@0x109d22c over 28 hardcoded loaders. Satellite headers
(name+orbital) extracted for all 71 unique adders: the 28
non-GCC rows validate exactly against saved SatTable;
GCC-only names matched from the RW pointer table by
orbital+band. Anomalies documented (ExpressAT orbital imm
56 vs DB 560; Thor −10; adder name pools all read
0x12f5cda in this ELF — runtime name mechanism unresolved).
Implemented `common/default_tables` dispatch + header
table with caller-side adder hook; per-adder transponder
rows (~2091) remain the documented limit (saved DB carries
the non-GCC set). `check-default-tables` pins dispatch,
order, clears, and headers. Evidence:
`artifacts/analysis/default-tables-2026-12-12/`.

ARM test `3f218d7c…` (common-only; no on-TV evidence).

Update 2026-12-12 (default transponder rows): all 2085
per-adder transponder rows extracted by register-tracked
objdump parsing (ctor kept only when followed by
`addTransponder`, excluding reference-lookup temps).
Validation against saved SatTxTable: non-GCC extraction
reproduces all 1364 DB rows in order across 27/28 adders;
TurkSat diverges on exactly one row (firmware
(11767,1,15000) vs DB (10980,1,12500)) — firmware kept.
Generated `common/default_transponders.c` (regenerable via
the kept extractor/generator scripts) plus
`oa_default_install_adder` in default_tables.c for
end-to-end loads. `check-default-transponders` pins
contents, install counts (28/1364), and a read-only
saved-DB probe allowing only the TurkSat divergence.
Evidence: `artifacts/analysis/default-transponders-2026-12-12/`.

ARM test `218fa882…` (common-only; no on-TV evidence).

Update 2026-12-12 (adder name-pool mechanism resolved):
exhaustive checks show every adder name pool word in this
ELF is 0x12f5cda (empty genre-blob string) with NO
relocations targeting the slots (0 RELATIVE in file),
fresh objdump confirms the cache, `UString::append(PKc)`
is plain strlen+copy, and the load call graph is live.
Identical words cannot differentiate per-adder names
under any load bias, so in this build the pools are
simply broken (all adder satellite names would be empty);
saved DB names did not come from running these adders.
Our DB/RW-table names stand as the intended values.
Evidence appended in
`artifacts/analysis/default-tables-2026-12-12/results.txt`.

Update 2026-12-12 (fastscan default preferences):
`NovoFastScanController::setDefaultFastScanSatellite-
Preferences` @0xfebe00 recovered (decompile + asm + vtable
slots): antenna type 0 → slot0 = Astra 3 index; country 5
with language fre/fra → [Hotbird, Astra 1, Astra 3,
Astra 2]; countries {8, 39, 13} → [Astra 1, Astra 3,
Eutelsat 9B, Hotbird]; else → [Astra 1, Astra 3, Astra 2,
Hotbird]. Implemented `oa_satellite_fastscan_default_
preferences` in `common/satellite_info.c`; `check-
satellite-info` pins all branches. The ServiceFinder
`useDefaultServiceDetails` pair remains unmodeled.
Evidence: `artifacts/analysis/fastscan-finder-2026-12-12/`.

ARM `mod_settings.so` `036cb9f3…` (no on-TV evidence).

Update 2026-12-12 (useDefaultServiceDetails decisions):
`SatelliteFastScanServiceFinder::useDefaultServiceDetails`
@0xaa1fe4 recovered at decision level (decompile + asm):
gate byte +0x19a, per-entry mark-complete (caller-side),
name "New program" or polsat sprintf "%d.%d.%d", flag
algebra (non-fastscan 5/7 +0x10/+0x20; fastscan
0x100|5|+2), polsat skip at id 0xffff with id/locked copy,
`Service::mapType` identity set and `isFastScanNetwork`
ids {2,3,15,19,20,26} (mask 0x18800c + ==26 special), all
asm-verified. Implemented `common/fastscan_defaults`;
Service-object construction/broadcast remain caller-side
(mapping documented). `check-fastscan-defaults` pins
boundaries and branches. Evidence:
`artifacts/analysis/fastscan-defaults-2026-12-12/`.

ARM test `ffa2090f…` (common-only; no on-TV evidence).

Update 2026-12-12 (useDefaultFransatServiceDetails
decisions): @0xaa281c recovered (decompile + asm) —
20-byte FransatECNEntry getters (+0 onid, +4 tsid, +8 sid,
+0xc ecn, +0x10 complete), per-entry gate re-read
(this+0x19a), TS word from TSEntry+0x50 via
setCurrentTransportStreamAddress+getTSEntry or 0,
Service("New program","",sid,-1,ecn,-1,-1,onid,tsid,
ts_word,0x100,0,0,1,networkType,7) with
setFransatService(true). Implemented
`oa_fransat_use_default_details` in
`common/fastscan_defaults` (ts-word hook caller-side;
enabled snapshotted vs stock per-entry re-read,
documented). `check-fastscan-defaults` pins hook/NULL
paths and row fields. Evidence:
`artifacts/analysis/fransat-defaults-2026-12-12/`.

ARM test `92ad5c4b…` (common-only; no on-TV evidence).

Update 2026-12-12 (TSEntry incomplete model):
`SatelliteServiceInfoEntry` layout completed — complete
byte at +0x15, ctor defaults (word10 −1, flag14 1,
word18 −1; byte +0x17 uninitialized in stock),
`getIncompleteServiceEntries` filter (complete==0, in
order) and `markServiceComplete` (first incomplete match,
counter at TSEntry+0x68) asm-recovered. Implemented in
`common/fastscan_defaults` (`..._entry_default/init`,
`oa_fastscan_mark_service_complete`,
`oa_fastscan_get_incomplete`); `check-fastscan-defaults`
pins ctors, first-match marking with duplicate ids, and
filtering. Evidence:
`artifacts/analysis/tsentry-incomplete-2026-12-12/`.

ARM test `e3ec1943…` (common-only; no on-TV evidence).

Update 2026-12-12 (TSEntry update ops): `updateService`,
`updateServiceType`, `findAndUpdateServiceWithPosition`
(type-class cmp chain, byte+0x20 mark),
`updatePolsatService`, `isPolsatServicePreviouslyUpdated`
(scan continues past word10 −1 matches),
`updateServiceHDSimulcastLCN`, and `getService` (crossed
arg2/arg3 vs word+8/word+4) recovered decompile+asm and
implemented in `common/fastscan_defaults`;
`check-fastscan-defaults` pins class boundaries,
first-match mutation, polsat semantics, and arg crossing.
Evidence: `artifacts/analysis/tsentry-update-2026-12-12/`.

ARM test `d973e86d…` (common-only; no on-TV evidence).

Update 2026-12-12 (processNIT decisions + TivibuBAT):
`processNIT` @0xaa2ec0 decision cores recovered — LNB
gate (polsat/fastscan list membership, word-0x19 first
entry, configured-LNB equality), frequency substitution
window [3001,6999] with polarization equality, and
DVBS2 modulation code 0x20/0x22; `getPolsatServiceRequired`
@0xa9f524 match-index selection (crossed onid/tsid args);
`processTivibuBAT` @0xaa10c4 clear-then-copy of 12-byte
LCN records. Implemented in `common/fastscan_defaults`;
descriptor parsing/LCN fallback/broadcast remain
caller-side. `check-fastscan-defaults` pins gate matrix,
window edges, and copy semantics. Evidence:
`artifacts/analysis/fastscan-nit-2026-12-12/`.

ARM test `8e83e9a5…` (common-only; no on-TV evidence).

Update 2026-12-12 (processNIT remaining legs): polsat
channel step (fresh vs previously-updated copy branches,
finder flag +0x1a9), LCN/HD application loops over the
modeled update ops, and TSEntry tail push condition
(service/fresh entries only — previously-updated copies
do not set it) recovered and implemented in
`common/fastscan_defaults`. Descriptor parsing and the
logical/nordig fallback selection remain caller-side.
`check-fastscan-defaults` pins both polsat branches,
apply counts, and the push truth table. Evidence:
`artifacts/analysis/fastscan-nit-legs-2026-12-12/`.

ARM test `548600fa…` (common-only; no on-TV evidence).

Update 2026-12-12 (LCN fallback selection): the non-polsat
descriptor attempt ladder in `processNIT` recovered —
logical#1 → plain; nordig#1 → plain; nordig#2 →
required-loop with 3-char country gate (descriptor side
tolower'd); logical#2 → plain; logical#3 (no-arg variant)
→ fastscan-arg variant; none → no LCN loop. Implemented
`oa_fastscan_nit_select_lcn` +
`oa_fastscan_nordig_country_matches` in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins precedence and gate edges. Evidence:
`artifacts/analysis/fastscan-lcn-select-2026-12-12/`.

ARM test `8e4ccc47…` (common-only; no on-TV evidence).

Update 2026-12-12 (finder state surface):
`checkSiComplete` (gate byte +0x19a from NIT ptr, sticky
+0x199 via checkSdtsComplete sole-SDT-tid-0x42 predicate),
`setCountry` (+0x1a0 store), `setInScanning` (+0x1f0 byte,
+0x34/+0x5c clears), `setSDTVersion` return-1 stub and
`setNitRequiredFlag` empty stub recovered decompile+asm
and implemented as `oa_fastscan_finder_state` +
helpers in `common/fastscan_defaults`;
`check-fastscan-defaults` pins sticky consultation and
predicates. initialise/threadMain/lock message sends
remain caller-side thread legs. Evidence:
`artifacts/analysis/finder-state-2026-12-12/`.

ARM test `68ea6a2e…` (common-only; no on-TV evidence).

Update 2026-12-12 (finder thread lifecycle + addService):
`SatelliteTSEntry::addService` @0xaa0a74 is a plain
push_back append (modeled `oa_fastscan_tsentry_add_service`);
`terminateThread` sends a 4-byte vtable-word message
(0x13efbf0) to queue this+0x1d4, `waitForExit` joins the
FrostThread at this+0x1d0, and `threadMain` is a message
loop with a 20000-unit timeout and Fransat(0xd)/Tivibu
(0x19) bouquet branches — documented caller-side.
`setNITFilter` and `lockInProgress` are empty stubs in
this build (asm). `check-fastscan-defaults` pins append
semantics. Evidence:
`artifacts/analysis/finder-thread-2026-12-12/`.

ARM test `d244461f…` (common-only; no on-TV evidence).

Update 2026-12-12 (threadMain inner dispatch): message
type map (0x12 SDT / 0x11 TS-status / 0x13 BAT / 0x14 NIT
/ 0x2f FST, else ignore), TS-status gate (networkType
&0x22, word≠0x11/0) and status actions, BAT/FST/SDT
gate conditions, NIT acceptance rules (tid 0xbc, word-5
onid 0x46, polsat 0x71/home-freq, Fransat/Tivibu home
branches), and the NIT thread-exit condition recovered
decompile+asm and implemented in
`common/fastscan_defaults`. SDT version sub-branch and
the 20000-unit timeout selector remain documented-open.
`check-fastscan-defaults` pins the dispatch decisions.
Evidence: `artifacts/analysis/finder-thread-dispatch-2026-12-12/`.

ARM test `f50a5a85…` (common-only; no on-TV evidence).

Update 2026-12-12 (threadMain timeout + SDT version):
the 20000-unit timeout selector (NORMAL/LINKAGE/
COMPLETION/RESET label flow with receive-timeout
selection) and the SDT version sub-branch decision
(word/byte198/byte1f0/changed gates + flag-reset
conditions) recovered decompile+asm and implemented
in `common/fastscan_defaults`;
`check-fastscan-defaults` pins the full matrices.
Evidence: `artifacts/analysis/finder-timeout-2026-12-12/`.

ARM test `57f3996f…` (common-only; no on-TV evidence).

Update 2026-12-12 (finder client updates): completion
predicates (`allServicesComplete`, Fransat/Tivibu
counter compares), `markAllFransatServicesComplete`,
`updateClientsFromIncompleteServices` branch decisions
(Fransat/Tivibu/generic with counter+byte214/broadcast
effects), and `updateClientsFromIncompleteLinkageServices`
per-entry rows (setCurrent-skip vs TSEntry-miss word 0,
Service args incl. 5000/0xc/0x22/5 constants) recovered
decompile+asm and implemented in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins predicates and all branch matrices. Evidence:
`artifacts/analysis/finder-clients-2026-12-12/`.

ARM test `a9de9612…` (common-only; no on-TV evidence).

Update 2026-12-12 (finder completion + FST/SDT updates):
completion sub-legs (local_3f8 assignment, once-only
byte20c/markAllFransat/broadcast, timer reset),
`updateClientsFromFST` (version range [1,31], publisher/
store gates, per-entry parse+broadcast semantics), and
`updateClientsFromSDT` branch decisions (Fransat/Tivibu
success legs, generic/polsat parse+counter rules)
recovered decompile+asm and implemented in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins all matrices. Evidence:
`artifacts/analysis/finder-fst-2026-12-12/`.

ARM test `d7a5b586…` (common-only; no on-TV evidence).

Update 2026-12-12 (parse-from-SDT/FST transforms):
`parseServiceDetailsFromSDT` @0xaa375c and
`parseServiceDetailsFromFST` @0xaa1b50 recovered
decompile+asm — getService lookup, mark-complete,
word14==0 accessor-type path (stored via
updateServiceType) vs flag14-byte mapped path, flags
algebra (FST adds 0x8 unless provider is "Free to air"),
empty/full broadcast kinds; `initialise` thread leg
resolved (queue/mutex/thread chain, thread name
literal). Implemented `oa_fastscan_parse_from_sdt/_fst`
in `common/fastscan_defaults`; `check-fastscan-defaults`
pins all paths. Polsat/Fransat/Tivibu parse variants
remain. Evidence:
`artifacts/analysis/finder-parse-2026-12-12/`.

ARM test `e0be81aa…` (common-only; no on-TV evidence).

Update 2026-12-12 (Polsat/Fransat/Tivibu parse variants):
`parsePolsatServiceDetailsFromSDT` (do-while over
getPolsatServiceRequired matches gated by finder byte
+0x1a9, 0xffff row skip, scrambled/EIT flag bits),
Fransat/Tivibu SDT-parse row builders (ECN/LCN word10,
scrambled-flags helper, tail flag-reset rules)
recovered decompile+asm and implemented in
`common/fastscan_defaults`; ECN/LCN lookup and linkage
handling remain caller-side. `check-fastscan-defaults`
pins all three. Evidence:
`artifacts/analysis/finder-parse-variants-2026-12-12/`.

ARM test `8ae3b8b2…` (common-only; no on-TV evidence).

Update 2026-12-12 (Fransat linkage/mark gating):
`markFransatServiceComplete` / `markTivibuServiceComplete`
(first incomplete match + finder counters), TivibuLcnEntry
layout (+0 sid/+4 lcn/+8 complete), the type-5 linkage
append entry (word04=onid/word08=tsid swap, type 1) and
linkage Service row (5000/0xc/0x22/5), plus the
`initialise` queue→mutex→thread short-circuit chain
(queue +0x1d4/256, mutex +0x78, thread +0x1d0/0x1000/2,
name literal resolved) recovered decompile+asm and
implemented in `common/fastscan_defaults`;
`check-fastscan-defaults` pins all of it. Evidence:
`artifacts/analysis/fransat-linkage-2026-12-12/`.

ARM test `6b300c10…` (common-only; no on-TV evidence).

Update 2026-12-12 (finder constructor defaults): the
`SatelliteFastScanServiceFinder` ctor @0xaa144c recovered
— scalar state zeroed except country −1, start numbers
1000, byte+0x1a8/+0x1a9 = 1, words +0x1b4/+0x200 = −1;
hub/keeper/processor wiring documented; bouquet
getters are plain copy-outs. Implemented
`oa_fastscan_finder_state_init` (extended state struct)
in `common/fastscan_defaults`; `check-fastscan-defaults`
pins every default. Evidence:
`artifacts/analysis/finder-ctor-2026-12-12/`.

ARM test `87d9c32e…` (common-only; no on-TV evidence).

Update 2026-12-12 (BAT builders/clears): `buildFransat-
ECNArray` (clear count-only, id/version stores,
0x83-descriptor appends), `buildECNEntryArray`
(complete byte masked on append), and
`buildTivibuLcnEntries` (full clear, per-subtable
logical-then-nordig appends) recovered decompile+asm
and implemented in `common/fastscan_defaults`;
`check-fastscan-defaults` pins clear asymmetries and
append orders. Evidence:
`artifacts/analysis/bat-builders-2026-12-12/`.

ARM test `3e0ce646…` (common-only; no on-TV evidence).

Update 2026-12-12 (ECN accessors + searches): ECN
descriptor byte layout recovered asm-exact (8-byte BE
entries from body+2; onid/tsid/sid u16s; 12-bit ECN),
count formula (len-2)/8, and the collect-all searches
`getFransatService` / `getIncompleteFransatServiceEntries`
/ `getTivibuService` implemented in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins field extraction and search semantics. Evidence:
`artifacts/analysis/ecn-accessors-2026-12-12/`.

ARM test `6d179518…` (common-only; no on-TV evidence).

Update 2026-12-12 (home-frequency predicates): Polsat
list scan and Tivibu hardcoded 4-entry table (11853/
11880/12196/11793 MHz) with <1000 kHz tolerance, plus
`queryBouquetName` copy/untouched semantics recovered
decompile+asm and implemented in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins tolerance edges and copy behavior. Evidence:
`artifacts/analysis/finder-home-2026-12-12/`.

ARM test `edc8f2c3…` (common-only; no on-TV evidence).

Update 2026-12-12 (processFransatNIT): @0xaa2c94
recovered — unconditional LNB-list gate, network-name
override over the empty broken-pool default, TSEntry
build with modulation code 0x20/2 (vs processNIT
0x22), unconditional TSEntry push. Implemented
`oa_fransat_nit_gate` / `_modulation_code` /
`_build_tsentry` in `common/fastscan_defaults`;
`check-fastscan-defaults` pins gate matrix and builder
fields. Evidence:
`artifacts/analysis/process-fransat-nit-2026-12-12/`.

ARM test `13c75b7c…` (common-only; no on-TV evidence).

Update 2026-12-12 (orbital LNB lookup + HEVC predicate):
`getLNBIDWithCorrespondingOrbitalPosition` (west negation,
first pair match, −1 miss) and `isVideoHevcUhd`
(0x1f/0x20 gating, content 9/11 + ext + componentType
decision table) recovered decompile+asm and implemented
in `common/fastscan_defaults`; `check-fastscan-defaults`
pins both decision matrices. Evidence:
`artifacts/analysis/finder-lnbid-2026-12-12/`.

ARM test `0b0f25c3…` (common-only; no on-TV evidence).

Update 2026-12-12 (finder TSEntry lookup): `getTSEntry`
and `setCurrentTransportStreamAddress` recovered
decompile+asm — first-match scan on (onid@+0x4c,
tsid@+0x48), whole-entry copy vs TSA-only copy, miss
leaves outputs untouched. Implemented
`oa_fastscan_get_tsentry` / `oa_fastscan_set_current_tsaddr`
over an identity-subset TSEntry model in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins match/crossing/miss semantics. Evidence:
`artifacts/analysis/finder-tslookup-2026-12-12/`.

ARM test `d33c5693…` (common-only; no on-TV evidence).

Update 2026-12-12 (remaining small finder surface):
TSEntry ctors (param/default identity-word stores),
lock-event decisions (Locked 3-slot copy + start,
Fail 2-slot copy + broadcast, LostLock stop-only),
searched-LNB/FST-version/version-control stores,
clearNitVersionList byte reset, and the asm-verified
stub set (isPremiumLcnFound→0, setInstallationType→1,
empty setNITFilter/lockInProgress/setNitRequiredFlag/
setPreferredNetwork/setStandardLCNNumbering/
isOtherModeEnabled) implemented in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins stores, matrices, and ctor defaults. Evidence:
`artifacts/analysis/finder-small-2026-12-12/`.

ARM test `43f8f0fc…` (common-only; no on-TV evidence).

Update 2026-12-12 (threadMain bouquet branch): the
loop-head bouquet decision recovered — Fransat
(word 0xd) flips the processed flag unconditionally
within its branch while Tivibu (0x19) requires the
locked flag, keeper/byte+0x198 only on nonempty
bouquets. Implemented `oa_fastscan_thread_bouquet_
decision` in `common/fastscan_defaults`;
`check-fastscan-defaults` pins the matrix. Evidence:
`artifacts/analysis/finder-bouquet-2026-12-12/`.

ARM test `df24c963…` (common-only; no on-TV evidence).

Update 2026-12-12 (Fransat PMT-match leg): the linkage
timeout path's PMT/ECN matching (sid vs PMT word+8,
hub TSID, onid 0x55f), gate-off abort, TS-word
resolution, and per-row broadcast recovered and
implemented as `oa_finder_fransat_pmt_rows` in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins match/gate/abort semantics. Evidence:
`artifacts/analysis/finder-pmt-2026-12-12/`.

ARM test `1ef9844c…` (common-only; no on-TV evidence).

Update 2026-12-12 (processFransatBAT flatten): finder
ECN vector clear + counter reset, then descriptor
entries appended verbatim in order — recovered and
implemented as `oa_fransat_flatten_bat_entries` in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins order/cap/counter behavior. Evidence:
`artifacts/analysis/fransat-bat-2026-12-12/`.

ARM test `d97565d7…` (common-only; no on-TV evidence).

Update 2026-12-12 (bouquet selection predicates):
`isFransatBouquet` mode/range matrix (incl. the 0x71
selected-index side effect), selected-index accessors,
`isTivibuBouquet` word-0x14 + 4K-dependent id rule, and
the Tivibu update release/build/notify gating recovered
decompile+asm and implemented in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins all matrices. Evidence:
`artifacts/analysis/bouquet-select-2026-12-12/`.

ARM test `07e1b329…` (common-only; no on-TV evidence).

Update 2026-12-12 (bouquet name query):
`queryNameInBouquetEntries` fallback ladder (per-bouquet
name in range, selected name otherwise incl. negative
indices as unsigned) and `getSelectedFransatBouquetName`
(static empty default replaced by a nonempty eclipse
topbox name) recovered and implemented in
`common/fastscan_defaults`; `check-fastscan-defaults`
pins precedence and copy semantics. Evidence:
`artifacts/analysis/bouquet-name-2026-12-12/`.

ARM test `9b4174fc…` (common-only; no on-TV evidence).

Update 2026-12-12 (configureAntennaSettings legs): the fresh
leg @0xfe635c (orbital+LNB clear, per-config addLNB) and the
selected-rewrite tail (word0 == satellite count → −1) are
implemented as `oa_satellite_configure_fresh` +
`oa_satellite_configure_selected_rewrite` in
`common/satellite_db.c`; the completed-setup diseqc scan
branch and the tuner apply remain documented-open.
`check-satellite-db` pins clearing, adds, and rewrite.
Evidence: `artifacts/analysis/configure-antenna-2026-12-12/`.

ARM `mod_settings.so` `887e72a6…` (no on-TV evidence).

Update 2026-12-12 (configure completed branch): the
setupCompleted leg @0xfe635c is asm-reconstructed — LNB reset
read, then per config the diseqc paths (stored setSelected,
prefs-then-stored double call, mixed-config call with matched
scan) or unicable stored path, plus the selected rewrite.
Implemented `oa_satellite_configure_completed` in
`common/satellite_db.c`; `check-satellite-db` pins paths
A/B/C, unicable, and the tail. Evidence:
`artifacts/analysis/configure-completed-2026-12-12/`.

ARM `mod_settings.so` `f52b00e8…` (no on-TV evidence).

Update 2026-12-12 (tune-to-reference LNB resolution):
`doTuneToReferenceTransponder` @0xfe65f4 recovered — satellite
fetched by index into a default temp, first matching LNB
fetched over a band-1 default, tuner call external (caller
side). Implemented `oa_satellite_resolve_tune_lnb` plus the
8-word scan-statistics get/set in `common/satellite_db.c`.
`check-satellite-db` pins resolution/fallbacks/roundtrip.
Evidence: `artifacts/analysis/tune-ref-2026-12-12/`.

ARM `mod_settings.so` `0ac26746…` (no on-TV evidence).

Update 2026-12-12 (selected-satellite slots): the prefs
accessors are plain forwards (antenna type word +0x54,
diseqc version +0x32c), and the selected-satellite array is
16 unchecked int32 slots at prefs+0x76c0 persisted as the
64-byte `m_selected_satellite` blob. Implemented the pure
slot model in `common/satellite_info.c`
(`oa_satellite_selected_at/set/adjust_after_remove` mirroring
the removeSatelliteWithId prefs loop, blob parse/serialize
with −1 tail). `check-satellite-info` pins roundtrip,
bounds and adjust semantics. Evidence:
`artifacts/analysis/antenna-type-helper-2026-12-12/`.

ARM `mod_settings.so` `e2b0388c…` (no on-TV evidence).

Update 2026-12-12 (orbital LNB pairs): `setLNBWithOrbital-
Position` @0xfe5e6c recovered — gate `isSatelliteValid`
(index ≠ −1 and ≠ satellite count, OOB-high quirk preserved),
lnb id via the index chain, orbital from the indexed
satellite (temp 0 on miss), exact-pair dedup append into the
helper's pair vector (getList/clear at @0xfe3a80/@0xfe5154).
Implemented as `oa_lnb_orbital_*` in `common/lnb_info.c`.
`check-lnb-info` pins gate edges, dedup and the (−1,0)
fallback pair. Evidence:
`artifacts/analysis/lnb-orbital-2026-12-12/`.

ARM `mod_settings.so` `d395fc62…`, `mod_ui_vendor.so`
`a51f153a…` (no on-TV evidence).

Update 2026-12-12 (satellite LNB config setters):
`NovoSatelliteLnbConfiguration` defaults (11 words, only
word9 = 1) and both append setters are recovered —
diseqc (satellite/switch/version words) and unicable
(words 0,3..7 from args, word8 = 4, word9 = 0, word10 =
standard). Implemented in `common/satellite_lnb_config.c`;
`check-satellite-lnb-config` pins defaults and word maps.
The `addLNB(AntennaType, config, &out)` composition remains
documented-open (asm-level field offsets). Evidence:
`artifacts/analysis/sat-lnb-config-2026-12-12/`.

ARM test `08a62e86…` (common-only; no on-TV evidence).

Update 2026-12-12 (addLNB composition): the helper
`addLNB(AntennaType, config, &out)` @0xfe5188 is recovered
at asm level — gate on config word0, satellite fetched by
index, band from the reference transponder, common
satellite-id store, then exact diseqc (w1/w2) or unicable
(w9/w3/w4/w5/w6/w7/w8/w10) field copies into the LNB temp,
mex assignment and orbital side effect. Implemented as
`oa_lnb_add_from_config` in `common/lnb_db.c`;
`check-lnb-db` pins all branches and the gate. Evidence:
`artifacts/analysis/lnb-add-helper-2026-12-12/`.

ARM `mod_settings.so` `726a8e8a…`, `mod_ui_vendor.so`
`380008f3…` (no on-TV evidence).

Update 2026-12-12 (setSelectedSatelliteLNBId): the sibling
composition @0xfe61ac is recovered — satellite fetched by
config word0 index (temp defaults on miss, no gate at this
layer), first matching LNB modified in place with the same
branch copies, else delegated to addLNB. Cross-checking it
also CORRECTS the addLNB unicable map: config w4 lands at
LNB +0x58, not +0x50 (160−72=88); implementation and test
fixed. Implemented `oa_lnb_set_selected_from_config` in
`common/lnb_db.c`; `check-lnb-db` pins both paths. Evidence:
`artifacts/analysis/lnb-setselected-2026-12-12/`.

ARM `mod_settings.so` `0ae0e351…` (no on-TV evidence).

Update 2026-12-12 (OAD transponder ops): the OAD vector ops
are recovered — `addOadTransponder` appends as-is (cap 5000),
`setOADTransponder` overwrites every satellite-word match
else adds, `removeOADTransponder` is index-bounds-checked,
clear empties, and none touch the dirty byte; storage is
`SatOADTxTable` (`db_tables[30]`, dirty-free wrappers).
Implemented in `common/transponder_db.c` (shared read/write
parameterized by table + `oa_transponder_oad_*` ops) and
`oa_transponder_oad_get_with_satellite_id` in
`common/transponder_info.c`. `check-transponder-db`/
`check-transponder-info` pin them incl. the saved empty
`SatOADTxTable` probe. Evidence:
`artifacts/analysis/oad-transponder-2026-12-12/`.

ARM `mod_settings.so` `378a10b5…` (no on-TV evidence).

Update 2026-12-12 (settings.transponder v1+v2): both tables are
published by `mod_settings` as `settings.transponder` (v2,
v1 prefix retained): held-list reads for SatTx/OAD, with-id
(error 4) and OAD satellite-id queries, plus gated
`write_all`/`flush`/`write_oad_all` (EROFS while
`settings.readonly=1`; OAD write unconditional like the
vendor wrappers). `check-settings-transponder` pins reads,
gate, roundtrips and lifecycle. Evidence:
`artifacts/analysis/oad-transponder-2026-12-12/service-v2.txt`.

ARM `mod_settings.so` `d4b64a81…`, `mod_ui_vendor.so`
`1f8bc6f8…` (no on-TV evidence).

Update 2026-12-11 (InstallationType values): enum roles pinned
from call/switch sites — navigator passes 5; SearchType arms
forward 2/16/14/18 into `doSatelliteAutoSearchDlg`; 1 =
FastScan antenna install, 10/11 = Fransat, 12 = FransatOP/
FastScan prompt family, 0xf/0x10 = key-push saves, 0x13/0x15 =
Polsat checks. Implemented as `common/installation_type.c`
(names + bidirectional SearchType map). Evidence:
`artifacts/analysis/tuner-index-2026-12-11/enum-values.txt`.
ARM unchanged (common-only slice).

Update 2026-12-11 (fine-tune range): the slidebar range recovered
from `SVGSlideBar::create` args (−64..64, value at dialog+0xa738
feeding NovoChannelConfiguration word +0x28); implemented as
`oa_manual_finetune_clamp` and applied to the manual-search
screen row (replacing the ±50 approximation). `check-manual-tune`
pins clamp edges. Evidence:
`artifacts/analysis/manual-finetune-range-2026-12-11/`.

ARM `mod_ui_vendor.so` `6da90ee9…` (no on-TV evidence).

Update 2026-12-11 (Unicable numeric editing): numeric-row
semantics recovered — `onDigit` forwards to the entry box then
restarts the tune timer; `getNumericContents` parses hex in
mode 7 (strtol base 16) else right-to-left over "0123456789"
with weight advancing only on found digits;
`setNumericContents` clamps to [min,max], ignores negatives and
overlong text, zero-pads in modes 8/10. Implemented as
`oa_ant_numeric_parse/clamp/format` in `common/antenna_dialogs`
plus digit entry on the Unicable freq slots. `check-antenna-
dialogs` pins parse/clamp/format. Evidence:
`artifacts/analysis/unicable-numeric-2026-12-11/`.

ARM `mod_ui_vendor.so` `f43fbb15…` (no on-TV evidence).

Update 2026-12-11 (manual tune-apply): `sendTuneCommand`
recovered — freq/channel entry parse, per-delivery configuration
updates with range-warning paths, `tuneToChannelConfiguration`
with bar-zeroing vs signal-timer outcomes;
`isValidTerrestrialFrequency`'s exact three-band gate and
`checkAnalogFrequencyIsInRange` min/max logic pinned, including
the cable/satellite always-fail fallthrough. Implemented as
`oa_manual_freq_outcome` in `common/manual_tune.c` wired into
the manual-search screen's frequency Select (config ranges;
apply deferred). `check-manual-tune` pins gates/outcomes.
Evidence: `artifacts/analysis/manual-tuneapply-2026-12-11/`.

ARM `mod_ui_vendor.so` `a6b11deb…` (no on-TV evidence).

Update 2026-12-11 (tuner-index semantics): the Unicable/Diseqc
mask index (+0x22c0) is the ctor `InstallationType` (antenna
navigator passes 5; DemoApp path forwards the operator-selected
type), used directly as a bit-shift index — vendor quirk
preserved. `SatelliteAutoSearchInitDialog` is a dispatcher on
the tuner-config antenna-type word (0 Direct / 1 Unicable /
2 Diseqc / else result 1). Implemented as `oa_ant_init_dispatch`
in `common/antenna_dialogs`. `check-antenna-dialogs` pins it.
Evidence: `artifacts/analysis/tuner-index-2026-12-11/`.

ARM `mod_ui_vendor.so` `53165b6f…` (no on-TV evidence).

Update 2026-12-11 (live signal stats): `SignalInfoWindow`
recovered — transponder/BER label variants by branch flag,
quality/strength progress bars with optional percentage texts,
fed by `NovoTunerConfiguration::getSignalParameters`
(quality/strength/BER + valid flag) with failure-zeroing,
100-clamp, and change-only bar/text updates on the 1000 ms
timer. Implemented as `common/signal_stats.c` plus Direct-mode
stat rows in the antenna-dialog screen (config-driven values).
`check-signal-stats` pins clamp/zeroing/change-detection/text.
Evidence: `artifacts/analysis/signalinfo-window-2026-12-11/`.

ARM `mod_ui_vendor.so` `edb0697c…` (no on-TV evidence).

Update 2026-12-11 (PasswordDialog verification):
`PasswordDialog` recovered — init gates (max-attempts prompt,
DVB-C channel/child-lock info branch), 4-digit entry with
600000 ms digit timer and auto-submit via self-Select on the 4th
digit, dual-path `checkPassword` compare (pairwise+char vs
stored-flag/packed-int quirk), WRONG_PIN warning with 2000 ms
disappear timer, success side-effects ending dialog 1.
Implemented as `common/password.c` + `SCREEN_PASSWORD` (masked
entry, stored PIN from `m_parental_pin`, mismatch clears);
FTI routes through it only when a PIN is stored, PIN-change
always (behind `pin.set`). `check-password` pins
submit/parse/compare; `ui_settings_rows` pins entry. Evidence:
`artifacts/analysis/password-dialog-2026-12-11/`.

ARM `mod_ui_vendor.so` `1c02bded…` (no on-TV evidence).

Update 2026-12-11 (manual-search tuning widgets):
`ManualInstallationDialog::init` (@0xe05108) widget catalogue
recovered (search-type/satellite/polarisation/band/TV-system/
channel/frequency/fine-tune slidebar/modulation/symbol-rate rows
under MANUAL_SEARCH_TITLE or NETWORK_SEARCH - SATELLITE in
fine-tune), plus `frequencyToString` (byte-identical to the
signal-info version) and `stringToFrequency` (fixed-offset
weights 10/100/skip/1000/10000/100000, length gate 5..10), and
`sendTuneCommand`'s freq/channel update + range-warning paths.
Implemented as `common/manual_tune.c` + frequency/fine-tune/
symbol-rate rows in the manual-search screen (digit entry,
parse-and-range-check on Select; tune-apply deferred).
`check-manual-tune` pins the parse arithmetic and labels.
Evidence: `artifacts/analysis/manual-search-widgets-2026-12-11/`.

ARM `mod_ui_vendor.so` `d40c19cb…` (no on-TV evidence).

Update 2026-12-11 (antenna tune-apply): the three `doTune()`
sequences recovered — Direct (LNB-configure switch 0 + configure
0), DiSEqC (validity gate with clearSettings, switch type 3,
configure 2), Unicable (validity gate, 7-arg Unicable
configuration, configure 1) — all sharing the Fransat-profile
tune gate and the ret-0-retry/signal-poll timer outcome.
Implemented as `common/antenna_tune.c` (plan + timer resolvers)
with the antenna-dialog screen logging the plan on Select
(apply deferred). `check-antenna-tune` pins plans/gates/timers.
Evidence: `artifacts/analysis/antenna-tuneapply-2026-12-11/`.

ARM `mod_ui_vendor.so` `241bdab5…` (no on-TV evidence).

Update 2026-12-11 (Unicable persistence wiring): per-slot
`updateSettings` semantics integrated — standard normalization in
the Right/Left path, position slots with NONE-sentinel
current/posSel handoff, band clamp (`>8 → 32?8:1` when
standard==0) with default-frequency table refresh gated on the
dirty byte and offer-all mask, numeric freq slots gated by
0x22b022 — as `oa_unicable_apply` in `common/antenna_dialogs`,
with the antenna-dialog screen's Unicable rows now editable
(Left/Right cycles per slot kind) and persisted via settings
ints. `check-antenna-dialogs` pins slot semantics incl. table
edges. Evidence:
`artifacts/analysis/installation-unicable-full/`.

ARM `mod_ui_vendor.so` `2f7ca18b…` (no on-TV evidence).

Update 2026-12-11 (BT select recovery): `BluetoothDeviceSelectDialog`
mapped — mode field (0 audio link / 1 remote), DISABLED/ENABLED
selection box seeded from the corresponding UserPreferences flags,
paired-device list via `EASIBluetoothInterface::getPairedDevices`
(vt+0x38, mode arg 0 / 0x8c), discover button + options dialog on
Select. Recorded in `artifacts/analysis/bt-select-2026-12-11/`; the
screen + `OA_SVC_BLUETOOTH` provider are the next slice (config-driven
stub first, EASI BT HAL behind it). No code change in that slice.

Update 2026-12-11 (cmd4 decode): CBServer cmd4's callback global has
**no writer anywhere in aurora.elf** (only the onTransact read; no
reference in libSkb/libWasabi/libnpc) — cmd4 is a dead path in stock
firmware, acked and dropped. WPS completion flows through the
synchronous ConnectByPb/Pin replies + ICE task callbacks. The
ICE-internal FROST message codes (scan/link/disconnect/auth/dongle/
WPS success/timeout/showpin/enterpin/askpbc) are recorded in
`artifacts/analysis/wifi-wps-2026-12-11/cmd4-decode.txt`; provider
session transitions stay local-call driven and raw cmd4 events
forward unchanged. No code change in that slice.

Update 2026-12-11 (WiFi HAL chain): the full layering is recovered —
dialog → NovoNetworkSettings (@0x150d1b0) → EASIWiFiInterface
(@0x13e4354, 37 slots) → WiFiController (per-device IceWiFiIF) →
ICE_WiFi* C API (sysctl/ifconfig bringup, BRCM/RALINK/MTK dispatch)
→ PLAT_PRIVCTRL_BWL_* → CNPCPrivCtrlClient NPCParam transacts
(e.g. BrcmInit cmd 0x15, BwlScan cmd 0x1c) → libnpc.so
`NPCClientInterface::transact` → stock wifi daemon. Implementation
path: reimplement the BWL ops on libnpc behind OA_SVC_NETWORK
(per-op cmd ids/params still to recover). Evidence:
`artifacts/analysis/network-provider-2026-12-11/hal-contract.txt`.
