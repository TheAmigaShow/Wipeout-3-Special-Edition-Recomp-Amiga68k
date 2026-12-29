#!/usr/bin/env python3
"""Turn a disassembly into the per-instruction facts sim060 needs. table.py ELF OUT"""
import sys,re,subprocess,struct
elf,out=sys.argv[1:3]
R={'%%d%d'%i:i for i in range(8)}; R.update({'%%a%d'%i:8+i for i in range(8)}); R['%fp']=14; R['%sp']=15
def ops(s):
    r=[];d=0;c=''
    for ch in s:
        if ch in '(': d+=1
        if ch in ')': d-=1
        if ch==',' and d==0: r.append(c); c=''
        else: c+=ch
    if c: r.append(c)
    return r
regre=re.compile(r'%(?:d\d|a\d|fp|sp|pc)')
def ea(o):
    """(kind, address registers, auto-changed register, extra cycles)"""
    o=o.strip()
    if o in R: return 'reg',0,0,0
    if o.startswith('#'): return 'imm',0,0,0
    if '%' not in o or '%fp@' not in o and '@' not in o and not o.startswith('%'):
        return ('mem',0,0,0)
    m=0
    for x in regre.findall(o):
        if x!='%pc': m|=1<<R[x]
    a=0
    if o.endswith('@+') or o.endswith('@-'): a=1<<R[regre.match(o).group(0)]
    ex=0
    if '@' in o and o.count('(')>=1:
        for d in re.findall(r'\((-?0x[0-9a-f]+|-?\d+)',o):
            v=int(d,0)
            if ':' in o and not -128<=v<128: ex=1                     # full-format extension word
        if o.count('@')>1: ex=3
    return 'mem',m,a,ex
