/* port: a level's weather: rain, snow, a blizzard, a sandstorm, smog. It goes with any time of day (Port_Daylight.c,
 * whose light, fog and sky it changes) and with the world's own.
 *
 * What falls or blows is a box of drops around each camera: every one has a place in it for good, moves with the
 * wind, and comes back in on the other side, so there is no bookkeeping and any speed or number looks the same. None
 * is drawn under a roof, a bridge or in a tunnel: the heights of the world's highest surfaces are known
 * (Port_SkyRoof). Where rain meets the ground, near the camera, it splashes.
 *
 * Its sound is made here too, from noise: nothing is recorded.
 *
 * It is only seen and heard: grip, and what other cars see, are the game's. */
#include <SDL3/SDL.h>
#include <math.h>
#include "common.h"
#include "World.h"
#include "Gfx.h"
#include "gx.h"
#include "port.h"
#include "Port_Sky.h"

void Render_StateBlendMode(u32 mode);
void Render_SetTextureHandle(u16 id);
void Gfx_SetWorldMatrix(f32 (*matrix)[4]);
GfxWindow *GetRenderWindow(void);
s32 Gfx_GetRenderWindowIndex(void);
extern u32 g_iDeltaTimeMS;
extern s32 g_sfxvol;
int Port_ViewerOn(void);

static const Weather s_kinds[] = {
    /* name     cover  sun    dim    tint                      fog             over   lies   its colour               wet */
    { "rain", 0.92f, 0.10f, 0.84f, { 0.90f, 0.97f, 1.06f }, 60.0f, 2100.0f, 0.10f, 0.0f, { 0.0f }, 1.0f,
      3300, 640.0f, 70.0f, 290.0f, 0.24f, 0.036f, 0.36f, 0.0f, 0, 0.0f, 0.0f },
    { "snow", 0.88f, 0.16f, 0.98f, { 0.98f, 1.01f, 1.05f }, 40.0f, 1700.0f, 0.22f, 0.75f, { 1.0f, 1.0f, 1.0f }, 0.0f,
      3600, 46.0f, 26.0f, 230.0f, 0.62f, 0.0f, 0.95f, 10.0f, 0, 0.0f, 0.0f },
    { "blizzard", 1.0f, 0.0f, 0.88f, { 1.0f, 1.02f, 1.05f }, 5.0f, 560.0f, 0.82f, 1.0f, { 1.0f, 1.0f, 1.0f }, 0.0f,
      4800, 85.0f, 360.0f, 250.0f, 0.62f, 0.024f, 0.85f, 14.0f, 40, 105.0f, 0.17f },
    { "sandstorm", 1.0f, 0.12f, 0.80f, { 1.22f, 0.90f, 0.55f }, 5.0f, 500.0f, 0.88f, 0.42f, { 1.0f, 0.74f, 0.44f }, 0.0f,
      3400, 14.0f, 430.0f, 260.0f, 0.26f, 0.042f, 0.55f, 12.0f, 56, 120.0f, 0.24f },
    { "smog", 0.45f, 0.30f, 0.84f, { 1.05f, 0.99f, 0.78f }, 10.0f, 860.0f, 0.42f, 0.0f, { 0.0f }, 0.0f,
      0, 0.0f, 16.0f, 300.0f, 0.0f, 0.0f, 0.0f, 0.0f, 30, 150.0f, 0.10f },
};

const Weather *Port_WeatherNamed(const char *name) {
    u32 i;

    for (i = 0; name != NULL && i < SDL_arraysize(s_kinds); i++) {
        if (SDL_strcmp(name, s_kinds[i].name) == 0) {
            return &s_kinds[i];
        }
    }
    return NULL;
}

enum { MAX_DROPS = 5200, MAX_PUFFS = 80, MAX_SPLASHES = 220, BATCH = 1024 };

typedef struct Splash {
    f32 pos[3];
    f32 age, life;
} Splash;

static struct {
    const Weather *kind;
    f32 strength, wind[2];      /* which way it blows, x and z */
    f64 time;                   /* seconds */
    int window;                 /* the last drawn */
    volatile u64 drawnAt;       /* ms */
    f32 place[MAX_DROPS][4];    /* 0..1; the last: how fast, how it sways */
    int placed;
    f32 eye[5][3], eyeSpeed[5][3];  /* each window's camera */
    u64 eyeAt[5];
    Splash splash[MAX_SPLASHES];
    u32 random;
    /* for the mixer */
    volatile f32 loud, open;    /* 0..1; under a roof the sound is dull */
    volatile int sound;         /* 1 + the kind's number */
} w;

