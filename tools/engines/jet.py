"""The turbines of the three jets, over their motors: a compressor's whine in a roar, at five speeds, in loops like the motors'."""
import json, os, zlib, numpy as np
from voice import FS,noise,pk,loudness,level
# tuned_jets.json: idle, red: speeds of the turbine; blades: whine, in cycles per turn, blurred by smear; roar: from, to
# (Hz); hot: crackle of the flame; twin: a second turbine, that much faster; db: against the motor
JET=json.load(open(os.path.dirname(os.path.abspath(__file__))+'/tuned_jets.json'))
GLOBAL={}
def loop(n,rpm):
    j=dict(JET[n]); j.update(GLOBAL); rng=np.random.default_rng(zlib.crc32(f'{n}{rpm}True'.encode())); u=(rpm-j['idle'])/(j['red']-j['idle'])
    N=int(round(rpm/120*2.0)); M=int(round(N*120.0/rpm*FS)); f=np.fft.rfftfreq(M,1/FS); ff=np.maximum(f,1); turns=N*2; t=np.arange(M)/M; out=np.zeros(M)
    # the roar: broad noise, uneven, brighter as it runs up
    R=np.fft.rfft(rng.standard_normal(M)); lo,hi=j['roar']; hi*=.55+.75*u
    R*=1/np.sqrt(1+(lo/ff)**4)/np.sqrt(1+(ff/lo/4)**j['fall'])/np.sqrt(1+(f/hi)**4)*pk(ff,lo*3.2,.8,7); r=np.fft.irfft(R,M); r/=r.std(); r*=1+.28*noise(M,rng,.6,14)
    c=np.maximum(noise(M,rng,60,1800),0)**3; c-=c.mean(); r+=c/c.std()*j['hot']*u; out+=r*(.6+.55*u)
    for k in (1.0,j['twin'])[:2 if j['twin'] else 1]:
        for i,b in enumerate(j['blades']):
            h=max(1,round(b*turns*k)); s=j['smear']*noise(M,rng,2,j['smearhi']); a=j['whine']*(.72**i)*(.45+.65*u)*(1+.3*noise(M,rng,.4,7))
            out+=np.sin(2*np.pi*h*t+s)*a+np.sin(4*np.pi*h*t+2*s)*a*.18*u
    H=np.fft.rfft(noise(M,rng,1800,7500)); s=np.fft.irfft(H*pk(ff,2200+2600*u,2,9),M); out+=s/s.std()*j['scream']*.16*(.3+u)
    out/=out.std(); out=np.tanh(out*.55)/.55; O=np.fft.rfft(out); O[0]=0; O*=1/np.sqrt(1+(30/ff)**4)/np.sqrt(1+(f/9500)**6); return np.fft.irfft(O,M),N
def speeds(n):
    j=JET[n]; return [int(round(j['idle']*(j['red']/j['idle'])**(k/4)/10)*10) for k in range(5)]
def build(n):
    j=JET[n]; res=[]
    for r in speeds(n):
        x,N=loop(n,r); u=(r-j['idle'])/(j['red']-j['idle']); x*=level(u,True)*10**(j['db']/20)/loudness(x); m=np.abs(x).max(); res.append((r,'jet',N,x if m<.97 else x/m*.97))
    return res
