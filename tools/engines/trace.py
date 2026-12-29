"""A made-up drive at 60 Hz: idle, two revs on the line, launch, up through the gears, lift, coast, back on, turbo, brake."""
import sys
R=[None,83.3,58.8,50,43,37]; MAX=7600.
def run():
    v=0; g=1; out=[]; dt=1/60.; up=[0,7450,7300,7300,7400,99999]; dn=[0,0,3600,4300,4700,5000]
    def f(sec,ped,brake=0,boost=0,hold=0,revtgt=0):
        nonlocal v,g
        for i in range(int(sec*60)):
            if hold: out.append((0,ped,1,2)); continue
            top=205*(1.12 if boost else 1)
            if ped: v+=(top*1.12-v)*dt*(.27 if not boost else .55)*ped
            v-=v*dt*(.12 if not ped else 0); v=max(0,min(top,v-(brake*75*dt)))
            rpm=v*R[g]
            if rpm>up[g] and ped: g+=1
            elif g>1 and rpm<dn[g]: g-=1
            out.append((v*R[g]/MAX/(1.12 if boost else 1),ped,g,(1 if boost else 0)|(2 if v<40 else 0)))
    f(1.8,0,hold=1); f(.3,1,hold=1); f(.6,0,hold=1); f(.45,1,hold=1); f(.8,0,hold=1); f(6.5,1); f(1.2,0); f(1.6,1); f(1.8,1,boost=1); f(1.0,0); f(2.2,0,1); f(1.0,0)
    return out
if __name__=='__main__':
    for r in run(): print('%.4f %.2f %d %d'%r)
