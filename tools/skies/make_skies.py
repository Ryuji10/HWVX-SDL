#!/usr/bin/env python3
"""Draws the skies of the times of day (assets/skies/*.jpg; src/game/Port_Daylight.c shows them).

    python3 tools/skies/make_skies.py OUTDIR [time ...] [--size 4096x1024]

Nothing here is a photograph or anyone's picture: colours by height and by the distance from the sun, clouds as fog of
noise lit from the sun's side, stars by chance. Needs numpy, numba and Pillow.

Each picture goes all the way round, the sun (the moon) in the middle column, from straight up (first row) to 5 degrees
under the horizon (last row): height = -5 + 95 (0.55 t + 0.45 t^2), t from the bottom."""
import math
import sys

import numpy as np
from numba import njit, prange
from PIL import Image


# ---- noise --------------------------------------------------------------------------------------

@njit(inline="always")
def cell(x, y, z, seed):
    h = (x * 374761393 + y * 668265263 + z * 2147483647 + seed * 1274126177) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    h = ((h ^ (h >> 16)) * 2246822519) & 0xFFFFFFFF
    return (h ^ (h >> 15)) & 0xFFFFFFFF


@njit(inline="always")
def slope(h, x, y, z):
    h = h & 15
    u = x if h < 8 else y
    v = y if h < 4 else (x if h == 12 or h == 14 else z)
    return (u if h & 1 == 0 else -u) + (v if h & 2 == 0 else -v)


@njit(fastmath=True)
def noise(x, y, z, seed):
    xi, yi, zi = math.floor(x), math.floor(y), math.floor(z)
    fx, fy, fz = x - xi, y - yi, z - zi
    xi, yi, zi = int(xi), int(yi), int(zi)
    u = fx * fx * fx * (fx * (fx * 6 - 15) + 10)
    v = fy * fy * fy * (fy * (fy * 6 - 15) + 10)
    w = fz * fz * fz * (fz * (fz * 6 - 15) + 10)
    r = 0.0
    for i in range(2):
        for j in range(2):
            for k in range(2):
                g = slope(cell(xi + i, yi + j, zi + k, seed), fx - i, fy - j, fz - k)
                r += g * (u if i else 1 - u) * (v if j else 1 - v) * (w if k else 1 - w)
    return r


@njit(fastmath=True)
def fbm(x, y, z, seed, octaves):
    a, s, n = 0.5, 0.0, 0.0
    for o in range(octaves):
        s += a * noise(x, y, z, seed + o)
        n += a
        a *= 0.5
        x, y, z = x * 2.03 + 7.1, y * 2.03 - 3.7, z * 2.03 + 1.3
    return s / n


@njit(fastmath=True)
def billow(x, y, z, seed, octaves):
    a, s, n = 0.5, 0.0, 0.0
    for o in range(octaves):
        s += a * (1.0 - 2.0 * abs(noise(x, y, z, seed + o)))
        n += a
        a *= 0.5
        x, y, z = x * 2.05 + 5.3, y * 2.05 + 9.1, z * 2.05 - 4.9
    return s / n


# ---- clouds: a layer from LOW to HIGH, km ------------------------------------------------------------

LOW, HIGH = 1.6, 3.4


@njit(fastmath=True)
def density(x, y, z, cover, seed, octaves):
    h = (y - LOW) / (HIGH - LOW)
    if h <= 0.0 or h >= 1.0:
        return 0.0
    # where there are clouds at all, and how high they grow there
    where = fbm(x * 0.13, 0.0, z * 0.13, seed + 40, 3) * 1.6 + fbm(x * 0.42, 0.0, z * 0.42, seed + 50, 3) * 0.9
    base = where + cover
    if base <= 0.0:
        return 0.0
    top = min(1.0, 0.25 + base * 1.3)
    shape = min(1.0, h / 0.12) * max(0.0, 1.0 - (h / top) ** 2)
    d = base * 1.7 * shape - (1.0 - shape) * 0.35
    if d <= -0.35:
        return 0.0
    d += (billow(x * 1.1, y * 1.3, z * 1.1, seed, octaves) - 0.45) * 0.85
    return max(0.0, min(1.0, d * 2.2)) * min(1.0, base * 12.0)     # (no hard edge where clouds begin)


