# original toppers (assets/toppers): a shape each, for a car 2 m wide that faces -Y, standing on the origin; and their
# pictures for the menu. python3 tools/blender/toppers.py OUT_DIR g|p|gp [names...] (needs bpy; g: models, p: pictures)
import bpy,sys,os,math
from mathutils import Vector,Matrix,Quaternion
a=sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else sys.argv[1:]
OUT=a[0]; WHAT=a[1]; ONLY=a[2:]
S=16
def lin(h): 
    c=[int(h[i:i+2],16)/255 for i in(1,3,5)]; return tuple(x/12.92 if x<=.04045 else ((x+.055)/1.055)**2.4 for x in c)
MATS={}
def mat(name,h):
    """name: Chrome, Paint, Glow or something matte"""
    key=name+' '+h
    if key in MATS and MATS[key].name: return MATS[key]
    m=bpy.data.materials.new(key); m.use_nodes=True; p=m.node_tree.nodes['Principled BSDF']; p.inputs['Base Color'].default_value=(*lin(h),1)
    k=name.split()[0]; p.inputs['Metallic'].default_value=1 if k=='Chrome' else 0; p.inputs['Roughness'].default_value={'Chrome':.18,'Paint':.28,'Glow':.5}.get(k,.75)
    if k=='Chrome':                                          # in the game: half its color, and a strong shine in it
        m['shine']=''.join('%02X'%round(int(h[i:i+2],16)*.78) for i in(1,3,5))+'98'
    if k=='Glow': p.inputs['Emission Color'].default_value=(*lin(h),1); p.inputs['Emission Strength'].default_value=1.6
    MATS[key]=m; return m
def obj(name,V,F,mats,idx=None,smooth=True,angle=42):
    me=bpy.data.meshes.new(name); me.from_pydata([tuple(v) for v in V],[],F)
    for m in (mats if isinstance(mats,(list,tuple)) else [mats]): me.materials.append(m)
    for i,p in enumerate(me.polygons):
        p.use_smooth=smooth
        if idx: p.material_index=idx[i] if isinstance(idx,list) else idx(i,p)
    me.validate(); o=bpy.data.objects.new(name,me); bpy.context.scene.collection.objects.link(o)
    if smooth:
        import bmesh; b=bmesh.new(); b.from_mesh(me); bmesh.ops.remove_doubles(b,verts=b.verts,dist=1e-5); bmesh.ops.recalc_face_normals(b,faces=b.faces); bmesh.ops.split_edges(b,edges=[e for e in b.edges if len(e.link_faces)==2 and e.calc_face_angle(0)>math.radians(angle)]); b.to_mesh(me); b.free()
    else:
        import bmesh; b=bmesh.new(); b.from_mesh(me); bmesh.ops.remove_doubles(b,verts=b.verts,dist=1e-5); bmesh.ops.recalc_face_normals(b,faces=b.faces); b.to_mesh(me); b.free()
    return o
def lathe(P,m,name='o',n=S,idx=None,sx=1,sy=1,fn=None,**k):
    """profile [(r,z)] turned about z; r=0 at an end closes it. fn moves each corner"""
    V=[];F=[];I=[];rows=[]
    for j,(r,z) in enumerate(P):
        if r<1e-6: rows.append([len(V)]); V.append((0,0,z))
        else: rows.append(list(range(len(V),len(V)+n))); V+=[(r*sx*math.sin(2*math.pi*i/n),r*sy*math.cos(2*math.pi*i/n),z) for i in range(n)]
    for j in range(len(P)-1):
        A,B=rows[j],rows[j+1]
        for i in range(n):
            q=(A[i%len(A)],A[(i+1)%len(A)],B[(i+1)%len(B)],B[i%len(B)]); q=tuple(dict.fromkeys(q))
            if len(q)>2: F.append(q); I.append(idx(j,i) if idx else 0)
    if fn: V=[fn(Vector(v)) for v in V]
    return obj(name,V,F,m,I,**k)
def tube(P,R,m,name='o',n=8,idx=None,cap=True,flat=1,**k):
    """along a path, radius each"""
    P=[Vector(p) for p in P]; V=[];F=[];I=[]; R=R if isinstance(R,(list,tuple)) else [R]*len(P); up=None
    for i,p in enumerate(P):
        t=(P[min(i+1,len(P)-1)]-P[max(i-1,0)]).normalized()
        if up is None: up=Vector((0,0,1)) if abs(t.z)<.9 else Vector((0,1,0))
        s=t.cross(up).normalized(); up=s.cross(t).normalized()
        V+=[p+(s*math.cos(2*math.pi*j/n)+up*math.sin(2*math.pi*j/n)*flat)*R[i] for j in range(n)]
    for i in range(len(P)-1):
        for j in range(n): F.append((i*n+j,i*n+(j+1)%n,(i+1)*n+(j+1)%n,(i+1)*n+j)); I.append(idx(i,j) if idx else 0)
    if cap: F+=[tuple(range(n)),tuple(range((len(P)-1)*n,len(P)*n))]; I+=[I[0],I[-1]]
    return obj(name,V,F,m,I,**k)
