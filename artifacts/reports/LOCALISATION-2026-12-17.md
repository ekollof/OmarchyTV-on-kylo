# Localisation (ui_omarchy)

Status: current
Last verified: 2026-12-17
Evidence class: firmware (langprofile Dictionary) + on-TV captures

## Summary

ui_omarchy strings resolve through three layers, in order:

1. Vendor Dictionary via the existing `OA_SVC_I18N` service
   (`mod_i18n`, `/vendor2/mb230_langprofile.bin`: 41 locales,
   2435 records — probed with `tools/re/langprofile-dump.cjs`).
   Vendor keys used where stock wording exists: SETTINGS,
   PICTURE, PICTURE_MODE, BRIGHTNESS, CONTRAST, SHARPNESS,
   ZOOM, ENERGY_SAVING, LANGUAGE, NETWORK, AUDIO (probed,
   unused), HOME (probed), CONNECT/DISCONNECT (probed),
   VERSION, DYNAMIC/NATURAL/CINEMA/GAME/SPORT, OFF/ON,
   AUTO, CUSTOM, MEDIUM, NORMAL, SUBTITLE, CANCEL.
2. Built-in table in `ui_omarchy.c` (`om_strings[]`) for
   Omarchy-specific strings in en/nl/de/fr/es/it.
3. English literal fallback (the `en` argument).

`tr(c, key, en)` / `TR(c, s)` copy into a 16-slot ring buffer
(synchronous use only). Language resolution: settings DB int
`m_omarchy_language` (index into the i18n locale list) →
i18n config current locale → "eng". Picker is the new
Settings row 14 ("Language"), cycling all 41 locales with
endonym display names for Latin-script majors.

## Persistence bug found and fixed

`mod_settings` set_int does `UPDATE Settings SET col=…`
against the vendor single-row schema (387 columns). Neither
`m_omarchy_language` nor the pre-existing `m_omarchy_theme`
column exists, so both writes silently failed (prepare
error → -1, casts to void at call sites) — theme cold-boot
persistence therefore never worked from the DB (state blob
covers reloads only). mod_settings now adds both columns
once at start (guarded by a SELECT probe, read-write mode
only, WARN-logged on failure). Verified on-TV: "added
m_omarchy_language column" / "added m_omarchy_theme column"
in log, settings-set returns ok.

Note stock's own UI language lives in the TEXT column
`m_system_language` ("dut" on this set), which the int-only
settings iface cannot read; our default therefore remains
the i18n config locale (eng) until the user picks.

## Settings scroll viewport

Adding the Language row made 15 rows overflow the panel
(step clamp 64px). paint_settings now computes a visible
window (`set_first`/`set_vis` in ctx, row pitch unchanged):
rows outside the window are skipped in settings_row and
the focused row is kept in view. Verified on-TV: focus on
the Language row shows rows Over…Taal with Taal/Nederlands
highlighted at the bottom.

## Verified on-TV

- Dutch (idx 10): Home ("bron HDMI 1", "OK TV kijken ·
  OK ingedrukt menu · UP balk", tiles Bronnen/ingangen,
  Instellingen/systeem, Over/native shell) and Settings
  (Systeem/Thema/CEC aan/Bronkeuze/Probleemoplossing/
  Tekstgrootte Normaal 100%/Geluidsuitgang SPDIF
  (optisch)/Netwerk Bedraad/Beeld Dynamisch/Taal
  Nederlands) — vendor + own-table strings mix correctly.
- Picker: Right from Nederlands → Eesti (Estonian vendor
  strings Vörk/Pilt/Keel live; own-table strings fall back
  to English by design).
- French (idx 14): accents render (Réglages, À propos,
  entrées) — vendor bitmap packs cover Latin-1.
- Restored to English (idx 0) after tests. Host:
  check-ui-skin passes (default locale eng unchanged).

## Addendum: 12/24-hour time format (same day)

Settings row 16 "Time format" toggles the bar and
screensaver clocks between `%I:%M %p` (default) and
`%H:%M`, persisted as `m_omarchy_time24` (column
auto-added like the others; resolve treats exactly 1 as
24h — the ALTER `DEFAULT -1` sentinel must not read as
true). Verified on-TV: picker toggle → bar shows 19:56,
DB reads back 1; toggled back to 12-hour (DB 0).

## Scope limits

- Lua home panes (system/clock/weather widgets from
  lua/omarchy.lua) are not localised; C fallback boxes are.
- Clock strftime (%a/%b/%p) stays C-locale English.
- Composed/dynamic lines (trouble eth0 status, signal
  formats, logs) stay English; label words around them
  are translated where they are separate literals.
- HDR-variant level values still read SDR blob fields
  (PICTURE-UI addendum 5 note).
