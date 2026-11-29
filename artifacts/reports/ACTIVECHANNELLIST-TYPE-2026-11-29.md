# ACTIVECHANNELLIST type-to-ATV/DTV mapping — 2026-11-29

Status: current
Last verified: 2026-11-29
Evidence class: firmware (read-only Ghidra/instructions) + host unit/recorder tests.

## Firmware chain

Aurora MD5 `64c252340d3af6c5d66072611b7bad7a`:

- `NovoTesttool::getActiveChannelListCallback` @0x0100ca41 calls
  `NovoService::getServiceType` and formats the result directly into the XML
  `type='…'` attribute (`sprintf` @0x0100c8a6 region; no translation).
- `NovoService::getServiceType` @0x00f31ecc →
  `EASIControlInterface::queryServiceType` @0x00973bcc →
  `EASIControlTask::queryServiceType` @0x0098722c → `Service::type`
  @0x00aa84e0, whose instructions return `*(uint32_t *)(this + 0x6c)`.
  The XML therefore carries the raw vendor `ServiceType`, not a project enum.
- `EASIServiceList::simplifyServiceType` @0x0112ac1c leaves raw 0..3
  unchanged and maps detailed types to 0/1/2; raw **0xff maps to 1 (TV)**.
  `TVViewMemberRule::isServiceInView` @0x00f93bfc accepts simplified 1 or
  0xff; `RadioViewMemberRule` @0x00f9384c accepts 2.
- The vendor settingsDB corroborates the analog value: all 13
  `AnalogSerTable.m_type` entries are **255 (0xff)**. Digital TV/radio use
  other raw values (radio simplifies to 2).

## Replacement mapping

`oa_channel_type_is_analog(type)` returns true exactly for **0xff**.
`ui_vendor` uses it for runtime rows: 0xff paints the stock **ATV** marker;
other values paint **DTV**. The stock channel screen has only those two
markers, so radio distinction remains a separate UI gap rather than being
guessed here.

`common/channels.c` is linked into `mod_ui_vendor` (hidden visibility), so the
ARM module has no new cross-module symbol dependency.

## Regression evidence

- `check-channels` asserts 0xff is analog and 1/2/0x82 are not.
- `check-ui-channels-stock` renders the same three runtime rows with type 1,
  hashes the row-0 marker region, re-ingests identical rows with type 0xff,
  repaints and asserts the marker-region hash changes. A temporary
  always-DTV build fails exactly at `atv_marker != dtv_marker`; the corrected
  build passes.
- The existing 11-row IPC payload test remains green, so runtime ATV rows can
  now be injected through the real control socket for the next parity window.

No TV state was changed. The next on-TV comparison can use `type='255'` to
reproduce the stock p0/04 ATV markers; header/tab art and the "+" tile remain
separate parity gaps.
