# original gadgets for the roof, in metres (a car is 2 m wide), forward -Y, standing on z=0. Objects: Spin..., Slide...,
# Muzzle. python3 tools/blender/gadgets.py OUT_DIR g (needs bpy); then tools/browser/examples/ship_gadgets.rs
import bpy,sys,os,math
from mathutils import Vector,Matrix
src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'toppers.py')).read(); exec(src[:src.index('\ndef top_hat')])
def fwd(o,at=(0,0,0)):                                  # a lathe made upwards, laid to point forward
    o.data.transform(Matrix.Translation(at)@Matrix.Rotation(math.radians(90),4,'X')); return o
def L(P,m,n=14,idx=None,at=(0,0,0),name='o',**k): return fwd(lathe(P,m,name,n,idx,**k),at)
def box(x0,x1,y0,y1,z0,z1,m,bevel=.0,name='box'):
    V=[(x,y,z) for x in(x0,x1) for y in(y0,y1) for z in(z0,z1)]; o=obj(name,V,[(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)],m,smooth=False)
    if bevel: b=o.modifiers.new('b','BEVEL'); b.width=bevel; b.segments=2; b.limit_method='ANGLE'
    return o
def join(objs,name,pivot=None):
    bpy.ops.object.select_all(action='DESELECT'); 
    for o in objs:
        bpy.context.view_layer.objects.active=o
        for md in list(o.modifiers): bpy.ops.object.modifier_apply(modifier=md.name)
    for o in objs: o.select_set(True)
    bpy.context.view_layer.objects.active=objs[0]; bpy.ops.object.join(); o=objs[0]; o.name=name
    if pivot: o.data.transform(Matrix.Translation(-Vector(pivot))); o.location=pivot
    return o
def empty(name,at): e=bpy.data.objects.new(name,None); e.location=at; bpy.context.scene.collection.objects.link(e); return e
def mount(c,d,w=.34):                                   # a turntable and a yoke
    lathe([(0,0),(w,0),(w+.02,.03),(w,.07),(w-.08,.10),(0,.10)],[d,c],n=20,idx=lambda j,i:1 if j in(1,2) else 0)
def minigun():
    y=mat('Paint yellow','#ffb20f'); d=mat('Paint dark','#23262e'); s=mat('Chrome steel','#aeb6c2'); g=mat('Glow heat','#ff6a1a'); mount(y,d)
    for x in(-1,1): box(x*.17-.025,x*.17+.025,-.12,.18,.08,.36,y,.015)
    L([(0,-.42),(.12,-.42),(.16,-.36),(.17,-.1),(.17,.08),(.15,.12),(0,.12)],[d,y],n=16,idx=lambda j,i:1 if j in(3,) else 0,at=(0,0,.32)); box(-.05,.05,.02,.30,.46,.52,d,.01); ball((0,.40,.32),.075,g,n=10,rows=6)
    B=[L([(0,.10),(.028,.10),(.028,.86),(.034,.87),(.034,.94),(.018,.94),(.018,.8),(0,.8)],[s,d],n=8,idx=lambda j,i:1 if j>4 else 0,at=(.085*math.cos(k*math.pi/3),0,.32+.085*math.sin(k*math.pi/3))) for k in range(6)]
    B+=[L([(.05,z),(.128,z),(.128,z+.05),(.05,z+.05),(.05,z)],d,n=16,at=(0,0,.32)) for z in(.14,.5,.80)]
    join(B,'Spin barrels',(0,-.5,.32)); empty('Muzzle',(0,-.96,.32))
    box(.2,.42,-.08,.26,.14,.40,d,.02); box(.425,.43,-.02,.20,.20,.34,g); tube([(.31,-.02,.40),(.27,-.10,.46),(.16,-.12,.43)],.035,s,n=6)
def rockets():
    r=mat('Paint red','#d81f2a'); d=mat('Paint dark','#23262e'); w=mat('Paint white','#f1efe8'); s=mat('Chrome steel','#aeb6c2'); g=mat('Glow lamp','#ffd24a'); mount(r,d,.3)
    box(-.06,.06,-.12,.16,.08,.30,d,.02); T=[]
    for x in(-.2,.2):
        T.append(L([(0,-.46),(.10,-.46),(.17,-.40),(.17,.42),(.19,.44),(.19,.54),(.135,.54),(.135,.1),(0,.1)],[w,r,d],n=16,idx=lambda j,i:1 if j in(3,4) else 2 if j>5 or j==0 else 0,at=(x,0,.36)))
        T.append(L([(0,.12),(.12,.12),(.12,.34),(.07,.46),(0,.50)],[s,r],n=12,idx=lambda j,i:1 if j>1 else 0,at=(x,0,.36)))
    T.append(box(-.09,.09,-.3,.28,.28,.44,r,.02)); T.append(ball((0,-.30,.40),.05,g,n=8,rows=5)); join(T,'Slide tubes',(0,0,.36)); empty('Muzzle',(0,-.56,.36))
