/* port: a level's time of day: dawn, day, sunset, dusk or night on any world, whatever hour it was made at.
 *
 * The game has no light on its worlds while it runs: each vertex has a colour, worked out when the world was made
 * (the sun and the lamps in one), and the sky is a dome with a picture. So the world is painted again:
 *
 *  - When the first quadrant of a world is ready, all of its quadrants are read once (LoadWorld), for their
 *    shapes and colours. Which way each vertex faces comes from its triangles. Rays against all of the world's
 *    triangles then say how much of the sky it sees, and how much of the sun (Cast, on all the processors: a
 *    fraction of a second).
 *  - What the world's own light was is worked out from its colours: the usual one for each way of facing (Fit).
 *    What a vertex has more than that is a lamp's, a window's or a sign's, and stays, brighter by night.
 *  - The new colour (Paint): the time's sky and sun as seen from there, plus the lamps. A place that sees no sky
 *    (a tunnel, a hall) keeps its own light, a little of the time's in it.
 *  - The game loads a quadrant when it needs it, and gets its colours then (Port_DaylightQuad): a copy.
 *
 * Nothing is worked out while a frame is drawn but the cars' light: theirs is the world's light volumes (LightManager.c),
 * put in the time's terms the same way.
 *
 * The sky: the world's own dome isn't drawn; ours is, around each camera, with one of the pictures in assets/skies or
 * the level's own. The fog takes the picture's colour at the horizon.
 *
 * Only what is drawn changes: nothing here is read by the game's rules, and online play is the same for everyone. */
#include <SDL3/SDL.h>
#include <math.h>
#include "common.h"
#include "World.h"
#include "CarA.h"
#include "Gfx.h"
#include "gx.h"
#include "jsonc.h"
#include "port.h"
#include "gx_texrep.h"
#include "gx_render.h"
#include "Port_Daylight.h"
#include "Port_Sky.h"
#include "skies_data.h"         /* the pictures (CMakeLists.txt): s_skyFiles */

#undef far                      /* (windows.h defines both, as nothing) */
#undef near

extern GXTexObj m_gxTexObjArray[];
extern f32 g_identity[4][4];
extern s32 m_cullMode;
extern s32 m_fogMode;

void Render_StateFogEnable(s32 enable);
void Render_StateCullMode(s32 mode);
void Render_StateZEnable(s32 enable);
void Render_StateZWriteEnable(s32 enable);
void Render_SetTextureHandle(u16 id);
void Gfx_SetWorldMatrix(f32 (*matrix)[4]);
GfxWindow *GetRenderWindow(void);
void GX_MeshInvalidate(const void *p, u32 size);
void GX_TexInvalidate(const void *p, u32 size);
void Render_StateAlphaBlendEnable(s32 enable);
void Render_StateBlendMode(u32 mode);
void Port_RenderBlendFog(s32 on);
void LightManager_PortSum(const Vector4 *pos, f32 *rgb);
void LightManager_PortAgain(void);

/* ---- the times -------------------------------------------------------------- */

static const Look s_looks[] = {
    { "dawn", 90.0f, 13.0f, { 0.80f, 0.52f, 0.34f }, { 0.50f, 0.50f, 0.62f }, { 0.24f, 0.21f, 0.21f }, 0.55f,
      { 0.92f, 0.90f, 0.95f }, { 0.80f, 0.68f, 0.66f }, 0.55f, 0.85f, 0.75f, 0.25f },
    { "day", 140.0f, 48.0f, { 0.86f, 0.79f, 0.64f }, { 0.48f, 0.54f, 0.63f }, { 0.30f, 0.29f, 0.25f }, 0.25f,
      { 1.0f, 1.0f, 1.0f }, { 0.68f, 0.78f, 0.88f }, 1.0f, 1.0f, 1.0f, 0.0f },
    { "sunset", 265.0f, 11.0f, { 1.00f, 0.50f, 0.18f }, { 0.50f, 0.38f, 0.44f }, { 0.26f, 0.17f, 0.14f }, 0.60f,
      { 1.0f, 0.90f, 0.82f }, { 0.86f, 0.50f, 0.30f }, 0.7f, 0.9f, 0.8f, 0.35f },
    { "dusk", 265.0f, 8.0f, { 0.22f, 0.13f, 0.18f }, { 0.27f, 0.26f, 0.42f }, { 0.11f, 0.10f, 0.14f }, 0.90f,
      { 0.80f, 0.78f, 0.90f }, { 0.34f, 0.27f, 0.42f }, 0.6f, 0.85f, 0.5f, 0.8f },
    { "night", 200.0f, 42.0f, { 0.15f, 0.19f, 0.29f }, { 0.15f, 0.19f, 0.31f }, { 0.07f, 0.08f, 0.12f }, 1.0f,
      { 0.68f, 0.70f, 0.85f }, { 0.05f, 0.07f, 0.14f }, 0.6f, 0.85f, 0.3f, 1.0f },
};

/* A world under the ground has no hours. It has moods of its own instead: what is lit there, and by what. Light
 * comes from the ceiling, off the floor, from two sides, and up from the floor's lowest places. */
typedef struct Mood {
    const char *name;
    f32 top[3], floor[3];
    f32 left[3], right[3];      /* on what faces -x and +x */
    f32 glow[3];                /* near a floor, fading with the height above it */
    f32 lamps, own;             /* how much of the lamps shows, and how much of their own colour they keep */
    f32 lamp[3];                /* the colour of the rest */
    f32 fog[3];
    f32 fogNear, fogFar;        /* of the world's own */
    f32 shine;
} Mood;

static const Mood s_moods[] = {
    /* every light on */
    { "powered", { 0.66f, 0.70f, 0.70f }, { 0.30f, 0.31f, 0.31f }, { 0.0f }, { 0.0f }, { 0.0f }, 0.9f, 1.0f, { 1.0f, 1.0f, 1.0f },
      { 0.40f, 0.44f, 0.46f }, 1.2f, 1.5f, 1.0f },
    /* the mains are off: a few lamps on what's left of the batteries */
    { "blackout", { 0.088f, 0.105f, 0.160f }, { 0.048f, 0.055f, 0.085f }, { 0.0f }, { 0.0f }, { 0.0f }, 1.0f, 0.35f, { 1.0f, 0.70f, 0.36f },
      { 0.010f, 0.012f, 0.020f }, 0.5f, 0.8f, 0.25f },
    /* the alarm */
    { "alert", { 0.42f, 0.080f, 0.072f }, { 0.15f, 0.040f, 0.040f }, { 0.0f }, { 0.0f }, { 0.0f }, 1.1f, 0.12f, { 1.0f, 0.13f, 0.07f },
      { 0.12f, 0.012f, 0.010f }, 0.5f, 0.9f, 0.5f },
    /* something is leaking, and it shines */
    { "toxic", { 0.090f, 0.120f, 0.105f }, { 0.10f, 0.19f, 0.08f }, { 0.0f }, { 0.0f }, { 0.27f, 0.62f, 0.12f }, 0.75f, 0.45f, { 0.65f, 1.0f, 0.40f },
      { 0.10f, 0.23f, 0.06f }, 0.2f, 0.75f, 0.5f },
    /* the heat comes up through the floor */
    { "meltdown", { 0.130f, 0.090f, 0.080f }, { 0.30f, 0.14f, 0.06f }, { 0.0f }, { 0.0f }, { 0.84f, 0.36f, 0.10f }, 0.8f, 0.5f, { 1.0f, 0.62f, 0.28f },
      { 0.27f, 0.105f, 0.035f }, 0.25f, 0.8f, 0.6f },
    /* somebody has a party down there */
    { "neon", { 0.12f, 0.09f, 0.25f }, { 0.09f, 0.05f, 0.17f }, { 0.04f, 0.42f, 0.60f }, { 0.62f, 0.07f, 0.46f }, { 0.12f, 0.05f, 0.30f }, 1.0f, 0.8f, { 0.9f, 0.5f, 1.0f },
      { 0.085f, 0.035f, 0.16f }, 0.6f, 1.0f, 0.8f },
};

const char *Port_DaylightTime(int i, int under) {
    if (under) {
        return i >= 0 && i < (int)SDL_arraysize(s_moods) ? s_moods[i].name : NULL;
    }
    return i >= 0 && i < (int)SDL_arraysize(s_looks) ? s_looks[i].name : NULL;
}

/* ---- what was asked for ------------------------------------------------------- */

typedef struct Want {
    const Look *look;           /* a time of day, or */
    const Mood *mood;           /* a mood; both NULL: the hour the world is made at */
    const Weather *weather;     /* or NULL */
    f32 strength, from;
    f32 brightness, haze, turn;
    char *sky;                  /* the level's own picture, or NULL */
    SkyLamp *lights;            /* the level's own lights */
    u32 numLights;
} Want;

static Want s_want;             /* of what was asked for, what is for a world like this (Fitting) */
static Want s_asked;
static f32 s_sun[4];            /* towards the sun */
/* The hour's light with the weather in it; without a time asked for, about what the world has. */
static Look s_now;
static f32 s_grey, s_air[3];    /* the hour's grey, 0..1, and the colour of its air (of the fog) */
static int s_airKnown;          /* it isn't the picture's */

static int Active(void) {
    return s_want.look != NULL || s_want.mood != NULL || s_want.weather != NULL || s_want.numLights != 0;
}

/* Another hour than the world's own, or weather: not only lights of the level's own in it. */
static int Hour(void) {
    return s_want.look != NULL || s_want.mood != NULL || s_want.weather != NULL;
}

/* For the log. */
static const char *Name(void) {
    return s_want.mood != NULL ? s_want.mood->name : s_want.look != NULL ? s_want.look->name : s_want.weather != NULL ? s_want.weather->name : s_want.numLights != 0 ? "its own lights" : "own";
}

/* ---- the world as read ---------------------------------------------------------- */

/* The vertices of one drawn level of one piece of a quadrant. */
typedef struct Piece {
    u32 quad, geom, level;      /* its place: the quadrant's number, the piece's, the level of detail's */
    u32 first, count;           /* its vertices, in the arrays below */
    u32 idx, numIdx;            /* its solid triangles */
    f32 lo[3], hi[3];
    u8 snowy;
    u8 gain;                    /* its colours are drawn 2^gain times as bright as stored */
    u8 noColours, seeThrough, glow, faced, far;
} Piece;

/* A model of the objects that stand in the quadrants: one geometry for all of its kind. */
typedef struct Model {
    Geometry *lod;              /* the drawn level */
    u32 first, count;
    u8 glow;
} Model;

#define MINE 3.0f               /* the level's own lights' sum is kept a third as bright */

typedef struct Node {
    f32 lo[3];
    u32 left;                   /* a leaf's first triangle, else the first of its two nodes */
    f32 hi[3];
    u32 count;                  /* of a leaf's triangles, 0: two nodes */
} Node;

typedef struct Tri {
    f32 a[3], e1[3], e2[3];
} Tri;


typedef struct PCVertexBuffer {     /* Render_Geometry_.c PortPCVertexBuffer */
    PTR32(u8) pos;
    PTR32(u8) clr;
    PTR32(u8) uv;
    PTR32(u8) nrm;
} PCVertexBuffer;

static struct {
    World *world;               /* NULL: nothing read */
    int failed;
    Piece *pieces;
    u32 numPieces, maxPieces;
    Model *models;
    u32 numModels, maxModels;
    u32 numVerts, maxVerts;     /* the arrays': */
    f32 (*pos)[3];
    f32 (*nrm)[3];
    u32 *own;                   /* the world's own colours */
    u32 *lit;                   /* and the time's */
    u8 *sky, *sun;              /* how much of them it sees */
    u8 *bright;                 /* how bright its texture is */
    u32 *lamp;                  /* the light of the lamps near it (r, g, b bytes) */
    u32 *mine;                  /* of the level's own lights */
    u32 *snow;                  /* the snow on it: its colour, and how thick (alpha) */
    f32 (*snowUV)[2];           /* where in its picture; made with the first snow */
    u16 *idx;                   /* the solid pieces' triangles, by their own vertices */
    u32 numIdx, maxIdx;
    f32 *roof;                  /* the highest thing over each square of the world (MakeRoof) */
    int roofW, roofH;
    f32 roofLo[2];
    Tri *tris;
    u32 numTris, maxTris;
    Node *nodes;
    u32 numNodes;
    SkyLamp *lamps;
    u32 numLamps;
    f32 base[9][3];             /* the world's own light by the way it faces (Fit), 0..255 */
    int cast;                   /* `sky` and `sun` are worked out, */
    f32 castFor[2];             /* for this sun */
    int mineCast;               /* `mine` too */
    int hasSky;                 /* it has a sky: the sun gets in */
    const void *hidden[8];
    int numHidden;
    f32 carBase[3];             /* the light volumes' usual sum */
    f64 texSum, texArea;        /* how bright its textures are: the sum over its triangles, by area */
    f32 exposure;               /* what the time's light is multiplied by for that (Paint) */
    f32 boost;                  /* and the level's own lights' */
    int gain;                   /* Piece.gain of those no light of the level's own is by */
    int modelsLit;              /* the models have s.lit's colours */
} s;

static int s_painting;          /* the quadrants are being read here: not the game's */

static void *Grow(void *p, u32 *max, u32 need, size_t size) {
    u32 n = *max;
    void *q;

    if (need <= n && p != NULL) {
        return p;
    }
    while (n < need) {
        n = n ? n * 2 : 256;
    }
    q = SDL_realloc(p, n * size);
    if (q != NULL) {
        *max = n;
    }
    return q;
}

static int GrowVerts(u32 need) {
    u32 max = s.maxVerts, was = s.maxVerts;
    void *p;

#define GROW(field) \
    max = was; \
    if ((p = Grow(s.field, &max, need, sizeof(*s.field))) == NULL) { \
        return 0; \
    } \
    s.field = p;
    GROW(pos)
    GROW(nrm)
    GROW(own)
    GROW(lit)
    GROW(sky)
    GROW(sun)
    GROW(bright)
    GROW(lamp)
    GROW(snow)
    GROW(mine)
#undef GROW
    s.maxVerts = max;
    return 1;
}

