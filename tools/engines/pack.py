"""Loops -> one .ogg per car: each loop with a run-up and run-out of itself around it, and the list of them in a comment."""
import sys,os,subprocess,numpy as np,soundfile as sf
from specs import SPEC; import voice,jet
from paths import OUT
G=2048; os.makedirs(OUT,exist_ok=True)
POPS={'MS-T Suzuka':.8,'Sho-Stopper':.8,'Hyperliner':.5,'Muscle Tone':.45,'Overbored 454':.5,'Jaded':.8,'At-A-Tude':.45,'Hammered Coupe':.6,'Sooo Fast':.5,'Surf Crate':.35,'Rigor Motor':1,'Flashfire':.7,'Twin Mill 2':.5,'Way 2 Fast':.9,'Evil Twin':.5,'Krazy 8s':.35,'Sweet 16 II':.3,'HW Prototype 12':.7,'Power Pistons':.9,'Sol-Aire CX4':.9,"Greased Lightnin'":.6,'Vulture':.6,'Arachnorod':.6,'Maelstrom':.6,"Splittin' Image 2":.6,'Lakester':.7,'Hyper Mite':.7,'Jet Threat 3.0':.6,'Power Rocket':1,'Shadow Jet':.9,'Slingshot':1}
def pack(n,q=5):
    L=voice.build(n)+(jet.build(n) if n in jet.JET else []); s=SPEC[n]; parts=[]; at=0; tab=[]
    for r,on,N,x in L:
        x=np.asarray(x); k=np.arange(-G,len(x)+G)%len(x); parts.append(x[k]); tab.append(f"{on if on=='jet' else 'on' if on else 'off'}:{r}:{N}:{at+G}:{len(x)}"); at+=len(x)+2*G
    y=np.concatenate(parts).astype('f4'); w=f'/tmp/{os.getpid()}.wav'; sf.write(w,y,voice.FS,subtype='FLOAT')
    f=f'{OUT}/{n}.ogg'
    subprocess.run(['ffmpeg','-v','error','-y','-i',w,'-map_metadata','-1','-fflags','+bitexact','-flags:a','+bitexact','-c:a','libvorbis','-q:a',str(q),'-metadata',f"engine=1 idle:{s['idle']} red:{s['red']} turbo:{1 if s.get('turbo') else 0} pops:{POPS.get(n,0)} kind:piston",'-metadata','loops='+' '.join(tab),f],check=True)
    os.remove(w); return n,os.path.getsize(f),len(y)/voice.FS
if __name__=='__main__':
    from concurrent.futures import ProcessPoolExecutor
    ns=sys.argv[1:] or [n for n in SPEC if n!='Slingshot']; t=0
    with ProcessPoolExecutor(2) as ex:
        for n,b,d in ex.map(pack,ns): t+=b; print(f'{n}: {b/1024:.0f} KB, {d:.1f} s',flush=True)
    print('total %.1f MB'%(t/1e6))
