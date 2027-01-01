#!/usr/bin/env python3
"""shifts68.py IN.s OUT.s: shifts that emulated 68k processors are quick at.

WinUAE's JIT has to imitate what a shift does to the X flag. A shift by a count in a register, and any shift to
the left, costs it dozens of instructions, unless something later in the same run of code (up to the next
branch) sets X again. A multiplication whose flags nobody replaces before the next branch is not compiled at
all. GCC knows nothing of this, and uses such shifts all over in short loops.

This goes over GCC's output. A count that is known becomes one or two shifts by a constant, or a swap; a left
shift whose X would be wanted becomes an addition or a rotation; the constant's register is dropped if nothing
else needs it. The result is the same in every bit but X, C and V, and it is only done where those are not
looked at. A real 68060 does not mind either way."""
import re, sys, collections

CC = {'eq', 'ne', 'mi', 'pl'}
ANY = CC | {'cs', 'cc', 'hi', 'ls', 'vs', 'vc', 'ge', 'lt', 'gt', 'le', 'hs', 'lo'}
QUIET = {'lea', 'pea', 'movem.l', 'movem.w', 'nop', 'link.w', 'link.l', 'unlk', 'exg', 'exg.l', 'adda.l', 'adda.w', 'suba.l', 'suba.w', 'movea.l', 'movea.w'}
XSET = {'add', 'addi', 'addq', 'sub', 'subi', 'subq', 'neg', 'lsl', 'asl', 'lsr', 'asr'}
XUSE = {'addx', 'subx', 'negx', 'roxl', 'roxr', 'abcd', 'sbcd', 'nbcd'}
ONE = {'swap', 'neg', 'not', 'ext', 'extb', 'negx'}
NOWRITE = {'cmp', 'cmpi', 'cmpa', 'cmpm', 'tst', 'btst', 'pea', 'chk'}
REG = re.compile(r'%d([0-7])')


def split(s):
    out, d, c = [], 0, ''
    for ch in s:
        if ch == '(': d += 1
        elif ch == ')': d -= 1
        if ch == ',' and not d: out.append(c.strip()); c = ''
        else: c += ch
    if c.strip(): out.append(c.strip())
    return out


class Ins:
    __slots__ = ('t', 'op', 'base', 'size', 'a', 'kind', 'cond', 'to')

    def __init__(self, text):
        self.t = text; f = text.split(None, 1); self.op = f[0]; self.a = split(f[1]) if len(f) > 1 else []
        self.base, _, self.size = self.op.partition('.'); self.kind = ''; self.cond = self.to = None; b = self.base
        if b in ('rts', 'rte', 'rtd'): self.kind = 'end'
        elif b in ('jsr', 'jbsr', 'bsr'): self.kind = 'call'
        elif b in ('jra', 'bra', 'jmp', 'jbra'): self.kind = 'jump'; self.to = self.a[0]
        elif b[:2] == 'db' and len(b) > 2: self.kind = 'loop'; self.cond = b[2:]; self.to = self.a[-1]
        elif b[0] in 'jb' and b[1:] in ANY: self.kind = 'if'; self.cond = b[1:]; self.to = self.a[0]
        elif b[0] == 's' and b[1:] in ANY: self.kind = 'set'; self.cond = b[1:]

    def to_address(self): return bool(self.a) and re.fullmatch(r'%(a[0-7]|sp|fp)', self.a[-1]) is not None
    def quiet(self): return self.op in QUIET or (self.to_address() and self.base in ('move', 'add', 'sub', 'addq', 'subq', 'adda', 'suba', 'movea'))


def writes(i):
    """data registers changed"""
    if i.kind == 'call': return {0, 1}
    if i.kind in ('end', 'jump', 'if'): return set()
    if i.base == 'movem': return set(range(8))
    if i.base in NOWRITE: return set()
    if i.base == 'exg': return {int(x) for a in i.a for x in REG.findall(a)}
    r = set()
    if i.a:
        m = re.fullmatch(r'%d([0-7])(:%d([0-7]))?', i.a[-1])
        if m: r.add(int(m.group(1))); m.group(3) and r.add(int(m.group(3)))
    if i.kind == 'loop': r |= {int(x) for x in REG.findall(i.a[0])}
    return r


