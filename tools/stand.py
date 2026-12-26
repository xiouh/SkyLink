import OpenEXR, numpy as np, cv2, sys
f=OpenEXR.File(sys.argv[1]); L={k:c.pixels for p in f.parts for k,c in p.channels.items()}; v=next(x for k,x in L.items() if 'Combined' in k and x.ndim==3).astype(np.float32)
a=np.clip(v[...,3:],0,1); c=v[...,:3]/np.maximum(a,1e-3); c=c/(1+np.maximum(c-.8,0)*.6); c=np.where(c<=.0031308,c*12.92,1.055*np.maximum(c,1e-6)**(1/2.4)-.055); g=c.mean(-1,keepdims=True); c=np.clip(g+(c-g)*1.1,0,1)
cv2.imwrite(sys.argv[2],(np.concatenate([c[...,::-1],a],-1)*255+.5).astype(np.uint8),[cv2.IMWRITE_PNG_COMPRESSION,9])
