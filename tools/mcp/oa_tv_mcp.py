#!/usr/bin/env python3
"""oa-tv MCP server: steer/control/debug the Telefunken TV (192.168.178.87)
and its openaurora replacement stack over the existing tvssh helpers.

Stdio transport, legacy MCP protocol (initialize/tools/list/tools/call).
Stdlib only. Register with:  opencode mcp add oa-tv -- python3 tools/mcp/oa_tv_mcp.py
then set "protocol": "legacy" on the server entry (see README.md here).
"""
import base64
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(
    os.path.abspath(__file__))))
TVSSH = os.path.join(ROOT, "tools", "tvssh.sh")
TVSCP = os.path.join(ROOT, "tools", "tvscp.sh")
HOST = "root@192.168.178.87"
CLIENT = "/buffer/openaurora/oa-client"
SOCK = "/tmp/openaurora.sock"

KEYS = {
    "power": 12, "exit": 10, "exit2": 37, "mute": 13,
    "volumeup": 16, "volumedown": 17, "info": 18,
    "down": 19, "up": 20, "left": 21, "right": 22,
    "epg": 47, "menu": 48, "pause": 49, "select": 53, "ok": 53,
    "green": 54, "red": 55, "netflix": 39,
}
LOGFILES = {
    "oa-full": "/buffer/oa-full.log",
    "boot-history": "/buffer/oa-boot-history.log",
    "tvhack-boot": "/buffer/tvhack-boot.log",
    "app": "/buffer/openaurora-app.log",
}


_NOISE = ("post-quantum", "store now", "Permanently added",
          "** WARNING", "may be vulnerable", "openssh.com/pq.html",
          "already awake")


def run(args, timeout=180):
    p = subprocess.run(args, cwd=ROOT, capture_output=True, text=True,
                       timeout=timeout)
    out = (p.stdout or "") + (p.stderr or "")
    out = "\n".join(l for l in out.splitlines()
                    if not any(n in l for n in _NOISE))
    return p.returncode, out


def ssh(cmd, timeout=180):
    return run([TVSSH, cmd], timeout=timeout)


def text_result(text, is_error=False):
    return {"content": [{"type": "text", "text": text}],
            "isError": is_error}


def tool_status(_a):
    cmd = (
        "echo UPTIME; cat /proc/uptime; "
        "echo OWN; pidof openaurora oa-supervise oa-wdtfeed oa-nambroker oa-dial; "
        "echo STOCK; pidof aurora.elf com.nvt.appmgr privserver; "
        "echo GATE; ls /conf/oa_boot /conf/oa_safe 2>&1; "
        "cat /conf/oa_stage /conf/oa_bootfail /conf/oa_fail 2>/dev/null; "
        "echo DISK; df /buffer | tail -1; "
        "echo MODULES; grep -c sca /dev/null; grep ^oa_ /proc/modules 2>/dev/null"
    )
    cmd = cmd.replace("grep -c sca /dev/null; ", "")
    rc, out = ssh(cmd)
    return text_result(out, rc != 0)


def tool_modules(a):
    name = a.get("name", "")
    if name:
        if not re.fullmatch(r"[a-z_]+", name):
            return text_result("invalid module name", True)
        cmd = f'{CLIENT} {SOCK} "status {name}"'
    else:
        cmd = f"{CLIENT} {SOCK} list"
    rc, out = ssh(cmd)
    return text_result(out, rc != 0)


def tool_logs(a):
    f = LOGFILES.get(a.get("file", "oa-full"))
    if not f:
        return text_result(f"unknown log file; choices: {sorted(LOGFILES)}",
                           True)
    lines = int(a.get("lines", 60))
    lines = max(1, min(lines, 2000))
    pat = a.get("grep", "")
    if pat:
        if len(pat) > 200:
            return text_result("grep pattern too long", True)
        cmd = (f"grep -a -e {shlex.quote(pat)} {f} 2>/dev/null "
               f"| tail -n {lines}")
    else:
        cmd = f"tail -n {lines} {f} 2>/dev/null"
    rc, out = ssh(cmd)
    return text_result(out or "(empty)", rc != 0)


