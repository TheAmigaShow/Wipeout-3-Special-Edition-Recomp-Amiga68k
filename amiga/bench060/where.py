#!/usr/bin/env python3
"""where.py ELF TABLE CYC [N]: simulated cycles by function"""
import sys,struct,subprocess,bisect,numpy as np,collections
elf,tab,cyc=sys.argv[1:4]; n=int(sys.argv[4]) if len(sys.argv)>4 else 30
lo,cnt,_=struct.unpack('<III',open(tab,'rb').read(12)); c=np.fromfile(cyc,'<f4').astype(float); cs=np.concatenate([[0],np.cumsum(c)])
s=[(int(l.split()[0],16),l.split()[2]) for l in subprocess.run(['m68k-linux-gnu-nm','-n',elf],capture_output=True,text=True).stdout.splitlines() if len(l.split())==3 and l.split()[1] in 'tTwW' and not l.split()[2].startswith('.L')]
tot=c.sum(); r=collections.Counter(); g=collections.Counter()
for i,(a,nm) in enumerate(s):
    b=s[i+1][0] if i+1<len(s) else lo+2*cnt; x=cs[min(cnt,max(0,(b-lo)//2))]-cs[min(cnt,max(0,(a-lo)//2))]; r[nm]+=x; g['game code' if nm.startswith(('func_','o1_','psx_alias')) else nm]+=x
print(' '.join('%s %.1f%%;'%(k,100*v/tot) for k,v in g.most_common(n))); print('game functions:',' '.join('%s %.1f%%;'%(k,100*v/tot) for k,v in r.most_common(400) if k.startswith(('func_','o1_')))[:900])