static f32 Random(void) {
    w.random = w.random * 1664525u + 1013904223u;
    return (w.random >> 8) * (1.0f / 16777216.0f);
}

void Port_WeatherSet(const Weather *kind, f32 strength, f32 from) {
    w.kind = kind;
    w.strength = strength;
    w.wind[0] = -sinf(from * 0.017453293f);
    w.wind[1] = -cosf(from * 0.017453293f);
    if (kind == NULL) {
        w.sound = 0;
    }
    SDL_zeroa(w.splash);
    if (!w.placed) {
        int i, k;

        w.random = 12345;
        for (i = 0; i < MAX_DROPS; i++) {
            for (k = 0; k < 4; k++) {
                w.place[i][k] = Random();
            }
        }
        w.placed = 1;
    }
}

const Weather *Port_WeatherNow(f32 *strength) {
    if (strength != NULL) {
        *strength = w.kind != NULL ? w.strength : 0.0f;
    }
    return w.kind;
}

/* ---- drawing ------------------------------------------------------------------- */

static struct {
    f32 pos[BATCH * 4][4];
    f32 uv[BATCH * 4][2];
    u32 clr[BATCH * 4];
    u16 idx[BATCH * 6];
    int n, ready;
} q;

static void Flush(void) {
    GXPortMesh mesh;

    if (q.n > 0) {
        SDL_zero(mesh);
        mesh.pos = (const u8 *)q.pos;
        mesh.uv = (const u8 *)q.uv;
        mesh.clr = (const u8 *)q.clr;
        mesh.posStride = 16;
        mesh.uvStride = 8;
        mesh.clrStride = 4;
        GX_PortDrawIndexed(&mesh, GX_TRIANGLES, q.idx, (u32)q.n * 6, GX_PORT_USE_CLR | GX_PORT_CLR_ALPHA | GX_PORT_USE_UV | GX_PORT_NOCULL);
    }
    q.n = 0;
}

/* A quadrilateral at c, reaching a and b to either side. */
static void Card(const f32 *c, const f32 *a, const f32 *b, const f32 *rgb, f32 alpha) {
    static const s8 corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    u8 col[4];
    int i, k, at;

    if (!q.ready) {
        for (i = 0; i < BATCH; i++) {
            static const u8 of[6] = { 0, 1, 2, 0, 2, 3 };

            for (k = 0; k < 6; k++) {
                q.idx[i * 6 + k] = (u16)(i * 4 + of[k]);
            }
        }
        q.ready = 1;
    }
    if (q.n == BATCH) {
        Flush();
    }
    for (k = 0; k < 3; k++) {
        col[k] = (u8)SDL_clamp(rgb[k] * 255.0f, 0.0f, 255.0f);
    }
    col[3] = (u8)SDL_clamp(alpha * 255.0f, 0.0f, 255.0f);
    if (col[3] == 0) {
        return;
    }
    at = q.n++ * 4;
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 3; k++) {
            q.pos[at + i][k] = c[k] + a[k] * corner[i][0] + b[k] * corner[i][1];
        }
        q.uv[at + i][0] = 0.5f + 0.5f * corner[i][0];
        q.uv[at + i][1] = 0.5f + 0.5f * corner[i][1];
        SDL_memcpy(&q.clr[at + i], col, 4);
    }
}

static f32 Wrap(f64 v, f32 half) {      /* into -half .. half */
    f64 size = 2.0 * half;

    v = fmod(v + half, size);
    return (f32)(v < 0.0 ? v + size - half : v - half);
}

