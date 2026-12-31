# original scenery, pickups and pads for levels (assets/scenery): models in metres (a car is 2 m wide), their fronts at
# -Y, standing on z=0. python3 tools/blender/scenery.py OUT_DIR g [names...] (needs bpy)
import bpy,sys,os,math,random
from mathutils import Vector,Matrix
src=open(os.path.join(os.path.dirname(os.path.abspath(__file__)),'toppers.py')).read(); exec(src[:src.index('\ndef top_hat')])
def picture(name,f,w=64,h=64):
    i=bpy.data.images.new(name,w,h); px=[]
    for y in range(h):
        for x in range(w): px+=[*f((x+.5)/w,(y+.5)/h),1]
    i.pixels=px; i.pack(); return i
def rgb(h): return tuple(int(h[i:i+2],16)/255 for i in(1,3,5))
PIC={}
def pmat(name,im):
    if name in PIC: return PIC[name]
    m=bpy.data.materials.new(name); m.use_nodes=True; p=m.node_tree.nodes['Principled BSDF']; p.inputs['Metallic'].default_value=0; p.inputs['Roughness'].default_value=.7
    t=m.node_tree.nodes.new('ShaderNodeTexImage'); t.image=im; m.node_tree.links.new(t.outputs[0],p.inputs['Base Color']); PIC[name]=m; return m
def uv(o,k=1.0,only=None,axes=None,off=(0,0)):
    """pictures laid on by which way a face looks, k repeats to a metre"""
    me=o.data; l=me.uv_layers.active or me.uv_layers.new()
    for p in me.polygons:
        n=p.normal; a=max(range(3),key=lambda i:abs(n[i]))
        for li in p.loop_indices:
            c=me.vertices[me.loops[li].vertex_index].co; q=(axes or [(c.y,c.z),(c.x,c.z),(c.x,c.y)][a]) if not callable(axes) else axes(c,n)
            l.data[li].uv=(q[0]*k+off[0],q[1]*k+off[1])
    return o
def noise(seed):
    r=random.Random(seed); g=[[r.random() for _ in range(17)] for _ in range(17)]
    def f(u,v):
        x,y=u*16,v*16; i,j=int(x),int(y); a,b=x-i,y-j; i%=16; j%=16; i2,j2=(i+1)%16,(j+1)%16
        return (g[j][i]*(1-a)+g[j][i2]*a)*(1-b)+(g[j2][i]*(1-a)+g[j2][i2]*a)*b
    return f
def shade(c,k): return tuple(min(1,max(0,x*k)) for x in c)
N1=noise(1);N2=noise(2)
YEL,INK,ORA,WHI,RED,STE=map(rgb,('#ffc21a','#1b1c22','#ff6a14','#f2f0ea','#d8202a','#8b93a0'))
def chev(u,v):                      # arrows up the way
    t=(v*2+abs(u-.5)*1.4)%1; c=ORA if t<.5 else INK; return shade(c,.9+.2*N1(u,v))
def hazard(u,v): return shade(YEL if (u*2+v*2)%1<.5 else INK,.88+.2*N1(u,v))
def deck(u,v):                      # plates, screwed on
    e=min(u%.5,.5-u%.5,v%.5,.5-v%.5); k=.62 if e<.018 else 1; d=math.hypot((u%.5)-.06,(v%.5)-.06); k=.5 if d<.02 else k; return shade(rgb('#6d7683'),k*(.86+.26*N1(u,v)))
def planks(u,v):
    r=int(v*6); s=(u+(.37*r)%1)%1; e=min(v*6%1,1-v*6%1); k=.55 if e<.07 or s<.012 else 1; return shade(rgb('#a9713c'),k*(.8+.12*((r*7)%3)+.25*N2((u*.3+r*.13)%1,(v*3)%1)-.1))
def bricks(u,v):
    r=int(v*8); s=(u*4+(.5 if r%2 else 0)); e=v*8%1; f=s%1; j=int(s)%4
    if e<.13 or f<.07: return shade(rgb('#b9b2a4'),.85+.2*N1(u,v))
    return shade(rgb('#a8402c'),.78+.1*((r*5+j*3)%4)+.18*N2(u,v))
def checker(u,v): return WHI if (int(u*8)+int(v*4))%2 else INK
def straw(u,v): 
    k=.75+.5*N2((u*4)%1,v*.5)-.12*(1 if min(abs(u-.25),abs(u-.75))<.02 else 0)*3; return shade(rgb('#d9ac4a'),k)
