#!/usr/bin/env python3
"""hot.py: a second pass over the recompiled code, for the few routines that do most of the work.

usage: hot.py LEAN_DIR SPEC_FILE

Each line of SPEC_FILE is a group:  ENTRY[,ENTRY...] [MEMBER ...]
 - the routines of a group become one C function: jumps and calls between them are gotos
 - guest registers are local variables, written back only where the outside can see them
 - memory is reached without the range check: RAM and the scratchpad sit in one block (lean.h), and these routines
   never touch the hardware. Build with HOT_CHECK to have that, and everything else assumed here, checked as it runs
 - constant and word-aligned addresses are worked out here, which removes most of the 16-bit and 8-bit address swapping
The first pass's version of each entry stays, as NAME_slow, for coming back in at an inner address.
"""
import re, sys, glob, collections
d, spec = sys.argv[1:3]
FN = re.compile(r'^void ((?:func|psx_alias_body)_[0-9A-F]{8}(?:_ps1|_slow)?)\(CPUState ?\* ?cpu(?:, uint32_t entry)?\)\s*\n\{', re.M)
src, where, body = {}, {}, {}
for f in sorted(glob.glob(d + '/lean_[0-9]*.c')):
    s = src[f] = open(f).read(); st = [m.start() for m in FN.finditer(s)] + [len(s)]
    for a, b in zip(st, st[1:]):
        n = FN.match(s, a).group(1)
        where[n] = f; body[n] = s[a:b]
MASK = 0xFFFFFF; SAVED = {16, 17, 18, 19, 20, 21, 22, 23, 28, 29, 30}      # what a called function leaves alone
R = lambda n: 'r%d' % n
def get(n):
    for k in (n + '_slow', n, n + '_ps1'):
        if k in body: return body[k]
    raise SystemExit('no ' + n)

class Block: pass
def parse(name, out):
    b = re.sub(r'/\*.*?\*/', '', get(name), flags=re.S)
    parts = re.split(r'^block_([0-9A-F]{8}):', b, flags=re.M)
    for a, t, nxt in zip(parts[1::2], parts[2::2], parts[3::2] + ['']):
        if a in out: continue
        t = re.sub(r'\bcpu->gpr\[(\d+)\]', r'r\1', t); t = re.sub(r'\bcpu->lo\b', 'r32', t); t = re.sub(r'\bcpu->hi\b', 'r33', t)
        k = Block(); k.addr = a; k.st = []; k.end = []
        depth = 0; t = re.sub(r'\s+', ' ', t).strip()
        if t.endswith('}') and t.count('}') > t.count('{'): t = t[:-1].strip()
        t = re.sub(r'(\} else \{ [^{}]*\}) func_[0-9A-F]{8}\(cpu\); ?;?$', r'\1', t)      # a tail that is never reached
        m = re.search(r'if \((_bc_[0-9A-F]{8})\) \{ (.*?) \} else \{ (.*?) \}\s*;?\s*$', t)
        if m: k.cond, k.end, t = m.group(1), [m.group(2), m.group(3)], t[:m.start()]
        else:
            k.cond = None
            t = re.sub(r'(func_[0-9A-F]{8}\(cpu\); )return; \1;?$', r'\1return;', t); t = re.sub(r'(func_[0-9A-F]{8}\(cpu\);)( ;)?$', r'\1 return;', t)
            m = re.search(r'((?:CALLX?\([^;]*\); goto block_[0-9A-F]{8};)|(?:goto block_[0-9A-F]{8};)|(?:cpu->pc = [^;]*; return;)|(?:(?:func|psx_alias_body)_[0-9A-F]{8}\(cpu\); return;))\s*;?\s*$', t)
            if m: k.end, t = [m.group(1)], t[:m.start()]
            elif nxt: k.end = ['goto block_%s;' % nxt]
            else: raise SystemExit('%s: block %s ends oddly: %s' % (name, a, t[-200:]))
        i = 0
        while t:                                        # statements, keeping { } together
            t = t.strip()
            if not t: break
            if t[0] == ';': t = t[1:]; continue
            j = dep = 0
            while True:
                c = t[j]
                if c == '{': dep += 1
                elif c == '}':
                    dep -= 1
                    if dep == 0: j += 1; break
                elif c == ';' and dep == 0: j += 1; break
                j += 1
            k.st.append(t[:j]); t = t[j:]
        for s in k.st:
            if re.search(r'\breturn\b|\bgoto\b|cpu->(?!gte_data|gte_ctrl)|func_|psx_(?!lw[lr]|sw[lr])', s): raise SystemExit('%s %s: cannot place: %s' % (name, a, s))
        k.irq = []                                      # an interrupt poll on the way out
        for i, e in enumerate(k.end):
            m = re.match(r'IRQ\((\w+)\); (.*)$', e); k.irq.append(m.group(1) if m else None)
            if m: k.end[i] = m.group(2)
            if not re.match(r'goto |CALLX?\(|cpu->pc = |(func|psx_alias_body)_[0-9A-F]{8}\(cpu\); return;', k.end[i]) or 'IRQ' in k.end[i]: raise SystemExit('%s %s: cannot leave by: %s' % (name, a, k.end[i]))
        for i, s in enumerate(k.st):                    # low half with its sign, done as two shifts: say what is meant
            m = re.match(r'r(\d+) = r(\d+) << 16;$', s)
            if not m: continue
            x, y = m.groups()
            for j in range(i + 1, len(k.st)):
                if k.st[j] == 'r%s = (int32_t)r%s >> 16;' % (x, x):
                    if x == y or not any(int(y) in defs(q) for q in k.st[i + 1:j]): k.st[i] = ''; k.st[j] = 'r%s = SEXT(r%s);' % (x, y)
                    break
                if re.search(r'\br%s\b' % x, k.st[j]): break
        k.st = [q for q in k.st if q]
        out[a] = k