def reads(i):
    """data registers looked at, or perhaps so"""
    if i.kind in ('call',): return {0, 1} | {int(x) for a in i.a for x in REG.findall(a)}
    if i.kind == 'end': return set(range(8))
    if i.base == 'movem':
        return set() if len(i.a) == 2 and i.a[1][0] in '#%' and i.a[0].endswith('+') else set(range(8))
    r = {int(x) for a in i.a for x in REG.findall(a)}
    if i.a and re.fullmatch(r'%d[0-7]', i.a[-1]) and (i.base == 'moveq' or i.op in ('move.l', 'clr.l')):
        d = int(i.a[-1][2]); r = {int(x) for a in i.a[:-1] for x in REG.findall(a)}
    return r


def movem_loads(i):
    if i.base == 'movem' and len(i.a) == 2 and i.a[0].endswith('+') and i.a[1][0] == '#':
        m = int(i.a[1][1:], 0); return {k for k in range(8) if m >> k & 1}
    return set()


def function(lines):
    """lines: [text or Ins]; returns the new text lines and how many were changed"""
    ins = [(k, l) for k, l in enumerate(lines) if isinstance(l, Ins)]
    if not any(l.base in ('lsl', 'asl', 'lsr', 'asr', 'muls', 'mulu') for _, l in ins): return None
    n = len(ins); at = {}; taken = set(); k = 0
    for j, l in enumerate(lines):
        if isinstance(l, Ins): k += 1
        elif l and l[0] not in ' \t#' and l.endswith(':'): at[l[:-1]] = k
        elif isinstance(l, str) and re.match(r'\s*\.(word|long|short)', l): taken |= set(re.findall(r'\.L\w+', l))
    for _, l in ins:
        if l.kind not in ('if', 'loop') and not (l.kind == 'jump' and l.to in at):
            for a in l.a: taken |= set(re.findall(r'\.L\w+', a))
    I = [l for _, l in ins]
    succ = []
    for j, l in enumerate(I):
        s = []
        if l.kind in ('if', 'loop', 'jump') and l.to in at: s.append(at[l.to])
        if l.kind not in ('end', 'jump') and j + 1 < n: s.append(j + 1)
        succ.append([x for x in s if x < n])
    # --- which registers hold a known number
    counts = [j for j, l in enumerate(I) if l.base in ('lsl', 'asl', 'lsr', 'asr') and len(l.a) == 2 and l.a[0][0] == '%']
    val = {}
    if counts:
        TOP = object(); st = [None] * n; work = collections.deque(); none = (None,) * 8
        for e in {0} | {at[t] for t in taken if t in at and at[t] < n}: st[e] = none; work.append(e)
        W = [writes(l) for l in I]
        while work:
            j = work.popleft(); s = st[j]; l = I[j]
            if W[j]:
                s = list(s)
                for r in W[j]: s[r] = None
                if l.base == 'moveq' and l.a[0][0] == '#': s[int(l.a[1][2])] = int(l.a[0][1:], 0)
                s = tuple(s)
            for x in succ[j]:
                o = st[x]; m = s if o is None else tuple(a if a == b else None for a, b in zip(o, s))
                if m != o: st[x] = m; work.append(x)
        for j in counts:
            if st[j] is not None: v = st[j][int(I[j].a[0][2])]; v is not None and val.__setitem__(j, v)
    # --- replace, from the end back
    out = {}; changed = 0
    new = [[l] for l in I]

    def after(j):
        """what becomes of the flags: (who looks at N and Z or at C, is X set again before the next branch, and are the others)"""
        need = None; x = False; seen = False; k = j + 1; first = True
        while k < n:
            for l in new[k]:
                if first:
                    if l.kind in ('if', 'set') or l.kind == 'loop' and l.cond not in ('ra', 'f'):
                        if l.cond in CC or l.cond in ('ge', 'lt', 'gt', 'le'): need = need or 'nz'
                        else: return 'c', False, False
                    elif l.kind: first = False
                    elif not l.quiet(): first = False
                if l.base in XUSE: return 'c', False, False
                if l.kind in ('if', 'loop', 'jump', 'call', 'end'): return need, x, seen
                if not l.quiet() and l.kind != 'set': seen = True
                if l.base in XSET and not l.to_address(): return need, True, True
            k += 1
        return need, x, seen

    for j in range(n - 1, -1, -1):
        l = I[j]
        if l.base in ('muls', 'mulu') and l.size == 'l' and re.fullmatch(r'%d[0-7]', l.a[-1]):
            need, x, seen = after(j)
            if not seen or need == 'nz': new[j] = [l, Ins('tst.l ' + l.a[-1])]; changed += 1
            continue
        if l.base not in ('lsl', 'asl', 'lsr', 'asr') or len(l.a) != 2 or not re.fullmatch(r'%d[0-7]', l.a[1]) or l.size not in 'lw': continue
        left = l.base[2] == 'l'; r = l.a[1]; c = int(l.a[0][1:], 0) if l.a[0][0] == '#' else val.get(j)
        known = l.a[0][0] == '#'
        if c is None and not known:      # a count nobody knows: then at least something after it that sets X
            need, x, seen = after(j)
            if need != 'c' and not x and l.size == 'l': new[j] = [l, Ins('add.l #0,' + r)]; changed += 1
            continue
        if c is None or c < 1 or c > (31 if l.size == 'l' else 15) or (known and not left): continue
        need, x, seen = after(j)
        if need == 'c' or (known and x): continue
        z = '.' + l.size; B = l.base; full = 0xFFFFFFFF if l.size == 'l' else 0xFFFF; w = 32 if l.size == 'l' else 16
        mask = (full << c) & full; s = lambda v: '#%d' % (v - (1 << w) if v >> (w - 1) and w == 32 else v)
        if left:
            if x and c <= 8: q = ['%s%s #%d,%s' % (B, z, c, r)]
            elif x and c < 16 and w == 32: q = ['lsl.l #8,' + r, 'lsl.l #%d,%s' % (c - 8, r)]
            elif c <= 2: q = ['add%s %s,%s' % (z, r, r)] * c
            elif c <= 8: q = ['rol%s #%d,%s' % (z, c, r), 'and%s %s,%s' % (z, s(mask), r)]
            elif w == 16: q = ['ror.w #%d,%s' % (16 - c, r), 'and.w %s,%s' % (s(mask), r)]
            elif c < 16: q = ['swap ' + r, 'ror.l #%d,%s' % (16 - c, r), 'and.l %s,%s' % (s(mask), r)]
            elif c == 16: q = ['swap ' + r, 'clr.w ' + r] + (['tst.l ' + r] if need else [])
            elif c < 24: q = ['ror.l #8,' + r, 'ror.l #%d,%s' % (24 - c, r), 'and.l %s,%s' % (s(mask), r)]
            else: q = ['ror.l #%d,%s' % (32 - c, r), 'and.l %s,%s' % (s(mask), r)]
        elif w == 16 or c < 16:
            q = ['%s%s #%d,%s' % (B, z, c, r)] if c <= 8 else ['%s%s #8,%s' % (B, z, r), '%s%s #%d,%s' % (B, z, c - 8, r)]
        elif B == 'lsr':
            q = ['clr.w ' + r, 'swap ' + r] + (['lsr.l #%d,%s' % (c - 16, r)] if c > 16 else []) if c < 24 else ['rol.l #%d,%s' % (32 - c, r), 'and.l #%d,%s' % ((1 << (32 - c)) - 1, r)]
        elif c == 31: q = ['add.l %s,%s' % (r, r), 'subx.l %s,%s' % (r, r)]
        else: q = ['swap ' + r, 'ext.l ' + r] + (['asr.l #%d,%s' % (min(c - 16, 8), r)] if c > 16 else []) + (['asr.l #%d,%s' % (c - 24, r)] if c > 24 else [])
        new[j] = [Ins(t) for t in q]; changed += 1
    if not changed and not any(l.base == 'btst' for l in I): return None
    # --- constants nobody reads any more, and registers to spare for a bit test
    tests = [j for j, q in enumerate(new) if len(q) == 1 and q[0].base == 'btst' and q[0].a[0][0] == '#']
    if val or tests:
        done = {int(I[j].a[0][2]) for j in val if new[j][0] is not I[j]}
        R = [set().union(*[reads(l) for l in q]) for q in new]; K = []
        for j, q in enumerate(new):
            l = q[0]; k = set()
            if len(q) == 1 and l.a and re.fullmatch(r'%d[0-7]', l.a[-1]) and (l.base == 'moveq' or l.op in ('move.l', 'clr.l')): k = {int(l.a[-1][2])} - R[j]
            K.append(k | movem_loads(l))
        live = [set() for _ in range(n)]; pred = [[] for _ in range(n)]
        for j in range(n):
            for x in succ[j]: pred[x].append(j)
        allr = set(range(8)); outl = [set() for _ in range(n)]
        work = collections.deque(range(n - 1, -1, -1)); inq = [True] * n
        while work:
            j = work.popleft(); inq[j] = False; l = new[j][0]; o = set().union(*[live[x] for x in succ[j]]) if succ[j] else set()
            if l.kind == 'end' or (l.kind == 'jump' and l.to not in at): o = allr
            outl[j] = o; v = R[j] | (o - K[j])
            if v != live[j]:
                live[j] = v
                for p in pred[j]:
                    if not inq[p]: inq[p] = True; work.append(p)
        for j, q in enumerate(new):
            l = q[0]
            if len(q) == 1 and l.base == 'moveq' and int(l.a[1][2]) in done and int(l.a[1][2]) not in outl[j]: new[j] = []
        # BTST leaves N, V and C alone, so the JIT has to fetch them back from memory. An AND does as well, if there is a register for it
        mine = {0, 1}.union(*[writes(l) for q in new for l in q if l.base != 'movem'])
        for j in tests:
            l = I[j]; k = j + 1
            while k < n and len(new[k]) == 1 and I[k].quiet(): k += 1
            if k >= n or I[k].kind not in ('if', 'set') or I[k].cond not in ('eq', 'ne') or not new[k]: continue
            b = int(l.a[0][1:], 0); m = re.fullmatch(r'%d[0-7]', l.a[1]); w = 31 if m else 7; b &= w
            if m and int(l.a[1][2]) not in outl[j]: new[j] = [Ins('and.l #%d,%s' % ((1 << b) - (1 << 32 if b == 31 else 0), l.a[1]))]; changed += 1; continue
            free = sorted(mine - outl[j] - reads(l) - set().union(*[reads(I[x]) | writes(I[x]) for x in range(j + 1, k + 1)]))
            if not free: continue
            r = '%%d%d' % free[0]; changed += 1
            if not m: new[j] = [Ins('moveq #%d,%s' % ((1 << b) - (256 if b == 7 else 0), r)), Ins('and.b %s,%s' % (l.a[1], r))]
            elif b < 7: new[j] = [Ins('moveq #%d,%s' % (1 << b, r)), Ins('and.l %s,%s' % (l.a[1], r))]
            else: new[j] = [Ins('move.l %s,%s' % (l.a[1], r)), Ins('and.l #%d,%s' % ((1 << b) - (1 << 32 if b == 31 else 0), r))]
    if not changed: return None
    res = list(lines)
    for (k, l), q in zip(ins, new):
        if len(q) != 1 or q[0] is not l: res[k] = '\n'.join('\t' + x.t for x in q)
    return res, changed


