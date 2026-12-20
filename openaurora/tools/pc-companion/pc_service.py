#!/usr/bin/env python3
"""omarchy-pc companion: serve the owner's media folders to the TV.

Endpoints (plain HTTP on the LAN, port 8781):
  GET /health                     -> "ok"
  GET /list?path=<rel>            -> TSV: "#\t<path>" header, then
                                     "D\t<name>\t<relpath>" dirs and
                                     "F\t<name>\t<relpath>\t<kind>\t<size>"
                                     files under ~/Videos, ~/Music,
                                     ~/Pictures, ~/Downloads (path=""
                                     lists the roots as dirs).
  GET /play/<relpath>             -> the file remuxed to MPEG-TS on
                                     the fly (ffmpeg stream copy),
                                     for oa-player's TS demuxer.
  GET /remux?url=<encoded http(s)> -> remote file remuxed to TS
                                     the same way (demo movies).

Paths are confined to the roots (realpath prefix check). No
auth: trusted LAN only, like the yt-dlp resolver service.
"""
import os
import subprocess
import sys
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, quote, unquote, urlparse

PORT = int(os.environ.get("PC_PORT", "8781"))
HOME = os.path.expanduser("~")
ROOT_NAMES = ["Videos", "Music", "Pictures", "Downloads"]
ROOTS = [os.path.join(HOME, n) for n in ROOT_NAMES]

VIDEO_EXT = {".mp4", ".mkv", ".webm", ".mov", ".ts", ".m4v", ".avi"}
AUDIO_EXT = {".mp3", ".flac", ".ogg", ".m4a", ".wav", ".opus"}
IMAGE_EXT = {".jpg", ".jpeg", ".png", ".webp", ".gif", ".bmp"}
MAX_ENTRIES = 500


def kind_of(name):
    ext = os.path.splitext(name)[1].lower()
    if ext in VIDEO_EXT:
        return "video"
    if ext in AUDIO_EXT:
        return "audio"
    if ext in IMAGE_EXT:
        return "image"
    return "file"


def resolve(rel):
    """Map a companion-relative path to a real path under a root."""
    rel = unquote(rel or "").strip("/")
    if not rel:
        return None, ""
    cand = os.path.realpath(os.path.join(HOME, rel))
    for root in ROOTS:
        rroot = os.path.realpath(root)
        if cand == rroot or cand.startswith(rroot + os.sep):
            return cand, os.path.relpath(cand, HOME)
    return None, rel


def list_tsv(rel):
    lines = []
    if not rel:
        lines.append("#\t")
        for name in ROOT_NAMES:
            if os.path.isdir(os.path.join(HOME, name)):
                lines.append("D\t%s\t%s" % (name, name))
        return "\n".join(lines) + "\n"
    full, rel_norm = resolve(rel)
    if full is None or not os.path.isdir(full):
        return "#\t%s\nE\tbad path\n" % rel
    lines.append("#\t%s" % rel_norm)
    try:
        names = sorted(os.listdir(full))
    except OSError as e:
        lines.append("E\t%s" % e)
        return "\n".join(lines) + "\n"
    count = 0
    for name in names:
        if name.startswith("."):
            continue
        p = os.path.join(full, name)
        r = os.path.relpath(p, HOME)
        if os.path.isdir(p):
            lines.append("D\t%s\t%s" % (name, r))
        elif os.path.isfile(p):
            try:
                size = os.path.getsize(p)
            except OSError:
                continue
            lines.append("F\t%s\t%s\t%s\t%d" % (name, r, kind_of(name), size))
        count += 1
        if count >= MAX_ENTRIES:
            break
    return "\n".join(lines) + "\n"


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, fmt, *args):
        sys.stderr.write("pc-companion: %s\n" % (fmt % args))

    def _send(self, code, body, ctype="text/plain; charset=utf-8"):
        data = body.encode("utf-8", "replace")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def _stream_remux(self, src):
        cmd = ["ffmpeg", "-hide_banner", "-loglevel", "error", "-i", src,
               "-map", "0:v:0", "-map", "0:a:0?", "-c", "copy",
               "-f", "mpegts", "-"]
        try:
            proc = subprocess.Popen(cmd, stdout=subprocess.PIPE,
                                    stderr=subprocess.DEVNULL)
        except OSError:
            self._send(502, "ffmpeg unavailable\n")
            return
        self.send_response(200)
        self.send_header("Content-Type", "video/mp2t")
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            while True:
                chunk = proc.stdout.read(65536)
                if not chunk:
                    break
                self.wfile.write(chunk)
                self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError):
            pass
        finally:
            try:
                proc.stdout.close()
            except Exception:
                pass
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except Exception:
                proc.kill()

    def do_GET(self):
        u = urlparse(self.path)
        if u.path == "/health":
            self._send(200, "ok\n")
            return
        if u.path == "/list":
            rel = parse_qs(u.query).get("path", [""])[0]
            self._send(200, list_tsv(rel), "text/plain; charset=utf-8")
            return
        if u.path.startswith("/play/"):
            full, _ = resolve(u.path[len("/play/"):])
            if full is None or not os.path.isfile(full):
                self._send(404, "not found\n")
                return
            self._stream_remux(full)
            return
        if u.path == "/remux":
            url = parse_qs(u.query).get("url", [""])[0]
            if not (url.startswith("http://") or url.startswith("https://")):
                self._send(400, "bad url\n")
                return
            self._stream_remux(url)
            return
        self._send(404, "not found\n")


def main():
    srv = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    srv.daemon_threads = True
    sys.stderr.write("pc-companion: listening on %d roots=%s\n"
                     % (PORT, ",".join(ROOTS)))
    srv.serve_forever()


if __name__ == "__main__":
    main()
