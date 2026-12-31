"""The Scattergun: a stubby twin-barrel shotgun for a car's roof. python3 tools/gadgets/scattergun.py [folder]"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gadgetkit as gk
from gadgetkit import Part, Paint
OUT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../assets/gadgets'))
gk.start()
P = Paint(dict(steel=(.26, .28, .32), dark=(.050, .055, .065), black=(.012, .012, .015), orange=(.92, .26, .015), brass=(.80, .47, .09), red=(.70, .025, .02),
               chrome=(.58, .62, .68), hot=(1.0, .46, .06), white=(1.0, .86, .45)), glow=('hot', 'white'))
pi = math.pi
PIV = (0, .55, 1.22)                    # the gun tips about this
GZ = 1.50                               # the barrels' height
BX = .43
# the turntable and its two arms
base = Part('base')
base.lathe([(-.20, 0, 'dark'), (-.20, 1.55, 'dark'), (.10, 1.62, ('orange', 'dark')), (.26, 1.42, 'steel'), (.34, 0, 'steel')], 12, (0, 0, 1), rot=pi / 12)
for s in (1, -1):
    a, b = sorted((s * 1.02, s * 1.36))
    base.prism([(-.25, .28), (1.35, .28), (.98, 1.42), (.72, 1.60), (.34, 1.60), (.12, 1.40)], a, b, 'orange', 'dark')
    base.lathe([(0, .27, 'chrome'), (.13, .22, 'chrome'), (.13, 0, 'chrome')], 8, (s, 0, 0), (s * 1.36, PIV[1], PIV[2]))
# the receiver
gun = Part('gun', PIV, 'base')
gun.box((-.90, -1.00, .92), (.90, 1.62, 1.98), 'steel', .24)
gun.box((-.66, 1.62, 1.04), (.66, 1.98, 1.84), 'dark', .20)                                       # the back plate
for z in (1.26, 1.44, 1.62):
    gun.box((-.42, 1.98, z - .045), (.42, 2.03, z + .045), 'hot')                                 # vents that glow
for s in (1, -1):
    a, b = sorted((s * .90, s * 1.00))
    gun.prism([(-.72, 1.20), (.35, 1.20), (.55, 1.45), (.35, 1.70), (-.72, 1.70)], a, b, 'dark')  # side panels
    a, b = sorted((s * 1.00, s * 1.03))
    for k in range(3):
        gun.prism([(-.60 + k * .34, 1.30), (-.44 + k * .34, 1.30), (-.36 + k * .34, 1.60), (-.52 + k * .34, 1.60)], a, b, 'hot')
gun.prism([(-1.05, 1.98), (-.35, 1.98), (-.45, 2.16), (-.95, 2.16)], -.20, .20, 'orange', 'dark')
gun.box((-.70, -1.18, .98), (.70, -1.00, 1.92), 'dark', .18)
# twin barrels in a clamp, with wide mouths
bar = Part('barrels', (0, -1.0, GZ), 'gun')
for s in (1, -1):
    x = s * BX
    bar.lathe([(-.55, .30, 'steel'), (.35, .30, 'dark'), (.42, .37, 'dark'), (.62, .37, 'dark'), (.69, .30, 'steel'), (1.45, .30, 'steel'), (1.62, .35, 'chrome'), (1.98, .47, 'chrome'),
               (2.10, .47, 'black'), (2.06, .37, 'black'), (1.55, .24, 'hot'), (1.50, 0, 'hot')], 10, (0, -1, 0), (x, -1.0, GZ), rot=pi / 10)
bar.box((-.80, -2.34, GZ - .16), (.80, -2.10, GZ + .16), 'orange', .06)
bar.prism([(-1.6, GZ + .24), (-2.25, GZ + .24), (-2.15, GZ + .40), (-1.7, GZ + .40)], -.09, .09, 'dark')
# the pump under them
pump = Part('pump', (0, -1.6, 1.02), 'gun')
pump.box((-.52, -2.30, .74), (.52, -1.30, 1.18), 'orange', .14)
for k in range(4):
    pump.box((-.56, -2.16 + k * .24, .70), (.56, -2.06 + k * .24, .96), 'dark', .10)
for s in (1, -1):
    pump.lathe([(0, .07, 'chrome'), (.75, .07, 'chrome')], 6, (0, 1, 0), (s * .34, -1.3, 1.02))
# a drum of shells on top, where the player sees it
DR = (0, .62, 2.22); drum = Part('drum', DR, 'gun')
drum.lathe([(-.52, 0, 'steel'), (-.52, .30, 'dark'), (-.44, .56, 'dark'), (-.30, .60, 'orange'), (.30, .60, 'dark'), (.44, .56, 'steel'), (.52, .30, 'chrome'), (.60, 0, 'chrome')], 12, (0, 1, 0), DR)
for k in range(6):
    a = pi / 6 + k * pi / 3; q = (DR[0] + .46 * math.cos(a), DR[1], DR[2] + .46 * math.sin(a))
    drum.lathe([(-.60, 0, 'red'), (-.60, .17, 'red'), (.40, .17, 'brass'), (.62, .19, 'brass'), (.62, 0, 'brass')], 6, (0, 1, 0), q)
# what it fires, and what it throws out
pellet = Part('pellet')
pellet.lathe([(-1.15, 0, 'hot'), (-.15, .11, 'white'), (.10, .13, 'white'), (.34, 0, 'white')], 5, (0, -1, 0))
shell = Part('shell')
shell.lathe([(-.42, 0, 'red'), (-.42, .20, 'red'), (.18, .20, 'brass'), (.40, .23, 'brass'), (.40, 0, 'brass')], 7, (0, 1, 0))
parts = [base, gun, bar, pump, drum, pellet, shell]
points = [('muzzle', (0, -3.15, GZ), 'barrels'), ('eject', (-1.0, .1, 1.62), 'gun')]
rig, objs = gk.build('scattergun', parts, points, P, 512, ['base', 'gun', 'barrels', 'pump', 'drum'])
# out: the barrels swing down to the front and run out, the pump racks
gk.clip(rig, 'equip', {
    'base': {'move': [(0, 0, 0, -.55), (5, 0, 0, 0), (22, 0, 0, 0)], 'turn': [(0, 0, 0, 100), (7, 0, 0, -6), (10, 0, 0, 0)]},
    'gun': {'turn': [(0, 72, 0, 0), (4, 64, 0, 0), (10, -7, 0, 0), (13, 2, 0, 0), (15, 0, 0, 0), (17, -2.5, 0, 0), (22, 0, 0, 0)]},
    'barrels': {'move': [(0, 0, -1.15, 0), (6, 0, -1.15, 0), (11, 0, .12, 0), (13, 0, 0, 0)]},
    'pump': {'move': [(0, 0, -.55, 0), (12, 0, -.55, 0), (15, 0, -.60, 0), (18, 0, .06, 0), (20, 0, 0, 0)]},
    'drum': {'turn': [(0, 0, 0, 0), (12, 0, 0, 0), (20, 0, 60, 0)]}})
# a shot: it kicks up and back, the pump goes back (the shell comes out at frame 12) and forward, the drum steps on
gk.clip(rig, 'fire', {
    'base': {'move': [(0, 0, 0, 0), (2, 0, 0, -.06), (6, 0, 0, 0)]},
    'gun': {'turn': [(0, 0, 0, 0), (2, 15, 0, 0), (4, 12, 0, 0), (9, -2, 0, 0), (12, 3, 0, 0), (17, -2, 0, 0), (20, 0, 0, 0), (24, 0, 0, 0)], 'move': [(0, 0, 0, 0), (2, 0, -.42, 0), (8, 0, .04, 0), (10, 0, 0, 0)]},
    'barrels': {'move': [(0, 0, 0, 0), (1, 0, -.55, 0), (3, 0, -.60, 0), (8, 0, .05, 0), (10, 0, 0, 0)]},
    'pump': {'move': [(0, 0, 0, 0), (8, 0, 0, 0), (12, 0, -.62, 0), (13, 0, -.62, 0), (17, 0, .06, 0), (19, 0, 0, 0)]},
    'drum': {'turn': [(0, 0, 0, 0), (12, 0, 0, 0), (17, 0, 66, 0), (20, 0, 60, 0)]}})
# away: the barrels run in and it folds
gk.clip(rig, 'stow', {
    'base': {'move': [(0, 0, 0, 0), (8, 0, 0, 0), (12, 0, 0, -.55)], 'turn': [(0, 0, 0, 0), (4, 0, 0, 0), (12, 0, 0, 100)]},
    'gun': {'turn': [(0, 0, 0, 0), (2, -3, 0, 0), (10, 72, 0, 0), (12, 72, 0, 0)]},
    'barrels': {'move': [(0, 0, 0, 0), (5, 0, -1.15, 0), (12, 0, -1.15, 0)]},
    'pump': {'move': [(0, 0, 0, 0), (5, 0, -.55, 0), (12, 0, -.55, 0)]}})
gk.save(rig, OUT, 'scattergun')
