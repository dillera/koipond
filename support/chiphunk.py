#!/usr/bin/env python3
"""Mark an executable's .datachip/.bsschip hunks as chip RAM.

bebbo's linker keeps __chip data in hunks of its own but drops their
memory flag, so LoadSeg would put them anywhere. This sets MEMF_CHIP on
those hunks in the hunk header's size table, which is what LoadSeg
allocates by (Kickstart 1.2 and later), as ATOM used to.

Usage: chiphunk.py <exe> <linker map>
"""
import re
import struct
import sys

ORDER = (".text", ".data", ".bss", ".datachip", ".bsschip")
CHIP = (".datachip", ".bsschip")

exe, mapfile = sys.argv[1], sys.argv[2]
sizes = {}
for m in re.finditer(r"^(\.\w+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)", open(mapfile).read(), re.M):
    if m.group(1) in ORDER:
        sizes[m.group(1)] = int(m.group(2), 16)
present = [s for s in ORDER if sizes.get(s)]

d = bytearray(open(exe, "rb").read())
if struct.unpack(">I", d[0:4])[0] != 0x3F3 or struct.unpack(">I", d[4:8])[0] != 0:
    sys.exit(f"{exe}: not a plain hunk executable")
first, last = struct.unpack(">II", d[12:20])
count = last - first + 1
if count != len(present):
    sys.exit(f"{exe}: {count} hunks, but the map has {present}")
for i, name in enumerate(present):
    o = 20 + 4 * i
    v = struct.unpack(">I", d[o:o + 4])[0]
    longs = v & 0x3FFFFFFF
    if longs != (sizes[name] + 3) // 4:
        sys.exit(f"{exe}: hunk {i} is {longs * 4} bytes, map says {name} is {sizes[name]}")
    if name in CHIP:
        struct.pack_into(">I", d, o, longs | 0x40000000)
        print(f"{exe}: hunk {i} ({name}, {sizes[name]} bytes) to chip RAM")
open(exe, "wb").write(d)
