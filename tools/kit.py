# SkyLink's own scenery kit: rock islands, domed towers, balloons, bridges, trees and grass, built in code for Blender.
import bpy, bmesh, math, random
from mathutils import Vector, noise, Matrix
def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
def srgb(h):
    h=h.lstrip('#'); c=[int(h[i:i+2],16)/255 for i in (0,2,4)]
    return tuple((x/12.92 if x<=.04045 else ((x+.055)/1.055)**2.4) for x in c)+(1,)
M={}
def mat(name,a,b=None,scale=3,rough=.8,bump=0,bscale=8,metal=0,emit=0,sss=0):
    if name in M: return M[name]
    m=bpy.data.materials.new(name); m.use_nodes=True; n=m.node_tree.nodes; l=m.node_tree.links; p=n['Principled BSDF']
    p.inputs['Roughness'].default_value=rough; p.inputs['Metallic'].default_value=metal; p.inputs['Base Color'].default_value=srgb(a)
    if emit: p.inputs['Emission Color'].default_value=srgb(a); p.inputs['Emission Strength'].default_value=emit
    geo=n.new('ShaderNodeNewGeometry')
    if b:
        t=n.new('ShaderNodeTexNoise'); t.inputs['Scale'].default_value=scale; t.inputs['Detail'].default_value=6; l.new(geo.outputs['Position'],t.inputs['Vector'])
        r=n.new('ShaderNodeValToRGB'); r.color_ramp.elements[0].position=.36; r.color_ramp.elements[1].position=.64; r.color_ramp.elements[0].color=srgb(a); r.color_ramp.elements[1].color=srgb(b)
        l.new(t.outputs['Fac'] if 'Fac' in t.outputs else t.outputs[0],r.inputs['Fac']); l.new(r.outputs['Color'],p.inputs['Base Color'])
    if bump:
        v=n.new('ShaderNodeTexNoise'); v.inputs['Scale'].default_value=bscale; v.inputs['Detail'].default_value=8; l.new(geo.outputs['Position'],v.inputs['Vector'])
        q=n.new('ShaderNodeBump'); q.inputs['Strength'].default_value=bump; q.inputs['Distance'].default_value=.12; l.new(v.outputs[0],q.inputs['Height']); l.new(q.outputs['Normal'],p.inputs['Normal'])
    M[name]=m; return m
def mats():
    M.clear()
    mat('rock','#8f7458','#c9ad86',1.3,.9,.7,5); mat('rock2','#7c6a68','#b5a69b',1.6,.9,.7,5)
    mat('grass','#4f7f22','#86b437',1.2,.95,.3,14); mat('blade','#5c9426','#a3cf45',.9,.8); mat('leaf','#3e7a2a','#7db43a',3,.8,.6,10); mat('trunk','#5a3f2b','#7c5a3c',6,.9,.5,12)
    mat('stone','#8d8296','#b9afbd',2.2,.85,.55,7); mat('stone2','#6d6580','#8f86a0',2.2,.85,.55,7); mat('dome','#1f7a6c','#3fae8c',2.5,.35,.15,6,.25); mat('dome2','#2a6fa8','#55a7d6',2.5,.35,.15,6,.25)
    mat('gold','#c9923a','#f0c462',4,.3,.1,10,.85); mat('glow','#ffd98a',emit=5); mat('cyan','#8ff0ff',emit=5); mat('wood','#7a4f30','#a67648',5,.8,.4,18); mat('rope','#a8895c',None,rough=.9)
    mat('b1','#1787c9',None,rough=.45); mat('b2','#f2f0e2',None,rough=.5); mat('b3','#d2553a',None,rough=.45); mat('flower','#ff9a2a',None,rough=.6,emit=.25); mat('white','#f3f0f4',None,rough=.7)
def link(me,name,loc=(0,0,0),rot=0,scale=1,smooth=False):
    o=bpy.data.objects.new(name,me); bpy.context.scene.collection.objects.link(o); o.location=loc; o.rotation_euler=(0,0,rot); o.scale=(scale,)*3 if not isinstance(scale,tuple) else scale
    for p in me.polygons: p.use_smooth=smooth
    return o