MEM = re.compile(r'\b(RW|RH|RB|WW|WH|WB|psx_lwl|psx_lwr|psx_swl|psx_swr)\(r(\d+)(?: \+ (-?\d+))?(?=[,)])')
DEF = re.compile(r'(?<![\w>])r(\d+) = ')
def defs(s): return {int(x) for x in DEF.findall(s)}
def uses_mem(s): return [(m.group(1), int(m.group(2)), int(m.group(3) or 0)) for m in MEM.finditer(s)]

def step(s, al, co):
    """facts after a statement: al = registers holding word-aligned addresses, co = known constants"""
    for op, r, o in uses_mem(s):
        if op in ('RW', 'WW') and o % 4 == 0: al.add(r)
    m = re.match(r'r(\d+) = (.*);$', s); ds = defs(s)
    if not m or len(ds) != 1:
        for r in ds: al.discard(r); co.pop(r, None)
        return
    r, e = int(m.group(1)), m.group(2); v = None; a = False
    if re.match(r'^0x[0-9A-F]+ << 16$', e): v = int(e.split()[0], 16) << 16
    elif re.match(r'^-?\d+$', e): v = int(e) & 0xFFFFFFFF
    elif re.match(r'^0x[0-9A-F]+u?$', e): v = int(e.rstrip('u'), 16)
    elif e == '0u': v = 0
    else:
        m = re.match(r'^r(\d+)$', e)
        if m: v = co.get(int(m.group(1))); a = int(m.group(1)) in al
        m = re.match(r'^r(\d+) \+ (-?\d+)$', e)
        if m:
            q, n = int(m.group(1)), int(m.group(2)); a = q in al and n % 4 == 0
            if q in co: v = (co[q] + n) & 0xFFFFFFFF
        m = re.match(r'^r(\d+) \| 0x([0-9A-F]+)$', e)
        if m:
            q, n = int(m.group(1)), int(m.group(2), 16); a = q in al and n % 4 == 0
            if q in co: v = co[q] | n
        m = re.match(r'^r(\d+) ([+-]) r(\d+)$', e)
        if m:
            q, n = int(m.group(1)), int(m.group(3)); a = (q in al) and (n in al)
            if q in co and n in co: v = (co[q] + (co[n] if m.group(2) == '+' else -co[n])) & 0xFFFFFFFF
        m = re.match(r'^r(\d+) << (\d+)$', e)
        if m: a = int(m.group(2)) >= 2 or int(m.group(1)) in al
        m = re.match(r'^r(\d+) & 0x([0-9A-F]+)$', e)
        if m: a = int(m.group(2), 16) % 4 == 0 or int(m.group(1)) in al
    al.discard(r); co.pop(r, None)
    if v is not None: co[r] = v; a = v % 4 == 0
    if a: al.add(r)

