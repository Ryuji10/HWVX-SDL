"""The picture the port's gadgets are covered with, painted here: near-black gunmetal with cool light painted into it, in the
manner of the game's own gadgets (all twelve share a few small sheets of ladders, tubes, vents and little lamps).
sheet(accent) -> (picture, where each piece is). (needs numpy, Pillow)"""
import math
import numpy as np
from PIL import Image, ImageDraw, ImageFilter
N, K = 256, 4
R = dict(ladder=(0, 0, 64, 128),
         gun=(64, 0, 256, 20), shroud=(64, 20, 256, 40), rib=(64, 40, 256, 60), bright=(64, 60, 256, 80), accent=(64, 80, 256, 100), rubber=(64, 100, 256, 120),
         body=(0, 128, 64, 192), tech=(64, 128, 128, 192), plain=(128, 128, 160, 160), edge=(160, 128, 192, 160), vent=(192, 128, 224, 160), line=(224, 128, 256, 160),
         stripe=(128, 160, 192, 192), light=(192, 160, 224, 192), warm=(224, 160, 256, 192),
         port=(0, 192, 48, 240), hub=(48, 192, 96, 240), panel=(96, 192, 144, 240), orb=(144, 192, 176, 224), leds=(176, 192, 208, 208), dark=(208, 192, 224, 208), mid=(224, 192, 240, 208), pale=(240, 192, 256, 208))
BLACK, DEEP, MID, STEEL, COOL, HIGH = (9, 9, 13), (22, 23, 29), (45, 47, 56), (92, 96, 110), (138, 150, 184), (206, 220, 242)


def mix(a, b, t):
    return tuple(int(x + (y - x) * t) for x, y in zip(a, b))


