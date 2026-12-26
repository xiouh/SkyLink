import sys; sys.path.insert(0,'.')
from kit import *
def foreground(y0,z,seed,xs,amp,n,h):   # a grassy hill in front of the camera
    rr=random.Random(seed); f=lambda x,y: z+amp(x)+.10*noise.noise(Vector((x*.8,y*.8,seed)))-(y-y0)**2*.10
    nx,ny=120,40; bm=bmesh.new(); g=[[bm.verts.new((xs[0]+(xs[1]-xs[0])*i/nx,y0-3+5*j/ny,f(xs[0]+(xs[1]-xs[0])*i/nx,y0-3+5*j/ny))) for i in range(nx+1)] for j in range(ny+1)]
    for j in range(ny):
        for i in range(nx): bm.faces.new((g[j][i],g[j][i+1],g[j+1][i+1],g[j+1][i]))
    me=bpy.data.meshes.new('fg'); bm.to_mesh(me); bm.free(); me.materials.append(M['grass']); link(me,'fg',smooth=True)
    p=[]
    for _ in range(n): x=rr.uniform(*xs); y=rr.uniform(y0-3,y0+2); p.append((x,y,f(x,y)))
    blades(p,h,rr); return f
def day():
    reset(); mats(); random.seed(3)
    at=island((-7.0,15,.9),3.6,4.6,2,.16,tufts=9000); crag(at(-.05,.25),1.5,2.4,3); crag(at(-.42,.1),.8,1.3,5); 
    tower(at(.02,-.12),.52,2.9,'dome',.3); tower(at(.36,.0),.36,1.7,'dome',.1); tower(at(-.36,-.22),.38,1.9,'dome',.6); tower((at(-.1,.3)[0],at(-.1,.3)[1],at(-.1,.3)[2]+1.9),.34,1.5,'dome',.2)
    tree(at(.62,-.35),.95,1); tree(at(-.66,-.35),1.1,2); tree(at(.25,-.6),.7,3); cypress(at(.66,.1),1.3,4); cypress(at(-.15,-.62),1.0,5)
    a2=island((10.2,20,2.2),2.7,3.9,7,.12,tufts=4000); crag(a2(.1,.2),1.0,1.5,8); tower(a2(-.15,-.1),.42,2.1,'dome2',.4); tower(a2(.42,.05),.3,1.3,'dome2',.2); tree(a2(-.6,-.2),.9,6); cypress(a2(.62,-.3),1.1,7)
    a3=island((1.6,34,6.4),2.8,4.2,11,.1,tufts=1200); arch(a3(0,0),1.8,2.2,.3); tree(a3(.5,.1),1.1,8)
    a4=island((-3.6,44,10),2.4,3.6,14,.1,tufts=600); tower(a4(0,0),.5,2.2,'dome',0); island((11,42,9.4),2.6,4,17,.1,tufts=600); island((3.4,60,13),2,3,19,.1,tufts=300)
    f=foreground(3.6,-2.05,5,(-7,7),lambda x:.115*x*x*(.62 if x>0 else .5)-.35,70000,.16)
    balloon((3.1,14.5,1.3),.85)
    for x,y,s in((-3.7,3.6,.5),(3.9,3.5,.42)): crag((x,y,f(x,y)-.05),s,s*.7,x)
    tree((-4.7,4.1,f(-4.7,4.1)-.05),1.5,21); r=random.Random(4); fl=lathe([(0,0),(.05,.02),(.07,.05),(0,.035)],'flower',6)
    for _ in range(40): x,y=r.uniform(-5,5),r.uniform(1.8,4.6); link(fl,'fl',(x,y,f(x,y)+r.uniform(.12,.2)),scale=r.uniform(.6,1.1))
    lantern((3.0,4.2,f(3.0,4.2)-.05),.9)
    camera((0,-3.2,.2),(0,10,1.35),28); light('#ffe2bd',4.3,(52,8,-38),'#b9c4f2',.95,3)