static u32 VertexCount(const Geometry *lod) {
    const GeometryGroup *grp = GETP(lod->groups);
    u32 g, k, n = 0;

    for (g = 0; g < lod->numGroups; g++) {
        const u16 *ix = (const u16 *)GETP(grp[g].displayList);

        for (k = 0; ix != NULL && k < grp[g].dlSize * 3; k++) {
            n = ix[k] + 1u > n ? ix[k] + 1u : n;
        }
    }
    return n;
}

/* A texture's average brightness, 0..1. */
static f32 Brightness(u32 id) {
    static struct { u32 image; f32 mean; } known[PORT_MAX_TEXTURES];
    const GXTexObj *obj;
    GXPortTexInfo t;
    int level, w, h, i;
    u64 sum = 0;
    u8 *px;

    if (id >= PORT_MAX_TEXTURES) {
        return -1.0f;
    }
    obj = &m_gxTexObjArray[id];
    if (obj->dummy[0] == 0 || !GX_PortTexObjInfo(obj, &t)) {
        return -1.0f;
    }
    if (known[id].image == obj->dummy[0]) {
        return known[id].mean;
    }
    for (level = 0; level + 1 < t.levels && (t.w >> level) > 32; level++) {
    }
    w = SDL_max(t.w >> level, 1);
    h = SDL_max(t.h >> level, 1);
    if ((px = SDL_malloc((size_t)w * h * 4)) == NULL || !GX_PortDecodeTexObj(obj, level, px)) {
        SDL_free(px);
        return -1.0f;
    }
    for (i = 0; i < w * h; i++) {
        sum += px[i * 4] * 77 + px[i * 4 + 1] * 151 + px[i * 4 + 2] * 28;
    }
    SDL_free(px);
    known[id].image = obj->dummy[0];
    known[id].mean = (f32)((f64)sum / ((f64)w * h * 256.0 * 255.0));
    return known[id].mean;
}

static f32 Dot(const f32 *a, const f32 *b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static f32 Unit(f32 *v) {
    f32 len = sqrtf(Dot(v, v));

    if (len > 1e-12f) {
        v[0] /= len, v[1] /= len, v[2] /= len;
    }
    return len;
}

/* A drawn level's vertices into the arrays, facing the way its triangles do; opaque ones to the triangles rays hit.
 * Returns whether it was read. */
static int ReadLevel(const Geometry *lod, u32 first, u32 count, int solid, u8 *seeThrough, u8 *glow) {
    const PCVertexBuffer *vb = (const PCVertexBuffer *)GETP(lod->lodDistances);
    const GeometryGroup *grp = GETP(lod->groups);
    int twoSided = lod->portLayout == PORT_LAYOUT_INDEXED_NOCULL;
    u32 g, k, c;

    if (!GrowVerts(first + count)) {
        return 0;
    }
    for (k = 0; k < count; k++) {
        const f32 *p = (const f32 *)(GETP(vb->pos) + k * 16);

        for (c = 0; c < 3; c++) {
            s.pos[first + k][c] = p[c];
            s.nrm[first + k][c] = 0.0f;
        }
        SDL_memcpy(&s.own[first + k], GETP(vb->clr) + k * 4, 4);
        s.sky[first + k] = s.sun[first + k] = 255;
        s.bright[first + k] = 0;
        s.lamp[first + k] = 0;
    }
    *seeThrough = 1;
    *glow = 1;
    for (g = 0; g < lod->numGroups; g++) {
        const u16 *ix = (const u16 *)GETP(grp[g].displayList);
        u32 n = grp[g].dlSize;
        f32 mean;

        *seeThrough &= grp[g].blendMode > 1;
        *glow &= grp[g].blendMode == 2;
        if (ix == NULL) {
            continue;
        }
        mean = Brightness(grp[g].texture);
        for (k = 0; k < n * 3 && mean > 0.0f; k++) {
            u8 *b = &s.bright[first + ix[k]], v = (u8)(mean * 255.0f);

            *b = v > *b ? v : *b;
        }
        if (solid && grp[g].blendMode <= 1) {
            Tri *t = Grow(s.tris, &s.maxTris, s.numTris + n, sizeof(Tri));

            if (t == NULL) {
                return 0;
            }
            s.tris = t;
            {
                u16 *all = Grow(s.idx, &s.maxIdx, s.numIdx + n * 3, sizeof(u16));

                if (all == NULL) {
                    return 0;
                }
                s.idx = all;
                SDL_memcpy(all + s.numIdx, ix, n * 3 * sizeof(u16));
                s.numIdx += n * 3;
            }
            for (k = 0; k < n && mean >= 0.0f; k++) {
                const f32 *a = s.pos[first + ix[k * 3]], *b = s.pos[first + ix[k * 3 + 1]], *d = s.pos[first + ix[k * 3 + 2]];
                f32 x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2], u = d[0] - a[0], v = d[1] - a[1], w = d[2] - a[2];
                f64 area = sqrtf((y * w - z * v) * (y * w - z * v) + (z * u - x * w) * (z * u - x * w) + (x * v - y * u) * (x * v - y * u));

                s.texSum += area * mean;
                s.texArea += area;
            }
        }
        for (k = 0; k < n; k++, ix += 3) {
            const f32 *a = s.pos[first + ix[0]], *b = s.pos[first + ix[1]], *d = s.pos[first + ix[2]];
            f32 e1[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, e2[3] = { d[0] - a[0], d[1] - a[1], d[2] - a[2] };
            f32 n3[3] = { e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0] };
            int v;

            for (v = 0; v < 3; v++) {
                f32 *sum = s.nrm[first + ix[v]];
                /* (a two-sided level's triangles may be wound either way) */
                f32 way = twoSided && Dot(sum, n3) < 0.0f ? -1.0f : 1.0f;

                for (c = 0; c < 3; c++) {
                    sum[c] += way * n3[c];
                }
            }
            if (solid && grp[g].blendMode <= 1 && Dot(n3, n3) > 1e-6f) {
                Tri *t = &s.tris[s.numTris++];

                SDL_memcpy(t->a, a, 12);
                SDL_memcpy(t->e1, e1, 12);
                SDL_memcpy(t->e2, e2, 12);
            }
        }
    }
    return 1;
}

/* The sky of a world: marked as one, or a wide dome of few triangles in the quadrant that is always there. */
static int IsSky(const WorldQuad *quad, const Geometry *geom) {
    const Geometry *lod = (const Geometry *)GETP(geom->groups);

    if (geom->numGroups == 0 || lod == NULL || lod->numGroups == 0 || GETP(lod->groups) == NULL) {
        return 0;
    }
    if (GETP(lod->groups)->flags & 0x8000) {
        return 1;
    }
    return GETP(quad->bsp) == NULL && geom->bboxMax[3] > 4000.0f && GETP(lod->groups)->blendMode <= 1 &&
           geom->bboxMax[1] - geom->bboxMin[1] > 0.12f * geom->bboxMax[3] && VertexCount(lod) < 400;
}

/* ---- rays ------------------------------------------------------------------------ */

typedef struct Bin {
    f32 lo[3], hi[3];
    u32 n;
} Bin;

static void BoxEmpty(f32 *lo, f32 *hi) {
    lo[0] = lo[1] = lo[2] = 1e30f;
    hi[0] = hi[1] = hi[2] = -1e30f;
}

static void BoxAdd(f32 *lo, f32 *hi, const f32 *p) {
    int c;

    for (c = 0; c < 3; c++) {
        lo[c] = p[c] < lo[c] ? p[c] : lo[c];
        hi[c] = p[c] > hi[c] ? p[c] : hi[c];
    }
}

static f32 BoxArea(const f32 *lo, const f32 *hi) {
    f32 x = hi[0] - lo[0], y = hi[1] - lo[1], z = hi[2] - lo[2];

    return x < 0.0f ? 0.0f : x * y + y * z + z * x;
}

static void TriBox(const Tri *t, f32 *lo, f32 *hi) {
    f32 b[3] = { t->a[0] + t->e1[0], t->a[1] + t->e1[1], t->a[2] + t->e1[2] };
    f32 d[3] = { t->a[0] + t->e2[0], t->a[1] + t->e2[1], t->a[2] + t->e2[2] };

    BoxAdd(lo, hi, t->a);
    BoxAdd(lo, hi, b);
    BoxAdd(lo, hi, d);
}

static f32 Middle(const Tri *t, int c) {
    return t->a[c] + (t->e1[c] + t->e2[c]) * (1.0f / 3.0f);
}

/* A tree of boxes over the triangles, split where the least is left to test. */
static int BuildTree(void) {
    enum { BINS = 12, LEAF = 4, DEPTH = 64 };
    u32 stack[DEPTH], top = 0, n = 1;

    s.nodes = SDL_malloc(sizeof(Node) * (s.numTris * 2 + 2));
    if (s.nodes == NULL) {
        return 0;
    }
    s.nodes[0].left = 0;
    s.nodes[0].count = s.numTris;
    stack[top++] = 0;
    while (top > 0) {
        Node *node = &s.nodes[stack[--top]];
        f32 lo[3], hi[3], best = 1e30f, cut = 0.0f;
        u32 first = node->left, count = node->count, i, a, b;
        int axis = -1, c, k;

        BoxEmpty(node->lo, node->hi);
        BoxEmpty(lo, hi);
        for (i = 0; i < count; i++) {
            f32 m[3] = { Middle(&s.tris[first + i], 0), Middle(&s.tris[first + i], 1), Middle(&s.tris[first + i], 2) };

            TriBox(&s.tris[first + i], node->lo, node->hi);
            BoxAdd(lo, hi, m);
        }
        if (count <= LEAF || top + 2 > DEPTH) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            Bin bin[BINS];
            f32 size = hi[c] - lo[c], left[BINS], l[3], h[3];
            u32 sum;

            if (size < 1e-3f) {
                continue;
            }
            for (k = 0; k < BINS; k++) {
                BoxEmpty(bin[k].lo, bin[k].hi);
                bin[k].n = 0;
            }
            for (i = 0; i < count; i++) {
                k = (int)((Middle(&s.tris[first + i], c) - lo[c]) / size * BINS);
                k = k < 0 ? 0 : k >= BINS ? BINS - 1 : k;
                TriBox(&s.tris[first + i], bin[k].lo, bin[k].hi);
                bin[k].n++;
            }
            BoxEmpty(l, h);
            for (k = 0, sum = 0; k < BINS - 1; k++) {
                if (bin[k].n) {
                    BoxAdd(l, h, bin[k].lo);
                    BoxAdd(l, h, bin[k].hi);
                }
                sum += bin[k].n;
                left[k] = BoxArea(l, h) * sum;
            }
            BoxEmpty(l, h);
            for (k = BINS - 1, sum = 0; k > 0; k--) {
                f32 cost;

                if (bin[k].n) {
                    BoxAdd(l, h, bin[k].lo);
                    BoxAdd(l, h, bin[k].hi);
                }
                sum += bin[k].n;
                cost = left[k - 1] + BoxArea(l, h) * sum;
                if (sum > 0 && sum < count && cost < best) {
                    best = cost;
                    axis = c;
                    cut = lo[c] + size * k / BINS;
                }
            }
        }
        if (axis < 0 || (count <= LEAF * 4 && best >= BoxArea(node->lo, node->hi) * count)) {
            continue;
        }
        for (a = first, b = first + count; a < b;) {
            if (Middle(&s.tris[a], axis) < cut) {
                a++;
            } else {
                Tri t = s.tris[a];

                s.tris[a] = s.tris[--b];
                s.tris[b] = t;
            }
        }
        if (a == first || a == first + count) {
            a = first + count / 2;
        }
        node->left = n;
        node->count = 0;
        s.nodes[n].left = first;
        s.nodes[n].count = a - first;
        s.nodes[n + 1].left = a;
        s.nodes[n + 1].count = first + count - a;
        stack[top++] = n;
        stack[top++] = n + 1;
        n += 2;
    }
    s.numNodes = n;
    return 1;
}

/* How far it is from o to the world's nearest surface towards d, at most `far`. */
static f32 Nearest(const f32 *o, const f32 *d, f32 far);

static int HitsBox(const Node *n, const f32 *o, const f32 *inv, f32 far) {
    f32 t0 = 0.0f, t1 = far;
    int c;

    for (c = 0; c < 3; c++) {
        f32 a = (n->lo[c] - o[c]) * inv[c], b = (n->hi[c] - o[c]) * inv[c];
        f32 l = a < b ? a : b, h = a < b ? b : a;

        t0 = l > t0 ? l : t0;
        t1 = h < t1 ? h : t1;
    }
    return t0 <= t1;
}

/* Whether anything of the world is in the way from o towards d (a unit vector); at: the nearest there is, else any
 * will do. */
static int Ray(const f32 *o, const f32 *d, f32 far, f32 *nearest) {
    int found = 0;
    f32 inv[3];
    u32 stack[64], top = 0, at = 0, i;
    int c;

    if (s.numTris == 0) {
        return 0;
    }
    for (c = 0; c < 3; c++) {
        inv[c] = fabsf(d[c]) > 1e-9f ? 1.0f / d[c] : 1e9f;
    }
    for (;;) {
        const Node *n = &s.nodes[at];

        if (HitsBox(n, o, inv, far)) {
            if (n->count == 0) {
                if (top < SDL_arraysize(stack)) {
                    stack[top++] = n->left + 1;
                }
                at = n->left;
                continue;
            }
            for (i = 0; i < n->count; i++) {
                const Tri *t = &s.tris[n->left + i];
                f32 p[3] = { d[1] * t->e2[2] - d[2] * t->e2[1], d[2] * t->e2[0] - d[0] * t->e2[2], d[0] * t->e2[1] - d[1] * t->e2[0] };
                f32 det = Dot(t->e1, p), k, u, v, len, q[3], w[3];

                if (fabsf(det) < 1e-9f) {
                    continue;
                }
                k = 1.0f / det;
                w[0] = o[0] - t->a[0], w[1] = o[1] - t->a[1], w[2] = o[2] - t->a[2];
                u = Dot(w, p) * k;
                if (u < 0.0f || u > 1.0f) {
                    continue;
                }
                q[0] = w[1] * t->e1[2] - w[2] * t->e1[1];
                q[1] = w[2] * t->e1[0] - w[0] * t->e1[2];
                q[2] = w[0] * t->e1[1] - w[1] * t->e1[0];
                v = Dot(d, q) * k;
                if (v < 0.0f || u + v > 1.0f) {
                    continue;
                }
                len = Dot(t->e2, q) * k;
                if (len > 0.05f && len < far) {
                    if (nearest == NULL) {
                        return 1;
                    }
                    *nearest = far = len;
                    found = 1;
                }
            }
        }
        if (top == 0) {
            return found;
        }
        at = stack[--top];
    }
}

