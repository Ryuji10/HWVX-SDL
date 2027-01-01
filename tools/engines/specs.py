from mr import inline,vee,halves
X8=[1,8,4,3,6,5,7,2]; X8L=[1,8,7,2,6,5,4,3]; FP=[1,8,3,6,4,5,2,7]
I12=[1,12,5,8,3,10,6,7,2,11,4,9]   # halves: 1-6 a straight six on each bank
def v12(): return halves([1,7,5,11,3,9,6,12,2,8,4,10])
def S(name,cyl,bore,stroke,red,idle,**k): return dict(name=name,cyl=cyl,bore=bore,stroke=stroke,red=red,idle=idle,**k)
SPEC={
 # tuners
 'MS-T Suzuka':       S('2.0 four, turbo',inline([1,3,4,2]),86,86,8200,950,dur=238,lift=11.5,comp=9.5,primary=30,turbo=1),
 'Sho-Stopper':       S('3.0 six, twin turbo',inline([1,5,3,6,2,4]),86,86,7600,850,dur=232,lift=10.5,comp=9.0,primary=28,groups=[0,0,0,1,1,1],turbo=1),
 'Hyperliner':        S('2.5 five, turbo',inline([1,2,4,5,3]),82.5,92.8,7200,850,dur=226,lift=10.5,comp=9.3,primary=30,turbo=1),
 # trucks
 'Super Tuned':       S('5.4 V8 sport truck, supercharged',vee([1,8,4,3,6,5,7,2]),90.2,105.8,5600,700,angle=90,dur=208,lift=11,comp=8.5,primary=14),
 'Fandango':          S('5.3 V8',vee(X8L),96,92,5600,620,angle=90,dur=200,lift=11.5,comp=9.8,primary=12),
 'Mega-Duty':         S('6.7 V8 diesel',vee([1,3,7,2,6,5,4,8]),99,108,3600,620,angle=90,dur=192,lift=11,comp=16.5,primary=9,rough=0.15),
 # muscle and hot rods
 'Muscle Tone':       S('6.2 V8',vee(X8L),103.2,92,6600,800,angle=90,dur=236,lift=14,comp=10.8,primary=30),
 'Overbored 454':     S('7.4 V8, blown',vee(X8),108,101.6,6300,850,angle=90,dur=240,lift=13.5,comp=9.0,primary=32),
 'Jaded':             S('5.7 V8, big cam',vee(X8),101.6,88.4,6200,760,angle=90,dur=262,lift=13.5,comp=9.5,primary=22,lobe=106,rough=0.75),
 'At-A-Tude':         S('6.4 V8',vee(X8),101.6,99,6400,760,angle=90,dur=246,lift=13.2,comp=10.0,primary=28,lobe=109),
 'Hammered Coupe':    S('4.3 flathead V8',vee([1,5,4,8,6,3,7,2]),84.1,101.6,5000,640,angle=90,dur=228,lift=9,comp=7.5,primary=10,flow=0.62,rough=0.6),
 'Sooo Fast':         S('5.4 V8, early hemi',vee(X8),96.8,92,6000,720,angle=90,dur=238,lift=11.5,comp=9.0,primary=24,rough=0.45),
 'Surf Crate':        S('6.6 V8, nailhead',vee([1,2,7,8,4,5,6,3]),106.4,92.5,5600,680,angle=90,dur=242,lift=11,comp=10.0,primary=18,flow=0.8),
 'Rigor Motor':       S('6.4 V8, blown hemi',vee(X8),101.6,99.6,7000,950,angle=90,dur=264,lift=14.5,comp=8.5,primary=16,lobe=110,rough=0.65),
 'Flashfire':         S('4.7 V8',vee([1,5,4,2,6,3,7,8]),101.6,72.9,7000,850,angle=90,dur=250,lift=12.5,comp=10.5,primary=32),
 'Jester':            S('5.0 V8, lowrider',vee([1,8,4,3,6,5,7,2]),94.9,88.4,5600,620,angle=90,dur=214,lift=10.8,comp=9.0,primary=13),
 'Deora II':          S('4.6 V8, twin cam',vee([1,2,7,3,4,5,6,8]),93,84,6700,680,angle=90,dur=222,lift=10,comp=10.3,primary=20),
 # two engines at once
 'Twin Mill 2':       S('two 6.5 V8s',vee(X8),104,95.5,6400,780,angle=90,dur=244,lift=13,comp=10.5,primary=26,twin=1),
 'Way 2 Fast':        S('two 5.8 V8s, blown',vee([1,3,7,2,6,5,4,8]),101.6,88.9,6800,900,angle=90,dur=252,lift=13.5,comp=9.0,primary=14,twin=2,rough=0.5),
 'Evil Twin':         S('6.3 V8, two blowers',vee([1,8,4,3,6,5,7,2]),104,93,6000,720,angle=90,dur=232,lift=12,comp=8.8,primary=18),
 'Krazy 8s':          S('two 5.2 straight eights',inline([1,6,2,5,8,3,7,4]),81,127,5600,680,dur=230,lift=10.5,comp=8.5,primary=24,twin=3,flow=1.1),
 'Sweet 16 II':       S('7.4 V16',halves([1,9,6,14,2,10,5,13,8,16,3,11,7,15,4,12],[k*45 for k in range(16)]),76.2,101.6,5200,600,angle=45,dur=222,lift=9.5,comp=8.5,primary=18),
 # racers
 'HW Prototype 12':   S('6.0 V12',v12(),89,80.6,9000,950,angle=60,dur=250,lift=12,comp=12,primary=32),
 'Power Pistons':     S('4.5 flat-plane V8',vee(FP),94,81,9000,950,angle=90,dur=252,lift=12,comp=12.3,primary=34),
 'Sol-Aire CX4':      S('3.2 flat six, twin turbo',halves([1,6,2,4,3,5]),95,74.4,8600,950,angle=180,dur=246,lift=11.5,comp=8.8,primary=26,turbo=1),
 "Greased Lightnin'": S('3.0 V10',halves([1,6,5,10,2,7,3,8,4,9]),92,45.1,13500,2600,angle=72,dur=274,lift=13,comp=12.8,primary=20,flow=1.35),
 'Vulture':           S('8.3 V10',halves([1,10,9,4,3,6,5,8,7,2],[k//2*144+(54 if k%2 else 0) for k in range(10)]),102.4,100.6,6400,750,angle=90,dur=228,lift=13,comp=9.8,primary=24),
 'Arachnorod':        S('4.2 V6',halves([1,4,2,5,3,6]),98,93,8000,900,angle=60,dur=250,lift=12.5,comp=11.5,primary=30),
 'Maelstrom':         S('4.0 V8, twin turbo',vee([1,5,4,8,6,3,7,2]),84.5,89,7200,780,angle=90,dur=226,lift=10.8,comp=10,primary=8,turbo=1),
 "Splittin' Image 2": S('5.0 V8, eight throttles',vee([1,3,7,2,6,5,4,8]),94,90,7800,900,angle=90,dur=258,lift=12.8,comp=11.5,primary=30),
 'Lakester':          S('4.2 racing four',inline([1,3,4,2]),109.5,111,6600,900,dur=250,lift=12.5,comp=13,primary=34,rough=0.4),
 # jets: a motor on the wheels, turbines over it (jet.py)
 'Jet Threat 3.0':    S('5.0 V12, twin turbines',v12(),90,65.5,9600,1150,angle=60,dur=256,lift=12.8,comp=11.5,primary=27,flow=1.1,rough=0.5),
 'Power Rocket':      S('8.2 V8, blown, four rockets',vee(X8L),113.5,101.6,5900,820,angle=90,dur=258,lift=15,comp=8.5,primary=12,lobe=110,rough=0.6),
 'Shadow Jet':        S('3.0 V6, twin turbo, turbine',halves([1,4,2,5,3,6]),92,75.2,9400,1200,angle=90,dur=250,lift=12,comp=8.5,primary=18,flow=1.1,turbo=1),
 # odd ones
 'Hyper Mite':        S('1.6 V-twin',halves([1,2],[0,315]),98.4,105,6200,950,angle=45,dur=236,lift=12,comp=9.5,primary=30,rough=0.6),
 "Surfin' School Bus":S('9.3 two-stroke diesel V8',halves([1,9,6,14,2,10,5,13,8,16,3,11,7,15,4,12],[k*45 for k in range(16)]),84,105,2500,520,angle=45,dur=196,lift=10,comp=17,primary=7,rough=0.12),
 # cars of the players' own: not in the program, named on the command line with ENGINE_OUT set to the mod's folder
 # a rotary: every rotor fires once a turn, so four sound like eight cylinders on one pipe; ports without valves: long, abrupt, wide open together
 'Slingshot':         S('2.6 four-rotor, peripheral ports',inline([1,2,3,4,5,6,7,8]),74,76,9200,1250,dur=286,dur_ex=292,lift=18,lobe=106,lobe_ex=114,comp=10.5,primary=13,flow=3.2,carb=2.2,rough=0.85,groups=[0]*8,exdecay=.5,uneven=[0,2.6,1.1,3.9]*2,att=[1,.78,.93,.84]*2),
}
