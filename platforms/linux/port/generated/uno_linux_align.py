#!/usr/bin/env python3
"""Keep verified UNO TU5 direct-call mapping and the page-aligned host table in sync."""
from pathlib import Path
import sys
p=Path(sys.argv[1])
raw=p.read_bytes()
old=b'#define REX_IMAGE_SIZE 0x4CE000ull'
new=b'#define REX_IMAGE_SIZE 0x4D0000ull'
if raw.count(new)==1 and old not in raw: sys.exit(0)
if raw.count(old)!=1 or b'#define REX_IMAGE_BASE 0x92000000ull' not in raw:
    sys.exit("Unsupported generated UNO image layout; no function-table patch applied.")
p.write_bytes(raw.replace(old,new,1))
