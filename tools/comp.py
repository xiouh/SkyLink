import sys, numpy as np, OpenEXR, cv2
n,w=sys.argv[1],sys.argv[2]
f=OpenEXR.File(f'{n}_{w}.exr'); 
import itertools
L={}
for p in f.parts:
    for k,c in p.channels.items(): L[(p.name() if callable(getattr(p,'name',None)) else '')+'/'+k]=c.pixels
key=lambda *s:next(v for k,v in L.items() if all(q in k for q in s))
try: rgba=next(v for k,v in L.items() if 'Combined' in k and v.ndim==3)
except StopIteration: rgba=np.stack([key('Combined.'+c) for c in 'RGBA'],-1)
z=next(v for k,v in L.items() if 'Depth' in k or k.endswith('.Z') or k.endswith('/Z')); z=z[...,0] if z.ndim==3 else z
H,W=rgba.shape[:2]; rgb=rgba[...,:3].astype(np.float32); a=rgba[...,3:4].astype(np.float32); z=z.astype(np.float32)
def srgb(h): h=h.lstrip('#'); return np.array([((int(h[i:i+2],16)/255+.055)/1.055)**2.4 for i in(0,2,4)],np.float32)
rng=np.random.default_rng(7)
def fbm(sx,sy,seed,o=7,ox=0,oy=0):
    r=np.random.default_rng(seed); y,x=np.mgrid[0:H,0:W].astype(np.float32); out=np.zeros((H,W),np.float32); amp=1; t=0
    for i in range(o):
        g=r.random((66,66)).astype(np.float32); fx=(x/W*sx*2**i+ox*2**i)%64; fy=(y/H*sy*2**i+oy*2**i)%64
        x0=fx.astype(int);y0=fy.astype(int);u=fx-x0;v=fy-y0;u=u*u*(3-2*u);v=v*v*(3-2*v)
        out+=amp*((g[y0,x0]*(1-u)+g[y0,x0+1]*u)*(1-v)+(g[y0+1,x0]*(1-u)+g[y0+1,x0+1]*u)*v); t+=amp; amp*=.52
    return out/t
P={'day':dict(sky=[(0,'#5d74c4'),(.3,'#a59bdc'),(.55,'#f2c6cf'),(.75,'#ffe9d0'),(1,'#fff6ea')],lit='#fff3e2',shade='#b79ac6',fog='#ecd6dd',sun=(.70,.27),glow='#fff0cf',fd=60,f0=9,cl=[(2.0,2.6,11,.50,.13,-.4,1.3,.80),(2.7,3.4,23,.535,.10,.05,1.3,.85)]),
   'dusk':dict(sky=[(0,'#46539f'),(.28,'#8a76bd'),(.5,'#ee8fa6'),(.68,'#ffc49e'),(1,'#ffdcb8')],lit='#ffb7a6',shade='#8a5f9d',fog='#dc9fb4',sun=(.30,.36),glow='#ffd49a',fd=95,f0=14,cl=[(2.0,3.6,12,.50,.12,-.4,.60,.85),(3.0,5.0,27,.52,.10,-.4,.62,.85)]),
   'court':dict(sky=[(0,'#2f77c9'),(.45,'#7fc0ec'),(.8,'#d6eefa'),(1,'#eef8fc')],lit='#ffffff',shade='#9fb9da',fog='#c4dcef',sun=(.24,.16),glow='#fff4d2',fd=80,f0=12,cl=[(2.0,2.6,14,.52,.11,-.4,1.3,.92)]),
   'fly':dict(sky=[(0,'#3f7fd0'),(.4,'#8dbdf0'),(.7,'#f3d3dc'),(1,'#ffeedd')],lit='#fff6ec',shade='#a9a4d6',fog='#dccfe6',sun=(.72,.30),glow='#fff0cf',fd=70,f0=12,cl=[(2.0,2.6,41,.50,.12,-.4,1.3,.85)])}[n.split('-')[0]]