def lathe(prof,m,seg=32,name='l',smooth=False):   # prof: (radius,z); one material, or one per ring
    bm=bmesh.new(); rings=[[bm.verts.new((r*math.cos(2*math.pi*i/seg),r*math.sin(2*math.pi*i/seg),z)) for i in range(seg)] if r>1e-5 else [bm.verts.new((0,0,z))] for r,z in prof]
    ms=m if isinstance(m,list) else [m]*(len(prof)-1); names=list(dict.fromkeys(ms))
    for k in range(len(rings)-1):
        a,b=rings[k],rings[k+1]
        for i in range(seg):
            j=(i+1)%seg
            vs=[a[i%len(a)],a[j%len(a)],b[j%len(b)],b[i%len(b)]]; vs=list(dict.fromkeys(vs))
            if len(vs)>2: f=bm.faces.new(vs); f.material_index=names.index(ms[k])
    bmesh.ops.recalc_face_normals(bm,faces=bm.faces); me=bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    for x in names: me.materials.append(M[x])
    return me
def box(x,y,z,m,name='b'):
    bm=bmesh.new(); bmesh.ops.create_cube(bm,size=1); bmesh.ops.scale(bm,vec=(x,y,z),verts=bm.verts); bmesh.ops.bevel(bm,geom=bm.edges[:],offset=min(x,y,z)*.12,segments=1,affect='EDGES')
    me=bpy.data.meshes.new(name); bm.to_mesh(me); bm.free(); me.materials.append(M[m]); return me
def fb(v,o=5): return noise.fractal(v,1.0,2.0,o)
def height(x,y,R,seed,hill): 
    d=math.hypot(x,y)/R; return hill*R*(1-d*d)*(.6+.8*noise.noise(Vector((x/R*1.7+seed,y/R*1.7,seed))))+.03*R*noise.noise(Vector((x/R*6,y/R*6,seed)))
def edge(a,seed,R): return R*(1+.17*noise.noise(Vector((math.cos(a)*1.3+seed,math.sin(a)*1.3,seed*.7)))+.07*noise.noise(Vector((math.cos(a)*4+seed,math.sin(a)*4,1.3))))
def island(loc,R=3,depth=3.6,seed=1,hill=.10,rock='rock',tufts=2500,blade=.09):
    seg,rows=110,34; bm=bmesh.new(); prev=None
    for k in range(rows+1):
        t=k/rows; ring=[]
        for i in range(seg):
            a=2*math.pi*i/seg; e=edge(a,seed,R); prof=(1-t)**.62*(1-.18*t)+.02
            v=Vector((math.cos(a)*2.2,math.sin(a)*2.2,t*3+seed*3)); crag=1+t*(1-t)*.0+.30*abs(fb(v*1.4,4))*(.35+t)-.16*t+.10*noise.cell(Vector((a*5,t*7,seed)))*t
            r=e*prof*crag if k else e*.985; ring.append(bm.verts.new((math.cos(a)*r,math.sin(a)*r,-depth*t**1.05*(1+.10*noise.noise(Vector((a*3,seed,2)))) if k else 0)))
        if prev: 
            for i in range(seg): bm.faces.new((prev[i],ring[i],ring[(i+1)%seg],prev[(i+1)%seg]))
        prev=ring
    bm.faces.new(prev[::-1]); bmesh.ops.recalc_face_normals(bm,faces=bm.faces); me=bpy.data.meshes.new('rock'); bm.to_mesh(me); bm.free(); me.materials.append(M[rock]); link(me,'rock',loc)
    bm=bmesh.new(); prev=[bm.verts.new((0,0,height(0,0,R,seed,hill)+.05*R))]; n=22
    for k in range(1,n+1):
        ring=[]
        for i in range(seg):
            a=2*math.pi*i/seg; e=edge(a,seed,R)*(k/(n-2) if k<=n-2 else 1.035 if k==n-1 else 1.0); x,y=math.cos(a)*e,math.sin(a)*e
            z=(height(x,y,R,seed,hill)+.05*R) if k<=n-2 else (-.02*R if k==n-1 else -(.07+.09*abs(noise.noise(Vector((a*9,seed,0)))))*R); ring.append(bm.verts.new((x,y,z)))
        for i in range(seg):
            if len(prev)==1: bm.faces.new((prev[0],ring[i],ring[(i+1)%seg]))
            else: bm.faces.new((prev[i],ring[i],ring[(i+1)%seg],prev[(i+1)%seg]))
        prev=ring
    bmesh.ops.recalc_face_normals(bm,faces=bm.faces); me=bpy.data.meshes.new('top'); bm.to_mesh(me); bm.free(); me.materials.append(M['grass']); link(me,'top',loc,smooth=True)
    rr=random.Random(seed); pts=[]
    for _ in range(tufts):
        a=rr.uniform(0,6.283); q=math.sqrt(rr.random())*.99; e=edge(a,seed,R)*q; x,y=math.cos(a)*e,math.sin(a)*e; pts.append((loc[0]+x,loc[1]+y,loc[2]+height(x,y,R,seed,hill)+.05*R))
    blades(pts,blade,rr)
    return lambda x,y:(loc[0]+x*R,loc[1]+y*R,loc[2]+height(x*R,y*R,R,seed,hill)+.04*R)