@njit(fastmath=True)
def march(dx, dy, dz, sx, sy, sz, cover, seed, wx, wz, steps, off):
    """What a ray sees of the layer: (how much it hides, how much sunlight it has, how much of the sky's)."""
    if dy < 0.012:
        return 0.0, 0.0, 0.0, 0.0
    # (the earth's curve: the layer comes down to the horizon)
    R = 6371.0
    def_far = lambda H: -R * dy + math.sqrt((R * dy) * (R * dy) + 2 * R * H + H * H)
    t0, t1 = def_far(LOW), def_far(HIGH)
    if t0 > 90.0:
        return 0.0, 0.0, 0.0, 0.0
    t1 = min(t1, t0 + 9.0)
    dt = (t1 - t0) / steps
    light, amb, through, dist, wsum = 0.0, 0.0, 1.0, 0.0, 0.0
    cos = dx * sx + dy * sy + dz * sz
    g = 0.65
    phase = 0.35 + 0.65 * (1 - g * g) / (1 + g * g - 2 * g * cos) ** 1.5 * 0.45
    octaves = 5 if t0 < 14 else 4 if t0 < 35 else 3
    for i in range(steps):
        t = t0 + (i + off) * dt
        x, z = dx * t + wx, dz * t + wz
        y = math.sqrt((R + dy * t) * (R + dy * t) + (1 - dy * dy) * t * t) - R
        d = density(x, y, z, cover, seed, octaves)
        if d <= 0.004:
            continue
        # towards the sun
        od, st = 0.0, 0.10
        for k in range(5):
            q = st * (k + 0.5) * (1.0 + 0.5 * k)
            od += density(x + sx * q, y + sy * q, z + sz * q, cover, seed, 3) * st * (1.0 + k)
        k = d * dt * 7.0
        a = 1.0 - math.exp(-k)
        sun = (math.exp(-od * 5.0) * 0.75 + math.exp(-od * 1.1) * 0.25) * (1.0 - math.exp(-d * 9.0) * 0.4)
        h = (y - LOW) / (HIGH - LOW)
        light += through * a * sun * phase
        amb += through * a * (0.45 + 0.55 * h)
        dist += through * a * t
        wsum += through * a
        through *= 1.0 - a
        if through < 0.01:
            break
    return 1.0 - through, light, amb, (dist / wsum if wsum > 0 else 0.0)


@njit(parallel=True, fastmath=True)
def clouds(W, H, sun, cover, seed, wx, wz, steps, ups):
    out = np.zeros((H, W, 4), np.float32)
    for r in prange(H):
        e = ups[r]
        if e < 0.4:
            continue
        ce, se = math.cos(math.radians(e)), math.sin(math.radians(e))
        for c in range(W):
            a = (c + 0.5) / W * 2 * math.pi - math.pi
            out[r, c] = march(ce * math.sin(a), se, ce * math.cos(a), sun[0], sun[1], sun[2], cover, seed, wx, wz, steps,
                              0.2 + 0.6 * (cell(c, r, 0, 99) & 1023) / 1024.0)
    return out


@njit(parallel=True, fastmath=True)
def wisps(W, H, seed, ups, stretch):
    out = np.zeros((H, W), np.float32)
    for r in prange(H):
        e = ups[r]
        if e < 0.5:
            continue
        ce, se = math.cos(math.radians(e)), math.sin(math.radians(e))
        t = 9.0 / (se + 0.04)
        for c in range(W):
            a = (c + 0.5) / W * 2 * math.pi - math.pi
            x, z = ce * math.sin(a) * t, ce * math.cos(a) * t
            q = fbm(x * 0.05, 1.0, z * 0.05, seed + 5, 3)
            x2, z2 = x * 0.10 + q * 1.6, z * 0.10 * stretch + q * 0.7
            v = fbm(x2, 0.0, z2, seed, 6) + 0.6 * fbm(x * 0.03, 2.0, z * 0.03, seed + 9, 2)
            out[r, c] = max(0.0, min(1.0, v * 1.9 + 0.05))
    return out


