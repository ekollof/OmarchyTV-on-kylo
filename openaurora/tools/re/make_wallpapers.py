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
import tempfile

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
# (filesrc ! h264parse ! omx_nvt_video_dec): 1920x1080 at the SOURCE's
# native frame rate (mostly 24fps), High@L4.0, yuv420p, all-intra
# (GOP 1) CRF 24 preset slow, no B-frames. Encoding choice
# measured on-TV 2026-12-17 (WP-INTRO addenda 2-3): the MFC
# pushes frames with unwritten DRAM bands (skipped/unfinished
# MB rows); all-intra at native fps drops ~35% of frames vs
# ~90% for GOP60 with fps=30 frame duplication (duplicated
# P-frames are all-skip). CRF was raised 36 -> 24 on 2026-12-18
# (owner: CRF36 grainy/artifacty; intra structure kept for the
# drop behaviour, quality bought with ~3-4x clip size). If the
# TV decoder ever wedges, the
# wp_intro watchdog bounds it to a still repaint after 25 s.
INTROS = [
    ("wp0", "last-horizon", "01-eyes-wide.mp4"),
    # Official Omarchy packages (omarchy-themes-intros) ship one intro
    # per theme under backgrounds/intros/; resolved from the local
    # install (/usr/share/omarchy/themes) when present.
    ("wp1", "tokyo-night", "0-liftoff.mp4"),
    ("wp2", "catppuccin", "1-totoro.mp4"),
    ("wp3", "gruvbox", "1-the-backwater.mp4"),
    ("wp4", "nord", "0-city-view.mp4"),
    ("wp5", "everforest", "1-tree-tops.mp4"),
]
OMARCHY_THEMES_DIR = os.environ.get("OMARCHY_THEMES_DIR", "/usr/share/omarchy/themes")


def intro_source(theme, name):
    installed = os.path.join(OMARCHY_THEMES_DIR, theme, "backgrounds", "intros", name)
    if os.path.exists(installed):
        return installed
    return os.path.join(SRC_DIR, theme, name)
# Upstream cumulus theme (pinned omarchytv 556a9d9, assets under
# launcher/app/src/main/assets/wallpapers/cumulus/, MIT (c) 2026
# Erik Johansson; see launcher/WALLPAPER-PROVENANCE.csv “cumulus”).
# Sources live in launcher/omarchy/wallpapers-cumulus/ (outside the
# scanned SRC_DIR so wp0/wp1 indices do not shift). wp6 ships a
# still (from its WebP); wp7..wp9 stills are extracted from their
# MP4 intros below. All four intros ship.
CUMULUS_DIR = os.path.join(ROOT, "launcher", "omarchy", "wallpapers-cumulus")
CUMULUS = [
    ("wp6", "01-cloud-town-path"),
    ("wp7", "02-cottage"),
    ("wp8", "03-airship"),
    ("wp9", "04-lighthouse"),
]


# Full display size: background() can then use the unscaled blit path.
# (blit_scaled of a half-size asset every frame cost 1.6-3.2 s/paint on
# the TV Mali and tripped the supervisor heartbeat at the logo menu.)
W, H = 1920, 1080
# Only the undimmed still is generated: ui_omarchy applies the
# 25%/50% wallpaper-dim levels at runtime (cached scratch copy),
# since pre-dimmed variants tripled the raw RGBA bundle size
# (each is 8.3 MB at full display size; the TV /buffer is 232 MB
# for both bundles). See ui_omarchy.c wp_dimmed().
DIMS = [0.0]


def write_oai1(path, img):
    rgba = img.convert("RGBA").tobytes()
    with open(path, "wb") as f:
        f.write(b"OAI1" + struct.pack("<II", img.width, img.height) + rgba)


def write_wallpaper(asset, img):
    """Center-crop to 16:9, resize to full display size, write the
    still plus both dim variants (same pipeline as wp0/wp1)."""
    img = img.convert("RGB")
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
        src = intro_source(theme, name)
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
            "-vf", "scale=1920:1080:flags=lanczos",
            "-c:v", "libx264", "-preset", "slow", "-profile:v", "high",
            "-level:v", "4.0", "-pix_fmt", "yuv420p", "-crf", "24",
            "-g", "1", "-keyint_min", "1", "-bf", "0", "-refs", "1",
            "-x264-params", "weightp=0", "-f", "h264", out,
        ], check=True)
        print(f"wrote {out}")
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
            "-vf", "scale=1920:1080:flags=lanczos",
            "-c:v", "libx264", "-preset", "slow", "-profile:v", "high",
            "-level:v", "4.0", "-pix_fmt", "yuv420p", "-crf", "24",
            "-g", "1", "-keyint_min", "1", "-bf", "0", "-refs", "1",
            "-x264-params", "weightp=0", "-f", "h264", out,
        ], check=True)
        print(f"wrote {out}")
    # Theme stills for wp2..wp5: the launcher snapshot only ships
    # wp0/wp1 stills, but the official omarchy-themes packages ship
    # one still per theme under backgrounds/ (same scene as the
    # intro clips above). Resolve from the local install like the
    # intros; without this those themes had no wallpaper at all.
    theme_stills = [
        ("wp2", "catppuccin", "1-totoro.webp"),
        ("wp3", "gruvbox", "1-the-backwater.jpg"),
        ("wp4", "nord", "0-city-view.webp"),
        ("wp5", "everforest", "1-tree-tops.webp"),
    ]
    for asset, theme, name in theme_stills:
        src = os.path.join(OMARCHY_THEMES_DIR, theme, "backgrounds", name)
        if not os.path.exists(src):
            src = os.path.join(SRC_DIR, theme, name)
        if not os.path.exists(src):
            sys.exit(f"missing theme still {theme}/{name} (looked in "
                     f"{OMARCHY_THEMES_DIR}/{theme}/backgrounds and {SRC_DIR})")
        write_wallpaper(asset, Image.open(src))
    # Cumulus alternate wallpapers wp7..wp9 ship only MP4s; extract a
    # representative still frame (t=2s) so picking them in the
    # wallpaper picker shows a picture after the intro, not blank.
    for asset, stem in CUMULUS:
        if asset == "wp6":
            continue
        src_mp4 = os.path.join(CUMULUS_DIR, f"{stem}.mp4")
        if not os.path.exists(src_mp4):
            sys.exit(f"missing cumulus intro {src_mp4}")
        if not shutil.which("ffmpeg"):
            sys.exit("ffmpeg required to extract cumulus stills")
        with tempfile.NamedTemporaryFile(suffix=".png", delete=False) as tf:
            frame_png = tf.name
        try:
            subprocess.run([
                "ffmpeg", "-hide_banner", "-loglevel", "error", "-y",
                "-ss", "2", "-i", src_mp4, "-frames:v", "1", frame_png,
            ], check=True)
            write_wallpaper(asset, Image.open(frame_png))
        finally:
            os.unlink(frame_png)


if __name__ == "__main__":
    main()
