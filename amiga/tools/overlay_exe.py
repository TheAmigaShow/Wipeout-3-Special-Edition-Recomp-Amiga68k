#!/usr/bin/env python3
"""overlay_exe.py RAM.bin LO HI ENTRY PROGRAM.EXE OUT_PREFIX
Wrap a code overlay captured from guest RAM as a PS-X EXE and list its likely
function starts: calls into it (from itself and the main program), code pointers
held in data, and the word after each return."""
import sys, struct
ram, lo, hi, ent, exe, out = sys.argv[1:7]; lo, hi, ent = (int(x, 16) for x in (lo, hi, ent))
r = open(ram, 'rb').read(); e = open(exe, 'rb').read(); tb = struct.unpack_from('<I', e, 0x18)[0]; e = e[2048:]
o = r[lo & 0x1FFFFF:hi & 0x1FFFFF]; o += b'\0' * (-len(o) % 2048)
W = struct.unpack('<%dI' % (len(o) // 4), o); E = struct.unpack('<%dI' % (len(e) // 4), e); seeds = {ent}
inside = lambda a: lo <= a < hi and not a & 3
prolog = lambda a: W[(a - lo) >> 2] >> 16 == 0x27BD and W[(a - lo) >> 2] & 0x8000
for w in W + tuple(w for i, w in enumerate(E) if not lo <= tb + i * 4 < hi):
    if w >> 26 == 3:
        a = 0x80000000 | (w & 0x3FFFFFF) << 2
        if inside(a): seeds.add(a)
    elif inside(w) and prolog(w): seeds.add(w)
for i in range(len(W) - 3):
    if W[i] == 0x03E00008 and inside(lo + i * 4 + 8) and prolog(lo + i * 4 + 8): seeds.add(lo + i * 4 + 8)
h = bytearray(2048); h[:8] = b'PS-X EXE'; struct.pack_into('<IIII', h, 0x10, ent, 0, lo, len(o)); struct.pack_into('<II', h, 0x30, 0x801FFF00, 0)
open(out + '.EXE', 'wb').write(h + o); open(out + '.seeds', 'w').write(''.join('0x%08X\n' % a for a in sorted(seeds))); print(len(seeds), 'seeds')