@njit(parallel=True, fastmath=True)
def cover(W, H, ups):
    """The underside of one cloud from edge to edge: folds, darker where it is thicker."""
    out = np.zeros((H, W), np.float64)
    for r in prange(H):
        e = max(ups[r], 0.6)
        ce, se = math.cos(math.radians(e)), math.sin(math.radians(e))
        t = 1.0 / (se + 0.045)
        for c in range(W):
            a = (c + 0.5) / W * 2 * math.pi - math.pi
            x, z = ce * math.sin(a) * t, ce * math.cos(a) * t
            wx = fbm(x * 0.55 + 3.0, 0.0, z * 0.55, 301, 3) * 0.42
            wz = fbm(x * 0.55 - 9.0, 4.0, z * 0.55, 311, 3) * 0.42
            octaves = 6 if t < 6 else 5 if t < 12 else 4
            big = fbm(x * 0.62 + wx, 1.0, z * 0.62 + wz, 321, octaves)
            fold = billow(x * 0.95 + wx * 1.6, 2.0, z * 0.95 + wz * 1.6, 331, octaves) - 0.5
            lit = fbm((x + 0.10) * 0.95 + wx, 1.0, (z + 0.16) * 0.95 + wz, 321, 4) - fbm(x * 0.95 + wx, 1.0, z * 0.95 + wz, 321, 4)
            out[r, c] = 0.5 + big * 0.40 + fold * 0.30 + lit * 0.55
    return out


# ---- the pictures ---------------------------------------------------------------------------------------

def ramp(e, stops):
    xs = [s[0] for s in stops]
    return np.stack([np.interp(e, xs, [s[1][c] for s in stops]) for c in range(3)], -1)


def hexed(h):
    v = np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)]) / 255.0
    return tuple(v ** 2.2)


SKIES = {
    # height, the sky's colours by height, the glow about the sun, clouds: cover, colour in the sun and out of it
    "dawn": dict(sun=13, seed=11, cover=-0.03, wind=(-20, 40), wisp=0.5,
                 sky=[(-5, "c79a94"), (0, "eab9a0"), (4, "f1c7a4"), (11, "d9c0b9"), (24, "9fb2cf"), (50, "5f86bd"), (90, "3a62a0")],
                 far=[(-5, "a493a6"), (0, "b9a5b4"), (6, "b5abc4"), (16, "93a7cb"), (50, "5a80b8"), (90, "3a62a0")],
                 glow=("ffb060", 0.75, 15), halo=("ffd9a0", 0.9, 4), disc=("fff3d8", 0.75),
                 lit=("ffd2a0", 1.35), shade=("8b8fb0", 0.75), haze=0.05),
    "day": dict(sun=48, seed=23, cover=-0.05, wind=(100, 60), wisp=0.35,
                sky=[(-5, "a9c3d8"), (0, "b9d2e4"), (5, "a5c8e6"), (15, "7fb0e2"), (35, "4d8bd2"), (90, "2562b4")],
                far=None, glow=("fff0d0", 0.30, 22), halo=("fffbe8", 0.7, 5), disc=("ffffff", 0.9),
                lit=("fffaf0", 1.25), shade=("93a9c6", 0.95), haze=0.035),
    "sunset": dict(sun=11, seed=37, cover=0.06, wind=(5, 31), wisp=0.75,
                   sky=[(-5, "b0573c"), (0, "f08a3c"), (4, "f9a44c"), (10, "f0905a"), (20, "c9687a"), (38, "7a4f8c"), (65, "43407e"), (90, "2c3168")],
                   far=[(-5, "6f4a63"), (0, "8f5a72"), (6, "a0627c"), (16, "855a8c"), (38, "57498a"), (65, "3a3b7a"), (90, "2c3168")],
                   glow=("ff7a20", 1.1, 17), halo=("ffc060", 1.3, 5), disc=("fff0c0", 1.1),
                   lit=("ff9348", 1.6), shade=("5a4470", 0.62), haze=0.05),
    "dusk": dict(sun=-3, seed=53, cover=0.0, wind=(9, 2), wisp=0.8,
                 sky=[(-5, "4e3346"), (0, "c0603f"), (3, "b4596a"), (8, "7d4a7e"), (18, "473c78"), (40, "24295c"), (90, "121838")],
                 far=[(-5, "2c2a45"), (0, "433a60"), (5, "4a3f6c"), (12, "39366a"), (40, "20265a"), (90, "121838")],
                 glow=("ff6030", 0.45, 14), halo=("ff9050", 0.15, 7), disc=None,
                 lit=("c8687c", 0.55), shade=("2c2c4c", 0.60), haze=0.04, stars=0.30),
    "night": dict(sun=42, seed=71, cover=-0.10, wind=(70, 12), wisp=0.35,
                  sky=[(-5, "0d1626"), (0, "152238"), (6, "121e38"), (20, "0b1530"), (50, "070e24"), (90, "050a1c")],
                  far=None, glow=("6f8cc0", 0.055, 16), halo=("b0c4ea", 0.16, 3.5), disc=None, moon=1.7,
                  lit=("8fa6d0", 0.42), shade=("0d1528", 0.8), haze=0.035, stars=1.0),
}


