"""The gadgets' sounds, made from noise and tones. python3 tools/gadgets/sounds.py [folder] (needs numpy)"""
import os, sys, wave
import numpy as np
OUT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../assets/gadgets'))
R = 32000
rng = np.random.default_rng(7)
T = lambda s: np.arange(int(s * R)) / R


def band(x, lo, hi):
    f = np.fft.rfftfreq(len(x), 1 / R); g = 1 / (1 + (lo / np.maximum(f, 1)) ** 4) / (1 + (f / hi) ** 4)
    return np.fft.irfft(np.fft.rfft(x) * g, len(x))


def noise(s, lo, hi):
    x = band(rng.standard_normal(int(s * R)), lo, hi)
    return x / np.abs(x).max()


def put(out, x, at, g=1.0):
    i = int(at * R); n = min(len(x), len(out) - i); out[i:i + n] += g * x[:n]


def sweep(s, f0, f1, k=1.0):
    t = T(s); f = f0 * (f1 / f0) ** ((t / s) ** k)
    return np.sin(2 * np.pi * np.cumsum(f) / R)


def clack(s=.09, pitch=1.0, metal=1.0):
    """two pieces of metal meeting: a click, a few short rings, a knock below"""
    t = T(s); x = .9 * noise(s, 900, 9000) * np.exp(-t / .006)
    for f, a, d in ((1130, .55, .020), (1890, .40, .016), (2740, .32, .012), (4210, .20, .009)):
        x += metal * a * np.sin(2 * np.pi * f * pitch * t + rng.uniform(0, 6)) * np.exp(-t / d)
    return x + .8 * np.sin(2 * np.pi * 210 * pitch * t) * np.exp(-t / .018)


