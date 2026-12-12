import json, sqlite3
from collections import Counter

rows = json.load(open('/tmp/opencode/deftable/txrows.json'))
ex = json.load(open('/tmp/opencode/deftable/extract.json'))
nongcc = ex['nongcc']

con = sqlite3.connect('file:artifacts/dumps/apdat_files/sqlite_db/settingsDB.db?mode=ro', uri=True)
db = con.execute("SELECT m_frequency, m_polarisation, m_symbol_rate, m_satellite_id FROM SatTxTable ORDER BY ROWID").fetchall()
from collections import defaultdict
by_sat = defaultdict(list)
for fr, pol, sym, sat in db:
    by_sat[sat].append((fr, pol, sym))

total_diff = 0
for idx, adder in enumerate(nongcc):
    ext = [tuple(r) for r in rows[adder]]
    dbrows = by_sat.get(idx, [])
    if ext == dbrows:
        print(adder, 'sat', idx, 'EXACT', len(ext))
        continue
    total_diff += 1
    ce, cd = Counter(ext), Counter(dbrows)
    print(adder, 'sat', idx, 'ext', len(ext), 'db', len(dbrows),
          'ext-only:', list((ce - cd).items()), 'db-only:', list((cd - ce).items()))
    # order check when multisets equal
    if ce == cd:
        print('  same multiset, different order')
print('adders with diffs:', total_diff)
print('db total:', len(db), 'ext nongcc total:', sum(len(rows[a]) for a in nongcc))
