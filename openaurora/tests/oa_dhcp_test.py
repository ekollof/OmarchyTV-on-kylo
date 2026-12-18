#!/usr/bin/env python3
"""Host test for oa-dhcp: fake DHCP server on loopback.

Verifies INIT-REBOOT and DISCOVER->REQUEST->ACK against the real
client binary with unprivileged ports, script env contents, wrong-
offer rejection when -r is given, and timeout.
Usage: oa_dhcp_test.py PATH/oa-dhcp
"""
import os
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

CLIENT = sys.argv[1]
SPORT = 16767
CPORT = 16768
MAC = bytes([0x02, 0x00, 0x00, 0x00, 0x00, 0x01])

def ip_bytes(s):
    return socket.inet_aton(s)

def build_reply(pkt, msgtype, yiaddr="192.168.178.87", nak=False):
    xid = pkt[4:8]
    out = bytearray(300)
    out[0] = 2
    out[1] = 1
    out[2] = 6
    out[4:8] = xid
    if not nak:
        out[16:20] = ip_bytes(yiaddr)
    out[20:24] = ip_bytes("192.168.178.1")
    out[28:34] = MAC
    out[236:240] = struct.pack(">I", 0x63825363)
    opts = bytes([53, 1, msgtype])
    opts += bytes([54, 4]) + ip_bytes("192.168.178.1")
    if not nak:
        opts += bytes([51, 4]) + struct.pack(">I", 864000)
        opts += bytes([1, 4]) + ip_bytes("255.255.255.0")
        opts += bytes([3, 4]) + ip_bytes("192.168.178.1")
        opts += bytes([6, 4]) + ip_bytes("192.168.178.1")
        opts += bytes([28, 4]) + ip_bytes("192.168.178.255")
    opts += bytes([255])
    out[240:240 + len(opts)] = opts
    return bytes(out)

def opt_u8(pkt, code):
    o = 240
    while o < len(pkt):
        c = pkt[o]
        o += 1
        if c == 0:
            continue
        if c == 255:
            return None
        ln = pkt[o]
        o += 1
        if c == code:
            return pkt[o] if ln else None
        o += ln
    return None

def opt_ip(pkt, code):
    o = 240
    while o < len(pkt):
        c = pkt[o]
        o += 1
        if c == 0:
            continue
        if c == 255:
            return None
        ln = pkt[o]
        o += 1
        if c == code and ln == 4:
            return socket.inet_ntoa(pkt[o:o + 4])
        o += ln
    return None

class Server(threading.Thread):
    """mode: 'ack' (init-reboot ACK), 'discover' (NAK init-reboot,
    then offer on DISCOVER), 'wrongoffer' (NAK init-reboot, offer a
    different address only)."""
    def __init__(self, mode):
        super().__init__(daemon=True)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", SPORT))
        self.sock.settimeout(25)
        self.mode = mode
        self.seen = []

    def run(self):
        try:
            while True:
                pkt, addr = self.sock.recvfrom(2048)
                mt = opt_u8(pkt, 53)
                self.seen.append((mt, opt_ip(pkt, 50), opt_ip(pkt, 54)))
                if mt == 1:  # DISCOVER
                    offer = "192.168.178.99" if self.mode == "wrongoffer" \
                        else "192.168.178.87"
                    self.sock.sendto(build_reply(pkt, 2, yiaddr=offer), addr)
                elif mt == 3:  # REQUEST
                    if opt_ip(pkt, 54) is None:
                        # INIT-REBOOT (no server-id)
                        if self.mode == "ack":
                            self.sock.sendto(build_reply(pkt, 5), addr)
                        else:
                            self.sock.sendto(build_reply(pkt, 6, nak=True), addr)
                    else:
                        self.sock.sendto(build_reply(pkt, 5), addr)
        except socket.timeout:
            pass

def run_client(extra):
    return subprocess.run(
        [CLIENT, "-i", "lo", "-m", "02:00:00:00:00:01",
         "-c", str(CPORT), "-S", str(SPORT), "-b", "127.0.0.1"] + extra,
        capture_output=True, text=True, timeout=40)

def bound_env():
    envf = tempfile.mktemp(prefix="oa-dhcp-env-")
    script = tempfile.mktemp(prefix="oa-dhcp-script-")
    with open(script, "w") as f:
        f.write("#!/bin/sh\n"
                "{\n"
                " echo \"ip=$ip\"\n"
                " echo \"subnet=$subnet\"\n"
                " echo \"router=$router\"\n"
                " echo \"dns=$dns\"\n"
                " echo \"lease=$lease\"\n"
                " echo \"broadcast=$broadcast\"\n"
                " echo \"serverid=$serverid\"\n"
                " echo \"interface=$interface\"\n"
                "} > %s\n" % envf)
    return script, envf

def check_bound(mode, tag):
    srv = Server(mode)
    srv.start()
    script, envf = bound_env()
    r = run_client(["-r", "192.168.178.87", "-s", script, "-t", "2", "-T", "2"])
    assert r.returncode == 0, (tag, r.returncode, r.stdout, r.stderr)
    assert "lease of 192.168.178.87 obtained, lease time 864000" in r.stderr, r.stderr
    env = open(envf).read()
    for want in ("ip=192.168.178.87", "subnet=255.255.255.0",
                 "router=192.168.178.1", "dns=192.168.178.1",
                 "lease=864000", "broadcast=192.168.178.255",
                 "serverid=192.168.178.1", "interface=lo"):
        assert want in env, (tag, want, env)
    srv.sock.close()
    os.unlink(envf)
    os.unlink(script)
    print("ok oa-dhcp %s flow (seen=%s)" % (tag, srv.seen))

check_bound("ack", "init-reboot ack")
check_bound("discover", "init-reboot NAK then discover")

# Wrong offer with -r given must be declined: nonzero exit, no lease.
srv = Server("wrongoffer")
srv.start()
script, envf = bound_env()
t0 = time.time()
r = run_client(["-r", "192.168.178.87", "-s", script, "-t", "1", "-T", "1"])
dt = time.time() - t0
srv.sock.close()
assert r.returncode != 0, r.stderr
assert "no lease obtained" in r.stderr, r.stderr
assert not os.path.exists(envf), "script ran despite wrong offer"
os.unlink(script)
print("ok oa-dhcp wrong-offer declined (%.1fs)" % dt)

# Timeout: no server listening -> nonzero exit, bounded time.
t0 = time.time()
r = run_client(["-t", "1", "-T", "1"])
dt = time.time() - t0
assert r.returncode != 0, r.stderr
assert dt < 10, dt
assert "no lease obtained" in r.stderr, r.stderr
print("ok oa-dhcp timeout exit (%.1fs)" % dt)
print("ok oa-dhcp: protocol, script env, init-reboot, wrong-offer, timeout")