static int Blocked(const f32 *o, const f32 *d, f32 far) {
    return Ray(o, d, far, NULL);
}

static f32 Nearest(const f32 *o, const f32 *d, f32 far) {
    Ray(o, d, far, &far);
    return far;
}

/* ---- what each vertex sees ---------------------------------------------------------- */

#define REACH 30000.0f          /* wider than any world */
#define OFF 1.5f                /* a ray starts this far off the surface: a car is about 12 long */

enum { SKY_RAYS = 16, SUN_RAYS = 4 };

/* Of the directions around n, evenly, how many see the sky, 0..1 (the more squarely a direction meets the surface the
 * more of them there are). */
static f32 SeesOut(const f32 *p, const f32 *n, int under, f32 reach) {
    f32 o[3] = { p[0] + n[0] * OFF, p[1] + n[1] * OFF, p[2] + n[2] * OFF };
    f32 a[3] = { 0.0f, 0.0f, 0.0f }, b[3], len;
    int i, open = 0;

    a[fabsf(n[0]) < 0.6f ? 0 : 2] = 1.0f;
    len = Dot(a, n);
    a[0] -= n[0] * len, a[1] -= n[1] * len, a[2] -= n[2] * len;
    Unit(a);
    b[0] = n[1] * a[2] - n[2] * a[1], b[1] = n[2] * a[0] - n[0] * a[2], b[2] = n[0] * a[1] - n[1] * a[0];
    for (i = 0; i < SKY_RAYS; i++) {
        f32 k = (i + 0.5f) / SKY_RAYS, r = sqrtf(k), z = sqrtf(1.0f - k), turn = i * 2.3999632f;
        f32 x = r * cosf(turn), y = r * sinf(turn);
        f32 d[3] = { a[0] * x + b[0] * y + n[0] * z, a[1] * x + b[1] * y + n[1] * z, a[2] * x + b[2] * y + n[2] * z };

        /* (what looks below the horizon sees the ground, whether or not the world's edge is there) */
        open += (under || d[1] > 0.0f) && !Blocked(o, d, reach);
    }
    return (f32)open / SKY_RAYS;
}

static f32 SeesSky(const f32 *p, const f32 *n) {
    return SeesOut(p, n, 0, REACH);
}

/* Under the ground, instead: how much room there is around it (a corner has none), and how near the floor is. */
#define ROOM 130.0f

static f32 NearFloor(const f32 *p, const f32 *n) {
    static const f32 down[3] = { 0.0f, -1.0f, 0.0f };
    f32 o[3] = { p[0] + n[0] * OFF * 2.0f, p[1] + n[1] * OFF + 1.0f, p[2] + n[2] * OFF * 2.0f };

    return expf(-Nearest(o, down, 1000.0f) / 55.0f);
}

/* How much of the sun is seen: a wide one, so a shadow's edge, which is spread over whole triangles, isn't torn. */
static f32 SeesSun(const f32 *p, const f32 *n) {
    static const f32 off[SUN_RAYS][2] = { { 0.05f, 0.02f }, { -0.02f, 0.05f }, { -0.05f, -0.02f }, { 0.02f, -0.05f } };
    f32 o[3] = { p[0] + n[0] * OFF, p[1] + n[1] * OFF, p[2] + n[2] * OFF };
    int i, open = 0;

    for (i = 0; i < SUN_RAYS; i++) {
        f32 d[3] = { s_sun[0] + off[i][0], s_sun[1] + off[i][1], s_sun[2] + off[i][0] - off[i][1] };

        Unit(d);
        open += !Blocked(o, d, REACH);
    }
    return (f32)open / SUN_RAYS;
}

/* The world's makers put a ball of light around each lamp, window and sign for the cars that pass; by day the world
 * itself shows little of them. They shine on it here, a little further: its corners are far apart. */
static void ReadLamps(World *world) {
    u32 i;

    s.lamps = SDL_malloc(sizeof(SkyLamp) * (world->numVolumes + 1));
    for (i = 0; s.lamps != NULL && i < world->numVolumes; i++) {
        const WorldVolume *v = &GETP(world->volumes)[i];
        const Light *light = v->type == VOLUME_LIGHT && v->shape == 1 ? (const Light *)GETP(v->data) : NULL;
        SkyLamp *l = &s.lamps[s.numLamps];

        if (light == NULL || light->type != 0 || light->subtract || !(v->radiusSq > 100.0f) || v->radiusSq > 300.0f * 300.0f) {
            continue;
        }
        l->pos[0] = v->center.x, l->pos[1] = v->center.y, l->pos[2] = v->center.z;
        l->reach = SDL_max(sqrtf(v->radiusSq) * 1.7f, 70.0f);
        l->own = 0;
        l->rgb[0] = light->r, l->rgb[1] = light->g, l->rgb[2] = light->b;
        s.numLamps++;
    }
}

static void Shine(const Piece *p, const SkyLamp *lamps, u32 num, u32 *sum, f32 scale) {
    f32 lo[3], hi[3];
    u32 k, i;

    BoxEmpty(lo, hi);
    for (k = p->first; k < p->first + p->count; k++) {
        BoxAdd(lo, hi, s.pos[k]);
    }
    for (i = 0; i < num; i++) {
        const SkyLamp *l = &lamps[i];

        if (l->pos[0] < lo[0] - l->reach || l->pos[0] > hi[0] + l->reach || l->pos[1] < lo[1] - l->reach ||
            l->pos[1] > hi[1] + l->reach || l->pos[2] < lo[2] - l->reach || l->pos[2] > hi[2] + l->reach) {
            continue;
        }
        for (k = p->first; k < p->first + p->count; k++) {
            const f32 *n = s.nrm[k];
            f32 to[3] = { l->pos[0] - s.pos[k][0], l->pos[1] - s.pos[k][1], l->pos[2] - s.pos[k][2] };
            f32 d2 = Dot(to, to), f = 1.0f - d2 / (l->reach * l->reach), len, facing, side = 1.0f, off[3];
            u8 *out = (u8 *)&sum[k];
            int c;

            if (f <= 0.0f) {
                continue;
            }
            len = Unit(to);
            facing = 0.25f + 0.75f * Dot(to, n);
            if (l->own && p->faced && Dot(to, n) < 0.0f) {      /* a wall that is seen from both sides: the one it shines on */
                facing = 0.25f - 0.75f * Dot(to, n);
                side = -1.0f;
            }
            off[0] = s.pos[k][0] + n[0] * OFF * side, off[1] = s.pos[k][1] + n[1] * OFF * side, off[2] = s.pos[k][2] + n[2] * OFF * side;
            if (facing <= 0.0f || (len > 8.0f && Blocked(off, to, len - 6.0f))) {
                continue;
            }
            for (c = 0; c < 3; c++) {
                out[c] = (u8)SDL_min(out[c] + l->rgb[c] * scale * f * f * facing + 0.5f, 255.0f);
            }
        }
    }
}

typedef struct Work {
    SDL_AtomicInt next;         /* the next piece */
    int sky;                    /* the sky too, not only the sun */
    int mine;                   /* only the level's own lights */
} Work;

static int SDLCALL CastPieces(void *data) {
    Work *w = data;

    for (;;) {
        u32 i = (u32)SDL_AddAtomicInt(&w->next, 1), k;
        Piece *p;

        if (i >= s.numPieces) {
            return 0;
        }
        p = &s.pieces[i];
        if (p->noColours || p->far) {
            continue;
        }
        if (w->mine) {
            Shine(p, s_want.lights, s_want.numLights, s.mine, 1.0f / MINE);
            continue;
        }
        if (w->sky) {
            Shine(p, s.lamps, s.numLamps, s.lamp, 1.0f);
        }
        for (k = p->first; k < p->first + p->count; k++) {
            f32 *n = s.nrm[k];

            if (k > p->first && SDL_memcmp(s.pos[k], s.pos[k - 1], 12) == 0 && SDL_memcmp(n, s.nrm[k - 1], 12) == 0) {
                s.sky[k] = s.sky[k - 1];
                s.sun[k] = s.sun[k - 1];
                continue;
            }
            if (w->sky) {
                f32 see = SeesOut(s.pos[k], n, !s.hasSky, s.hasSky ? REACH : ROOM);

                if (p->faced) {
                    /* either side may be the one that is seen: the one more in the open */
                    f32 back[3] = { -n[0], -n[1], -n[2] };
                    f32 behind = SeesOut(s.pos[k], back, !s.hasSky, s.hasSky ? REACH : ROOM);

                    if (behind > see) {
                        see = behind;
                        SDL_memcpy(n, back, sizeof(back));
                    }
                }
                s.sky[k] = (u8)(see * 255.0f + 0.5f);
            }
            if (!s.hasSky) {
                s.sun[k] = (u8)(NearFloor(s.pos[k], n) * 255.0f + 0.5f);
                continue;
            }
            s.sun[k] = Dot(n, s_sun) <= 0.0f ? 0 : (u8)(SeesSun(s.pos[k], n) * 255.0f + 0.5f);
        }
    }
}

static void Cast(int sky, int mine) {
    Work w;
    SDL_Thread *threads[15];
    int n = SDL_clamp(SDL_GetNumLogicalCPUCores() - 1, 0, (int)SDL_arraysize(threads)), i;

    SDL_SetAtomicInt(&w.next, 0);
    w.sky = sky;
    w.mine = mine;
    for (i = 0; i < n; i++) {
        threads[i] = SDL_CreateThread(CastPieces, "daylight", &w);
    }
    CastPieces(&w);
    for (i = 0; i < n; i++) {
        SDL_WaitThread(threads[i], NULL);
    }
}

/* Vertices at one place that face nearly the same way are one corner of a surface, cut by a picture's edge or a
 * quadrant's: they get one normal, or the cut would show. */
static void Smooth(void) {
    u32 size = 1, i, *slot, *next;
    f32 (*sum)[3];

    while (size < s.numVerts * 2) {
        size *= 2;
    }
    slot = SDL_calloc(size, sizeof(u32));
    next = SDL_calloc(s.numVerts + 1, sizeof(u32));
    sum = SDL_malloc(sizeof(*sum) * (s.numVerts + 1));
    if (slot != NULL && next != NULL && sum != NULL) {
        for (i = 0; i < s.numVerts; i++) {
            s32 x = (s32)floorf(s.pos[i][0] * 4.0f + 0.5f), y = (s32)floorf(s.pos[i][1] * 4.0f + 0.5f);
            s32 z = (s32)floorf(s.pos[i][2] * 4.0f + 0.5f);
            u32 h = ((u32)x * 73856093u ^ (u32)y * 19349663u ^ (u32)z * 83492791u);

            h = (h ^ h >> 15) & (size - 1);
            next[i] = slot[h];
            slot[h] = i + 1;
        }
        for (i = 0; i < size; i++) {
            u32 a, b;

            for (a = slot[i]; a != 0; a = next[a - 1]) {
                const f32 *n = s.nrm[a - 1], *p = s.pos[a - 1];
                f32 len = sqrtf(Dot(n, n)), *to = sum[a - 1];

                SDL_memcpy(to, n, 12);
                for (b = slot[i]; b != 0; b = next[b - 1]) {
                    const f32 *m = s.nrm[b - 1], *q = s.pos[b - 1];

                    if (b != a && fabsf(p[0] - q[0]) + fabsf(p[1] - q[1]) + fabsf(p[2] - q[2]) < 0.2f &&
                        Dot(n, m) > 0.8f * len * sqrtf(Dot(m, m))) {
                        to[0] += m[0], to[1] += m[1], to[2] += m[2];
                    }
                }
            }
        }
        SDL_memcpy(s.nrm, sum, sizeof(*sum) * s.numVerts);
    }
    SDL_free(slot);
    SDL_free(next);
    SDL_free(sum);
    for (i = 0; i < s.numVerts; i++) {
        if (Unit(s.nrm[i]) < 1e-9f) {
            s.nrm[i][0] = s.nrm[i][2] = 0.0f;
            s.nrm[i][1] = 1.0f;
        }
    }
}

/* ---- the world's own light ------------------------------------------------------------- */

static void Ways(const f32 *n, f32 *w) {
    w[0] = 1.0f;
    w[1] = n[0], w[2] = n[1], w[3] = n[2];
    w[4] = n[0] * n[1], w[5] = n[1] * n[2], w[6] = n[0] * n[2];
    w[7] = 3.0f * n[1] * n[1] - 1.0f;
    w[8] = n[0] * n[0] - n[2] * n[2];
}

static void OwnLight(const f32 *n, f32 *rgb) {
    f32 w[9];
    int i, c;

    Ways(n, w);
    for (c = 0; c < 3; c++) {
        rgb[c] = 0.0f;
        for (i = 0; i < 9; i++) {
            rgb[c] += w[i] * s.base[i][c];
        }
        rgb[c] = SDL_clamp(rgb[c], 8.0f, 255.0f);
    }
}

/* s.base: a smooth function of the way a surface faces which half of the world's colours are above and half below
 * (least absolute differences, by weighted least squares). */
