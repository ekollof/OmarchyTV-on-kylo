#!/usr/bin/env python3
"""Record a video of a TV OSD layer from the framebuffer over ssh.

Companion to tvshot.py: instead of one still, grab the pan-selected
frame (one 1920x1080 frame, not the whole double-buffered layer) at a
target rate for a duration, save timestamped PNGs, and encode an MP4
with real inter-frame timing (ffmpeg concat demuxer). Built for
takeover acceptance runs where a moment (volume overlay, menu,
transition) is easy to miss with stills: run it across the action
and scrub the video afterwards.

    tools/tvrec.py --duration 20 --fps 4 --out /tmp/opencode/rec1
    tools/tvrec.py --layer 0 --max-frames 30 --out /tmp/opencode/rec2

Outputs in the --out directory: fNNNN.png frames, index.json
(per-frame timestamp / pan / blank flag), and rec.mp4 when ffmpeg is
available. Exit code 2 if every frame was blank. Raw 32bpp OSD bytes
are BGRA (see tvshot.py); saved PNGs are ordinary RGB.
"""
import argparse
import json
import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
TV_HOST = os.environ.get("TV_HOST", "192.168.178.87")
TV_KEY = os.environ.get("TV_KEY", os.path.expanduser("~/.ssh/id_ed25519"))

FRAME_H = {
    "OSD_NORMAL1": 1080,
    "OSD_NORMAL2": 1080,
    "OSD_NORMAL3": 720,
    "OSD_CURSOR1": 256,
    "OSD_CURSOR2": 32,
}
BLOCK = 4096
FORMATS = {16: ("RGB", "BGR;16"), 32: ("RGBA", "BGRA")}


def ssh(cmd, binary=False):
    args = [
        "/usr/bin/ssh", "-F", "/dev/null", "-T", "-i", TV_KEY,
        "-o", "IdentitiesOnly=yes", "-o", "StrictHostKeyChecking=no",
        "-o", "UserKnownHostsFile=/dev/null", "-o", "BatchMode=yes",
        "-o", "ControlMaster=no", "-o", "ControlPath=none",
        f"root@{TV_HOST}", cmd,
    ]
    r = subprocess.run(args, capture_output=True)
    if r.returncode != 0:
        sys.exit(f"ssh failed: {r.stderr.decode(errors='replace').strip()}")
    return r.stdout if binary else r.stdout.decode(errors="replace")


def sysfs(layer, name):
    out = ssh(f"cat /sys/class/graphics/fb{layer}/{name} 2>/dev/null").strip()
    if not out:
        sys.exit(f"cannot read /sys/class/graphics/fb{layer}/{name}")
    return out