def tool_capture(_a):
    raw = "/buffer/oa-mcp-cap.raw"
    local = os.path.join(tempfile.gettempdir(), "oa-mcp-cap.raw")
    png = os.path.join(tempfile.gettempdir(), "oa-mcp-cap.png")
    try:
        rc, out = ssh(f"/buffer/openaurora/oa-vidcap screen {raw} "
                      f">/dev/null 2>&1; ls -la {raw}")
        if rc != 0 or "oa-mcp-cap" not in out:
            return text_result(f"vidcap failed: {out}", True)
        subprocess.run([TVSCP, f"{HOST}:{raw}", local], cwd=ROOT,
                       check=True, capture_output=True, timeout=120)
        size = os.path.getsize(local)
        # vidcap writes a 160B OACAP1 header (w,h LE at 8/12), then BGRA.
        with open(local, "rb") as fh:
            head = fh.read(160)
        skip = 0
        w, h = 1280, 720
        if head[:6] == b"OACAP1":
            import struct
            w, h = struct.unpack_from("<II", head, 8)
            skip = 160
        pix = os.path.join(tempfile.gettempdir(), "oa-mcp-cap.pix")
        with open(local, "rb") as fh, open(pix, "wb") as out:
            fh.seek(skip)
            while True:
                chunk = fh.read(65536)
                if not chunk:
                    break
                out.write(chunk)
        local = pix
        subprocess.run(
            ["ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
             "-f", "rawvideo", "-pix_fmt", "bgra", "-s", f"{w}x{h}",
             "-i", local, "-frames:v", "1", png],
            check=True, capture_output=True, timeout=60)
        with open(png, "rb") as fh:
            b64 = base64.b64encode(fh.read()).decode()
        return {"content": [{"type": "image", "data": b64,
                              "mimeType": "image/png"}]}
    except Exception as e:  # noqa: BLE001 - surface any failure to caller
        return text_result(f"capture failed: {e}", True)
    finally:
        ssh(f"rm -f {raw}", timeout=30)
        for p in (local, png):
            try:
                os.unlink(p)
            except OSError:
                pass


def tool_key(a):
    name = str(a.get("key", "")).lower()
    code = KEYS.get(name)
    if code is None:
        if name.isdigit():
            code = int(name)
        else:
            return text_result(
                f"unknown key {name!r}; choices: {sorted(KEYS)} or numeric",
                True)
    rc, out = ssh(f'{CLIENT} {SOCK} "key {code}"')
    return text_result(out or f"sent {name} ({code})", rc != 0)


def _client(verb, timeout=120):
    rc, out = ssh(f'{CLIENT} {SOCK} "{verb}"', timeout=timeout)
    return text_result(out or "(no output)", rc != 0)


SECTIONS = ("home", "sources", "apps", "settings", "about",
            "channels", "trouble", "troubleshooting", "network",
            "picture")


def tool_goto(a):
    section = str(a.get("section", "")).lower()
    if section not in SECTIONS:
        return text_result(
            f"unknown section {section!r}; choices: {list(SECTIONS)}",
            True)
    return _client(f"ui-goto {section}")


def tool_reload(a):
    mod = a.get("module", "")
    if not re.fullmatch(r"[a-z_]+", mod):
        return text_result("invalid module name", True)
    verb = f"reload {mod}" + (" --force" if a.get("force") else "")
    return _client(verb, timeout=180)


def tool_restart_oa(_a):
    return _client("reload-suite", timeout=120)


def tool_service_restart(a):
    svc = a.get("service", "")
    if not re.fullmatch(r"[a-z0-9_-]+", svc):
        return text_result("invalid service name", True)
    rc, out = ssh(f"sh /buffer/openaurora/oa-service-restart.sh {svc}",
                  timeout=120)
    return text_result(out or "(no output)", rc != 0)


def tool_reboot(_a):
    try:
        ssh("reboot", timeout=30)
    except Exception:
        pass  # connection drop is expected on reboot
    return text_result("reboot sent; TV will power-cycle into the "
                       "armed boot path (cold if gate armed, stock "
                       "if oa_safe present)")


def tool_gate_arm(_a):
    cmd = ("printf 'full\n' > /conf/oa_stage; : > /conf/oa_boot; "
           "printf '0\n' > /conf/oa_bootfail; printf '0\n' > /conf/oa_fail; "
           "rm -f /conf/oa_safe; sync; "
           "echo ARMED; ls /conf/oa_boot; cat /conf/oa_stage "
           "/conf/oa_bootfail /conf/oa_fail")
    rc, out = ssh(cmd)
    return text_result(out, rc != 0)


def tool_gate_restore(_a):
    cmd = ("touch /conf/oa_safe; rm -f /conf/oa_boot; sync; "
           "echo RESTORED; ls /conf/oa_safe")
    rc, out = ssh(cmd)
    return text_result(out, rc != 0)


def tool_ssh(a):
    cmd = a.get("command", "")
    if not cmd:
        return text_result("empty command", True)
    timeout = int(a.get("timeout", 120))
    timeout = max(5, min(timeout, 900))
    try:
        rc, out = ssh(cmd, timeout=timeout)
    except subprocess.TimeoutExpired:
        return text_result(f"ssh timed out after {timeout}s", True)
    return text_result(out or "(no output)", rc != 0)


