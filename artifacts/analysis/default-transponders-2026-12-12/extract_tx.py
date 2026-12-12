import re, struct, subprocess, json, sys

dis = open('artifacts/workbench/aurora.dis').read().splitlines()
f = open('artifacts/workbench/rootfs/vendor/com.nvt.idtv/aurora.elf', 'rb')

def word_va(v):
    f.seek(v - 0x10000)
    return struct.unpack('<i', f.read(4))[0]

def pool_word_va(v):
    f.seek(v - 0x10000)
    return struct.unpack('<I', f.read(4))[0]

out = subprocess.run(['nm', '-D', 'artifacts/workbench/rootfs/vendor/com.nvt.idtv/aurora.elf'],
                     capture_output=True, text=True).stdout
addrs = {}
for line in out.splitlines():
    p = line.split()
    if len(p) >= 3 and '43DefaultSatelliteAndTransponderTableProvider' in p[2]:
        m = re.search(r'Provider(\d+)(add\w+)Ev', p[2])
        if m:
            addrs[m.group(2)] = int(p[0], 16) & ~1
ordered = sorted(addrs.items(), key=lambda kv: kv[1])
addr2idx = {}
for i, l in enumerate(dis):
    m = re.match(r'^([0-9a-f]{8}) <', l)
    if m:
        addr2idx[int(m.group(1), 16)] = i

REG = r'(?:r\d+|fp|sl|ip|sp|lr)'
BLRE = re.compile(r'\bblx?\s')
def parse_imm(s):
    v = int(s)
    return v - 2**32 if v >= 2**31 else v

def extract(name, addr, endaddr):
    i0 = addr2idx.get(addr)
    i1 = addr2idx.get(endaddr, i0 + 4000)
    imm = {}
    stack0 = None
    stack4 = None
    rows = []
    problems = []
    def known(r):
        return imm.get(r)
    # Pre-mark ctor calls that are addTransponder-bound: the next
    # bl after the ctor (within 10 insns) must be addTransponder
    # @0xfeb6f0. Trailing reference-lookup temps (ctor ->
    # getTransponderWithId) are not added rows.
    ctor_add = set()
    ctor_lines = [j for j in range(i0, i1)
                  if BLRE.search(dis[j].split(';', 1)[0]) and 'NovoTransponderInfoC1E' in dis[j]]
    for j in ctor_lines:
        for k in range(j + 1, min(j + 17, i1)):
            code_k = dis[k].split(';', 1)[0]
            if BLRE.search(code_k):
                if 'feb6f0' in code_k:
                    ctor_add.add(j)
                break
    for li in range(i0, i1):
        l = dis[li]
        code = l.split(';', 1)[0]
        # pool load: ldr rX, [pc, #n] ; (ADDR ...)
        pm = re.search(r'ldr[\w.]*\s+(%s),\s*\[pc, #\d+\]\s+; \(([0-9a-f]+) ' % REG, l)
        if pm and REG != 'sp':
            imm[pm.group(1)] = pool_word_va(int(pm.group(2), 16))
            continue
        mm = re.search(r'\bmov[\w.]*\s+(%s),\s*#(-?\d+)' % REG, code)
        if mm:
            imm[mm.group(1)] = parse_imm(mm.group(2))
            continue
        mm = re.search(r'\bmvn[\w.]*\s+(%s),\s*#(\d+)' % REG, code)
        if mm:
            imm[mm.group(1)] = -int(mm.group(2)) - 1
            continue
        mm = re.search(r'\bmov\s+(%s),\s+(%s)' % (REG, REG), code)
        if mm:
            if mm.group(2) in imm:
                imm[mm.group(1)] = imm[mm.group(2)]
            else:
                imm.pop(mm.group(1), None)
            continue
        mm = re.search(r'\b(add|sub)[\w.]*\s+(%s),\s+(%s),\s*#(-?\d+)' % (REG, REG), code)
        if mm:
            src, delta = mm.group(3), int(mm.group(4))
            if src in imm:
                imm[mm.group(2)] = imm[src] + (delta if mm.group(1) == 'add' else -delta)
            else:
                imm.pop(mm.group(2), None)
            continue
        mm = re.search(r'\bstr[\w.]*\s+(%s),\s*\[sp(?:, #0)?\]' % REG, code)
        if mm:
            stack0 = imm.get(mm.group(1))
            continue
        mm = re.search(r'\bstr[\w.]*\s+(%s),\s*\[sp, #4\]' % REG, code)
        if mm:
            stack4 = imm.get(mm.group(1))
            continue
        mm = re.search(r'\bstmia[\w.]*\s+sp,\s*\{(%s),\s*(%s)\}' % (REG, REG), code)
        if mm:
            stack0 = imm.get(mm.group(1))
            stack4 = imm.get(mm.group(2))
            continue
        if BLRE.search(code) and 'NovoTransponderInfoC1E' in code:
            if li in ctor_add:
                rows.append((imm.get('r3'), stack0, stack4))
            if imm.get('r3') is None or stack0 is None or stack4 is None:
                problems.append(('ctor with unknown args', l.strip()[:100], dict(imm), stack0, stack4))
            stack0 = None
            stack4 = None
            # caller-saved regs clobbered
            for r in ('r0', 'r1', 'r2', 'r3', 'r12', 'ip'):
                imm.pop(r, None)
            continue
        if BLRE.search(code):
            for r in ('r0', 'r1', 'r2', 'r3', 'r12', 'ip'):
                imm.pop(r, None)
            continue
    return rows, problems

only = sys.argv[1] if len(sys.argv) > 1 else None
result = {}
all_problems = {}
for name, addr in ordered:
    if only and name != only:
        continue
    nxt = [a for _, a in ordered if a > addr]
    endaddr = min(nxt) if nxt else addr + 0x6000
    rows, problems = extract(name, addr, endaddr)
    result[name] = rows
    if problems:
        all_problems[name] = problems

print('adders:', len(result), 'total rows:', sum(len(v) for v in result.values()))
print('problem adders:', {k: len(v) for k, v in all_problems.items()})
if only:
    for r in result[only][:8]:
        print(r)
    print('... count', len(result[only]))
json.dump(result, open('/tmp/opencode/deftable/txrows.json', 'w'))
json.dump(all_problems, open('/tmp/opencode/deftable/txproblems.json', 'w'))
