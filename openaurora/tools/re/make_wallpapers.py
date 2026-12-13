#!/usr/bin/env python3
"""Convert the snapshot WebP wallpapers to OAI1 RGBA assets the
ui_engine icon loader consumes (<ui.dir>/wp<N>.rgba, plus dimmed
variants wp<N>d1/wp<N>d2 for the 25%/50% wallpaper-dim settings,
matching the reference black-overlay dimming). Output is generated
at bundle-build time into openaurora/ui/ (gitignored artwork);
order MUST match the WALLPAPERS table in ui_omarchy.c.
"""
import os
import struct
import sys

from PIL import Image

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
SRC_DIR = os.path.join(ROOT, "launcher", "omarchy", "wallpapers")
OUT_DIR = os.path.join(ROOT, "openaurora", "ui")
EXPECTED = [
    ("last-horizon", "eyes-wide"),
    ("tokyo-night", "liftoff-sunset"),
]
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


if __name__ == "__main__":
    main()