SO=set('add adda addi addq and andi asl asr cmp cmpa cmpi eor eori lea lsl lsr move movea moveq neg not or ori sub suba subi subq tst clr rol ror ext extb mov3q'.split())
ALLOW=set('btst bset bclr bchg st sf seq sne scc scs shi sls sge slt sgt sle spl smi svc svs'.split())
CC='ra hi ls cc cs ne eq vc vs pl mi ge lt gt le'.split()
rec={}
p=subprocess.Popen(['m68k-linux-gnu-objdump','-d','-m','m68k:68060','--no-show-raw-insn',elf],stdout=subprocess.PIPE,text=True); prev=None; lo=None; un={}
for l in p.stdout:
    m=re.match(r'\s*([0-9a-f]+):\t(\S+)\s*(.*)',l)
    if not m: continue
    a=int(m[1],16); mn=m[2]; o=ops(re.sub(r'\s*<.*?>|\s*;.*|\|.*','',m[3]).strip())
    if lo is None: lo=a
    if prev is not None and prev in rec: rec[prev][0]=min(a-prev,30)
    prev=a
    base=mn; sz=''
    if mn[-1] in 'bwl' and mn not in ('swap','rol','asl','lsl','bcc','scc','scs','roxl','bral') and not mn.startswith('b') or mn.startswith(('bfb','btstb','btstl')): base,sz=mn[:-1],mn[-1]
    if mn in ('rol','asl','lsl'): base=mn
    if mn.startswith(('btst','bset','bclr','bchg')): base=mn[:4]
    cls=1; cost=1; kind=0; rd=wr=ear=au=0; mem=0; early=0; simple=0
    # branches: 1 conditional, 2 always, 3 call direct, 4 jump or call through a register, 5 return, 6 dbcc
    bm=re.match(r'^b(ra|hi|ls|cc|cs|ne|eq|vc|vs|pl|mi|ge|lt|gt|le)([swlb]?)$',mn)
    if bm: kind=2 if bm[1]=='ra' else 1; cls=2
    elif mn.startswith('bsr'): kind=3; mem=2; wr=ear=1<<15; early=1
    elif mn in('jsr','jmp'):
        k,e,_,x=ea(o[0]); ear=e; kind=(3 if mn=='jsr' else 2) if not e else 4; mem=2 if mn=='jsr' else 0
        if mn=='jsr': ear|=1<<15
    elif mn=='rts': kind=5; mem=1; ear=1<<15
    elif mn.startswith('db'): kind=6; rd=wr=1<<R[o[0]] if o and o[0] in R else 0
    elif mn.startswith('.'): cost=0
    else:
        E=[ea(x) for x in o]
        for (k,e,x,c) in E: ear|=e; au|=x; cost+=c
        n=len(o)
        if base in('movem',):
            cnt=0
            for x in o:
                if x.startswith('#'): cnt=bin(int(x[1:],0)&0xffff).count('1')
                elif '@' not in x and '%' in x:
                    for part in x.split('/'):
                        q=part.split('-'); 
                        if len(q)==2: cnt+=R[q[1]]-R[q[0]]+1
                        else: cnt+=1
            cost=max(cnt,1); regs=0
            for x in o:
                if '@' not in x and '%' in x:
                    for part in x.split('/'):
                        q=part.split('-')
                        for r in range(R[q[0]],R[q[-1]]+1): regs|=1<<r
            if '@' in o[0] or '%' not in o[0]: wr=regs; mem=1
            else: rd=regs; mem=2
        else:
            src=o[0] if n>1 else None; dst=o[-1] if n else None
            if src in R: rd|=1<<R[src]
            if n==3 and o[1] in R: rd|=1<<R[o[1]]
            if dst is not None:
                rw=base not in('move','movea','moveq','lea','clr','st','mov3q') and not base.startswith('bfext')
                if dst in R:
                    if rw: rd|=1<<R[dst]
                    if base not in('cmp','cmpa','cmpi','tst','btst'): wr|=1<<R[dst]
                elif ':' in dst and '@' not in dst:
                    for x in dst.split(':'):
                        if x in R: rd|=1<<R[x]; wr|=1<<R[x]
                k=E[-1][0]
                if base=='lea' or base=='pea': pass
                elif k=='mem': mem|=2 if base not in('cmp','cmpa','cmpi','tst','btst') else 1
                if k=='mem' and rw and base not in('cmp','cmpa','cmpi','tst','btst'): mem|=1
                if n>1 and E[0][0]=='mem' and base not in('lea','pea'): mem|=1
            if base in SO: cls=0
            elif base in ALLOW or mn in ALLOW: cls=2
            if base.startswith('mul'): cost+=1
            elif base.startswith('div'): cost+=21 if sz=='w' else 37
            elif base.startswith('bf'): cost=6 if mem==0 else 9
            elif base=='pea': mem=2; ear|=1<<15; wr|=0
            elif base in('exg',): cost=1
            if base in('lea','moveq') or base in('addq','subq') or (base in('move','movea') and src and src.startswith('#')): early=1
            if base in('move','movea','moveq') and wr and mem==0 : simple=1
            if base not in SO and base not in ALLOW and not base.startswith(('mul','div','bf','movem','addx','subx','negx','rox','pea','exg','swap','cmpm','link','unlk','movep','trap','nop','abcd','sbcd','tas')): un[mn]=un.get(mn,0)+1
    rec[a]=[2,cost,cls,kind,mem,early|simple<<1,rd,wr|au,ear,au]
hi=prev
with open(out,'wb') as f:
    f.write(struct.pack('<III',lo,(hi-lo)//2+1,0)); e=struct.pack('<BBBBBBHHHHH',2,1,1,0,0,0,0,0,0,0,0)
    buf=bytearray(e*((hi-lo)//2+1))
    for a,r in rec.items(): i=(a-lo)//2*16; buf[i:i+16]=struct.pack('<BBBBBBHHHHH',*r[:6],*r[6:10],0)
    f.write(buf)
print(len(rec),'instructions; treated as plain single-issue:',sorted(un.items(),key=lambda t:-t[1])[:12])
