"""The gadgets' flat pictures: a HUD icon each, and the soft shapes their effects are made of. (needs numpy, Pillow)"""
import math, os, sys
import numpy as np
from PIL import Image, ImageDraw
OUT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../assets/gadgets'))


def glow(name, a):
    a = np.clip(a, 0, 1); v = (a * 255).astype('uint8')
    Image.fromarray(np.dstack([v, v, v, v]), 'RGBA').save(f'{OUT}/fx/{name}.png')


n = 64; y, x = np.mgrid[0:n, 0:n]; x = (x + .5) / n * 2 - 1; y = (y + .5) / n * 2 - 1; r = np.hypot(x, y); th = np.arctan2(y, x); edge = np.clip((1 - r) / .15, 0, 1)
rays = sum(np.clip(1 - np.abs(np.angle(np.exp(1j * (th - a)))) / w, 0, 1) ** 1.5 * np.clip(1 - r / l, 0, 1) for a, w, l in
           ((.10, .20, 1.0), (.95, .16, .72), (1.72, .19, .95), (2.62, .15, .70), (-2.95, .20, 1.0), (-2.2, .15, .74), (-1.42, .19, .92), (-.62, .16, .70)))
glow('flash', (np.exp(-(r / .26) ** 2) * 1.3 + rays * 1.1 + .25 * np.exp(-(r / .55) ** 2)) * edge)
glow('spark', (np.exp(-(r / .22) ** 2) * 1.4 + .35 * np.exp(-(r / .5) ** 2)) * edge)
rng = np.random.default_rng(3); a = np.zeros((n, n))
for _ in range(26):
    q, d, s = rng.uniform(0, 2 * math.pi), rng.uniform(0, .48), rng.uniform(.16, .34)
    a += rng.uniform(.18, .42) * np.exp(-(((x - d * math.cos(q)) ** 2 + (y - d * math.sin(q)) ** 2) / s ** 2))
glow('smoke', a / a.max() * .9 * np.clip((1 - r) / .35, 0, 1))

# the gadgets' symbols, as the game draws its own: one flat colour on a black disc. The icon for the race, and larger
# for the gadget select.
S = 8


class Symbol:
    """drawn in 64ths, from the middle: right and down"""
    def __init__(self):
        self.im = Image.new('L', (128 * S, 128 * S)); self.d = ImageDraw.Draw(self.im)

    def at(self, x, y):
        return ((x + 32) * 2 * S, (y + 32) * 2 * S)

    def poly(self, *q, cut=False, turn=0.0, to=(0.0, 0.0)):
        c, s = math.cos(math.radians(turn)), math.sin(math.radians(turn))
        self.d.polygon([self.at(a * c - b * s + to[0], a * s + b * c + to[1]) for a, b in q], fill=0 if cut else 255)

    def dot(self, x, y, r, cut=False):
        self.d.ellipse([self.at(x - r, y - r), self.at(x + r, y + r)], fill=0 if cut else 255)

    def save(self, key, rgb):
        for n, name in ((64, '-icon'), (128, '')):
            sym = np.asarray(self.im.resize((n, n), Image.LANCZOS)).astype(float)[..., None] / 255
            y, x = np.mgrid[0:n, 0:n]; disc = np.clip((27.2 - np.hypot(x + .5 - n / 2, y + .5 - n / 2) * 64 / n) * n / 64 + .5, 0, 1)
            Image.fromarray(np.dstack([sym * np.array(rgb, float), disc * 255]).round().astype('uint8'), 'RGBA').save(f'{OUT}/{key}{name}.png', optimize=True)


def ring(q, r, a0=0.0):
    return [(r * math.cos(a0 + 2 * math.pi * i / q), r * math.sin(a0 + 2 * math.pi * i / q)) for i in range(q)]