stats = collections.Counter()
def rewrite(k, al, co):
    """the block's statements with the addresses worked out"""
    n = len(k.st); early = [set() for _ in range(n + 1)]
    for i in range(n - 1, -1, -1):                     # a word access further on in the same block proves it as well
        early[i] = {r for r in early[i + 1] if r not in defs(k.st[i])} | {r for op, r, o in uses_mem(k.st[i]) if op in ('RW', 'WW') and o % 4 == 0}
    out = []
    for i, s in enumerate(k.st):
        if re.match(r'IRQ\(', s): out.append('@' + s); continue
        ok = al | early[i]
        def mem(m):
            op, r, o = m.group(1), int(m.group(2)), int(m.group(3) or 0)
            if r in co:
                a = (co[r] + o) & 0x1FFFFFFF
                if not (a < 0x200000 or 0x1F800000 <= a < 0x1F800400): raise SystemExit('block %s: %s reaches hardware at %08X' % (k.addr, op, co[r] + o))
                stats['constant'] += 1; a &= MASK; return 'K%s(r%d, 0x%Xu, %d, 0x%Xu' % (op.replace('psx_', ''), r, co[r], o, a ^ {'RH': 2, 'WH': 2, 'RB': 3, 'WB': 3}.get(op, 0)) if 0 else 'K%s(0x%Xu, r%d, 0x%Xu' % (op.replace('psx_', '').upper(), a, r, co[r])
            if r in ok: stats['aligned'] += 1; return 'A%s(r%d, %d' % (op.replace('psx_', '').upper(), r, o)
            stats['word' if op in ('RW', 'WW') else 'unknown'] += 1; return '%s%s(r%d, %d' % ('A' if op in ('RW', 'WW') else 'U', op.replace('psx_', '').upper(), r, o)
        out.append(MEM.sub(mem, s)); step(s, al, co)
    return out

