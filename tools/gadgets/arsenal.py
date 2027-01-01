"""The gadgets of the port's own: Scattergun, Buzzsaw Minigun, Comet Launcher, Hopper Mortar, Mine Layer, Pulse Blaster.
python3 tools/gadgets/arsenal.py [folder] [name ...]     (lowkit.py; forward is -Y, up Z, the game's units)"""
import math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lowkit import Part, build, clip, cos, neck, octo, pi, save, sin, start
from mathutils import Vector
A = sys.argv[1:]
OUT = os.path.abspath(A[0] if A else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../assets/gadgets'))
F = (0, -1, 0)
rise = lambda t=6: [(0, 0, 0, -1.9), (t, 0, 0, .10), (t + 3, 0, 0, 0)]              # out of the roof, as the game's come
sink = lambda t=7, e=12: [(0, 0, 0, 0), (t, 0, 0, 0), (e, 0, 0, -1.9)]


def minigun():
    Z = 1.72; base = neck()
    g = Part('gun', (0, .30, 1.45), 'base'); w = lambda y, a, b, z=Z: (y, octo(a, b, 0, z))
    g.loft([w(1.95, .46, .40), w(1.62, .80, .66), w(.62, .98, .84), w(-.30, .90, .78), w(-.62, .66, .66)],
           lambda i, k: {1: ('tech', 'kit', 0) if k == 1 else ('tech', 'kit', 0) if k == 5 else 'body' if k == 3 else 'plain', 2: 'panel' if k in (1, 5) else 'vent' if k == 3 else 'plain'}.get(i, 'edge' if k in (2, 3, 4) else 'plain'), ('port', 'dark'))
    g.box((-.13, -.10, Z + .78), (.13, 1.10, Z + 1.02), 'plain', 'line', 'orb', 'vent', None); g.quad((-.13, -.105, Z + .78), (.13, -.105, Z + .78), (.13, -.105, Z + 1.02), (-.13, -.105, Z + 1.02), 'orb', 'glow')
    g.loft([(1.15, [(1.28, Z - .62), (1.28, Z - .30), (.86, Z - .10), (.86, Z - .44)]), (.35, [(1.34, Z - .62), (1.34, Z - .30), (.90, Z - .06), (.90, Z - .44)])], lambda i, k: 'rib' if k == 1 else 'plain', (None, None))    # the belt's cover
    d = Part('drum', (1.44, .70, Z - .50), 'gun'); d.tube((1.02, .70, Z - .50), (1, 0, 0), [(0, .50, 'edge'), (.10, .66, 'accent', .06, .30), (.42, .66, 'rib', .1, .3), (.62, .66, 'accent', .40, .64), (.80, .50, 'dark')], 8, ('dark', 'hub'))
    b = Part('barrels', (0, -.55, Z), 'gun')
    b.tube((0, -.55, Z), F, [(0, .60, 'rib', 0, .20), (.34, .60, 'accent', .06, .30), (.62, .52, 'dark')], 8, (None, 'dark')); b.tube((0, -.55, Z), F, [(.6, .13, 'rubber'), (2.35, .13, 'dark')], 4, (None, 'dark'))
    for k in range(6):
        a = k * pi / 3; q = (.35 * cos(a), -.55, Z + .35 * sin(a)); b.tube(q, F, [(.5, .125, 'gun', .70, 1), (2.70, .125, 'dark'), (2.70, .165, 'shroud', .78, .98), (3.10, .165, 'dark')], 4, (None, 'port'))
    b.tube((0, -.55, Z), F, [(1.30, .55, 'accent', .36, .52), (1.52, .55, 'dark')], 8, ('dark', 'hub'))
    S = [((.98 if k % 2 else .66) * cos(k * pi / 10 + (.13 if k % 2 else 0)), (.98 if k % 2 else .66) * sin(k * pi / 10 + (.13 if k % 2 else 0))) for k in range(20)]                      # the buzzsaw
    for s in (1, -1):
        for k in range(20):
            p, q = S[k], S[(k + 1) % 20]; c = (0, -2.98 - s * .13, Z); P = [c, (p[0], -2.98, Z + p[1]), (q[0], -2.98, Z + q[1])]; b.face(P[::s], [(248, 200)] * 3, 'chrome')
    rig, _ = build('minigun', [base, g, d, b], [('muzzle', (0, -3.75, Z), 'gun')], (255, 138, 16))
    clip(rig, 'equip', {'base': {'move': rise()}, 'gun': {'turn': [(0, 62, 0, 0), (8, 62, 0, 0), (14, -5, 0, 0), (17, 0, 0, 0)]}, 'barrels': {'move': [(0, 0, -2.0, 0), (10, 0, -2.0, 0), (17, 0, .10, 0), (19, 0, 0, 0)], 'turn': [(0, 0, 0, 0), (15, 0, 0, 0), (26, 0, 300, 0)]}, 'drum': {'turn': [(0, 0, 0, 0), (15, 0, 0, 0), (24, 90, 0, 0)]}})
    shake = [(0, 0, 0, 0)] + [(f, 0, -.20 if f % 2 else -.04, 0) for f in range(1, 14)] + [(17, 0, 0, 0), (19, 0, 0, 0)]
    clip(rig, 'fire', {'gun': {'move': shake, 'turn': [(0, 0, 0, 0), (3, 3, 0, 0), (13, 2.4, 0, 0), (17, 0, 0, 0)]}, 'barrels': {'turn': [(0, 0, 0, 0), (14, 0, 600, 0), (19, 0, 720, 0)]}, 'drum': {'turn': [(0, 0, 0, 0), (15, 180, 0, 0)]}})
    clip(rig, 'stow', {'base': {'move': sink()}, 'gun': {'turn': [(0, 0, 0, 0), (2, 0, 0, 0), (7, 62, 0, 0), (12, 62, 0, 0)]}, 'barrels': {'move': [(0, 0, 0, 0), (4, 0, -2.0, 0), (12, 0, -2.0, 0)]}})
    save(rig, OUT, 'minigun')


def rockets():
    Z = 1.98; R = .68; base = neck()
    c = Part('cradle', (0, .55, 1.15), 'base'); w = lambda y, a, b, z: (y, octo(a, b, 0, z))
    c.loft([w(1.72, .52, .56, Z), w(1.40, .98, .98, Z), w(.98, 1.06, 1.04, Z), w(.72, .92, .92, Z)], lambda i, k: 'body' if i == 1 and k in (1, 3, 5) else 'edge' if i == 0 and k in (2, 3, 4) else 'plain', ('port', 'dark'))
    c.tube((0, 1.66, Z), (0, 1, 0), [(0, .28, 'light', 0, 1, 'chrome'), (.50, .46, None), (.50, .40, 'warm', 0, 1), (.05, .20, 'light', 0, 1, 'glow'), (.04, .0, 'light')], 8)                                                 # the blast's way out
    c.loft([w(1.10, .50, .24, .98), w(-1.20, .40, .15, 1.04)], lambda i, k: 'tech' if k in (1, 5) else 'plain', (None, 'vent'))                                                                                              # a tongue under the tubes
    for s in (1, -1):
        c.bar([(s * .98, .80, Z - .10), (s * 1.20, .20, Z - .16), (s * 1.16, -1.10, Z - .16)], .075, 'light', 4, 'chrome')
        c.box((min(s * 1.02, s * 1.28), -1.32, Z - .40), (max(s * 1.02, s * 1.28), -.92, Z + .10), 'panel', 'plain', 'plain', 'plain')
    c.box((-1.52, .52, Z + .30), (-1.02, 1.12, Z + .72), 'plain', 'body', 'orb', 'vent'); c.quad((-1.48, .515, Z + .33), (-1.06, .515, Z + .33), (-1.06, .515, Z + .69), (-1.48, .515, Z + .69), 'orb', 'glow')                      # its eye
    d = Part('drum', (0, .2, Z), 'cradle'); d.tube((0, .72, Z), F, [(0, .30, 'rib', 0, .8), (2.20, .24, 'light', 0, 1, 'chrome'), (2.44, 0, 'light')], 6)
    for k in range(5):
        a = pi / 2 + k * 2 * pi / 5; q = (R * cos(a), .76, Z + R * sin(a))
        d.tube(q, F, [(0, .37, 'gun', .02, .30), (1.70, .37, 'accent', .06, .30), (2.02, .37, 'gun', .30, .46), (2.24, .42, 'edge'), (2.24, .32, 'dark'), (1.70, .32, None)], 6)
        d.tube(q, F, [(1.55, .32, 'dark'), (1.86, .27, 'panel', 0, .8), (2.40, .05, 'pale'), (2.46, 0, 'pale')], 6)
    r = Part('rocket'); r.tube((0, 0, 0), F, [(-2.40, .30, 'light', 0, 1, 'glow'), (-2.2, .40, 'gun', .3, .46), (-1.7, .48, 'bright', .16, .46), (.90, .50, 'accent', .06, .30), (1.55, .44, 'panel', 0, .8), (2.55, .05, 'pale'), (2.62, 0, 'pale')], 8, ('light', None))
    for k in range(4):
        a = k * pi / 2 + pi / 4; u = Vector((cos(a), 0, sin(a))); t = Vector((-sin(a), 0, cos(a))) * .04; P = [u * .42 + Vector((0, .6, 0)), u * .42 + Vector((0, 2.1, 0)), u * 1.25 + Vector((0, 2.75, 0)), u * 1.25 + Vector((0, 2.05, 0))]
        r.quad(*[p + t for p in P], 'panel'); r.quad(*[p - t for p in P[::-1]], 'panel')
    rig, _ = build('rockets', [base, c, d, r], [('muzzle', (0, -1.9, Z + R), 'cradle')], (222, 28, 16), rig_parts=['base', 'cradle', 'drum'])
    clip(rig, 'equip', {'base': {'move': rise()}, 'cradle': {'turn': [(0, -52, 0, 0), (8, -52, 0, 0), (15, 5, 0, 0), (18, 0, 0, 0)]}, 'drum': {'move': [(0, 0, -1.25, 0), (12, 0, -1.25, 0), (18, 0, .08, 0), (20, 0, 0, 0)], 'turn': [(0, 0, 0, 0), (16, 0, 0, 0), (24, 0, 144, 0)]}})
    clip(rig, 'fire', {'base': {'move': [(0, 0, 0, 0), (2, 0, 0, -.10), (7, 0, 0, 0)]}, 'cradle': {'turn': [(0, 0, 0, 0), (2, 10, 0, 0), (5, 8, 0, 0), (12, -2, 0, 0), (15, 0, 0, 0)], 'move': [(0, 0, 0, 0), (2, 0, -.40, 0), (11, 0, .03, 0), (14, 0, 0, 0)]},
                          'drum': {'turn': [(0, 0, 0, 0), (17, 0, 0, 0), (19, 0, -8, 0), (26, 0, 78, 0), (29, 0, 72, 0), (48, 0, 72, 0)]}})
    clip(rig, 'stow', {'base': {'move': sink()}, 'cradle': {'turn': [(0, 0, 0, 0), (2, 0, 0, 0), (8, -52, 0, 0), (12, -52, 0, 0)]}, 'drum': {'move': [(0, 0, 0, 0), (5, 0, -1.25, 0), (12, 0, -1.25, 0)]}})
    save(rig, OUT, 'rockets')


def bomb(p, at, r, up=(0, 0, 1), n=8):
    u = Vector(up).normalized(); p.tube(Vector(at) - u * r, u, [(0, r * .45, 'rubber', 0, .1), (r * .55, r * .92, 'rib', .1, .3), (r * .84, r, 'light', 0, 1, 'glow'), (r * 1.16, r, 'rib', .5, .7), (r * 1.5, r * .90, 'edge'), (r * 2.0, r * .45, 'hub')], n, ('dark', 'hub'))


def mortar():
    el = math.radians(40); D = Vector((0, -cos(el), sin(el))); P = Vector((0, .30, 1.70)); at = lambda t, x=0, h=0: tuple(P + D * t + Vector((x, 0, 0)) + Vector((0, sin(el), cos(el))) * h); base = neck(.98, 1.16, .92)
    for s in (1, -1):
        I = lambda x, k=1.0: [(1.00 * k, .74), (-.62 * k, .74), (-.42 * k + .10, 1.62), (.02, 2.06), (.56, 2.06), (.74, 1.66)]
        a, b = s * .82, s * 1.12; Q = lambda x: [(x, y, z) for y, z in I(x)]; q, r = Q(b), Q(a); base.flat(q if s < 0 else q[::-1], 'body'); base.flat(r[::-1] if s < 0 else r, 'plain')
        for k in range(6):
            j = (k + 1) % 6; f = [q[k], q[j], r[j], r[k]]; base.quad(*(f if s > 0 else f[::-1]), 'edge' if k in (2, 3) else 'plain')
        base.tube((s * 1.10, *P[1:]), (s, 0, 0), [(0, .36, 'edge'), (.12, .30, 'dark')], 8, (None, 'hub'))
    c = Part('cradle', tuple(P), 'base'); c.tube(tuple(P), D, [(-.40, .88, 'rib', .1, .4), (.24, .88, 'dark')], 10, ('dark', 'dark')); c.box((-.84, P.y - .16, P.z - .16), (.84, P.y + .16, P.z + .16), 'dark')
    for s in (1, -1):
        c.tube(at(-.9, s * .58, .62), D, [(0, .13, 'rubber', 0, .4), (1.10, .13, 'dark')], 5, ('dark', 'dark')); c.tube(at(.1, s * .58, .62), D, [(0, .075, 'light', 0, 1, 'chrome'), (1.55, .075, 'light')], 4)
    t = Part('tube', tuple(P), 'cradle')
    t.tube(tuple(P), D, [(-1.45, .34, 'edge'), (-1.20, .66, 'gun', .32, .46), (-.72, .76, 'accent', .36, .64), (-.30, .72, 'shroud', 0, .5), (1.12, .72, 'accent', .06, .30), (1.52, .78, 'light', 0, 1, 'chrome'), (1.98, .98, 'light', 0, 1, 'chrome'), (2.04, .82, 'dark'), (1.10, .64, None)], 10, ('hub', None))
    bomb(t, at(1.50), .56, D)
    h = Part('hopper', (0, 1.1, 2.2), 'cradle'); H = lambda k: Vector((0, .98 + k * .66, 2.50 + k * .30))
    for s in (1, -1):
        h.bar([(s * .52, .46, 2.02), (s * .52, 1.0, 2.22), (s * .52, 2.62, 2.96)], [.10, .12, .12], 'bright', 4)
    h.loft([(2.66, [(.44, 2.66), (.44, 2.84), (-.44, 2.84), (-.44, 2.66)]), (.50, [(.44, 1.70), (.44, 1.88), (-.44, 1.88), (-.44, 1.70)])], lambda i, k: 'vent' if k == 1 else 'plain', ('panel', None)); h.box((-.62, 2.50, 2.60), (.62, 2.72, 3.36), 'panel', 'edge', 'dark', 'vent')
    b = Part('bombs', (0, 1.1, 2.4), 'hopper')
    for k in range(3): bomb(b, H(k), .40, (0, -.41, .91), 6)
    o = Part('grenade'); bomb(o, (0, 0, 0), .95)
    rig, _ = build('mortar', [base, c, t, h, b, o], [('muzzle', at(2.1), 'cradle')], (60, 200, 50), (90, 255, 70), rig_parts=['base', 'cradle', 'tube', 'hopper', 'bombs']); st = (0, -.66, .30)
    clip(rig, 'equip', {'base': {'move': rise()}, 'cradle': {'turn': [(0, 46, 0, 0), (8, 46, 0, 0), (15, -5, 0, 0), (18, 0, 0, 0)]}, 'tube': {'move': [(0, 0, -.90, -.76), (11, 0, -.90, -.76), (17, 0, .07, .06), (19, 0, 0, 0)]}, 'bombs': {'move': [(0, *st), (16, *st), (21, 0, .05, -.03), (24, 0, 0, 0)]}})
    clip(rig, 'fire', {'base': {'move': [(0, 0, 0, 0), (2, 0, 0, -.16), (8, 0, 0, .03), (11, 0, 0, 0)]}, 'cradle': {'turn': [(0, 0, 0, 0), (2, 8, 0, 0), (9, -2.5, 0, 0), (13, 0, 0, 0)]}, 'tube': {'move': [(0, 0, 0, 0), (2, 0, -.70, -.59), (4, 0, -.72, -.60), (15, 0, .04, .03), (18, 0, 0, 0)]},
                          'bombs': {'move': [(0, 0, 0, 0), (16, 0, 0, 0), (17, *st), (24, 0, .05, -.025), (27, 0, 0, 0), (33, 0, 0, 0)]}})
    clip(rig, 'stow', {'base': {'move': sink()}, 'cradle': {'turn': [(0, 0, 0, 0), (2, 0, 0, 0), (8, 46, 0, 0), (12, 46, 0, 0)]}, 'tube': {'move': [(0, 0, 0, 0), (5, 0, -.90, -.76), (12, 0, -.90, -.76)]}})
    save(rig, OUT, 'mortar')


def mine(p, at, r, up=(0, 0, 1), n=8):
    u = Vector(up).normalized(); p.tube(at, u, [(0, r * .80, 'rubber', 0, .1), (r * .12, r, 'accent', .06, .30), (r * .28, r, 'edge'), (r * .44, r * .62, 'hub'), (r * .44, r * .30, 'light', 0, 1, 'glow'), (r * .64, r * .22, 'light', 0, 1, 'glow')], n, ('dark', ('orb', 'glow')))


def mine_layer():
    sl = math.radians(21); K = .84; up = Vector((0, sin(sl), cos(sl))); S = lambda k: Vector((0, -.56 + k * 1.05, 2.02 - k * 1.05 * math.tan(sl))); base = neck(.92, 1.06, .72)
    w = lambda y, a, z0, z1: (y, [(a - .22, z0), (a, z0 + .2), (a, z1 - .16), (a - .20, z1), (.20 - a, z1), (-a, z1 - .16), (-a, z0 + .2), (.22 - a, z0)])
    base.loft([w(2.05, 1.02, .74, 1.10), w(1.70, 1.10, .60, 1.24), w(-.86, 1.10, .56, 1.98), w(-1.22, 1.10, .58, 2.40), w(-1.72, 1.00, .70, 2.34), w(-1.96, .78, .90, 2.02)],
              lambda i, k: {1: 'body' if k in (1, 5) else 'vent' if k == 3 else 'plain', 3: 'tech' if k in (1, 5) else 'body' if k == 3 else 'plain', 2: 'plain'}.get(i, 'edge' if k in (2, 3, 4) else 'plain'), ('dark', 'vent'))
    base.box((-.62, -2.02, 1.02), (.62, -1.94, 1.86), 'plain', 'plain', 'vent', 'dark'); base.quad((-.50, -2.025, 1.08), (.50, -2.025, 1.08), (.50, -2.025, 1.30), (-.50, -2.025, 1.30), 'light', 'glow')
    for s in (1, -1):
        base.bar([(s * 1.02, -.98, 2.46), (s * 1.12, -.70, 2.34), (s * 1.12, 1.62, 1.44), (s * 1.02, 2.12, 1.02)], .075, 'light', 4, 'chrome'); base.quad(*[(s * 1.112, y, z) for y, z in (((1.46, .78), (.30, .78), (.30, 1.10), (1.46, 1.10)) if s < 0 else ((.30, .78), (1.46, .78), (1.46, 1.10), (.30, 1.10)))], 'stripe')
    be = Part('beacon', (0, -1.44, 2.38), 'base'); be.tube((0, -1.44, 2.36), (0, 0, 1), [(0, .30, 'gun', .3, .46), (.10, .24, 'light', 0, 1, 'glow'), (.40, .24, 'light', 0, 1, 'chrome'), (.52, .12, 'light')], 6, (None, ('pale', 'chrome'))); be.box((-.27, -1.52, 2.46), (-.02, -1.36, 2.78), 'dark')
    ga = Part('gate', (0, 2.02, 1.12), 'base'); ga.box((-.90, 2.02, .56), (.90, 2.12, 1.14), 'dark', 'edge', 'dark', 'stripe')
    M = [Part('mine%d' % k, tuple(S(2 - k)), 'base') for k in range(3)]; [mine(m, tuple(S(2 - k)), K * .72, up) for k, m in enumerate(M)]
    own = Part('mine'); mine(own, (0, 0, 0), 1.9, n=10)
    rig, _ = build('mine-layer', [base, be, ga] + M + [own], [('muzzle', (0, 2.6, .5), 'base')], (140, 60, 250), (255, 50, 40), rig_parts=['base', 'beacon', 'gate', 'mine0', 'mine1', 'mine2'])
    G = lambda a, b: tuple(-c if i == 1 else c for i, c in enumerate(S(b) - S(a))); step = G(1, 2); gone = (0, -1.05, -.75); top = G(2, 0); hid = (top[0], top[1] + .62, top[2] - .55)
    clip(rig, 'equip', {'base': {'move': [(0, 0, 0, -2.9), (8, 0, 0, .12), (11, 0, 0, 0)]}, 'beacon': {'move': [(0, 0, 0, -.6), (10, 0, 0, -.6), (14, 0, 0, 0)], 'turn': [(0, 0, 0, 0), (24, 0, 0, 360)]}, 'gate': {'turn': [(0, 0, 0, 0), (10, 0, 0, 0), (14, 60, 0, 0), (19, -4, 0, 0), (22, 0, 0, 0)]}})
    clip(rig, 'fire', {'gate': {'turn': [(0, 0, 0, 0), (2, 80, 0, 0), (6, 84, 0, 0), (11, -5, 0, 0), (14, 0, 0, 0)]}, 'beacon': {'turn': [(0, 0, 0, 0), (24, 0, 0, 360)]}, 'base': {'move': [(0, 0, 0, 0), (3, 0, .06, .08), (7, 0, 0, -.03), (10, 0, 0, 0)]},
                          'mine0': {'move': [(0, 0, 0, 0), (3, *gone), (4, *hid), (12, *hid), (18, *top), (24, *top)]}, 'mine1': {'move': [(0, 0, 0, 0), (5, 0, 0, 0), (11, *[c * 1.05 for c in step]), (13, *step), (24, *step)]}, 'mine2': {'move': [(0, 0, 0, 0), (7, 0, 0, 0), (13, *[c * 1.05 for c in step]), (15, *step), (24, *step)]}})
    clip(rig, 'stow', {'base': {'move': [(0, 0, 0, 0), (3, 0, 0, .10), (11, 0, 0, -2.9), (12, 0, 0, -2.9)]}, 'beacon': {'move': [(0, 0, 0, 0), (4, 0, 0, -.6), (12, 0, 0, -.6)]}})
    save(rig, OUT, 'mine-layer')


def pulse():
    Z = 1.78; base = neck(.80, .98); g = Part('gun', (0, .45, 1.45), 'base'); w = lambda y, a, b, z=Z: (y, octo(a, b, 0, z))
    g.loft([w(1.86, .40, .40), w(1.52, .76, .72), w(.70, .96, .92), w(-.10, .84, .82), w(-.44, .56, .56)], lambda i, k: {1: 'body' if k in (1, 3, 5) else 'plain', 2: 'line' if k in (1, 5) else 'tech' if k == 3 else 'plain'}.get(i, 'edge' if k in (2, 3, 4) else 'plain'), (('orb', 'glow'), 'port'))
    for s in (1, -1):
        for y in (.98, .30):
            g.quad(*[(s * (.972 - abs(y - .64) * .06 + (.02)), a, b) for a, b in (((y + .16, Z - .22), (y - .16, Z - .22), (y - .16, Z + .22), (y + .16, Z + .22)) if s < 0 else ((y - .16, Z - .22), (y + .16, Z - .22), (y + .16, Z + .22), (y - .16, Z + .22)))], 'light', 'glow')
        g.bar([(s * .86, 1.20, Z + .30), (s * 1.36, 1.50, Z + .52), (s * 1.50, 2.10, Z + .60)], [.20, .13, .03], 'panel', 4, 'kit', .35)                                                                                 # fins
    g.tube((0, -.40, Z), F, [(0, .17, 'light', 0, 1, 'glow'), (1.95, .15, 'light', 0, 1, 'glow'), (2.35, 0, 'light')], 6)                                                                                                     # the core
    C = []
    for k in range(3):
        y = -.80 - k * .54; r = .56 - k * .06; c = Part('coil%d' % k, (0, y, Z), 'gun'); c.tube((0, y, Z), F, [(-.13, .22, 'dark'), (-.13, r, 'accent' if k == 1 else 'rubber', .1, .28), (.13, r, 'dark'), (.13, .22, 'light', 0, 1, 'glow'), (-.13, .22, 'dark')], 8); C.append(c)
    J = []
    for k in range(3):                                                                                                                                                                                                     # three prongs, as the Magnet Mine's
        a = pi / 2 + k * 2 * pi / 3; u = Vector((cos(a), 0, sin(a))); sd = (-sin(a), 0, cos(a)); q = lambda y, r: tuple(u * r + Vector((0, y, Z))); p = Part('prong%d' % k, q(-.05, .74), 'gun')
        p.bar([q(.25, .80), q(-.35, .92), q(-1.45, 1.00), q(-2.45, .74), q(-3.05, .30)], [.17, .16, .13, .11, .03], 'light', 4, 'chrome', 1.0, sd); p.bar([q(.42, .74), q(-.20, .90), q(-.72, .98)], [.24, .25, .16], 'panel', 4, 'kit', 1.1, sd); J.append(p)
    b = Part('bolt'); b.tube((0, 0, 0), F, [(-2.8, 0, 'light', 0, 1, 'glow'), (-1.6, .34, 'light', 0, 1, 'glow'), (1.6, .34, 'light', 0, 1, 'glow'), (2.8, 0, 'light')], 6)
    rig, _ = build('pulse', [base, g] + C + J + [b], [('muzzle', (0, -3.1, Z), 'gun')], (24, 120, 235), (40, 205, 255), rig_parts=['base', 'gun'] + ['coil%d' % k for k in range(3)] + ['prong%d' % k for k in range(3)])
    def open_(k, deg):                                                     # a prong away from the middle, in its bone's axes (x to the right, y forward, z up)
        a = pi / 2 + k * 2 * pi / 3; return (deg * sin(a), 0, -deg * cos(a))
    zero = (0, 0, 0); two = lambda v, d=0: [(0, 0, 0, 0), (1 + d, *v), (3 + d, 0, 0, 0), (4 + d, 0, 0, 0), (5 + d, *v), (9 + d, 0, 0, 0)] + ([(15, 0, 0, 0)] if d == 0 else [])
    clip(rig, 'equip', {'base': {'move': rise()}, 'gun': {'turn': [(0, 64, 0, 0), (8, 64, 0, 0), (14, -5, 0, 0), (17, 0, 0, 0)]}, **{'coil%d' % k: {'move': [(0, 0, -.54 * (k + 1), 0), (12 + k * 2, 0, -.54 * (k + 1), 0), (16 + k * 2, 0, .05, 0), (18 + k * 2, 0, 0, 0)]} for k in range(3)},
                           **{'prong%d' % k: {'move': [(0, 0, -1.7, 0), (10, 0, -1.7, 0), (16, 0, .06, 0), (18, 0, 0, 0)], 'turn': [(0, *open_(k, -9)), (14, *open_(k, -9)), (19, *open_(k, 12)), (23, *zero)]} for k in range(3)}})
    clip(rig, 'fire', {'gun': {'move': two((0, -.30, 0)), 'turn': two((3.6, 0, 0))}, **{'coil%d' % k: {'move': two((0, -.30 + .04 * k, 0), 2 - k)} for k in range(3)}, **{'prong%d' % k: {'turn': two(open_(k, 13))} for k in range(3)}})
    clip(rig, 'stow', {'base': {'move': sink()}, 'gun': {'turn': [(0, 0, 0, 0), (2, 0, 0, 0), (8, 64, 0, 0), (12, 64, 0, 0)]}, **{'coil%d' % k: {'move': [(0, 0, 0, 0), (4, 0, -.54 * (k + 1), 0), (12, 0, -.54 * (k + 1), 0)]} for k in range(3)}, **{'prong%d' % k: {'move': [(0, 0, 0, 0), (5, 0, -1.7, 0), (12, 0, -1.7, 0)]} for k in range(3)}})
    save(rig, OUT, 'pulse')


def scattergun():
    Z = 1.80; X = .42; base = neck()
    g = Part('gun', (0, .55, 1.45), 'base'); w = lambda y, a, b, z=Z: (y, octo(a, b, 0, z))
    g.loft([w(1.90, .60, .42), w(1.62, .96, .62), w(.70, 1.06, .72), w(-.72, 1.00, .66), w(-1.02, .86, .54)], lambda i, k: {1: 'tech' if k in (1, 5) else 'body' if k == 3 else 'plain', 2: 'panel' if k in (1, 5) else 'body' if k == 3 else 'plain'}.get(i, 'edge' if k in (2, 3, 4) else 'plain'), ('vent', 'dark'))
    g.quad(*[(x, 1.905, z) for x, z in ((.40, Z - .10), (-.40, Z - .10), (-.40, Z + .08), (.40, Z + .08))], 'light', 'glow'); g.box((-.12, -.95, Z + .60), (.12, -.10, Z + .84), 'plain', 'line', 'orb', 'dark', None)
    b = Part('barrels', (0, -1.0, Z), 'gun')
    for s in (1, -1):
        b.tube((s * X, -.80, Z), F, [(0, .30, 'gun', .02, .30), (.75, .30, 'accent', .36, .64), (1.10, .30, 'shroud', .75, .98), (1.62, .32, 'light', 0, 1, 'chrome'), (2.02, .47, 'light', 0, 1, 'chrome'), (2.34, .50, 'dark'), (2.34, .40, 'warm', 0, 1), (1.70, .22, 'light', 0, 1, 'glow'), (1.68, 0, 'light')], 8)
    b.box((-.80, -2.16, Z - .17), (.80, -1.92, Z + .17), 'panel', 'edge', 'dark', 'dark')
    p = Part('pump', (0, -1.6, 1.30), 'gun'); p.loft([(-1.30, octo(.54, .22, 0, 1.30)), (-2.30, octo(.54, .22, 0, 1.30))], lambda i, k: 'rib' if k in (1, 5) else 'panel' if k in (0, 7, 6) else 'plain', ('dark', 'vent'))
    for s in (1, -1): p.tube((s * .30, -1.30, 1.30), (0, 1, 0), [(0, .07, 'light', 0, 1, 'chrome'), (.80, .07, 'light')], 4)
    DR = (0, .52, 2.72); d = Part('drum', DR, 'gun'); d.tube(DR, (0, 1, 0), [(-.50, .30, 'edge'), (-.42, .56, 'rib', .1, .3), (.42, .56, 'edge'), (.50, .30, 'dark')], 8, ('hub', 'hub'))
    for k in range(6):                                                                                                     # shells, where the player sees them
        a = pi / 6 + k * pi / 3; d.tube((DR[0] + .50 * cos(a), DR[1], DR[2] + .50 * sin(a)), (0, 1, 0), [(-.58, .17, 'accent', .06, .30), (.36, .17, 'bright', .8, .86), (.40, .19, 'bright', .16, .4), (.60, .19, 'pale')], 5, ('panel', 'hub'))
    sh = Part('shell'); sh.tube((0, 0, 0), (0, 1, 0), [(-.42, .20, 'accent', .06, .30), (.18, .20, 'bright', .16, .4), (.40, .23, 'pale')], 6, ('panel', 'hub'))
    pe = Part('pellet'); pe.tube((0, 0, 0), F, [(-1.15, 0, 'light', 0, 1, 'glow'), (.05, .13, 'light', 0, 1, 'glow'), (.34, 0, 'light')], 5)
    rig, _ = build('scattergun', [base, g, b, p, d, pe, sh], [('muzzle', (0, -3.15, Z), 'barrels'), ('eject', (-1.06, .1, Z), 'gun')], (214, 40, 18), (255, 150, 40), rig_parts=['base', 'gun', 'barrels', 'pump', 'drum'])
    clip(rig, 'equip', {'base': {'move': rise()}, 'gun': {'turn': [(0, 62, 0, 0), (7, 62, 0, 0), (12, -6, 0, 0), (14, 0, 0, 0), (17, -2.5, 0, 0), (22, 0, 0, 0)]}, 'barrels': {'move': [(0, 0, -1.25, 0), (8, 0, -1.25, 0), (13, 0, .12, 0), (15, 0, 0, 0)]},
                           'pump': {'move': [(0, 0, -.55, 0), (13, 0, -.55, 0), (15, 0, -.60, 0), (18, 0, .06, 0), (20, 0, 0, 0)]}, 'drum': {'turn': [(0, 0, 0, 0), (12, 0, 0, 0), (20, 0, 60, 0)]}})
    # a shot: it kicks up and back, the pump goes back (the shell comes out at frame 12) and forward, the drum steps on
    clip(rig, 'fire', {'base': {'move': [(0, 0, 0, 0), (2, 0, 0, -.06), (6, 0, 0, 0)]}, 'gun': {'turn': [(0, 0, 0, 0), (2, 15, 0, 0), (4, 12, 0, 0), (9, -2, 0, 0), (12, 3, 0, 0), (17, -2, 0, 0), (20, 0, 0, 0), (24, 0, 0, 0)], 'move': [(0, 0, 0, 0), (2, 0, -.42, 0), (8, 0, .04, 0), (10, 0, 0, 0)]},
                          'barrels': {'move': [(0, 0, 0, 0), (1, 0, -.55, 0), (3, 0, -.60, 0), (8, 0, .05, 0), (10, 0, 0, 0)]}, 'pump': {'move': [(0, 0, 0, 0), (8, 0, 0, 0), (12, 0, -.62, 0), (13, 0, -.62, 0), (17, 0, .06, 0), (19, 0, 0, 0)]}, 'drum': {'turn': [(0, 0, 0, 0), (12, 0, 0, 0), (17, 0, 66, 0), (20, 0, 60, 0)]}})
    clip(rig, 'stow', {'base': {'move': sink()}, 'gun': {'turn': [(0, 0, 0, 0), (2, 0, 0, 0), (8, 62, 0, 0), (12, 62, 0, 0)]}, 'barrels': {'move': [(0, 0, 0, 0), (4, 0, -1.25, 0), (12, 0, -1.25, 0)]}, 'pump': {'move': [(0, 0, 0, 0), (5, 0, -.55, 0), (12, 0, -.55, 0)]}})
    save(rig, OUT, 'scattergun')


ALL = {'scattergun': scattergun, 'minigun': minigun, 'rockets': rockets, 'mortar': mortar, 'mine-layer': mine_layer, 'pulse': pulse}
for n in (A[1:] or ALL):
    start(); ALL[n]()
