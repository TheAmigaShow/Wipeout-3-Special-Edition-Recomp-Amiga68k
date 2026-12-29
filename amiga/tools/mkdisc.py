#!/usr/bin/env python3
"""mkdisc.py FILES_DIR OUT.bin: raw 2352-byte Mode 2 Form 1 image with an ISO 9660
file system, from files copied off the disc. (Movie audio is lost in such copies.)"""
import os, sys, struct
src, out = sys.argv[1:3]
both16 = lambda v: struct.pack('<H', v) + struct.pack('>H', v)
both32 = lambda v: struct.pack('<I', v) + struct.pack('>I', v)
def rec(lba, size, flags, name):
    n = 33 + len(name) + (1 - len(name) % 2) + 14          # XA attributes, as on PS1 discs
    r = bytes([n, 0]) + both32(lba) + both32(size) + bytes([100, 1, 1, 0, 0, 0, 0]) + bytes([flags, 0, 0]) + both16(1) + bytes([len(name)]) + name
    if len(name) % 2 == 0: r += b'\0'
    return r + b'\0\0\0\0' + (b'\x8d\x55' if flags & 2 else b'\x0d\x55') + b'XA' + b'\0' * 6
def dirsize(names):
    pos = 0
    for n in names:
        l = len(rec(0, 0, 0, n)); pos = pos if pos % 2048 + l <= 2048 else (pos + 2047) // 2048 * 2048
        pos += l
    return max(1, (pos + 2047) // 2048)
def pack(recs):
    b = b''
    for r in recs:
        if len(b) % 2048 + len(r) > 2048: b += b'\0' * (-len(b) % 2048)
        b += r
    return b + b'\0' * (-len(b) % 2048)
top = sorted(f for f in os.listdir(src) if os.path.isfile(os.path.join(src, f)) and os.path.getsize(os.path.join(src, f)))
dirs = sorted(d for d in os.listdir(src) if os.path.isdir(os.path.join(src, d)))
iso = lambda f: (f.upper() + ';1').encode()
lba = 22; droot = lba; lba += dirsize([b'\0', b'\1'] + [iso(f) for f in top] + [d.encode() for d in dirs])
dl = {}
for d in dirs:
    dl[d] = lba; lba += dirsize([b'\0', b'\1'] + [iso(f) for f in os.listdir(os.path.join(src, d))])
place = {}
for d in [''] + dirs:
    for f in (sorted(os.listdir(os.path.join(src, d))) if d else top):
        p = os.path.join(src, d, f); s = os.path.getsize(p); place[d, f] = (lba, s); lba += max(1, (s + 2047) // 2048)
end = lba + 150; sec = {}
def put(l, data):
    for i in range(0, max(len(data), 1), 2048): sec[l + i // 2048] = data[i:i + 2048].ljust(2048, b'\0')
rsize = dirsize([b'\0', b'\1'] + [iso(f) for f in top] + [d.encode() for d in dirs]) * 2048
items = sorted([(iso(f), rec(*place['', f], 0, iso(f))) for f in top] + [(d.encode(), rec(dl[d], dirsize([b'\0', b'\1'] + [iso(f) for f in os.listdir(os.path.join(src, d))]) * 2048, 2, d.encode())) for d in dirs])
put(droot, pack([rec(droot, rsize, 2, b'\0'), rec(droot, rsize, 2, b'\1')] + [r for _, r in items]))
pt = [(b'\0', droot, 1)] + [(d.encode(), dl[d], 1) for d in dirs]
for d in dirs:
    fs = sorted(os.listdir(os.path.join(src, d))); sz = dirsize([b'\0', b'\1'] + [iso(f) for f in fs]) * 2048
    put(dl[d], pack([rec(dl[d], sz, 2, b'\0'), rec(droot, rsize, 2, b'\1')] + [rec(*place[d, f], 0, iso(f)) for f in fs]))
def ptab(e): return b''.join(struct.pack(e + 'BBIH', len(n), 0, l, p) + n + b'\0' * (len(n) % 2) for n, l, p in pt)
ptl = len(ptab('<')); put(18, ptab('<')); put(19, ptab('<')); put(20, ptab('>')); put(21, ptab('>'))
s = lambda t, n: t.encode().ljust(n)
pvd = b'\1CD001\1\0' + s('PLAYSTATION', 32) + s('WIPEOUT3', 32) + b'\0' * 8 + both32(end) + b'\0' * 32 + both16(1) + both16(1) + both16(2048) + both32(ptl) + struct.pack('<II', 18, 19) + struct.pack('>II', 20, 21) + rec(droot, rsize, 2, b'\0')[:34].replace(bytes([rec(droot, rsize, 2, b'\0')[0]]), b'\x22', 1)
pvd = pvd.ljust(881, b' ') + b'\1\0'; pvd = pvd.ljust(1024, b'\0') + b'CD-XA001'; put(16, pvd); put(17, b'\xffCD001\1')
bcd = lambda v: v // 10 << 4 | v % 10
with open(out, 'wb') as o:
    fmap = {}
    for (d, f), (l, sz) in place.items():
        put(l, open(os.path.join(src, d, f), 'rb').read())
    for l in range(end):
        a = l + 150; o.write(b'\0' + b'\xff' * 10 + b'\0' + bytes([bcd(a // 4500), bcd(a // 75 % 60), bcd(a % 75), 2]) + b'\0\0\x08\0' * 2 + sec.get(l, b'\0' * 2048) + b'\0' * 280)
with open(out + '.map', 'w') as o:
    for (d, f), (l, sz) in sorted(place.items(), key=lambda x: x[1]): o.write('%d %d %s/%s\n' % (l, sz, d, f))
print('disc image:', end, 'sectors,', len(place), 'files')
