#!/usr/bin/env python3
"""Phase-A patch: retarget PQ_OS_TaskDelayInMS's `bl msleep` to the
already-imported `msleep_interruptible` by rewriting ONE R_ARM_CALL
relocation's symbol index in a COPY of ntkdriver_nondovi.ko.

Effect: PQ-layer delay tasks (PQ_MPFW_TASK, PQ_SHELL_DBG_TA, ...)
sleep in TASK_INTERRUPTIBLE (S) instead of TASK_UNINTERRUPTIBLE (D),
so they stop inflating /proc/loadavg. Sleep duration and callers are
unchanged; kthreads receive no signals in practice, so wake timing
is identical except a pending signal would shorten one sleep (all
callers re-check their clocks/conditions).

Safety gates (abort unless all hold):
  - source has PLAT_PQ_Mpfw_CtrlTask + PQ_OS_TaskDelayInMS symbols
  - the bl at TaskDelayInMS+0x14 decodes as BL (0xEBxxxxxx)
  - exactly one .rel.text entry sits on that instruction and its
    symbol is `msleep`
  - `msleep_interruptible` exists in the same symtab (UND import)

Usage: patch_nondovi_msleep.py STOCK_KO OUT_KO
The patched copy is a *candidate boot artifact only*: loading
strategy (shadow the stock PreInit insmod) is still TBD and needs a
supervised boot test. Never overwrite the stock file in place.
"""
import struct
import sys

SHT_SYMTAB = 11
SHT_REL = 9
R_ARM_CALL = 28


def fail(msg):
    print(f"ABORT: {msg}", file=sys.stderr)
    sys.exit(1)


def main():
    if len(sys.argv) != 3:
        fail("usage: patch_nondovi_msleep.py STOCK_KO OUT_KO")
    src, dst = sys.argv[1], sys.argv[2]
    data = bytearray(open(src, "rb").read())
    if data[:4] != b"\x7fELF" or data[4] != 1 or data[5] != 1:
        fail("not a 32-bit LE ELF")
    e_shoff, = struct.unpack_from("<I", data, 0x20)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", data, 0x2E)

    def section(i):
        off = e_shoff + i * e_shentsize
        return struct.unpack_from("<IIIIIIIIII", data, off)

    shstr = section(e_shstrndx)
    shstr_data = data[shstr[4]:shstr[4] + shstr[5]]

    def sec_name(sh):
        end = shstr_data.index(b"\0", sh[0])
        return shstr_data[sh[0]:end].decode()

    sections = {}
    for i in range(e_shnum):
        sh = section(i)
        sections[sec_name(sh)] = sh

    symtab = sections[".symtab"]
    strtab_sh = section(symtab[6])
    strtab = data[strtab_sh[4]:strtab_sh[4] + strtab_sh[5]]
    text = sections[".text"]

    def sym_name(off):
        end = strtab.index(b"\0", off)
        return strtab[off:end].decode()

    symbols = {}  # name -> (index, value)
    for i in range(symtab[5] // 16):
        st_name, st_value = struct.unpack_from("<II", data, symtab[4] + i * 16)
        if st_name:
            symbols.setdefault(sym_name(st_name), (i, st_value))

    for need in ("PLAT_PQ_Mpfw_CtrlTask", "PQ_OS_TaskDelayInMS",
                 "msleep", "msleep_interruptible"):
        if need not in symbols:
            fail(f"missing symbol {need}")
    delay_addr = symbols["PQ_OS_TaskDelayInMS"][1]
    bl_off = delay_addr + 0x14  # verified against disassembly
    insn_addr = text[4] + bl_off
    insn, = struct.unpack_from("<I", data, insn_addr)
    if insn >> 24 != 0xEB:
        fail(f"instruction at TaskDelayInMS+0x14 is {insn:#010x}, not BL")
    print(f"bl site: .text+{bl_off:#x} insn={insn:#010x}")

    rel = sections[".rel.text"]
    target_sym = symbols["msleep_interruptible"][0]
    patched = 0
    for i in range(rel[5] // 8):
        r_off, r_info = struct.unpack_from("<II", data, rel[4] + i * 8)
        if r_off != bl_off:
            continue
        sym_idx, r_type = r_info >> 8, r_info & 0xFF
        if r_type != R_ARM_CALL:
            fail(f"reloc at {bl_off:#x} has type {r_type}, not R_ARM_CALL")
        # Resolve current symbol name for the gate check.
        st_name, = struct.unpack_from("<I", data,
                                       symtab[4] + sym_idx * 16)
        cur = sym_name(st_name)
        if cur != "msleep":
            fail(f"reloc at {bl_off:#x} targets {cur!r}, not msleep")
        new_info = (target_sym << 8) | R_ARM_CALL
        struct.pack_into("<I", data, rel[4] + i * 8 + 4, new_info)
        patched += 1
        print(f"reloc[{i}] offset={r_off:#x} sym {sym_idx} (msleep)"
              f" -> {target_sym} (msleep_interruptible)")
    if patched != 1:
        fail(f"expected exactly 1 reloc to patch, found {patched}")
    with open(dst, "wb") as f:
        f.write(data)
    print(f"wrote {dst} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
