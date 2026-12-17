# oa-tv MCP server

Local MCP (stdio, legacy protocol) server for steering/debugging the
Telefunken TV (`192.168.178.87`) and its openaurora replacement stack.
Stdlib-only Python; all TV access goes through the existing
`tools/tvssh.sh` / `tools/tvscp.sh` helpers (WoL handling included).

Registered in the project `opencode.json` as `oa-tv`:

```jsonc
"oa-tv": {
  "type": "local",
  "protocol": "legacy",
  "command": ["python3", "tools/mcp/oa_tv_mcp.py"]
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
