# Vestel MB230 service manual — identity check and useful extracts

Status: current
Last verified: 2026-12-21
Evidence class: manual (third-party service documentation, board level)

Source: ManualsLib 3391806 (VESTEL MB230 IDTV Service Manual, 63 pages),
PDF mirror via Glen Dimplex Ireland CDN:
<https://www.glendimplexireland.com/sites/g/files/emiian531/files/2024-05/WP50U20P%2017MB230_SERVICE_MANUAL.pdf>
Local archive: `artifacts/manuals/vestel-mb230-idtv-service-manual.pdf`
(6,082,402 bytes, 63 pages, PDF 1.6,
SHA256 `9e795b4750f150335836b1e360bf62ae4e17904c825c7de3f4c9cbfbb3c3ac19`).
The PDF itself stays out of git history per repo policy
(`.gitignore`: `/artifacts/manuals/`); this report is the committed record.

## Identity: same chassis/board as our set

Our unit is Telefunken D65U546A on Vestel MB230 / MB230_VESTEL
(firmware 0.51.52.3). The manual is the board-level service manual for
17MB230 (schematics dated 2019, rev r2). Hardware matches our
live/firmware findings point for point:

| Manual | Our verified finding |
|---|---|
| Novatek NT72671TBG SoC (§6) | NT72671 platform throughout (NDAL/MFC/VIU) |
| MxL661 T/T2/C/A tuner U1 (§2) | SAL type 0xd MxL661 (tuner init recovery) |
| AV2018 DVB-S2 tuner U142 (§3) | satellite tuner path (AV2018 supply checks §13 H) |
| AD82587D main amplifier U9 (§4A) | live main amp is ESMT AD82587_D (AUDIO-ROUTING-2026-11-01) |
| AD82586C subwoofer amplifier U8 (§4B) | second amp driver present in firmware, not the main amp |
| AD22657B headphone amp U5 (§4C) | headphone/HP-detect circuitry (earphone GPIO117 work) |
| MT29F4G08ABAEAWP 4 Gbit NAND U133 (§8) | 512 MB NAND dump (`tv_nand.bin`) |
| Nanya NT5CB128M16JR-FL DDR3 (§7) | DDR3 fitted (variant capacity by board populating) |
| kylo_usb_update.bin/.scr/.scr.core + upgrade_mb230.bin (§12) | our USB recovery script/identities (hold OK at power-on) |
| Ethernet RJ45, RMII MAC-in-SoC, `WOWL_DET` net to STBC (p.62 ETH/SPI) | synopGMAC + ntkethmac private-ioctl WoL path (POWER-STANDBY-CONTRACT) |

Caveats: board-level manual only — no D65U546A-specific panel or
firmware detail (options table p.63 is schematic-only), and at least
one revision variance is visible inside the manual itself: §9 text
names KH25L1606E SPI flash while the r2 ETH/SPI schematic (p.62)
shows W25Q64FVSSIG (U135). Treat part-level details as per-revision
until checked against the dump.

## Useful specifics for this project

- **Service menu**: MENU then type `4725` (§14) — stock SW release
  info and video/audio/tuner/source/diagnostic settings. Reference
  only; our native stack does not use it.
- **Software update (§12)**: `kylo_usb_update.bin`, `.scr`,
  `.scr.core`, `upgrade_mb230.bin` at USB root (not in a folder),
  insert with TV off, hold OK while powering on; FTI screen confirms
  success. Corroborates the USB recovery procedure already in use.
- **Standby domain (§6)**: the standby (STBC) controller runs from
  the standby rail of the power module — the hardware basis for
  MCU-held wake sources (CEC auto-wake, WoL detect) while the SoC
  sleeps.
- **WoL hardware path (p.62)**: familiar RMII pinout into the SoC
  (RMII_REF_CLK/MDIO/MDC/CRX) plus a dedicated `WOWL_DET` net into
  STBC (STBC_GPG16) — the wake-detect line the ntkethmac PM path
  (POWER-STANDBY-CONTRACT) ultimately feeds.
- **Troubleshooting (§13)**: standby-on/off (p.41: supplies, SW,
  TeraTerm printouts via VGA), backlight dimming pins (S86/Tp244,
  TP100), CI power/detect, HP_DETECT 3.3 V mute semantics — quick
  bench references if hardware faults appear.

## Service-menu contents (pp. 43–46, screenshots) vs our gaps