def group(no, entries, members):
    bl = {}
    for m in entries + members: parse('func_' + m, bl)
    names = set(entries + members)
    # returns: a routine called from inside comes back inside
    rets = {}
    for k in bl.values():
        for e in k.end:
            m = re.match(r'CALL\((?:func_)([0-9A-F]{8}), 0x([0-9A-F]{8})u\)', e)
            if m and m.group(1) in names: rets.setdefault(m.group(1), set()).add(m.group(2))
    allret = sorted(set().union(*rets.values())) if rets else []
    def succ(k):
        r = []
        for e in k.end:
            m = re.match(r'goto block_([0-9A-F]{8});', e)
            if m: r.append((m.group(1), 0)); continue
            m = re.match(r'CALL(X?)\((\w+), 0x([0-9A-F]{8})u\); goto', e)
            if m:
                t = m.group(2)[-8:]
                if not m.group(1) and t in names: r.append((t, 0))
                else: r.append((m.group(3), 1))
                continue
            m = re.match(r'cpu->pc = 0x([0-9A-F]{8})u; return;', e)
            if m and m.group(1) in bl: r.append((m.group(1), 0)); continue
            m = re.match(r'(?:func_)([0-9A-F]{8})\(cpu\); return;', e)
            if m and m.group(1) in bl: r.append((m.group(1), 0)); continue
            if re.match(r'cpu->pc = _jt', e): r += [(a, 0) for a in allret]
        return r
    # facts, forwards, to a fixed point
    fact = {e: ({29}, {}) for e in entries}; dirty = {a: set() for a in bl}; work = list(entries)
    while work:
        a = work.pop(); k = bl[a]; al, co = set(fact[a][0]), dict(fact[a][1]); di = set(dirty[a])
        n = len(k.st)
        for s in k.st:
            di |= defs(s)
            step(s, al, co)
        for t, called in succ(k):
            if t not in bl: raise SystemExit('group %d: %s leads to %s, which is not here' % (no, a, t))
            x, c, y = set(al), dict(co), set(di)
            if called: x &= SAVED; c = {r: v for r, v in c.items() if r in SAVED}; y = set()
            if t in fact:
                x &= fact[t][0]; c = {r: v for r, v in c.items() if fact[t][1].get(r) == v}; y |= dirty[t]
                if x == fact[t][0] and c == fact[t][1] and y == dirty[t]: continue
            fact[t] = (x, c); dirty[t] = y; work.append(t)
    used = sorted({int(x) for a in fact for s in bl[a].st + bl[a].end + [bl[a].cond or ''] for x in re.findall(r'(?<![\w>])r(\d+)\b', s)} | {31})
    slot = lambda r: 'cpu->gpr[%d]' % r if r < 32 else 'cpu->lo' if r == 32 else 'cpu->hi'
    save = lambda di: ' '.join('%s = r%d;' % (slot(r), r) for r in sorted(di))
    o = ['static __attribute__((noinline)) void hot%d(CPUState *cpu, int from)' % no, '{', '    uint8_t *const R = HOT_BASE;']
    o.append('    uint32_t ' + ', '.join('r%d = %s' % (r, slot(r)) for r in used) + ';')
    o.append('#define LOAD%d %s' % (no, ' '.join('r%d = %s;' % (r, slot(r)) for r in used)))
    if len(entries) > 1: o.append('    switch (from) { ' + ' '.join('case %d: goto block_%s;' % (i, e) for i, e in enumerate(entries)) + ' }')
    else: o.append('    goto block_%s;' % entries[0])
    order = sorted(fact)
    for a in order:
        k = bl[a]; al, co = set(fact[a][0]), dict(fact[a][1]); di = set(dirty[a]); o.append('block_%s:;' % a)
        if al or co: o.append('    HOT_KNOW(%s);' % (' && '.join(['!(r%d & 3)' % r for r in sorted(al) if r in used and r not in co] + ['r%d == 0x%Xu' % (r, v) for r, v in sorted(co.items()) if r in used]) or '1'))
        for s, t in zip(k.st, rewrite(k, al, co)):
            di |= defs(s)
            if t[0] == '@':
                pc = re.match(r'@IRQ\((.*)\);', t).group(1)
                o.append('    if (HOT_IRQ) { %s ps_irq_take(cpu, %s); LOAD%d }' % (save(di), pc, no)); di = set(di)
            else: o.append('    ' + t)
        def end(e, irq):
            return ('if (HOT_IRQ) { %s ps_irq_take(cpu, %s); LOAD%d } ' % (save(di), irq, no) if irq else '') + end1(e)
        def end1(e):
            m = re.match(r'goto block_', e)
            if m: return e
            m = re.match(r'(CALLX?)\((\w+), (0x([0-9A-F]{8})u)\); (goto .*)', e)
            if m:
                t = m.group(2)[-8:]
                if m.group(1) == 'CALL' and t in names: return 'goto block_%s;' % t
                f = '%s(cpu)' % m.group(2) if m.group(1) == 'CALL' else 'ps_callx(cpu, %s, %s)' % (m.group(2), m.group(3))
                return '%s %s; BACK(%s); LOAD%d %s' % (save(di), f, m.group(3), no, m.group(5))
            m = re.match(r'cpu->pc = 0x([0-9A-F]{8})u; return;', e)
            if m and m.group(1) in bl: return 'goto block_%s;' % m.group(1)
            m2 = re.match(r'func_([0-9A-F]{8})\(cpu\); return;', e)
            if m2 and m2.group(1) in bl: return 'goto block_%s;' % m2.group(1)
            j = re.match(r'cpu->pc = (_jt_\w+); return;', e)
            sw = 'switch (%s) { %s } ' % (j.group(1), ' '.join('case 0x%su: goto block_%s;' % (x, x) for x in allret)) if j and allret else ''
            return sw + save(di) + ' ' + e
        if k.cond: o.append('    if (%s) { %s } else { %s }' % (k.cond, end(k.end[0], k.irq[0]), end(k.end[1], k.irq[1])))
        else: o.append('    ' + end(k.end[0], k.irq[0]))
    o.append('}')
    for i, e in enumerate(entries): o.append('void func_%s(CPUState *cpu) { if (cpu->pc) func_%s_slow(cpu); else hot%d(cpu, %d); }' % (e, e, no, i))
    return '\n'.join(o) + '\n'

out = '/* made by tools/hot.py */\n#include "lean.h"\n#include "lean_funcs.h"\n#include "hot.h"\n'; ent = []
for no, l in enumerate(x.split('#')[0].split() for x in open(spec) if x.split('#')[0].strip()):
    e = l[0].split(','); ent += e; out += ''.join('void func_%s_slow(CPUState *cpu);\n' % x for x in e) + group(no, e, l[1:])
open(d + '/lean_hot.c', 'w').write(out)
for f, s in src.items():
    t = s
    for e in ent: t = re.sub(r'^void func_%s\(CPUState' % e, 'void func_%s_slow(CPUState' % e, t, flags=re.M)
    for n in re.findall(r'^void func_([0-9A-F]{8})_slow\(', t, re.M):
        if n not in ent: t = re.sub(r'^void func_%s_slow\(' % n, 'void func_%s(' % n, t, flags=re.M)      # no longer in the list
    if t != s: open(f, 'w').write(t); print('changed', f.split('/')[-1][:-2])
print('hot:', len(ent), 'entries', dict(stats))