CAM=None
def dusk():
    reset(); mats(); random.seed(5)
    c=island((0,24,.35),6.2,2.6,23,.07,tufts=9000); crag(c(.45,.2),1.8,2.6,2,'rock'); 
    for x,y,r,h,d in((.42,.05,.62,3.4,'dome'),(.6,-.05,.42,2.3,'dome'),(.26,-.02,.4,2.0,'dome'),(-.45,-.1,.6,2.3,'dome2'),(-.28,-.2,.36,1.5,'dome2'),(-.68,-.05,.36,1.5,'dome')): tower(c(x,y),r,h,d,x*3)
    arch(c(-.02,-.4),1.7,2.0,.05); arch(c(-.02,-.1),2.2,2.6,.05)
    for i,(x,y) in enumerate(((-.8,-.3),(-.55,-.45),(.12,-.35),(.75,-.35),(.3,-.55),(-.2,.3))): tree(c(x,y),1.2,i)
    for i,(x,y) in enumerate(((.0,.1),(.15,.12),(-.12,.1),(.84,.05),(-.86,.05))): cypress(c(x,y),1.7,i)
    l=island((-5.6,9.5,.15),1.9,1.9,31,.12,tufts=9000,blade=.08); r=island((5.9,11,.2),1.7,1.8,33,.12,tufts=8000,blade=.08); m=island((.4,14.5,.1),1.1,1.4,35,.1,tufts=5000,blade=.07)
    tower(r(.1,.1),.42,1.8,'dome',.2); cypress(l(.1,.1),1.5,1); cypress(l(.35,-.1),1.2,2); lantern(l(.72,-.05),.9); lantern(r(-.72,-.1),.9); lantern(m(0,.2),.9); tree(l(-.4,.2),1.0,9); tree(r(.55,-.3),.8,10)
    bridge(l(.9,.05),m(-.85,0),.25); bridge(m(.85,0),r(-.9,.05),.25); bridge(m(0,.9),c(-.02,-.93),.3)
    balloon((-9.5,26,5.2),1.5,('b3','b2')); island((9.5,40,9),2.4,3.6,41,.1,tufts=500); island((-3,48,11.5),2,3.2,43,.1,tufts=400)
    # water
    bm=bmesh.new(); bmesh.ops.create_grid(bm,x_segments=1,y_segments=1,size=160); me=bpy.data.meshes.new('w'); bm.to_mesh(me); bm.free()
    w=bpy.data.materials.new('water'); w.use_nodes=True; n=w.node_tree.nodes; L=w.node_tree.links; p=n['Principled BSDF']; p.inputs['Base Color'].default_value=srgb('#2f6f9c'); p.inputs['Roughness'].default_value=.12; p.inputs['Emission Color'].default_value=srgb('#4a86b4'); p.inputs['Emission Strength'].default_value=.22
    g=n.new('ShaderNodeNewGeometry'); t=n.new('ShaderNodeTexNoise'); t.inputs['Scale'].default_value=1.7; t.inputs['Detail'].default_value=5; b=n.new('ShaderNodeBump'); b.inputs['Strength'].default_value=.35; b.inputs['Distance'].default_value=.15; L.new(g.outputs['Position'],t.inputs['Vector']); L.new(t.outputs[0],b.inputs['Height']); L.new(b.outputs['Normal'],p.inputs['Normal']); me.materials.append(w); link(me,'w',(0,120,-1.35))
    camera((0,-2.6,2.9),(0,16,1.9),27); light('#ffb58e',3.6,(64,0,-52),'#cfa6d6',.95,4)
def fly():
    reset(); mats(); random.seed(8)
    balloon((-2.9,9,-1.2),1.7); balloon((6.6,20,2.6),1.2,('b3','b2')); balloon((2.2,34,6),1.3)
    a=island((7.4,13,-1.6),2.6,3.4,51,.12,tufts=7000); tower(a(-.1,.1),.5,2.5,'dome',.2); tower(a(.35,-.1),.34,1.5,'dome',.5); tree(a(-.6,-.3),1.0,3); cypress(a(.6,.3),1.2,2); lantern(a(-.75,.2),.9)
    b=island((-10.5,21,.8),3.0,4.2,53,.12,tufts=4000); crag(b(.1,.2),1.3,2.0,8); tower(b(-.2,-.1),.5,2.6,'dome2',.1); tree(b(.55,-.3),1.1,7); cypress(b(-.6,.1),1.3,9)
    c=island((2.5,30,.4),2.8,4,55,.1,tufts=1500); arch(c(0,0),2,2.4,.2); tree(c(-.5,0),1.2,3); island((-4,46,9),2.4,3.6,57,.1,tufts=500); island((13,44,8),2.4,3.6,59,.1,tufts=500)
    camera((0,-3,1.2),(0,12,1.6),30); light('#ffe6c8',4.2,(50,10,-40),'#b5c6f4',.95,3)
