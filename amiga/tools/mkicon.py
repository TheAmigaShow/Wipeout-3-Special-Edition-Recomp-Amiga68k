#!/usr/bin/env python3
"""Icons lettered in the game's own font.

  mkicon.py vram.raw OUTDIR

vram.raw is the PlayStation's video memory (1024x512 words, little endian) while the game's menus are up: your own copy of the game supplies the
letters, none are kept here. Writes a drawer icon and a program icon that say WO3SE and a text icon that says readme, black on nothing. Each
holds a four-colour picture for Workbench 2 and 3 and a colour one (OS 3.5 format) without a frame for later ones.
"""
import struct, sys

FONT = (576, 256)               # where the font's page lies; 4 bits a dot, dot value 0 is ink
UP, DOWN = 8, 26                # first line of the two rows of large letters, 12 dots high
ROWS = ((UP, 'abcdefghijklmnopqrstu'), (DOWN, 'vwxyz0123456789'))

def page(vram):
    return [[(struct.unpack_from('<H', vram, ((FONT[1] + y) * 1024 + FONT[0] + x // 4) * 2)[0] >> (x % 4 * 4) & 15) == 0 for x in range(256)] for y in range(64)]

def letters(p, name, up=0):
    """the letters of a word; there is always an empty column between two on the page. up: lines above the row to take along, for the stem of a d"""
    row = {}
    for top, names in ROWS:
        runs, on = [], False
        for x in range(256):
            ink = any(p[y][x] for y in range(top, top + 12))
            if ink and not on: runs.append([x, x])
            if ink: runs[-1][1] = x
            on = ink
        for c, (a, b) in zip(names, runs): row[c] = (top, a, b)
    return [[p[y][row[c][1]:row[c][2] + 1] for y in range(row[c][0] - up, row[c][0] + 12)] for c in name]

def word(gl, gap, zoom, padx, pady):
    w = sum(len(g[0]) for g in gl) + gap * (len(gl) - 1); h = len(gl[0]); W, H = w * zoom + 2 * padx, h * zoom + 2 * pady; im = [[0] * W for _ in range(H)]; x = 0
    for g in gl:
        for j in range(h):
            for i in range(len(g[0])):
                if g[j][i]:
                    for b in range(zoom):
                        for a in range(zoom): im[pady + j * zoom + b][padx + (x + i) * zoom + a] = 1
        x += len(g[0]) + gap
    return im

def planar(im, ink, ground):
    W, H = len(im[0]), len(im); out = b''
    for bit in (1, 2):
        for row in im:
            v = [(ink if q else ground) & bit != 0 for q in row] + [0] * (-W % 16)
            out += bytes(sum(v[i + k] << (7 - k) for k in range(8)) for i in range(0, len(v), 8))
    return struct.pack('>5hIBBI', 0, 0, W, H, 2, 1, 3, 0, 0) + out

def pack(vals, bits):
    """the run-length code of colour icons: a byte of control, then dots of so many bits each, all in one string of bits"""
    s = []; put = lambda v, n: s.extend(v >> (n - 1 - k) & 1 for k in range(n)); i = 0; lit = []
    def flush():
        while lit:
            put(len(lit[:128]) - 1, 8)
            for v in lit[:128]: put(v, bits)
            del lit[:128]
    while i < len(vals):
        n = 1
        while i + n < len(vals) and n < 128 and vals[i + n] == vals[i]: n += 1
        if n > 2: flush(); put(257 - n, 8); put(vals[i], bits)
        else: lit.extend(vals[i:i + n])
        i += n
    flush(); s += [0] * (-len(s) % 8); return bytes(sum(s[i + k] << (7 - k) for k in range(8)) for i in range(0, len(s), 8))

def chunk(n, d): return n + struct.pack('>I', len(d)) + d + b'\0' * (len(d) & 1)

def colour(im, inks):
    W, H = len(im[0]), len(im); body = b'ICON' + chunk(b'FACE', struct.pack('>4BH', W - 1, H - 1, 1, 0x11, 3 * 2 - 1)); dots = pack([q for r in im for q in r], 1)
    for ink in inks: pal = bytes((0x95, 0x95, 0x95) + ink); body += chunk(b'IMAG', struct.pack('>6BHH', 0, 1, 3, 1, 0, 1, len(dots) - 1, len(pal) - 1) + dots + pal)
    return b'FORM' + struct.pack('>I', len(body)) + body

def text(s): b = s.encode('ascii') + b'\0'; return struct.pack('>I', len(b)) + b

DISK, DRAWER, TOOL, PROJECT = 1, 2, 3, 4
def icon(im, kind, tool=None, types=None, stack=4096, pos=None, window=None):
    W, H = len(im[0]), len(im); x, y = pos or (0x80000000, 0x80000000)
    b = struct.pack('>HHI4h3HIIIiIHI', 0xE310, 1, 0, 0, 0, W, H + 1, 6, 3, 1, 1, 1, 0, 0, 0, 0, 1)
    b += struct.pack('>BBIIIIIII', kind, 0, tool is not None, types is not None, x, y, window is not None, 0, stack); assert len(b) == 78
    if window: b += struct.pack('>4hBBII5I2h2HHii', *window, 255, 255, 0, 0x0240027F, 0, 0, 0, 0, 0, 90, 40, 65535, 65535, 1, 0, 0)
    b += planar(im, 1, 0) + planar(im, 2, 3)            # black on the background; white on blue when selected
    if tool is not None: b += text(tool)
    if types is not None: b += struct.pack('>I', 4 * (len(types) + 1)) + b''.join(map(text, types))
    if window: b += struct.pack('>IH', 1, 1)            # show the icons only
    return b + colour(im, ((0, 0, 0), (255, 255, 255)))

if __name__ == '__main__':
    p = page(open(sys.argv[1], 'rb').read()); out = sys.argv[2]
    big = word(letters(p, 'wo3se'), 2, 2, 4, 3); small = word(letters(p, 'readme', 3), 1, 1, 4, 3)
    save = lambda n, b: open(out + '/' + n + '.info', 'wb').write(b)
    save('WO3SE', icon(big, DRAWER, window=(40, 40, 400, 150)))
    save('W3', icon(big, TOOL, stack=32768, pos=(24, 12), types=['(MENU=OFF)', '(SCREEN=LOW, WIDE, TALL, NORMAL, HIGH, 800, 1024 or AGA)', '(RATE=25, 30 or MAX)', '(PLAYERS=TWO or PADS)', '(SOUND=AMIGUS)', '(TEST)']))
    save('ReadMe', icon(small, PROJECT, tool='SYS:Utilities/MultiView', pos=(216, 21)))
