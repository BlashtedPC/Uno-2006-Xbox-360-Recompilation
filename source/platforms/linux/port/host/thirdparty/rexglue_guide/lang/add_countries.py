"""Append flag-picker country names to guide_lang.tsv, using the names Windows (ICU) ships."""
import ctypes, re, sys
from pathlib import Path

here = Path(__file__).resolve().parent
names = re.findall(r'"([^"]+ \(([A-Z]{2})\))"', Path(sys.argv[1]).read_text(encoding='utf-8'))
icu = ctypes.WinDLL('icu.dll')
icu.uloc_getDisplayCountry.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_wchar_p, ctypes.c_int32, ctypes.POINTER(ctypes.c_int)]
tsv = here / 'guide_lang.tsv'
text = tsv.read_text(encoding='utf-8')
have = {l.split('\t')[0] for l in text.splitlines()}
rows = []
for full, code in names:
    if full in have:
        continue
    cells = [full]
    for language in ('ja', 'de', 'fr', 'es', 'it', 'ko', 'pt'):
        buffer, status = ctypes.create_unicode_buffer(120), ctypes.c_int(0)
        icu.uloc_getDisplayCountry(('und_' + code).encode(), language.encode(), buffer, 120, ctypes.byref(status))
        name = buffer.value if status.value <= 0 and buffer.value and buffer.value != code else full.rsplit(' (', 1)[0]
        cells.append(f'{name} ({code})')
    rows.append('\t'.join(cells))
tsv.write_text(text + ''.join(r + '\n' for r in rows), encoding='utf-8', newline='\n')
print(len(rows), 'countries;', rows[3].split('\t') if rows else '')
