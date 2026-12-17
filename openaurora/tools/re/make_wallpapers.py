#!/usr/bin/env python3
"""Convert the snapshot WebP wallpapers to OAI1 RGBA assets the
ui_engine icon loader consumes (<ui.dir>/wp<N>.rgba, plus dimmed
variants wp<N>d1/wp<N>d2 for the 25%/50% wallpaper-dim settings,
matching the reference black-overlay dimming), and generate the
Annex-B H.264 wallpaper intro clip for each bundled animated
wallpaper (<ui.dir>/wp<N>intro.h264; the firmware GStreamer has no
usable MP4 demuxer, see WP-INTRO-VIDEO). Output is generated at
bundle-build time into openaurora/ui/ (gitignored artwork except the
font/intro assets); order MUST match the WALLPAPERS table in
ui_omarchy.c.
"""
import os
import shutil
import struct
import subprocess
import sys

from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
SRC_DIR = os.path.join(ROOT, "launcher", "omarchy", "wallpapers")
OUT_DIR = os.path.join(ROOT, "openaurora", "ui")
EXPECTED = [
    ("last-horizon", "eyes-wide"),
    ("tokyo-night", "liftoff-sunset"),
]
# Upstream wallpaperIntros (data.js) for the bundled animated wallpapers.
# The source MP4 is converted to the firmware's raw Annex-B H.264 pipeline
# (filesrc ! h264parse ! omx_nvt_video_dec): 1920x1080@30, High@L4.0,
# yuv420p, all-intra/no B-frames, matching the TV-verified geometry.
INTROS = [
    ("wp0", "last-horizon", "01-eyes-wide.mp4"),
]
# Themes without an upstream still in the snapshot (wp2..wp5) get a
# generated gradient still (palette mirrored from THEMES in
# ui_omarchy.c) used only as the intro-clip source; their standing
# wallpaper remains the procedural gradient in background(), so no
# .rgba assets are emitted for them (bundle space). wp1 gets its
# intro synthesized from its existing still the same way.
GENERATED = [
    # asset, theme, (bg, panel2, accent)
    ("wp2", "catppuccin", ((30, 30, 46), (49, 50, 68), (137, 180, 250))),
    ("wp3", "gruvbox", ((40, 40, 40), (60, 56, 54), (125, 174, 163))),
    ("wp4", "nord", ((46, 52, 64), (59, 66, 82), (129, 161, 193))),
    ("wp5", "everforest", ((45, 53, 59), (52, 63, 68), (127, 187, 179))),
]
INTRO_FRAMES = 127
# Upstream cumulus theme (pinned omarchytv 556a9d9, assets under
# launcher/app/src/main/assets/wallpapers/cumulus/, MIT (c) 2026
# Erik Johansson; see launcher/WALLPAPER-PROVENANCE.csv “cumulus”).
# Sources live in launcher/omarchy/wallpapers-cumulus/ (outside the
# scanned SRC_DIR so wp0/wp1 indices do not shift). Only the first
# wallpaper ships a still (wp6 + dims); all four intros ship.
CUMULUS_DIR = os.path.join(ROOT, "launcher", "omarchy", "wallpapers-cumulus")
CUMULUS = [
    ("wp6", "01-cloud-town-path"),
    ("wp7", "02-cottage"),
    ("wp8", "03-airship"),
    ("wp9", "04-lighthouse"),
]


def gradient_still(bg, panel2, accent):
    """Vertical bg->panel2 gradient with a soft accent glow at the
    top-right, mirroring the background() fallback wash."""
    sw, sh = W // 4, H // 4  # glow/gradient are smooth: render small, upscale
    img = Image.new("RGB", (sw, sh))
    px = img.load()
    cx, cy = sw * 0.82, sh * 0.18
    for y in range(sh):
        t = y / max(1, sh - 1)
        base = tuple(int(bg[i] + (panel2[i] - bg[i]) * t) for i in range(3))
        for x in range(sw):
            d2 = ((x - cx) / (sw * 0.45)) ** 2 + ((y - cy) / (sh * 0.45)) ** 2
            glow = max(0.0, 1.0 - d2) * 0.35
            px[x, y] = tuple(int(base[i] + (accent[i] - base[i]) * glow)
                             for i in range(3))
    return img.resize((W, H), Image.LANCZOS)