def save(name, x, peak=.92):
    n = int(.004 * R); x[-n:] *= np.linspace(1, 0, n); x = np.tanh(x * 1.0); x = x / np.abs(x).max() * peak
    with wave.open(f'{OUT}/{name}.wav', 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(R); w.writeframes((x * 32767).astype('<i2').tobytes())
    print(name, f'{len(x) / R:.2f} s')


# the shot: a crack, a thump that drops, the blast, a bright falling zap over it, and the echo
o = np.zeros(int(1.05 * R))
t = T(.09); put(o, noise(.09, 1500, 12000) * np.exp(-t / .010), 0, 1.5)
t = T(.40); put(o, sweep(.40, 150, 38, .55) * np.exp(-t / .110), 0, 2.2)
t = T(.45); put(o, noise(.45, 70, 1500) * np.exp(-t / .075), .001, 2.4)
t = T(.22); put(o, np.sin(3.0 * sweep(.22, 1900, 210, .7) + 2 * np.pi * np.cumsum(700 * np.exp(-t / .06) + 160) / R) * np.exp(-t / .050), .002, .55)
t = T(1.0); put(o, noise(1.0, 90, 900) * (1 - np.exp(-t / .03)) * np.exp(-t / .24), .02, .55)
save('scattergun-fire', o)

# the pump: back, forward
o = np.zeros(int(.42 * R))
put(o, noise(.11, 1200, 6000) * np.hanning(int(.11 * R)), .012, .28)
put(o, clack(pitch=.92), .005); put(o, clack(pitch=.85), .115, .9)
put(o, noise(.10, 1400, 7000) * np.hanning(int(.10 * R)), .165, .28)
put(o, clack(.12, 1.08), .265, 1.15)
save('scattergun-pump', o, .85)

# out of the roof: a servo winding up, a clank as it locks, then the pump
t = T(.36); servo = lambda a, b: (np.tanh(2.2 * sweep(.36, a, b)) * .45 + .30 * sweep(.36, a * 4.02, b * 4.02) + .16 * noise(.36, 800, 5000)) * np.minimum(1, np.minimum(t / .03, (.36 - t) / .03))
o = np.zeros(int(.92 * R)); put(o, servo(95, 260), 0, .8); put(o, clack(.12, .70), .33, 1.3); put(o, clack(pitch=.90), .44, .9); put(o, clack(.12, 1.08), .60, 1.1)
save('scattergun-equip', o, .80)

# back into it
o = np.zeros(int(.52 * R)); put(o, clack(pitch=.8), 0, .7); put(o, servo(250, 90), .02, .8); put(o, clack(.12, .62), .37, 1.3)
save('scattergun-stow', o, .75)

# a pellet on metal
o = np.zeros(int(.10 * R)); put(o, clack(.10, 1.7), 0); t = T(.10); put(o, sweep(.10, 3400, 1500) * np.exp(-t / .02), 0, .4)
save('fx/pellet-hit', o, .7)

# ---- for gadgets anyone makes: a sound for each kind of shot, what goes off, and out of the roof and back
def shot(name, s, parts, peak=.9):
    o = np.zeros(int(s * R)); [put(o, x, at, g) for x, at, g in parts]; save('fx/' + name, o, peak)


t = T(.30); blast = np.sin(2.2 * sweep(.30, 2600, 160, .6) + 2 * np.pi * np.cumsum(1500 * np.exp(-t / .05) + 180) / R) * np.exp(-t / .075)
t2 = T(.20); shot('blaster', .42, [(blast, 0, 1.4), (noise(.20, 300, 4000) * np.exp(-t2 / .03), 0, .6), (sweep(.20, 260, 70) * np.exp(-t2 / .06), 0, 1.0)])
t = T(.12); shot('rapid', .24, [(noise(.12, 900, 9000) * np.exp(-t / .010), 0, 1.5), (sweep(.12, 190, 60, .6) * np.exp(-t / .045), 0, 1.8), (noise(.12, 150, 1500) * np.exp(-t / .03), 0, 1.4), (clack(.09, 1.3, .5), .045, .35)])
t = T(.9); whoosh = noise(.9, 250, 3800) * np.minimum(1, t / .05) * np.exp(-t / .28)
t2 = T(.25); shot('launch', 1.0, [(whoosh, .02, 1.6), (sweep(.25, 170, 48, .6) * np.exp(-t2 / .08), 0, 1.8), (noise(.25, 700, 8000) * np.exp(-t2 / .02), 0, .9)])
t = T(.30); shot('thump', .5, [(sweep(.30, 210, 62, .5) * np.exp(-t / .07), 0, 2.0), (noise(.30, 200, 1400) * np.exp(-t / .035), 0, 1.0), (clack(.09, .8, .7), .16, .5)])
shot('drop', .4, [(clack(.12, .75), 0, .9), (clack(.09, 1.2, .8), .10, .5), (np.sin(2 * np.pi * 1750 * T(.05)) * np.hanning(int(.05 * R)), .20, .5), (np.sin(2 * np.pi * 2350 * T(.05)) * np.hanning(int(.05 * R)), .27, .5)], .7)
t = T(1.5); t2 = T(.7)
shot('boom', 1.6, [(noise(.7, 60, 1100) * np.exp(-t2 / .13), 0, 2.6), (sweep(.7, 120, 27, .5) * np.exp(-t2 / .20), 0, 2.6), (noise(1.5, 70, 700) * np.exp(-t / .38), .03, 1.1), (noise(.7, 1500, 9000) * np.exp(-t2 / .03), 0, 1.1), (noise(1.5, 1800, 7000) * np.exp(-t / .30) * (rng.random(len(t)) > .985), .08, .5)], .95)
t = T(.22); up = lambda a, b: (np.tanh(2.2 * sweep(.22, a, b)) * .45 + .3 * sweep(.22, a * 4.02, b * 4.02) + .16 * noise(.22, 800, 5000)) * np.minimum(1, np.minimum(t / .02, (.22 - t) / .02))
shot('out', .42, [(up(110, 300), 0, .8), (clack(.12, .75), .20, 1.2)], .75)
shot('in', .34, [(clack(.09, .85), 0, .6), (up(290, 110), .01, .8), (clack(.10, .65), .20, 1.0)], .7)