static f32 Length(const f32 *v) {
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

static void Cross(const f32 *a, const f32 *b, f32 *out) {
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

/* How fast a window's camera goes: drops lean towards a car that drives into them. */
static const f32 *EyeSpeed(int window, const f32 *eye) {
    u64 now = SDL_GetTicksNS();
    f32 dt = (now - w.eyeAt[window]) * 1e-9f;
    int k;

    if (dt > 0.004f) {
        for (k = 0; k < 3; k++) {
            f32 v = (eye[k] - w.eye[window][k]) / dt;

            v = dt > 0.25f || fabsf(v) > 2500.0f ? 0.0f : v;
            w.eyeSpeed[window][k] += (v - w.eyeSpeed[window][k]) * SDL_min(dt * 8.0f, 1.0f);
            w.eye[window][k] = eye[k];
        }
        w.eyeAt[window] = now;
    }
    return w.eyeSpeed[window];
}

static void Drops(const Weather *kind, const GfxWindow *win, const f32 *eye, const f32 *going, const f32 *rgb) {
    int n = SDL_min((int)(kind->drops * w.strength), MAX_DROPS), i, k;
    f32 half[3] = { kind->reach, kind->reach * 0.62f, kind->reach };
    f32 gust = 1.0f + 0.25f * sinf((f32)fmod(w.time * 0.7, 6.283185307)) + 0.12f * sinf((f32)fmod(w.time * 2.3, 6.283185307));
    f32 speed[3] = { w.wind[0] * kind->wind, -kind->fall, w.wind[1] * kind->wind };
    const f32 *side = &win->cameraAt.x, *up = &win->cameraUp.x;

    for (i = 0; i < n; i++) {
        const f32 *p = w.place[i];
        f32 fast = 0.78f + 0.44f * p[3], d[3], at[3], v[3], a[3], b[3], len, dist, alpha, phase = p[3] * 40.0f + p[0] * 6.0f;

        for (k = 0; k < 3; k++) {
            v[k] = speed[k] * fast;
            d[k] = Wrap((f64)p[k] * 2.0 * half[k] + (f64)v[k] * w.time - eye[k], half[k]);
        }
        if (kind->sway > 0.0f) {
            d[0] += kind->sway * sinf((f32)fmod(w.time * (0.6 + p[1]), 6.283185307) + phase);
            d[2] += kind->sway * cosf((f32)fmod(w.time * (0.5 + p[2]), 6.283185307) + phase);
        }
        /* (win->cameraRight looks ahead: the names are the game's) */
        if (d[0] * win->cameraRight.x + d[1] * win->cameraRight.y + d[2] * win->cameraRight.z < 3.0f) {
            continue;
        }
        dist = Length(d);
        alpha = kind->alpha * SDL_min((kind->reach - dist) / (kind->reach * 0.3f), 1.0f) * SDL_min((dist - 5.0f) / 14.0f, 1.0f);
        if (alpha <= 0.02f) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            at[k] = eye[k] + d[k];
        }
        if (at[1] < Port_SkyRoof(at[0], at[2])) {
            continue;
        }
        if (kind->streak > 0.0f) {
            f32 width = kind->size * (0.55f + dist * 0.0030f);

            for (k = 0; k < 3; k++) {
                a[k] = (v[k] * (k == 1 ? 1.0f : gust) - going[k] * 0.55f) * kind->streak * 0.5f;
            }
            len = Length(a);
            if (len > 30.0f) {
                for (k = 0; k < 3; k++) {
                    a[k] *= 30.0f / len;
                }
            }
            Cross(a, d, b);
            len = Length(b);
            if (len < 1e-4f) {
                continue;
            }
            for (k = 0; k < 3; k++) {
                b[k] *= width / len;
            }
        } else {
            f32 size = kind->size * (0.6f + 0.7f * p[1]);

            for (k = 0; k < 3; k++) {
                a[k] = side[k] * size;
                b[k] = up[k] * size;
            }
        }
        Card(at, a, b, rgb, alpha);
    }
    Flush();
}

static void Puffs(const Weather *kind, const GfxWindow *win, const f32 *eye, const f32 *rgb) {
    int n = SDL_min((int)(kind->puffs * SDL_min(w.strength, 1.6f)), MAX_PUFFS), i, k;
    f32 half = 420.0f;

    for (i = 0; i < n; i++) {
        const f32 *p = w.place[MAX_DROPS - 1 - i];
        f32 v = kind->wind * (0.35f + 0.5f * p[3]), d[3], at[3], a[3], b[3], dist, alpha, size = kind->puffSize * (0.6f + 0.8f * p[1]);
        f32 turn = p[0] * 6.283f + (f32)fmod(w.time * (p[2] - 0.5) * 0.3, 6.283185307), c = cosf(turn) * size, sn = sinf(turn) * size;

        d[0] = Wrap((f64)p[0] * 2.0 * half + (f64)(w.wind[0] * v) * w.time - eye[0], half);
        d[2] = Wrap((f64)p[2] * 2.0 * half + (f64)(w.wind[1] * v) * w.time - eye[2], half);
        d[1] = (p[1] - 0.35f) * 130.0f;
        dist = Length(d);
        if (d[0] * win->cameraRight.x + d[1] * win->cameraRight.y + d[2] * win->cameraRight.z < 20.0f) {
            continue;
        }
        alpha = kind->puffAlpha * SDL_min(w.strength, 1.4f) * SDL_clamp((half - dist) / 130.0f, 0.0f, 1.0f) * SDL_clamp((dist - 40.0f) / 130.0f, 0.0f, 1.0f);
        for (k = 0; k < 3; k++) {
            at[k] = eye[k] + d[k];
            a[k] = (&win->cameraAt.x)[k] * c + (&win->cameraUp.x)[k] * sn;
            b[k] = (&win->cameraUp.x)[k] * c - (&win->cameraAt.x)[k] * sn;
        }
        if (alpha > 0.004f && at[1] > Port_SkyRoof(at[0], at[2]) - size * 0.3f) {
            Card(at, a, b, rgb, alpha);
        }
    }
    Flush();
}

/* New splashes about the camera, and the old ones on. */
static void Splashes(const GfxWindow *win, const f32 *eye, f32 dt, const f32 *rgb, int move) {
    static const f32 down[3] = { 0.0f, -1.0f, 0.0f };
    int i, made = 0;

    for (i = 0; i < MAX_SPLASHES; i++) {
        Splash *sp = &w.splash[i];
        f32 a[3] = { 0.0f, 0.0f, 0.0f }, b[3] = { 0.0f, 0.0f, 0.0f }, size, t;

        if (move) {
            sp->age += dt;
            if (sp->age >= sp->life && made < 26 && i < (int)(MAX_SPLASHES * SDL_min(w.strength, 1.0f))) {
                f32 r = 12.0f + 130.0f * Random(), turn = (Random() - 0.5f) * 1.9f, ahead = atan2f(win->cameraRight.x, win->cameraRight.z);
                f32 x = eye[0] + r * sinf(ahead + turn), z = eye[2] + r * cosf(ahead + turn), top = Port_SkyRoof(x, z);
                f32 from[3] = { x, SDL_min(top + 6.0f, eye[1] + 220.0f), z }, h;

                made++;
                sp->age = 0.0f;
                sp->life = 0.0f;
                if (top > -1e8f && from[1] >= top && (h = Port_SkyNearest(from, down, 400.0f)) < 400.0f) {
                    sp->pos[0] = x;
                    sp->pos[1] = from[1] - h + 0.25f;
                    sp->pos[2] = z;
                    sp->life = 0.16f + 0.16f * Random();
                }
            }
        }
        if (sp->age >= sp->life || sp->life <= 0.0f) {
            continue;
        }
        t = sp->age / sp->life;
        size = 0.20f + 1.05f * t;
        a[0] = size;
        b[2] = size;
        Card(sp->pos, a, b, rgb, 0.38f * (1.0f - t));
    }
    Flush();
}

void Port_WeatherDraw(void) {
    const Weather *kind = w.kind;
    const GfxWindow *win = GetRenderWindow();
    f32 eye[3] = { win->cameraPos.x, win->cameraPos.y, win->cameraPos.z }, rgb[3], grey = Port_SkyGrey(), dt = 0.0f;
    const f32 *air = Port_SkyAir(), *going;
    int window = SDL_clamp(Gfx_GetRenderWindowIndex(), 0, 4), k, first;

    if (kind == NULL || !Port_SkyRead() || !Port_SkyHas()) {
        w.sound = 0;
        return;
    }
    first = window <= w.window;     /* (a split screen's are drawn in order) */
    w.window = window;
    if (first) {
        u64 now = SDL_GetTicks();

        /* the game's time, which stands still while it is paused; the editor's 3D view has only the clock's */
        dt = SDL_min(Port_ViewerOn() ? (now - w.drawnAt) * 0.001f : g_iDeltaTimeMS * 0.001f, 0.1f);
        w.time += dt;
        w.drawnAt = now;
        w.loud = SDL_min(w.strength, 1.5f) * (dt > 0.0f ? 1.0f : 0.35f);
        w.open = eye[1] > Port_SkyRoof(eye[0], eye[2]) ? 1.0f : 0.0f;
        w.sound = 1 + (int)(kind - s_kinds);
    }
    going = EyeSpeed(window, eye);
    g_state.worldIsIdentity = 0;    /* (the sprites drawn before leave the camera's own) */
    Gfx_SetWorldMatrix(NULL);
    Render_StateBlendMode(5);
    if (kind->puffs > 0) {
        for (k = 0; k < 3; k++) {
            rgb[k] = SDL_min(air[k] * 1.06f, 1.0f);
        }
        Render_SetTextureHandle(Port_SkyPicture(PORT_PIC_PUFF));
        Puffs(kind, win, eye, rgb);
    }
    if (kind->drops > 0) {
        for (k = 0; k < 3; k++) {
            /* snow is white in what light there is; rain has the sky's, a little brighter; sand its own */
            rgb[k] = kind->lying[2] > 0.8f ? 0.20f + 1.05f * grey : kind->wet > 0.0f ? air[k] * 0.8f + 0.16f + 0.12f * grey : SDL_min(air[k] * 1.25f, 1.0f);
        }
        Render_SetTextureHandle(Port_SkyPicture(PORT_PIC_DOT));
        Drops(kind, win, eye, going, rgb);
    }
    if (kind->wet > 0.0f) {
        Render_SetTextureHandle(Port_SkyPicture(PORT_PIC_RING));
        Splashes(win, eye, dt, rgb, first);
    }
}

/* ---- its sound -------------------------------------------------------------------- */

/* Filters over white noise: rain is hiss with single drops in it, wind a narrow band that wanders, sand both. */
typedef struct Band {
    f32 low, band;
} Band;

static f32 Filter(Band *b, f32 in, f32 f, f32 q1, int which) {     /* a state variable filter: 0 low, 1 band, 2 high */
    f32 high = in - b->low - q1 * b->band;

    b->band += f * high;
    b->low += f * b->band;
    return which == 0 ? b->low : which == 1 ? b->band : high;
}

void Port_WeatherMix(float *out, int n) {
    static f32 level, dull = 1.0f, lfo[3], tick[2], tickFade[2], part[3];
    static Band rain[2], body[2], gale[2], howl[2], last[2];
    static u32 seed = 77;
    int kind = w.sound - 1, i, c;
    f32 want = kind >= 0 && SDL_GetTicks() - w.drawnAt < 400 ? w.loud : 0.0f, volume = SDL_clamp(g_sfxvol / 32767.0f, 0.0f, 1.0f);
    const Weather *k = kind >= 0 ? &s_kinds[kind] : NULL;
    /* rain's, the wind's, the hiss of what it carries */
    f32 aim[3] = { k != NULL && k->wet > 0.0f ? 1.0f : 0.0f,
                   k == NULL ? 0.0f : k->wind > 300.0f ? 1.0f : k->lying[2] > 0.8f ? 0.22f : k->wet > 0.0f ? 0.12f : 0.10f,
                   k != NULL && k->wind > 400.0f ? 1.0f : k != NULL && k->wind > 300.0f ? 0.45f : 0.0f };

    if (kind < 0 && level < 1e-4f) {
        level = 0.0f;
        return;
    }
    for (i = 0; i < n; i++) {
        f32 f1, f2;

        level += (want - level) * 0.00004f;
        dull += ((w.open > 0.5f ? 1.0f : 0.0f) - dull) * 0.00012f;
        for (c = 0; c < 3; c++) {
            part[c] += (aim[c] - part[c]) * 0.00005f;
        }
        lfo[0] += 6.2831853f * 0.13f / 48000.0f;
        lfo[1] += 6.2831853f * 0.31f / 48000.0f;
        lfo[2] += 6.2831853f * 0.071f / 48000.0f;
        for (c = 0; c < 3; c++) {
            lfo[c] = lfo[c] > 6.2831853f ? lfo[c] - 6.2831853f : lfo[c];
        }
        f1 = 0.5f + 0.28f * sinf(lfo[0]) + 0.22f * sinf(lfo[1] + 1.3f);         /* how hard it blows, 0..1 */
        f2 = 0.5f + 0.5f * sinf(lfo[2]);
        for (c = 0; c < 2; c++) {
            f32 white, x = 0.0f;

            seed = seed * 1664525u + 1013904223u;
            white = (f32)(s32)seed * (1.0f / 2147483648.0f);
            if (part[0] > 0.001f) {
                if ((seed >> 4 & 0xFFF) < 3) {
                    tick[c] = 0.5f + 0.5f * (seed >> 20) * (1.0f / 4096.0f);
                    tickFade[c] = tick[c];
                }
                tickFade[c] *= 0.996f;
                x += part[0] * (Filter(&rain[c], white, 0.55f, 0.9f, 1) * 0.075f + Filter(&body[c], white, 0.045f, 0.8f, 0) * 0.16f +
                                white * tickFade[c] * 0.035f);
            }
            if (part[1] > 0.001f) {
                f32 f = 0.012f + 0.022f * f1 + 0.004f * c;

                x += part[1] * (0.35f + 0.65f * f1) * (Filter(&gale[c], white, f, 0.45f, 0) * 0.52f +
                                                       Filter(&howl[c], white, 0.040f + 0.030f * f1 + 0.02f * f2, 0.09f, 1) * 0.110f);
            }
            if (part[2] > 0.001f) {
                x += part[2] * (0.4f + 0.6f * f1) * white * 0.034f;
            }
            /* under a roof: what comes in round the corner */
            x = Filter(&last[c], x, 0.06f + 0.84f * dull, 1.2f, 0) * (0.45f + 0.55f * dull);
            out[i * 2 + c] += x * level * volume;
        }
    }
}
