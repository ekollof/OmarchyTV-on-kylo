#!/usr/bin/env python3
"""Map R_ARM_CALL msleep/msleep_interruptible reloc sites in a .ko to
their enclosing functions (nm -S + readelf -rW output files as input).

Usage: map_msleep_sites.py NM_FILE REL_FILE
Prints one line per msleep site: offset, enclosing function (+size),
plus all msleep_interruptible sites (PLT-stub donors for runtime use).
"""
import sys
from bisect import bisect_right

nm_path, rel_path = sys.argv[1], sys.argv[2]
syms = []
for line in open(nm_path):
    parts = line.split()
    if len(parts) < 4:
        continue
    try:
        val = int(parts[0], 16)
        size = int(parts[1], 16)
    except ValueError:
        continue
    syms.append((val, size, parts[3]))
syms.sort()
starts = [s[0] for s in syms]


def enclosing(off):
    i = bisect_right(starts, off) - 1
    if i < 0:
        return None
    val, size, name = syms[i]
    if size and off >= val + size:
        return None
    return name, val, size


sites = []
for line in open(rel_path):
    parts = line.split()
    if len(parts) < 5 or parts[2] != "R_ARM_CALL":
        continue
    try:
        off = int(parts[0], 16)
    except ValueError:
        continue
    name = parts[-1]
    if name in ("msleep", "msleep_interruptible"):
        sites.append((off, name))

for off, name in sorted(sites):
    enc = enclosing(off)
    fn = f"{enc[0]} (+{off - enc[1]:#x}, size {enc[2]:#x})" if enc else "?"
    print(f"{off:#010x} {name:22s} {fn}")