def mortar():
    g=mat('Paint green','#2fa35a'); d=mat('Paint dark','#23262e'); y=mat('Paint yellow','#ffc21a'); s=mat('Chrome steel','#aeb6c2'); mount(g,d,.36)
    for x in(-1,1): slab([(-.10,.08),(.20,.08),(.10,.42),(-.02,.42)],.05,g,bevel=.012).data.transform(Matrix.Translation((x*.24,0,0))@Matrix.Rotation(math.pi/2,4,'Z'))
    o=lathe([(0,-.30),(.14,-.28),(.20,-.18),(.20,.1),(.215,.12),(.215,.17),(.20,.19),(.20,.44),(.235,.46),(.235,.55),(.165,.55),(.165,.2),(0,.2)],[g,y,d],n=18,idx=lambda j,i:1 if j in(4,8) else 2 if j>9 else 0); o.data.transform(Matrix.Translation((0,.02,.40))@Matrix.Rotation(math.radians(52),4,'X')); o.name='Slide tube'
    e=ball((0,0,0),.155,d,n=12,rows=7); e.data.transform(Matrix.Translation((0,.02,.40))@Matrix.Rotation(math.radians(52),4,'X')@Matrix.Translation((0,0,.42))); join([o,e],'Slide tube',(0,.02,.40))
    empty('Muzzle',(0,.02-.56*math.sin(math.radians(52)),.40+.56*math.cos(math.radians(52))))
    for x in(-1,1): lathe([(0,0),(.06,0),(.06,.03),(0,.03)],s,n=10).data.transform(Matrix.Translation((x*.27,.02,.40))@Matrix.Rotation(x*math.pi/2,4,'Y'))
def layer():
    p=mat('Paint purple','#7a35d8'); d=mat('Paint dark','#23262e'); y=mat('Paint yellow','#ffc21a'); g=mat('Glow lamp','#ff4a3a'); s=mat('Chrome steel','#aeb6c2')
    box(-.36,.36,-.30,.24,.0,.10,d,.02); box(-.34,.34,-.32,.12,.10,.44,p,.04); box(-.24,.24,-.34,-.30,.18,.36,d,.01)
    for x in(-.12,0,.12): box(x-.025,x+.025,-.345,-.34,.21,.33,g)
    o=slab([(.10,.40),(.10,.10),(.42,.02),(.42,.06),(.16,.16),(.16,.40)],.5,y,bevel=.008); o.data.transform(Matrix.Rotation(math.pi/2,4,'Z'))
    for x in(-.31,.31): tube([(x,-.24,.46),(x,.0,.52),(x,.10,.46)],.025,s,n=6)
    B=[]
    for k in range(3): m=lathe([(0,0),(.15,0),(.18,.03),(.155,.055),(.08,.075),(.05,.10),(0,.10)],[d,y,g],n=12,idx=lambda j,i:1 if j==2 else 2 if j>4 else 0); m.data.transform(Matrix.Translation((0,.16+.0*k,.20+.11*k-.0)))
    empty('Muzzle',(0,.44,.10))
def pulse():
    b=mat('Paint blue','#1f6fe8'); d=mat('Paint dark','#23262e'); w=mat('Paint white','#eef1f5'); g=mat('Glow core','#5af0ff'); s=mat('Chrome steel','#aeb6c2'); mount(b,d,.3)
    box(-.05,.05,-.10,.14,.08,.28,d,.015); T=[]
    T.append(L([(0,-.40),(.09,-.38),(.16,-.28),(.18,-.05),(.15,.06),(.0,.06)],[w,b],n=16,idx=lambda j,i:1 if j in(0,3) else 0,at=(0,0,.36)))
    T.append(L([(0,.0),(.055,.0),(.055,.62),(0,.62)],g,n=10,at=(0,0,.36)))
    for z in(.10,.24,.38,.52): T.append(L([(.055,z),(.13-.06*z,z),(.13-.06*z,z+.07),(.055,z+.07),(.055,z)],[w,s],n=16,idx=lambda j,i:1 if j==1 else 0,at=(0,0,.36)))
    for a in(90,210,330): 
        c,q=math.cos(math.radians(a)),math.sin(math.radians(a)); T.append(tube([(c*.15,-.0,.36+q*.15),(c*.17,-.3,.36+q*.17),(c*.09,-.70,.36+q*.09)],[.03,.028,.015],b,n=6))
    join(T,'Slide gun',(0,0,.36)); empty('Muzzle',(0,-.66,.36))
ALL={'minigun':minigun,'rockets':rockets,'mortar':mortar,'mine-layer':layer,'pulse':pulse}
if WHAT=='g':
    for n in (ONLY or ALL):
        bpy.ops.wm.read_factory_settings(use_empty=True); MATS.clear(); ALL[n]()
        bpy.ops.export_scene.gltf(filepath=os.path.join(OUT,n+'.glb'),export_format='GLB',export_yup=True,export_apply=True,export_extras=True); print('MADE',n,sum(len(p.vertices)-2 for o in bpy.context.scene.objects if o.type=='MESH' for p in o.data.polygons),os.path.getsize(os.path.join(OUT,n+'.glb')))
