#!/usr/bin/env python3
"""getexe.py DISC.cue OUTDIR: copy the program (SCES_028.45) out of a BIN/CUE image and check that it is the one this port knows"""
import sys, os, re, struct, hashlib
cue, out = sys.argv[1:3]; NAME, MD5 = b'SCES_028.45', '74ba6afbf3ec0fe2cc1cbb59f452527a'
m = re.search(r'FILE\s+(?:"([^"]+)"|(\S+))', open(cue, encoding='latin-1').read())
if not m: sys.exit(cue + ': no FILE line')
b = m.group(1) or m.group(2); d = os.path.dirname(os.path.abspath(cue)); hit = [n for n in os.listdir(d) if n.lower() == os.path.basename(b.replace('\\', '/')).lower()]
if not hit: sys.exit('%s names %s, which is not beside it' % (cue, b))
f = open(os.path.join(d, hit[0]), 'rb')
def read(lba, size):
    o = b''
    while len(o) < size: f.seek(lba * 2352 + 24); o += f.read(2048); lba += 1
    return o[:size]
pvd = read(16, 2048)
if pvd[1:6] != b'CD001': sys.exit('no ISO 9660 file system: it has to be a raw image, 2352 bytes a sector')
lba, size = struct.unpack_from('<I4xI', pvd, 156 + 2); r = read(lba, size); i = 0; exe = None
while i < size:
    if not r[i]: i = (i // 2048 + 1) * 2048; continue
    n = r[i + 33:i + 33 + r[i + 32]].split(b';')[0]
    if n == NAME: exe = read(*struct.unpack_from('<I4xI', r, i + 2))
    i += r[i]
if not exe: sys.exit('no SCES_028.45 on it: this port is for the European disc, SCES-02845')
if hashlib.md5(exe).hexdigest() != MD5: sys.exit('its SCES_028.45 is another version than the one this port knows')
open(os.path.join(out, 'SCES_028.45'), 'wb').write(exe); print('SCES_028.45', len(exe), 'bytes, the right one')
