#!/usr/bin/env python3
"""Host fake-client test for oa-nambroker.

Speaks the recovered NPC wire format (header {pid, magic, code, size}
+ aligned NPCParam payload) against a broker bound to a temp path.
Usage: oa-nambroker-test.py /path/to/oa-nambroker [workdir]
Exits non-zero on the first_failed assertion batch (all checks run).
"""
import os
import signal
import socket
import struct
import subprocess
import sys
import time

MAGIC = 0x35670889


def align4(n):
    return (n + 3) & ~3


def pack_ints(*vals):
    return b"".join(struct.pack("<i", v) for v in vals)


def pack_cstr(s):
    b = s.encode() + b"\0"
    return b + b"\0" * (align4(len(b)) - len(b))


def pack_blob(b):
    return b + b"\0" * (align4(len(b)) - len(b))


def transact(path, code, payload, pid=4242, magic=MAGIC, timeout=5.0):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(timeout)
    try:
        s.connect(path)
        s.sendall(struct.pack("<IIII", pid, magic, code, len(payload)) + payload)
        hdr = b""
        while len(hdr) < 16:
            chunk = s.recv(16 - len(hdr))
            if not chunk:
                s.close()
                return None
            hdr += chunk
        rpid, rmagic, result, size = struct.unpack("<IIII", hdr)
        assert rmagic == MAGIC, f"bad reply magic {rmagic:#x}"
        body = b""
        while len(body) < size:
            chunk = s.recv(min(size - len(body), 65536))
            if not chunk:
                break
            body += chunk
    except (ConnectionResetError, BrokenPipeError):
        s.close()
        return None
    s.close()
    # result is signed in vendor semantics
    if result >= 0x80000000:
        result -= 0x100000000
    return rpid, result, body


def main():
    binary = sys.argv[1]
    workdir = sys.argv[2] if len(sys.argv) > 2 else "/tmp/opencode/nambroker-test"
    os.makedirs(workdir, exist_ok=True)
    main_path = os.path.join(workdir, "main.sock")
    app_prefix = os.path.join(workdir, "app.sock")
    for p in (main_path, app_prefix + "4242"):
        try:
            os.unlink(p)
        except FileNotFoundError:
            pass
    proc = subprocess.Popen(
        [binary, "--path", main_path, "--app-prefix", app_prefix],
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    failures = []

    def check(name, cond, extra=""):
        print(("ok  " if cond else "FAIL") + f" {name} {extra}")
        if not cond:
            failures.append(name)

    try:
        for _ in range(50):
            if os.path.exists(main_path):
                break
            time.sleep(0.1)
        check("main socket bound", os.path.exists(main_path))

        r = transact(main_path, 1, pack_cstr("test.app") + pack_ints(4242))
        check("join code1 -> 0", r is not None and r[1] == 0 and r[2] == b"", str(r))
        check("per-app socket bound", os.path.exists(app_prefix + "4242"))

        r = transact(app_prefix + "4242", 6,
                     pack_ints(4242, 777, 0, 0) + pack_blob(b"replydata"))
        check("code6 on per-app path -> 0", r is not None and r[1] == 0, str(r))

        r = transact(main_path, 11, pack_cstr("aaa") + pack_cstr("bbb"))
        check("code11 -> 0 + 16B zeros",
              r is not None and r[1] == 0 and r[2] == b"\0" * 16,
              str(r[:2]) if r else str(r))

        r = transact(main_path, 16, pack_cstr("query"))
        check("code16 -> 0 + 0x32 zeros",
              r is not None and r[1] == 0 and r[2] == b"\0" * 0x32,
              str(r[:2]) if r else str(r))

        r = transact(main_path, 23, pack_ints(9))
        check("code23 -> 0 + 0x600 zeros",
              r is not None and r[1] == 0 and r[2] == b"\0" * 0x600,
              str(r[:2]) if r else str(r))

        r = transact(main_path, 5, pack_ints(1, 2) + pack_cstr("evt"))
        check("code5 -> 0", r is not None and r[1] == 0, str(r))

        r = transact(main_path, 22, pack_ints(3) + pack_cstr("evt2"))
        check("code22 -> 0", r is not None and r[1] == 0, str(r))

        r = transact(main_path, 13, pack_blob(b"\x01" * 40))
        check("code13 blob -> 0", r is not None and r[1] == 0, str(r))

        r = transact(main_path, 99, pack_ints(1))
        check("unknown code99 -> 0 empty",
              r is not None and r[1] == 0 and r[2] == b"", str(r))

        # bad magic: broker closes without reply
        r = transact(main_path, 1, pack_cstr("x") + pack_ints(1),
                     magic=0xDEADBEEF)
        check("bad magic -> no reply", r is None, str(r))

        r = transact(main_path, 2, pack_cstr("test.app") + pack_ints(4242))
        check("exit code2 -> 0", r is not None and r[1] == 0, str(r))
        check("per-app socket removed", not os.path.exists(app_prefix + "4242"))

        r = transact(main_path, 2, pack_cstr("test.app") + pack_ints(4242))
        check("exit again -> -1", r is not None and r[1] == -1, str(r))

        r = transact(main_path, 1, pack_cstr("test.app") + pack_ints(4242))
        r2 = transact(main_path, 1, pack_cstr("test.app") + pack_ints(4242))
        check("rejoin same pid -> 0 twice",
              r is not None and r[1] == 0 and r2 is not None and r2[1] == 0,
              f"{r} {r2}")
    finally:
        proc.send_signal(signal.SIGTERM)
        try:
            _, err = proc.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            _, err = proc.communicate(timeout=5)
        print("--- broker log ---")
        print(err.strip())

    check("clean SIGTERM exit", proc.returncode == 0, f"rc={proc.returncode}")
    check("main socket unlinked on exit", not os.path.exists(main_path))

    if failures:
        print(f"FAILED: {failures}")
        return 1
    print("ALL OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