def conc(u,v): return shade(rgb('#b8b6ae'),.86+.2*N1(u,v)+.08*N2((u*3)%1,(v*3)%1)-.06)
def crate(u,v):
    e=min(u,1-u,v,1-v); d=min(abs(u-v),abs(1-u-v)); c=rgb('#8a5a2b') if e<.13 or d<.07 else rgb('#c48b4c'); k=.6 if abs(e-.135)<.012 or (e>.13 and abs(d-.075)<.012) else 1
    if e>.13 and d>.07 and (v*7)%1<.07: k=.72
    return shade(c,k*(.86+.26*N2((u*.4)%1,(v*2)%1)))
def pic(n,f,w=64,h=64): return pmat(n,PIC.get('i'+n) or picture(n,f,w,h))
def box(n,x0,x1,y0,y1,z0,z1,m,k=None,axes=None):
    V=[(x,y,z) for x in(x0,x1) for y in(y0,y1) for z in(z0,z1)]; o=obj(n,V,[(0,1,3,2),(4,6,7,5),(0,4,5,1),(2,3,7,6),(0,2,6,4),(1,5,7,3)],m,smooth=False)
    if k: uv(o,k,axes=axes)
    return o
def strip(n,prof,w,m,k,idx=None,base=0.0,smooth=False,side=None,x0=None,x1=None):
    """a road along y: its profile [(y,z)], w wide, closed down to base"""
    x0=-w/2 if x0 is None else x0; x1=w/2 if x1 is None else x1; N=len(prof); V=[];F=[];I=[]
    for y,z in prof: V+=[(x0,y,z),(x1,y,z),(x0,y,base),(x1,y,base)]
    for i in range(N-1):
        a,b=i*4,i*4+4; F.append((a,a+1,b+1,b)); I.append(0); F.append((a+2,b+2,b+3,a+3)); I.append(1)
        for q in((a,b,b+2,a+2),(a+1,a+3,b+3,b+1)): F.append(q); I.append(1)
    F+=[(0,2,3,1),(N*4-4,N*4-3,N*4-1,N*4-2)]; I+=[1,1]
    F2=[];I2=[]
    for f,i in zip(F,I):                              # (no faces without an area)
        P=[]; [P.append(q) for q in f if not any((Vector(V[q])-Vector(V[p])).length<1e-4 for p in P)]
        if len(P)>2: F2.append(tuple(P)); I2.append(i)
    d=[0]
    for i in range(1,N): d.append(d[-1]+math.hypot(prof[i][0]-prof[i-1][0],prof[i][1]-prof[i-1][1]))
    o=obj(n,V,F2,m,I2,smooth=smooth,angle=30); me=o.data; l=me.uv_layers.new(); ys=[y for y,_ in prof]
    def along(y):
        for i in range(1,N):
            if y<=ys[i]+1e-6: return d[i-1]+(d[i]-d[i-1])*(y-ys[i-1])/max(1e-6,ys[i]-ys[i-1])
        return d[-1]
    for p in me.polygons:
        n_=p.normal; a=max(range(3),key=lambda i:abs(n_[i]))
        for li in p.loop_indices:
            c=me.vertices[me.loops[li].vertex_index].co
            l.data[li].uv=((c.x-x0)/(x1-x0)*round((x1-x0)*k),along(c.y)*k) if p.material_index==0 else ((c.y*k,c.z*k) if a==0 else (c.x*k,c.z*k) if a==1 else (c.x*k,c.y*k))
    return o

def ramp():
    L=11;H=2.4; m=[pic('arrows',chev),pic('plates',deck)]
    strip('ramp',[(-L/2,0.0),(-L/2+2,.22),(L/2,H)],7,m,.29)
    s=mat('Paint steel','#3c4450')
    for x in(-3.6,3.6): tube([(x,-L/2+.2,.12),(x,-L/2+2,.34),(x,L/2,H+.12)],.13,s,n=6)
def big_ramp():
    L=20;H=7; m=[pic('arrows',chev),pic('plates',deck)]; P=[(-L/2+L*t/12,H*(t/12)**1.9) for t in range(13)]
    strip('ramp',P,10,m,.25,smooth=True); s=mat('Paint steel','#3c4450')
    for x in(-5.12,5.12): tube([(x,y,z+.14) for y,z in P],.15,s,n=6)