def make_intro(still_path, out):
    if not shutil.which("ffmpeg"):
        sys.exit("ffmpeg required to generate intro clip")
    vf = (
        "scale=2304:1296:flags=lanczos,"
        "zoompan=z='min(zoom+0.0012,1.4)':x='iw/2-(iw/zoom/2)':y='ih/2-(ih/zoom/2)'"
        f":d={INTRO_FRAMES}:s=1920x1080:fps=30,"
        "fade=in:st=0:d=0.5,fade=out:st=3.73:d=0.5,format=yuv420p"
    )
    subprocess.run([
        "ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
        "-loop", "1", "-i", still_path, "-an",
        "-vf", vf,
        "-frames:v", str(INTRO_FRAMES),
        "-c:v", "libx264", "-preset", "medium", "-profile:v", "high",
        "-level:v", "4.0", "-pix_fmt", "yuv420p", "-crf", "28",
        "-g", "1", "-keyint_min", "1", "-bf", "0", "-refs", "1",
        "-x264-params", "weightp=0", "-f", "h264", out,
    ], check=True)
    print(f"wrote {out}")
# Full display size: background() can then use the unscaled blit path.
# (blit_scaled of a half-size asset every frame cost 1.6-3.2 s/paint on
# the TV Mali and tripped the supervisor heartbeat at the logo menu.)
W, H = 1920, 1080
DIMS = [0.0, 0.25, 0.5]


def write_oai1(path, img):
    rgba = img.convert("RGBA").tobytes()
    with open(path, "wb") as f:
        f.write(b"OAI1" + struct.pack("<II", img.width, img.height) + rgba)


