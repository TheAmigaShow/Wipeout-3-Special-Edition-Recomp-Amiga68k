#!/usr/bin/env python3
"""lint68.py: look for a fault that GCC 13 for the 68k can make: using d0, d1, a0 or a1 after a call as if the call had kept them.
usage: lint68.py OBJDUMP FILE.o ...     (d0 may hold the answer of a function that gives one)"""
import re, subprocess, sys
OD = sys.argv[1]; bad = 0; REG = {'d0': 1, 'd1': 2, 'a0': 4, 'a1': 8}
VOID = re.compile(r'^(o\d_)?(func_|psx_alias|hot\d|lg_(rtp|nclip|avsz|other|write)|ps_slow_w|ps_irq_take|ps_callx|memcpy|memset)')
LINE = re.compile(r'^\s*([0-9a-f]+):\t(\S+)\s*(.*)$'); RUSE = re.compile(r'%(d0|d1|a0|a1)\b')
def mask(s): return sum(REG[r] for r in set(RUSE.findall(s)))
def rng(s):
    m = 0
    for a, b in re.findall(r'%([da]\d|sp|fp)(?:-%([da]\d|sp|fp))?', s):
        a = {'sp': 'a7', 'fp': 'a6'}.get(a, a); b = {'sp': 'a7', 'fp': 'a6'}.get(b, b)
        for r, v in REG.items():
            if (r == a) or (b and r[0] == a[0] == b[0] and a[1] <= r[1] <= b[1]): m |= v
    return m
unk = set()
def split(s):
    out, d, c = [], 0, ''
    for ch in s:
        d += ch in '(['; d -= ch in ')]'
        if ch == ',' and d == 0: out.append(c); c = ''
        else: c += ch
    if c: out.append(c)
    return [x.strip() for x in out]
def effect(op, args):
    """(registers read, registers written)"""
    a = split(args); plain = lambda x: re.match(r'^%[da]\d$', x)
    if not a: return 0, 0
    if op in ('subl', 'subal', 'eorl') and len(a) == 2 and a[0] == a[1]: return 0, mask(a[1])
    if op.startswith('movem'):
        if '@' in a[0] or a[0].startswith('0x') or '(' in a[0]: return mask(a[0]), rng(a[1])
        return rng(a[0]) | mask(a[1]), 0
    if op.startswith(('tst', 'cmp', 'btst', 'pea', 'jsr', 'jmp', 'bftst')) : return sum(mask(x) for x in [args]), 0
    d = a[-1]; src = mask(','.join(a[:-1]))
    if op.startswith(('clr', 's')) and len(a) == 1 and not op.startswith(('swap', 'sub')): return (0, mask(d)) if plain(d) else (mask(d), 0)
    if op.startswith(('exg',)): return mask(args), mask(args)
    if op.startswith(('muls', 'mulu', 'divsll', 'divull')) and len(a) == 3: return mask(a[0]) | mask(d), mask(a[1]) | mask(d)
    if op.startswith(('muls', 'mulu', 'divs', 'divu')) and ':' in d: return src | mask(d.split(':')[-1]) , mask(d)
    if op.startswith(('move', 'lea', 'bfext', 'bfffo', 'fmove', 'mvs', 'mvz')) and len(a) > 1: return (src, mask(d)) if plain(d) else (src | mask(d), 0)
    if op in ('subl', 'subal', 'eorl') and len(a) == 2 and a[0] == a[1]: return 0, mask(d)
    return src | mask(d), mask(d) if plain(d) else 0