static void Fit(void) {
    enum { MOST = 12000, ROUNDS = 14 };
    u32 *pick = SDL_malloc(sizeof(u32) * MOST), n = 0, i, total = 0, step, k;
    int round, c, a, b, r;

    SDL_memset(s.base, 0, sizeof(s.base));
    for (c = 0; c < 3; c++) {
        s.base[0][c] = 128.0f;
    }
    for (i = 0; i < s.numPieces; i++) {
        total += s.pieces[i].noColours || s.pieces[i].seeThrough || s.pieces[i].far ? 0 : s.pieces[i].count;
    }
    if (pick == NULL || total < 50) {
        SDL_free(pick);
        return;
    }
    step = total / MOST + 1;
    for (i = 0, k = 0; i < s.numPieces; i++) {
        const Piece *p = &s.pieces[i];
        u32 v;

        if (p->noColours || p->seeThrough || p->far) {
            continue;
        }
        for (v = p->first; v < p->first + p->count; v++) {
            if (k++ % step == 0 && n < MOST) {
                pick[n++] = v;
            }
        }
    }
    for (c = 0; c < 3; c++) {
        f64 x[9] = { 0 };

        for (round = 0; round < ROUNDS; round++) {
            f64 m[9][10] = { { 0 } };

            for (i = 0; i < n; i++) {
                f32 w[9], y = ((const u8 *)&s.own[pick[i]])[c];
                f64 off, k2;

                Ways(s.nrm[pick[i]], w);
                for (off = y, a = 0; a < 9; a++) {
                    off -= x[a] * w[a];
                }
                k2 = round == 0 ? 1.0 : 1.0 / SDL_max(fabs(off), 4.0);
                for (a = 0; a < 9; a++) {
                    for (b = 0; b < 9; b++) {
                        m[a][b] += k2 * w[a] * w[b];
                    }
                    m[a][9] += k2 * w[a] * y;
                }
            }
            for (a = 0; a < 9; a++) {
                m[a][a] += 1e-3 * n;
            }
            for (a = 0; a < 9; a++) {       /* (positive definite: no pivoting) */
                for (r = 0; r < 9; r++) {
                    f64 f = r == a ? 0.0 : m[r][a] / m[a][a];

                    for (b = a; b < 10 && r != a; b++) {
                        m[r][b] -= f * m[a][b];
                    }
                }
            }
            for (a = 0; a < 9; a++) {
                x[a] = m[a][9] / m[a][a];
            }
        }
        for (a = 0; a < 9; a++) {
            s.base[a][c] = (f32)x[a];
        }
    }
    SDL_free(pick);
}

/* ---- the new colours ---------------------------------------------------------------------- */

