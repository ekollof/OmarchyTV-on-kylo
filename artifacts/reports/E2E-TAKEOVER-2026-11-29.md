# End-to-end replacement takeover on the TV — 2026-11-29

Status: current (on-TV evidence; limited stock parity, stock fully restored)
Last verified: 2026-11-29
Evidence class: on-TV (read-only fb1 captures + temporary staged run); no
persistent install, boot-hook change or firmware change.

## Authorization and preflight

Owner granted full TV access. Only `192.168.178.87` was contacted. Baseline:
appmgr 1580 / Aurora 1778, `/dev/fb1` OSD_NORMAL2 1920×2160, `/conf/oa_safe`
and `coredumpnoreset` present, `oa_boot`/`oa_fail` absent, hw/sw profile MD5s
`1b063b2c…`/`a1d9e5e8…`, stock-owned frontend0/fb1/ntkdvif/ntkiic0/ntkspi/
video20/28. The USB recovery media was **verified mounted** at `/media/sdb1`
with `kylo_usb_update.scr` present. WoL initially failed twice (switch-side
issue, owner checked it); after recovery the set woke normally.

## Staging defects found and fixed

- The hash-verified bundle was copied under `/buffer`, tar SHA256 and the
  66-entry manifest verified on the TV **in a separate connection**.
- On-TV `--check` caught two real link defects that host tests missed:
  `mod_ui_vendor.so` had undefined `oa_source_picture_index` /
  `oa_source_row_for_type` (missing `common/source_map.c`) and
  `mod_source.so` had undefined `oa_earphone_init` / `oa_earphone_poll`
  (missing `common/earphone.c`). Both were added to the ARM module source
  lists and the bundle rebuilt; `--check` then reported **Runtime preflight
  PASSED**.
- `oa-supervise` treats `/conf/oa_safe` as a boot kill switch and immediately
  execs stock. `tools/boot/takeover-full.sh` now passes
  `--safe /tmp/oa-no-safe` (verified nonexistent) for an explicit runtime
  takeover; a real boot still honours the gate. The first failed attempt left
  `/conf/oa_fail`, which was removed during cleanup.

## End-to-end run

With the fixed bundle staged and verified, `takeover-full.sh start` succeeded:
supervisor 12135 and core 12138 running, stock stopped, watchdog disabled only
for the window. `list` showed all modules started; `panel-state` 100,
`audio-state` enabled, tuner/CEC state queries responsive. Read-only fb1
captures in `artifacts/analysis/e2e-takeover-2026-11-29/`:

- `replacement-portal.png` — the replacement portal rendered on the panel
  (rail blocks, five card tiles, dark background).
- `replacement-tile.png` — `emit-key`/portal Select opened the YouTube tile
  (`ui-state` screen 1).
- `replacement-channel-chrome.png` — `ui-action open:channels` opened the
  stock channel screen (`ui-state` screen 6) with the plum/red/orange chrome.

No full pixel-parity comparison was possible: the staged profile leaves
`ui.channels_stock` and the other stock-screen gates off, and
`/buffer/openaurora/ui` contained only `README.md` and a wallpaper — no font
pack or icons — so the channel screen had no names/rows. This is a real
integration gap, not a pass. Portal parity is incomplete (five cards vs the
stock nine-plus row, no title text).

## Restoration

`takeover-full.sh restore` quit the core; the supervisor exec'd stock.
Optical route restore failed (`Operation not permitted`, the known sticky
state), OPU volume was restored to `0 0 0`. Because the restarted Aurora left
fb1 at 1280×1440, `reboot -f` was used. After reboot: uptime 3 min, appmgr
1572 / Aurora 1773, fb1 **1920×2160**, `oa_safe` present, `oa_boot`/`oa_fail`
absent, `coredumpnoreset` present, hw/sw profile MD5s back at baseline,
settings columns before/after identical (`m_volume=0 m_current_source=0
m_cec_enabled=1`), no staging or helper left, normal stock screen captured.

## Conclusion

The replacement **ran end-to-end on the TV** with real fb1 output and
controlled restoration — the first such run — but stock-screen parity is not
established: no asset/font staging, gates off, partial portal. Cold boot,
CEC bus ownership/TX, RF/tuner and audible amp remain separate gates.