def main(src, dst):
    out = []; cur = None; total = 0
    for l in open(src):
        l = l.rstrip('\n'); s = l.strip()
        if s.startswith('.type') and '@function' in s and cur is None: cur = []; out.append(l); continue
        if cur is not None and s.startswith('.size'):
            r = function(cur)
            if r: cur, c = r; total += c
            out += [x if isinstance(x, str) else '\t' + x.t for x in cur]; cur = None; out.append(l); continue
        if cur is None: out.append(l); continue
        if not s or s[0] in '#.' or s.endswith(':'): cur.append(l); continue
        for p in s.split(';'):
            if p.strip(): cur.append(Ins(p.strip()))
    if cur: out += [x if isinstance(x, str) else '\t' + x.t for x in cur]
    open(dst, 'w').write('\n'.join(out) + '\n'); return total


def run(ins, v):
    """what one data register holds after these, and N and Z"""
    M = 0xFFFFFFFF; x = 0; fl = None
    for l in ins:
        w = {'l': 32, 'w': 16, '': 32}[l.size]; m = (1 << w) - 1; p = v & m; k = int(l.a[0][1:], 0) if l.a[0][0] == '#' else None; b = l.base
        if b in ('lsl', 'asl'): x = p >> (w - k) & 1; p = p << k
        elif b == 'lsr': x = p >> (k - 1) & 1; p = p >> k
        elif b == 'asr': q = p - (1 << w) if p >> (w - 1) else p; x = q >> (k - 1) & 1; p = q >> k
        elif b == 'rol': p = p << k | p >> (w - k)
        elif b == 'ror': p = p >> k | p << (w - k)
        elif b == 'and': p &= k
        elif b == 'add': p += p; x = p >> w & 1
        elif b == 'subx': p = -x
        elif b == 'swap': p = p >> 16 | p << 16
        elif b == 'clr': p = 0
        elif b == 'ext': p = v & 0xFFFF; p = p - 65536 if p & 32768 else p
        elif b != 'tst': raise SystemExit('test: ' + b)
        p &= m; v = v & ~m & M | p; fl = (p >> (w - 1), p == 0)
    return v, fl