static f32 Smoothstep(f32 a, f32 b, f32 x) {
    x = SDL_clamp((x - a) / (b - a), 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

/* The same under the ground: room and floor are what it has around it and below it (0..1). */
static void Glimmer(const f32 *own, const f32 *n, f32 room, f32 nearFloor, f32 bright, u32 lamps, int glow, f32 *out) {
    const Mood *m = s_want.mood;
    f32 base[3], extra[3], up = 0.5f + 0.5f * n[1], left = SDL_max(-n[0], 0.0f), right = SDL_max(n[0], 0.0f), lum = 0.0f, exposure;
    int c;

    for (c = 0; c < 3; c++) {
        lum += own[c] * (c == 0 ? 0.3f : c == 1 ? 0.59f : 0.11f);
    }
    if (glow) {
        for (c = 0; c < 3; c++) {
            out[c] = (own[c] * m->own + lum * m->lamp[c] * (1.0f - m->own)) * (0.25f + 0.75f * SDL_min(m->lamps, 1.0f));
        }
        return;
    }
    OwnLight(n, base);
    for (lum = 0.0f, c = 0; c < 3; c++) {
        extra[c] = SDL_max(SDL_max(own[c] - base[c] - 14.0f, 0.0f), ((const u8 *)&lamps)[c] * 0.8f);
        lum = SDL_max(lum, extra[c]);
    }
    exposure = SDL_min(s.exposure, 0.85f / SDL_max(bright, 0.05f));
    exposure = SDL_max(exposure, 0.7f);
    for (c = 0; c < 3; c++) {
        f32 all = m->top[c] * up + m->floor[c] * (1.0f - up) + m->left[c] * left + m->right[c] * right;

        all = all * (0.35f + 0.65f * room) + m->glow[c] * nearFloor * (0.45f + 0.55f * (1.0f - 0.5f * up));
        out[c] = all * 255.0f * exposure * s_want.brightness +
                 (extra[c] * m->own + lum * m->lamp[c] * (1.0f - m->own)) * m->lamps;
    }
}

/* One vertex's: own (0..255), the way it faces, what it sees of the sky and the sun, how bright its texture is
 * (0..1), the lamps by it -> out. */
static void Relight(const f32 *own, const f32 *n, f32 sky, f32 sun, f32 bright, u32 lamps, int glow, f32 *out) {
    const Look *l = &s_now;
    const Weather *w = s_want.weather;
    f32 base[3], up = 0.5f + 0.5f * n[1], facing = SDL_max(Dot(n, s_sun), 0.0f) * sun, open = Smoothstep(0.0f, 0.14f, sky + sun * 0.3f);
    f32 lum, ownLum, dark, exposure = s.exposure;
    int c;

    if (s_want.mood != NULL) {
        Glimmer(own, n, sky, sun, bright, lamps, glow, out);
        return;
    }
    if (glow) {     /* light itself: a beam, a halo */
        for (c = 0; c < 3; c++) {
            out[c] = own[c] * (0.25f + 0.75f * l->lamps);
        }
        return;
    }
    if (s_want.look == NULL) {      /* the world's own hour, under a cloud */
        f32 grey = own[0] * 0.3f + own[1] * 0.59f + own[2] * 0.11f, k;

        if (w == NULL) {
            SDL_memcpy(out, own, 3 * sizeof(*out));
            return;
        }
        k = w->cover * SDL_min(s_want.strength, 1.0f) * open;
        for (c = 0; c < 3; c++) {
            f32 wet = 1.0f - 0.25f * w->wet * SDL_max(n[1], 0.0f) * open;

            out[c] = (own[c] + (grey * (0.7f + 0.3f * w->tint[c]) - own[c]) * 0.40f * k) * (1.0f - (1.0f - w->dim) * 0.8f * k) * wet;
        }
        return;
    }
    /* a texture much brighter than the rest of the world's (a white wall in a dark town) isn't brightened as far */
    lum = SDL_max(l->sun[1] + l->sky[1], 0.5f) * s_want.brightness;
    if (exposure * bright * lum > 0.85f) {
        exposure = SDL_max(0.85f / (bright * lum), 0.7f);
        exposure = SDL_min(exposure, s.exposure);
    }
    OwnLight(n, base);
    if (!s.hasSky) {
        open = 0.0f;
    }
    /* what was painted darker than its surroundings (a corner, a stain) stays that: the ratio, softened */
    lum = base[0] * 0.3f + base[1] * 0.59f + base[2] * 0.11f;
    ownLum = own[0] * 0.3f + own[1] * 0.59f + own[2] * 0.11f;
    dark = SDL_clamp(ownLum / lum, 0.45f, 1.0f);
    dark = 0.4f + 0.6f * dark;
    for (c = 0; c < 3; c++) {
        /* (what a lamp gives is in the world's own colours already in one made for the evening: not twice) */
        f32 lamp = SDL_max(SDL_max(own[c] - base[c] - 14.0f, 0.0f), ((const u8 *)&lamps)[c] * 0.8f) * l->lamps;
        f32 all = SDL_min(sky / SDL_max(up, 0.2f), 1.0f);    /* of the part of the sky it could see: a wall, half */
        f32 outside, inside;

        outside = (l->sky[c] * (0.28f + 0.72f * all) * (0.6f + 0.4f * up) + l->ground[c] * (1.0f - up) + l->sun[c] * facing) * 255.0f * dark;
        if (w != NULL) {
            outside *= 1.0f - 0.28f * w->wet * SDL_max(n[1], 0.0f) * SDL_min(s_want.strength, 1.0f);   /* wet ground is darker */
        }
        outside = outside * exposure * s_want.brightness + lamp;
        /* (under a sky of another colour a tunnel isn't the colour of the world's own hour either) */
        inside = SDL_min(own[c], base[c]);
        inside = s.hasSky ? inside * 0.3f + SDL_min(lum, ownLum) * 0.7f * l->inside[c] : inside * l->inside[c] * s_want.brightness;
        inside += SDL_max(own[c] - base[c], 0.0f);
        out[c] = inside + (outside - inside) * open;
    }
}

/* The level's own lights by a vertex, added to out. As with the hour's: the darker the world's textures, the more. */
static void Mine(u32 k, f32 *out) {
    const u8 *mine = (const u8 *)&s.mine[k];
    f32 boost = MINE * SDL_max(SDL_min(s.boost, 0.85f / SDL_max(s.bright[k] / 255.0f, 0.05f)), 1.0f);
    int c;

    for (c = 0; s_want.numLights != 0 && c < 3; c++) {
        out[c] += mine[c] * boost;
    }
}

static u32 Packed(const f32 *rgb, u32 own, int gain) {
    f32 scale = 1.0f / (1 << gain);
    u8 out[4];
    u32 v;
    int c;

    for (c = 0; c < 3; c++) {
        out[c] = (u8)SDL_clamp(rgb[c] * scale + 0.5f, 0.0f, 255.0f);
    }
    out[3] = ((const u8 *)&own)[3];
    SDL_memcpy(&v, out, 4);
    return v;
}

/* How the snow lies: on what is level and open to the sky, thinner here and there. */
static void Snow(void) {
    const Weather *w = s_want.weather;
    f32 much = w != NULL && s_want.mood == NULL ? w->snow * SDL_min(0.55f + 0.45f * s_want.strength, 1.1f) : 0.0f;
    f32 thin = w != NULL && w->lying[2] < 0.8f ? 0.85f : 0.38f;     /* sand lies in drifts */
    u32 i, k;
    int c;

    if (much > 0.0f && s.snowUV == NULL && (s.snowUV = SDL_malloc(sizeof(*s.snowUV) * (s.numVerts + 1))) != NULL) {
        for (k = 0; k < s.numVerts; k++) {
            s.snowUV[k][0] = s.pos[k][0] / 150.0f;
            s.snowUV[k][1] = s.pos[k][2] / 150.0f;
        }
    }
    for (i = 0; i < s.numPieces; i++) {
        Piece *p = &s.pieces[i];

        p->snowy = 0;
        if (much <= 0.0f || p->numIdx == 0 || p->seeThrough || p->glow || p->level != 0) {
            continue;
        }
        for (k = p->first; k < p->first + p->count; k++) {
            const f32 *n = s.nrm[k], *at = s.pos[k];
            f32 sky = s.sky[k] / 255.0f, facing = SDL_max(Dot(n, s_sun), 0.0f) * s.sun[k] / 255.0f, a;
            f32 patch = 0.5f + 0.25f * sinf(at[0] * 0.013f + 1.7f * sinf(at[2] * 0.007f)) + 0.25f * sinf(at[2] * 0.017f + 1.3f * sinf(at[0] * 0.009f));
            u8 out[4];

            a = Smoothstep(0.50f, 0.86f, n[1]) * Smoothstep(0.12f, 0.55f, sky) * much * (1.0f - thin + thin * patch);
            for (c = 0; c < 3; c++) {
                f32 v = s_want.look != NULL ? (s_now.sky[c] * (0.45f + 0.55f * sky) + s_now.sun[c] * facing) * 1.30f * s_want.brightness + ((const u8 *)&s.lamp[k])[c] * s_now.lamps / 420.0f :
                                              (((const u8 *)&s.own[k])[c] * 0.45f + ((const u8 *)&s.own[k])[1] * 0.35f + 45.0f) / 255.0f;

                v += ((const u8 *)&s.mine[k])[c] * (s_want.numLights != 0 ? MINE / 300.0f : 0.0f);
                out[c] = (u8)SDL_clamp(v * w->lying[c] * 250.0f, 0.0f, 250.0f);
            }
            out[3] = (u8)SDL_clamp(a * 255.0f, 0.0f, 250.0f);
            p->snowy |= out[3] > 8;
            SDL_memcpy(&s.snow[k], out, 4);
        }
        GX_MeshInvalidate(&s.snow[p->first], p->count * 4);
    }
}

static void Paint(void) {
    u32 i, k;
    const char *dbg = SDL_getenv("HWVX_DAYDEBUG");
    f32 mean = s.texArea > 0.0 ? (f32)(s.texSum / s.texArea) : 0.33f, most;

    /* the worlds' textures aren't equally bright (most were made for a dark hour): in daylight each world's come to
     * about the same */
    s.exposure = s.boost = SDL_clamp(0.38f / SDL_max(mean, 0.01f), 1.0f, 2.8f);
    if (s_want.mood != NULL) {
        const Mood *m = s_want.mood;

        most = SDL_max(SDL_max(m->top[1] + m->glow[1], m->floor[0] + m->glow[0]), m->right[0]) * s.exposure * s_want.brightness;
    } else {
        const Look *l = &s_now;

        if (s_want.look == NULL) {
            s.exposure = 1.0f;
        }
        most = s_want.look == NULL ? 1.0f : SDL_max(l->sun[0] + l->sky[0], l->sun[2] + l->sky[2]) * s.exposure * s_want.brightness;
    }
    s.gain = most <= 1.1f ? 0 : most <= 2.1f ? 1 : 2;
    Port_Log("daylight: textures %.3f, exposure %.2f, gain %d", mean, s.exposure, 1 << s.gain);

    for (i = 0; i < s.numPieces; i++) {
        Piece *p = &s.pieces[i];

        p->gain = (u8)s.gain;
        for (k = p->first; s_want.numLights != 0 && k < p->first + p->count && !p->noColours && !p->glow && p->gain < 2; k++) {
            const u8 *mine = (const u8 *)&s.mine[k];

            if ((mine[0] | mine[1] | mine[2]) > 4) {
                p->gain = 2;        /* a light is by: there it may get as bright as day */
            }
        }
        for (k = p->first; k < p->first + p->count && !p->noColours; k++) {
            const u8 *o = (const u8 *)&s.own[k];
            f32 own[3] = { o[0], o[1], o[2] }, out[3];

            Relight(own, s.nrm[k], p->far ? 1.0f : s.sky[k] / 255.0f, p->far ? 0.6f : s.sun[k] / 255.0f, s.bright[k] / 255.0f, s.lamp[k], p->glow, out);
            if (dbg != NULL) {      /* testing: sky (red), sun (green), or the way it faces */
                if (*dbg == 's') out[0] = s.sky[k], out[1] = s.sun[k], out[2] = 0;
                if (*dbg == 'n') out[0] = 127 + 127 * s.nrm[k][0], out[1] = 127 + 127 * s.nrm[k][1], out[2] = 127 + 127 * s.nrm[k][2];
                if (*dbg == 'l') { OwnLight(s.nrm[k], out); }
                if (*dbg == 'o') SDL_memcpy(out, own, 12);
            }
            if (!p->glow) {
                Mine(k, out);
            }
            s.lit[k] = Packed(out, s.own[k], p->gain);
        }
    }
    Snow();
    for (i = 0; i < s.numModels; i++) {
        const Model *m = &s.models[i];

        for (k = m->first; k < m->first + m->count; k++) {
            /* the same model stands in many places, turned any way: the light of an ordinary one, the sun from
             * all around */
            const u8 *o = (const u8 *)&s.own[k];
            f32 own[3] = { o[0], o[1], o[2] }, out[3], side[3], sum[3] = { 0.0f, 0.0f, 0.0f };
            const f32 *n = s.nrm[k];
            f32 flat = sqrtf(n[0] * n[0] + n[2] * n[2]);
            int t, c;

            for (t = 0; t < 8; t++) {
                side[0] = flat * cosf(t * 0.7853982f), side[1] = n[1], side[2] = flat * sinf(t * 0.7853982f);
                Relight(own, side, 0.35f + 0.30f * n[1], 0.7f, s.bright[k] / 255.0f, 0, m->glow, out);
                for (c = 0; c < 3; c++) {
                    sum[c] += out[c] * 0.125f;
                }
            }
            s.lit[k] = Packed(sum, s.own[k], s.gain);
        }
    }
}

/* ---- reading the world ------------------------------------------------------------------- */

static Geometry *LevelOf(const Geometry *geom, u32 level) {
    return (Geometry *)((u8 *)GETP(geom->groups) + level * 0x18);
}

static int Drawable(const Geometry *lod) {
    const PCVertexBuffer *vb = (const PCVertexBuffer *)GETP(lod->lodDistances);

    return (lod->portLayout == PORT_LAYOUT_INDEXED || lod->portLayout == PORT_LAYOUT_INDEXED_NOCULL) && vb != NULL &&
           GETP(vb->pos) != NULL && GETP(lod->groups) != NULL && lod->numGroups != 0;
}

static int HasColours(const Geometry *lod) {
    return Drawable(lod) && GETP(((const PCVertexBuffer *)GETP(lod->lodDistances))->clr) != NULL;
}

static int ReadQuad(const WorldQuad *quad, u32 index) {
    u32 i, l;

    for (i = 0; i < quad->numGeoms; i++) {
        const Geometry *geom = (const Geometry *)GETP(GETP(quad->geoms)[i].geom);

        if (geom == NULL || GETP(geom->groups) == NULL) {
            continue;
        }
        if (IsSky(quad, geom)) {
            s.hasSky = 1;
            continue;
        }
        for (l = 0; l < geom->numGroups; l++) {
            const Geometry *lod = LevelOf(geom, l);
            Piece *p;

            if (!HasColours(lod)) {
                continue;
            }
            if ((p = Grow(s.pieces, &s.maxPieces, s.numPieces + 1, sizeof(Piece))) == NULL) {
                return 0;
            }
            s.pieces = p;
            p += s.numPieces;
            SDL_zerop(p);
            p->quad = index;
            p->geom = i;
            p->level = l;
            p->first = s.numVerts;
            p->count = VertexCount(lod);
            p->faced = lod->portLayout == PORT_LAYOUT_INDEXED_NOCULL;
            p->far = GETP(quad->bsp) == NULL && geom->bboxMax[3] > 4000.0f;     /* the ground to the horizon, the sea */
            p->idx = s.numIdx;
            if (!ReadLevel(lod, p->first, p->count, l == 0 && !p->far, &p->seeThrough, &p->glow)) {
                return 0;
            }
            p->numIdx = s.numIdx - p->idx;
            SDL_memcpy(p->lo, geom->bboxMin, 12);
            SDL_memcpy(p->hi, geom->bboxMax, 12);
            s.numPieces++;
            s.numVerts += p->count;
        }
    }
    return 1;
}

/* The models of the objects in the quadrants, each once. They stay in memory as long as the world does. */
static int ReadModels(World *world) {
    u32 i, j, k, l;

    for (i = 0; i < world->numQuads; i++) {
        QuadContents *c = GETP(GETP(world->quads)[i].contents);

        for (j = 0; c != NULL && j < c->numInstances; j++) {
            const ThingRecord *record = GETP(GETP(c->instances)[j].record);
            const Geometry *geom = record != NULL && record->noDraw == 0 ? (const Geometry *)GETP(record->geometry) : NULL;

            for (l = 0; geom != NULL && GETP(geom->groups) != NULL && l < geom->numGroups; l++) {
                Geometry *lod = LevelOf(geom, l);
                Model *m;
                u8 seeThrough;

                if (!HasColours(lod)) {
                    continue;
                }
                for (k = 0; k < s.numModels && s.models[k].lod != lod; k++) {
                }
                if (k < s.numModels) {
                    continue;
                }
                if ((m = Grow(s.models, &s.maxModels, s.numModels + 1, sizeof(Model))) == NULL) {
                    return 0;
                }
                s.models = m;
                m += s.numModels;
                m->lod = lod;
                m->first = s.numVerts;
                m->count = VertexCount(lod);
                if (!ReadLevel(lod, m->first, m->count, 0, &seeThrough, &m->glow)) {
                    return 0;
                }
                s.numModels++;
                s.numVerts += m->count;
            }
        }
    }
    return 1;
}

static void Forget(void) {
    SDL_free(s.pieces);
    SDL_free(s.models);
    SDL_free(s.pos);
    SDL_free(s.nrm);
    SDL_free(s.own);
    SDL_free(s.lit);
    SDL_free(s.sky);
    SDL_free(s.sun);
    SDL_free(s.bright);
    SDL_free(s.lamp);
    SDL_free(s.lamps);
    SDL_free(s.mine);
    SDL_free(s.snow);
    SDL_free(s.snowUV);
    SDL_free(s.idx);
    SDL_free(s.roof);
    SDL_free(s.tris);
    SDL_free(s.nodes);
    SDL_zero(s);
}

/* The colours of a piece's vertices drawn from now on. */
static void Put(Geometry *lod, const u32 *from, const u32 *all, u32 count, int gain) {
    u8 *clr = GETP(((PCVertexBuffer *)GETP(lod->lodDistances))->clr);

    lod->unused6 = all == s.lit ? (u16)(PORT_LIT + gain) : 0;
    SDL_memcpy(clr, from, (size_t)count * 4);
    GX_MeshInvalidate(clr, count * 4);
}

static void PutModels(const u32 *from) {
    u32 i;

    for (i = 0; i < s.numModels; i++) {
        Put(s.models[i].lod, from + s.models[i].first, from, s.models[i].count, s.gain);
    }
}

/* A quadrant's colours: from s.lit or s.own. */
static void PutQuad(WorldQuad *quad, u32 index, const u32 *from) {
    u32 i;

    for (i = 0; i < s.numPieces; i++) {
        const Piece *p = &s.pieces[i];
        const Geometry *geom;

        if (p->quad == index && p->geom < quad->numGeoms && (geom = (const Geometry *)GETP(GETP(quad->geoms)[p->geom].geom)) != NULL &&
            p->level < geom->numGroups && HasColours(LevelOf(geom, p->level)) && VertexCount(LevelOf(geom, p->level)) == p->count) {
            Put(LevelOf(geom, p->level), from + p->first, from, p->count, p->gain);
        }
    }
}

static void NoteSky(const WorldQuad *quad) {
    u32 i;

    if (GETP(quad->bsp) != NULL) {
        return;
    }
    s.numHidden = 0;
    for (i = 0; i < quad->numGeoms && s.numHidden < (int)SDL_arraysize(s.hidden); i++) {
        const Geometry *geom = (const Geometry *)GETP(GETP(quad->geoms)[i].geom);

        if (geom != NULL && GETP(geom->groups) != NULL && IsSky(quad, geom)) {
            s.hidden[s.numHidden++] = geom;
        }
    }
}

/* What was asked for, but only what is for this kind of world: a time of day and weather need a sky, a mood is for one
 * without. (Before it is read: all of it.) */
static void Fitting(void) {
    s_want = s_asked;
    if (s.world == NULL) {
        return;
    }
    if (s.hasSky) {
        s_want.mood = NULL;
    } else {
        s_want.look = NULL;
        s_want.weather = NULL;
        s_want.sky = NULL;
    }
    if (s_want.mood != s_asked.mood || s_want.look != s_asked.look || s_want.weather != s_asked.weather) {
        Port_Log("daylight: %s is not for a world %s a sky", s_want.mood != s_asked.mood ? s_asked.mood->name : s_want.look != s_asked.look ? s_asked.look->name :
                 s_asked.weather->name, s.hasSky ? "with" : "without");
    }
}

/* s.lit for what is asked for now. */
static void Again(void) {
    if (!s.cast || (s.hasSky && (s.castFor[0] != s_sun[0] || s.castFor[1] != s_sun[2]))) {
        Cast(!s.cast, 0);
        s.cast = 1;
        s.castFor[0] = s_sun[0];
        s.castFor[1] = s_sun[2];
    }
    if (!s.mineCast && s_want.numLights != 0) {
        SDL_memset(s.mine, 0, (size_t)s.numVerts * sizeof(*s.mine));
        Cast(0, 1);
        s.mineCast = 1;
    }
    Paint();
}

static int Order(const void *a, const void *b) {
    return *(const f32 *)a < *(const f32 *)b ? -1 : *(const f32 *)a > *(const f32 *)b;
}

/* What the light volumes usually come to where cars drive: a car's place in more than that is by a lamp. */
static void CarBase(World *world) {
    f32 sums[3][256];
    u32 i, n = 0, all = world->numTilePaths + world->numTileCars, step = all / 256 + 1;
    int c;

    for (i = 0; i < all && n < 256; i += step) {
        const Vector4 *pos = i < world->numTileCars ? (const Vector4 *)&GETP(world->tileCars)[i] :
                             (const Vector4 *)&GETP(world->tilePaths)[i - world->numTileCars];
        f32 rgb[3];

        LightManager_PortSum(pos, rgb);
        for (c = 0; c < 3; c++) {
            sums[c][n] = rgb[c];
        }
        n++;
    }
    for (c = 0; c < 3; c++) {
        if (n > 0) {
            SDL_qsort(sums[c], n, sizeof(f32), Order);
        }
        s.carBase[c] = n > 0 ? sums[c][n / 2] : 128.0f;
    }
}

static void Settle(void);

/* ---- the roof of the world -------------------------------------------------------------------- */

#define SQUARE 36.0f

static int SDLCALL RoofRows(void *data) {
    static const f32 down[3] = { 0.0f, -1.0f, 0.0f };
    f32 top = s.nodes[0].hi[1] + 10.0f, deep = top - s.nodes[0].lo[1] + 20.0f;
    int row, x;

    while ((row = SDL_AddAtomicInt(data, 1)) < s.roofH) {
        for (x = 0; x < s.roofW; x++) {
            f32 from[3] = { s.roofLo[0] + (x + 0.5f) * SQUARE, top, s.roofLo[1] + (row + 0.5f) * SQUARE }, h = Nearest(from, down, deep);

            s.roof[row * s.roofW + x] = h < deep ? top - h : -1e9f;
        }
    }
    return 0;
}

static void MakeRoof(void) {
    SDL_AtomicInt next;
    SDL_Thread *threads[15];
    int n = SDL_clamp(SDL_GetNumLogicalCPUCores() - 1, 0, (int)SDL_arraysize(threads)), i;

    if (s.roof != NULL || s_want.weather == NULL || s.numTris == 0) {
        return;
    }
    s.roofLo[0] = s.nodes[0].lo[0];
    s.roofLo[1] = s.nodes[0].lo[2];
    s.roofW = SDL_clamp((int)((s.nodes[0].hi[0] - s.nodes[0].lo[0]) / SQUARE) + 1, 1, 1024);
    s.roofH = SDL_clamp((int)((s.nodes[0].hi[2] - s.nodes[0].lo[2]) / SQUARE) + 1, 1, 1024);
    s.roof = SDL_malloc(sizeof(f32) * s.roofW * s.roofH);
    if (s.roof == NULL) {
        return;
    }
    SDL_SetAtomicInt(&next, 0);
    for (i = 0; i < n; i++) {
        threads[i] = SDL_CreateThread(RoofRows, "weather", &next);
    }
    RoofRows(&next);
    for (i = 0; i < n; i++) {
        SDL_WaitThread(threads[i], NULL);
    }
}

f32 Port_SkyRoof(f32 x, f32 z) {
    int c = (int)floorf((x - s.roofLo[0]) / SQUARE), r = (int)floorf((z - s.roofLo[1]) / SQUARE);

    return s.roof == NULL || c < 0 || r < 0 || c >= s.roofW || r >= s.roofH ? -1e9f : s.roof[r * s.roofW + c];
}

int Port_SkyRead(void) {
    return Port_DaylightOn() && s.world != NULL && s.world == GETP(g_worldData.world);
}

f32 Port_SkyNearest(const f32 *o, const f32 *d, f32 far) {
    return s.numTris != 0 ? Nearest(o, d, far) : far;
}

f32 Port_SkyGrey(void) {
    return s_grey;
}

const f32 *Port_SkyAir(void) {
    return s_air;
}

int Port_SkyHas(void) {
    return s.hasSky;
}

/* ---- the hour with the weather in it ------------------------------------------------------------- */

static void MakeNow(void) {
    static const f32 cloud[3] = { 0.94f, 1.0f, 1.06f };
    const Weather *w = s_want.weather;
    World *world = GETP(g_worldData.world);
    f32 k = SDL_min(s_want.strength, 1.0f), grey;
    int c;

    s_airKnown = 0;
    if (s_want.look != NULL) {
        s_now = *s_want.look;
    } else {
        /* the world's own: its fog tells how light an hour it is */
        const GXColor *fog = world != NULL && GETP(world->gameData) != NULL ? GETP(GETP(world->gameData)->fogColor) : NULL;
        f32 rgb[3] = { 0.4f, 0.4f, 0.4f };

        if (fog != NULL) {
            rgb[0] = fog->r / 255.0f, rgb[1] = fog->g / 255.0f, rgb[2] = fog->b / 255.0f;
        }
        s_now = s_looks[1];
        grey = SDL_clamp(rgb[0] * 0.3f + rgb[1] * 0.59f + rgb[2] * 0.11f, 0.16f, 0.72f);
        for (c = 0; c < 3; c++) {
            s_now.fog[c] = grey * 0.6f + rgb[c] * 0.4f;
            s_now.sky[c] = s_now.fog[c] * 0.75f;
            s_now.sun[c] = 0.0f;
            s_now.ground[c] = s_now.fog[c] * 0.35f;
        }
        s_now.lamps = 1.0f - grey;
        s_now.dark = Smoothstep(0.45f, 0.20f, grey);
    }
    grey = s_now.fog[0] * 0.3f + s_now.fog[1] * 0.59f + s_now.fog[2] * 0.11f;
    s_grey = grey * 0.94f;
    if (w == NULL || s_want.mood != NULL) {
        return;
    }
    grey = s_now.sky[0] * 0.3f + s_now.sky[1] * 0.59f + s_now.sky[2] * 0.11f;
    for (c = 0; c < 3; c++) {
        f32 even = grey * cloud[c] * (0.6f + 0.4f * w->tint[c]);

        s_now.sky[c] = (s_now.sky[c] + (even - s_now.sky[c]) * 0.75f * w->cover * k) * (1.0f - (1.0f - w->dim) * k);
        s_now.ground[c] *= 1.0f - (1.0f - w->dim) * k;
        s_now.sun[c] *= 1.0f - (1.0f - w->sun) * k;
        s_air[c] = SDL_clamp((s_grey * 0.65f + s_now.fog[c] * 0.35f) * w->tint[c] * (0.86f + 0.14f * w->dim), 0.0f, 1.0f);
        s_now.fog[c] = s_air[c];
    }
    s_now.lamps = SDL_max(s_now.lamps, 0.45f * w->cover * k);
    s_now.dark = SDL_max(s_now.dark, 0.35f * w->cover * k);
    s_now.shine *= 1.0f - 0.25f * w->cover * k;
    s_airKnown = 1;
}

/* All of the world's quadrants read, and lit. */
static int LoadWorld(World *world) {
    u64 t0 = SDL_GetTicksNS(), t1, t2;
    u32 i;
    int ok = 1;

    Forget();
    s_painting = 1;
    for (i = 0; i < world->numQuads && ok; i++) {
        WorldQuad *quad = &GETP(world->quads)[i], *copy;

        if (quad->numGeoms == 0) {
            continue;
        }
        if ((copy = Port_DrawDistCopy(quad, 1)) == NULL) {
            Port_Log("daylight: quadrant %u: could not be read", i);
            continue;
        }
        ok = ReadQuad(copy, i);
        Port_DrawDistCopyFree(copy);
    }
    s_painting = 0;
    ok = ok && ReadModels(world);
    t1 = SDL_GetTicksNS();
    if (ok) {
        Smooth();
        ok = BuildTree();
    }
    if (!ok) {
        Port_Log("daylight: out of memory: the world keeps its own light");
        Forget();
        s.world = world;
        s.failed = 1;
        return 0;
    }
    s.world = world;
    ReadLamps(world);
    Fit();
    CarBase(world);
    Fitting();
    MakeNow();
    if (!Active()) {            /* only read, for the lamps (Port_Lights.c) */
        Port_Log("daylight: the world's own: %u triangles, %u lamps, %s, grey %.2f; read %.0f ms, tree %.0f ms", s.numTris, s.numLamps,
                 s.hasSky ? "a sky" : "no sky", s_grey, (t1 - t0) / 1e6, (SDL_GetTicksNS() - t1) / 1e6);
        return 1;
    }
    t2 = SDL_GetTicksNS();
    Settle();
    Again();
    MakeRoof();
    Port_Log("daylight: %s: %u corners, %u triangles, %u models; read %.0f ms, tree %.0f ms, light %.0f ms", Name(),
             s.numVerts, s.numTris, s.numModels, (t1 - t0) / 1e6, (t2 - t1) / 1e6, (SDL_GetTicksNS() - t2) / 1e6);
    return 1;
}

/* ---- the game's side ------------------------------------------------------------------------ */

int Port_DaylightOn(void) {
    return Active() && !s.failed;
}

int Port_DaylightHour(void) {
    return Port_DaylightOn() && Hour();
}

void Port_DaylightQuad(WorldQuad *quad) {
    World *world = GETP(g_worldData.world);
    u32 index;

    if (s_painting || world == NULL || (!Active() && !Port_LightsSetting())) {
        return;
    }
    if (s.world != world && !LoadWorld(world)) {
        return;
    }
    if (s.world == world && Port_DaylightOn()) {
        /* (a copy has the number of the quadrant it is of: by id) */
        for (index = 0; index < world->numQuads && GETP(world->quads)[index].id != quad->id; index++) {
        }
        if (index < world->numQuads) {
            PutQuad(quad, index, s.lit);
        }
        NoteSky(quad);
        if (!s.modelsLit) {
            PutModels(s.lit);
            s.modelsLit = 1;
        }
    }
}

/* Whether the world's quadrants have begun to load: their file is open. */
static int WorldQuadLoaded(World *world) {
    u32 i;

    for (i = 0; i < world->numQuads; i++) {
        if (GETP(world->quads)[i].loaded) {
            return 1;
        }
    }
    return 0;
}

void Port_DaylightWorldGone(void) {
    if (s.world != NULL && !s.failed && s.modelsLit) {
        PutModels(s.own);
    }
    Forget();
    Fitting();
    Port_LightsForget();
}

/* Every quadrant that is loaded, again. */
static void PutAll(const u32 *from) {
    World *world = GETP(g_worldData.world);
    u32 i;

    if (world == NULL || s.world != world || s.failed) {
        return;
    }
    for (i = 0; i < world->numQuads; i++) {
        WorldQuad *quad = &GETP(world->quads)[i];

        if (quad->loaded && GETP(quad->geoms) != NULL) {
            PutQuad(quad, i, from);
            NoteSky(quad);
        }
    }
    Port_DrawDistEach(PutQuad, from);
    PutModels(from);
}

int Port_DaylightHasSky(void) {
    World *world = GETP(g_worldData.world);
    u32 i, j;
    int sky = -1;

    if (world != NULL && s.world == world && !s.failed) {
        return s.hasSky;
    }
    for (i = 0; world != NULL && i < world->numQuads; i++) {
        const WorldQuad *quad = &GETP(world->quads)[i];

        if (GETP(quad->bsp) != NULL) {
            continue;
        }
        if (quad->numGeoms != 0 && (!quad->loaded || GETP(quad->geoms) == NULL)) {
            return -1;
        }
        for (sky = 0, j = 0; j < quad->numGeoms; j++) {
            const Geometry *geom = (const Geometry *)GETP(GETP(quad->geoms)[j].geom);

            if (geom != NULL && GETP(geom->groups) != NULL && IsSky(quad, geom)) {
                return 1;
            }
        }
    }
    return sky;
}

int Port_DaylightHides(const void *geometry) {
    int i;

    for (i = 0; i < s.numHidden; i++) {
        if (s.hidden[i] == geometry) {
            return Port_DaylightHour();
        }
    }
    return 0;
}

/* ---- the sky ---------------------------------------------------------------------------------- */

/* Our pictures are of the sky from 5 degrees under the horizon (the last row) to straight up (the first), with more
 * rows near the horizon, and all the way round: the sun (or the moon) is in the middle column.
 * A level's own is an ordinary panorama: twice as wide as high, all the way down too; or wider: only the sky. */
#define SKY_LOW (-5.0f)

enum { AROUND = 64, UPWARDS = 40, DOME_VERTS = (AROUND + 1) * (UPWARDS + 1), DOME_INDICES = AROUND * UPWARDS * 6 };

static struct {
    f32 pos[DOME_VERTS][4];
    f32 uv[DOME_VERTS][2];
    u32 clr[DOME_VERTS];
    u32 air[DOME_VERTS];        /* the weather's air, drawn over it */
    int hasAir;
    u16 idx[DOME_INDICES];
    u8 *stand;                  /* what shows until the picture is read: the fog's colour and the sky's */
    int ok;
    f32 horizon;                /* the horizon's row in the picture, 0 (top) .. 1 */
} s_dome;

static const u16 *DomeIndices(const void *level, u32 group, u32 *count) {
    (void)level;
    (void)group;
    *count = DOME_INDICES;
    return s_dome.idx;
}

/* Whether the weather hides the hour's sky behind one of its own. */
static int Overcast(void) {
    return s_want.weather != NULL && s_want.weather->cover > 0.8f;
}

static f32 RowOf(f32 up, int kind) {
    if (kind == 0) {            /* ours: up = -5 + 95 (0.55 t + 0.45 t^2), t from the bottom */
        f32 k = SDL_clamp((up - SKY_LOW) / (90.0f - SKY_LOW), 0.0f, 1.0f);

        return (-0.55f + sqrtf(0.3025f + 1.8f * k)) / 0.9f;
    }
    return kind == 1 ? (up + 90.0f) / 180.0f : SDL_clamp(up / 90.0f, 0.0f, 1.0f);
}

static void MakeDome(int kind) {
    const Look *l = &s_now;
    const Weather *w = s_want.weather;
    GXTexObj *obj = &m_gxTexObjArray[PORT_SKY_TEXTURE];
    u8 px[4 * 32 * 4];
    int r, c, k, n = 0;

    for (r = 0; r <= UPWARDS; r++) {
        /* closer rows where the picture's change most; below the horizon as far down as is ever seen */
        f32 t = (f32)(r - 4) / (UPWARDS - 4), up = r < 4 ? -80.0f + r * 18.75f : SKY_LOW + (90.0f - SKY_LOW) * (0.4f * t + 0.6f * t * t);
        f32 a = up * 0.017453293f;

        for (c = 0; c <= AROUND; c++) {
            f32 b = (l->azimuth + s_want.turn - 180.0f + c * (360.0f / AROUND)) * 0.017453293f;
            f32 *p = s_dome.pos[r * (AROUND + 1) + c], *uv = s_dome.uv[r * (AROUND + 1) + c];

            p[0] = 1000.0f * cosf(a) * sinf(b);
            p[1] = 1000.0f * sinf(a);
            p[2] = 1000.0f * cosf(a) * cosf(b);
            p[3] = 0.0f;
            uv[0] = (f32)c / AROUND;
            uv[1] = SDL_clamp(RowOf(up, kind), 0.002f, 0.998f);     /* (the game's pictures are bottom row first) */
        }
    }
    for (r = 0; r < UPWARDS; r++) {
        for (c = 0; c < AROUND; c++) {
            u16 at = (u16)(r * (AROUND + 1) + c), up = (u16)(at + AROUND + 1);

            s_dome.idx[n++] = at, s_dome.idx[n++] = up, s_dome.idx[n++] = (u16)(at + 1);
            s_dome.idx[n++] = (u16)(at + 1), s_dome.idx[n++] = up, s_dome.idx[n++] = (u16)(up + 1);
        }
    }
    SDL_memset(s_dome.clr, 0xFF, sizeof(s_dome.clr));
    s_dome.hasAir = w != NULL;
    for (r = 0; w != NULL && r < DOME_VERTS; r++) {
        f32 up = SDL_max(s_dome.pos[r][1] / 1000.0f, 0.0f), k = SDL_min(s_want.strength, 1.3f);
        f32 hide = 1.0f + (SDL_min(w->overhead * k, 0.96f) - 1.0f) * Smoothstep(0.01f, w->overhead > 0.5f ? 0.8f : 0.42f, up);
        u8 *under = (u8 *)&s_dome.clr[r], *over = (u8 *)&s_dome.air[r];

        for (k = Overcast() ? 0.62f : 1.0f, c = 0; c < 3; c++) {
            /* the picture of a covered sky is grey: the hour's colour on it */
            under[c] = Overcast() ? (u8)SDL_clamp(s_air[c] / k * 255.0f, 0.0f, 255.0f) : (u8)(255.0f * (1.0f - 0.35f * w->cover));
            over[c] = (u8)SDL_clamp(s_air[c] * 255.0f, 0.0f, 255.0f);
        }
        under[3] = 255;
        over[3] = (u8)SDL_clamp(hide * 255.0f, 0.0f, 255.0f);
    }
    GX_MeshInvalidate(&s_dome, sizeof(s_dome));
    s_dome.horizon = 1.0f - RowOf(0.0f, kind);
    /* the stand-in: 4 x 32, bottom row first */
    for (r = 0; r < 32; r++) {
        f32 f = Smoothstep(0.0f, 0.6f, r / 31.0f);

        for (c = 0; c < 4; c++) {
            for (k = 0; k < 3; k++) {
                px[(r * 4 + c) * 4 + k] = (u8)SDL_clamp(255.0f * (l->fog[k] * (1.0f - f) + l->sky[k] * 0.8f * f), 0.0f, 255.0f);
            }
            px[(r * 4 + c) * 4 + 3] = 255;
        }
    }
    if (s_dome.stand == NULL) {
        s_dome.stand = SDL_malloc(sizeof(px));
    }
    if (s_dome.stand != NULL) {
        u8 *gx = Port_PictureToGX(px, 4, 32);

        if (gx != NULL) {
            SDL_memcpy(s_dome.stand, gx, sizeof(px));
            SDL_free(gx);
        }
        GXInitTexObj(obj, s_dome.stand, 4, 32, 6, 1, 0, 0);     /* RGBA8; round and round, but not up and down */
        GX_TexInvalidate(s_dome.stand, sizeof(px));
    }
    s_dome.ok = s_dome.stand != NULL;
}

static void MakeSky(void) {
    const char *name = Overcast() ? "overcast" : s_want.look != NULL ? s_want.look->name : NULL;
    int i, w = 0, h = 0, kind = 0;

    if (name == NULL) {         /* the world's own sky, in the weather's fog */
        GX_TexRepOwn(NULL, NULL, NULL, 0);
        s_dome.ok = 0;
        return;
    }
    if (s_want.sky != NULL && !Overcast()) {
        if (Port_PictureInfo(s_want.sky, NULL, 0, &w, &h)) {
            kind = w <= h * 3 ? 1 : 2;
            MakeDome(kind);
            GX_TexRepOwn(s_dome.stand, s_want.sky, NULL, 0);
            return;
        }
        Port_Log("daylight: the sky %s is not a PNG or JPEG picture: %s's own is used", s_want.sky, name);
    }
    MakeDome(0);
    for (i = 0; s_skyFiles[i].data != NULL; i++) {
        if (SDL_strcmp(s_skyFiles[i].name, name) == 0) {
            GX_TexRepOwn(s_dome.stand, NULL, s_skyFiles[i].data, (size_t)(s_skyFiles[i].end - s_skyFiles[i].data));
            return;
        }
    }
    GX_TexRepOwn(NULL, NULL, NULL, 0);
}

void Port_DaylightSky(void) {
    const Vector4 *eye = &GetRenderWindow()->cameraPos;
    f32 mtx[4][4] = { { 1.0f, 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 0.0f }, { eye->x, eye->y, eye->z, 1.0f } };
    GXPortMesh mesh;
    s32 cull = m_cullMode, fog = m_fogMode;

    if (!Port_DaylightOn() || !s_dome.ok || !s.hasSky || GETP(g_worldData.world) == NULL) {
        return;
    }
    SDL_zero(mesh);
    mesh.pos = (const u8 *)s_dome.pos;
    mesh.clr = (const u8 *)s_dome.clr;
    mesh.uv = (const u8 *)s_dome.uv;
    mesh.posStride = 16;
    mesh.clrStride = 4;
    mesh.uvStride = 8;
    mesh.level = &s_dome;
    mesh.numGroups = 1;
    mesh.groupIdx = DomeIndices;
    Gfx_SetWorldMatrix(mtx);
    Render_StateFogEnable(0);
    Render_StateCullMode(0);
    Render_StateZEnable(0);
    Render_StateZWriteEnable(0);
    Render_SetTextureHandle(PORT_SKY_TEXTURE);
    GX_PortDrawGroup(&mesh, 0, GX_PORT_USE_CLR | GX_PORT_USE_UV);
    if (s_dome.hasAir) {
        mesh.clr = (const u8 *)s_dome.air;
        mesh.level = &s_dome.air;
        Render_SetTextureHandle(0xFFFF);
        Render_StateAlphaBlendEnable(1);
        Render_StateBlendMode(5);
        GX_PortDrawGroup(&mesh, 0, GX_PORT_USE_CLR | GX_PORT_CLR_ALPHA | GX_PORT_USE_UV);
        Render_StateAlphaBlendEnable(0);
    }
    Render_StateZEnable(1);
    Render_StateZWriteEnable(1);
    Render_StateCullMode(cull);
    Render_StateFogEnable(fog);
    Gfx_SetWorldMatrix(NULL);
}

/* ---- snow on the ground ------------------------------------------------------------------------- */

static const u16 *PieceIndices(const void *level, u32 group, u32 *count) {
    const Piece *p = level;

    (void)group;
    *count = p->numIdx;
    return s.idx + p->idx;
}

static void DrawSnow(const f32 *lo, const f32 *hi) {
    const Vector4 *plane = GetRenderWindow()->clipPlanes;
    World *world = GETP(g_worldData.world);
    GXPortMesh mesh;
    u32 i;
    int k;

    SDL_zero(mesh);
    mesh.posStride = 12;
    mesh.clrStride = 4;
    mesh.uvStride = 8;
    mesh.numGroups = 1;
    mesh.groupIdx = PieceIndices;
    for (i = 0; i < s.numPieces; i++) {
        const Piece *p = &s.pieces[i];
        const WorldQuad *quad = &GETP(world->quads)[p->quad];

        if (lo != NULL && (p->lo[0] > hi[0] || p->hi[0] < lo[0] || p->lo[1] > hi[1] || p->hi[1] < lo[1] || p->lo[2] > hi[2] || p->hi[2] < lo[2])) {
            continue;
        }
        if (!p->snowy || (!quad->visible && GETP(quad->bsp) != NULL && Port_DrawDistLevel() == PORT_DRAWDIST_NORMAL)) {
            continue;
        }
        for (k = 0; k < 5; k++) {
            f32 x = plane[k].x > 0.0f ? p->lo[0] : p->hi[0], y = plane[k].y > 0.0f ? p->lo[1] : p->hi[1], z = plane[k].z > 0.0f ? p->lo[2] : p->hi[2];

            if (x * plane[k].x + y * plane[k].y + z * plane[k].z + plane[k].w > 0.0f) {
                break;
            }
        }
        if (k < 5) {
            continue;
        }
        mesh.pos = (const u8 *)s.pos[p->first];
        mesh.clr = (const u8 *)&s.snow[p->first];
        mesh.uv = (const u8 *)s.snowUV[p->first];
        mesh.level = p;
        GX_PortDrawGroup(&mesh, 0, GX_PORT_USE_CLR | GX_PORT_CLR_ALPHA | GX_PORT_USE_UV | (p->faced ? GX_PORT_NOCULL : 0));
    }
}

static int SnowLies(void) {
    return s_want.weather != NULL && s_want.weather->snow > 0.0f && Port_SkyRead() && s.snowUV != NULL;
}

void Port_SkySnow(void) {
    if (!SnowLies()) {
        return;
    }
    Gfx_SetWorldMatrix(NULL);
    Render_SetTextureHandle(Port_SkyPicture(PORT_PIC_SNOW));
    Render_StateAlphaBlendEnable(1);
    Render_StateBlendMode(5);
    Port_RenderBlendFog(1);
    Render_StateZWriteEnable(0);
    DrawSnow(NULL, NULL);
    Render_StateZWriteEnable(1);
    Render_StateAlphaBlendEnable(0);
}

void Port_SkySnowLit(const f32 *lo, const f32 *hi) {
    if (SnowLies()) {
        Port_RenderLitSnow(s_want.weather->lying);
        DrawSnow(lo, hi);
    }
}

/* ---- the dark ---------------------------------------------------------------------------------------- */

static f32 Grey(const f32 *rgb) {
    return rgb[0] * 0.3f + rgb[1] * 0.59f + rgb[2] * 0.11f;
}

f32 Port_SkyDark(const f32 *pos) {
    static const f32 up[3] = { 0.0f, 1.0f, 0.0f };
    f32 at[3] = { pos[0], pos[1] + 4.0f, pos[2] }, light;

    if (s.world == NULL || s.failed || s.world != GETP(g_worldData.world)) {
        return 0.0f;
    }
    if (s_want.mood != NULL) {
        return Smoothstep(0.50f, 0.25f, Grey(s_want.mood->top) + 0.3f * Grey(s_want.mood->glow));
    }
    if (!s.hasSky) {
        return 1.0f;            /* the Underworld as it is made */
    }
    light = Grey(s_now.sky) * (0.35f + 0.65f * SeesSky(at, up)) + Grey(s_now.sun) * 0.5f * (Grey(s_now.sun) > 0.02f ? SeesSun(at, up) : 0.0f);
    return Smoothstep(0.40f, 0.22f, light);
}

const SkyLamp *Port_SkyMine(u32 *num) {
    *num = Port_SkyRead() ? s_want.numLights : 0;
    return s_want.lights;
}

const SkyLamp *Port_SkyLamps(u32 *num) {
    *num = s.world != NULL && !s.failed && s.world == GETP(g_worldData.world) ? s.numLamps : 0;
    return s.lamps;
}

f32 Port_SkyGlow(void) {
    if (s.world == NULL || s.failed || s.world != GETP(g_worldData.world)) {
        return 0.0f;
    }
    if (s_want.mood != NULL) {
        return SDL_min(s_want.mood->lamps, 1.0f) * (0.35f + 0.65f * Smoothstep(0.50f, 0.25f, Grey(s_want.mood->top)));
    }
    return s.hasSky ? s_now.dark : 0.8f;
}

/* ---- small pictures ------------------------------------------------------------------------------- */

/* Noise that repeats every `wrap` cells. */
static f32 Speckle(f32 x, f32 y, int wrap, u32 seed) {
    int xi = (int)floorf(x), yi = (int)floorf(y), i, j;
    f32 fx = x - xi, fy = y - yi, v = 0.0f;

    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    for (j = 0; j < 2; j++) {
        for (i = 0; i < 2; i++) {
            u32 h = (u32)((xi + i + wrap * 8) % wrap) * 374761393u + (u32)((yi + j + wrap * 8) % wrap) * 668265263u + seed * 1274126177u;

            h = (h ^ h >> 13) * 1274126177u;
            v += ((h ^ h >> 16) & 0xFFFF) / 65535.0f * (i ? fx : 1.0f - fx) * (j ? fy : 1.0f - fy);
        }
    }
    return v;
}

static f32 Clouded(f32 x, f32 y, int wrap, u32 seed, int octaves) {
    f32 v = 0.0f, a = 0.5f, all = 0.0f;
    int o;

    for (o = 0; o < octaves; o++, a *= 0.5f) {
        v += a * Speckle(x, y, wrap, seed + (u32)o);
        all += a;
        x *= 2.0f;
        y *= 2.0f;
        wrap *= 2;
    }
    return v / all;
}

u16 Port_SkyPicture(int pic) {
    static const u16 sizes[PORT_PIC_COUNT][2] = { { 32, 32 }, { 64, 64 }, { 128, 128 }, { 128, 128 }, { 64, 4 }, { 32, 32 }, { 64, 64 } };
    static u8 made[PORT_PIC_COUNT];
    u16 id = (u16)(PORT_SKY_TEXTURE + 1 + pic);
    int w = sizes[pic][0], h = sizes[pic][1], x, y, c;
    u8 *px, *gx;

    if (made[pic]) {
        return id;
    }
    made[pic] = 1;
    if ((px = SDL_malloc((size_t)w * h * 4)) == NULL) {
        return id;
    }
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            f32 u = (x + 0.5f) / w * 2.0f - 1.0f, v = (y + 0.5f) / h * 2.0f - 1.0f, r = sqrtf(u * u + v * v), a = 0.0f, rgb = 1.0f;
            u8 *p = px + (y * w + x) * 4;

            switch (pic) {
            case PORT_PIC_DOT:
                a = Smoothstep(1.0f, 0.15f, r);
                break;
            case PORT_PIC_PUFF:
                a = Clouded(x / 10.7f, y / 10.7f, 6, 3, 4);
                a = Smoothstep(1.0f, 0.1f, r) * SDL_clamp(a * 1.9f - 0.45f, 0.0f, 1.0f);
                break;
            case PORT_PIC_SNOW:
                a = Clouded(x / 16.0f, y / 16.0f, 8, 11, 5);
                rgb = 0.90f + 0.10f * Clouded(x / 8.0f, y / 8.0f, 16, 23, 3);
                a = 0.72f + 0.40f * a;
                break;
            case PORT_PIC_BEAM: {
                /* what two lamps throw ahead: a flat bright middle, a soft edge, less above */
                f32 low = v > 0.0f ? 1.0f : 1.0f - 0.55f * Smoothstep(0.0f, -0.55f, v), tall = v * v * (v > 0.0f ? 2.2f : 6.5f);
                f32 one = expf(-(u - 0.24f) * (u - 0.24f) * 8.0f - tall), two = expf(-(u + 0.24f) * (u + 0.24f) * 8.0f - tall);

                rgb = SDL_min((one + two) * low * 0.85f, 1.0f) * Smoothstep(1.0f, 0.72f, r);
                a = 1.0f;
                break;
            }
            case PORT_PIC_RAMP: {
                /* along the light: from nothing at the lamp, up, and away again (a wall right ahead isn't all white) */
                f32 t = (x + 0.5f) / w;

                rgb = x == 0 || x == w - 1 ? 0.0f : Smoothstep(0.0f, 0.04f, t) * (0.60f + 0.40f * Smoothstep(0.02f, 0.18f, t)) * powf(1.0f - t, 1.4f);
                rgb = 0.61f * (1.0f - expf(-2.0f * rgb));       /* (drawn doubled: near the lamps it nears full, and stops there) */
                a = 1.0f;
                break;
            }
            case PORT_PIC_HALO:     /* added to what is behind: black at the edge */
                rgb = SDL_max(expf(-r * r * 5.5f) * 0.75f + expf(-r * 3.2f) * 0.45f - 0.022f, 0.0f) * Smoothstep(1.0f, 0.85f, r);
                a = 1.0f;
                break;
            case PORT_PIC_RING:
                a = expf(-(r - 0.72f) * (r - 0.72f) * 60.0f) + 0.35f * Smoothstep(0.45f, 0.0f, r);
                break;
            }
            for (c = 0; c < 3; c++) {
                p[c] = (u8)SDL_clamp(rgb * 255.0f + 0.5f, 0.0f, 255.0f);
            }
            p[3] = (u8)SDL_clamp(a * 255.0f + 0.5f, 0.0f, 255.0f);
        }
    }
    gx = Port_PictureToGX(px, w, h);        /* (kept for good) */
    SDL_free(px);
    if (gx != NULL) {
        int wrap = pic == PORT_PIC_SNOW;

        GXInitTexObj(&m_gxTexObjArray[id], gx, (u16)w, (u16)h, 6, wrap, wrap, 0);
    }
    return id;
}