def sheet(accent, lamp=None):
    lamp = lamp or accent
    im = Image.new('RGB', (N * K, N * K), BLACK); d = ImageDraw.Draw(im)
    q = lambda name, x0, y0, x1, y1: [(R[name][0] + x0) * K, (R[name][1] + y0) * K, (R[name][0] + x1) * K - 1, (R[name][1] + y1) * K - 1]
    box = lambda name, x0, y0, x1, y1, c: d.rectangle(q(name, x0, y0, x1, y1), fill=c)
    disc = lambda name, x, y, r, c: d.ellipse(q(name, x - r, y - r, x + r, y + r), fill=c)

    def slab(name, x0, y0, x1, y1, c, up=1.0):                  # a raised plate: light along its top and left, dark below
        box(name, x0, y0, x1, y1, mix(BLACK, c, .35)); box(name, x0, y0, x1 - 1, y1 - 1, mix(c, HIGH, .30 * up)); box(name, x0 + 1, y0 + 1, x1 - 1, y1 - 1, c)

    def hole(name, x0, y0, x1, y1, lip=STEEL):                  # and a sunk one
        box(name, x0, y0, x1 + 1, y1 + 1, lip); box(name, x0, y0, x1, y1, (3, 3, 5))

    def tube(name, x0, x1, stops, lit=1.0):                     # round: its light a fifth of the way down
        x, y, X, Y = q(name, x0, 0, x1, R[name][3] - R[name][1])
        for j in range(y, Y + 1):
            t = (j - y) / (Y - y); c = stops[-1][1]
            for (a, ca), (b, cb) in zip(stops, stops[1:]):
                if a <= t <= b:
                    c = mix(ca, cb, (t - a) / max(b - a, 1e-6)); break
            d.line([(x, j), (X, j)], fill=mix(BLACK, c, lit))
    metal = lambda top, hi, low: [(0, top), (.14, mix(top, hi, .55)), (.22, hi), (.32, mix(top, hi, .45)), (.55, low), (.82, mix(low, BLACK, .5)), (1, BLACK)]
    # the neck: two ladders between bright rails
    box('ladder', 0, 0, 64, 128, (16, 16, 21))
    for side in (0, 1):
        x = 12 + side * 25
        for k in range(10):
            y = 2 + k * 12.6
            hole('ladder', x, y, x + 15, y + 9.4, (40, 41, 49)); box('ladder', x + 2, y + 6, x + 13, y + 7.4, (19, 20, 27))
    for x, w, c in ((8.5, 3, (96, 102, 124)), (29.5, 5, (112, 122, 156)), (54, 2.6, (88, 94, 114))):
        box('ladder', x - 1, 0, x + w + 1, 128, BLACK); box('ladder', x, 0, x + w, 128, c); box('ladder', x + w * .35, 0, x + w * .6, 128, mix(c, HIGH, .35))
    for k in range(16):
        for x in (3, 60):
            box('ladder', x, 3 + k * 8, x + 2, 5 + k * 8, (4, 4, 6)); box('ladder', x, 5 + k * 8, x + 2, 5.6 + k * 8, (46, 48, 57))
    # tubes, along them from the left
    for x0, x1, st in ((0, 58, metal(DEEP, COOL, MID)), (58, 62, metal(STEEL, HIGH, STEEL)), (62, 84, metal(BLACK, MID, DEEP)), (84, 88, metal(STEEL, HIGH, STEEL)), (88, 128, metal(DEEP, STEEL, DEEP)), (128, 132, metal(BLACK, DEEP, BLACK)), (132, 192, metal(MID, HIGH, STEEL))):
        tube('gun', x0, x1, st)
    tube('shroud', 0, 192, metal(MID, COOL, MID))
    for k in range(9):
        for y, r in ((5, 2.0), (12.5, 2.4)):
            disc('shroud', 10 + k * 14 + (7 if y > 9 else 0), y, r + .9, COOL); disc('shroud', 10 + k * 14 + (7 if y > 9 else 0), y - .3, r, (2, 2, 3))
    tube('shroud', 142, 147, metal(BLACK, DEEP, BLACK)); tube('shroud', 147, 192, metal(STEEL, HIGH, STEEL)); tube('shroud', 164, 167, metal(BLACK, MID, BLACK))
    for k in range(24):
        tube('rib', k * 8, k * 8 + 5, metal(MID, (170, 182, 210), MID)); tube('rib', k * 8 + 5, k * 8 + 8, metal(BLACK, DEEP, BLACK))
    tube('bright', 0, 192, metal((150, 154, 166), (250, 252, 255), (120, 124, 138)))
    for a, b in ((22, 27), (30, 32), (92, 104), (150, 153), (168, 172)):
        tube('bright', a, b, metal(BLACK, MID, BLACK))
    tube('accent', 0, 192, metal(mix(BLACK, accent, .62), mix(accent, (255, 255, 255), .55), mix(BLACK, accent, .72)))
    for a, b in ((0, 6), (60, 64), (68, 70), (128, 134), (186, 192)):
        tube('accent', a, b, metal(BLACK, STEEL, DEEP))
    tube('rubber', 0, 192, metal((14, 14, 18), (58, 62, 74), (17, 17, 22)))
    for k in range(12):
        tube('rubber', k * 16 + 3, k * 16 + 4.4, metal(DEEP, COOL, MID))
    # plates
    slab('body', 0, 0, 64, 64, (31, 32, 39)); slab('body', 4, 5, 60, 30, (38, 40, 48)); slab('body', 4, 33, 38, 59, (27, 28, 34)); slab('body', 41, 33, 60, 59, (35, 36, 44))
    d.polygon([(R['body'][0] * K + x * K, R['body'][1] * K + y * K) for x, y in ((8, 9), (52, 9), (44, 12.5), (12, 12.5))], fill=(118, 128, 154))
    for k in range(5):
        hole('body', 9 + k * 5.4, 37, 12 + k * 5.4, 54)
    for x, y in ((45, 37), (56, 37), (45, 55), (56, 55), (8, 26), (56, 26)):
        disc('body', x, y, 1.5, (6, 6, 9)); disc('body', x - .3, y - .4, 1.0, COOL)
    slab('tech', 0, 0, 64, 64, (34, 36, 44)); slab('tech', 2, 2, 44, 20, (24, 25, 31)); hole('tech', 5, 5, 30, 12); hole('tech', 32, 5, 41, 12)
    x, y, X, Y = q('tech', 6, 6, 29, 11); [d.line([(x, j), (X, j)], fill=mix(mix(lamp, (255, 255, 255), .45), mix(BLACK, lamp, .45), abs((j - y) / (Y - y) - .3) * 1.3)) for j in range(y, Y + 1)]
    for k in range(4):
        hole('tech', 5 + k * 9.5, 15, 11 + k * 9.5, 17.5)
    for k in range(9):
        hole('tech', 4 + k * 4.6, 24, 6.2 + k * 4.6, 36, COOL)
    slab('tech', 47, 2, 62, 62, (70, 74, 88)); disc('tech', 54.5, 14, 6.2, HIGH); disc('tech', 54.8, 14.4, 5.4, STEEL); disc('tech', 54.5, 14, 4.2, (2, 2, 4))
    for k in range(4):
        hole('tech', 50 + k * 2.6, 24, 51.4 + k * 2.6, 40, HIGH)
    for yy in (47, 55):
        disc('tech', 54.5, yy, 2.6, BLACK); disc('tech', 54, yy - .6, 1.7, HIGH)
    slab('tech', 3, 40, 44, 61, (41, 43, 52)); d.polygon([((R['tech'][0] + x) * K, (R['tech'][1] + y) * K) for x, y in ((5, 45), (42, 45), (42, 49), (5, 49))], fill=(150, 164, 196)); box('tech', 5, 46.5, 42, 47.3, HIGH); box('tech', 28, 41, 31, 60, BLACK)
    slab('plain', 0, 0, 32, 32, (30, 31, 38), .8); slab('plain', 3, 3, 29, 29, (25, 26, 32), .7)
    box('edge', 0, 0, 32, 32, (62, 66, 78))
    for k in range(32):
        box('edge', 0, k, 32, k + 1, mix((130, 141, 170), (30, 31, 38), min(k / 22, 1)))
    slab('vent', 0, 0, 32, 32, (36, 38, 46))
    for k in range(5):
        hole('vent', 4, 4 + k * 5.2, 28, 7 + k * 5.2, COOL)
    slab('line', 0, 0, 32, 32, (22, 23, 29)); box('line', 13, 0, 19, 32, mix(BLACK, lamp, .45)); box('line', 14.6, 0, 17.4, 32, mix(lamp, (255, 255, 255), .5))
    st = Image.new('RGB', (64 * K, 32 * K), BLACK); sd = ImageDraw.Draw(st)
    for k in range(-4, 9):
        sd.polygon([(x * K, y * K) for x, y in ((k * 16, 32), (k * 16 + 8, 32), (k * 16 + 40, 0), (k * 16 + 32, 0))], fill=mix(BLACK, accent, .85))
    im.paste(st, (128 * K, 160 * K))
    for k in range(32):
        t = 1 - abs(k / 31 - .35) * 1.25; box('light', 0, k, 32, k + 1, mix(mix(BLACK, lamp, .75), mix(lamp, (255, 255, 255), .72), max(t, 0) ** 1.6))
        box('warm', 0, k, 32, k + 1, mix((30, 14, 6), (200, 120, 60), max(1 - abs(k / 31 - .3) * 2.2, 0)))
    slab('port', 0, 0, 48, 48, (33, 34, 42)); disc('port', 24, 24, 21, BLACK); disc('port', 23.4, 23.2, 20, COOL); disc('port', 24.6, 24.8, 19.4, (56, 59, 70)); disc('port', 24, 24, 15, STEEL); disc('port', 24.3, 24.5, 14, (2, 2, 4))
    slab('hub', 0, 0, 48, 48, (28, 29, 36)); disc('hub', 24, 24, 22, (6, 6, 9)); disc('hub', 23.5, 23.3, 21, (124, 134, 162)); disc('hub', 24.4, 24.6, 20, (48, 50, 60)); disc('hub', 24, 24, 9.4, BLACK); disc('hub', 23.5, 23.4, 8.4, HIGH); disc('hub', 24.6, 24.8, 7.6, (96, 102, 120)); disc('hub', 24, 24, 3, (5, 5, 8))
    for k in range(6):
        a = k * math.pi / 3; disc('hub', 24 + 14.6 * math.cos(a), 24 + 14.6 * math.sin(a), 2.5, (5, 5, 8)); disc('hub', 23.5 + 14.6 * math.cos(a), 23.4 + 14.6 * math.sin(a), 1.5, COOL)
    slab('panel', 0, 0, 48, 48, mix(BLACK, accent, .35)); slab('panel', 2, 2, 46, 46, mix(BLACK, accent, .80)); box('panel', 4, 4, 44, 10, mix(accent, (255, 255, 255), .28)); box('panel', 2, 30, 46, 32, (10, 10, 13)); box('panel', 4, 34, 44, 45, mix(BLACK, accent, .58))
    for x in (7, 41):
        disc('panel', x, 39, 1.8, (8, 8, 10)); disc('panel', x - .3, 38.6, 1.1, COOL)
    box('orb', 0, 0, 32, 32, (14, 14, 18)); disc('orb', 16, 16, 15.4, (70, 74, 88))
    for k in range(28):
        t = k / 27; disc('orb', 16 - 3.6 * t, 16 - 4.6 * t, 13.6 * (1 - t) + .6, mix(mix(BLACK, lamp, .42), mix(lamp, (255, 255, 255), .92), t ** 1.7))
    box('leds', 0, 0, 32, 16, (16, 16, 20))
    for k in range(4):
        disc('leds', 4 + k * 8, 8, 3.2, (60, 64, 76)); disc('leds', 4 + k * 8, 8, 2.4, mix(BLACK, lamp, .8)); disc('leds', 3.4 + k * 8, 7.2, 1.0, mix(lamp, (255, 255, 255), .8))
    box('dark', 0, 0, 16, 16, (6, 6, 9)); box('mid', 0, 0, 16, 16, (46, 48, 58)); box('pale', 0, 0, 16, 16, (150, 160, 186))
    # brought down, with the grain of a small picture
    im = im.resize((N, N), Image.LANCZOS).filter(ImageFilter.UnsharpMask(radius=1, percent=70, threshold=0)); a = np.asarray(im).astype(np.float32); g = np.random.default_rng(12)
    grain = g.standard_normal((N, N, 1)) * .055 + np.kron(g.standard_normal((N // 4, N // 4)), np.ones((4, 4)))[..., None] * .03
    a = a * (1 + grain) + g.standard_normal((N, N, 1)) * 1.3
    x0, y0, x1, y1 = R['light']; a[y0:y1, x0:x1] = np.asarray(im)[y0:y1, x0:x1]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))


if __name__ == '__main__':
    import sys
    W = Image.new('RGB', (N * 5, N))
    for i, c in enumerate(((255, 138, 16), (222, 28, 16), (60, 226, 60), (150, 60, 255), (40, 196, 255))):
        W.paste(sheet(c), (N * i, 0))
    W.resize((N * 5 * 2, N * 2), Image.NEAREST).save(sys.argv[1])