def check(name, ins, f):
    global bad
    idx = {i[0]: k for k, i in enumerate(ins)}; inn = [None] * len(ins); work = [(0, 0, {})]; said = {}; unk = set()
    while work:
        k, st, org = work.pop(); org = dict(org)
        while k < len(ins):
            if inn[k] is not None:
                if inn[k] | st == inn[k]: break
                st |= inn[k]
            inn[k] = st; ad, op, args, rel = ins[k]
            if op.startswith(('bsr', 'jsr', 'jbsr')):
                if mask(args) & st: said[k] = org.get(mask(args) & st)
                m = re.match(r'^%(a\d|fp)@$', args)
                if m:                                  # through a register: which function was put there?
                    c = {i[3] for i in ins if i[3] and split(i[2])[-1:] == ['%' + m.group(1)] and i[1] in ('lea', 'moveal')}; v = [i for i in ins[max(0, k - 12):k] if split(i[2])[-1:] == ['%' + m.group(1)]]
                    if v and v[-1][3]: rel = v[-1][3]
                    elif len(c) == 1 and not v: rel = c.pop()
                    elif v and re.match(r'^%[da]\d$', split(v[-1][2])[0]):
                        q = split(v[-1][2])[0]; c = {i[3] for i in ins if i[3] and split(i[2])[-1:] == [q]}; rel = c.pop() if len(c) == 1 else ''
                    n = 0                              # two things handed over, the second a size: a hardware read, which answers in d0
                    for i in reversed(ins[max(0, k - 12):k]):
                        if i[1].startswith(('jsr', 'bsr')): break
                        if i[1] == 'pea' and i[2] in ('1', '2', '4'): rel = 'ps_slow_r' if n == 1 else 'ps_slow_w'; break
                        n += '%sp@-' in i[2] or i[1] == 'pea'
                t = rel or args; m = re.search(r'<([^>+]+)', t); t = m.group(1) if m else rel or ''
                st = 15 if VOID.match(t) or (not t and 'lean' in f) else 14
                if t.startswith('__') : st = 12
                if 'lean' not in f: st &= 10           # other code: functions may answer in d0 or a0
                if t.startswith('%') and 'lean' in f: st = 15; unk.add(k)
                for b in (1, 2, 4, 8): org[b] = k
                k += 1; continue
            r, w = effect(op, args)
            if r & st == 1 and op == 'tstl' and args == '%d0' and any(x[1].startswith('jsr') for x in ins[max(0, k - 2):k]): r = 0      # ps_fix(): did it find its way back?
            if r & st: said[k] = org.get(r & st & -(r & st))
            st &= ~w
            if op.startswith(('rts', 'rte')): break
            m = re.match(r'^(b[a-z]+|j[a-z]+|db[a-z]+|bra)', op); t = re.match(r'^([0-9a-f]+) <', args.split(',')[-1].strip()) if m else None
            if t and not op.startswith('bf'):
                j = idx.get(int(t.group(1), 16))
                if j is not None: work.append((j, st, org))
                if op.startswith(('bra', 'jmp', 'jra')): break
            elif op.startswith('jmp'): break
            k += 1
    for k in sorted(said): print('%s %s %x: %s %s   after the call%s at %x' % (f.split('/')[-1], name, ins[k][0], ins[k][1], ins[k][2], ' (to an unknown place)' if said[k] in unk else '', ins[said[k]][0] if said[k] is not None else 0)); bad += 1
for f in sys.argv[2:]:
    name, ins = None, []
    for l in subprocess.run([OD, '-dr', f], capture_output=True, text=True).stdout.split('\n'):
        m = re.match(r'^[0-9a-f]+ <(.+)>:', l)
        if m:
            if ins: check(name, ins, f)
            name, ins = m.group(1), []; continue
        m = re.match(r'^\s*[0-9a-f]+: R_68K_\S+\s+(\S+)', l)
        if m:
            if ins: ins[-1][3] = m.group(1).split('+')[0]
            continue
        m = re.match(r'^\s*([0-9a-f]+):\t(?:[0-9a-f]{4} )+\s*(?:\t(\S+)\s*(.*))?$', l)
        if m and m.group(2): ins.append([int(m.group(1), 16), m.group(2), re.sub(r' <[^>]*>', '', m.group(3)) if not re.match(r'^(b[a-eg-z]|j|db)', m.group(2)) else m.group(3), ''])
    if ins: check(name, ins, f)
print('%d places' % bad)
