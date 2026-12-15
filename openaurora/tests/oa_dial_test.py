#!/usr/bin/env python3
"""Host test for oa-dial: DIAL HTTP/SSDP + control-socket key bridge.

Usage: oa-dial-test.py /path/to/oa-dial [workdir]
Starts a fake openaurora control socket, runs oa-dial on ephemeral ports,
and checks dd.xml, POST /apps/SmartCenter remote keys (real vk mapping),
tvstate/browserseturl acks, error paths, SSDP discovery and clean SIGTERM.
"""
import http.client
import os
import signal
import socket
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
VK = os.path.abspath(os.path.join(HERE, "../../artifacts/protocol/vk_keymapping_db.xml"))


def free_ports(n):
    socks = []
    ports = []
    for _ in range(n):
        s = socket.socket()
        s.bind(("127.0.0.1", 0))
        ports.append(s.getsockname()[1])
        socks.append(s)
    for s in socks:
        s.close()
    return ports


class ControlServer(threading.Thread):
    def __init__(self, path):
        super().__init__(daemon=True)
        self.path = path
        self.commands = []
        self.lock = threading.Lock()
        self.stop = False
        try:
            os.unlink(path)
        except FileNotFoundError:
            pass
        self.srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.srv.bind(path)
        self.srv.listen(16)
        self.srv.settimeout(0.2)

    def run(self):
        while not self.stop:
            try:
                c, _ = self.srv.accept()
            except socket.timeout:
                continue
            except OSError:
                break
            with c:
                data = b""
                while not data.endswith(b"\n"):
                    chunk = c.recv(256)
                    if not chunk:
                        break
                    data += chunk
                line = data.decode().strip()
                with self.lock:
                    self.commands.append(line)
                c.sendall(b"ok\n")

    def close(self):
        self.stop = True
        try:
            self.srv.close()
        except OSError:
            pass
        self.join(timeout=2)
        try:
            os.unlink(self.path)
        except FileNotFoundError:
            pass

    def take(self):
        with self.lock:
            out = list(self.commands)
            self.commands.clear()
            return out


def http_req(port, method, path, body=None, headers=None):
    conn = http.client.HTTPConnection("127.0.0.1", port, timeout=5)
    hdrs = headers or {}
    if body is not None:
        hdrs.setdefault("Content-Type", "text/plain; charset=ISO-8859-1")
    conn.request(method, path, body=body, headers=hdrs)
    resp = conn.getresponse()
    data = resp.read()
    h = dict(resp.getheaders())
    conn.close()
    return resp.status, h, data