# two barrels and what comes out of them
g = Symbol()
for s in (-1, 1):
    c = s * 4.6
    g.poly((c - 3.4, 18), (c + 3.4, 18), (c + 3.4, 8), (c + 4.0, 3.5), (c - 4.0, 3.5), (c - 3.4, 8))
g.poly((-9.5, 10.5), (9.5, 10.5), (9.5, 14), (-9.5, 14))
for deg, rad, z in ((-44, 21, 2.7), (-15, 22.5, 3.0), (15, 22.5, 3.0), (44, 21, 2.7), (-29, 12.5, 2.2), (0, 13, 2.4), (29, 12.5, 2.2)):
    g.poly((0, -1.5 * z), (.85 * z, 0), (0, 1.5 * z), (-.85 * z, 0), turn=deg, to=(rad * math.sin(math.radians(deg)), 4 - rad * math.cos(math.radians(deg))))
g.save('scattergun', (255, 128, 0))

# six barrels from the front
g = Symbol(); g.dot(0, 0, 21); g.dot(0, 0, 18, cut=True)
for x, y in ring(6, 11.6, math.pi / 6):
    g.dot(x, y, 5.0); g.dot(x, y, 2.3, cut=True)
g.dot(0, 0, 4.4)
g.save('minigun', (255, 222, 0))

# a rocket on its way
g = Symbol(); T = dict(turn=45.0, to=(1.18, -1.18))
g.poly((0, -24.78), (4.012, -18.29), (5.664, -10.62), (5.664, 7.08), (-5.664, 7.08), (-5.664, -10.62), (-4.012, -18.29), **T)
for s in (-1, 1):
    g.poly((s * 7.316, -1.77), (s * 13.57, 7.08), (s * 13.57, 12.98), (s * 7.316, 8.26), **T)
g.poly((-4.012, 9.44), (4.012, 9.44), (3.068, 14.16), (0, 24.19), (-3.068, 14.16), **T)
g.poly((-5.664, -11.328), (5.664, -11.328), (5.664, -9.204), (-5.664, -9.204), cut=True, **T)
g.save('rockets', (255, 40, 24))

# a grenade and the hops it came in
g = Symbol(); g.dot(9, 7.5, 9.5); g.dot(6, 4.4, 2.4, cut=True)
g.poly((-3.2, -13), (3.2, -13), (3.2, -7), (-3.2, -7), turn=32, to=(9, 7.5)); g.poly((-1.2, -17), (1.2, -17), (1.2, -12), (-1.2, -12), turn=32, to=(9, 7.5))
for i in range(6):
    a = math.radians(188 + i * 21.5); g.dot(-4.5 + 14.8 * math.cos(a), 11 + 23.5 * math.sin(a), 1.35 + .13 * i)
g.save('mortar', (96, 255, 32))

# a mine from above
g = Symbol()
for k in range(8):
    g.poly((-1.9, -20), (1.9, -20), (1.9, -10), (-1.9, -10), turn=45 * k); g.poly((-3.3, -21.5), (3.3, -21.5), (3.3, -18.3), (-3.3, -18.3), turn=45 * k)
g.dot(0, 0, 14.5); g.dot(0, 0, 10, cut=True); g.dot(0, 0, 7.4)
g.poly((-1.5, -5), (1.5, -5), (1.0, 1.4), (-1.0, 1.4), cut=True); g.dot(0, 3.8, 1.35, cut=True)
g.save('mine-layer', (255, 48, 200))

# two bolts of light, side by side
g = Symbol()
for x, y in ((-3.5, -9.5), (7.5, 5.5)):
    T = dict(turn=45.0, to=(x, y))
    g.poly((0, -14), (3.6, -10.5), (5.0, -5.5), (3.6, 0), (0, 17), (-3.6, 0), (-5.0, -5.5), (-3.6, -10.5), **T)
    g.poly((0, -10), (2.0, -5.8), (0, 2.0), (-2.0, -5.8), cut=True, **T)
g.save('pulse', (40, 232, 255))
