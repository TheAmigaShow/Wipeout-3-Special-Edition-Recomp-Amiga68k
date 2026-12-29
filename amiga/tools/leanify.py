#!/usr/bin/env python3
"""leanify.py: turn psxrecomp-game output into lean C for the 68k runtime.

usage: leanify.py GEN_DIR OUT_DIR [OVERLAY_GEN_DIR:LO:HI ...] [--replace=ADDR,...]
--replace: src/hle.c and src/smooth.c have their own versions of these; the original is kept as func_ADDR_ps1 (o1_func_ADDR_ps1 in an overlay)
Code overlays replace guest addresses LO..HI at run time. Their functions get an
"o1_" (o2_ ...) prefix; anything calling into LO..HI goes through the dispatcher,
which picks whichever version is in memory.

 - strips cycle/cosim/debug scaffolding, keeps per-block instruction counts (BLK)
 - guest loads/stores become inline word-swapped RAM accesses (lean.h)
 - jal/jalr become nested host calls, with fall-back to the trampoline when a
   callee does not come back to its return address (thread switch, longjmp)
 - interrupt polls stay only on backward branches
 - HI is only computed in functions that read it
"""
import re, sys, os, glob
repl = [a for x in sys.argv if x.startswith('--replace=') for a in x[10:].upper().split(',')]; sys.argv = [x for x in sys.argv if not x.startswith('--replace=')]
gen, out = sys.argv[1:3]
ovl = [(d, int(l, 16), int(h, 16)) for d, l, h in (a.split(':') for a in sys.argv[3:])]
inovl = lambda a: any(l <= a < h for _, l, h in ovl)
os.makedirs(out, exist_ok=True)
FN = re.compile(r'^void ((?:func|psx_alias_body)_[0-9A-F]{8})\(CPUState\* cpu(?:, uint32_t entry)?\)\s*\n\{', re.M)
funcs, stats = set(), dict(jal=0, jalr=0, ext=0, irq_kept=0, irq_cut=0, hi_cut=0)

def strip(s):
    s = re.sub(r'#ifdef PSX_COSIM\n.*?#endif[^\n]*\n', '', s, flags=re.S)
    s = re.sub(r'#ifndef PSX_NO_DEBUG_TOOLS\n.*?#endif[^\n]*\n', '', s, flags=re.S)
    s = re.sub(r'if \(psx_slice_block\(cpu, 0x[0-9A-F]+u, (\d+)u, \d+\)\) return;', r'@BLK(\1)', s)
    def cyc(m):
        return ''.join('    BLK(%s);\n' % n for n in re.findall(r'@BLK\((\d+)\)', m.group(0)))
    s = re.sub(r'#if(?:def PSX_ENABLE_BLOCK_CYCLES| defined\(PSX_ENABLE_BLOCK_CYCLES\)[^\n]*)\n.*?#endif[^\n]*\n', cyc, s, flags=re.S)
    s = re.sub(r'^ *debug_server_log_call_entry\([^\n]*\n', '', s, flags=re.M)
    return s

def simple(s):
    s = re.sub(r'g_debug_last_store_pc = 0x[0-9A-Fa-f]+u; ', '', s)
    s = s.replace('psx_store_cycle_barrier(); ', '')
    s = re.sub(r' gte_precision_store_word\([^;]*;', '', s)
    for w, m in (('word', 'RW'), ('half', 'RH'), ('byte', 'RB')):
        s = re.sub(r'psx_cyc_load_%s\(cpu, (.*?), \d+, 0x[0-9A-Fa-f]+u\)' % w, r'%s(\1)' % m, s)
        s = s.replace('cpu->read_%s(' % w, m + '(')
    s = re.sub(r'psx_cyc_lwc2_read\(cpu, ', 'RW(', s)
    s = re.sub(r'(psx_lw[lr])\(cpu, (.*?), (cpu->gpr\[\d+\]), \d+, 0x[0-9A-Fa-f]+u\)', r'\1(\2, \3)', s)
    s = re.sub(r'(psx_sw[lr])\(cpu, ', r'\1(', s)
    for w, m in (('word', 'WW'), ('half', 'WH'), ('byte', 'WB')):
        s = s.replace('cpu->write_%s(' % w, m + '(')
    s = re.sub(r'\(cpu->gpr\[0\] == cpu->gpr\[0\]\)', '1', s)
    s = re.sub(r'cpu->gpr\[0\](?! =[^=])', '0u', s)
    s = re.sub(r'\(int32_t\)0u', '0', s)
    s = re.sub(r'gte_execute\(cpu, (0x[0-9A-F]+)\)', r'GTE_CMD(cpu, \1)', s)
    s = re.sub(r'gte_(read|write)_(data|ctrl)\(cpu, ', r'lg_\1_\2(cpu, ', s)
    return s