def court():
    reset(); mats(); random.seed(9)
    I=island((0,10,0),8.6,5,61,.0,tufts=16000,blade=.12); z=.36
    r=random.Random(3)
    for i in range(330):   # a paved way
        t=r.random(); y=2.0+t*9.5; x=math.sin(y*.32)*.9+r.uniform(-1.25,1.25)*(1.1-.35*t); 
        bm=bmesh.new(); k=r.randint(5,7); q=r.uniform(.20,.34); v=[bm.verts.new((math.cos(6.283*j/k+r.uniform(-.2,.2))*q,math.sin(6.283*j/k+r.uniform(-.2,.2))*q*.85,0)) for j in range(k)]; f=bm.faces.new(v); e=bmesh.ops.extrude_face_region(bm,geom=[f]); bmesh.ops.translate(bm,vec=(0,0,.10),verts=[g for g in e['geom'] if isinstance(g,bmesh.types.BMVert)]); bmesh.ops.recalc_face_normals(bm,faces=bm.faces)
        me=bpy.data.meshes.new('pv'); bm.to_mesh(me); bm.free(); me.materials.append(M[r.choice(['stone','stone','stone2'])]); link(me,'pv',(x,y,I(x/8.6,(y-10)/8.6)[2]+.02),r.uniform(0,6))
    arch((.35,11.2,z),3.0,3.6,.05); arch((.5,12.6,z),3.4,4.2,.05)
    for x,y,R,h,d in((-3.6,12.4,.95,4.6,'dome'),(4.6,12.6,1.05,5.6,'dome2'),(-5.6,13.6,.6,3.0,'dome'),(6.8,13.4,.6,3.4,'dome'),(-1.9,14.6,.7,4.4,'dome2'),(2.7,15,.7,5.2,'dome')): tower((x,y,z),R,h,d,x)
    for s in(-1,1):
        for y in(4.2,6.6,9.0): x=math.sin(y*.32)*.9+s*1.75; lantern((x,y,z),1.0)
    for i,(x,y) in enumerate(((-4.4,7.2),(5.0,7.6),(-6.6,9.6),(7.0,10),(3.6,10.2))): tree((x,y,z),1.8,i+3)
    for i,(x,y) in enumerate(((-2.6,10.6),(3.0,11.2),(-5.0,11),(5.9,11.4))): cypress((x,y,z),2.0,i)
    for x,y,s in((-3.0,3.6,.45),(3.6,4.4,.55),(-4.0,5.0,.5)): crag((x,y,z-.1),s,s*.8,x)
    fl=lathe([(0,0),(.05,.02),(.08,.06),(0,.04)],'flower',6)
    for _ in range(90): x,y=r.choice([-1,1])*r.uniform(1.6,5),r.uniform(2.4,9); link(fl,'fl',(x,y,z+r.uniform(.12,.2)),scale=r.uniform(.7,1.3))
    balloon((-9.5,26,7),1.4); island((12,34,8.5),2.6,4,17,.1,tufts=600); island((-4,48,13),2.6,4,18,.1,tufts=300)
    camera((0,-1.6,1.75),(0,11,2.75),26); light('#fff1d6',4.4,(48,10,42),'#a9cdf6',.95,3)