def overcast(W, H):
    """A covered sky, grey: the game puts the hour's colour and the weather's on it."""
    ups = heights(H)
    img = cover(W, H, ups)
    img = 0.62 + (img - img.mean()) * 1.05
    low = np.clip((ups - 1) / 16, 0, 1)[:, None]
    img = 0.62 + (img - 0.62) * low
    img += (np.random.default_rng(1).random(img.shape) - 0.5) * (1.6 / 255)
    return Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype("u1")).convert("RGB")


def heights(H):
    t = 1.0 - (np.arange(H) + 0.5) / H
    return -5 + 95 * (0.55 * t + 0.45 * t * t)


def stars(W, H, ups, seed):
    """Points of light, evenly over the sky; more, and a faint glow, along one band."""
    rng = np.random.default_rng(seed)
    img = np.zeros((H, W, 3))
    pole = np.array([0.55, 0.42, 0.72])
    pole /= np.linalg.norm(pole)
    n = 9000
    v = rng.normal(size=(n * 3, 3))
    v /= np.linalg.norm(v, axis=1)[:, None]
    band = np.exp(-(v @ pole) ** 2 / 0.02)
    v = v[(rng.random(len(v)) < 0.28 + 0.72 * band) & (v[:, 1] > 0.0)]
    e = np.degrees(np.arcsin(v[:, 1]))
    x = (np.arctan2(v[:, 0], v[:, 2]) + math.pi) / (2 * math.pi) * W
    y = np.interp(-e, -ups, np.arange(H))
    mag = rng.pareto(1.9, len(v)) * 0.075 + 0.03
    warm = rng.random(len(v))
    for i in range(len(v)):
        m = min(mag[i], 2.2)
        col = np.array([1.0, 0.86, 0.7]) if warm[i] < 0.15 else np.array([0.75, 0.86, 1.0]) if warm[i] > 0.6 else np.ones(3)
        # the picture's points are wider apart near the top: the same star over more of them
        wide = min(1.0 / max(math.cos(math.radians(e[i])), 0.05), 12)
        s = 0.55 + 0.35 * min(m, 1.0)
        cx, cy = x[i], y[i]
        for yy in range(int(cy) - 2, int(cy) + 4):
            if not 0 <= yy < H:
                continue
            for xx in range(int(cx - 2 * wide) - 1, int(cx + 2 * wide) + 2):
                d = ((xx - cx) / wide) ** 2 + (yy - cy) ** 2
                img[yy, xx % W] += col * m * math.exp(-d / (2 * s * s))
    a = (np.arange(W) + 0.5) / W * 2 * math.pi - math.pi
    ce, se = np.cos(np.radians(ups))[:, None], np.sin(np.radians(ups))[:, None]
    d = ce * np.sin(a) * pole[0] + se * pole[1] + ce * np.cos(a) * pole[2]
    img += np.exp(-d ** 2 / 0.035)[..., None] * np.array([0.020, 0.024, 0.038]) * 0.8
    return img * np.clip((ups - 1) / 14, 0, 1)[:, None, None]


