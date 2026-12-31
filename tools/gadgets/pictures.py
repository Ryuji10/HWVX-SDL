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

# the Scattergun's icon, in the flat style of the game's: two barrels and what comes out of them
S = 8; im = Image.new('L', (64 * S, 64 * S)); d = ImageDraw.Draw(im); P = lambda *q: [(a * S, b * S) for a, b in q]
for s in (-1, 1):
    c = 32 + s * 4.9
    d.polygon(P((c - 3.5, 53), (c + 3.5, 53), (c + 3.5, 41), (c + 4.3, 36), (c - 4.3, 36), (c - 3.5, 41)), fill=255)
d.rectangle([(22 * S, 44.5 * S), (42 * S, 48.5 * S)], fill=255)
for deg, rad, z in ((-42, 23, 3.0), (-14, 25.5, 3.3), (14, 25.5, 3.3), (42, 23, 3.0), (-28, 13.5, 2.5), (0, 14.5, 2.7), (28, 13.5, 2.5)):
    a = math.radians(deg - 90); u, v = math.cos(a), math.sin(a); cx, cy = 32 + u * rad, 37 + v * rad
    d.polygon(P((cx + u * z * 1.5, cy + v * z * 1.5), (cx - v * z * .85, cy + u * z * .85), (cx - u * z * 1.5, cy - v * z * 1.5), (cx + v * z * .85, cy - u * z * .85)), fill=255)
a = im.resize((64, 64), Image.LANCZOS); out = Image.new('RGBA', (64, 64), (255, 172, 38, 0)); out.putalpha(a)
px = np.array(out); px[px[..., 3] == 0] = 0; Image.fromarray(px, 'RGBA').save(f'{OUT}/scattergun-icon.png')
