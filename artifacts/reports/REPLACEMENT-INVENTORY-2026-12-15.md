# Stock-process replacement inventory — 2026-12-15

Status: current
Last verified: 2026-12-15
Supersedes: none
Evidence class: firmware (vendor rootfs binaries/paths) + on-TV process
inventory and kill experiments (2026-12-14/15) + host tests + qemu jail
harness (offline full-set takeover; no TV activation)

Goal (owner, 2026-12-15): replace every stock process with our own
implementation, RE'd from the shipped firmware. Owner follow-up: keep
networking/WiFi and telnet/SSH so access remains reachable. The prepared
full-set implementation and offline evidence are in
[FULL-TAKEOVER-2026-12-15](FULL-TAKEOVER-2026-12-15.md); this file stays the
process-by-process map.

## Inventory

| Stock process | Role | Our replacement | Status |
|---|---|---|---|
| `aurora.elf` (com.nvt.idtv, via run_aurora.sh) | Main TV app/OSD | openaurora core + 37 modules + ui_omarchy (native primary) | DONE (takeover verified; cold boot open) |
| `com.nvt.appmgr` | NAM manager, app lifecycle/spawn, omi spawner | `oa-nambroker` (NAMMgrServer role: join/exit registry, per-app listeners, AM events acked) | DONE (never spawns vendor apps) |
| `omi_worker` (browser zygote/renderer) | Vendor browser = prototype web UI | `ui_omarchy` native shell | REPLACED by design (no browser/webview) |
| `run.sh`, `rc.local`, `startup.sh`, mount/init helpers | Boot orchestration | `oa-supervise` + `takeover-full.sh`; cold-boot hook native path partial | PARTIAL (runtime full-kill done; cold-start full-fleet acceptance open) |
| `run_aurora.sh` | aurora launcher | supervisor/suite replacement | DONE (killed in full-kill takeover) |
| `com.nvt.dialserver` | DIAL discovery/control (SSDP + HTTP `:56790`/`:56789`) | `oa-dial` + `oa-keepalive` + control socket bridge | OFFLINE DONE (dd.xml/SSDP/remote keys/tvstate/browser ack; no browser/WS push; no on-TV run) |
| `com.nvt.privserver` (`privserver`) | PRIVSERVER NAM service: WiFi BWL sessions, some PQ/HAL broker paths | `oa-bwl` service in `oa-nambroker` (`--bwl-path /tmp/.NPC.COM.NVT.PRIVSERVER`) | OFFLINE DONE for our network BWL client/wire; real mode preserves interface/presence/up/down/WEXT scan; WPA connect/WPS returns ENOTSUP (hardware port open) |
| `keepalive.sh` (`/conf/remotelf/keepalive.sh`) | Access/privacy/network maintenance loop | `oa-keepalive.sh` | DONE offline (host test; keeps dropbear/telnet/hosts/iptables/privacy/DHCP; WiFi untouched) |
| `bsa_server` (Broadcom) | BT stack daemon behind libbsa | `modules/bluetooth` + `common/bluetooth_hal.c` (libbsa client) | KILLED in full takeover; native BSA server not implemented (BT unavailable until ported) |
| `telnetd` (port 2323) | Shell access | kept deliberately (busybox telnetd; restarted by oa-keepalive) | KEEP per owner access requirement; dropbear SSH also kept |
| `dropbear` (port 22) | SSH access | kept deliberately; maintained by oa-keepalive from /conf/remotelf keys | KEEP per owner access requirement |
| `udhcpc` | DHCP client (busybox) | kept system DHCP; oa-keepalive requests lease if missing | KEEP per owner networking requirement |
| `wpa_supplicant`/`wpa_cli` (vendor helpers) | MediaTek WiFi helper binaries (not normally running stock) | kept untouched if present; own BWL backend does not unload WiFi driver/association | KEEP networking/WiFi access; no competing supplicant |
| `cidclient.sh`/`cidclient` (samba) | SMB/CIFS + Samba ACR/CID helper for stock browser | — (privacy blocks enforced by oa-keepalive) | KILLED in full takeover; no replacement (no telemetry/ACR) |
| `load_ta.sh` + `nand_tps_daemon` | TrustZone/NAND TA infra | — | KILLED in full takeover per no-stock-process direction; TA boundary runtime effect untested on TV; restore reboots stock |
| `init` / kernel threads | OS | kept | KEEP (not vendor app scope) |
| Kernel FR2IP/source registrations (not processes) | Scaler main/sub inputs, SRC tables | full-kill list + DP_SOURCE replay + `oa-viu`/`oa-dummap` kernel modules loaded by takeover | PARTIAL — ghost clears standalone; VIU latch/KMS present and skin first-session static + DP main-latch/HDMI popping under full-kill remain open (WP-INTRO-VIDEO, SOURCE-LATCH) |

## Full-kill takeover list (current script)

`takeover-full.sh start` kills: `aurora.elf`, `omi_worker`, `com.nvt.appmgr`,
`run.sh`/`run_aurora.sh` (cmdline), `privserver`, `com.nvt.dialserver`,
`keepalive.sh`, `bsa_server`, `cidclient`/`cidclient.sh`, `load_ta.sh`,
`nand_tps_daemon` — repeated TERM/KILL with a survivor check. Kept by owner
access/network direction: `init`, kernel threads, `dropbear`, `telnetd`,
`udhcpc`, and `wpa_supplicant`/`wpa_cli` if present. `start` then loads
`oa-viu`/`oa-dummap`, starts `oa-nambroker` (NAM + BWL socket), `oa-dial`,
`oa-keepalive.sh`, own `oa-wdtfeed` when `/proc/nvtstbcipc` exists, and
`oa-supervise --no-fallback` (never execs stock aurora). Restore stops own
services/broker/feeder and reboots into stock.

## Remaining replacement work (priority order)

1. On-TV VIU latch / DP main-latch / KMS panel present and source/channel
   hardware acceptance (SOURCE-LATCH, WP-INTRO-VIDEO).
2. Cold-boot full-fleet takeover: native hook skips stock DIAL and uses own
   keepalive, but `run-aurora.sh` still starts only the supervisor; start own
   broker/DIAL/own-watchdog and full-kill stock at cold boot after an
   authorized cold-boot gate.
3. WiFi hardware backend completeness: recover/map 132-byte credential and
   MTK wpa_supplicant/wpa_cli helper flow so real connect/WPS/credential
   operations work without stock privserver; keep access/association intact.
4. Broker AM spawn decision (spawn vendor apps on activation vs handback) —
   owner decision; disabled by design.
5. Bluetooth native BSA server replacement for killed `bsa_server` if BT is
   required under full takeover.
6. On-TV DIAL/WS compatibility if needed: vendor browser/browserseturl and
   WebSocket `:7681` tvstate push are intentionally not ported.