def grab_frame(layer, frame_blocks, stride):
    """One pan-selected frame: 'PAN=<yoffset>' line, then raw pixels."""
    cmd = (
        f"Y=$(cut -d, -f2 /sys/class/graphics/fb{layer}/pan 2>/dev/null); "
        f"echo PAN=${{Y:-0}}; "
        f"dd if=/dev/fb{layer} bs={BLOCK} "
        f"skip=$(( ${{Y:-0}} * {stride} / {BLOCK} )) "
        f"count={frame_blocks} 2>/dev/null"
    )
    raw = ssh(cmd, binary=True)
    head, sep, pixels = raw.partition(b"\n")
    if not sep or not head.startswith(b"PAN="):
        sys.exit(f"unexpected grab reply: {head[:40]!r}")
    try:
        yoffset = int(head[4:])
    except ValueError:
        sys.exit(f"bad pan value: {head!r}")
    return yoffset, pixels


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--layer", type=int, default=1, help="framebuffer index (default 1)")
    ap.add_argument("--duration", type=float, default=10.0, help="seconds to record (default 10)")
    ap.add_argument("--fps", type=float, default=4.0, help="target grab rate (default 4)")
    ap.add_argument("--max-frames", type=int, default=0, help="stop after N frames (default: duration)")
    ap.add_argument("--out", default="/tmp/opencode/tvrec", help="output directory")
    ap.add_argument("--no-encode", action="store_true", help="PNGs + index only, no MP4")
    ap.add_argument("--no-wake", action="store_true", help="skip WoL / port probe")
    args = ap.parse_args()

    if not args.no_wake:
        subprocess.run([sys.executable, os.path.join(HERE, "ensure_awake.py"),
                        "--host", TV_HOST, "--quiet"], check=False)

    name = sysfs(args.layer, "name")
    w, h = (int(x) for x in sysfs(args.layer, "virtual_size").split(","))
    bpp = int(sysfs(args.layer, "bits_per_pixel"))
    if bpp not in FORMATS:
        sys.exit(f"unsupported bpp {bpp}")
    fh = FRAME_H.get(name, h)
    stride = w * bpp // 8
    frame_bytes = fh * stride
    if frame_bytes % BLOCK:
        sys.exit(f"frame size {frame_bytes} not a multiple of dd block {BLOCK}; "
                 "use tvshot.py for this layer")
    frame_blocks = frame_bytes // BLOCK
    mode, rawmode = FORMATS[bpp]

    try:
        from PIL import Image
    except ImportError:
        sys.exit("Pillow not installed (pip install pillow)")

    os.makedirs(args.out, exist_ok=True)
    interval = 1.0 / args.fps if args.fps > 0 else 0.0
    start = time.monotonic()
    index = []
    seq = 0
    while True:
        t0 = time.monotonic()
        if args.max_frames and seq >= args.max_frames:
            break
        if not args.max_frames and t0 - start >= args.duration:
            break
        yoffset, pixels = grab_frame(args.layer, frame_blocks, stride)
        if len(pixels) < frame_bytes:
            sys.exit(f"short read on frame {seq}: {len(pixels)} < {frame_bytes}")
        pixels = pixels[:frame_bytes]
        img = Image.frombytes(mode, (w, fh), pixels, "raw", rawmode).convert("RGB")
        fname = f"f{seq:04d}.png"
        img.save(os.path.join(args.out, fname))
        extrema = img.getextrema()
        entry = {
            "file": fname,
            "t": round(t0 - start, 3),
            "pan_frame": yoffset // fh,
            "blank": all(lo == hi for lo, hi in extrema),
            "extrema": extrema,
        }
        index.append(entry)
        print(f"[{entry['t']:6.2f}s] {fname} pan={entry['pan_frame']} "
              f"{'BLANK' if entry['blank'] else 'ok'}", flush=True)
        seq += 1
        delay = interval - (time.monotonic() - t0)
        if delay > 0:
            time.sleep(delay)

    elapsed = time.monotonic() - start
    with open(os.path.join(args.out, "index.json"), "w") as f:
        json.dump({"layer": args.layer, "name": name, "w": w, "frame_h": fh,
                   "target_fps": args.fps, "elapsed_s": round(elapsed, 3),
                   "frames": index}, f, indent=1)
    nblank = sum(1 for e in index if e["blank"])
    print(f"recorded {len(index)} frames in {elapsed:.1f}s "
          f"({len(index) / elapsed:.1f} fps effective), {nblank} blank")
    if not index or nblank == len(index):
        sys.exit(2)

    if not args.no_encode:
        list_path = os.path.join(args.out, "concat.txt")
        with open(list_path, "w") as f:
            for i, e in enumerate(index):
                dur = (index[i + 1]["t"] - e["t"]) if i + 1 < len(index) else interval
                f.write(f"file '{e['file']}'\nduration {max(dur, 0.001):.3f}\n")
            if index:
                f.write(f"file '{index[-1]['file']}'\n")  # last frame repeats per demuxer rules
        mp4 = os.path.join(args.out, "rec.mp4")
        r = subprocess.run(
            ["ffmpeg", "-y", "-v", "error", "-f", "concat", "-safe", "0",
             "-i", list_path, "-fps_mode", "vfr", "-pix_fmt", "yuv420p", mp4],
            capture_output=True, text=True)
        if r.returncode == 0:
            print(f"video: {mp4}")
        else:
            print(f"ffmpeg failed ({r.returncode}); PNGs + index.json kept\n{r.stderr.strip()}")


if __name__ == "__main__":
    main()
