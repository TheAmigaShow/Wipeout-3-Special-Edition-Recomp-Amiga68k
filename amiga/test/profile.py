import sys,subprocess,bisect,collections
exe,prof=sys.argv[1:3]; top=int(sys.argv[3]) if len(sys.argv)>3 else 30
syms=[]
for l in subprocess.run(['m68k-linux-gnu-nm','-n',exe],capture_output=True,text=True).stdout.splitlines():
    p=l.split()
    if len(p)==3 and p[1] in 'tTwW': syms.append((int(p[0],16),p[2]))
a=[s[0] for s in syms]; c=collections.Counter(); g=collections.Counter(); N=0
for l in open(prof):
    v=int(l,16); i=bisect.bisect_right(a,v)-1; n=syms[i][1] if i>=0 else '?'; N+=1; c[n]+=1; g['game code' if n.startswith(('func_','lf_','o1_','L_')) or '_80' in n else n]+=1
print(N,'samples'); 
for n,k in g.most_common(top): print('%5.1f%%  %s'%(100*k/N,n))
