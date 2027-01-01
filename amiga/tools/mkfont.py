#!/usr/bin/env python3
"""The options menu's lettering, from the game's own.

  mkfont.py vram.raw menufont.h

vram.raw is the PlayStation's video memory while the game's menus are up, as for mkicon.py: your own copy of the game supplies the letters, none are
kept here. Two fonts, a byte a dot, 0 (nothing) to 3 (full): the large one as it is, the small one a fifth wider, for a 640 wide screen.
"""
import struct, sys

X, Y = 576, 256                 # where the fonts' page lies; 4 bits a dot

def page(vram): return lambda x, y: struct.unpack_from('<H', vram, ((Y + y) * 1024 + X + x // 4) * 2)[0] >> (x % 4 * 4) & 15

def large(px):
    """dot value 0 is ink; an empty column between two letters"""
    g = {}
    for top, names in ((8, 'abcdefghijklmnopqrstu'), (26, 'vwxyz0123456789:./+-%')):
        runs, on = [], False
        for x in range(256):
            ink = any(px(x, y) == 0 for y in range(top, top + 12))
            if ink and not on: runs.append([x, x])
            if ink: runs[-1][1] = x
            on = ink
        for c, (a, b) in zip(names, runs): g[c] = [[3 if px(x, y) == 0 else 0 for x in range(a, b + 1)] for y in range(top - 3, top + 14)]
    return g

def small(px, top, names, h=9, end=255):
    """dark on light, in shades, and the letters touch: find the lightest gaps that leave as many letters as there should be, none too wide or narrow"""
    d = [sum(15 - px(x, y) for y in range(top, top + h)) for x in range(256)]; a = next(x for x in range(256) if d[x] > 12); b = max(x for x in range(end + 1) if d[x] > 12); n = len(names)
    best = [{} for _ in range(n + 1)]; best[0][a] = (0, None)
    for k, c in enumerate(names):
        lo, hi = (1, 5) if c in 'il:.' else (3, 6) if c in 'fjrtI1' else (7, 15) if c in 'mwMWOQCG%' else (4, 11)
        for s, (q, _) in best[k].items():
            for e in range(s + lo, min(s + hi, b + 1) + 1):
                v = q + (d[e] if e <= b else 0) + .01 * abs(e - s - (lo + hi) / 2)
                if v < best[k + 1].get(e + 1, (1e9,))[0]: best[k + 1][e + 1] = (v, s)
    e = b + 2; g = {}
    for k in range(n, 0, -1): s = best[k][e][1]; g[names[k - 1]] = [[min(3, (17 - px(x, y)) // 5) for x in range(s, e - 1)] for y in range(top, top + h)]; e = s
    return g

def wide(g, f):
    """across by f, the shades kept"""
    o = []
    for r in g:
        w = len(r); n = max(1, round(w * f)); q = []
        for i in range(n):
            a, b = i * w / n, (i + 1) * w / n; q.append(min(3, int(sum(r[k] * (min(b, k + 1) - max(a, k)) for k in range(int(a), min(w, int(b) + 1)) if min(b, k + 1) > max(a, k)) / (b - a) + .5)))
        o.append(q)
    return o

def emit(name, g, h):
    at, dots = [], []
    for c in sorted(g): at.append("['%s'] = { %d, %d }" % ("\\'" if c == "'" else c, len(g[c][0]), len(dots))); dots += [v for r in g[c] for v in r]; assert len(g[c]) == h
    return 'static const UBYTE %s_dots[] = {%s};\nstatic const Glyph %s[128] = { %s };\n' % (name, ','.join(map(str, dots)), name, ', '.join(at))

if __name__ == '__main__':
    px = page(open(sys.argv[1], 'rb').read()); s = {}
    for top, names, end in ((158, 'abcdefghijklmnopqrstuvwxyz01234', 255), (167, '56789:./+-%ABCDEFGHIJKLMNOP', 255), (176, 'QRSTUVWXYZ', 113)): s.update(small(px, top, names, 9, end))
    s = {c: wide(g, 1.2) for c, g in s.items()}
    # the page has no comma and no apostrophe: made from the full stop
    dot = s['.']; w = len(dot[0]); low = max(y for y in range(9) if any(dot[y])); tail = [v if x < w - 1 else 0 for x, v in enumerate(dot[low])]; none = [0] * w
    s[','] = [none] * (low - 2) + [dot[low], dot[low], tail] + [none] * (8 - low); s["'"] = [none, dot[low], tail] + [none] * 6
    open(sys.argv[2], 'w').write('/* made by tools/mkfont.py from your own copy of the game: do not pass on */\ntypedef struct { UBYTE w; UWORD at; } Glyph;\n' + emit('large', large(px), 17) + emit('small', s, 9))
