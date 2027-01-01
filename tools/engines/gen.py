import sys,subprocess,os
from specs import SPEC; from mr import script; from paths import *
"""gen.py [CAR...]: each motor held at seven speeds, throttle open and shut -> WORK/<car>/raw_<rpm>_<on|off>.f32"""
RUN=SIM+'/run'; os.makedirs(RUN,exist_ok=True)
def speeds(s):
    lo,hi=s['idle'],s['red']; n=7; r=[lo*(hi*1.0/lo)**(k/(n-1)) for k in range(n)]
    return [int(round(x/10)*10) for x in r]
def run(n):
    s=SPEC[n]; k=key(n); d=f'{WORK}/{k}'; os.makedirs(d,exist_ok=True)
    f=f'{RUN}/{k}.mr'; open(f,'w').write(script(s).replace('public node main {\n','').replace('trans())\n}\nmain()','trans())'))
    a=[]
    for r in speeds(s):
        cyc=max(8,min(64,round(1.25*r/120)))
        if r!=speeds(s)[0]: a.append(f'{r}:1.0:{cyc}')
        a.append(f'{r}:{0.012 if r==speeds(s)[0] else 0.0}:{cyc}')
    p=subprocess.run([RENDER,k+'.mr',d+'/raw','20000']+a,cwd=RUN,capture_output=True,text=True)
    out=p.stderr
    if p.returncode or 'atm' not in out: out+=open(RUN+'/error_log.log').read()[:1500]
    open(d+'/log.txt','w').write(out); return n,p.returncode,out
if __name__=='__main__':
    from concurrent.futures import ThreadPoolExecutor
    ns=sys.argv[1:] or [n for n in SPEC if n!='Slingshot']
    with ThreadPoolExecutor(2) as ex:
        for n,rc,out in ex.map(run,ns): print(n,rc,'\n'+out if len(ns)<4 or rc else out.splitlines()[0],flush=True)
