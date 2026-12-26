import cairocffi as C, numpy as np, cv2, math, random
W,H=1920,1200; R=random.Random(11)
def surf(): return C.ImageSurface(C.FORMAT_ARGB32,W,H)
def arr(s): return np.frombuffer(s.get_data(),np.uint8).reshape(H,W,4).copy()
def over(base,top,a=1.0):
    t=top.astype(np.float32); al=t[...,3:]/255*a; return np.clip(base*(1-al)+t[...,:3]*a,0,255)
def blur(im,s):
    k=4 if s>12 else 1
    if k>1:
        q=cv2.resize(im,(W//k,H//k),interpolation=cv2.INTER_AREA); q=cv2.GaussianBlur(q,(0,0),s/k); return cv2.resize(q,(W,H),interpolation=cv2.INTER_LINEAR)
    return cv2.GaussianBlur(im,(0,0),s)
def bgr(h): h=h.lstrip('#'); return np.array([int(h[4:6],16),int(h[2:4],16),int(h[0:2],16)],np.float32)
def rgb(h): h=h.lstrip('#'); return tuple(int(h[i:i+2],16)/255 for i in (0,2,4))
# sky
stops=[(0,'#1557b8'),(.35,'#2f8be0'),(.65,'#7cc7f2'),(.85,'#cfeefb'),(1,'#f3fbff')]
y=np.linspace(0,1,H); sky=np.stack([np.interp(y,[s[0] for s in stops],[bgr(s[1])[i] for s in stops]) for i in range(3)],-1)
im=np.repeat(sky[:,None,:],W,1).astype(np.float32)
yy,xx=np.mgrid[0:H,0:W].astype(np.float32); sx,sy=1330,300
d=np.hypot(xx-sx,yy-sy); g=np.exp(-(d/420)**2)[...,None]*.55+np.exp(-(d/110)**2)[...,None]*.6
im=im*(1-np.clip(g,0,1))+np.array([190,240,255],np.float32)*np.clip(g,0,1)
def clouds(n,y0,y1,scale,col,a,b):
    global im
    s=surf(); c=C.Context(s); c.set_source_rgba(*col,1)
    for _ in range(n):
        x=R.uniform(-150,W+150); yb=R.uniform(y0,y1); w=R.uniform(.7,1.4)*scale
        for i in range(12):
            t=(i/11-.5)*2; r=w*(.30-.17*t*t)*R.uniform(.7,1.15)
            c.save(); c.translate(x+t*w,yb-r*.35*R.random()); c.scale(1,.72); c.arc(0,0,r,0,7); c.restore(); c.fill()
    A=blur(arr(s),b); im=over(im,A,a)
    shade=np.roll(A,int(scale*.10),0); im_=im; return A
clouds(9,250,620,170,(1,1,1),.55,9)
clouds(9,640,860,240,(1,1,1),.75,12)
def island(x,y,w,far,trees=3,ruin=False,seed=0):
    r=random.Random(seed); s=surf(); c=C.Context(s)
    def P(pts,col,a=1): 
        c.move_to(*pts[0]); [c.line_to(*p) for p in pts[1:]]; c.close_path(); c.set_source_rgba(*rgb(col),a); c.fill()
    n=11; dep=w*.62; top=[(x+w*(i/(n-1)-.5),y+math.sin(i/(n-1)*math.pi)*w*.07) for i in range(n)]
    low=[(x+w*(i/(n-1)-.5)*.62+r.uniform(-.03,.03)*w,y+w*.10+dep*(math.sin(i/(n-1)*math.pi)**1.3)*r.uniform(.55,1)) for i in range(n)]
    low[0]=top[0]; low[-1]=top[-1]
    P(top+low[::-1],'#8a5a3c')
    cols=['#8a5a3c','#a87047','#754a34','#9a6440','#b98253']
    for i in range(n-1):
        mid=((top[i][0]+low[i][0])/2+r.uniform(-.02,.02)*w,(top[i][1]+low[i][1])/2); mid2=((top[i+1][0]+low[i+1][0])/2,(top[i+1][1]+low[i+1][1])/2)
        light=i/(n-1)
        P([top[i],top[i+1],mid2,mid],cols[4 if light>.55 else 1 if i%2 else 3]); P([mid,mid2,low[i+1],low[i]],cols[0 if light>.5 else 2])
        P([mid,(top[i+1][0],top[i+1][1]),mid2],'#c8925f',.35)
    # grass
    c.save(); c.translate(x,y); c.scale(1,.17); c.arc(0,0,w*.505,0,7); c.restore(); gr=C.LinearGradient(x-w/2,0,x+w/2,0); gr.add_color_stop_rgb(0,*rgb('#4f9f36')); gr.add_color_stop_rgb(1,*rgb('#a6dc50')); c.set_source(gr); c.fill()
    m=26
    for i in range(m):
        t=i/(m-1); gx=x+w*(t-.5)*1.0; gy=y+math.sin(t*math.pi)*w*.085; rr=w*r.uniform(.020,.036)
        c.save(); c.translate(gx,gy); c.scale(1,1.5); c.arc(0,0,rr,0,7); c.restore(); c.set_source_rgb(*rgb('#5cab3a' if t<.5 else '#8fce48')); c.fill()
    c.save(); c.translate(x+w*.05,y-w*.012); c.scale(1,.13); c.arc(0,0,w*.40,0,7); c.restore(); c.set_source_rgba(*rgb('#c4ec70'),.55); c.fill()
    if ruin:
        for px,ph in ((-.30,.24),(-.17,.17),(.33,.20)):
            bx=x+w*px; bw=w*.045
            g2=C.LinearGradient(bx-bw/2,0,bx+bw/2,0); g2.add_color_stop_rgb(0,*rgb('#8b93a8')); g2.add_color_stop_rgb(1,*rgb('#e9edf2')); c.set_source(g2)
            c.rectangle(bx-bw/2,y-w*ph,bw,w*ph); c.fill(); c.rectangle(bx-bw*.8,y-w*ph-bw*.35,bw*1.6,bw*.4); c.fill(); c.rectangle(bx-bw*.75,y-bw*.3,bw*1.5,bw*.4); c.fill()
    for i in range(trees):
        tx=x+w*r.uniform(-.36,.38); ty=y+w*r.uniform(-.03,.045); th=w*r.uniform(.13,.23)
        c.set_source_rgb(*rgb('#6d4630')); c.move_to(tx-th*.07,ty); c.line_to(tx-th*.04,ty-th); c.line_to(tx+th*.04,ty-th); c.line_to(tx+th*.09,ty); c.fill()
        for ox,oy,rr,col in ((-.30,-.95,.36,'#3f8f35'),(.28,-1.0,.36,'#5cae3c'),(0,-1.25,.42,'#6fbf43'),(.13,-1.38,.24,'#a5de58')):
            c.arc(tx+ox*th,ty+oy*th,rr*th,0,7); c.set_source_rgb(*rgb(col)); c.fill()
    A=arr(s)
    if far: 
        t=A.astype(np.float32); al=t[...,3:]/255; t[...,:3]=t[...,:3]*(1-far)+np.array([245,205,150],np.float32)*al*far; A=t; A=blur(A,1.2+far*2)
    return A.astype(np.float32)
def put(*a,**k):
    global im; im=over(im,island(*a,**k))
put(700,330,150,.62,2,seed=3); put(1120,250,110,.68,1,seed=4); put(1560,420,200,.55,2,True,seed=5); put(420,470,190,.5,2,seed=6)
clouds(6,520,700,220,(1,1,1),.6,14)
def arcs(p,q,h,w,glow,al):
    global im
    s=surf(); c=C.Context(s); c.set_line_cap(1)
    for lw,a in ((w*5,.12),(w*2.6,.25),(w,.95)):
        c.set_line_width(lw); c.set_source_rgba(1,.93,.66,a) if lw>w else c.set_source_rgba(1,1,.93,a)
        c.move_to(*p); c.curve_to(p[0]+(q[0]-p[0])*.28,p[1]-h,p[0]+(q[0]-p[0])*.72,q[1]-h,*q); c.stroke()
    A=arr(s); im=over(im,blur(A,glow),al); im=over(im,A,al)
arcs((520,640),(1480,600),330,5,9,.8)
put(430,660,400,.16,4,True,seed=21); put(1590,640,430,.14,5,True,seed=33)
for (px,py,k) in ((520,640,1),(1480,612,1)):
    s=surf(); c=C.Context(s)
    for rr,a in ((52,.18),(38,.35),(26,.9)):
        c.save(); c.translate(px,py); c.scale(1,.34); c.set_line_width(7); c.arc(0,0,rr,0,7); c.restore(); c.set_source_rgba(1,.95,.7,a); c.stroke()
    A=arr(s); im=over(im,blur(A,8)); im=over(im,A)
clouds(9,980,1130,330,(1,1,1),.92,16); clouds(8,1100,1230,420,(1,1,1),.95,18)
# light rays and paint grain
ang=np.arctan2(yy-sy,xx-sx); ray=(np.sin(ang*13)+np.sin(ang*29+1))*.5; im+=np.clip(ray,0,1)[...,None]*np.exp(-d/900)[...,None]*14
n=cv2.GaussianBlur(np.random.default_rng(1).normal(0,1,(H,W)).astype(np.float32),(0,0),1.6)*3.2; im+=n[...,None]
im=cv2.edgePreservingFilter(np.clip(im,0,255).astype(np.uint8),flags=1,sigma_s=9,sigma_r=.12)
cv2.imwrite('sky.jpg',im,[cv2.IMWRITE_JPEG_QUALITY,88])