def blades(pts,h,rr,m='blade'):
    v=[];f=[]
    for x,y,z in pts:
        a=rr.uniform(0,6.283); w=h*.16; s=h*rr.uniform(.6,1.35); dx,dy=math.cos(a)*w,math.sin(a)*w; b=rr.uniform(-.5,.5)*s; c=rr.uniform(-.5,.5)*s; i=len(v)
        v+=[(x-dx,y-dy,z-.01),(x+dx,y+dy,z-.01),(x+dx*.6+b*.4,y+dy*.6+c*.4,z+s*.6),(x-dx*.6+b*.4,y-dy*.6+c*.4,z+s*.6),(x+b,y+c,z+s)]; f+=[(i,i+1,i+2,i+3),(i+3,i+2,i+4)]
    me=bpy.data.meshes.new('blades'); me.from_pydata(v,[],f); me.materials.append(M[m]); link(me,'blades')
def tower(loc,r=.5,h=2,dome='dome',seed=0,lit=True,stone='stone',scale=1):
    r*=scale;h*=scale; p=[(r*1.28,-.4*scale),(r*1.28,.12*h),(r*1.05,.16*h),(r,.2*h),(r*.94,.6*h),(r*1.0,.61*h),(r*1.0,.65*h),(r*.94,.66*h),(r*.92,.92*h),(r*1.2,.95*h),(r*1.2,h),(r*1.05,h)]
    ms=[stone,stone,'gold',stone,'gold','gold','gold',stone,stone,'gold','gold']; link(lathe(p,ms,20,'tw'),'tw',loc)
    d=[(r*1.12*math.cos(a)*(1+.10*math.sin(a*2)),h+r*1.45*math.sin(a)) for a in [i/12*math.pi/2 for i in range(12)]]+[(r*.10,h+r*1.5),(r*.14,h+r*1.62),(r*.05,h+r*1.75),(0,h+r*2.2)]
    link(lathe(d,[dome]*3+['gold']+[dome]*8+['gold']*3,28,'dm',True),'dm',loc,smooth=True)
    for i in range(8):   # ribs
        a=i*math.pi/4; c=bpy.data.curves.new('rib','CURVE'); c.dimensions='3D'; c.bevel_depth=r*.045; s=c.splines.new('POLY'); s.points.add(11)
        for k,(q,z) in enumerate(d[:12]): s.points[k].co=(math.cos(a)*q*1.01,math.sin(a)*q*1.01,z,1)
        o=bpy.data.objects.new('rib',c); o.location=loc; c.materials.append(M['gold']); bpy.context.scene.collection.objects.link(o)
    for i in range(6):   # windows
        a=i*math.pi/3+seed; 
        for z,s in ((.42,1),(.79,.7)):
            w=box(r*.05,r*.30*s,h*.16*s,'glow' if lit else 'stone2'); link(w,'win',(loc[0]+math.cos(a)*r*.97,loc[1]+math.sin(a)*r*.97,loc[2]+z*h),a)
            w=box(r*.05,r*.42*s,h*.2*s,'gold'); link(w,'fr',(loc[0]+math.cos(a)*r*.945,loc[1]+math.sin(a)*r*.945,loc[2]+z*h),a)
def crag(loc,r=1,h=1.6,seed=0,m='rock2'):
    bm=bmesh.new(); bmesh.ops.create_icosphere(bm,subdivisions=5,radius=1)
    for v in bm.verts:
        n=v.co.normalized(); k=1+.35*fb(n*1.6+Vector((seed,0,0)),4)+.16*noise.cell(n*3.5+Vector((seed,1,0))); v.co=Vector((n.x*r*k,n.y*r*k,max(-.3,n.z)*h*k))
    me=bpy.data.meshes.new('crag'); bm.to_mesh(me); bm.free(); me.materials.append(M[m]); link(me,'crag',loc)