def dohi(body):
    if re.search(r'= cpu->hi\b', body): return body
    stats['hi_cut'] += 1
    body = re.sub(r'\{ (?:u?int64_t) result = \((?:u?int64_t)\)(?:\(int32_t\))?(.+?) \* \((?:u?int64_t)\)(?:\(int32_t\))?(.+?); cpu->lo = \(uint32_t\)result; cpu->hi = [^;]*; \}',
                  r'cpu->lo = (uint32_t)\1 * (uint32_t)\2;', body)
    return re.sub(r'cpu->hi = [^;]*;', '', body)

def fix(name, body):
    labels = {m.group(1): m.start() for m in re.finditer(r'^block_([0-9A-F]{8}):', body, re.M)}
    # calls
    lines, res, link = body.split('\n'), [], None
    cur = 0
    for ln in lines:
        m = re.match(r'block_([0-9A-F]{8}):', ln)
        if m: cur = int(m.group(1), 16)
        m = re.search(r'cpu->gpr\[31\] = 0x([0-9A-F]{8})u;', ln)
        if m: link = m.group(1)
        m = re.match(r'\s*cpu->pc = 0x([0-9A-F]{8})u; return;  /\* CPS jal', ln)
        if m and link in labels:
            t = 'func_' + m.group(1)
            if t in funcs: res.append('    CALL(%s, 0x%su); goto block_%s;' % (t, link, link)); stats['jal'] += 1
            else: res.append('    CALLX(0x%su, 0x%su); goto block_%s;' % (m.group(1), link, link)); stats['ext'] += 1
            continue
        m = re.match(r'\s*cpu->pc = (\S+); return;  /\* CPS jalr', ln)
        if m and link in labels:
            res.append('    CALLX(%s, 0x%su); goto block_%s;' % (m.group(1), link, link)); stats['jalr'] += 1
            continue
        m = re.match(r'(\s*)psx_check_interrupts_at\(cpu, (.*)\);', ln)
        if m:
            t = re.match(r'0x([0-9A-F]{8})u$', m.group(2))
            if t and t.group(1) in labels and int(t.group(1), 16) <= cur:
                res.append('%sIRQ(%s);' % (m.group(1), m.group(2))); stats['irq_kept'] += 1
            else: stats['irq_cut'] += 1
            continue
        res.append(ln)
    return dohi('\n'.join(res))