def slab(outline,depth,m,name='o',axis='y',bevel=0,**k):
    """an outline (x,z), as thick as depth along y"""
    n=len(outline); V=[(x,-depth/2,z) for x,z in outline]+[(x,depth/2,z) for x,z in outline]
    F=[tuple(range(n)),tuple(range(2*n-1,n-1,-1))]+[(i,i+n,(i+1)%n+n,(i+1)%n) for i in range(n)]
    o=obj(name,V,F,m,smooth=False,**k)
    if bevel: 
        b=o.modifiers.new('b','BEVEL'); b.width=bevel; b.segments=1; b.limit_method='ANGLE'
    return o
def ball(c,r,m,name='o',n=12,rows=7,sx=1,sy=1,sz=1,idx=None,**k):
    P=[(math.sin(math.pi*j/rows)*r if 0<j<rows else 0,-math.cos(math.pi*j/rows)*r*sz) for j in range(rows+1)]
    o=lathe(P,m,name,n,idx,sx,sy,**k); o.data.transform(Matrix.Translation(c)); return o
def place(o,loc=(0,0,0),rot=(0,0,0),s=1):
    from mathutils import Euler
    s=s if isinstance(s,(tuple,list)) else (s,)*3
    o.data.transform(Matrix.Translation(loc)@Euler([math.radians(x) for x in rot]).to_matrix().to_4x4()@Matrix.Diagonal((*s,1))); return o
def ring(R,z=0,n=24,dz=None,s=1): return [(R*math.sin(2*math.pi*i/n),R*math.cos(2*math.pi*i/n)*s,z+(dz(2*math.pi*i/n) if dz else 0)) for i in range(n+1)]
def star(r,q,k=5,turn=0): return [((r if i%2==0 else q)*math.sin(math.pi*i/k+turn),(r if i%2==0 else q)*math.cos(math.pi*i/k+turn)) for i in range(2*k)]

def top_hat():
    b=mat('Paint black','#17171c'); r=mat('Paint band','#c01824')
    P=[(0,.0),(.235,.0),(.375,.012),(.39,.028),(.375,.036),(.243,.03),(.235,.045),(.232,.13),(.236,.36),(.262,.47),(.258,.485),(.24,.488),(0,.478)]
    lathe(P,[b,r],n=20,idx=lambda j,i:1 if j==6 else 0,sy=1.06,fn=lambda v:Vector((v.x,v.y,v.z+(abs(v.x)**2*.55 if v.xy.length>.3 else 0)-.0)))
def crown():
    g=mat('Chrome gold','#ffc23a'); red=mat('Paint ruby','#d8102c'); blue=mat('Paint sapphire','#1448e8'); fur=mat('Fur','#f1ece2'); vel=mat('Velvet','#8a1030')
    n=20; V=[];F=[]; I=[]
    for i in range(n):
        a=2*math.pi*i/n; hi=.33 if i%4==0 else .19 if i%4==2 else .25; hi=.36 if i%4==0 else .20 if i%2==0 else .245
        for r,z in((.262,.05),(.275,.13),(.262+.05*(hi/.36),hi),(.245+.05*(hi/.36),hi),(.25,.13),(.24,.05)): V.append((r*math.sin(a),r*math.cos(a),z))
    for i in range(n):
        for k in range(5): F.append((i*6+k,((i+1)%n)*6+k,((i+1)%n)*6+k+1,i*6+k+1)); I.append(0)
    obj('c',V,F,[g],I,angle=30)
    tube(ring(.262,.035,20),.045,fur,n=6,cap=False); ball((0,0,.07),.235,vel,sz=.55,n=16,rows=6)
    for i in range(5):
        a=2*math.pi*i*4/n; ball((.315*math.sin(a),.315*math.cos(a),.385),.034,g,n=8,rows=5)
        for d,m in((0,red),(2,blue)):
            a=2*math.pi*(i*4+d)/n; o=ball((0,0,0),.03,m,n=8,rows=4,sy=.5); place(o,(.274*math.sin(a),.274*math.cos(a),.115),(0,0,-math.degrees(a)))
def cone():
    o=mat('Paint orange','#ff5a10'); w=mat('Paint white','#f4f4f0'); 
    lathe([(.0,.045),(.215,.045),(.205,.06),(.165,.19),(.128,.31),(.098,.41),(.062,.53),(.045,.57),(.03,.575),(0,.56)],[o,w],n=18,idx=lambda j,i:1 if j in(3,5) else 0)
    sl=[(-.29,-.0),(.29,-.0),(.29,.03),(.265,.05),(-.265,.05),(-.29,.03)]
    q=slab([(x,z) for x,z in sl],.58,o); 
