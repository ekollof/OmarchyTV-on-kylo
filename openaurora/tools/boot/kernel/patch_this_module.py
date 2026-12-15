import struct, sys

# The Novatek 4.9 loader reads mod->init at +0xe8 and mod->exit at +0x1e8
# of __this_module (struct module size 0x200 in the vendor build). A
# generic 4.9.118 build with matched config still places init/exit at
# +0xdc/+0x1c4, so the loader dereferences a NULL field and wedges
# module_mutex. Rewrite the two ABS32 relocations of
# .gnu.linkonce.this_module to the vendor offsets (section size and
# name already match); the loader then runs our init/exit normally.
src, dst = sys.argv[1], sys.argv[2]
data = bytearray(open(src, 'rb').read())
e_shoff, = struct.unpack_from('<I', data, 32)
e_shentsize, e_shnum, e_shstrndx = struct.unpack_from('<HHH', data, 46)
secs = []
for i in range(e_shnum):
    off = e_shoff + i * 40
    secs.append(struct.unpack_from('<IIIIIIIIII', data, off))
strsec = secs[e_shstrndx]
def secname(s):
    o = strsec[4] + s[0]
    return data[o:data.index(b'\0', o)].decode()
tm = [s for s in secs if secname(s) == '.gnu.linkonce.this_module'][0]
rel = [s for s in secs if secname(s) == '.rel.gnu.linkonce.this_module'][0]
symsec = [s for s in secs if s[1] == 2][0]
strsec2 = secs[symsec[6]]
def symname(idx):
    off = symsec[4] + idx * 16
    nm_off, = struct.unpack_from('<I', data, off)
    o = strsec2[4] + nm_off
    return data[o:data.index(b'\0', o)].decode()
if tm[5] != 0x200:
    raise SystemExit(
        "patch_this_module: .gnu.linkonce.this_module size %#x != 0x200 "
        "(struct module layout mismatch: disable KPROBE_EVENT/TRACEPOINTS/"
        "EVENT_TRACING/TRACING in the kernel tree .config, run make "
        "olddefconfig && make modules_prepare, then rebuild)" % tm[5])
name = data[tm[4] + 12: tm[4] + 12 + 56].split(b'\0')[0]
for j in range(tm[5]):
    data[tm[4] + j] = 0
data[tm[4] + 12: tm[4] + 12 + len(name)] = name
want = {'init_module': 0xe8, 'cleanup_module': 0x1e8}
for k in range(rel[5] // 8):
    roff = rel[4] + k * 8
    r_off, r_info = struct.unpack_from('<II', data, roff)
    nm = symname(r_info >> 8)
    if nm in want:
        struct.pack_into('<I', data, roff, want[nm])
        print('patched', nm, hex(r_off), '->', hex(want[nm]))
open(dst, 'wb').write(data)
print('wrote', dst)
