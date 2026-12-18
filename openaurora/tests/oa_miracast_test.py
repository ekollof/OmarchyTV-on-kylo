#!/usr/bin/env python3
"""Host test for oa-miracast: RTSP/WFD handshake + RTP/TS ingest.

Starts the helper on loopback, drives a fake Miracast sink-source
handshake (OPTIONS/GET_PARAMETER/SET_PARAMETER/SETUP/PLAY), pushes
an MPEG-TS stream over RTP with ffmpeg (rtp_mpegts), tears down,
and verifies the captured TS probes as H.264.
Usage: oa_miracast_test.py PATH/oa-miracast
"""
import socket
import subprocess
import sys
import tempfile
import time

BIN = sys.argv[1]
RTSP_PORT = 17236
VPORT = 19000
APORT = 19002
CPORT_V = 19300
CPORT_A = 19302

out = tempfile.mktemp(prefix="oa-miracast-", suffix=".ts")
proc = subprocess.Popen(
    [BIN, "-p", str(RTSP_PORT), "-o", out, "-v", str(VPORT), "-a", str(APORT)],
    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
try:
    line = proc.stdout.readline()
    assert "READY" in line, line

    # Soft mDNS check: hosts with avahi owning 5353 answer first;
    # on the TV (no avahi) our responder answers. Skip if silent.
    try:
        import struct as _st
        mq = b"\x00\x00\x84\x00\x00\x01\x00\x00\x00\x00\x00\x00"
        for label in ("_wfd", "_tcp", "local"):
            mq += bytes([len(label)]) + label.encode()
        mq += b"\x00" + _st.pack(">HH", 12, 1)
        mu = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        mu.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        mu.bind(("0.0.0.0", 5353))
        mu.settimeout(2)
        mu.sendto(mq, ("127.0.0.1", 5353))
        try:
            data, _ = mu.recvfrom(2048)
            if b"TELEFUNKEN-TV" in data:
                print("ok oa-miracast mDNS PTR answer")
            else:
                print("skip oa-miracast mDNS (foreign responder on 5353)")
        except socket.timeout:
            print("skip oa-miracast mDNS (no responder on this host)")
        mu.close()
    except OSError as e:
        print("skip oa-miracast mDNS (%s)" % e)

    s = socket.create_connection(("127.0.0.1", RTSP_PORT), timeout=5)
    f = s.makefile("rb")

    def req(method, extra_headers="", body=None, cseq=[0]):
        cseq[0] += 1
        r = f"{method} rtsp://127.0.0.1:{RTSP_PORT}/ RTSP/1.0\r\n"
        r += f"CSeq: {cseq[0]}\r\n"
        r += extra_headers
        if body is not None:
            r += f"Content-Type: text/parameters\r\nContent-Length: {len(body)}\r\n"
        r += "\r\n"
        if body:
            r += body
        s.sendall(r.encode())
        # read status line + headers, then body by Content-Length
        status = f.readline().decode()
        assert status.startswith("RTSP/1.0 200"), (method, status)
        headers = {}
        while True:
            ln = f.readline().decode()
            if ln in ("\r\n", "\n", ""):
                break
            k, _, v = ln.partition(":")
            headers[k.strip().lower()] = v.strip()
        n = int(headers.get("content-length", "0"))
        body = f.read(n) if n else b""
        return headers, body

    req("OPTIONS")
    _, body = req("GET_PARAMETER", body="wfd_video_formats\r\n")
    assert b"wfd_video_formats" in body, body
    # Pipelined SET_PARAMETER + SETUP in a single TCP segment:
    # real senders (Android) do this; both must be dispatched.
    c1, c2 = 90, 91
    body1 = ("wfd_client_rtp_ports: RTP/AVP/UDP;unicast;"
             "client_port=%d-%d\r\n" % (CPORT_V, CPORT_V + 1))
    pipelined = (
        f"SET_PARAMETER rtsp://127.0.0.1:{RTSP_PORT}/ RTSP/1.0\r\n"
        f"CSeq: {c1}\r\nContent-Type: text/parameters\r\n"
        f"Content-Length: {len(body1)}\r\n\r\n{body1}"
        f"SETUP rtsp://127.0.0.1:{RTSP_PORT}/streamid=0 RTSP/1.0\r\n"
        f"CSeq: {c2}\r\nTransport: RTP/AVP;unicast;"
        f"client_port={CPORT_V}-{CPORT_V + 1}\r\n\r\n")
    s.sendall(pipelined.encode())

    def read_resp():
        status = f.readline().decode()
        assert status.startswith("RTSP/1.0 200"), status
        hdrs = {}
        while True:
            ln = f.readline().decode()
            if ln in ("\r\n", "\n", ""):
                break
            k, _, v = ln.partition(":")
            hdrs[k.strip().lower()] = v.strip()
        n = int(hdrs.get("content-length", "0"))
        if n:
            f.read(n)
        return hdrs

    read_resp()  # SET_PARAMETER
    headers = read_resp()  # SETUP
    assert "session" in headers, headers
    req("PLAY", extra_headers="Session: %s\r\n" % headers["session"].split(";")[0].strip())

    push = subprocess.Popen(
        ["ffmpeg", "-re", "-v", "error",
         "-f", "lavfi", "-i", "testsrc=size=640x360:rate=25",
         "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000",
         "-t", "6", "-c:v", "libx264", "-pix_fmt", "yuv420p",
         "-c:a", "aac", "-f", "rtp_mpegts",
         "rtp://127.0.0.1:%d?pkt_size=1316" % VPORT],
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    push.wait(timeout=30)
    time.sleep(1)
    req("TEARDOWN", extra_headers="Session: %s\r\n" % headers["session"].split(";")[0].strip())
    s.close()

    import os
    size = os.path.getsize(out)
    assert size > 10000, size
    probe = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0",
         "-show_entries", "stream=codec_name,width,height", "-of", "csv=p=0", out],
        capture_output=True, text=True)
    assert "h264,640,360" in probe.stdout, probe.stdout
    print("ok oa-miracast: handshake + RTP/TS ingest (%d bytes captured)" % size)
finally:
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