def table():
    m=[pic('arrows',chev),pic('plates',deck)]; strip('table',[(-15,0),(-13,.25),(-6,2.6),(6,2.6),(13,.25),(15,0)],9,m,.25)
def bumps():
    m=[pic('hazard',hazard),pic('hazard',hazard)]
    for y in(-4,0,4): strip('bump',[(y-1+2*t/8,.34*math.sin(math.pi*t/8)) for t in range(9)],8,m,.5,smooth=True)
def bank():
    # a quarter of a banked curve to the left, 8 m wide, 26 m round its inside
    n=16;R=20;W=9;H=3.4; m=[pic('plates',deck),mat('Paint steel','#3c4450'),pic('hazard',hazard)]; V=[];F=[];I=[]
    lift=lambda t:math.sin(math.pi*min(1,max(0,min(t,1-t)*4))/2)**1.5
    cs=[(0,0),(.3,.08),(.6,.32),(.85,.68),(1,1.0)]
    for i in range(n+1):
        t=i/n;a=t*math.pi/2
        for q,h in cs: r=R+W*q; V.append((r*math.cos(a)-R-W/2,r*math.sin(a)-R*.75,h*H*lift(t)+.02))
        r=R+W; V+=[(r*math.cos(a)-R-W/2,r*math.sin(a)-R*.75,0),((R)*math.cos(a)-R-W/2,R*math.sin(a)-R*.75,0)]
    K=len(cs)+2
    for i in range(n):
        for j in range(K-1): F.append((i*K+j,i*K+j+1,(i+1)*K+j+1,(i+1)*K+j)); I.append(0 if j<len(cs)-1 else 1 if j==len(cs) else 2)
    o=obj('bank',V,F,m,I,angle=35); l=o.data.uv_layers.new()
    for p in o.data.polygons:
        for li in p.loop_indices:
            c=o.data.vertices[o.data.loops[li].vertex_index].co; x,y=c.x+R+W/2,c.y+R*.75; l.data[li].uv=(math.hypot(x,y)*.25,math.atan2(y,x)*R*.25) if p.material_index==0 else (math.atan2(y,x)*R*.3,c.z*.3)
def half_pipe():
    n=14;R=7;L=24; m=[pic('plates',deck),mat('Paint steel','#3c4450')]; V=[];F=[];I=[]
    P=[(-R-1.2,R*.86),(-R*math.cos(0)-0,R*.86)]
    P=[(R*1.28*math.sin(a),R*(1-math.cos(a))) for a in [math.radians(-82+164*i/n) for i in range(n+1)]]
    O=[(x*1.0+(-.35 if x<0 else .35 if x>0 else 0),z) for x,z in P]
    out=[(P[0][0]-.5,P[0][1]),(P[0][0]-.5,0),(P[-1][0]+.5,0),(P[-1][0]+.5,P[-1][1])]; prof=P+out[::-1]; K=len(prof)
    for y in(-L/2,L/2): V+=[(x,y,z) for x,z in prof]
    for j in range(K): F.append((j,(j+1)%K,K+(j+1)%K,K+j)); I.append(0 if j<n else 1)
    for e in(0,K):                                    # its ends: from the curve down to the ground
        base=len(V); V+=[(x,V[e][1],0) for x,_ in P]
        for j in range(n): F.append((e+j,e+j+1,base+j+1,base+j)); I.append(1)
        F.append((e+0,base,e+K-2,e+K-1) if False else (e,base,e+K-1)); I.append(1); F.append((base,e+K-2,e+K-1)); I.append(1)
        F.append((e+n,e+n+1,base+n)); I.append(1); F.append((base+n,e+n+1,e+n+2)); I.append(1)
    F=[f for f in F]; o=obj('pipe',V,F,m,I,angle=35); l=o.data.uv_layers.new()
    for p in o.data.polygons:
        for li in p.loop_indices: c=o.data.vertices[o.data.loops[li].vertex_index].co; l.data[li].uv=(math.atan2(c.x/1.28,R-c.z)*R*.25,c.y*.25)
    r=mat('Paint rail','#ffc21a')
    for s in(-1,1): tube([(s*P[-1][0]+s*.2,-L/2,P[-1][1]+.1),(s*P[-1][0]+s*.2,L/2,P[-1][1]+.1)],.18,r,n=6)
