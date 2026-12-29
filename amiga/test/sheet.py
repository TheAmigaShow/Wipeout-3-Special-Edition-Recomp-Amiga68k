import cv2,glob,sys,numpy as np
d,cols,mx=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]); lo=int(sys.argv[4]) if len(sys.argv)>4 else 0; im=[]; last=None
for x in sorted(glob.glob(d+'/v[0-9]*.ppm')):
    n=int(x.split('/v')[-1][:-4]); a=cv2.imread(x)
    if n<lo or a is None or a.std()<2: continue
    b=cv2.resize(a,(320,240),interpolation=cv2.INTER_AREA)
    if last is not None and np.abs(b.astype(int)-last).mean()<1.0: continue
    last=b.astype(int); b=b.copy(); cv2.putText(b,str(n),(4,12),0,0.4,(0,255,255),1); im.append(b)
print(len(im),'distinct'); im=im[::max(1,-(-len(im)//mx))]
while len(im)%cols: im.append(np.zeros((240,320,3),np.uint8))
cv2.imwrite('sheet.png',np.vstack([np.hstack(im[k:k+cols]) for k in range(0,len(im),cols)]))
