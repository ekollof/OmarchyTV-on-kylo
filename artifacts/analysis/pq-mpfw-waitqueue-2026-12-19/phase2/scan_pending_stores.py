#!/usr/bin/env python3
"""Scan ntkdriver_nondovi.ko .text (ARM mode) for stores to the MPFW
pending word / countdown / gate bytes. Requires capstone.
Obj-base offsets: pending entry0 = +0x2f0, countdown = +0x19c,
gate bytes = +0x19a/+0x19b (g_stMpfwObj precedes g_stMpfwSysInfo
by 0x198). Entry-based forms: pending +0x158, countdown +4.
"""
import subprocess, bisect, sys
from capstone import Cs, CS_ARCH_ARM, CS_MODE_ARM

KO = 'artifacts/workbench/rootfs/vendor2/modules/ntkdriver_nondovi.ko'
data = open(KO, 'rb').read()
text = data[0x58:0x58 + 676048]  # .text file offset/size from readelf -S

syms = []
out = subprocess.check_output(['nm', KO], text=True)
for l in out.splitlines():
    p = l.split()
    if len(p) == 3 and p[1] in ('T', 't'):
        try:
            syms.append((int(p[0], 16), p[2]))
        except ValueError:
            pass
syms.sort()
addrs = [s[0] for s in syms]

def fn(off):
    i = bisect.bisect_right(addrs, off) - 1
    return syms[i][1] if i >= 0 else '?'

md = Cs(CS_ARCH_ARM, CS_MODE_ARM)
md.skipdata = True
for ins in md.disasm(text, 0):
    if ins.mnemonic.startswith('str') and any(
            x in ins.op_str for x in ('#0x158', '#0x2f0', '#0x19c')):
        print(hex(ins.address), fn(ins.address), ins.mnemonic, ins.op_str)