def bridge():
    m=[pic('plates',deck),pic('concrete',conc)]; H=5.6; r=mat('Paint rail','#d8202a'); s=mat('Paint steel','#3c4450')
    up=[(-31+17*t/6,H*(1-math.cos(math.pi*t/6))/2) for t in range(7)]
    strip('way up',up+[(-13,H)],8,m,.25,smooth=True); strip('way down',[(-y,z) for y,z in (up+[(-13,H)])[::-1]],8,m,.25,smooth=True)
    o=strip('deck',[(-13,H),(13,H)],8,m,.25,base=H-.7)
    A=up+[(-7,H),(0,H),(7,H)]+[(-y,z) for y,z in up[::-1]]
    for x in(-4.0,4.0):
        tube([(x,y,z+.95) for y,z in A],.11,r,n=6)
        for y,z in A[1:-1:2]: tube([(x,y,z-.1),(x,y,z+.95)],.08,s,n=5)
def tunnel():
    n=12;R=7;L=22;H=.92; m=[pic('concrete',conc),mat('Paint steel','#3c4450')]; V=[];F=[];I=[]; g=mat('Glow lamp','#ffd890'); r=mat('Paint rail','#ff6a14')
    for y in(-L/2,L/2):
        for q in(R,R+.7): V+=[(q*math.cos(math.pi*i/n),y,q*math.sin(math.pi*i/n)*H) for i in range(n+1)]
    K=n+1
    for i in range(n):
        F+=[(i,i+1,2*K+i+1,2*K+i),(K+i,3*K+i,3*K+i+1,K+i+1),(i,K+i,K+i+1,i+1),(2*K+i,2*K+i+1,3*K+i+1,3*K+i)]; I+=[0]*4
    F+=[(0,2*K,3*K,K),(n,K+n,3*K+n,2*K+n)]; I+=[0,0]
    o=obj('tunnel',V,F,m,I,angle=35); uv(o,.2,axes=lambda c,n:(math.atan2(c.z,c.x)*R,c.y) if abs(n.y)<.5 else (c.x,c.z))
    for y in(-L/2,L/2): tube([((R+.35)*math.cos(math.pi*i/n),y,(R+.35)*math.sin(math.pi*i/n)*H) for i in range(n+1)],.45,r,n=6)
    for i in range(4): box('lamp',-.5,.5,-L/2+3+i*5.3,-L/2+4.4+i*5.3,R*H-.16,R*H-.02,g)
def barrier():
    P=[(-.32,0),(-.32,.09),(-.17,.32),(-.1,.92),(.1,.92),(.17,.32),(.32,.09),(.32,0)]; a,b=pic('concrete',conc),pic('hazard',hazard); V=[(x,y,z) for x in(-2,2) for y,z in P]; k=len(P)
    F=[(i,i+1,k+i+1,k+i) for i in range(k-1)]+[tuple(range(k)),tuple(range(2*k-1,k-1,-1)),(0,k,2*k-1,k-1)]; o=obj('barrier',V,F,[a,b],[1 if i in(2,3,4) else 0 for i in range(len(F))],smooth=False); uv(o,.5)
def tires():
    b=mat('Rubber','#1d1e22'); w=mat('Rubber white','#d9d7d0'); r=mat('Rubber red','#b8202a')
    for i in range(4): o=lathe([(.24,.03),(.5,.0),(.62,.06),(.66,.17),(.62,.28),(.5,.34),(.24,.31),(.2,.17),(.24,.03)],[b,w,r][i%3 if i%2 else 0],n=14,angle=50); place(o,(.05*math.sin(i*2.1),.05*math.cos(i*2.7),i*.34))
def tire_wall():
    b=mat('Rubber','#1d1e22'); w=mat('Rubber white','#d9d7d0'); r=mat('Rubber red','#b8202a')
    for c in range(6):
        for i in range(3): o=lathe([(.24,.0),(.62,.05),(.66,.17),(.62,.29),(.24,.34)],[r,w][c%2] if i!=1 else b,n=12,angle=50); place(o,((c-2.5)*1.3,0,i*.34))
def gate():
    s=mat('Paint post','#d8202a'); c=pic('checkered',checker,64,32); y=mat('Glow lamp','#fff0c0'); d=mat('Paint steel','#3c4450')
    for x in(-8,8): box('post',x-.45,x+.45,-.45,.45,0,7.6,s); box('foot',x-.8,x+.8,-.8,.8,0,.6,d)
    o=box('banner',-8,8,-.3,.3,5.7,7.6,c); uv(o,1,axes=lambda c_,n:(c_.x/8,(c_.z-5.7)/1.9) if abs(n.y)>.5 else (0,0))
    for i in range(7): ball((-6+i*2,-.42,5.45),.2,y,n=8,rows=4)
