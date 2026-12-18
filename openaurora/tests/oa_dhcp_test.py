#!/usr/bin/env python3
"""Host test for oa-dhcp FallbackServer: fake DHCP server on loopback.

Verifies DISCOVER->REQUEST->ACK against the real client binary with
unprivileged ports, script env contents, NAK restart, and timeout.
Usage: oa_dhcp_test.py PATH/oa-dhcp
"""
import socket
import struct
import subprocess
import sys
import threading
import time

CLIENT = sys.argv[1]
SPORT = 16767
CPORT = 16768
MAC = bytes([0x02, 0x00, 0x00, 0x00, 0x00, 0x01])

def ip_bytes(s):
    return socket.inet_aton(s)

def build_reply(pkt, msgtype, nak=False):
    xid = pkt[4:8]
    out = bytearray(300)
    out[0] = 2
    out[1] = 1
    out[2] = 6
    out[4:8] = xid
    if not nak:
        out[16:20] = ip_bytes("192.168.178.87")  # yiaddr
    out[20:24] = ip_bytes("192.168.178.1")  # siaddr
    out[28:34] = MAC
    out[236:240] = struct.pack(">I", 0x63825363)
    opts = b""
    opts += bytes([53, 1, msgtype])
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
    def __init__(self, nak_first=False):
        super().__init__(daemon=True)
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", SPORT))
        self.sock.settimeout(20)
        self.nak_first = nak_first
        self.seen = []

    def run(self):
        n_req = 0
        try:
            while True:
                pkt, addr = self.sock.recvfrom(2048)
                mt = opt_u8(pkt, 53)
                self.seen.append((mt, opt_ip(pkt, 50), opt_ip(pkt, 54)))
                if mt == 1:  # DISCOVER -> OFFER
                    self.sock.sendto(build_reply(pkt, 2), addr)
                elif mt == 3:  # REQUEST
                    n_req += 1
                    if self.nak_first and n_req == 1:
                        self.sock.sendto(build_reply(pkt, 6, nak=True), addr)
                    else:
                        self.sock.sendto(build_reply(pkt, 5), addr)
        except socket.timeout:
            pass

def run_client(extra):
    return subprocess.run(
        [CLIENT, "-i", "lo", "-m", "02:00:00:00:00:01",
         "-c", str(CPORT), "-S", str(SPORT), "-b", "127.0.0.1"] + extra,
        capture_output=True, text=True, timeout=30)

def check_ack_flow(nak_first, tag):
    srv = Server(nak_first=nak_first)
    srv.start()
    import os, tempfile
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
    r = run_client(["-r", "192.168.178.87", "-s", script])
    assert r.returncode == 0, (tag, r.returncode, r.stdout, r.stderr)
    assert "lease of 192.168.178.87 obtained, lease time 864000" in r.stderr, r.stderr
    env = open(envf).read()
    for want in ("ip=192.168.178.87", "subnet=255.255.255.0",
                 "router=192.168.178.1", "dns=192.168.178.1",
                 "lease=864000", "broadcast=192.168.178.255",
                 "serverid=192.168.178.1", "interface=lo"):
        assert want in env, (tag, want, env)
    types = [m for m, _, _ in srv.seen]
    assert types[0] == 1 and types[1] == 3, (tag, srv.seen)
    assert srv.seen[0][1] == "192.168.178.87", srv.seen  # requested-ip hint
    assert srv.seen[1][1] == "192.168.178.87", srv.seen  # request for offered
    assert srv.seen[1][2] == "192.168.178.1", srv.seen   # serverid echoed
    srv.sock.close()
    os.unlink(envf)
    os.unlink(script)
    print("ok oa-dhcp %s flow" % tag)

check_ack_flow(False, "discover/request/ack")
check_ack_flow(True, "NAK restart")

# Timeout: no server listening -> nonzero exit, bounded time.
t0 = time.time()
r = run_client(["-t", "1", "-T", "1"])
dt = time.time() - t0
assert r.returncode != 0, r.stderr
assert dt < 10, dt
assert "no lease obtained" in r.stderr, r.stderr
print("ok oa-dhcp timeout exit (%.1fs)" % dt)
print("ok oa-dhcp: protocol, script env, NAK restart, timeout")