SAFE = re.compile(r'\b((?:func|psx_alias_body)_[0-9A-F]{8})\b')
allf, tables, nbogus = {}, [], 0
def convert(gen, k, tag):
    """k = 0 main program, 1.. overlay number"""
    global funcs, nbogus
    funcs = set()
    pre = 'o%d_' % k if k else ''
    shards = sorted(glob.glob(gen + '/*_full_*.c')); raw = [open(f).read() for f in shards]
    for s in raw: funcs.update(m.group(1) for m in FN.finditer(s))
    # "functions" that are nothing but a jump into unknown code: data misread as code
    bogus = set()
    for s in raw:
        st = [(m.start(), m.group(1)) for m in FN.finditer(s)] + [(len(s), '')]
        for (a, n), (b, _) in zip(st, st[1:]):
            if 'psx_unknown_dispatch' in s[a:b] and sum(map(int, re.findall(r'psx_slice_block\(cpu, 0x[0-9A-F]+u, (\d+)u', s[a:b]))) <= 3: bogus.add(n)
    funcs -= bogus; nbogus += len(bogus); mine = set(funcs)
    if k == 0: funcs = {f for f in funcs if not inovl(int(f[-8:], 16))}      # direct calls only outside overlay space
    direct = set(funcs)
    for i, s in enumerate(raw):
        s = simple(strip(s))
        s = re.sub(r'#include "[^"]*_decls.h"', '#include "lean.h"\n#include "lean_funcs.h"', s)
        st = [m.start() for m in FN.finditer(s)] + [len(s)]
        o = s[:st[0]]
        for a, b in zip(st, st[1:]):
            if FN.match(s, a).group(1) in mine: o += fix(FN.match(s, a).group(1), s[a:b])
        o = re.sub(r'(?<!void )\b(func_([0-9A-F]{8}))\(cpu\);', lambda m: m.group(0) if m.group(1) in mine else 'psx_unknown_dispatch(cpu, 0x%su, 0);' % m.group(2), o)
        if pre: o = SAFE.sub(lambda m: pre + m.group(1), o)
        for r in repl: o = re.sub(r'^void ((?:o\d+_)?)func_%s\(CPUState\* cpu\)(\s*\n\{)' % r, r'void \1func_%s_ps1(CPUState* cpu)\2' % r, o, count=1, flags=re.M)
        o = re.sub(r'cpu->gte_ctrl\[([0-4])\] = ([^;]*);', r'GTE_ROT(\1, \2);', o)      # the rotation matrix: see gte.h
        open('%s/lean_%s%02d.c' % (out, tag, i), 'w').write(o)
    for f in mine: allf[pre + f] = 1
    disp = open(glob.glob(gen + '/*_dispatch.c')[0]).read()
    ent = re.findall(r'\{0x([0-9A-F]{8})u, 0x([0-9A-F]{8})u, \d+u, \d+u, (func_[0-9A-F]{8})\}', disp)
    tables.append([(a, r, pre + f) for a, r, f in ent if f in mine])
convert(gen, 0, '')
for k, (d, l, h) in enumerate(ovl, 1): convert(d, k, 'o%d_' % k)
funcs = allf
open(out + '/lean_funcs.h', 'w').write(''.join('void %s(CPUState *cpu%s);\n' % (f, ', uint32_t entry' if 'alias' in f else '') for f in sorted(funcs)))
def sig(d, l):
    """the overlay's first instruction words, used to recognise it in memory"""
    txt = ''.join(open(f).read() for f in glob.glob(d + '/*_full_*.c')); r = []
    for i in range(8):
        m = re.search(r'0x%08X: 0x([0-9A-F]{8}) ' % (l + i * 4), txt)
        r.append('0x%su' % m.group(1) if m else '0u')
    return ','.join(r)
names = ['lean_table'] + ['lean_ovl%d' % k for k in range(1, len(tables))]
t = '#include "lean.h"\n#include "lean_funcs.h"\n'
for n, e in zip(names, tables): t += 'const LeanEntry %s[] = {\n' % n + ''.join('{0x%su,0x%su,%s},\n' % x for x in e) + '};\n'
t += 'const int lean_table_n = %d;\n' % len(tables[0])
t += 'const LeanOverlay lean_overlays[] = {' + ''.join('{0x%08Xu,0x%08Xu,%s,%d,{%s}},' % (l, h, n, len(e), sig(d, l)) for (d, l, h), n, e in zip(ovl, names[1:], tables[1:])) + '{0,0,0,0,{0}}};\nconst int lean_overlays_n = %d;\n' % len(ovl)
open(out + '/lean_table.c', 'w').write(t)
print('leanify: %d functions (%d data stubs dropped), %s entries, %s' % (len(funcs), nbogus, '+'.join(str(len(e)) for e in tables), stats))