def propeller():
    cs=['#e02020','#ffcc10','#1858e0','#18a038']; m=[mat('Paint '+c,c) for c in cs]; y=mat('Paint yellow','#ffcc10'); g=mat('Chrome','#d8dce4')
    lathe([(.285,.0),(.29,.05),(.275,.15),(.225,.235),(.14,.29),(.03,.312),(0,.313)],m,n=24,idx=lambda j,i:(i//3)%4,sy=1.0)
    lathe([(.0,.02),(.27,.02),(.285,.0)],m[2],n=24)
    # the peak, to the front
    n=9; V=[];F=[]
    for i in range(n):
        t=-1+2*i/(n-1); an=t*1.05
        for r,z in((.27,.045),(.27+.20*math.cos(an*1.2),.025-.03*abs(t)),(.27+.20*math.cos(an*1.2),.01-.03*abs(t)),(.27,.02)): V.append((r*math.sin(an),-r*math.cos(an),z))
    for i in range(n-1):
        for k in range(4): F.append((i*4+k,i*4+(k+1)%4,(i+1)*4+(k+1)%4,(i+1)*4+k))
    F+=[(0,1,2,3),tuple((n-1)*4+k for k in(3,2,1,0))]; obj('peak',V,F,m[2])
    tube([(0,0,.30),(0,0,.40)],.014,g,n=8); ball((0,0,.315),.035,y,n=10,rows=5)
    V=[];F=[]                                               # two blades, twisted
    for s in(0,1):
        for i in range(5):
            t=i/4; r=.015+.265*t; w=.012+.055*math.sin(math.pi*min(1,.18+t*.82))**.8; tw=.5-.25*t; b=len(V)
            for q in(-1,1):
                for h in(-1,1):
                    p=Vector((r,q*w*math.cos(tw)-h*.006*math.sin(tw),q*w*math.sin(tw)+h*.006*math.cos(tw))); V.append((-p.x,-p.y,p.z) if s else p)
        b=s*20
        for i in range(4):
            A=b+i*4;B=A+4; F+=[(A,A+1,B+1,B),(A+2,B+2,B+3,A+3),(A,B,B+2,A+2),(A+1,A+3,B+3,B+1)]
        F+=[(b,b+2,b+3,b+1),(b+16,b+17,b+19,b+18)]
    o=obj('Spin blades',[(v[0],v[1],v[2]) for v in V],F,mat('Paint red','#e02020'),angle=50); h=ball((0,0,0),.034,y,n=10,rows=6,name='Spin hub'); 
    for x in(o,h): x.location=(0,0,.405)
def party():
    cs=['#ff2a8a','#20c8f0','#ffd820']; m=[mat('Paint '+c,c) for c in cs]; P=[(0,0),(.2,0)]+[(.2*(1-t/9),.56*t/9) for t in range(1,9)]+[(.004,.56)]
    lathe(P,m,n=18,idx=lambda j,i:(j+i//3)%3 if j else 0); 
    for i in range(14):
        a=i*2.4; b=math.acos(1-2*(i+.5)/14); d=Vector((math.sin(b)*math.sin(a),math.sin(b)*math.cos(a),math.cos(b))); s=ball((0,0,0),.036,m[2],n=5,rows=3); s.data.transform(Matrix.Translation(Vector((0,0,.585))+d*.045))
    tube(ring(.2,.0,18),.016,mat('Paint white','#f6f2ee'),n=5,cap=False)
def cowboy():
    t=mat('Felt tan','#8a5a30'); d=mat('Leather','#3a2010'); g=mat('Chrome','#e8d8b0')
    def f(v):
        r=v.xy.length
        if r>.23: v.z+=min(1,max(0,abs(v.x)-.2)/.25)**1.4*.14-(max(0,abs(v.y)-.24)/.2)*.03
        if v.z>.2 and r<.25: v.z-=.075*math.exp(-(v.x/.055)**2)*(v.z-.2)/.12; v.x*=1-.28*(1 if v.y<0 else .55)*(v.z-.2)/.12
        return v
    lathe([(0,0),(.2,.0),(.33,.004),(.45,.016),(.462,.024),(.45,.03),(.33,.022),(.215,.02),(.205,.03),(.20,.085),(.193,.2),(.185,.28),(.15,.325),(.08,.335),(0,.335)],[t,d],n=28,idx=lambda j,i:1 if j==8 else 0,sy=1.18,fn=f,angle=60)
    o=slab(star(.05,.022),.012,g); place(o,(0,-.246,.062),(0,0,0))
def viking():
    s=mat('Chrome steel','#aeb6c4'); b=mat('Chrome bronze','#c88a3a'); h=mat('Horn','#efe2c2'); h2=mat('Horn tip','#6a4a2c')
    lathe([(.0,.02),(.27,.02),(.275,.05),(.262,.14),(.21,.235),(.12,.295),(.03,.315),(0,.316)],s,n=20,sy=1.08)
    tube(ring(.278,.04,20,s=1.08),.026,b,n=6,cap=False); tube([(0,-.295,.04),(0,-.27,.16),(0,-.2,.25),(0,-.08,.31),(0,.08,.31),(0,.2,.25),(0,.27,.16),(0,.295,.04)],.022,b,n=6,flat=.6)
    lathe([(.016,.31),(.03,.33),(.012,.37),(0,.40)],b,n=8)
    for q in(-1,1):
        P=[(q*(.24+.21*math.sin(t*1.5)),-.02*t,.12+.30*t**1.5) for t in[i/7 for i in range(8)]]; P=[(q*(.245+.20*math.sin(min(t*1.9,1.9))),-.03*t,.11+.02*t+.34*t**2) for t in[i/8 for i in range(9)]]
        tube(P,[.062*(1-t/8.4)**.75 for t in range(9)],[h,h2],n=8,idx=lambda i,j:1 if i>6 else 0,angle=70); o=tube(ring(.068,0,10),.016,b,n=5,cap=False); place(o,(q*.25,0,.112),(0,90,0))
def wizard():
    p=mat('Cloth violet','#3a1c9a'); y=mat('Paint star','#ffd638'); b=mat('Cloth band','#e8b820')
    def f(v):
        if v.z>.16: t=(v.z-.16)/.52; v.y+=.23*t**2.2; v.x+=.05*math.sin(t*4); v.z-=.10*t**3
        if v.xy.length>.3 and v.z<.06: v.z+=.02*math.sin(3*math.atan2(v.x,v.y)+1)
        return v
    lathe([(0,0),(.2,0),(.36,.006),(.40,.02),(.36,.028),(.225,.026),(.215,.04),(.205,.095),(.175,.18),(.14,.28),(.115,.36),(.085,.45),(.052,.55),(.022,.64),(.0,.68)],[p,b],n=20,idx=lambda j,i:1 if j==6 else 0,fn=f,angle=60)
    for r,(a,z,k) in enumerate(((0,.16,1),(70,.25,.8),(150,.17,.9),(215,.30,.7),(290,.17,.95),(330,.38,.6))):
        R=.215-(z-.04)*.33; o=slab(star(.045*k,.019*k),.02,y); place(o,(0,0,0),(-18,0,0)); o.data.transform(Matrix.Rotation(math.radians(a),4,'Z')@Matrix.Translation((0,-R,z))); off=.23*max(0,(z-.16)/.52)**2.2; o.data.transform(Matrix.Translation((.05*math.sin(max(0,(z-.16)/.52)*4),off,0)))
def chef():
    w=mat('Cloth white','#f4f2ee'); g=mat('Cloth grey','#dcd8d4')
    lathe([(0,0),(.2,0),(.205,.02),(.2,.18),(.205,.19)],w,n=20)
    def f(v):
        a=math.atan2(v.x,v.y); k=1+.10*abs(math.sin(a*3.5))*min(1,max(0,(v.z-.19)/.06)); return Vector((v.x*k,v.y*k,v.z+.02*math.sin(a*3+1)*(v.z>.25)))
    lathe([(.2,.18),(.26,.22),(.295,.29),(.29,.36),(.23,.41),(.12,.425),(0,.41)],w,n=28,fn=f,angle=75)
def duck():
    y=mat('Paint duck','#ffc814'); o_=mat('Paint bill','#ff6a10'); b=mat('Paint eye','#101014'); w=mat('Paint white','#ffffff')
    def body(v): 
        t=(v.y+.02)/.3; v.z+=max(0,t)**2.2*.16; v.x*=1-.30*max(0,t)**2; return v
    ball((0,0,0),.27,y,n=18,rows=9,sx=.82,sy=1.08,sz=.62,fn=lambda v:body(v+Vector((0,0,0)))); bpy.context.scene.collection.objects[-1].data.transform(Matrix.Translation((0,.03,.155)))
    ball((0,-.13,.40),.155,y,n=16,rows=9,sx=.95,sz=.95); tube([(0,-.10,.22),(0,-.12,.32)],[.13,.115],y,n=12,cap=False)
    for q in(-1,1):
        ball((q*.075,-.255,.435),.027,b,n=8,rows=5); ball((q*.082,-.278,.445),.009,w,n=5,rows=3); o=ball((0,0,0),.15,y,n=10,rows=6,sx=.28,sy=1,sz=.6); place(o,(q*.215,.06,.19),(12,0,q*-8))
    o=ball((0,0,0),.085,o_,n=12,rows=6,sx=1,sy=.95,sz=.24); place(o,(0,-.30,.385),(8,0,0)); o=ball((0,0,0),.065,o_,n=10,rows=5,sy=.95,sz=.22); place(o,(0,-.285,.362),(18,0,0))
def siren():
    k=mat('Paint black','#1c1c20'); g=mat('Chrome','#dfe3ea'); r=mat('Glow red','#ff2018'); r2=mat('Glow dark','#8a0a08'); 
    lathe([(0,.0),(.21,.0),(.21,.05),(.19,.075),(0,.075)],k,n=20); tube(ring(.195,.075,20),.014,g,n=5,cap=False)
    lathe([(.165,.075),(.165,.2),(.15,.255),(.10,.295),(0,.31)],[r2,r],n=20,idx=lambda j,i:1 if i%4==0 else 0)
    # the light that goes round, outside where it can be seen
    for q in(0,180):
        n=6; V=[(0,0,.0)]; an=.30; o=[]
        V=[(.172*math.sin(t),.172*math.cos(t),z) for z in(-.06,.05) for t in[-an+2*an*i/n for i in range(n+1)]]
        F=[(i,i+1,i+n+2,i+n+1) for i in range(n)]
        o=obj('Spin light',V,F,mat('Glow light','#ffd0b0')); o.data.transform(Matrix.Rotation(math.radians(q),4,'Z')); o.location=(0,0,.145)
def halo():
    g=mat('Glow gold','#ffe070'); tube(ring(.21,.0,28),.026,g,n=8,cap=False,name='Spin ring'); bpy.context.scene.collection.objects[-1].location=(0,0,.30)
    tube([(0,.0,.0),(0,.0,.29)],.005,mat('Chrome','#c8ccd4'),n=5); 
    for i in range(3): a=2*math.pi*i/3; tube([(0,0,.285),(.205*math.sin(a),.205*math.cos(a),.298)],.004,mat('Chrome','#c8ccd4'),n=4)
def horns():
    r=mat('Paint devil','#c80c14'); k=mat('Paint tip','#2a0406')
    for q in(-1,1):
        P=[(q*(.17+.11*math.sin(t*2.2)),-.02+.02*t-.09*t*t,-.01+.33*t) for t in[i/9 for i in range(10)]]
        tube(P,[.075*(1-t/9.3)**.8 for t in range(10)],[r,k],n=10,idx=lambda i,j:1 if i>6 else 0,angle=70); tube(ring(.08,0,12),.018,k,n=5,cap=False); place(bpy.context.scene.collection.objects[-1],(q*.17,-.02,.01))
def bunny():
    w=mat('Fur white','#f6f1ee'); p=mat('Ear pink','#ff9ab4')
    for q in(-1,1):
        P=[(q*(.075+.10*t+.03*t*t),.05*t+.03*math.sin(t*3),.0+.56*t) for t in[i/8 for i in range(9)]]; R=[.055,.075,.088,.092,.088,.078,.062,.04,.008]
        o=tube(P,R,w,n=10,flat=.42,angle=80); o=tube([(x,y-.030,z) for x,y,z in P[1:-1]],[r*.62 for r in R[1:-1]],p,n=8,flat=.34,angle=80)
    tube([(-.27,0,-.01),(-.2,0,.02),(-.08,0,.03),(.08,0,.03),(.2,0,.02),(.27,0,-.01)],.028,mat('Paint band','#ff5a8a'),n=6,flat=.6)
def fin():
    g=mat('Paint shark','#5a6e84'); w=mat('Paint belly','#8fa2b4')
    O=[(-.27,0),(-.21,.10),(-.13,.24),(-.02,.38),(.10,.47),(.20,.50),(.215,.485),(.17,.40),(.155,.28),(.175,.14),(.235,.02),(.25,0)]
    n=len(O); V=[];F=[]
    for x,z in O: V.append((0,x,z))
    C=[(-.10,.0),(.0,.12),(.06,.26),(.12,.38)]
    for q in(-1,1):
        for x,z in C: V.append((q*.05*(1-z/.55),x,z))
    def side(b,s):
        c=[b+i for i in range(4)]; f=[(0,1,c[0]),(1,c[1],c[0]),(1,2,c[1]),(2,c[2],c[1]),(2,3,c[2]),(3,c[3],c[2]),(3,4,c[3]),(4,5,6,c[3]),(6,7,c[3]),(7,8,c[2],c[3]),(8,9,c[1],c[2]),(9,10,c[0],c[1]),(10,11,c[0])]
        return f if s else [t[::-1] for t in f]
    obj('f',V,side(n,0)+side(n+4,1),g,angle=80); lathe([(0,.0),(.18,.0),(.10,.03),(.0,.05)],g,n=16,sy=1.7)
def donut():
    d=mat('Dough','#d8944a'); p=mat('Paint icing','#ff6fb0'); cs=['#ffffff','#ffe040','#40c8ff','#70e060','#ff3030']
    n,k=22,10; V=[];F=[];I=[]
    for i in range(n):
        a=2*math.pi*i/n
        for j in range(k):
            b=2*math.pi*j/k; r=.105; R=.19+r*math.cos(b); V.append((R*math.sin(a),R*math.cos(a),.10+r*.9*math.sin(b)))
    for i in range(n):
        for j in range(k): F.append((i*k+j,((i+1)%n)*k+j,((i+1)%n)*k+(j+1)%k,i*k+(j+1)%k)); I.append(0)
    o=obj('d',V,F,d)
    V=[];F=[];m=7
    for i in range(n):
        a=2*math.pi*i/n; w=.32+.18*math.sin(a*5)+.1*math.sin(a*3+1)
        for j in range(m):
            b=-w*.6+(math.pi+w*1.2)*j/(m-1); r=.117; R=.19+r*math.cos(b); V.append((R*math.sin(a),R*math.cos(a),.10+r*.9*math.sin(b)))
    for i in range(n):
        for j in range(m-1): F.append((i*m+j,((i+1)%n)*m+j,((i+1)%n)*m+j+1,i*m+j+1))
    obj('i',V,F,p,angle=80)
    import random; random.seed(4)
    for i in range(24):
        a=random.random()*6.283; b=math.pi/2+random.uniform(-.8,.8); r=.121; R=.19+r*math.cos(b); o=tube([(-.018,0,0),(.018,0,0)],.0068,mat('Paint '+cs[i%5],cs[i%5]),n=4)
        o.data.transform(Matrix.Translation((R*math.sin(a),R*math.cos(a),.10+r*.9*math.sin(b)))@Matrix.Rotation(-a,4,'Z')@Matrix.Rotation(b-math.pi/2,4,'X')@Matrix.Rotation(random.random()*3.14,4,'Z'))
def trophy():
    g=mat('Chrome gold','#ffbe30'); k=mat('Paint base','#2a1a14')
    lathe([(0,0),(.13,0),(.13,.085),(.115,.10),(0,.10)],k,n=16); lathe([(.09,.10),(.085,.125),(.035,.15),(.028,.21),(.05,.235),(.115,.29),(.155,.38),(.165,.48),(.175,.49),(.16,.495),(.145,.40),(.0,.30)],g,n=20)
    for q in(-1,1): tube([(q*(.155+.10*math.sin(t*math.pi)),0,.46-.17*t) for t in[i/8 for i in range(9)]],.014,g,n=6)
    o=slab(star(.05,.021),.02,g); place(o,(0,-.165,.42),(12,0,0)); o=slab([(-.07,-.022),(.07,-.022),(.07,.022),(-.07,.022)],.01,g); place(o,(0,-.13,.045))
def cactus():
    t=mat('Clay','#b8552c'); s=mat('Soil','#3c2618'); c=mat('Cactus','#2f9a44'); p=mat('Paint flower','#ff4fa0'); y=mat('Paint yellow','#ffe050')
    lathe([(0,0),(.115,0),(.15,.13),(.17,.13),(.172,.175),(.15,.175),(.145,.15)],t,n=16); lathe([(.147,.155),(0,.165)],s,n=16)
    def rib(v): a=math.atan2(v.x,v.y); k=1+.10*math.cos(a*8); return Vector((v.x*k,v.y*k,v.z))
    lathe([(.07,.15),(.088,.26),(.09,.42),(.08,.50),(.05,.55),(0,.565)],c,n=16,fn=rib,angle=80)
    for q,z,h in((-1,.30,.17),(1,.24,.22)): tube([(q*.06,0,z),(q*.14,0,z+.005),(q*.175,0,z+.035),(q*.18,0,z+.09),(q*.18,0,z+h)],[.04,.044,.046,.046,.036],c,n=8,angle=80); ball((q*.18,0,z+h),.036,c,n=8,rows=5)
    for i in range(6): a=i*1.047; o=ball((0,0,0),.03,p,n=6,rows=4,sx=.6,sz=.35); place(o,(.035*math.sin(a),.035*math.cos(a),.572),(25*math.cos(a),25*math.sin(a),0))
    ball((0,0,.58),.018,y,n=6,rows=4)
def disco():
    k=mat('Chrome','#eef2ff'); d=mat('Chrome dark','#8a90b8'); n,rows=18,10; R=.19
    P=[(math.sin(math.pi*j/rows)*R if 0<j<rows else 0,-math.cos(math.pi*j/rows)*R) for j in range(rows+1)]
    V=[];F=[];I=[]
    for j in range(rows):
        for i in range(n):
            q=[]
            for (jj,ii) in((j,i),(j,i+1),(j+1,i+1),(j+1,i)):
                r,z=P[jj]; a=2*math.pi*ii/n; q.append(Vector((r*math.sin(a),r*math.cos(a),z)))
            c=sum(q,Vector())/4; b=len(V); V+=[c+(v-c)*.93 for v in q]; F.append((b,b+1,b+2,b+3)); I.append((i*7+j*3)%5==0)
    me=bpy.data.meshes.new('Spin ball'); me.from_pydata([tuple(v) for v in V],[],F); me.materials.append(k); me.materials.append(d)
    for p,i in zip(me.polygons,I): p.material_index=int(i); p.use_smooth=False
    o=bpy.data.objects.new('Spin ball',me); bpy.context.scene.collection.objects.link(o); me.validate(); o.location=(0,0,.27)
    if sum((p.normal.dot(p.center) for p in me.polygons))<0: me.flip_normals()
    b=ball((0,0,0),R*.965,mat('Paint black','#20222c'),n=18,rows=10,name='Spin core'); b.location=(0,0,.27); lathe([(0,0),(.12,0),(.10,.03),(.03,.045),(.02,.09),(0,.09)],mat('Chrome','#c8ccd8'),n=14)
def hardhat():
    y=mat('Paint yellow','#ffc010'); lathe([(0,.0),(.27,.0),(.285,.03),(.275,.13),(.225,.225),(.13,.285),(0,.30)],y,n=22,sy=1.12)
    lathe([(.0,.0),(.28,.0),(.33,.004),(.335,.016),(.32,.022),(.28,.03)],y,n=22,sy=1.2,fn=lambda v:Vector((v.x,v.y-(.06 if v.y<-.1 else 0)*min(1,(-v.y-.1)/.2),v.z-(.02 if v.y<-.25 else 0))))
    for q in(-.075,0,.075): tube([(q,-.30*math.cos(t),.02+.285*math.sin(t)) for t in[.35+2.44*i/9 for i in range(10)]],[.02 if q==0 else .013]*10,y,n=6)
    o=slab([(-.05,-.03),(.05,-.03),(.05,.03),(-.05,.03)],.012,mat('Paint white','#ffffff')); place(o,(0,-.312,.12),(-14,0,0))
def mohawk():
    cs=['#ff2060','#ff7a18','#ffd820','#38d850','#20b8ff','#7a3cff']
    for i in range(9):
        t=i/8; y=-.30+.60*t; h=.17+.17*math.sin(math.pi*(.12+.8*t)); m=mat('Paint '+cs[int(t*5.99)],cs[int(t*5.99)]); lean=(t-.35)*.16
        lathe([(0,0),(.052,0),(.045,.06),(.024,h*.7),(0,h)],m,n=8,sx=.62,fn=lambda v:Vector((v.x,v.y+y+lean*(v.z/h)**1.5*1.4,v.z-.01)))
    tube([(0,-.33,0),(0,.33,0)],.028,mat('Paint black','#1c1c20'),n=6,flat=.5)
def sombrero():
    s=mat('Straw','#e0b050'); r=mat('Paint red','#d02828'); g=mat('Paint green','#1f9a50'); w=mat('Cloth white','#f6efe0'); 
    lathe([(0,0),(.17,0),(.30,.015),(.40,.055),(.45,.12),(.46,.13),(.445,.135),(.39,.08),(.29,.04),(.185,.03),(.172,.045),(.16,.10),(.14,.18),(.10,.27),(.05,.33),(0,.345)],[s,r,g,w],n=26,idx=lambda j,i:1 if j in(4,5,6) else [2,3][i%2] if j==10 else 3 if j==8 and i%2 else 0,angle=60)
    for i in range(13): a=2*math.pi*i/13; ball((.462*math.sin(a),.462*math.cos(a),.118),.018,w,n=5,rows=4)
TOPS={'Top Hat':top_hat,'Crown':crown,'Traffic Cone':cone,'Propeller Cap':propeller,'Party Hat':party,'Cowboy Hat':cowboy,'Viking Helmet':viking,'Wizard Hat':wizard,'Chef Hat':chef,'Rubber Duck':duck,'Siren':siren,'Halo':halo,'Devil Horns':horns,'Bunny Ears':bunny,'Shark Fin':fin,'Donut':donut,'Trophy':trophy,'Cactus':cactus,'Disco Ball':disco,'Hard Hat':hardhat,'Mohawk':mohawk,'Sombrero':sombrero}
def icon(path):
    s=bpy.context.scene; dg=bpy.context.evaluated_depsgraph_get(); lo=Vector((9,9,9)); hi=-lo
    for o in s.collection.objects:
        if o.type=='MESH':
            for v in o.data.vertices: p=o.location+v.co; lo=Vector(map(min,lo,p)); hi=Vector(map(max,hi,p))
    c=(lo+hi)/2; w=bpy.data.worlds.new('w'); s.world=w; w.use_nodes=True; nt=w.node_tree; bg=nt.nodes['Background']
    tc=nt.nodes.new('ShaderNodeTexCoord'); sx=nt.nodes.new('ShaderNodeSeparateXYZ'); r=nt.nodes.new('ShaderNodeValToRGB'); mp=nt.nodes.new('ShaderNodeMapRange'); mp.inputs[1].default_value=-1
    nt.links.new(tc.outputs['Generated'],sx.inputs[0]); nt.links.new(sx.outputs[2],mp.inputs[0]); nt.links.new(mp.outputs[0],r.inputs[0]); nt.links.new(r.outputs[0],bg.inputs[0])
    e=r.color_ramp.elements; e[0].position=.36; e[0].color=(.02,.02,.03,1); e[1].position=1; e[1].color=(1.0,.97,.9,1)
    for p,cl in((.47,(.10,.12,.18,1)),(.52,(.55,.62,.8,1)),(.66,(.30,.36,.5,1)),(.8,(.85,.88,.95,1))): x=e.new(p); x.color=cl
    dv=Vector({'Shark Fin':(1,-.35,.25),'Mohawk':(1,-.6,.35)}.get(NOW,(.42,-1,.42))).normalized(); cam=bpy.data.objects.new('c',bpy.data.cameras.new('c')); s.collection.objects.link(cam); s.camera=cam; cam.data.type='ORTHO'
    q=dv.to_track_quat('Z','Y'); X=q@Vector((1,0,0)); Y=q@Vector((0,1,0)); us=[];vs=[]
    for o in s.collection.objects:
        if o.type=='MESH':
            for v in o.data.vertices: p=o.location+v.co-c; us.append(p.dot(X)); vs.append(p.dot(Y))
    W=max(us)-min(us); H=max(vs)-min(vs); cam.data.ortho_scale=max(W,H*1.5)*1.16; mid=c+X*(max(us)+min(us))/2+Y*(max(vs)+min(vs))/2; cam.location=mid+dv*4; cam.rotation_euler=q.to_euler()
    for loc,en,cl,sz in(((1.2,-1.6,1.8),70,(1,.95,.85),.9),((-1.8,-.6,.6),42,(.4,.55,1),.8),((-.4,-2.2,.5),16,(1,.98,.95),1.2),((.6,1.8,1.2),50,(1,.9,.8),.8)):
        l=bpy.data.objects.new('l',bpy.data.lights.new('l','AREA')); l.data.energy=en*.8; l.data.color=cl; l.data.size=sz; l.location=c+Vector(loc); l.rotation_euler=Vector(loc).to_track_quat('Z','Y').to_euler(); s.collection.objects.link(l)
    s.render.engine='CYCLES'; s.cycles.samples=int(os.environ.get('N','96')); s.cycles.use_denoising=False; s.cycles.max_bounces=4
    s.render.resolution_x,s.render.resolution_y=384,256; s.render.film_transparent=True; s.view_settings.view_transform='Standard'; s.render.filepath=path; bpy.ops.render.render(write_still=True)
for n in ONLY or TOPS:
    NOW=n; bpy.ops.wm.read_factory_settings(use_empty=True); MATS.clear(); TOPS[n]()
    for o in list(bpy.context.scene.collection.objects):
        if o.modifiers:
            dg=bpy.context.evaluated_depsgraph_get(); me=bpy.data.meshes.new_from_object(o.evaluated_get(dg)); o.modifiers.clear(); o.data=me
    tri=sum(len(p.vertices)-2 for o in bpy.context.scene.collection.objects for p in o.data.polygons)
    if 'g' in WHAT:
        for k,m in MATS.items():
            if k.startswith('Chrome'):
                m.name='Paint '+m.name; q=m.node_tree.nodes['Principled BSDF'].inputs; q['Metallic'].default_value=0; c=q['Base Color'].default_value; q['Base Color'].default_value=(c[0]*.42,c[1]*.42,c[2]*.42,1)
        # what stands still is one object, what turns another
        for spin in(0,1):
            L=[o for o in bpy.context.scene.collection.objects if o.name.startswith('Spin')==bool(spin)]
            if len(L)>1:
                bpy.ops.object.select_all(action='DESELECT')
                for o in L: o.select_set(True)
                bpy.context.view_layer.objects.active=L[0]; bpy.ops.object.join()
            if L: L[0].name='Spin' if spin else n
        mats=len({m.name for o in bpy.context.scene.collection.objects for m in o.data.materials}); print('TOP',n,tri,'triangles',mats,'materials')
        bpy.ops.export_scene.gltf(filepath=f'{OUT}/{n}.glb',export_format='GLB',export_yup=True,export_apply=True,export_animations=False,export_materials='EXPORT',export_extras=True)
    if 'p' in WHAT: icon(f'{OUT}/{n}.png')
