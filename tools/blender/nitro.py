# original pictures for the nitro looks (assets/nitro): they glow, so black is clear. python3 tools/blender/nitro.py [OUT_DIR]
from PIL import Image,ImageDraw,ImageFilter,ImageChops
import math,random,json,os,sys
OUT=(sys.argv[1] if len(sys.argv)>1 else os.path.join(os.path.dirname(os.path.abspath(__file__)),'../../assets/nitro'))+'/'
S=4
def new(w,h): return Image.new('RGB',(w*S,h*S))
def glow(im,r,k=.7): 
    b=im.filter(ImageFilter.GaussianBlur(r*S)); return ImageChops.add(im,b.point(lambda v:int(v*k)))
def save(im,n): im.resize((im.width//S,im.height//S),Image.LANCZOS).quantize(255,dither=Image.Dither.NONE).convert('RGB').save(OUT+n,optimize=True)
def poly(d,P,c,cx,cy,k,a=0):
    ca,sa=math.cos(a),math.sin(a); d.polygon([((cx+(x*ca-y*sa)*k)*S,(cy+(x*sa+y*ca)*k)*S) for x,y in P],fill=c)
heart=[(16*math.sin(t)**3/17,-(13*math.cos(t)-5*math.cos(2*t)-2*math.cos(3*t)-math.cos(4*t))/17) for t in[i*math.pi/40 for i in range(80)]]
star=[((1 if i%2==0 else .42)*math.sin(math.pi*i/5),-(1 if i%2==0 else .42)*math.cos(math.pi*i/5)) for i in range(10)]
bolt=[(.15,-1),(-.55,.12),(-.08,.12),(-.25,1),(.55,-.22),(.08,-.22),(.42,-1)]
def wrap(f,w,h):
    """drawn so that its top goes on at its bottom"""
    im=new(w,h)
    for o in(-h,0,h):
        t=new(w,h); f(ImageDraw.Draw(t),o); im=ImageChops.lighter(im,t)
    return im
def wglow(im,r,k):
    W,H=im.size; t=Image.new('RGB',(W,H*3)); [t.paste(im,(0,H*i)) for i in range(3)]; return glow(t,r,k).crop((0,H,W,2*H))
FIRE=[(255,0,0),(255,255,0),(255,255,255)]          # outside, ring, middle: what "recolor" takes for them
def shape(P,n,k=.8,col=FIRE,size=96):
    im=new(size,size); d=ImageDraw.Draw(im)
    for c,q in zip(col,(1,.78,.42)): poly(d,P,c,size/2,size/2,size/2*k*q)
    save(glow(im,5,.45),n)
def row(P,n,col=FIRE,w=128,h=128,k=.33,two=True):
    def f(d,o):
        for c,q in zip(col,(1,.76,.4)):
            poly(d,P,c,w*.5,h*.5+o,w*k*q)
            if two:
                for x in(.14,.86): poly(d,P,c,w*x,h*1.0+o,w*k*.42*q)
    save(wglow(wrap(f,w,h),5,.45),n)
os.makedirs(OUT,exist_ok=True)
shape(heart,'Heart.png'); row(heart,'Heart Trail.png')
shape(star,'Star.png'); row(star,'Star Trail.png')
shape(bolt,'Bolt.png',.85)
def bolts(d,o):
    random.seed(7)
    for j,(x0,w) in enumerate(((.5,9),(.26,5),(.76,5))):
        P=[]; n=14
        for i in range(n+1):
            a=0 if i in(0,n) else random.uniform(-.13,.13)*(1 if j==0 else .7); P.append((128*(x0+a)*S,(256*i/n+o)*S))
        for c,k in((FIRE[0],1),(FIRE[1],.5),(FIRE[2],.24)): d.line(P,fill=c,width=int(w*k*2*S),joint='curve')
        if j==0:
            for i in(3,7,11):
                q=[P[i]]
                for r in range(3): q.append((q[-1][0]+random.choice((-1,1))*random.uniform(8,20)*S,q[-1][1]+random.uniform(8,18)*S))
                d.line(q,fill=FIRE[0],width=int(5*S)); d.line(q,fill=FIRE[1],width=int(2*S))
save(wglow(wrap(bolts,128,256),6,.6),'Bolt Trail.png')
def bubble(d,x,y,r,c1=(150,235,255),c0=(20,70,110)):
    d.ellipse([(x-r)*S,(y-r)*S,(x+r)*S,(y+r)*S],fill=c0,outline=c1,width=max(1,int(r*.13*S))); d.ellipse([(x-r*.55)*S,(y-r*.6)*S,(x-r*.15)*S,(y-r*.25)*S],fill=(255,255,255))
im=new(96,96); bubble(ImageDraw.Draw(im),48,48,36); save(glow(im,3,.3),'Bubble.png')
def bubbles(d,o):
    random.seed(3)
    for x,y,r in((40,30,20),(86,58,26),(34,92,15),(70,118,19),(104,112,11),(30,150,22),(82,168,28),(46,204,13),(98,216,17),(64,236,14)): bubble(d,x,y+o,r)
save(wglow(wrap(bubbles,128,256),3,.25),'Bubble Trail.png')
def note(d,x,y,k,c,two=False):
    d.ellipse([(x-9*k)*S,(y+10*k)*S,(x+5*k)*S,(y+20*k)*S],fill=c); d.line([((x+4*k)*S,(y+15*k)*S),((x+4*k)*S,(y-18*k)*S)],fill=c,width=int(3*k*S))
    if two:
        X=x+22*k; d.ellipse([(X-9*k)*S,(y+6*k)*S,(X+5*k)*S,(y+16*k)*S],fill=c); d.line([((X+4*k)*S,(y+11*k)*S),((X+4*k)*S,(y-22*k)*S)],fill=c,width=int(3*k*S)); d.polygon([((x+3*k)*S,(y-19*k)*S),((X+5*k)*S,(y-24*k)*S),((X+5*k)*S,(y-16*k)*S),((x+3*k)*S,(y-11*k)*S)],fill=c)
    else: d.polygon([((x+3*k)*S,(y-19*k)*S),((x+16*k)*S,(y-8*k)*S),((x+15*k)*S,(y+3*k)*S),((x+12*k)*S,(y-5*k)*S),((x+3*k)*S,(y-9*k)*S)],fill=c)
im=new(96,96); note(ImageDraw.Draw(im),46,47,1.85,(255,255,255)); save(glow(im,5,.5),'Note.png')
def notes(d,o):
    for i in range(5): x=128*(.18+.16*i); d.line([(x*S,(o)*S),(x*S,(256+o)*S)],fill=(40,60,150),width=int(2.2*S))
def notes2(im):
    cs=[(255,70,150),(255,200,40),(60,230,255),(120,255,90)]; T=new(128,256)
    for i,(x,y,two) in enumerate(((44,32,0),(82,96,1),(40,160,1),(86,224,0))):
        for o in(-256,0,256):
            t=Image.new('RGB',(96*S,96*S)); note(ImageDraw.Draw(t),42,48,1.35,cs[i],two); t=t.rotate(90); q=new(128,256); q.paste(t,(int((x-48)*S),int((y-48+o)*S))); T=ImageChops.lighter(T,q)
    return ImageChops.lighter(im,T)
save(wglow(notes2(wrap(notes,128,256)),5,.5),'Note Trail.png')
def check(d,o):
    n=6; q=128/8
    for j in range(8):
        for i in range(n):
            if (i+j)%2==0: d.rectangle([(16+i*q)*S,(j*q+o)*S,(16+(i+1)*q)*S-1,((j+1)*q+o)*S-1],fill=(235,240,255))
    for x in(12,114): d.rectangle([x*S,o*S,(x+3)*S,(128+o)*S],fill=(255,60,40))
save(wglow(wrap(check,128,128),3,.25),'Checker Trail.png')
im=new(96,96); d=ImageDraw.Draw(im)
for i in range(4):
    for j in range(4):
        if (i+j)%2==0: d.rectangle([(18+i*15)*S,(18+j*15)*S,(33+i*15)*S,(33+j*15)*S],fill=(255,255,255))
save(glow(im,4,.35),'Checker.png')
random.seed(11)
def pix(n,w,h,rows,f):
    im=Image.new('RGB',(w,h)); p=im.load(); q=w//rows
    for y in range(h):
        for x in range(w): p[x,y]=f(x//q,y//q)
    im.save(OUT+n,optimize=True)
hot={}
for y in range(16):
    for x in range(8): hot[x,y]=max(0,1.25-abs(x-3.5)/3.6*1.15-random.random()*.45)
pix('Pixel Trail.png',128,256,8,lambda x,y:(0,0,0) if hot[x,y%16]<.28 else FIRE[0] if hot[x,y%16]<.55 else FIRE[1] if hot[x,y%16]<.86 else FIRE[2])
pix('Pixel.png',64,64,8,lambda x,y:(0,0,0) if x in(0,7) or y in(0,7) or (x in(1,6) and y in(1,6)) else FIRE[2] if x in(3,4) and y in(3,4) else FIRE[1] if 2<=x<=5 and 2<=y<=5 else FIRE[0])
def cane(d,o):
    for i in range(-3,6):
        y=i*64+o
        d.polygon([(26*S,y*S),(102*S,(y+58)*S),(102*S,(y+90)*S),(26*S,(y+32)*S)],fill=(255,28,40)); d.polygon([(26*S,(y+32)*S),(102*S,(y+90)*S),(102*S,(y+122)*S),(26*S,(y+64)*S)],fill=(255,250,245))
save(wglow(wrap(cane,128,128),5,.4),'Candy Trail.png')
im=new(96,96); d=ImageDraw.Draw(im); d.ellipse([12*S,12*S,84*S,84*S],fill=(255,250,245))
for i in range(6):
    a=i*math.pi/3; P=[(48,48)]+[(48+36*math.cos(a+t*.52+(.5*0)),48+36*math.sin(a+t*.52)) for t in(0,.33,.66,1)]; d.polygon([(x*S,y*S) for x,y in P],fill=(255,28,40))
save(glow(im,4,.35),'Candy.png')
im=new(96,96); d=ImageDraw.Draw(im)
for i in range(6):
    a=i*math.pi/3; e=(48+38*math.sin(a),48+38*math.cos(a)); d.line([(48*S,48*S),(e[0]*S,e[1]*S)],fill=(210,245,255),width=int(4.5*S))
    for r in(18,28):
        for q in(-1,1): b=(48+r*math.sin(a),48+r*math.cos(a)); d.line([(b[0]*S,b[1]*S),((b[0]+11*math.sin(a+q*.9))*S,(b[1]+11*math.cos(a+q*.9))*S)],fill=(170,230,255),width=int(3.5*S))
save(glow(im,4,.5),'Snowflake.png')
im=new(96,96); d=ImageDraw.Draw(im)
for r,c in((40,(255,170,20)),(33,(255,214,70)),(28,(240,150,10))): d.ellipse([(48-r)*S,(48-r)*S,(48+r)*S,(48+r)*S],fill=c)
poly(d,star,(255,236,150),48,48,20); save(glow(im,3,.3),'Coin.png')
def look(name,flame,trail=None,c=''):
    def part(p): return '{\n'+',\n'.join('        "%s": %s'%(k,json.dumps(v)) for k,v in p.items())+'\n    }'
    open(OUT+name+'.jsonc','w').write('// '+c+'\n{\n    "flame": '+part(flame)+(',\n    "trail": '+part(trail) if trail else '')+'\n}\n')
look('Hearts',dict(colors=["#ff1464","#ff78aa","#ffe6f0"],picture="Heart.png",recolor=True,size=2.2,upright=True),dict(colors=["#ff1464","#ff78aa","#ffe6f0"],picture="Heart Trail.png",recolor=True),'Hearts all the way.')
look('Stardust',dict(colors=["#ff9600","#ffdc50","#fffae0"],picture="Star.png",recolor=True,size=2),dict(colors=["#ff9600","#ffdc50","#fffae0"],picture="Star Trail.png",recolor=True),'Gold stars.')
look('Lightning',dict(colors=["#1e46ff","#8cc8ff","#ffffff"],picture="Bolt.png",recolor=True,size=2.2,upright=True),dict(colors=["#1e46ff","#8cc8ff","#ffffff"],picture="Bolt Trail.png",recolor=True),'A storm behind you.')
look('Bubbles',dict(colors=["#1478c8","#78dcff","#ffffff"],picture="Bubble.png",size=2),dict(colors=["#1478c8","#78dcff","#ffffff"],picture="Bubble Trail.png"),'Soap, not fire.')
look('Loud Music',dict(colors=["#ff3296","#ffc828","#ffffff"],picture="Note.png",size=2.2,upright=True,smoke="#3cc8ff"),dict(picture="Note Trail.png"),'Turn it up.')
look('Finish Line',dict(colors=["#c8dcff","#f0f4ff","#ffffff"],picture="Checker.png",size=1.8),dict(picture="Checker Trail.png"),'The flag comes with you.')
look('Eight Bit',dict(picture="Pixel.png",recolor=True,size=1.8,upright=True),dict(picture="Pixel Trail.png",recolor=True),'Fire, but with fewer pixels.')
look('Candy Cane',dict(colors=["#ff1c28","#ffb4b4","#ffffff"],picture="Candy.png",size=2),dict(picture="Candy Trail.png"),'Red and white, all year long.')
look('Frostbite',dict(colors=["#2a78c8","#a8e8ff","#ffffff"],picture="Snowflake.png",size=2.2,smoke="#9fd8ff"),dict(colors=["#2a78c8","#a8e8ff","#ffffff"]),'Ice blue, with cold smoke.')
look('Gold Rush',dict(colors=["#b46a00","#ffc81e","#fff6c0"],picture="Coin.png",size=2),dict(colors=["#b46a00","#ffc81e","#fff6c0"]),'Money to burn.')