Read from page images (text layer has headings only):

- Main screen: Kylo V.0.24.0.0, DDR freq 912M, HW/SW profile
  versions, PEQ/DAP/DTS-VirtualX settings IDs, Browser Vewd 4.13,
  HDCP key 2.2, boot logo `logo.jpg`, Brand/Country/Portal/MAC/ESN.
- Video: RF AGC per-standard values, spread-spectrum, ADC
  calibration (EXT-1) — bench/factory calibration, no gap.
- Audio: pre-gain, Surround Type (DTS), DAP parameters
  (surround-decode/boost, volume-leveler-*, ieq-enable,
  dialog-enhancer level, audio-optimizer). These DSP knobs are
  the service-visible face of the AQ/DAP settings our audio
  recovery already maps (AUDIO-* 2026-11-01); no new native rows
  taken from screenshots alone.
- Options-1: **Power Up Mode = Last State**, Hotel Mode, Stby
  Search, Test Tool, Local Key, Volume Level — Last State matches
  our suspend/resume state preservation; hotel/test modes are
  factory/commercial features, intentionally not implemented.
- Options-2: Aps Sorting off, Auto Zoom off, EPG Menus on,
  HDMI Number 4, Rc Type, DCF ID, Touchpad SW, Video Wall ID.
- Options-3: HBBTV/PVR/Virtual Remote/Follow TV/Open Browser on,
  Wifi WFM21, Customer/Cable/Satellite/Digiturk/Orf/Astra HD+
  platform flags — Portal/browser/DRM (Marlin, CI+ in Diagnostic)
  are stock services our replacement deliberately does not ship.
- Tuner Settings: Tuner Type is a build option (screenshot unit:
  Si2157; ours: MxL661 + AV2018 per firmware recovery).
- Source Settings: BACK AV + HDMI1–4 + YPbPr + VGA/PC enabled on
  the screenshot unit; our Telefunken variant exposes HDMI1–3
  (physical ports), consistent with a build-option matrix.
- Diagnostic: RC test, video pattern test, UHF/VHF test, factory
  reset, test-mode service list (Tuner/IF I2C, EDID/HDCP status,
  DDR settings, CI+ credentials, Marlin DRM key) — factory bench
  items, no native gap.

No WoL/network-standby toggle appears in the service menus (the
user-facing setting lives in normal Settings; firmware
`ICE_HardwareWakeOnNetworkSettings` remains the contract source,
and our keep-PHY policy write matches its enabled case). The
schematics (pp. 48–63) add bench-level pin/net confirmation only
(RMII pinout, `WOWL_DET` → STBC_GPG16, AMP_RST/AMP_MUTE/HP_DETECT
nets, STBY rails, VbyONE lanes, W25Q64 SPI on the r2 sheet).

## Suspend/resume-relevant hardware notes (2026-12-21 scan)

- Standby power architecture (pp. 59–60 POWER/POWER2, block
  diagram p.48): always-on rails 12V_STBY, 5V_STBY, 3V3_STBY and
  3V3_STBY_SPI (SPI flash U135 stays powered in standby). The
  STBC/standby controller runs from the standby source (§6), which
  is what keeps IR, CEC wake and `WOWL_DET` alive while the SoC
  sleeps — consistent with our wake paths.
- `STBY_ON/OFF` is active-low for on (check Q36 collector; §13A/B);
  POWER2 sheet shows the `STBY_ON/OFF_NOT` inverter and backlight
  on/off circuit (TP100 Panel_VCC, TP244 test points). Bench
  references only; panel sequencing stays firmware-derived.
- SoC balls `Suspend_M/GPI_20` and `Suspend_S/GPI_19` (DDR sheets)
  and the `STR_EN` net (STBC_GPG15) are kernel/MCU-internal suspend
  handshake naming; no userspace firmware references exist in our
  tree or reports, and `/sys/power/state` entry already works
  through that hardware. No action.
- §13G standby troubleshooting (supplies, latest SW, TeraTerm
  printouts via VGA) is stock-era bench procedure, superseded by
  our own logging. The manual gives no standby consumption figure,
  RTC/wake-timer detail, or WoL setting beyond the `WOWL_DET` net
  already covered by POWER-STANDBY-CONTRACT.

No new device contracts are taken from this manual; firmware
contracts in existing reports remain authoritative where they differ.