def tree(loc,h=1,seed=0):
    r=random.Random(seed); link(lathe([(h*.09,-.1*h),(h*.06,.2*h),(h*.045,.6*h),(0,.8*h)],'trunk',9),'tr',loc)
    for i in range(7):
        bm=bmesh.new(); bmesh.ops.create_icosphere(bm,subdivisions=4,radius=1); s=h*r.uniform(.2,.33); o=Vector((r.uniform(-.27,.27),r.uniform(-.27,.27),r.uniform(.6,1.12)))*h
        for v in bm.verts: v.co*=1+.33*fb(v.co*2.3+Vector((seed+i,0,0)),5)+.12*noise.noise(v.co*9)
        me=bpy.data.meshes.new('lf'); bm.to_mesh(me); bm.free(); me.materials.append(M['leaf']); link(me,'lf',(loc[0]+o.x,loc[1]+o.y,loc[2]+o.z),scale=(s,s,s*.85))
def cypress(loc,h=1,seed=0):
    bm=bmesh.new(); bmesh.ops.create_icosphere(bm,subdivisions=5,radius=1)
    for v in bm.verts: n=v.co.copy(); k=1+.22*fb(n*3+Vector((seed,0,0)),5); t=(n.z+1)/2; v.co=Vector((n.x*h*.17*k*(1.25-t*.9),n.y*h*.17*k*(1.25-t*.9),(t*1.0+.1)*h))
    me=bpy.data.meshes.new('cy'); bm.to_mesh(me); bm.free(); me.materials.append(M['leaf']); link(me,'cy',loc)
def rod(a,b,r,m):
    a,b=Vector(a),Vector(b); me=lathe([(0,0),(r,0),(r,(b-a).length),(0,(b-a).length)],m,8); o=link(me,'rod',a); o.rotation_mode='QUATERNION'; o.rotation_quaternion=(b-a).to_track_quat('Z','Y')
