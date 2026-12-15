# Stock-process replacement inventory — 2026-12-15

Status: current
Last verified: 2026-12-15
Supersedes: none
Evidence class: firmware (vendor rootfs binaries/paths) + on-TV
process inventory and kill experiments (2026-12-14/15) + host code

Goal (owner, 2026-12-15): replace every stock process with our own
implementation, RE'd from the shipped firmware. Takeover today kills
or freezes stock processes and substitutes ours; this inventory maps
each stock process to its replacement and the remaining work.
Persistent *kernel* registrations (FR2IP/source tables) outlive
process death unless explicitly released — see WP-INTRO-VIDEO
FR2IP sub-input section; the full-kill list below is what releases
them in practice (ghost cleared on-TV 2026-12-14 after the manual
kills; script-baked verification pending).

## Inventory

| Stock process | Role | Our replacement | Status |
|---|---|---|---|
| `aurora.elf` (com.nvt.idtv, via run_aurora.sh) | Main TV app/OSD | openaurora core + 37 modules + ui_omarchy/ui_vendor | DONE (takeover verified; cold boot open) |
| `com.nvt.appmgr` | NAM manager, app lifecycle/spawn, omi spawner | `oa-nambroker` (NAMMgrServer role: join/exit registry, per-app listeners, AM events acked) | DONE for NAM; AM *spawn* role deliberately unimplemented (never spawns apps) — decision item |
| `omi_worker` (browser zygote/renderer) | Vendor browser = prototype web UI | `ui_omarchy` native shell | REPLACED by design (browser not ported; prototype is reference only) |
| `run.sh`, `rc.local`, `startup.sh`, mount/init helpers | Boot orchestration | `oa-supervise` + `takeover-full.sh`; cold-boot hook exists | PARTIAL (runtime takeover done; cold-start acceptance open) |
| `run_aurora.sh` | aurora launcher | supervisor fallback exec | DONE (killed in full-kill takeover) |
| `com.nvt.privserver` (`privserver`) | PRIVSERVER NAM service: WiFi BWL sessions, some PQ/HAL broker paths | HAL mostly native in our modules; WiFi still via CNPCPrivCtrlClient → PRIVSERVER (`common/network_bwl.c`); broker acks PRIVSERVER NAM paths | PARTIAL — replace by implementing the PRIVSERVER BWL service in oa-nambroker (RE `vendor/com.nvt.privserver/com.nvt.privserver` + CNPCPrivCtrlClient in aurora.elf) |
| `bsa_server` (Broadcom) | BT stack daemon behind libbsa | `modules/bluetooth` + `common/bluetooth_hal.c` (libbsa client, native open/discovery proven) | PARTIAL — client is ours; daemon stays (Broadcom binary, not Novatek app logic; native BSA stack is a large deferrable item) |
| `com.nvt.dialserver` (`vendor/com.nvt.dial/com.nvt.dialserver`) | DIAL discovery/control (SSDP + HTTP /apps) | — | MISSING — implement minimal DIAL per RE of the binary (new Ghidra project) |
| `keepalive.sh` (`/conf/remotelf/keepalive.sh`) | Watchdog keepalive (role inferred from name/ps; content not yet RE'd) | `oa-wdtfeed` + supervisor heartbeat | DONE functionally |
| `telnetd` (port 2323) | Stock remote shell | dropbear sshd (already our access path) | DONE; telnetd left alive as fallback access |
| `udhcpc` | DHCP client (busybox) | system udhcpc | KEEP (not vendor IP; replacement low value) |
| `cidclient.sh`/`cidclient` (samba) | SMB/CIFS client helper for stock media browser | — | MISSING/optional (only if Omarchy gains SMB browsing) |
| `load_ta.sh` + `nand_tps_daemon` | TrustZone/NAND TA infra | — | LEAVE (TA boundary, not app-level replacement scope) |
| Kernel FR2IP/source registrations (not processes) | Scaler main/sub inputs, SRC tables | takeover kill list (appmgr, run.sh, privserver, dialserver, keepalive, run_aurora.sh) + DP_SOURCE replay | PARTIAL — ghost cleared by full kill in standalone runs (2026-12-14); skin first-session static + DP main-latch/HDMI popping under full-kill still open; intro OFF by default until cracked (see WP-INTRO-VIDEO) |

## Full-kill takeover list (current script)

`takeover-full.sh start` kills: aurora.elf (TERM), omi_worker
(TERM→KILL), com.nvt.appmgr (TERM→KILL), run.sh (TERM→KILL by
cmdline), privserver, com.nvt.dialserver, keepalive.sh,
run_aurora.sh (by cmdline). Watchdog disabled via wdtctl before
kills. Left alive deliberately: init, telnetd, udhcpc, bsa_server,
load_ta/nand_tps_daemon, cidclient. Restore kills the broker and
reboots into stock (appmgr never respawns: run.sh waits in do_wait
with no respawn loop — verified on-TV).

## Remaining replacement work (priority order)

1. FR2IP main-latch under full-kill (HDMI popping over DP intro) —
   WP-INTRO-VIDEO FR2IP section; needed for a clean boot intro.
2. PRIVSERVER BWL service in oa-nambroker → privserver can die in
   takeover; WiFi scans become fully native.
3. DIAL server reimplementation (dialserver binary RE).
4. Broker AM spawn decision (spawn vendor apps on activation vs
   handback) — owner decision, not yet implemented.
5. Cold-boot hook acceptance (boot-time takeover without stock).
6. telnetd kill in takeover script once dropbear-only access is
   deemed sufficient (currently kept as fallback).