def sign():
    a=pic('turn sign',lambda u,v:(ORA if ((u*2+abs(v-.5)*1.1)%1)<.5 else INK) if .04<v<.96 and .02<u<.98 else WHI,96,32); d=mat('Paint steel','#6b7380')
    for x in(-1.5,1.5): box('leg',x-.08,x+.08,.06,.2,0,2.0,d)
    o=box('board',-2.2,2.2,-.06,.06,.9,2.35,a); uv(o,1,axes=lambda c,n:((c.x+2.2)/4.4,(c.z-.9)/1.45))
def crate_():
    c=pic('crate',crate); h=.8; o=box('crate',-h,h,-h,h,0,2*h,c); uv(o,1,axes=lambda c,n:[(c.y/1.6+.5,c.z/1.6),(c.x/1.6+.5,c.z/1.6),(c.x/1.6+.5,c.y/1.6+.5)][max(range(3),key=lambda i:abs(n[i]))])
def barrel():
    r=mat('Paint barrel','#1f6fd8'); w=mat('Paint white','#f2f0ea'); lathe([(0,.0),(.42,.0),(.44,.03),(.42,.06),(.42,.38),(.45,.41),(.42,.44),(.42,.74),(.45,.77),(.42,.8),(.42,1.12),(.44,1.15),(.42,1.18),(.39,1.14),(0,1.14)],[r,w],n=16,idx=lambda j,i:1 if j==6 else 0,angle=35)
def cone_():
    o=mat('Paint orange','#ff5a10'); w=mat('Paint white','#f4f4f0'); lathe([(0,.06),(.24,.06),(.19,.3),(.145,.52),(.105,.7),(.055,.95),(0,.95)],[o,w],n=12,idx=lambda j,i:1 if j in(2,) else 0); box('foot',-.36,.36,-.36,.36,0,.07,o)
def hay():
    s=pic('straw',straw); o=box('bale',-1.1,1.1,-.6,.6,0,1.0,s); uv(o,.5)
def pin():
    w=mat('Paint pin','#f6f2e8'); r=mat('Paint red','#d8202a'); lathe([(0,0),(.42,0),(.5,.1),(.72,.75),(.78,1.25),(.66,1.85),(.42,2.35),(.31,2.7),(.31,2.95),(.36,3.2),(.41,3.45),(.37,3.72),(.22,3.9),(0,3.95)],[w,r],n=16,idx=lambda j,i:1 if j in(7,) else 0,angle=60)
