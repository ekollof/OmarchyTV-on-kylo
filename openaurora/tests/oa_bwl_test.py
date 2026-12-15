#!/usr/bin/env python3
"""Host wire test for oa-nambroker's PRIVSERVER BWL service.

Usage: oa_bwl_test.py /path/to/oa-nambroker [workdir]
Speaks the recovered NPC wire format (same reply/request layouts as
common/network_bwl.c) against `--bwl-path ... --bwl-test`, then checks
the real no-device path returns failure statuses instead of pretending.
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


def pack_int(v):
    return struct.pack("<i", v)


def pack_cstr(s):
    b = s.encode() + b"\0"
    return b + b"\0" * (align4(len(b)) - len(b))


def pack_blob(b):
    return b + b"\0" * (align4(len(b)) - len(b))


class Reader:
    def __init__(self, data):
        self.d = data
        self.pos = 0

    def int32(self):
        v = struct.unpack_from("<i", self.d, self.pos)[0]
        self.pos += 4
        return v

    def cstr(self):
        end = self.d.index(0, self.pos)
        s = self.d[self.pos:end].decode("utf-8", "replace")
        n = end - self.pos + 1
        self.pos += align4(n)
        return s

    def blob(self, n):
        out = self.d[self.pos:self.pos + n]
        assert len(out) == n, (len(out), n)
        self.pos += align4(n)
        return out


def transact(path, code, payload, timeout=5.0):
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(timeout)
    try:
        s.connect(path)
        s.sendall(struct.pack("<IIII", 4242, MAGIC, code, len(payload)) +
                  payload)
        hdr = b""
        while len(hdr) < 16:
            c = s.recv(16 - len(hdr))
            if not c:
                return None
            hdr += c
        rpid, rmagic, result, size = struct.unpack("<IIII", hdr)
        assert rmagic == MAGIC, hex(rmagic)
        body = b""
        while len(body) < size:
            c = s.recv(size - len(body))
            if not c:
                break
            body += c
        assert len(body) == size, (len(body), size)
    finally:
        s.close()
    if result >= 0x80000000:
        result -= 0x100000000
    return result, body


def start(binary, main, bwl, extra_args):
    for p in (main, bwl):
        try:
            os.unlink(p)
        except FileNotFoundError:
            pass
    proc = subprocess.Popen(
        [binary, "--path", main, "--bwl-path", bwl] + extra_args,
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    for _ in range(100):
        if os.path.exists(main) and os.path.exists(bwl):
            break
        time.sleep(0.05)
    assert os.path.exists(bwl), "bwl listener missing"
    return proc


def stop(proc):
    proc.send_signal(signal.SIGTERM)
    try:
        _, err = proc.communicate(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
        _, err = proc.communicate(timeout=5)
    return proc.returncode, err


def probe_existing(path):
    """Probe an already-running BWL listener (used by the qemu jail stage)."""
    r = transact(path, 0x15, pack_cstr("BrcmInit"))
    rd = Reader(r[1])
    if (rd.cstr(), rd.int32(), rd.int32())[1:] != (0, 42):
        raise AssertionError(("init", r))
    r = transact(path, 0x16, pack_cstr("BwlUp"))
    rd = Reader(r[1])
    assert (rd.cstr(), rd.int32()) == ("BwlUp", 0)
    r = transact(path, 0x1c, pack_cstr("BwlScan") + pack_cstr(""))
    rd = Reader(r[1])
    assert (rd.cstr(), rd.int32()) == ("BwlScan", 0)
    r = transact(path, 0x1d, pack_cstr("BwlGetApNum"))
    rd = Reader(r[1])
    assert (rd.int32(), rd.int32()) == (0, 3)
    r = transact(path, 0x1e, pack_cstr("BwlGetScanResults"))
    rd = Reader(r[1])
    count, status = rd.int32(), rd.int32()
    raw = rd.blob(3 * 196)
    assert (count, status) == (3, 0)
    assert raw[121:127] == b"Office"
    r = transact(path, 0x27, pack_int(32))
    rd = Reader(r[1])
    assert (rd.int32(), rd.int32(), rd.cstr()) == (0, 1, "eth1")
    cred = bytes([0x5a]) * 132
    r = transact(path, 0x2d, pack_int(132) + pack_int(6) +
                 pack_blob(cred) + pack_blob(b"\0" * 6))
    assert Reader(r[1]).int32() == 0
    r = transact(path, 0x2a, b"")
    rd = Reader(r[1])
    st, l1, l2 = rd.int32(), rd.int32(), rd.int32()
    assert (st, l1, l2) == (0, 132, 0) and rd.blob(l1) == cred
    r = transact(path, 0x1f, pack_cstr("BwlDisconnect"))
    assert Reader(r[1]).int32() == 0
    print("ALL OK")


def main():
    if len(sys.argv) >= 3 and sys.argv[1] == "--probe":
        probe_existing(sys.argv[2])
        return 0
    binary = sys.argv[1]
    workdir = sys.argv[2] if len(sys.argv) > 2 else "/tmp/opencode/oa-bwl-test"
    os.makedirs(workdir, exist_ok=True)
    failures = []

    def check(name, cond, extra=""):
        print(("ok  " if cond else "FAIL") + f" {name} {extra}")
        if not cond:
            failures.append(name)

    main_s = os.path.join(workdir, "nam.sock")
    bwl_s = os.path.join(workdir, "privserver.sock")
    proc = start(binary, main_s, bwl_s, ["--bwl-test"])
    try:
        r = transact(bwl_s, 0x15, pack_cstr("BrcmInit"))
        rd = Reader(r[1])
        st = rd.cstr(), rd.int32(), rd.int32()
        check("Init 0x15 cstring/status/handle",
              r[0] == 0 and st == ("BrcmInit", 0, 42), str(st))

        r = transact(bwl_s, 0x16, pack_cstr("BwlUp"))
        rd = Reader(r[1])
        check("Up 0x16", r[0] == 0 and rd.cstr() == "BwlUp" and
              rd.int32() == 0)

        r = transact(bwl_s, 0x20, pack_cstr("BwlIsUp"))
        rd = Reader(r[1])
        check("IsUp 0x20", r[0] == 0 and rd.int32() == 0 and rd.int32() == 1)

        r = transact(bwl_s, 0x1c, pack_cstr("BwlScan") + pack_cstr(""))
        rd = Reader(r[1])
        check("Scan 0x1c", r[0] == 0 and rd.cstr() == "BwlScan" and
              rd.int32() == 0)

        r = transact(bwl_s, 0x1d, pack_cstr("BwlGetApNum"))
        rd = Reader(r[1])
        check("GetApNum 0x1d", r[0] == 0 and rd.int32() == 0 and
              rd.int32() == 3)

        r = transact(bwl_s, 0x1e, pack_cstr("BwlGetScanResults"))
        rd = Reader(r[1])
        count = rd.int32()
        status = rd.int32()
        raw = rd.blob(3 * 196)
        rssis = [struct.unpack_from("<i", raw, i * 196)[0] for i in range(3)]
        ssids = [raw[i * 196 + 121: i * 196 + 121 + 33].split(b"\0")[0]
                 for i in range(3)]
        macs = [raw[i * 196 + 160: i * 196 + 166] for i in range(3)]
        check("GetScanResults 0x1e records",
              net_ok := (r[0] == 0 and count == 3 and status == 0 and
                         rssis == [-40, -70, -85] and
                         ssids == [b"Office", b"Guest", b"Lab"] and
                         macs[0] == bytes([2, 0x11, 0x22, 0x33, 0x44, 0x55])),
              f"count={count} status={status} rssi={rssis} ssid={ssids}")

        r = transact(bwl_s, 0x22, pack_cstr("BwlGetLinkStatus"))
        rd = Reader(r[1])
        check("GetLinkStatus 0x22", r[0] == 0 and rd.int32() == 0 and
              rd.int32() == 2)

        r = transact(bwl_s, 0x2b, b"")
        rd = Reader(r[1])
        st, ln = rd.int32(), rd.int32()
        info = rd.blob(ln)
        check("GetConnectedInfo 0x2b", r[0] == 0 and st == 0 and
              b"iface=eth1" in info, info.decode("utf-8", "replace"))

        r = transact(bwl_s, 0x27, pack_int(32))
        rd = Reader(r[1])
        check("IsPresent 0x27", r[0] == 0 and rd.int32() == 0 and
              rd.int32() == 1 and rd.cstr() == "eth1")

        cred = bytes([0xab]) * 132
        r = transact(bwl_s, 0x2d,
                     pack_int(132) + pack_int(6) + pack_blob(cred) +
                     pack_blob(b"\0" * 6))
        check("ConnectAp 0x2d", r[0] == 0 and
              Reader(r[1]).int32() == 0)

        r = transact(bwl_s, 0x2b, b"")
        rd = Reader(r[1])
        st, ln = rd.int32(), rd.int32()
        info = rd.blob(ln)
        check("connected info after connect",
              r[0] == 0 and b"ssid=TestAP" in info, info.decode())

        r = transact(bwl_s, 0x2a, b"")
        rd = Reader(r[1])
        st, l1, l2 = rd.int32(), rd.int32(), rd.int32()
        got1 = rd.blob(l1) if l1 else b""
        got2 = rd.blob(l2) if l2 else b""
        check("GetCredential 0x2a", r[0] == 0 and st == 0 and l1 == 132 and
              l2 == 0 and got1 == cred and got2 == b"")

        r = transact(bwl_s, 0x23, pack_cstr("BwlGetSupAuthStatus"))
        rd = Reader(r[1])
        check("GetSupAuthStatus 0x23", r[0] == 0 and rd.int32() == 0 and
              rd.int32() == 4)

        r = transact(bwl_s, 0x1f, pack_cstr("BwlDisconnect"))
        check("Disconnect 0x1f", r[0] == 0 and Reader(r[1]).int32() == 0)

        r = transact(bwl_s, 0x2f,
                     pack_int(42) + pack_int(1) + pack_cstr("12345678"))
        rd = Reader(r[1])
        check("WpsStart 0x2f", r[0] == 0 and rd.int32() == 0 and
              rd.int32() == 12345678)

        r = transact(bwl_s, 0x24, pack_cstr("BwlWpsAbort"))
        check("WpsAbort 0x24", r[0] == 0 and Reader(r[1]).int32() == 0)

        r = transact(bwl_s, 0x2c, b"")
        check("WpsInit 0x2c", r[0] == 0 and Reader(r[1]).int32() == 0)

        r = transact(bwl_s, 0x25,
                     pack_cstr("BwlWpsConnectByPb") + pack_cstr("eth1") +
                     pack_int(64))
        rd = Reader(r[1])
        check("WpsConnectByPb 0x25", r[0] == 0 and rd.int32() == 0 and
              rd.cstr() == "OK")

        r = transact(bwl_s, 0x26,
                     pack_cstr("BwlWpsConnectByPin") + pack_cstr("eth1") +
                     pack_cstr("") + pack_int(12345678) + pack_int(64))
        rd = Reader(r[1])
        check("WpsConnectByPin 0x26", r[0] == 0 and rd.int32() == 0 and
              rd.cstr() == "OK")

        r = transact(bwl_s, 0x2e,
                     pack_int(4) + pack_int(2) + pack_blob(b"\1\2\3\4") +
                     pack_blob(b"\5\6"))
        check("SetAp 0x2e", r[0] == 0 and Reader(r[1]).int32() == 0)

        # Oversized Connect length is rejected, not allocated.
        r = transact(bwl_s, 0x2d,
                     pack_int(0x7fffffff) + pack_int(6) + pack_blob(b"") +
                     pack_blob(b""))
        check("ConnectAp oversized rejected",
              r[0] == 0 and Reader(r[1]).int32() == -1)
    finally:
        rc, err = stop(proc)

    check("bwl broker clean SIGTERM", rc == 0, f"rc={rc}")
    check("bwl socket unlinked", not os.path.exists(bwl_s))

    # Real backend without the interface: present=0 and operations fail.
    main_r = os.path.join(workdir, "nam-real.sock")
    bwl_r = os.path.join(workdir, "privserver-real.sock")
    proc = start(binary, main_r, bwl_r, ["--bwl-iface", "oa-no-such-if"])
    try:
        r = transact(bwl_r, 0x27, pack_int(32))
        rd = Reader(r[1])
        check("real IsPresent absent status0/present0",
              r[0] == 0 and rd.int32() == 0 and rd.int32() == 0 and
              rd.cstr() == "")
        r = transact(bwl_r, 0x15, pack_cstr("BrcmInit"))
        rd = Reader(r[1])
        st = rd.cstr(), rd.int32(), rd.int32()
        check("real Init missing iface -> status -1",
              r[0] == 0 and st == ("BrcmInit", -1, 0), str(st))
        r = transact(bwl_r, 0x16, pack_cstr("BwlUp"))
        rd = Reader(r[1])
        check("real Up missing iface -> status -1",
              r[0] == 0 and rd.cstr() == "BwlUp" and rd.int32() == -1)
        r = transact(bwl_r, 0x2d,
                     pack_int(132) + pack_int(6) + pack_blob(b"\0" * 132) +
                     pack_blob(b"\0" * 6))
        check("real ConnectAp not pretended", r[0] == 0 and
              Reader(r[1]).int32() == -1)
    finally:
        rc2, _ = stop(proc)
    check("real broker clean exit", rc2 == 0, f"rc={rc2}")

    if failures:
        print("--- broker log ---")
        print(err.strip())
        print(f"FAILED: {failures}")
        return 1
    print("ALL OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