yy=np.linspace(0,1,H); xs=[s[0] for s in P['sky']]; cs=np.stack([srgb(s[1]) for s in P['sky']]); sky=np.stack([np.interp(yy,xs,cs[:,i]) for i in range(3)],-1)[:,None,:].repeat(W,1).astype(np.float32)
Y,X=np.mgrid[0:H,0:W].astype(np.float32); X/=W;Y/=H; sx,sy=P['sun']; d=np.hypot((X-sx)*W/H,Y-sy)
gl=srgb(P['glow']); sky+=gl*(.75*np.exp(-(d/.10)**2)+.42*np.exp(-(d/.36)**2))[...,None]
def cloud(img,sx_,sy_,seed,cover,soft,lo,hi,op):
    wx=fbm(3,3,seed+50,4)-.5; b=np.abs(fbm(sx_,sy_,seed,7)*2-1); q=fbm(sx_*.6,sy_*.6,seed+1,6); e=q*.70+(1-b)*.22+wx*.16+.04
    m=np.clip((e-cover)/soft,0,1); m=m*m*(3-2*m); band=np.clip((Y-lo)/.10,0,1)*np.clip((hi-Y)/.10,0,1); m*=band
    k=max(2,int(H*.022)); up=cv2.warpAffine(cv2.GaussianBlur(e,(0,0),H*.006),np.float32([[1,0,int((sx-.5)*-k)],[0,1,k]]),(W,H),borderMode=cv2.BORDER_REFLECT_101); lit=np.clip((e-up)*9+.55,0,1)[...,None]
    c=srgb(P['shade'])*(1-lit)+srgb(P['lit'])*1.12*lit; c=c+gl*np.exp(-(d/.30)**2)[...,None]*.35; al=(m*op)[...,None]; return img*(1-al)+c*al
C=P['cl']
base=sky
for c in C: base=cloud(base,*c)
fog=srgb(P['fog']); depth=np.where(a[...,0]>.01,z,1e4); k=1-np.exp(-np.maximum(0,depth-P['f0'])/P['fd']); 
ff=fog*(1-.25*Y[...,None])+gl*.45*np.exp(-(d/.42)**2)[...,None]
un=rgb/np.maximum(a,1e-3); un=un*(1-k[...,None])+ff*k[...,None]; img=base*(1-a)+un*a
def mist(img,lo,hi,near,seed,op):   # mist that lies between things: only over what is further away than `near`
    q=fbm(2.4,5,seed,6); m=np.clip((q-.40)/.25,0,1)*np.clip((Y-lo)/.16,0,1)*np.clip((hi-Y)/.12,0,1)*np.clip((depth-near)/(near*.35),0,1)*op; m=cv2.GaussianBlur(m,(0,0),H*.004)[...,None]
    lit=np.clip((q-cv2.warpAffine(q,np.float32([[1,0,0],[0,1,int(H*.02)]]),(W,H),borderMode=cv2.BORDER_REFLECT_101))*8+.6,0,1)[...,None]; c=srgb(P['shade'])*(1-lit)*1.15+srgb(P['lit'])*lit; return img*(1-m)+c*m
if n=='day': img=mist(img,.46,1.2,15,31,.9); img=mist(img,.62,1.25,7.5,37,.75)
elif n=='fly': img=mist(img,.40,1.2,16,33,.9); img=mist(img,.55,1.25,9,38,.9)
elif n=='court': img=mist(img,.42,1.2,20,35,.7)
elif n=='dusk': img=mist(img,.40,.62,30,31,.55)
b=np.maximum(img-.75,0); b=cv2.GaussianBlur(b,(0,0),H*.018)*.55+cv2.GaussianBlur(b,(0,0),H*.05)*.35; img=img+b
img=img/(1+np.maximum(img-.8,0)*.55); v=1-.22*((X-.5)**2+(Y-.5)**2)[...,None]*2; img*=v
o=np.where(img<=.0031308,img*12.92,1.055*np.maximum(img,1e-6)**(1/2.4)-.055); g=o.mean(-1,keepdims=True); o=g+(o-g)*1.12; o=np.clip(o,0,1); o=o+(o-.5)*.06*(1-np.abs(o*2-1))
cv2.imwrite(f'{n}_{w}.png',(np.clip(o,0,1)[...,::-1]*255+.5).astype(np.uint8))
