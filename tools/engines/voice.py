"""Raw pulses of the simulated engine -> a loop that closes on itself: whole engine cycles, every filter circular."""
import numpy as np, soundfile as sf, glob, os, sys, zlib
from scipy.signal import butter, freqz
from specs import SPEC
from paths import *
FS=32000
SL=SIM+'/es/sound-library/'
IR={'muffled':'smooth/smooth_39.wav','mild':'new/mild_exhaust.wav','open1':'new/minimal_muffling_01.wav','open2':'new/minimal_muffling_02.wav','open3':'new/minimal_muffling_03.wav','real0':'archive/test_engine_14_eq_adjusted_16.wav','real1':'archive/test_engine_15_eq_adjusted_16.wav','real2':'archive/test_engine_16_eq_adjusted_16.wav'}
_ir={}
def ir(name):
    if name not in _ir:
        x,r=sf.read(SL+IR[name]); x=x if x.ndim==1 else x[:,0]; x=x[:14000]
        n=int(len(x)*FS/r); X=np.fft.rfft(x); m=n//2+1; Y=np.zeros(m,complex); k=min(m,len(X)); Y[:k]=X[:k]; y=np.fft.irfft(Y,n)
        _ir[name]=y/np.sqrt(np.sum(y**2))
    return _ir[name]
V=dict  # shorthand
# octave bands from 40 Hz: how loud each should be, in dB, over the whole range of revs with the throttle open
BANDS=np.array([57,113,226,452,905,1810,3620,7240.])
TONE={'tuner': [-21,-10,-4,-3.5,-5.5,-8.5,-12,-20],
 'muscle':[-10,-3.5,-3,-6,-8.5,-11.5,-15.5,-23],
 'truck': [-8,-2,-4,-8.5,-13,-18,-24,-33],
 'sport': [-14,-6,-3,-4.5,-7.5,-10.5,-14,-22],
 'open':  [-11,-4.5,-3,-4.5,-6.5,-9,-12.5,-19],
 'race':  [-26,-13,-5,-3,-4,-6.5,-10,-17],
 'diesel':[-9,-4,-4,-6,-8,-9.5,-13.5,-21]}
def bands(x):
    X=np.abs(np.fft.rfft(x))**2; f=np.fft.rfftfreq(len(x),1/FS); return np.array([X[(f>=b/1.414)&(f<b*1.414)].sum() for b in BANDS])/X.sum()
VOICE={
 'default':            V(tone='sport',ir='mild',hf=1.0,noise=.35,jit=.10,steep=.6,edge=7000,lp=9000,gains=(1,.55),delay=.0012,drive=.8,hiss=.05,hp=38,intake=.10),
}
import json
GLOBAL={}     # over every car's, to try things
# found per car by a search, scored by a sound classifier (README.md)
TUNED=json.load(open(os.path.dirname(os.path.abspath(__file__))+'/tuned.json')) if os.path.exists(os.path.dirname(os.path.abspath(__file__))+'/tuned.json') else {}
def voice(n):
    from voices import VOICES
    v=dict(VOICE['default']); v.update(VOICES.get(n,{})); v.update(TUNED.get(n,{})); v.update(GLOBAL); return v
def target(v):  # the tone, tilted
    t=np.array(TONE[v['tone']],float); return t+v.get('tilt',0)*np.maximum(np.log2(BANDS/452),0)+v.get('bass',0)*np.maximum(np.log2(452/BANDS),0)
def circ(M,f):   # frequency grid
    return np.fft.rfftfreq(M,1/FS)
def noise(M,rng,lo,hi):
    X=np.fft.rfft(rng.standard_normal(M)); f=np.fft.rfftfreq(M,1/FS); X*=(1/np.sqrt(1+(lo/np.maximum(f,1e-3))**4))*(1/np.sqrt(1+(f/hi)**4)); x=np.fft.irfft(X,M); return x/x.std()
def pk(f,f0,q,db):
    A=10**(db/40); w=1j*f/f0; return (w*w+w*A/q+1)/(w*w+w/(A*q)+1)
def loudness(x):  # rms weighted to the ear, roughly
    X=np.fft.rfft(x); f=np.fft.rfftfreq(len(x),1/FS); w=(f**2/(f**2+110**2))*(1/np.sqrt(1+(f/9000)**4))*np.abs(pk(np.maximum(f,1),2800,.8,4)); return np.sqrt(2*np.sum(np.abs(X*w)**2))/len(x)