TOOLS = {
    "tv_status": (tool_status, "Stack summary: own/stock processes, "
                "boot-gate state (oa_boot/oa_safe/counters/stage), "
                "/buffer disk, loaded oa_* kernel modules.", {}),
    "tv_modules": (tool_modules, "oa-client module list, or status of "
                   "one module by name.", {
                       "type": "object",
                       "properties": {
                           "name": {"type": "string",
                                    "description": "module name (optional)"}}}),
    "tv_logs": (tool_logs, "Tail/grep TV logs: oa-full, boot-history, "
                "tvhack-boot, app.", {
                    "type": "object",
                    "properties": {
                        "file": {"type": "string",
                                 "enum": sorted(LOGFILES)},
                        "lines": {"type": "integer", "default": 60},
                        "grep": {"type": "string",
                                 "description": "optional grep pattern"}}}),
    "tv_capture": (tool_capture, "Capture the panel (oa-vidcap screen) "
                 "and return it as a PNG image.", {}),
    "tv_key": (tool_key, "Inject an IR key by name (power, up, down, "
             "left, right, select/ok, exit, exit2, menu, volumeup, "
             "volumedown, mute, info, pause, epg, green, red, netflix) "
             "or numeric rc code.", {
                 "type": "object", "required": ["key"],
                 "properties": {"key": {"type": "string"}}}),
    "tv_goto": (tool_goto, "Jump the Omarchy UI directly to a "
                "section (home, sources, apps, settings, about, "
                "channels, trouble, network, picture) without "
                "key navigation.", {
                    "type": "object", "required": ["section"],
                    "properties": {
                        "section": {"type": "string",
                                    "enum": list(SECTIONS)}}}),
    "tv_reload": (tool_reload, "Hot-reload one module (mutating).", {
        "type": "object", "required": ["module"],
        "properties": {
            "module": {"type": "string"},
            "force": {"type": "boolean", "default": False}}}),
    "tv_restart_oa": (tool_restart_oa, "reload-suite: supervisor "
                      "relaunches the core (replays boot intro). "
                      "Mutating; known rare wedge — prefer tv_reload "
                      "for single modules.", {}),
    "tv_service_restart": (tool_service_restart,
                           "Restart a broker/service via "
                           "oa-service-restart.sh (nambroker, dial, "
                           "keepalive, wdtfeed). Mutating.", {
                               "type": "object", "required": ["service"],
                               "properties": {"service": {"type": "string"}}}),
    "tv_reboot": (tool_reboot, "Reboot the TV (mutating). Next boot "
                "follows the gate state (cold default when armed).", {}),
    "tv_gate_arm": (tool_gate_arm, "Arm cold boot as default: stage "
                    "full, oa_boot created, counters reset, oa_safe "
                    "removed. Mutating; takes effect next reboot.", {}),
    "tv_gate_restore": (tool_gate_restore, "Restore stock boot "
                        "default: latch oa_safe, remove oa_boot. "
                        "Mutating; next reboot runs stock.", {}),
    "tv_ssh": (tool_ssh, "Run an arbitrary shell command on the TV "
               "via tools/tvssh.sh (default host 192.168.178.87). "
               "Full access — use with care.", {
                   "type": "object", "required": ["command"],
                   "properties": {
                       "command": {"type": "string"},
                       "timeout": {"type": "integer", "default": 120}}}),
}


def handle(msg):
    method = msg.get("method", "")
    mid = msg.get("id")
    params = msg.get("params") or {}
    if method == "initialize":
        return {"jsonrpc": "2.0", "id": mid, "result": {
            "protocolVersion": params.get("protocolVersion",
                                          "2025-11-25"),
            "capabilities": {"tools": {}},
            "serverInfo": {"name": "oa-tv", "version": "1.0.0"},
            "instructions": (
                "Tools to steer/debug the Telefunken TV at "
                "192.168.178.87 running the openaurora replacement "
                "(cold boot is the default; gate state via tv_status). "
                "Mutating tools: tv_reload, tv_restart_oa, "
                "tv_service_restart, tv_reboot, tv_gate_arm, "
                "tv_gate_restore, tv_ssh."),
        }}
    if method == "ping":
        return {"jsonrpc": "2.0", "id": mid, "result": {}}
    if method == "tools/list":
        return {"jsonrpc": "2.0", "id": mid, "result": {"tools": [
            {"name": n, "description": d, "inputSchema": s}
            for n, (_f, d, s) in TOOLS.items()]}}
    if method == "tools/call":
        name = params.get("name", "")
        args = params.get("arguments") or {}
        entry = TOOLS.get(name)
        if not entry:
            return {"jsonrpc": "2.0", "id": mid, "result":
                    text_result(f"unknown tool {name!r}", True)}
        try:
            result = entry[0](args)
        except subprocess.TimeoutExpired as e:
            result = text_result(f"timeout: {e}", True)
        except Exception as e:  # noqa: BLE001
            result = text_result(f"error: {e}", True)
        return {"jsonrpc": "2.0", "id": mid, "result": result}
    if mid is None:
        return None  # notification
    return {"jsonrpc": "2.0", "id": mid,
            "error": {"code": -32601, "message": f"method not found: {method}"}}


def main():
    inp = sys.stdin.buffer
    out = sys.stdout.buffer
    for raw in inp:
        raw = raw.strip()
        if not raw:
            continue
        try:
            msg = json.loads(raw)
        except ValueError:
            continue
        resp = handle(msg)
        if resp is not None:
            out.write((json.dumps(resp) + "\n").encode())
            out.flush()


if __name__ == "__main__":
    main()
