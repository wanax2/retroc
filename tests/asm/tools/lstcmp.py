#!/usr/bin/env python3
"""Compare a RetroC assembler listing with a JWasm listing: offsets and bytes per source line."""
import re, sys

def jw(path):
    out = []
    for l in open(path, errors='replace'):
        m = re.match(r'^([0-9A-F]{4,8}) ((?:[0-9A-F]{2}|[ ]|[0-9A-F]{4}[a-zA-Z*]|\[[0-9A-F]+\])*)\s{2,}(.*)$', l.rstrip('\n'))
        if not m: continue
        hexs = re.sub(r'([0-9A-F]{4})[a-zA-Z*]', r'0000', m.group(2)).replace(' ', '')
        out.append((int(m.group(1), 16), hexs, m.group(3).strip()))
    return out

def rc(path):
    out = []
    for l in open(path, errors='replace'):
        m = re.match(r'^\s*\d+[+ ] ([0-9A-F]{4}) (\S*)\s+(.*)$', l.rstrip('\n'))
        if not m: continue
        out.append((int(m.group(1), 16), m.group(2).rstrip('+'), m.group(3).strip()))
    return out

a, b = jw(sys.argv[1]), rc(sys.argv[2])
bm = {}
for off, h, src in b:
    bm.setdefault(src, []).append((off, h))
bad = 0
for off, h, src in a:
    if not h or src == '' or src.startswith(';'): continue
    cands = bm.get(src)
    if not cands: continue
    o2, h2 = cands.pop(0)
    hh = h[:16]
    if o2 != off or (h2 and not h2.startswith('(') and h2[:len(hh)] != hh[:len(h2)]):
        print(f"{off:04X} {h:20s} | {o2:04X} {h2:20s}  {src}")
        bad += 1
print("differences:", bad)