def picture(name, W, H, steps):
    s = SKIES[name]
    ups = heights(H)
    a = (np.arange(W) + 0.5) / W * 2 * math.pi - math.pi
    el = math.radians(s["sun"])
    sun = np.array([0.0, math.sin(el), math.cos(el)])
    ce, se = np.cos(np.radians(ups))[:, None], np.sin(np.radians(ups))[:, None]
    cos = np.clip(se * sun[1] + ce * np.cos(a)[None] * sun[2], -1, 1)
    ang = np.degrees(np.arccos(cos))
    lin = lambda stops: ramp(ups, [(e, hexed(h)) for e, h in stops])[:, None, :]
    img = np.repeat(lin(s["sky"]), W, 1)
    if s["far"]:                                    # the side away from the sun
        k = (0.5 + 0.5 * np.cos(a)) ** 1.4
        img = img * k[None, :, None] + lin(s["far"]) * (1 - k)[None, :, None]
    for key in ("glow", "halo"):
        h, much, wide = s[key]
        img = img + np.array(hexed(h)) * (much * np.exp(-(ang / wide) ** (1.1 if key == "glow" else 1.0)))[..., None]
    plain = img
    if s.get("stars"):
        img = img + stars(W, H, ups, 5) * s["stars"]
    if s.get("moon"):
        r = s["moon"]
        # a point's place on the disc, for its shading and its seas
        across = np.degrees(ce * np.sin(a)[None]) / r
        over = np.degrees(se * math.cos(el) - ce * np.cos(a)[None] * math.sin(el)) / r
        rr = np.sqrt(across ** 2 + over ** 2)
        on = np.clip((1.0 - rr) * r * W / 360 * 0.7 + 0.5, 0, 1) * (cos > 0)
        ys, xs = np.nonzero(on > 0)
        sea = np.zeros_like(on)
        for y, x in zip(ys, xs):
            p, q = across[y, x], over[y, x]
            m = fbm(p * 1.3 + 3.1, q * 1.3 + 0.7, 0.0, 7, 5)
            sea[y, x] = np.clip(m * 2.4 + 0.18, 0, 1) * 0.42 + np.clip(fbm(p * 6, q * 6, 0.0, 9, 3), 0, 1) * 0.15
        face = (0.92 - sea)[..., None] * np.array([1.0, 0.97, 0.90]) * np.clip(1.15 - 0.35 * rr ** 4, 0, 1)[..., None]
        img = img * (1 - on[..., None]) + face * on[..., None]
    if s.get("disc"):
        h, r = s["disc"]
        on = np.clip((r - ang) * W / 360 * 0.7 + 0.5, 0, 1)[..., None]
        img = img * (1 - on) + np.array(hexed(h)) * 2.2 * on
    lit, shade = np.array(hexed(s["lit"][0])) * s["lit"][1], np.array(hexed(s["shade"][0])) * s["shade"][1]
    # thin high ones, then the layer
    w = wisps(W, H, s["seed"], ups, 0.35) * s["wisp"] * np.clip((ups - 1) / 12, 0, 1)[:, None]
    near = 0.55 + 0.9 * np.exp(-(ang / 38) ** 1.3)
    k = (w ** 1.4 * 0.75)[..., None]
    img = img * (1 - k) + (lit * near[..., None] * 0.8 + shade * 0.35) * k
    lift = max(s["sun"], 2.0)
    light = np.array([0.0, math.sin(math.radians(lift)), math.cos(math.radians(lift))])
    c = clouds(W, H, light, s["cover"], s["seed"], float(s["wind"][0]), float(s["wind"][1]), steps, ups)
    much = np.clip(c[..., 0:1], 0, 1)
    col = lit * c[..., 1:2] * 1.15 + shade * c[..., 2:3]
    air = np.exp(-c[..., 3:4] * s["haze"])          # far ones are the air's colour
    img = img * (1 - much) + col * air + plain * much * (1 - air)
    # to a screen's levels: bright parts bend over instead of being cut off
    lum = img.max(-1, keepdims=True)
    img = np.where(lum > 0.72, img / np.maximum(lum, 1e-6) * (0.72 + 0.28 * (1 - np.exp(-(lum - 0.72) / 0.28))), img)
    img = np.clip(img, 0, 1) ** (1 / 2.2)
    img += (np.random.default_rng(1).random(img.shape) - 0.5) * (1.6 / 255)     # (no bands in the smooth parts)
    return Image.fromarray((np.clip(img, 0, 1) * 255 + 0.5).astype("u1"))


if __name__ == "__main__":
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    size = [a[7:] for a in sys.argv if a.startswith("--size=")]
    W, H = (int(v) for v in (size[0] if size else "4096x1024").split("x"))
    for name in args[1:] or [*SKIES, "overcast"]:
        im = overcast(W, H) if name == "overcast" else picture(name, W, H, 72 if W >= 2048 else 28)
        path = "%s/%s.jpg" % (args[0], name)
        im.save(path, quality=90, subsampling=0, optimize=True)
        print(path, im.size, flush=True)