/* ---- fog, cars, shine ---------------------------------------------------------------------------- */

static void Haze(f32 *nearAt, f32 *farAt, f32 n, f32 f) {
    *nearAt *= n / SDL_max(s_want.haze, 0.05f);
    *farAt *= f / SDL_max(0.4f + 0.6f * s_want.haze, 0.05f);
    if (*nearAt > *farAt * 0.9f) {
        *nearAt = *farAt * 0.9f;
    }
}

void Port_DaylightFog(u8 *rgb, f32 *nearAt, f32 *farAt, int inside) {
    const Look *l = &s_now;
    u8 row[3];
    int c, picture;

    if (!Port_DaylightHour()) {
        return;
    }
    if (s_want.mood != NULL) {
        const Mood *m = s_want.mood;

        for (c = 0; c < 3; c++) {
            rgb[c] = (u8)SDL_clamp(m->fog[c] * 255.0f, 0.0f, 255.0f);
        }
        Haze(nearAt, farAt, m->fogNear, m->fogFar);
        return;
    }
    if (inside && s_want.look == NULL) {
        return;
    }
    if (inside || !s.hasSky) {      /* a place's own: only its colour, with the time's in it */
        for (c = 0; c < 3; c++) {
            rgb[c] = (u8)(rgb[c] * l->inside[c]);
        }
        return;
    }
    if (s_airKnown) {
        const Weather *w = s_want.weather;
        f32 k = SDL_max(s_want.strength * s_want.haze, 0.2f);

        for (c = 0; c < 3; c++) {
            rgb[c] = (u8)SDL_clamp(s_air[c] * 255.0f, 0.0f, 255.0f);
        }
        *nearAt = SDL_min(*nearAt, w->fogNear);
        *farAt = SDL_min(*farAt, w->fogFar / (0.35f + 0.65f * k));
        return;
    }
    picture = GX_TexRepOwnRow(s_dome.horizon - 0.06f, s_dome.horizon, row);
    for (c = 0; c < 3; c++) {
        rgb[c] = picture ? row[c] : (u8)(l->fog[c] * 255.0f);
        s_air[c] = rgb[c] / 255.0f;
    }
    Haze(nearAt, farAt, l->fogNear, l->fogFar);
}