def load(path,nex):
    d=np.fromfile(path,'f4').reshape(-1,2+nex).astype(float); a=np.unwrap(d[:,0]*2*np.pi)/(2*np.pi)
    if a[-1]<a[0]: a=-a
    return a-np.floor(a[0]),d[:,1],d[:,2:]      # cylinder 1's firing at the whole numbers
def loop(n,path,rpm,on,ref=None):
    s=SPEC[n]; v=voice(n); nex=len(set(s.get('groups') or [c['bank'] for c in s['cyl']])); ncyl=len(s['cyl'])
    rng=np.random.default_rng(zlib.crc32(f'{n}{rpm}{on}'.encode()))
    a,man,ex=load(path,nex); t0=2.0; N=int(np.floor(a[-1]-t0-.02)); M=int(round(N*120.0/rpm*FS))
    th=np.arange(M)/M*N
    # the loop's end leads into what came before its start
    w=np.clip((th-(N-1)),0,1); w=w*w*(3-2*w)
    def take(x):
        A=np.interp(t0+th,a,x); B=np.interp(np.maximum(t0+th-N,0),a,x); return A*(1-w)+B*w
    f=np.fft.rfftfreq(M,1/FS); ff=np.maximum(f,1.0)
    red=s['red']; u=(rpm-s['idle'])/(red-s['idle'])
    out=np.zeros(M); env=np.zeros(M)
    rough=s.get('rough',.3)
    for c in range(nex):
        p=take(ex[:,c]); p-=p.mean()
        # no two firings alike: a slow wander and a jump per firing
        g=1+v.get('rk',1)*rough*(.22 if on else .30)*(1-.6*u)*np.interp(th*ncyl/1.0,np.arange(N*ncyl+1),np.append(r:=rng.standard_normal(N*ncyl)*.6,r[0]))
        p=p*g
        if v.get('lope'):    # a rotary idles in bursts: a few rotors light, a few don't (every `every` cycles, gone a little above idle)
            k=max(1,round(N/v.get('every',2))); q=(th*k/N+.05*np.interp(th,np.arange(N+1),np.append(z:=rng.standard_normal(N),z[0])))%1; e=1/(1+np.exp(-(q-.02)/.012))*1/(1+np.exp((q-.56)/.045)); p=p*(1-v['lope']*max(0,1-max(u,0)/.16)*(1-e))
        # a strong pulse steepens on its way down the pipe
        q=p/(p.std()+1e-9)*(1 if on else .45); sl=np.abs(np.diff(np.append(q,q[0]))); kmax=.9/np.percentile(sl,99.8); K=min(kmax,.00042*FS)*v['steep']; q0=np.arange(M)+K*(q-q.mean())
        o=np.maximum.accumulate(q0); o=o+np.arange(M)*1e-7; p=np.interp(np.arange(M),np.concatenate([o-M,o,o+M]),np.tile(p,3))
        # grit: the steep edges tremble
        j=noise(M,rng,30,7000)*v['jit']*.00011*FS; idx=np.arange(M)+j; p=np.interp(idx%M,np.arange(M+1),np.append(p,p[0]))
        P=np.fft.rfft(p)
        lp4=1/np.sqrt(1+(f/v.get('edge',1900))**8)
        D=P*lp4*(1j*2*np.pi*f)*.01*v['hf']
        base=np.fft.irfft(D,M)
        turb=np.fft.irfft(P*lp4,M)*noise(M,rng,20,2000)*v['noise']*.99
        sig=base+turb*.6
        S=np.fft.rfft(sig)
        h=np.zeros(M); hh=ir(v['ir'] if c==0 else v.get('ir2',v['ir'])); np.add.at(h,np.arange(len(hh))%M,hh)
        S*=np.fft.rfft(h)*np.exp(-1j*2*np.pi*f*v['delay']*c)
        g=v['gains'][min(c,len(v['gains'])-1)]
        out+=np.fft.irfft(S,M)*g
        e=np.maximum(-p,0) if abs(p.min())>p.max() else np.maximum(p,0); E=np.fft.rfft(e/ (e.std()+1e-9)); env+=np.fft.irfft(E/np.sqrt(1+(f/900)**4),M)*g
    out/=out.std()
    # gas rushing past, in time with the pulses
    hs=noise(M,rng,v.get('hisslo',900),v.get('hisshi',6000))*np.maximum(env,0)**1.0; out+=hs/hs.std()*v['hiss']*(1.0 if on else .45)*(.5+.8*u)
    if v['intake'] and on:
        i=take(man); I=np.fft.rfft(i-i.mean()); I*=(1j*f)*pk(ff,v.get('honk',240),1.2,9)*pk(ff,v.get('honk',240)*2.6,1.5,6)/np.sqrt(1+(f/1500)**4)/np.sqrt(1+(60/ff)**4); i=np.fft.irfft(I,M); out+=i/(i.std()+1e-12)*v['intake']*(.4+u)
    # driven by the crank: blower rotors, straight-cut gears, valve gear. (order per cycle, level, brightness)
    ph=2*np.pi*th/N
    for order,lev,rise in v.get('tones',()):
        k=max(1,round(order*N)); vib=1+.25*noise(M,rng,.5,9); out+=np.sin(k*ph+.15*noise(M,rng,1,30))*vib*lev*(u**rise if u>0 else 0)*(1 if on else .55)
    if v.get('tick'):
        k=round(ncyl/1.0*N); tr=np.zeros(M); pos=(np.arange(k)/k*M+rng.normal(0,.00025*FS,k)).astype(int)%M; tr[pos]=rng.uniform(.6,1,k); T=np.fft.rfft(tr)*pk(ff,v.get('tickf',2600),3,26)/np.sqrt(1+(1200/ff)**6)/np.sqrt(1+(f/6500)**6); tr=np.fft.irfft(T,M); out+=tr/tr.std()*v['tick']*(1-.55*u)
    O=np.fft.rfft(out); O*=1/np.sqrt(1+(v['hp']/ff)**6)*1/np.sqrt(1+(f/(v['lp']*(1 if on else .72)))**4)
    for f0,q,db in v.get('eq',()): O*=pk(ff,f0,q,db)
    if ref is not None: O*=np.interp(np.log(ff),np.log(BANDS),ref[0],left=ref[0][0],right=ref[0][-1])
    O[0]=0; out=np.fft.irfft(O,M); out/=out.std()
    if ref is None: return out,N
    al=v.get('al',.3) if on else v.get('aloff',.6); t=target(v)-(0 if on else 1)*np.array([-1,-1,0,1.5,3,4.5,6,7.5])*(1 if u>0 else .8); t=10**(t/10); t/=t.sum(); b=bands(out)
    k=np.clip((t/(b+1e-7))**(al/2),10**(-9/20),10**(14/20)); O=np.fft.rfft(out)*np.interp(np.log(ff),np.log(BANDS),k,left=k[0],right=k[-1]); out=np.fft.irfft(O,M); out/=out.std()
    dr=v['drive']*(1 if on else .6); out=np.tanh(out*dr*.45)/(dr*.45)
    O=np.fft.rfft(out); O[0]=0; O*=1/np.sqrt(1+(25/ff)**4); out=np.fft.irfft(O,M)
    if s.get('twin'):   # a second engine beside it: one cycle more in the same loop, so they drift in and out of step
        k=(N+1)/N if s['twin']!=3 else 1.0; o2=np.interp((np.arange(M)*k+M*.37)%M,np.arange(M+1),np.append(out,out[0])) if s['twin']!=3 else np.roll(out,int(M/N*(.0625+3)))
        out=out+.8*o2
    return out,N
def level(u,on): return 10**((-17.5+4.2*u-(0 if on else 4.8-.6*u))/20)
def build(n):
    d=WORK+'/'+key(n); s=SPEC[n]; res=[]
    fs=sorted(glob.glob(d+'/raw_*.f32')); v=voice(n); acc=0; tgt=10**(target(v)/10); tgt/=tgt.sum()
    for p in fs:
        _,r,l=os.path.basename(p)[:-4].split('_')
        if l=='on': acc=acc+bands(loop(n,p,int(r),True)[0])*(.35+int(r)/s['red'])
    acc/=acc.sum(); ref=[np.clip(np.sqrt(tgt/(acc+1e-9)),10**(-18/20),10**(26/20))]
    for p in fs:
        _,r,l=os.path.basename(p)[:-4].split('_'); r=int(r); on=l=='on'
        x,N=loop(n,p,r,on,ref); u=(r-s['idle'])/(s['red']-s['idle']); x*=level(u,on)/loudness(x)
        pkv=np.abs(x).max()
        if pkv>.97: x=np.tanh(x/pkv*1.6)/np.tanh(1.6)*.97 if pkv>1.6 else x/pkv*.97
        res.append((r,on,N,x))
    return res
