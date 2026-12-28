"""guide_lang.tsv -> guide_lang_table.inc. Columns: en ja de fr es it ko pt."""
from pathlib import Path

here = Path(__file__).resolve().parent
lines = (here / 'guide_lang.tsv').read_text(encoding='utf-8').splitlines()
assert lines[0].split('\t') == ['en', 'ja', 'de', 'fr', 'es', 'it', 'ko', 'pt']
seen, out, bad = set(), [], []
for number, line in enumerate(lines[1:], 2):
    if not line:
        continue
    cells = line.split('\t')
    if len(cells) != 8 or not all(cells) or any(c.count('{}') + c.count('{#}') != cells[0].count('{}') + cells[0].count('{#}') for c in cells):
        bad.append((number, line[:60]))
        continue
    if cells[0] in seen:
        continue
    seen.add(cells[0])
    out.append('  {{' + ', '.join('"' + c.replace('\\', '\\\\').replace('"', '\\"') + '"' for c in cells) + '}},')
if bad:
    raise SystemExit('bad rows: %r' % bad)
(here / 'guide_lang_table.inc').write_text('\n'.join(out) + '\n', encoding='utf-8', newline='\n')
print(len(out), 'strings')