const f32 *Port_DaylightSunDir(void) {
    return s_sun;
}

f32 Port_DaylightShine(void) {
    return !Port_DaylightHour() ? 1.0f : s_want.mood != NULL ? s_want.mood->shine : s_now.shine;
}

/* A car is seen in the dark too: never less than this, in a cool light. */
static void NoLess(f32 *rgb, f32 least) {
    f32 more = least - Grey(rgb);

    if (more > 0.0f) {
        rgb[0] += more * 0.88f;
        rgb[1] += more * 1.00f;
        rgb[2] += more * 1.20f;
    }
}

/* The level's own lights on a car. */
static void ByMine(const f32 *pos, f32 *parallel, f32 *ambient) {
    f32 at[3] = { pos[0], pos[1] + 4.0f, pos[2] };
    u32 i;
    int c;

    for (i = 0; i < s_want.numLights; i++) {
        const SkyLamp *l = &s_want.lights[i];
        f32 to[3] = { l->pos[0] - at[0], l->pos[1] - at[1], l->pos[2] - at[2] }, f = 1.0f - Dot(to, to) / (l->reach * l->reach), len;

        if (f <= 0.0f) {
            continue;
        }
        len = Unit(to);
        if (len > 8.0f && Blocked(at, to, len - 6.0f)) {
            continue;
        }
        for (c = 0; c < 3; c++) {
            parallel[c] = SDL_min(parallel[c] + l->rgb[c] * f * f * 0.8f, 255.0f);
            ambient[c] = SDL_min(ambient[c] + l->rgb[c] * f * f * 0.35f, 255.0f);
        }
    }
}