def stand():   # seen from 21.1 degrees above, straight lines parallel: circles become ellipses 0.36 as high as wide
    reset(); mats(); random.seed(2); mat('deep','#1b2a66','#2c4594',5,.45,.25,16); mat('ring','#69dcff',emit=3.2); mat('pale','#cfc0c8','#eadfd8',2.5,.8,.35,8)
    link(lathe([(0,-.42),(.30,-.40),(.62,-.30),(.80,-.20),(.90,-.17),(.97,-.16),(.97,-.10),(.93,-.09)],['rock2','rock2','stone2','stone','gold','gold','gold'],72),'under')
    n=28
    for i in range(n):
        a0,a1=2*math.pi*(i+.03)/n,2*math.pi*(i+.97)/n; bm=bmesh.new(); up=random.uniform(-.006,.006); v=[]
        for z in(-.12,up):
            for q in(.80,1.0):
                for k in range(4): a=a0+(a1-a0)*k/3; v.append(bm.verts.new((math.cos(a)*q,math.sin(a)*q,z)))
        for o in(0,4,8,12):
            pass
        for k in range(3):
            bm.faces.new((v[8+k],v[8+k+1],v[12+k+1],v[12+k])); bm.faces.new((v[4+k],v[4+k+1],v[12+k+1],v[12+k])); bm.faces.new((v[k],v[k+1],v[8+k+1],v[8+k]))
        bm.faces.new((v[0],v[4],v[12],v[8])); bm.faces.new((v[3],v[7],v[15],v[11])); bmesh.ops.recalc_face_normals(bm,faces=bm.faces); bmesh.ops.bevel(bm,geom=bm.edges[:],offset=.008,segments=2,affect='EDGES')
        me=bpy.data.meshes.new('sl'); bm.to_mesh(me); bm.free(); me.materials.append(M['stone' if i%2 else 'pale'] if i%7 else M['stone2']); link(me,'sl')
        if i%7==0: a=(a0+a1)/2; link(lathe([(0,.0),(.035,.0),(.032,.018),(.015,.03),(0,.032)],'gold',14),'st',(math.cos(a)*.90,math.sin(a)*.90,.004),smooth=True)
    link(lathe([(.79,-.05),(.79,.012),(.805,.02),(.82,.012),(.82,-.05)],'gold',90),'g1',smooth=True)
    link(lathe([(0,-.03),(.80,-.03)],'deep',90),'fl'); link(lathe([(.685,-.03),(.69,-.016),(.71,-.016),(.715,-.03)],'ring',90),'r1'); link(lathe([(.29,-.03),(.295,-.018),(.305,-.018),(.31,-.03)],'ring',60),'r2')
    for i in range(4):
        a=math.pi/4+i*math.pi/2; rod((math.cos(a)*.31,math.sin(a)*.31,-.026),(math.cos(a)*.69,math.sin(a)*.69,-.026),.007,'ring')
        b=i*math.pi/2; at=(math.cos(b)*.5,math.sin(b)*.5,-.03); link(lathe([(.150,0),(.146,.03),(.125,.036),(.118,.028),(.112,.018),(0,.018)],['gold','gold','gold','stone2','stone2'],40),'seat',at)
    c=bpy.data.cameras.new('c'); c.type='ORTHO'; c.ortho_scale=2.4; o=bpy.data.objects.new('c',c); e=math.asin(.36); o.location=(0,-10*math.cos(e),10*math.sin(e)); o.rotation_euler=(math.pi/2-e,0,0); bpy.context.scene.collection.objects.link(o); bpy.context.scene.camera=o
    light('#ffe9cc',3.6,(42,6,-40),'#b9c4f2',1.0,6)
S={'stand':stand,'day':day,'dusk':dusk,'fly':fly,'court':court}
if __name__=='__main__':
    n,w,h,spp=sys.argv[1],int(sys.argv[2]),int(sys.argv[3]),int(sys.argv[4]); S[n.split('-')[0]]()
    T={'day-play':((-1.5,3.5,2.7),(-3.6,15,2.9),30),'dusk-host':((-1.2,14,2.6),(1.5,24,2.3),45),'dusk-join':((-3.6,4.5,1.7),(3.5,13,1.3),40)}
    if n in T: camera(*T[n])
    render(f'{n}_{w}.exr',w,h,spp)
