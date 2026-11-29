# Asset-complete parity takeover and stock comparisons — 2026-11-29

Status: current (on-TV comparisons; partial parity, stock fully restored)
Last verified: 2026-11-29
Evidence class: on-TV (temporary staged run + read-only fb1 comparisons) + host
build/config.

## Preparation

Owner-authorized temporary takeover, same safety rules as E2E-TAKEOVER-2026-11-29:
USB recovery verified mounted, `/conf/coredumpnoreset` retained, no boot-hook
or persistent changes. `tools/boot/openaurora-parity.conf` enables the stock
channel/filter/edit/GotoService/PVR/EPG gates, `ui.text=1`, Dutch i18n and the
vendor font/theme paths. The vendor font packs and BinSVG come from
`/vendor2/dynamic_ui`; 68 OAI1 icon/card/rail assets were prepared from the
existing workbench exports and staged under `/buffer/oa-parity-ui`.

The parity bundle was built with `TARGET=tv BUILD=build-tv-v3`, staged under
`/buffer/oa-parity-20261129`, tar SHA256
`1e288b69645112049a3939e424461c0af628ca588995f22fa73254edf3b7de44`, manifest
verified on the TV in a separate connection and on-TV `--check` reported
**Runtime preflight PASSED**.

## Captures and comparisons

Evidence: `artifacts/analysis/parity-takeover-2026-11-29/`.

- **Channel screen** (`channel-dtv-final.png`): the replacement rendered the
  stock channel screen with title, Dutch labels, tabs, eleven DTV rows, focus
  bar and scrollbar. Against the stock p0/04 reference (different service
  names, so this is a geometry/typography comparison, not identical data):
  full AE **1.345%**, panel MAE8 **8.05**, list **3.56**, focus row **7.53**,
  row 2 **3.30**, scrollbar **14.58**. Banner and tabs are the largest gaps
  (MAE8 33.68 / 91.73), dominated by header/tab art and font differences.
- **Filter popup** (`filter-popup.png`): the replacement rendered all ten
  stock rows and values with the same panel/focus geometry. Panel AE **3.536%**
  (MAE8 9.02), focus bar MAE8 **10.48**, rows MAE8 **11.33**. The known
  `<`/`>` selectors are not painted and account for part of the difference.
- **Portal** (`portal.png`): with the complete rail/card assets the replacement
  rendered Startpagina, the five rail icons and the card row through GAIN.
  Title/rail AE **4.539%** (MAE8 11.57). The shared card row differs by AE
  **10.09%** because the stock capture includes the leading "+" tile and the
  replacement's row starts at Netflix/scrolls separately; the leading "+"
  tile and its label remain a real gap.

## New limitations found

- The control-socket input buffer is 512 bytes. `channel-ingest` declares an
  8192-byte XML sink but the socket rejects the full 11-row hex payload with
  "command too long"; this limits large runtime-list injection. The host API
  test covers large lists, but IPC does not. A fix is pending.
- Runtime channel rows currently default to the DTV marker regardless of the
  XML `type` field, so the runtime path cannot reproduce the stock ATV markers
  without a recovered type mapping. This is a parity gap, not a new firmware
  rule.

## Restoration

`takeover-full.sh restore` quit the core; optical route restore again failed
(`Operation not permitted`) and OPU volume restored to `0 0 0`. As before, a
`reboot -f` was required to restore fb1 from the degraded process-only mode.
After reboot: fb1 **1920×2160**, appmgr 1576 / Aurora 1775, `oa_safe` present,
`oa_boot`/`oa_fail` absent, `coredumpnoreset` present, baseline hw/sw profile
MD5s, zero helpers, zero `/buffer/oa-parity-*` staging. Stock operation and
access restored.

## Conclusion

This is the first **measured** stock-UI parity run on the TV with real fonts
and icons. Geometry/typography are close on the channel list/filter popup, and
the portal assets match; header/tab art, the "+" tile, selector arrows, runtime
ATV mapping and large control-command injection remain open. The replacement
still does not meet full stock-UI/platform parity.