int Port_DaylightCar(const f32 *pos, f32 *parallel, f32 *ambient) {
    static const f32 up[3] = { 0.0f, 1.0f, 0.0f };
    const Look *l = &s_now;
    f32 sky, sun, open;
    int c;

    if (!Port_DaylightOn() || s.world == NULL || s.world != GETP(g_worldData.world)) {
        return 0;
    }
    {
        f32 at[3] = { pos[0], pos[1] + 4.0f, pos[2] };

        if (s_want.mood != NULL) {
            const Mood *m = s_want.mood;
            f32 room = SeesOut(at, up, 1, ROOM), low = NearFloor(at, up), most = 0.0f, extra[3];

            for (c = 0; c < 3; c++) {
                extra[c] = SDL_max(parallel[c] - s.carBase[c] * 0.6f, 0.0f);
                most = SDL_max(most, extra[c]);
            }
            for (c = 0; c < 3; c++) {
                f32 lamp = (extra[c] * m->own + most * m->lamp[c] * (1.0f - m->own)) * m->lamps;

                ambient[c] = SDL_min(((m->top[c] * 0.6f + m->floor[c] * 0.4f + (m->left[c] + m->right[c]) * 0.25f) * (0.4f + 0.6f * room) +
                                      m->glow[c] * low * 0.45f) * 300.0f * s_want.brightness + lamp * 0.25f, 255.0f);
                parallel[c] = SDL_min((m->top[c] * 0.8f * room + m->glow[c] * low * 0.25f) * 330.0f * s_want.brightness + lamp * 0.8f, 255.0f);
            }
            NoLess(ambient, 78.0f);
            NoLess(parallel, 78.0f);
            ByMine(pos, parallel, ambient);
            return 1;
        }
        if (s_want.look == NULL) {      /* the world's own hour, a little dimmer under its cloud */
            const Weather *w = s_want.weather;

            for (c = 0; w != NULL && c < 3; c++) {
                parallel[c] *= 1.0f - 0.30f * w->cover;
                ambient[c] *= 1.0f - 0.10f * w->cover;
            }
            ByMine(pos, parallel, ambient);
            return 1;
        }
        sky = SeesSky(at, up);
        sun = SeesSun(at, up);
    }
    open = s.hasSky ? Smoothstep(0.0f, 0.14f, sky + sun * 0.3f) : 0.0f;
    for (c = 0; c < 3; c++) {
        f32 lamp = SDL_max(parallel[c] - s.carBase[c], 0.0f);
        f32 a = (l->sky[c] * (0.35f + 0.65f * sky) + l->ground[c] * 0.5f) * 235.0f * s_want.brightness + lamp * l->lamps * 0.35f;
        f32 p = l->sun[c] * sun * 330.0f * s_want.brightness + l->sky[c] * 70.0f * sky + lamp * l->lamps * 0.6f;

        ambient[c] = ambient[c] * l->inside[c] * (1.0f - open) + a * open;
        parallel[c] = parallel[c] * l->inside[c] * (1.0f - open) + p * open;
    }
    NoLess(ambient, 78.0f);
    NoLess(parallel, 78.0f);
    ByMine(pos, parallel, ambient);
    return 1;
}

/* ---- what a level asks for --------------------------------------------------------------------------- */

static int ReadWant(const JsonNode *doc, const char *dir, Want *w, char *err, size_t errSize) {
    const char *time = NULL, *sky;
    int i;

    SDL_zerop(w);
    w->brightness = w->haze = 1.0f;
    if (doc == NULL || doc->type == JSON_NULL) {
        return 1;
    }
    if (doc->type == JSON_STRING) {
        time = doc->string;
    } else if (doc->type == JSON_OBJECT) {
        time = Json_GetString(doc, "time", NULL);
        w->brightness = (f32)SDL_clamp(Json_GetNumber(doc, "brightness", 1.0), 0.3, 2.0);
        w->haze = (f32)SDL_clamp(Json_GetNumber(doc, "haze", 1.0), 0.0, 4.0);
        w->turn = (f32)SDL_fmod(Json_GetNumber(doc, "turn", 0.0), 360.0);
        if ((sky = Json_GetString(doc, "sky", NULL)) != NULL && *sky != 0) {
            if (dir == NULL || SDL_strstr(sky, "..") != NULL || sky[0] == '/' || sky[0] == '\\' || SDL_strchr(sky, ':') != NULL) {
                SDL_snprintf(err, errSize, "daylight.sky: %s: a path inside the level's own folder is needed", sky);
                return 0;
            }
            SDL_asprintf(&w->sky, "%s/%s", dir, sky);
        }
    }
    for (i = 0; time != NULL && i < (int)SDL_arraysize(s_moods); i++) {
        if (SDL_strcmp(time, s_moods[i].name) == 0) {
            w->mood = &s_moods[i];
            return 1;
        }
    }
    if (time != NULL && SDL_strcmp(time, "own") == 0) {
        SDL_free(w->sky);
        w->sky = NULL;
        return 1;
    }
    for (i = 0; time != NULL && i < (int)SDL_arraysize(s_looks); i++) {
        if (SDL_strcmp(time, s_looks[i].name) == 0) {
            w->look = &s_looks[i];
            return 1;
        }
    }
    SDL_snprintf(err, errSize, "daylight: \"%s\" is no time of day (dawn, day, sunset, dusk, night; under the ground powered, blackout, alert, toxic, meltdown, neon)", time != NULL ? time : "?");
    SDL_free(w->sky);
    w->sky = NULL;
    return 0;
}

/* `weather`: a kind by name, or an object {kind, strength, from}. */
static int ReadWeather(const JsonNode *doc, Want *w, char *err, size_t errSize) {
    const char *kind = NULL;

    w->strength = 1.0f;
    w->from = 250.0f;
    if (doc != NULL && doc->type == JSON_STRING) {
        kind = doc->string;
    } else if (doc != NULL && doc->type == JSON_OBJECT) {
        kind = Json_GetString(doc, "kind", NULL);
        w->strength = (f32)SDL_clamp(Json_GetNumber(doc, "strength", 1.0), 0.2, 2.0);
        w->from = (f32)SDL_fmod(Json_GetNumber(doc, "from", 250.0), 360.0);
    } else if (doc == NULL || doc->type == JSON_NULL) {
        return 1;
    }
    if (kind != NULL && SDL_strcmp(kind, "none") == 0) {
        return 1;
    }
    if ((w->weather = Port_WeatherNamed(kind)) == NULL) {
        SDL_snprintf(err, errSize, "weather: \"%s\" is none (rain, snow, blizzard, sandstorm, smog)", kind != NULL ? kind : "?");
        return 0;
    }
    return 1;
}

/* `lights`: [{pos: [x, y, z], color: "#rrggbb", reach, strength, glow}]. */
static int ReadLights(const JsonNode *doc, Want *w, char *err, size_t errSize) {
    int i, c;

    if (doc == NULL || doc->type != JSON_ARRAY || doc->count == 0) {
        return 1;
    }
    if (doc->count > 512 || (w->lights = SDL_calloc((size_t)doc->count, sizeof(*w->lights))) == NULL) {
        SDL_snprintf(err, errSize, "lights: too many (512 at most)");
        return 0;
    }
    for (i = 0; i < doc->count; i++) {
        const JsonNode *one = Json_At(doc, i), *pos = Json_Get(one, "pos");
        const char *color = Json_GetString(one, "color", "#ffd9a0");
        f32 strength = (f32)SDL_clamp(Json_GetNumber(one, "strength", 1.0), 0.0, 4.0);
        SkyLamp *l = &w->lights[i];
        unsigned rgb = 0;

        if (pos == NULL || pos->type != JSON_ARRAY || pos->count != 3 || SDL_sscanf(color, "#%6x", &rgb) != 1) {
            SDL_snprintf(err, errSize, "lights/%d: pos [x, y, z] and color \"#rrggbb\"", i);
            SDL_free(w->lights);
            w->lights = NULL;
            return 0;
        }
        for (c = 0; c < 3; c++) {
            l->pos[c] = (f32)Json_At(pos, c)->number;
            l->rgb[c] = (f32)(rgb >> (16 - 8 * c) & 0xFF) * strength;
        }
        l->reach = (f32)SDL_clamp(Json_GetNumber(one, "reach", 160.0), 20.0, 1000.0);
        l->own = Json_GetBool(one, "glow", 1) ? 2 : 1;
    }
    w->numLights = (u32)doc->count;
    return 1;
}

static int SameLights(const Want *a, const Want *b) {
    return a->numLights == b->numLights && (a->numLights == 0 || SDL_memcmp(a->lights, b->lights, a->numLights * sizeof(*a->lights)) == 0);
}

static void FreeWant(Want *w) {
    SDL_free(w->sky);
    SDL_free(w->lights);
    SDL_zerop(w);
}

static int SameText(const char *a, const char *b) {
    return a == b || (a != NULL && b != NULL && SDL_strcmp(a, b) == 0);
}

/* What is asked for, in the terms of the world on show. */
static void Settle(void) {
    MakeNow();
    MakeSky();
    Port_WeatherSet(s_want.mood == NULL && s.hasSky ? s_want.weather : NULL, s_want.strength, s_want.from);
}

int Port_DaylightSet(const JsonNode *doc, const char *dir, char *err, size_t errSize) {
    const JsonNode *day = Json_Get(doc, "daylight"), *weather = Json_Get(doc, "weather");
    World *world = GETP(g_worldData.world);
    f32 az, el;
    int lights;
    Want w;

    if (!ReadWant(day, dir, &w, err, errSize) || !ReadWeather(weather, &w, err, errSize) || !ReadLights(Json_Get(doc, "lights"), &w, err, errSize)) {
        FreeWant(&w);
        return 0;
    }
    if (day == NULL && SDL_getenv("HWVX_DAYLIGHT") != NULL) {   /* testing: a time for every level that names none */
        const char *env = SDL_getenv("HWVX_DAYLIGHT");
        int i;

        for (i = 0; i < (int)SDL_arraysize(s_looks); i++) {
            w.look = SDL_strcmp(env, s_looks[i].name) == 0 ? &s_looks[i] : w.look;
        }
        for (i = 0; i < (int)SDL_arraysize(s_moods); i++) {
            w.mood = SDL_strcmp(env, s_moods[i].name) == 0 ? &s_moods[i] : w.mood;
        }
    }
    if (weather == NULL && SDL_getenv("HWVX_WEATHER") != NULL) {
        w.weather = Port_WeatherNamed(SDL_getenv("HWVX_WEATHER"));
    }
    lights = SameLights(&w, &s_asked);
    if (lights && w.look == s_asked.look && w.mood == s_asked.mood && w.weather == s_asked.weather && w.strength == s_asked.strength && w.from == s_asked.from &&
        w.brightness == s_asked.brightness && w.haze == s_asked.haze && w.turn == s_asked.turn && SameText(w.sky, s_asked.sky)) {
        FreeWant(&w);
        return 1;
    }
    FreeWant(&s_asked);
    s_asked = w;
    s.mineCast &= lights;
    Fitting();
    w = s_want;
    if (!Active()) {
        PutAll(s.own);
        s.modelsLit = 0;
        MakeNow();
        GX_TexRepOwn(NULL, NULL, NULL, 0);
        s_dome.ok = 0;
        Port_WeatherSet(NULL, 0.0f, 0.0f);
        LightManager_PortAgain();
        return 1;
    }
    az = ((w.look != NULL ? w.look->azimuth : 30.0f) + w.turn) * 0.017453293f;
    el = (w.look != NULL ? w.look->height : 75.0f) * 0.017453293f;
    s_sun[0] = cosf(el) * sinf(az);
    s_sun[1] = sinf(el);
    s_sun[2] = cosf(el) * cosf(az);
    if (world != NULL && s.world == NULL && WorldQuadLoaded(world)) {
        LoadWorld(world);       /* a world on show gets its first time of day */
    } else if (world != NULL && s.world == world && !s.failed) {
        Settle();
        Again();
        MakeRoof();
    }
    if (world != NULL && s.world == world && !s.failed) {
        s.modelsLit = 1;
        PutAll(s.lit);
    }
    LightManager_PortAgain();
    return 1;
}
