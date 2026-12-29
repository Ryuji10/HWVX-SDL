/* Colour recipes on textures (gx_texmod.h). */
#include <SDL3/SDL.h>
#include "gx_texmod.h"

static GXTexMod *s_mods;
static u32 s_cap;
u32 g_gxTexMods;

static u32 KeyOf(u32 key, const void *p, size_t n) {
    const u8 *b = p;

    for (; n > 0; n--) {
        key = (key ^ *b++) * 0x01000193u;
    }
    return key;
}

u32 GX_TexModKey(const GXTexMod *mod) {
    u32 key = KeyOf(0x811C9DC5u, mod->m, sizeof(mod->m));

    return (mod->numPaint > 0 ? KeyOf(key, mod->paint, (size_t)mod->numPaint * sizeof(*mod->paint)) : key) | 1;
}

void GX_TexModSet(void *image, const f32 m[12], void *owner) {
    u32 h = HND(image), i;
    GXTexMod *e = NULL;

    if (image == NULL) {
        return;
    }
    for (i = 0; i < g_gxTexMods; i++) {
        if (s_mods[i].image == h) {
            e = &s_mods[i];
        }
    }
    if (e == NULL) {
        if (g_gxTexMods == s_cap) {
            GXTexMod *p = SDL_realloc(s_mods, (s_cap + 16) * sizeof(*p));

            if (p == NULL) {
                return;
            }
            s_mods = p;
            s_cap += 16;
        }
        e = &s_mods[g_gxTexMods++];
    }
    SDL_zerop(e);
    e->image = h;
    e->owner = owner;
    SDL_memcpy(e->m, m, sizeof(e->m));
    e->key = GX_TexModKey(e);
}

void GX_TexModClear(void *owner) {
    u32 i = 0;

    while (i < g_gxTexMods) {
        if (s_mods[i].owner == owner) {
            s_mods[i] = s_mods[--g_gxTexMods];
        } else {
            i++;
        }
    }
}

const GXTexMod *GX_TexModFind(u32 image) {
    u32 i;

    for (i = 0; i < g_gxTexMods; i++) {
        if (s_mods[i].image == image) {
            return &s_mods[i];
        }
    }
    return NULL;
}

/* ---- the paints ------------------------------------------------------------ */

typedef struct Hsv {
    f32 h, s, v;                /* h: degrees */
} Hsv;

static Hsv ToHsv(const f32 c[3]) {
    f32 hi = SDL_max(c[0], SDL_max(c[1], c[2])), lo = SDL_min(c[0], SDL_min(c[1], c[2])), d = hi - lo;
    Hsv o = { 0.0f, 0.0f, hi };

    if (d > 1e-5f) {
        o.s = d / hi;
        o.h = hi == c[0] ? (c[1] - c[2]) / d : hi == c[1] ? 2.0f + (c[2] - c[0]) / d : 4.0f + (c[0] - c[1]) / d;
        o.h = o.h < 0.0f ? (o.h + 6.0f) * 60.0f : o.h * 60.0f;
    }
    return o;
}

static void FromHsv(Hsv p, f32 c[3]) {
    int k;

    for (k = 0; k < 3; k++) {
        f32 t = p.h / 60.0f + (k == 0 ? 5.0f : k == 1 ? 3.0f : 1.0f), a;

        t -= 6.0f * SDL_floorf(t / 6.0f);
        a = SDL_min(t, 4.0f - t);
        a = a < 0.0f ? 0.0f : a > 1.0f ? 1.0f : a;
        c[k] = p.v - p.v * p.s * a;
    }
}

static f32 Rise(f32 a, f32 b, f32 x) {
    x = (x - a) / (b - a);
    x = x < 0.0f ? 0.0f : x > 1.0f ? 1.0f : x;
    return x * x * (3.0f - 2.0f * x);
}

#define GREY 0.18f              /* less saturated than this, a paint has no hue: white, silver, black */

static void Paint(const GXTexPaint *p, Hsv from, Hsv to, f32 c[3]) {
    Hsv x = ToHsv(c);
    f32 w, n[3], k, shine = 0.25f + 0.75f * to.v;       /* how white a dark paint's lights get */
    int i;

    if (from.s >= GREY) {
        f32 off = x.h - from.h;

        off -= 360.0f * SDL_floorf(off / 360.0f + 0.5f);
        w = (1.0f - Rise(p->range * 0.6f, p->range, SDL_fabsf(off))) * Rise(0.12f, 0.35f, x.s);
        if (w <= 0.0f) {
            return;
        }
        x.h = to.h + off * 0.5f;
        x.s = SDL_min(x.s * to.s / from.s, 1.0f);
        k = x.v / SDL_max(from.v, 0.05f);
        /* lighter than the paint: towards white, not past the new colour's own top */
        x.v = k <= 1.0f ? to.v * k : to.v + (1.0f - to.v) * shine * SDL_min((k - 1.0f) / SDL_max(1.0f / from.v - 1.0f, 0.05f), 1.0f);
        FromHsv(x, n);
    } else {
        w = 1.0f - Rise(GREY * 0.6f, GREY * 1.6f, x.s);
        if (w <= 0.0f) {
            return;
        }
        k = x.v / SDL_max(from.v, 0.05f);
        for (i = 0; i < 3; i++) {
            n[i] = k <= 1.0f ? p->to[i] * k : SDL_min(p->to[i] + (1.0f - p->to[i]) * shine * (k - 1.0f), 1.0f);
        }
    }
    for (i = 0; i < 3; i++) {
        c[i] += (n[i] - c[i]) * w;
    }
}

void GX_TexModApply(const GXTexMod *mod, u8 *rgba, int w, int h, int bright) {
    const f32 *m = mod->m;
    int n = w * h, c, i;
    Hsv from[8], to[8];
    int numPaint = SDL_min(mod->numPaint, (int)SDL_arraysize(from));

    for (i = 0; i < numPaint; i++) {
        from[i] = ToHsv(mod->paint[i].from);
        to[i] = ToHsv(mod->paint[i].to);
    }
    for (; n > 0; n--, rgba += 4) {
        f32 r = rgba[0], g = rgba[1], b = rgba[2];

        for (c = 0; c < 3; c++) {
            f32 v = m[c * 4] * r + m[c * 4 + 1] * g + m[c * 4 + 2] * b + m[c * 4 + 3] * 255.0f + 0.5f;

            rgba[c] = v <= 0.0f ? 0 : v >= 255.0f ? 255 : (u8)v;
        }
        if (numPaint > 0) {
            f32 x[3];

            for (c = 0; c < 3; c++) {
                x[c] = rgba[c] / 255.0f;
                x[c] = bright ? x[c] * x[c] : x[c];
            }
            for (i = 0; i < numPaint; i++) {
                Paint(&mod->paint[i], from[i], to[i], x);
            }
            for (c = 0; c < 3; c++) {
                f32 v = (bright ? SDL_sqrtf(x[c]) : x[c]) * 255.0f + 0.5f;

                rgba[c] = v <= 0.0f ? 0 : v >= 255.0f ? 255 : (u8)v;
            }
        }
    }
}