def ball_():
    cs=[mat('Paint '+c,c) for c in('#f4f2ec','#e02838','#f4f2ec','#1f6fd8','#f4f2ec','#ffc21a')]; ball((0,0,1.6),1.6,cs,n=18,rows=10,idx=lambda j,i:(i//3)%6)
def domino():
    b=mat('Paint ink','#17181d'); w=mat('Paint white','#f4f2ec'); o=box('tile',-1.4,1.4,-.32,.32,0,5.2,b); box('bar',-1.1,1.1,-.35,-.3,2.55,2.65,w); box('bar',-1.1,1.1,.3,.35,2.55,2.65,w)
    for x,z in((-.7,.7),(.7,.7),(-.7,1.9),(.7,1.9),(0,1.3),(-.6,3.2),(.6,4.5),(0,3.85)):
        for y in(-.33,.33): o=lathe([(.24,0),(.2,.03),(0,.03)],w,n=10); place(o,(x,y,z),(90 if y<0 else -90,0,0))
def wall():
    b=pic('bricks',bricks); o=box('wall',-3,3,-.3,.3,0,3,b); uv(o,.33)
def lamp():
    d=mat('Paint post','#2b4a3e'); g=mat('Glow lamp','#ffe2a0'); lathe([(.32,0),(.3,.3),(.13,.5),(.1,1),(.08,5.2),(0,5.2)],d,n=8); tube([(0,0,5.1),(0,-.35,5.7),(0,-1.0,5.95),(0,-1.7,5.9)],[.08,.075,.07,.06],d,n=6); o=lathe([(0,.3),(.16,.28),(.38,.0),(.3,-.02),(0,-.1)],[d,g],n=10,idx=lambda j,i:1 if j>2 else 0); place(o,(0,-1.75,5.72))
def palm():
    t=mat('Trunk','#8a6238'); g=mat('Leaf','#2f8f3a'); g2=mat('Leaf light','#57b045'); P=[(.9*(i/7)**2,0,6*i/7) for i in range(8)]; tube(P,[.34,.28,.25,.23,.21,.2,.19,.2],t,n=8)
    for k in range(9):
        a=2*math.pi*k/9+.2; V=[];F=[]; up=1.0 if k%2 else .5
        for i in range(6):
            q=i/5; r=3.1*q; z=6+up*math.sin(q*2.2)*1.1-1.9*q*q; w=.42*math.sin(math.pi*min(1,.12+q*.88))
            for s,dz in((-1,-.16),(0,.1),(1,-.16)): V.append((.9+r*math.cos(a)-s*w*math.sin(a),r*math.sin(a)+s*w*math.cos(a),z+dz))
        for i in range(5): F+=[(i*3,i*3+1,i*3+4,i*3+3),(i*3+1,i*3+2,i*3+5,i*3+4)]
        n=len(V); V+=[(x,y,z-.03) for x,y,z in V]; F+=[tuple(n+q for q in f[::-1]) for f in F]
        obj('leaf',V,F,g if k%2 else g2,smooth=False)
    for k in range(3): ball((.9+.25*math.cos(k*2.1),.25*math.sin(k*2.1),5.8),.17,mat('Paint nut','#6a4322'),n=7,rows=4)
def block():
    c=pic('concrete',conc); h=pic('hazard',hazard); o=box('block',-4,4,-4,4,0,2.8,c,.25); o=box('edge',-4.03,4.03,-4.03,4.03,2.8,3.0,h,.5)
def wedge():
    # a low way up onto a block: 3 m high, as wide as it
    m=[pic('plates',deck),pic('concrete',conc)]; strip('way up',[(-6,0),(-4.5,.2),(4.5,2.8),(6,3.0)],8,m,.25)
def pillar():
    c=pic('concrete',conc); h=pic('hazard',hazard); o=lathe([(1.3,0),(1.3,.5),(1.0,.7),(1.0,7.2),(1.3,7.4),(1.3,7.9),(0,7.9)],[c,h],n=14,idx=lambda j,i:1 if j==0 else 0,angle=35); uv(o,.4,axes=lambda c,n:(math.atan2(c.y,c.x)*1.27,c.z) if abs(n.z)<.7 else (c.x,c.y))
def loop():
    # once round, and to the side: in on the right, out on the left; a trough, so that a car keeps to it
    n=48;R=7.5;S=7.6; m=[pic('arrows',chev),mat('Paint steel','#3c4450'),pic('hazard',hazard)]; V=[];F=[];I=[]
    X=[(-3.45,1.35),(-3.05,.55),(-2.2,.1),(-1.2,0),(1.2,0),(2.2,.1),(3.05,.55),(3.45,1.35)]; K=len(X)*2
    for i in range(n+1):
        t=i/n; a=2*math.pi*t; e=min(1,max(0,(t-.06)/.88)); e=e*e*(3-2*e); cx=S*(.5-e); y,z=R*math.sin(a),R*(1-math.cos(a)); ny,nz=-math.sin(a),math.cos(a)      # n: up, to the middle
        g=min(1,min(t,1-t)/.05)                      # (its sides grow out of the road)
        for x,h in X: V.append((cx+x,y+ny*h*g,z+nz*h*g+.02))
        for x,h in X[::-1]: V.append((cx+x*1.03,y+ny*(h*g-.28),max(0,z+nz*(h*g-.28)+.02) if min(t,1-t)<.03 else z+nz*(h*g-.28)+.02))
    q=len(X)
    for i in range(n):
        for j in range(K): F.append((i*K+j,i*K+(j+1)%K,(i+1)*K+(j+1)%K,(i+1)*K+j)); I.append(0 if 1<=j<q-2 else 2 if j<q-1 or j in(q-1,K-1) else 1)
    F+=[tuple(range(K)),tuple(n*K+k for k in range(K-1,-1,-1))]; I+=[1,1]; o=obj('loop',V,F,m,I,angle=40); l=o.data.uv_layers.new()
    for p in o.data.polygons:
        for li in p.loop_indices: v=o.data.loops[li].vertex_index; c=o.data.vertices[v].co; a=(math.atan2(c.y,R-c.z)/(2*math.pi))%1; l.data[li].uv=(0,0)
    # (the picture by where a corner is along and across: from the table above, before edges were split)
    import mathutils; T=mathutils.kdtree.KDTree(len(V)); [T.insert(v,i) for i,v in enumerate(V)]; T.balance()
    for p in o.data.polygons:
        g=[T.find(o.data.vertices[o.data.loops[li].vertex_index].co)[1] for li in p.loop_indices]; r=[v//K for v in g]
        for li,v in zip(p.loop_indices,g):
            j=v%K; x=X[j][0] if j<q else X[K-1-j][0]; l.data[li].uv=((x+3.05)/6.1*2,v//K*2*math.pi*R/n*.29) if p.material_index==0 else (v//K*.6,(j%2))

def bottle():
    b=mat('Paint blue','#1668e8'); w=mat('Paint white','#f2f4f8'); c=mat('Chrome cap','#d8dce4'); g=mat('Glow ring','#59d8ff')
    for q in(-1,1):
        o=lathe([(0,.0),(.30,.02),(.42,.12),(.44,.3),(.44,1.35),(.40,1.52),(.24,1.68),(.13,1.74),(.13,1.86),(.20,1.88),(.20,2.0),(0,2.02)],[b,w,c],n=14,idx=lambda j,i:1 if j==3 and False else 2 if j>6 else 0); place(o,(q*.5,0,.9),(0,q*14,0))
        o=lathe([(.45,.62),(.455,1.0)],w,n=14); place(o,(q*.5,0,.9),(0,q*14,0))
    tube(ring(1.35,.0,28),.07,g,n=6,cap=False); [place(o,(0,0,1.9),(90,0,0)) for o in [bpy.context.scene.objects[-1]]]
def wrench():
    r=mat('Paint red','#e0242e'); w=mat('Paint white','#f4f4f2'); g=mat('Glow ring','#7dff8a'); c=mat('Chrome','#d8dce4')
    o=box('case',-.95,.95,-.38,.38,1.1,2.35,r); m=o.modifiers.new('b','BEVEL'); m.width=.1; m.segments=2
    for y in(-.40,.40): box('up',-.17,.17,min(y,y*.94),max(y,y*.94),1.35,2.1,w); box('across',-.38,.38,min(y,y*.94),max(y,y*.94),1.56,1.89,w)
    tube([(-.4,0,2.3),(-.4,0,2.6),(.4,0,2.6),(.4,0,2.3)],.07,c,n=6); tube(ring(1.45,.0,28),.07,g,n=6,cap=False); place(bpy.context.scene.objects[-1],(0,0,1.8),(90,0,0))
def boost():
    d=mat('Paint dark','#20242e'); g=mat('Glow arrow','#ff8a1a'); g2=mat('Glow edge','#ffd23a')
    strip('pad',[(-2.6,.02),(-2.2,.16),(2.2,.16),(2.6,.02)],4.4,[d,d],1)
    for y in(-1.75,-.55,.65):
        V=[(-1.6,y,.18),(0,y+1.1,.18),(1.6,y,.18),(1.6,y-.0+.55,.18),(0,y+1.65-.0,.18),(-1.6,y+.55,.18)]; obj('arrow',V,[(0,1,4,5),(1,2,3,4)],g,smooth=False)
    for x in(-2.05,1.93): box('edge',x,x+.12,-2.1,2.1,.15,.2,g2)
def jump():
    d=mat('Paint dark','#20242e'); y=mat('Paint yellow','#ffc21a'); g=mat('Glow arrow','#5dff7a'); s=mat('Chrome','#c8ced8')
    strip('pad',[(-2.4,.02),(-2.0,.16),(2.0,.16),(2.4,.02)],4.8,[d,d],1); box('plate',-1.8,1.8,-1.5,1.5,.34,.46,y)
    for x in(-1.2,1.2):
        for q in(-.9,.9): tube([(x+.16*math.cos(t*1.2),q+.16*math.sin(t*1.2),.15+.19*t/16) for t in range(17)],.035,s,n=5)
    for r in(0,): V=[(-.95,-.2,.47),(0,.95,.47),(.95,-.2,.47),(.42,-.2,.47),(.42,-1.0,.47),(-.42,-1.0,.47),(-.42,-.2,.47)]; obj('up',V,[(0,1,2),(6,3,4,5)],g,smooth=False)
def gear():
    g=mat('Paint gold','#ffb71c'); q=mat('Glow ring','#ffe28a'); n=10; O=[]
    for i in range(n*4):
        a=2*math.pi*i/(n*4); r=1.25 if i%4 in(0,1) else .98; O.append((r*math.cos(a),1.75+r*math.sin(a)))
    k=len(O); V=[(x,y,z) for y in(-.2,.2) for x,z in O]+[(.45*math.cos(2*math.pi*i/k),y,1.75+.45*math.sin(2*math.pi*i/k)) for y in(-.2,.2) for i in range(k)]; F=[]
    for i in range(k): j=(i+1)%k; F+=[(i,j,k+j,k+i),(i,2*k+i,2*k+j,j),(k+i,k+j,3*k+j,3*k+i),(2*k+i,3*k+i,3*k+j,2*k+j)]
    obj('gear',V,F,g,angle=30); tube(ring(1.5,.0,28),.06,q,n=6,cap=False); place(bpy.context.scene.objects[-1],(0,0,1.75),(90,0,0))
def mystery():
    p=mat('Paint violet','#6a35d8'); y=mat('Glow mark','#ffe04a'); e=mat('Chrome','#d8dce4'); h=.95; z=1.9
    o=box('box',-h,h,-h,h,z-h,z+h,p); m=o.modifiers.new('b','BEVEL'); m.width=.12; m.segments=2
    for a in range(4):
        T=[(-.36,.34),(-.28,.56),(0,.66),(.30,.54),(.34,.26),(.14,.04),(0,-.12),(0,-.26)]; o=tube([(x,-h-.03,z+q) for x,q in T],.10,y,n=6); d=ball((0,-h-.03,z-.52),.12,y,n=8,rows=5)
        for q in(o,d): place(q,(0,0,0),(0,0,90*a))
    for x in(-1,1):
        for q in(-1,1): tube([(x*h,q*h,z-h),(x*h,q*h,z+h)],.08,e,n=5)

ALL={'Ramp':(ramp,'solid'),'Big Ramp':(big_ramp,'solid'),'Table Jump':(table,'solid'),'Bumps':(bumps,'solid'),'Banked Turn':(bank,'solid'),'Half Pipe':(half_pipe,'solid'),'Bridge':(bridge,'solid'),'Tunnel':(tunnel,'solid'),
 'Loop':(loop,'solid'),'Block':(block,'solid'),'Way Up':(wedge,'solid'),'Pillar':(pillar,'solid'),'Barrier':(barrier,'solid'),'Tire Wall':(tire_wall,'solid'),'Finish Gate':(gate,'solid'),'Brick Wall':(wall,'breaks'),
 'Crate':(crate_,'breaks'),'Hay Bale':(hay,'breaks'),'Turn Sign':(sign,'breaks'),'Street Lamp':(lamp,'breaks'),'Palm Tree':(palm,'breaks'),'Tire Stack':(tires,'loose'),'Barrel':(barrel,'loose'),'Traffic Cone':(cone_,'loose'),
 'Bowling Pin':(pin,'loose'),'Beach Ball':(ball_,'loose'),'Domino':(domino,'loose'),
 'Nitro Bottles':(bottle,'pickup','nitro'),'Repair Kit':(wrench,'pickup','repair'),'Gold Gear':(gear,'pickup','gears'),'Mystery Gadget':(mystery,'pickup','gadget'),'Boost Pad':(boost,'pad','boost'),'Jump Pad':(jump,'pad','jump')}
for n in (ONLY or ALL):
    f,is_,*gives=ALL[n]; bpy.ops.wm.read_factory_settings(use_empty=True); MATS.clear(); PIC.clear(); f(); bpy.context.scene['is']=is_
    if gives: bpy.context.scene['gives']=gives[0]
    for o in bpy.context.scene.objects: o.select_set(False)
    bpy.ops.export_scene.gltf(filepath=os.path.join(OUT,n+'.glb'),export_format='GLB',export_yup=True,export_apply=True,export_extras=True,export_animations=False)
    t=sum(len(p.vertices)-2 for o in bpy.context.scene.objects if o.type=='MESH' for p in o.data.polygons); print('MADE',n,t,'triangles',os.path.getsize(os.path.join(OUT,n+'.glb')))