def main():
    binary = sys.argv[1]
    workdir = sys.argv[2] if len(sys.argv) > 2 else "/tmp/opencode/oa-dial-test"
    os.makedirs(workdir, exist_ok=True)
    sock_path = os.path.join(workdir, "control.sock")
    ctrl = ControlServer(sock_path)
    ctrl.start()
    dd_port, app_port, ssdp_port = free_ports(3)
    logpath = os.path.join(workdir, "dial.log")
    log = open(logpath, "wb")
    proc = subprocess.Popen(
        [binary, "--sock", sock_path, "--keymap", VK, "--ip", "127.0.0.1",
         "--bind", "127.0.0.1", "--dd-port", str(dd_port),
         "--app-port", str(app_port), "--ssdp-port", str(ssdp_port)],
        stdout=log, stderr=subprocess.STDOUT)
    failures = []

    def check(name, cond, extra=""):
        print(("ok  " if cond else "FAIL") + f" {name} {extra}")
        if not cond:
            failures.append(name)

    try:
        # wait for dd.xml listener
        ready = False
        for _ in range(100):
            try:
                st, _, _ = http_req(dd_port, "GET", "/dd.xml")
                if st == 200:
                    ready = True
                    break
            except OSError:
                time.sleep(0.05)
        check("oa-dial listening", ready)
        if not ready:
            return 1

        st, hdrs, body = http_req(dd_port, "GET", "/dd.xml")
        text = body.decode("utf-8", "replace")
        check("dd.xml 200", st == 200, f"status={st}")
        check("dd.xml Application-URL header",
              hdrs.get("Application-URL", "") ==
              f"http://127.0.0.1:{app_port}/apps/", hdrs.get("Application-URL"))
        check("dd.xml DIAL device/service",
              "urn:dial-multiscreen-org:device:dial:1" in text and
              "urn:dial-multiscreen-org:service:dial:1" in text and
              "<controlURL>/apps</controlURL>" in text and
              "TELEFUNKEN" in text)

        def post_key(code, expect_rc):
            ctrl.take()
            st, _, data = http_req(
                app_port, "POST", "/apps/SmartCenter",
                f"<remote><key code='{code}'/></remote>")
            got = ctrl.take()
            check(f"remote key {code} -> rc {expect_rc}",
                  st == 201 and data == b"ok\n" and
                  got == [f"emit-key {expect_rc}",
                          f"emit-key {expect_rc} release"],
                  f"st={st} cmds={got}")

        for vk, rc in ((1048, 48), (1053, 53), (1056, 56), (1010, 10),
                       (1019, 19), (1020, 20), (1021, 21), (1022, 22),
                       (1032, 32), (1033, 33), (1064, 39), (1045, 241),
                       (1000, 0), (1005, 5), (1009, 9)):
            post_key(vk, rc)

        # Multiple keys in one POST map in order.
        ctrl.take()
        st, _, _ = http_req(
            app_port, "POST", "/apps/SmartCenter",
            "<remote><key code='1022'/><key code='1032'/></remote>")
        got = ctrl.take()
        check("remote multi-key order",
              st == 201 and got == ["emit-key 22", "emit-key 22 release",
                                    "emit-key 32", "emit-key 32 release"],
              f"st={st} cmds={got}")

        # Unsupported virtual key is accepted but emits nothing.
        ctrl.take()
        st, _, _ = http_req(app_port, "POST", "/apps/SmartCenter",
                            "<remote><key code='1011'/></remote>")
        check("unsupported key acked",
              st == 201 and ctrl.take() == [], f"st={st}")

        for name, payload in (
                ("tvstate", "<command>tvstate</command>"),
                ("browserseturl", "<browserseturl><load url='http://x/' "
                                  "page='RC'/></browserseturl>"),
                ("launch", "<launch><appname>YouTube</appname></launch>")):
            ctrl.take()
            st, _, _ = http_req(app_port, "POST", "/apps/SmartCenter", payload)
            check(f"{name} 201 no key", st == 201 and ctrl.take() == [],
                  f"st={st}")

        st, _, _ = http_req(app_port, "POST", "/apps/SmartCenter",
                            "<remote><notakey/></remote>")
        check("malformed remote 400", st == 400, f"st={st}")
        st, _, _ = http_req(app_port, "POST", "/apps/SmartCenter", "<weird/>")
        check("unknown payload 400", st == 400, f"st={st}")
        st, _, _ = http_req(app_port, "POST", "/apps/SmartCenter", "")
        check("empty body 400", st == 400, f"st={st}")
        st, _, _ = http_req(app_port, "GET", "/nope")
        check("unknown path 404", st == 404, f"st={st}")
        st, _, _ = http_req(app_port, "GET", "/apps/SmartCenter")
        check("GET app info 200 idle",
              st == 200 and b"<name>SmartCenter</name>" in
              http_req(app_port, "GET", "/apps/SmartCenter")[2])

        # SSDP M-SEARCH unicast reply to source.
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(3)
        try:
            msg = ("M-SEARCH * HTTP/1.1\r\n"
                   "HOST: 239.255.255.250:1900\r\n"
                   "MAN: \"ssdp:discover\"\r\n"
                   "MX: 1\r\n"
                   "ST: urn:dial-multiscreen-org:service:dial:1\r\n\r\n")
            s.sendto(msg.encode(), ("127.0.0.1", ssdp_port))
            data, _ = s.recvfrom(2048)
            reply = data.decode("utf-8", "replace")
        except OSError as e:
            reply = f"error {e}"
        finally:
            s.close()
        check("SSDP M-SEARCH 200 + LOCATION",
              "HTTP/1.1 200 OK" in reply and
              f"LOCATION: http://127.0.0.1:{dd_port}/dd.xml" in reply and
              "urn:dial-multiscreen-org:service:dial:1" in reply, reply[:120])
    finally:
        try:
            st, _, _ = http_req(dd_port, "GET", "/dd.xml")
        except OSError:
            pass
        proc.send_signal(signal.SIGTERM)
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5)
        log.close()
        ctrl.close()

    check("clean SIGTERM exit rc=0", proc.returncode == 0,
          f"rc={proc.returncode}")
    if failures:
        print("--- oa-dial log ---")
        print(open(logpath).read().strip())
        print(f"FAILED: {failures}")
        return 1
    print("ALL OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