def main():
    found = []
    for theme in sorted(os.listdir(SRC_DIR)):
        tdir = os.path.join(SRC_DIR, theme)
        if not os.path.isdir(tdir):
            continue
        for name in sorted(os.listdir(tdir)):
            if name.endswith(".webp"):
                stem = name[:-5]
                stem = stem.split("-", 1)[1] if "-" in stem else stem
                found.append((theme, stem, os.path.join(tdir, name)))
    got = [(t, n) for t, n, _ in found]
    if got != EXPECTED:
        sys.exit(f"wallpaper scan {got} != expected {EXPECTED}; "
                 "update WALLPAPERS in ui_omarchy.c and EXPECTED here together")
    os.makedirs(OUT_DIR, exist_ok=True)
    for i, (_theme, _name, src) in enumerate(found):
        img = Image.open(src).convert("RGB")
        # center-crop to 16:9 then resize, like a cover background
        tw = img.width
        th = tw * H // W
        if th > img.height:
            th = img.height
            tw = th * W // H
        x0 = (img.width - tw) // 2
        y0 = (img.height - th) // 2
        img = img.crop((x0, y0, x0 + tw, y0 + th)).resize((W, H), Image.LANCZOS)
        for d_i, dim in enumerate(DIMS):
            if dim:
                img_d = img.point(lambda v, k=1.0 - dim: int(v * k))
            else:
                img_d = img
            suffix = "" if d_i == 0 else f"d{d_i}"
            out = os.path.join(OUT_DIR, f"wp{i}{suffix}.rgba")
            write_oai1(out, img_d)
            print(f"wrote {out} (dim {int(dim * 100)}%)")
    for asset, theme, name in INTROS:
        src = os.path.join(SRC_DIR, theme, name)
        out = os.path.join(OUT_DIR, f"{asset}intro.h264")
        if not os.path.exists(src):
            sys.exit(f"missing intro source {src}")
        if os.path.exists(out) and os.path.getmtime(out) >= os.path.getmtime(src):
            print(f"keep {out}")
            continue
        if not shutil.which("ffmpeg"):
            sys.exit("ffmpeg required to generate intro clip")
        subprocess.run([
            "ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
            "-i", src, "-an",
            "-vf", "scale=1920:1080:flags=lanczos,fps=30",
            "-c:v", "libx264", "-preset", "medium", "-profile:v", "high",
            "-level:v", "4.0", "-pix_fmt", "yuv420p", "-crf", "28",
            "-g", "1", "-keyint_min", "1", "-bf", "0", "-refs", "1",
            "-x264-params", "weightp=0", "-f", "h264", out,
        ], check=True)
        print(f"wrote {out}")
    # Synthesized intros for the remaining themes (wp1 from its
    # snapshot still, wp2..wp5 from generated gradient stills).
    import tempfile
    toc = {"tokyo-night": found[1][2]} if len(found) > 1 else {}
    stills = {}
    if "tokyo-night" in toc:
        p = os.path.join(OUT_DIR, "wp1.rgba")
        if os.path.exists(p):
            with open(p, "rb") as fh:
                hdr = fh.read(12)
                raw = fh.read()
            still = Image.frombytes("RGBA", (W, H), raw[: W * H * 4]).convert("RGB")
            tmp = os.path.join(OUT_DIR, "wp1intro-src.png")
            still.save(tmp)
            stills["wp1"] = tmp
    for asset, _theme, (bg, panel2, accent) in GENERATED:
        tmp = os.path.join(OUT_DIR, f"{asset}intro-src.png")
        gradient_still(bg, panel2, accent).save(tmp)
        stills[asset] = tmp
    for asset in sorted(stills):
        make_intro(stills[asset], os.path.join(OUT_DIR, f"{asset}intro.h264"))
        os.unlink(stills[asset])
    # Imported cumulus assets (wp6 still + dims, wp6..wp9 intros).
    for asset, stem in CUMULUS:
        if asset == "wp6":
            src = os.path.join(CUMULUS_DIR, f"{stem}.webp")
            if not os.path.exists(src):
                sys.exit(f"missing cumulus still {src}")
            img = Image.open(src).convert("RGB")
            tw = img.width
            th = tw * H // W
            if th > img.height:
                th = img.height
                tw = th * W // H
            x0 = (img.width - tw) // 2
            y0 = (img.height - th) // 2
            img = img.crop((x0, y0, x0 + tw, y0 + th)).resize((W, H), Image.LANCZOS)
            for d_i, dim in enumerate(DIMS):
                img_d = img.point(lambda v, k=1.0 - dim: int(v * k)) if dim else img
                suffix = "" if d_i == 0 else f"d{d_i}"
                out = os.path.join(OUT_DIR, f"{asset}{suffix}.rgba")
                write_oai1(out, img_d)
                print(f"wrote {out} (dim {int(dim * 100)}%)")
        src_mp4 = os.path.join(CUMULUS_DIR, f"{stem}.mp4")
        out = os.path.join(OUT_DIR, f"{asset}intro.h264")
        if not os.path.exists(src_mp4):
            sys.exit(f"missing cumulus intro {src_mp4}")
        if os.path.exists(out) and os.path.getmtime(out) >= os.path.getmtime(src_mp4):
            print(f"keep {out}")
            continue
        if not shutil.which("ffmpeg"):
            sys.exit("ffmpeg required to generate intro clip")
        subprocess.run([
            "ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
            "-i", src_mp4, "-an",
            "-vf", "scale=1920:1080:flags=lanczos,fps=30",
            "-c:v", "libx264", "-preset", "medium", "-profile:v", "high",
            "-level:v", "4.0", "-pix_fmt", "yuv420p", "-crf", "28",
            "-g", "1", "-keyint_min", "1", "-bf", "0", "-refs", "1",
            "-x264-params", "weightp=0", "-f", "h264", out,
        ], check=True)
        print(f"wrote {out}")


if __name__ == "__main__":
    main()
