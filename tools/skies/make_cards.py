#!/usr/bin/env python3
"""The level editor's small pictures of the times of day, the moods and the weather (tools/browser/assets/sky): drawn here,
from this repository's own skies (assets/skies) and a made-up town and tunnel. make_cards.py OUTDIR"""
import os
import sys
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
SKIES = os.path.join(HERE, '..', '..', 'assets', 'skies')
W, H, S = 240, 135, 3
HORIZON = 0.70


def sky(name, dim=1.0):
    im = Image.open(os.path.join(SKIES, name + '.jpg')).convert('RGB')
    w, h = im.size
    # the sun in the middle column; from the horizon (the last rows) up
    cw = int(h * 0.80 * W / (H * HORIZON))
    im = im.crop((w // 2 - cw // 2, int(h * 0.14), w // 2 + cw // 2, int(h * 0.94))).resize((W * S, int(H * S * HORIZON)), Image.LANCZOS)
    a = np.asarray(im).astype(float) * dim
    out = np.zeros((H * S, W * S, 3))
    out[:a.shape[0]] = a
    out[a.shape[0]:] = a[-1]
    return out


def town(a, far, near, road, lamps=None, wet=0.0):
    """Two rows of houses and a road to the horizon, over the sky `a`."""
    h, w, _ = a.shape
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(im)
    rng = np.random.default_rng(5)
    y0 = int(h * HORIZON)
    x = -10
    while x < w:
        bw = int(rng.integers(12, 34)) * S // 3 * 2
        mid = abs(x + bw / 2 - w / 2) / (w / 2)
        bh = int((0.05 + 0.20 * rng.random() * (0.3 + mid)) * h)
        d.rectangle([x, y0 - bh, x + bw, y0 + 2], fill=tuple(int(c) for c in far))
        x += bw + int(rng.integers(0, 6))
    d.polygon([(0, y0), (w, y0), (w, h), (0, h)], fill=tuple(int(c * 0.9) for c in near))
    cx = w / 2
    d.polygon([(cx - 6, y0), (cx + 6, y0), (w * 0.86, h), (w * 0.14, h)], fill=tuple(int(c) for c in road))
    for side in (-1, 1):
        x = w if side > 0 else 0
        inner = cx + side * w * 0.27
        for k in range(3):
            q0, q1 = 1 - 0.24 * k, 1 - 0.24 * (k + 1)
            xa, xb = cx + (x - cx) * q0 ** 1.5, cx + (x - cx) * q1 ** 1.5
            top = [0.78, 0.56, 0.66][k] if side < 0 else [0.62, 0.82, 0.50][k]
            ya, yb = y0 - top * h * 0.66 * q0 ** 1.5, y0 - top * h * 0.66 * q1 ** 1.4
            fa, fb = y0 + h * (1 - HORIZON) * 0.62 * q0 ** 1.5, y0 + h * (1 - HORIZON) * 0.62 * q1 ** 1.5
            c = [v * (0.80 + 0.16 * k) for v in near]
            d.polygon([(xa, ya), (xb, yb), (xb, fb), (xa, fa)], fill=tuple(int(v) for v in c))
            if lamps:
                for i in range(1, 5):
                    for j in range(1, 6):
                        if rng.random() < 0.45:
                            u, v = i / 5, j / 7
                            px, py0, py1 = xa + (xb - xa) * u, ya + (yb - ya) * u, fa + (fb - fa) * u
                            py = py0 + (py1 - py0) * v
                            s = 2.4 * S / 3 * (q0 + q1) / 2 + 1
                            d.rectangle([px - s, py - s * 1.3, px + s, py + s * 1.3], fill=lamps)
    for k in range(5):
        q0, q1 = (k + 0.15) / 5, (k + 0.6) / 5
        y1, y2 = y0 + (h - y0) * q0 ** 1.6, y0 + (h - y0) * q1 ** 1.6
        d.polygon([(cx - 0.6 - q0 * 5, y1), (cx + 0.6 + q0 * 5, y1), (cx + 0.6 + q1 * 5, y2), (cx - 0.6 - q1 * 5, y2)], fill=tuple(int(min(c * 1.9 + 14, 255)) for c in road))
    out = np.asarray(im).astype(float)
    if wet:
        flip = a[int(h * 0.1):y0][::-1]
        n = min(h - y0, flip.shape[0])
        m = np.asarray(Image.fromarray((np.linspace(0, 255, w)[None].repeat(n, 0)).astype(np.uint8)))  # (shape only)
        out[y0:y0 + n] = out[y0:y0 + n] * (1 - wet) + flip[:n] * wet * 0.9 + 0 * m[..., None]
    return out


def glow(a, spots):
    h, w, _ = a.shape
    yy, xx = np.mgrid[0:h, 0:w]
    for x, y, r, c in spots:
        d = np.hypot(xx - x * w, yy - y * h) / (r * h)
        a += np.exp(-d * d * 3)[..., None] * np.array(c)
    return a


def tunnel(m):
    """A pipe to drive in, by a mood's colours: top, floor, left, right, glow, lamp (0..1)."""
    h, w = H * S, W * S
    yy, xx = np.mgrid[0:h, 0:w]
    x, y = (xx - w / 2) / (h / 2), (yy - h * 0.46) / (h / 2)
    r = np.maximum(np.hypot(x * 0.92, y), 0.02)
    ang = np.arctan2(y, x)
    z = 1 / r
    ring = 0.5 + 0.5 * np.cos(z * 9.0)
    plate = 0.86 + 0.14 * (np.cos(ang * 9) > -0.75) - 0.10 * (ring > 0.93)
    up = np.clip(-np.sin(ang), 0, 1)[..., None]
    down = np.clip(np.sin(ang), 0, 1)[..., None]
    left, right = np.clip(-np.cos(ang), 0, 1)[..., None], np.clip(np.cos(ang), 0, 1)[..., None]
    c = np.zeros((h, w, 3)) + 0.02
    for k, part in (('top', 0.5 + 0.5 * up), ('floor', 0.35 + 0.65 * down), ('left', left), ('right', right), ('glow', down ** 2 * 1.2)):
        c = c + np.array(m[k]) * part
    c *= plate[..., None] * np.exp(-0.16 * (z - 1))[..., None] * 1.15
    road = (y > 0.36 * r / 0.9) & (np.abs(x) < y * 1.25)
    c[road] *= 0.72
    lamp = np.array(m['lamp']) * m['lamps']
    a = c * 255
    spots = []
    for k in range(5):
        q = 0.80 / (1 + k * 0.85)
        spots.append((0.5, 0.46 - q * 0.44, 0.26 * q, lamp * 190))
        spots.append((0.5, 0.46 - q * 0.44, 0.05 * q + 0.01, lamp * 420))
    a = glow(a, spots)
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(im)
    for k in range(4):
        q0, q1 = 0.22 + 0.22 * k, 0.30 + 0.22 * k
        cy = h * 0.46
        d.polygon([(w / 2 - q0 * 5, cy + q0 * h * 0.54), (w / 2 + q0 * 5, cy + q0 * h * 0.54), (w / 2 + q1 * 6, cy + q1 * h * 0.54), (w / 2 - q1 * 6, cy + q1 * h * 0.54)],
                  fill=tuple(int(min(v * 255 * 1.4 + 30, 255)) for v in (np.array(m['top']) + np.array(m['glow']) * 0.6 + 0.10)))
    return np.asarray(im).astype(float)


def flecks(a, n, size, length, slant, colour, seed=2, soft=0.8):
    h, w, _ = a.shape
    im = Image.new('L', (w, h))
    d = ImageDraw.Draw(im)
    rng = np.random.default_rng(seed)
    for _ in range(n):
        x, y, near = rng.random() * w, rng.random() * h, 0.4 + 0.6 * rng.random()
        l = length * near
        if l < 2:
            d.ellipse([x - size * near, y - size * near, x + size * near, y + size * near], fill=int(255 * near))
        else:
            d.line([x, y, x + slant * l, y + l * (1 - abs(slant) * 0.5)], fill=int(200 * near), width=max(1, int(size * near)))
    m = np.asarray(im.filter(ImageFilter.GaussianBlur(soft))).astype(float)[..., None] / 255
    return a * (1 - m) + np.array(colour) * m


def haze(a, colour, much, low=0.35):
    h = a.shape[0]
    y = np.linspace(0, 1, h)[:, None, None]
    k = much * (low + (1 - low) * np.exp(-((y - HORIZON) / 0.20) ** 2))
    return a * (1 - k) + np.array(colour) * k


def save(a, name, out):
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)).resize((W, H), Image.LANCZOS)
    im.save(os.path.join(out, name + '.jpg'), quality=86, optimize=True)


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    hours = {  # the houses far off, near, the road, lit windows
        'dawn': ((128, 116, 128), (70, 62, 74), (62, 56, 62), (255, 208, 140)),
        'day': ((150, 164, 180), (128, 124, 116), (92, 92, 94), None),
        'sunset': ((140, 84, 66), (72, 46, 44), (74, 54, 50), (255, 200, 120)),
        'dusk': ((70, 58, 96), (36, 32, 54), (40, 36, 52), (255, 206, 130)),
        'night': ((20, 28, 50), (12, 16, 30), (18, 21, 34), (255, 214, 140)),
    }
    for n, (far, near, road, lit) in hours.items():
        a = town(sky(n), far, near, road, lit)
        if n in ('dusk', 'night'):      # the lamps of a car on the road
            a = glow(a, [(0.5, 0.86, 0.16, (110, 104, 86)), (0.47, 0.96, 0.04, (255, 60, 40)), (0.53, 0.96, 0.04, (255, 60, 40))])
        save(a, n, out)
    z = [0, 0, 0]
    moods = {   # as src/game/Port_Daylight.c s_moods has them, roughly
        'powered': dict(top=[.36, .37, .36], floor=[.20, .20, .20], left=z, right=z, glow=z, lamp=[1, .95, .82], lamps=1.0),
        'blackout': dict(top=[.045, .055, .085], floor=[.03, .035, .05], left=z, right=z, glow=z, lamp=[1, .70, .36], lamps=0.55),
        'alert': dict(top=[.13, .03, .03], floor=[.10, .02, .02], left=[.34, .03, .02], right=[.34, .03, .02], glow=z, lamp=[1, .16, .10], lamps=1.0),
        'toxic': dict(top=[.05, .10, .05], floor=[.10, .22, .06], left=z, right=z, glow=[.24, .60, .10], lamp=[.62, 1, .42], lamps=0.7),
        'meltdown': dict(top=[.12, .08, .06], floor=[.24, .11, .05], left=z, right=z, glow=[.84, .36, .10], lamp=[1, .62, .28], lamps=0.7),
        'neon': dict(top=[.10, .07, .22], floor=[.08, .05, .17], left=[.04, .42, .60], right=[.62, .07, .46], glow=[.12, .05, .30], lamp=[.9, .5, 1], lamps=0.9),
    }
    for n, m in moods.items():
        save(tunnel(m), n, out)
    grey = lambda k=1.0: sky('overcast', k)
    a = town(grey(0.80), (108, 116, 126), (66, 70, 76), (58, 62, 68), None, wet=0.22)
    save(flecks(haze(a, (138, 146, 156), 0.42), 520, 1.6, 46, 0.16, (214, 224, 236)), 'rain', out)
    a = town(grey(1.02), (164, 172, 182), (150, 156, 166), (196, 202, 210), None)
    save(flecks(haze(a, (206, 212, 220), 0.40), 620, 3.4, 0, 0, (252, 253, 255)), 'snow', out)
    a = town(grey(0.95), (170, 178, 190), (150, 158, 170), (190, 198, 208), None)
    save(flecks(haze(a, (208, 215, 226), 0.80, 0.55), 1500, 3.0, 26, 0.9, (250, 252, 255)), 'blizzard', out)
    a = town(sky('sunset', 0.9) * np.array([0.95, 0.86, 0.72]) + np.array([26, 16, 2]), (170, 124, 78), (122, 84, 52), (150, 108, 68), None)
    save(flecks(haze(a, (196, 146, 92), 0.80, 0.60), 700, 1.8, 34, 0.96, (236, 196, 140)), 'sandstorm', out)
    a = town(grey(0.72) * np.array([1.0, 0.98, 0.80]), (112, 108, 84), (72, 68, 52), (70, 68, 56), (240, 190, 110))
    save(haze(a, (150, 146, 112), 0.86, 0.50), 'smog', out)
    a = town(sky('day', 1.0), (150, 164, 180), (128, 124, 116), (92, 92, 94), None)
    save(a, 'none', out)        # no weather
    # the world as it is made: any of them
    parts = [town(sky(n), *hours[n]) for n in ('day', 'sunset', 'dusk', 'night')]
    yy, xx = np.mgrid[0:H * S, 0:W * S]
    k = np.clip((xx + (yy - H * S / 2) * 0.45) / (W * S / 4), 0, 3.999)
    a = np.zeros_like(parts[0])
    for i in range(4):
        a[(k >= i) & (k < i + 1)] = parts[i][(k >= i) & (k < i + 1)]
    g = a.mean(axis=2, keepdims=True)
    save(a * 0.30 + g * 0.45 + 22, 'own', out)


if __name__ == '__main__':
    main()