def balloon(loc,s=1,c=('b1','b2'),band='gold'):
    n=24; prof=[]; 
    for i in range(n+1):
        t=i/n; a=t*math.pi; r=math.sin(a)**.9*(1.0-.16*(1-t)) ; z=-math.cos(a); z=z*1.02 if z>0 else z*1.22; prof.append((max(r,.0)*s,z*s+2.1*s))
    prof[0]=(.16*s,prof[0][1]); bm=bmesh.new(); seg=48; rings=[[bm.verts.new(((r*(1+.035*abs(math.sin(i*math.pi/3))))*math.cos(2*math.pi*i/seg),(r*(1+.035*abs(math.sin(i*math.pi/3))))*math.sin(2*math.pi*i/seg),z)) for i in range(seg)] for r,z in prof]
    for k in range(n):
        for i in range(seg):
            f=bm.faces.new((rings[k][i],rings[k][(i+1)%seg],rings[k+1][(i+1)%seg],rings[k+1][i])); f.material_index=2 if k in(9,10) else (i//6)%2 if k>10 else 0
    bmesh.ops.recalc_face_normals(bm,faces=bm.faces); me=bpy.data.meshes.new('bal'); bm.to_mesh(me); bm.free()
    for x in (c[0],c[1],band): me.materials.append(M[x])
    link(me,'bal',loc,smooth=True)
    link(lathe([(0,0),(.26*s,0),(.32*s,.1*s),(.34*s,.34*s),(.38*s,.36*s),(.38*s,.42*s),(.30*s,.42*s),(.28*s,.1*s),(0,.08*s)],['wood','wood','wood','gold','gold','gold','wood','wood'],16),'bk',loc)
    for i in range(8): a=i*math.pi/4; rod((loc[0]+math.cos(a)*.35*s,loc[1]+math.sin(a)*.35*s,loc[2]+.4*s),(loc[0]+math.cos(a)*.80*s,loc[1]+math.sin(a)*.80*s,loc[2]+1.52*s),.012*s,'rope')
def bridge(a,b,sag=.3,w=.32,n=None):
    a,b=Vector(a),Vector(b); L=(b-a).length; n=n or int(L/.11); d=(b-a).normalized(); side=Vector((-d.y,d.x,0)).normalized()
    P=lambda t:a.lerp(b,t)+Vector((0,0,-sag*4*t*(1-t)))
    me=box(L/n*.8,w,.03,'wood')
    for i in range(n): t=(i+.5)/n; o=link(me,'pl',P(t)); q=P(min(1,t+.01))-P(t-.01); o.rotation_euler=(random.uniform(-.05,.05),-math.atan2(q.z,math.hypot(q.x,q.y)),math.atan2(q.y,q.x))
    for s in (-1,1):
        for h in (.0,.24):
            c=bpy.data.curves.new('rp','CURVE'); c.dimensions='3D'; c.bevel_depth=.012; sp=c.splines.new('POLY'); sp.points.add(30)
            for i in range(31): q=P(i/30)+side*s*w*.5+Vector((0,0,h)); sp.points[i].co=(*q,1)
            o=bpy.data.objects.new('rp',c); c.materials.append(M['rope']); bpy.context.scene.collection.objects.link(o)
        for i in range(0,n+1,max(1,n//10)): q=P(i/n)+side*s*w*.5; rod(q,q+Vector((0,0,.27)),.014,'wood')
def lantern(loc,s=1):
    link(lathe([(.2*s,0),(.2*s,.1*s),(.1*s,.16*s),(.08*s,.8*s),(.16*s,.86*s),(.16*s,.92*s)],['stone','gold','stone','gold','gold'],16),'lt',loc); link(lathe([(.11*s,.92*s),(.15*s,1.05*s),(.11*s,1.2*s)],'cyan',16),'lg',loc,smooth=True)
    link(lathe([(.18*s,1.2*s),(.12*s,1.32*s),(.03*s,1.4*s),(0,1.55*s)],['dome','gold','gold'],16),'lc',loc)
def arch(loc,w=1.2,h=1.5,rot=0,m='stone'):
    R=Matrix.Rotation(rot,3,'Z'); n=11
    for s in(-1,1):
        for k in range(5): o=link(box(.24,.30,h*.6/5*.96,m),'ar',Vector(loc)+R@Vector((s*w/2,0,h*.6*(k+.5)/5)),rot+random.uniform(-.05,.05))
    for i in range(n):
        a=math.pi*(i+.5)/n; o=link(box(.26 if i!=n//2 else .36,.32,math.pi*w/2/n*.94,m if i!=n//2 else 'gold'),'av',Vector(loc)+R@Vector((math.cos(a)*w/2,0,h*.6+math.sin(a)*w/2))); o.rotation_euler=(0,-a,0); o.rotation_euler=(R.to_4x4()@Matrix.Rotation(-a,4,'Y')).to_euler()
def camera(loc,to,lens=35):
    c=bpy.data.cameras.new('c'); c.lens=lens; o=bpy.data.objects.new('c',c); o.location=loc; o.rotation_euler=(Vector(to)-Vector(loc)).to_track_quat('-Z','Y').to_euler(); bpy.context.scene.collection.objects.link(o); bpy.context.scene.camera=o; c.clip_end=500
def light(sun,strength,rot,amb,k,angle=2):
    s=bpy.data.lights.new('s','SUN'); s.energy=strength; s.color=srgb(sun)[:3]; s.angle=math.radians(angle); o=bpy.data.objects.new('s',s); o.rotation_euler=[math.radians(x) for x in rot]; bpy.context.scene.collection.objects.link(o)
    w=bpy.data.worlds.new('w'); bpy.context.scene.world=w; w.use_nodes=True; b=w.node_tree.nodes.get('Background') or w.node_tree.nodes.new('ShaderNodeBackground'); b.inputs[0].default_value=srgb(amb); b.inputs[1].default_value=k
def render(path,w,h,spp):
    s=bpy.context.scene; s.render.engine='CYCLES'; s.cycles.device='CPU'; s.cycles.samples=spp; s.cycles.use_denoising=True; s.cycles.max_bounces=4; s.cycles.diffuse_bounces=2; s.cycles.use_adaptive_sampling=True
    s.render.film_transparent=True; s.render.resolution_x=w; s.render.resolution_y=h; s.render.resolution_percentage=100; s.view_settings.view_transform='Standard'
    v=s.view_layers[0]; v.use_pass_z=True; s.render.image_settings.media_type='MULTI_LAYER_IMAGE' if hasattr(s.render.image_settings,'media_type') else None; s.render.image_settings.file_format='OPEN_EXR_MULTILAYER'; s.render.image_settings.color_depth='32'; s.render.filepath=path; bpy.ops.render.render(write_still=True)
