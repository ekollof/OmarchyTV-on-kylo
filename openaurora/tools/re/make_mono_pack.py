#!/usr/bin/env python3
"""Rasterize CaskaydiaMono into the vendor EF41 bitmap-font pack format
that openaurora's font_bitmap/font_text loader consumes.

The reference web app sets CaskaydiaMono as its base font; the vendor
telefunken18 pack is proportional (measured: font 10 advances span
0..28). This generates a standalone 3-record pack (small/body/title
pixel sizes matched to vendor font heights 24/34/50) with uniform
advance for every glyph. Point ui_omarchy at it with:

    ui.omarchy.font_index = ui/mono_font_index.txt
    ui.omarchy.font_pack  = ui/mono_font.bin
    ui.omarchy.font = 1  (body)   ui.omarchy.title_font = 2
    ui.omarchy.small_font = 0

Format (common/font_bitmap.c oa_bitmap_font_open):
  "EF41" be32 pixel_bytes, coverage bytes,
  "UTF" be16 key_count, keys (be32 packed-UTF8, strictly ascending),
  "DIM" be16 glyph_count (= key_count + 95),
  metrics (glyph_count * 9: int8 top,left,bottom,right,advance +
  be32 coverage offset), then 9 extreme bytes.
Glyphs 0..94 are ASCII 32..126; glyph 95+i is keys[i].
Coverage is one alpha byte per pixel, row-major over (right-left) x
(bottom-top). Extremes: [min_top, min_left, max_bottom, max_adv,
max_adv, 0, 0, 0, 0] (height = e2-e0, x_offset = -e1 in the loader).
"""
import argparse
import struct
import sys

from PIL import Image, ImageDraw, ImageFont

EXTRA_CPS = (
    list(range(0xA0, 0x100))
    + [0x2013, 0x2014, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2026,
       0x2030, 0x203A, 0x20AC, 0x2190, 0x2191, 0x2192, 0x2193, 0x25B6,
       0x25C0, 0x25CF, 0x2713]
)


def s8(v):
    if not -128 <= v <= 127:
        raise ValueError(f"metric {v} outside int8")
    return v & 0xFF


def rasterize(font, ch, cell):
    asc, desc = font.getmetrics()
    pad = 16
    w = max(cell * 3, 64)
    h = asc + desc + 2 * pad
    img = Image.new("L", (w, h), 0)
    d = ImageDraw.Draw(img)
    d.text((pad, pad), ch, font=font, fill=255, anchor="la")
    bbox = img.getbbox()
    if bbox is None:
        return (0, 0, 0, 0, cell, b"")
    x0, y0, x1, y1 = bbox
    cov = img.crop(bbox).tobytes()
    return (y0 - pad, x0 - pad, y1 - pad, x1 - pad, cell, cov)


def build_record(ttf_path, size, cmap):
    font = ImageFont.truetype(ttf_path, size)
    cell = round(font.getlength("M"))
    if cell < 1 or cell > 127:
        raise ValueError(f"cell advance {cell} outside int8")
    for probe in ("iW .8"):
        for ch in probe:
            if round(font.getlength(ch)) != cell:
                raise ValueError(f"font not monospace at size {size}: {ch!r}")

    glyphs = []  # (top,left,bottom,right,advance,coverage)
    for cp in range(32, 127):
        glyphs.append(rasterize(font, chr(cp), cell))

    keys = []
    extra = []
    for cp in EXTRA_CPS:
        if cp not in cmap:
            continue
        g = rasterize(font, chr(cp), cell)
        if g[5] == b"" and cp != 0xA0:
            continue  # blank render for a mapped cp: likely .notdef-less gap
        key = int.from_bytes(chr(cp).encode("utf-8"), "big")
        keys.append(key)
        extra.append(g)
    order = sorted(range(len(keys)), key=lambda i: keys[i])
    keys = [keys[i] for i in order]
    glyphs.extend(extra[i] for i in order)

    pixels = bytearray()
    metrics = bytearray()
    min_top, min_left, max_bottom = 0, 0, 0
    for top, left, bottom, right, adv, cov in glyphs:
        metrics += bytes([s8(top), s8(left), s8(bottom), s8(right), s8(adv)])
        metrics += struct.pack(">I", len(pixels))
        pixels += cov
        min_top = min(min_top, top)
        min_left = min(min_left, left)
        max_bottom = max(max_bottom, bottom)
    extremes = bytes([s8(min_top), s8(min_left), s8(max_bottom),
                      s8(cell), s8(cell), 0, 0, 0, 0])
    out = bytearray()
    out += b"EF41" + struct.pack(">I", len(pixels)) + pixels
    out += b"UTF" + struct.pack(">H", len(keys))
    for k in keys:
        out += struct.pack(">I", k)
    out += b"DIM" + struct.pack(">H", len(glyphs))
    out += metrics + extremes
    return bytes(out)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--ttf", default="launcher/omarchy/fonts/caskaydia_mono_regular.ttf")
    ap.add_argument("--sizes", default="20,28,42",
                    help="small,body,title TTF pixel sizes (default 20,28,42)")
    ap.add_argument("--out-index", default="openaurora/ui/mono_font_index.txt")
    ap.add_argument("--out-bin", default="openaurora/ui/mono_font.bin")
    args = ap.parse_args()

    try:
        from fontTools.ttLib import TTFont
    except ImportError:
        sys.exit("fontTools required (pip install fonttools)")
    cmap = TTFont(args.ttf).getBestCmap()

    sizes = [int(s) for s in args.sizes.split(",")]
    if len(sizes) != 3:
        sys.exit("--sizes needs exactly 3 values (small,body,title)")
    records = [build_record(args.ttf, s, cmap) for s in sizes]
    with open(args.out_bin, "wb") as f:
        for r in records:
            f.write(r)
    with open(args.out_index, "w") as f:
        f.write(f"{len(records)}\n")
        for r in records:
            f.write(f"{len(r)}\n")
    print(f"wrote {len(records)} records sizes={sizes} "
          f"total={sum(len(r) for r in records)} bytes")


if __name__ == "__main__":
    main()