def test():
    """every shift there is, in each of the places it may stand in, on many numbers"""
    import random; n = 0; V = [0, 1, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 0x8000, 0xFFFF, 0x10000, 0xFFFF0000] + [1 << k for k in range(32)] + [random.getrandbits(32) for _ in range(200)]
    for b in ('lsl', 'asl', 'lsr', 'asr'):
        for size in 'lw':
            for c in range(1, 32 if size == 'l' else 16):
                for end in (['\trts'], ['\tadd.l %d2,%d3', '\trts'], ['\tjeq .L1', '.L1:', '\tmoveq #0,%d4', '\trts'], ['\tjeq .L1', '.L1:', '\tadd.l %d2,%d3', '\trts']):
                    for reg in (0, 1):
                        if not reg and c > 8: continue
                        text = (['\tmoveq #%d,%%d1' % c] if reg else []) + ['\t%s.%s %s,%%d0' % (b, size, '%d1' if reg else '#%d' % c)] + end
                        r = function([Ins(t.strip()) if t[0] == '\t' else t for t in text]); ref = [Ins('%s.%s #%d,%%d0' % (b, size, c))]
                        if not r: continue
                        got = [Ins(t.strip()) for x in r[0] if isinstance(x, str) for t in x.split('\n') if '%d0' in t]; nz = 'jeq' in end[0]; n += 1
                        for v in V:
                            A, B = run(ref, v), run(got, v)
                            if A[0] != B[0] or nz and A[1] != B[1]: raise SystemExit('wrong: %s %x gives %x, not %x: %s' % (ref[0].t, v, B[0], A[0], [g.t for g in got]))
    print('shifts68: %d replacements are right' % n)


if __name__ == '__main__' and sys.argv[1:] == ['--test']: test(); sys.exit()
if __name__ == '__main__': print('%s: %d places' % (sys.argv[1], main(sys.argv[1], sys.argv[2])))
