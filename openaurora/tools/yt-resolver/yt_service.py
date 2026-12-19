#!/usr/bin/env python3
"""Host-side yt-dlp resolver for the TV (Cinemarchy @dhh37 source).

The TV cannot run yt-dlp (no Python; upstream armv7l is a zipapp
needing a system Python 3.14) and its busybox wget cannot do modern
TLS. This service runs on a LAN host that has yt-dlp + ffmpeg:

  GET /health          -> "ok"
  GET /list            -> TSV "id<TAB>title" lines for @dhh37
                          (yt-dlp --flat-playlist, cached 10 min)
  GET /play?id=<vid>   -> MPEG-TS stream. Playback is cache-first:
                          download+merge (<=720p H264/AAC) once, remux
                          to a TS file, then serve the file. A live
                          pipe sounded choppy on the TV (bursty
                          delivery starved the sync loop).

Run:  python3 yt_service.py [port]   (default 8780, binds 0.0.0.0)
TV side: widgets/dhh.lua fetches /list; Cinemarchy plays /play URLs
via oa-stream (TS demux), so no TV changes are needed for playback.
"""
import json
import os
import re
import subprocess
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

CHANNEL_URL = "https://www.youtube.com/@dhh37/videos"
PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 8780
CACHE_TTL = 600

_cache = {"at": 0.0, "body": b""}
_lock = threading.Lock()
_ID_RE = re.compile(r"^[A-Za-z0-9_-]{6,20}$")


def fetch_list():
    now = time.monotonic()
    with _lock:
        if _cache["body"] and now - _cache["at"] < CACHE_TTL:
            return _cache["body"]
    out = subprocess.run(
        ["yt-dlp", "--no-warnings", "--flat-playlist", "-J", CHANNEL_URL],
        capture_output=True, timeout=120, check=False)
    if out.returncode != 0:
        raise RuntimeError(f"yt-dlp list failed: {out.stderr.decode(errors='replace')[:200]}")
    data = json.loads(out.stdout.decode(errors="replace"))
    lines = []
    for e in data.get("entries") or []:
        vid = e.get("id") or ""
        title = (e.get("title") or "").replace("\t", " ").replace("\n", " ")
        if _ID_RE.match(vid):
            lines.append(f"{vid}\t{title[:80]}")
    body = ("\n".join(lines) + "\n").encode()
    with _lock:
        _cache["at"] = time.monotonic()
        _cache["body"] = body
    return body


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        print(f"{time.strftime('%H:%M:%S')} {self.address_string()} {fmt % args}",
              flush=True)

    def _send(self, code, ctype, body):
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        u = urlparse(self.path)
        if u.path == "/health":
            self._send(200, "text/plain", b"ok\n")
        elif u.path == "/list":
            try:
                self._send(200, "text/plain; charset=utf-8", fetch_list())
            except Exception as ex:
                self._send(502, "text/plain", f"list failed: {ex}\n".encode())
        elif u.path == "/play":
            vid = (parse_qs(u.query).get("id") or [""])[0]
            if not _ID_RE.match(vid):
                self._send(400, "text/plain", b"bad id\n")
                return
            self._play(vid)
        else:
            self._send(404, "text/plain", b"not found\n")

    def _play(self, vid):
        cache = os.environ.get("YT_CACHE_DIR", "/tmp/oa-yt-cache")
        os.makedirs(cache, exist_ok=True)
        ts = os.path.join(cache, vid + ".ts")
        if not (os.path.exists(ts) and os.path.getsize(ts) > 0):
            tmp = os.path.join(cache, f"{vid}.{os.getpid()}.mp4")
            tmpts = ts + ".part"
            watch = f"https://www.youtube.com/watch?v={vid}"
            # AVC only: the TV MFC decodes H.264; AV1/VP9 in TS remux
            # to nothing playable (verified: itag 398 AV1 -> bin_data).
            fmt = "bv*[height<=720][ext=mp4][vcodec^=avc1]+ba[ext=m4a]/best[ext=mp4]"
            try:
                r = subprocess.run(
                    ["yt-dlp", "-q", "--no-warnings", "-o", tmp,
                     "--merge-output-format", "mp4", "-f", fmt, watch],
                    capture_output=True, timeout=900)
                if r.returncode != 0 or not os.path.exists(tmp):
                    self._send(502, "text/plain",
                               b"download failed: " + r.stderr[:200] + b"\n")
                    return
                r = subprocess.run(
                    ["ffmpeg", "-y", "-v", "error", "-i", tmp, "-c", "copy",
                     "-f", "mpegts", tmpts],
                    capture_output=True, timeout=300)
                if r.returncode != 0 or not os.path.exists(tmpts):
                    self._send(502, "text/plain",
                               b"remux failed: " + r.stderr[:200] + b"\n")
                    return
            except subprocess.TimeoutExpired:
                self._send(504, "text/plain", b"prepare timed out\n")
                return
            finally:
                for p in (tmp,):
                    try:
                        os.unlink(p)
                    except OSError:
                        pass
            os.replace(tmpts, ts)
            # Prune oldest cache files beyond ~2 GB total.
            try:
                files = sorted(
                    (os.path.join(cache, f) for f in os.listdir(cache)
                     if f.endswith(".ts")),
                    key=os.path.getmtime)
                total = sum(os.path.getsize(p) for p in files)
                for p in files:
                    if total <= 2_000_000_000:
                        break
                    total -= os.path.getsize(p)
                    os.unlink(p)
            except OSError:
                pass
        size = os.path.getsize(ts)
        try:
            self.send_response(200)
            self.send_header("Content-Type", "video/mp2t")
            self.send_header("Content-Length", str(size))
            self.send_header("Cache-Control", "no-store")
            self.send_header("Connection", "close")
            self.end_headers()
            with open(ts, "rb") as fh:
                while True:
                    chunk = fh.read(65536)
                    if not chunk:
                        break
                    self.wfile.write(chunk)
        except (BrokenPipeError, ConnectionResetError):
            pass


if __name__ == "__main__":
    srv = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    print(f"yt-resolver on :{PORT}", flush=True)
    srv.serve_forever()
