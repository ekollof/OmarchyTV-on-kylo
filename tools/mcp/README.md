# oa-tv MCP servers

Two servers expose the same tool set for steering/debugging the
Telefunken TV (`192.168.178.87`) and its openaurora replacement stack:

- **`oa-tv`** (local, this directory's `oa_tv_mcp.py`): host-side
  stdio server; all TV access goes through `tools/tvssh.sh` /
  `tools/tvscp.sh` (WoL handling included).
- **`oa-tv-direct`** (remote): the server runs *on the TV* as
  `oa-mcpd` (`openaurora/tools/boot/oa-mcpd.c`, ARM binary, HTTP
  Streamable transport on `:8741`, fork-per-connection, tools execute
  locally). Autostarted by `takeover-full.sh` in both runtime and
  cold-boot paths; pidfile `/buffer/oa-mcpd.pid`, log
  `/buffer/oa-mcpd.log`. No auth (LAN trust model, same as telnetd).
  One naming difference: arbitrary shell is `tv_exec` here
  (`tv_ssh` on the host server).

Registered in the project `opencode.json` as `oa-tv` + `oa-tv-direct`:

```jsonc
"oa-tv": {
  "type": "local",
  "protocol": "legacy",
  "command": ["python3", "tools/mcp/oa_tv_mcp.py"]
},
"oa-tv-direct": {
  "type": "remote",
  "url": "http://192.168.178.87:8741/mcp",
  "oauth": false,
  "protocol": "legacy"
}
```

Verify with `opencode mcp list` (expect `oa-tv connected`).

Tools (`tools["oa-tv"].<name>` via Code Mode, or direct):

| Tool | Purpose |
|---|---|
| `tv_status` | own/stock processes, boot-gate state, /buffer disk, oa_* modules |
| `tv_modules` | `oa-client list` / `status <name>` |
| `tv_logs` | tail/grep `oa-full`, `boot-history`, `tvhack-boot`, `app` logs |
| `tv_capture` | `oa-vidcap screen` → PNG image content |
| `tv_key` | inject IR key by name or rc code |
| `tv_reload` | hot-reload one module (mutating) |
| `tv_restart_oa` | `reload-suite` core relaunch (mutating) |
| `tv_service_restart` | broker restart via oa-service-restart.sh (mutating) |
| `tv_reboot` | reboot the set (mutating) |
| `tv_gate_arm` | arm cold boot as default (mutating) |
| `tv_gate_restore` | latch oa_safe → stock next boot (mutating) |
| `tv_ssh` | arbitrary command via tvssh.sh (full access, use with care) |

Smoke test (direct stdio): initialize → tools/list → tv_status.
