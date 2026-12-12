import json

rows = json.load(open('/tmp/opencode/deftable/txrows.json'))
ex = json.load(open('/tmp/opencode/deftable/extract.json'))

# Master order identical to default_satellites[] in default_tables.c:
# first appearance scanning GCC list, then non-GCC-only loaders.
master = []
seen = set()
for a in ex['gcc'] + ex['nongcc']:
    if a not in seen:
        seen.add(a)
        master.append(a)
assert len(master) == 71

out = []
out.append('/* Generated from firmware adder bodies by')
out.append(' * artifacts/analysis/default-transponders-2026-12-12/')
out.append(' * extract_tx.py (register-tracked objdump parse of every')
out.append(' * DefaultSatelliteAndTransponderTableProvider add* loader;')
out.append(' * ctor rows kept only when followed by addTransponder).')
out.append(' * Row order per adder is aligned with the master satellite')
out.append(' * order in default_tables.c. Do not hand-edit; regenerate.')
out.append(' * See default_transponders.h. */')
out.append('#include "openaurora/default_transponders.h"')
out.append('')
out.append('#include <string.h>')
out.append('')

for idx, adder in enumerate(master):
    r = rows[adder]
    out.append('static const oa_default_transponder default_tx_%d[] = {' % idx)
    for s in range(0, len(r), 6):
        part = r[s:s+6]
        out.append('    ' + ' '.join('{%d,%d,%d},' % (a, b, c) for a, b, c in part))
    out.append('};')
    out.append('')

out.append('static const oa_default_transponder *const default_tx_rows[] = {')
for idx in range(len(master)):
    out.append('    default_tx_%d,' % idx)
out.append('};')
out.append('')
out.append('static const size_t default_tx_counts[] = {')
counts = [len(rows[a]) for a in master]
for s in range(0, len(counts), 12):
    out.append('    ' + ', '.join(str(c) for c in counts[s:s+12]) + ',')
out.append('};')
out.append('')
out.append('const oa_default_transponder *oa_default_transponders_for_adder(')
out.append('    const char *adder, size_t *count_out)')
out.append('{')
out.append('    size_t i;')
out.append('    if (count_out)')
out.append('        *count_out = 0;')
out.append('    if (!adder)')
out.append('        return NULL;')
out.append('    for (i = 0; i < oa_default_satellite_count(); i++) {')
out.append('        const oa_default_satellite *sat = oa_default_satellite_at(i);')
out.append('        if (sat && strcmp(sat->adder, adder) == 0) {')
out.append('            if (count_out)')
out.append('                *count_out = default_tx_counts[i];')
out.append('            return default_tx_rows[i];')
out.append('        }')
out.append('    }')
out.append('    return NULL;')
out.append('}')
out.append('')
out.append('size_t oa_default_transponder_total(void)')
out.append('{')
out.append('    size_t total = 0;')
out.append('    size_t i;')
out.append('    for (i = 0; i < oa_default_satellite_count(); i++)')
out.append('        total += default_tx_counts[i];')
out.append('    return total;')
out.append('}')
out.append('')

open('openaurora/common/default_transponders.c', 'w').write('\n'.join(out))
print('generated default_transponders.c, total rows', sum(counts))
for a in ('addAstra1_19_2E', 'addTurkSat_42_0E'):
    print(a, len(rows[a]))
