/* A car with a model of its own (Port_CarModel.h). Port-only file.
 *
 * A mod's car is a copy of one of the game's (its "extends"): how it drives, sounds and what its AI knows come from
 * there. With "model": "40Somethin.glb" what is drawn is that file's instead, and what the game measures on a car
 * follows it: where the wheels are and how large, what it hits things with, where it breaks.
 *
 * The file is what --export-models writes and Blender reads and writes: y up, z the way the car faces (in Blender: up,
 * and towards -Y), a car about 18 long; one far from that is made 19 long. What an object is, its name says (capitals don't matter):
 *
 *   Wheel front left ...   a wheel, four of them; "front" and "left" may be left out where its place shows it. None:
 *                          the wheels of the car it is made from, where they are on it. A "Wheel front left stand-in"
 *                          only shows where one goes and how large: that car's own wheel is drawn there, that size
 *   Front left damaged     a corner as it looks once it is broken; "Front left" (any name that starts the same, or
 *                          "Loose part") is what it takes the place of. A corner without a damaged one never breaks
 *   Headlight, Taillight   where the lamps shine from, up to two of each a side (any object, an Empty will do: only
 *                          its place counts)
 *   Exhaust                where the nitro's flames come out, up to two
 *   Gadget                 where a gadget sits; without one, on the roof above the middle
 *   Topper                 where a topper sits (Port_Toppers.c); without one, the middle of the roof
 *   anything else          the body
 *
 * and what a material is, too: "Chrome" is all reflection, in the material's colour; "Paint" the picture with the
 * reflection over it; "Glass" the same, darker and more of a mirror; "Metal" a picture that is a mirror, in its own
 * colours; anything else the picture alone. Without a picture
 * its color is one. A material's own
 * property "shine" ("59595928": the reflection's colour, then how much; of "Metal", how light it is where nothing bright
 * is reflected) says it exactly.
 *
 * The car's "setup" in mod.jsonc has the last word on all of that, without another export (HWVX Editor writes it: its Mods
 * page). Places are [left, up, forward] in the model's own space, as large as it is drawn; what isn't there is as the model
 * has it:
 *
 *   "headlights", "taillights"   the left side's, up to two; the right side mirrors them; []: none
 *   "exhausts"                   where the nitro's flames come out, up to eight; []: none
 *   "trails"                     where its ribbons start, up to four; without it, at the rear wheels, or (a car made from
 *                                one of the six that have them on the body) at the exhausts; []: none
 *                                (an exhaust's and a trail's place can have a fourth number, how large its flame or how wide
 *                                its ribbon is: 1 as it comes)
 *   "gadget", "topper"           a place each
 *   "wheels": {"front", "rear"}  "move" [out, up, forward], "size" and "wide" (1: as they are)
 *   "materials": {NAME}          "look" ("paint", "glass", "chrome", "metal", "glow", "plain"), "shine" (as above), "color"
 *                                ("RRGGBB", of one without a picture, or of chrome)
 *
 * The model is moved so that its wheels (its body, without any) stand where those of the car it is made from do, which
 * keeps how it drives. */
#include <SDL3/SDL.h>
#include "common.h"
#include "CarA.h"
#include "Gfx.h"
#include "Motion.h"
#include "World.h"
#include "Port_CarModel.h"
#include "Port_Stage.h"
#include "Port_Proto.h"
#include "Port_Skins.h"
#include "jsonc.h"

enum { MAX_NODES = 512, MAX_MATERIALS = 64, MAX_IMAGES = 32, MAX_BONES = 64, MAX_PARTS = 16, MAX_WHEELS = 8, MAX_CARS = 32, MAX_SIDE = 4096,
       MAX_EXHAUSTS = PORT_CAR_EXHAUSTS, MAX_TRAILS = PORT_CAR_TRAILS, MAX_TURBO = 96 };
enum { WHAT_BODY, WHAT_WHEEL, WHAT_CORNER, WHAT_DAMAGED, WHAT_HEADLIGHT, WHAT_TAILLIGHT, WHAT_EXHAUST, WHAT_GADGET, WHAT_TOPPER, WHAT_NOTHING };
enum { TRIGGER_SPARKS = 1, TRIGGER_GADGET = 4, TRIGGER_FLAME = 5, TRIGGER_GLOW = 6, TRIGGER_RIBBON = 7, TRIGGER_NONE = 99 };      /* SlaveTrigger.type */
enum { LOOK_PLAIN, LOOK_PAINT, LOOK_GLASS, LOOK_CHROME, LOOK_METAL, LOOK_GLOW, NUM_LOOKS };
static const char *const s_looks[NUM_LOOKS] = { "plain", "paint", "glass", "chrome", "metal", "glow" };

void *Gfx_PortTextureImage(u16 id);
void GX_MeshInvalidate(const void *p, u32 size);

typedef f32 Frame[16];                  /* rows as the game has them: three axes, then the place */

typedef struct Node {
    char name[64];
    int parent, mesh, what;
    f32 t[3], r[4], s[3];
    Frame rest;
    f32 lo[3], hi[3];                   /* its mesh, as it stands */
    int front, left;                    /* 1 yes, 0 no: of a wheel, a corner */
    int standIn;                        /* a wheel's place alone */
} Node;

typedef struct Picture {                /* as a pack has it (LoadBTF_RAM): the header, then the pixels it points at */
    u16 head[4];
    u32 data, unused;
    s32 id;                             /* its texture while the pack is loaded, else -1 */
} Picture;

typedef struct Material {
    char name[64];
    u8 look, set;                       /* LOOK_*; set: the car's "setup" has a word on it */
    u8 rgb[3];                          /* what colour it is without a picture */
    u16 flags;
    int metal;                          /* chrome that has a picture (Gfx.h, PORT_METAL) */
    GXColor color;
    int image;                          /* -1: none */
} Material;

typedef struct Use {                    /* a group and the picture it is drawn with */
    GeometryGroup *group;
    int image;
} Use;

typedef struct Corner {
    int node, damaged;                  /* the damaged one's node */
} Corner;

typedef struct Theirs {                 /* a wheel of the car it is made from: the bone it is on, and the size it is given */
    int bone;
    f32 wide, radius;                   /* 0: its own */
} Theirs;

/* What the car's "setup" says of its wheels, front and rear. */
typedef struct WheelSet {
    f32 move[3], size, wide;
    int set;
} WheelSet;

typedef struct CarModel {
    char *path;
    SDL_Time time;
    unsigned number;                    /* the car it is made from */
    JsonNode *setup;                    /* the car's, or NULL: a copy */
    JsonNode *doc;
    const u8 *bin;
    size_t binSize;
    u8 *file;
    char why[160];                      /* it can't be used: NULL-terminated reason, else "" */

    Node node[MAX_NODES], *asRead;      /* asRead: before a setup moved any (kept while it is worked on) */
    int numNodes;
    WheelSet wheelSet[2];               /* rear, front */
    Material material[MAX_MATERIALS];
    int numMaterials;
    Picture image[MAX_IMAGES];
    int numImages, numOfFile;           /* (after the file's own: plain colours) */
    Picture dress[MAX_IMAGES];          /* a skin's, in place of those (Port_CarModelDress); data 0: none */
    Use *use;
    int numUses, capUses;
    int triangles;

    /* what the pack's records point at instead of their own, made once for the car it is made from */
    int built;
    MotionPart rigid[1 + MAX_WHEELS + 8];
    u32 numRigid, numOwn;               /* (numOwn: without the wheels of the car it is made from, which follow) */
    Theirs theirs[MAX_WHEELS];
    int numTheirs;
    Geometry *sized[MAX_WHEELS + 8];    /* those wheels at the size asked for, while the pack is loaded */
    int numSized;
    CarPart part[MAX_PARTS];
    Vector4 partAt[MAX_PARTS];
    CarPartList parts;
    AnimNode pose[MAX_BONES] __attribute__((aligned(16)));
    f32 radius[MAX_WHEELS];
    f32 from[2][3], to[2][3];           /* the size of the body of the car it is made from, and of this one */
    Geometry *shadow;
    f32 lamps[2][2][3];                 /* front, back; the two of the left side */
    int numLamps[2];                    /* -1: none */
    f32 exhaust[MAX_EXHAUSTS][3], gadget[3];
    int numExhaust;                     /* -1: it is said that there is none */
    f32 trail[MAX_TRAILS][3];           /* where the nitro's ribbons start, if that is said */
    f32 exhaustSize[MAX_EXHAUSTS], trailSize[MAX_TRAILS], turboSize[MAX_TURBO];     /* turboSize: of each of turbo */
    int numTrails;                      /* -1: none */
    f32 shift[3], scale;                /* from the model's space to the car's; how much larger than its file */
    SlaveTrigger turbo[MAX_TURBO] __attribute__((aligned(16)));
    f32 topper[3];                      /* where one sits (Port_CarRoof), if the model says */
    int hasTopper;
    f32 wheelAt[2][3], wheelSize[2][2];  /* rear, front: the left wheel's middle in the model's space; its radius, how wide */
    int keep;                           /* it is worked on: what it was read from stays (Port_CarModelWorkshop) */

    const DataPack *pack;               /* the pack it is in now */
    const void *info;
} CarModel;

static CarModel *s_car[MAX_CARS];
static int s_num;

/* A model that never moves on its own: no bone, one moment (Anim.c, the compound kind). */
static struct {
    u8 pad0[4];
    s32 kind;
    f32 minTime, maxTime;
    u32 numBones, numKeysPerFrame;
    u32 mask, flags, times, data;
    u32 numFrames, staticData, numCompound;
    u32 pad1[3];
} s_still __attribute__((aligned(16)));

static void Fail(CarModel *c, const char *why) {
    if (c->why[0] == 0) {
        SDL_strlcpy(c->why, why, sizeof(c->why));
    }
}

/* ---- places ------------------------------------------------------------------------------------ */

static void Identity(f32 *m) {
    SDL_memset(m, 0, sizeof(Frame));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

/* First a, then b. */
static void Times(const f32 *a, const f32 *b, f32 *out) {
    Frame r;
    int i, j;

    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            r[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j];
        }
    }
    SDL_memcpy(out, r, sizeof(r));
}

static void Place(const f32 *t, const f32 *q, const f32 *s, f32 *m) {
    f32 x = q[0], y = q[1], z = q[2], w = q[3];

    m[0] = (1 - 2 * (y * y + z * z)) * s[0]; m[1] = 2 * (x * y + z * w) * s[0]; m[2] = 2 * (x * z - y * w) * s[0]; m[3] = 0;
    m[4] = 2 * (x * y - z * w) * s[1]; m[5] = (1 - 2 * (x * x + z * z)) * s[1]; m[6] = 2 * (y * z + x * w) * s[1]; m[7] = 0;
    m[8] = 2 * (x * z + y * w) * s[2]; m[9] = 2 * (y * z - x * w) * s[2]; m[10] = (1 - 2 * (x * x + y * y)) * s[2]; m[11] = 0;
    m[12] = t[0]; m[13] = t[1]; m[14] = t[2]; m[15] = 1;
}

/* The way back through a placement (turned, sized, moved): out is another than m. */
static int Back(const f32 *m, f32 *out) {
    f32 c[3][3], det;
    int i, j;

    c[0][0] = m[5] * m[10] - m[6] * m[9]; c[0][1] = m[2] * m[9] - m[1] * m[10]; c[0][2] = m[1] * m[6] - m[2] * m[5];
    c[1][0] = m[6] * m[8] - m[4] * m[10]; c[1][1] = m[0] * m[10] - m[2] * m[8]; c[1][2] = m[2] * m[4] - m[0] * m[6];
    c[2][0] = m[4] * m[9] - m[5] * m[8]; c[2][1] = m[1] * m[8] - m[0] * m[9]; c[2][2] = m[0] * m[5] - m[1] * m[4];
    det = m[0] * c[0][0] + m[1] * c[1][0] + m[2] * c[2][0];
    if (SDL_fabsf(det) < 1e-12f) {
        return 0;
    }
    Identity(out);
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            out[i * 4 + j] = c[i][j] / det;
        }
    }
    for (j = 0; j < 3; j++) {
        out[12 + j] = -(m[12] * out[j] + m[13] * out[4 + j] + m[14] * out[8 + j]);
    }
    return 1;
}

static void Through(const f32 *m, const f32 *v, f32 w, f32 *out) {
    f32 x = v[0], y = v[1], z = v[2];
    int j;

    for (j = 0; j < 3; j++) {
        out[j] = x * m[j] + y * m[4 + j] + z * m[8 + j] + w * m[12 + j];
    }
}

static void Grow(f32 *lo, f32 *hi, const f32 *p) {
    int k;

    for (k = 0; k < 3; k++) {
        lo[k] = SDL_min(lo[k], p[k]);
        hi[k] = SDL_max(hi[k], p[k]);
    }
}

static void Empty(f32 *lo, f32 *hi) {
    lo[0] = lo[1] = lo[2] = 1e9f;
    hi[0] = hi[1] = hi[2] = -1e9f;
}

/* ---- the file ---------------------------------------------------------------------------------- */

/* An accessor's numbers, `wide` of them an element, or NULL. SDL_free it. */
static f32 *Numbers(const CarModel *b, long long index, int wide, int *count) {
    static const struct { const char *name; int n; } types[] = { { "SCALAR", 1 }, { "VEC2", 2 }, { "VEC3", 3 }, { "VEC4", 4 } };
    const JsonNode *a = index >= 0 ? Json_At(Json_Get(b->doc, "accessors"), (int)index) : NULL;
    const JsonNode *view = a != NULL ? Json_At(Json_Get(b->doc, "bufferViews"), (int)Json_GetInt(a, "bufferView", -1)) : NULL;
    long long n = Json_GetInt(a, "count", 0), type = Json_GetInt(a, "componentType", 0), at, stride, size;
    const char *shape = Json_GetString(a, "type", "");
    int whole = Json_GetBool(a, "normalized", 0);
    f32 *out;
    int i, k, have = 0;

    for (i = 0; i < (int)SDL_arraysize(types); i++) {
        have = SDL_strcmp(shape, types[i].name) == 0 ? types[i].n : have;
    }
    size = type == 5126 || type == 5125 ? 4 : type == 5123 || type == 5122 ? 2 : type == 5121 || type == 5120 ? 1 : 0;
    if (view == NULL || have != wide || size == 0 || n < 1 || n > 3000000) {
        return NULL;
    }
    at = Json_GetInt(view, "byteOffset", 0) + Json_GetInt(a, "byteOffset", 0);
    stride = Json_GetInt(view, "byteStride", 0);
    stride = stride > 0 ? stride : size * wide;
    if (at < 0 || stride > 4096 || at + stride * (n - 1) + size * wide > (long long)b->binSize ||
        (out = SDL_malloc((size_t)n * (size_t)wide * sizeof(f32))) == NULL) {
        return NULL;
    }
    for (i = 0; i < n; i++) {
        for (k = 0; k < wide; k++) {
            const u8 *p = b->bin + at + stride * i + size * k;
            f32 v = 0.0f;

            if (type == 5126) {
                SDL_memcpy(&v, p, 4);
            } else if (type == 5125) {
                v = (f32)(p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24);
            } else if (size == 2) {
                v = type == 5123 ? (f32)(p[0] | p[1] << 8) : (f32)(s16)(p[0] | p[1] << 8);
                v = whole ? v / (type == 5123 ? 65535.0f : 32767.0f) : v;
            } else {
                v = type == 5121 ? (f32)p[0] : (f32)(s8)p[0];
                v = whole ? v / (type == 5121 ? 255.0f : 127.0f) : v;
            }
            out[i * wide + k] = SDL_isnanf(v) || SDL_isinff(v) ? 0.0f : v;
        }
    }
    *count = (int)n;
    return out;
}

static void Floats(const JsonNode *a, f32 *out, int n) {
    int i;

    for (i = 0; i < n; i++) {
        const JsonNode *x = Json_At(a, i);

        if (x != NULL && x->type == JSON_NUMBER) {
            out[i] = (f32)x->number;
        }
    }
}

static int Has(const char *name, const char *word) {
    return SDL_strcasestr(name, word) != NULL;
}

static int WhatIs(const char *name) {
    if (Has(name, "wheel") && !Has(name, "well") && !Has(name, "arch")) {
        return WHAT_WHEEL;
    }
    if (Has(name, "headlight") || Has(name, "head light")) {
        return WHAT_HEADLIGHT;
    }
    if (Has(name, "taillight") || Has(name, "tail light")) {
        return WHAT_TAILLIGHT;
    }
    if (Has(name, "damage") || Has(name, "broken")) {
        return WHAT_DAMAGED;
    }
    if (SDL_strncasecmp(name, "exhaust", 7) == 0 && SDL_strncasecmp(name, "exhaust pipe", 12) != 0) {
        return WHAT_EXHAUST;
    }
    if (SDL_strncasecmp(name, "gadget", 6) == 0) {
        return WHAT_GADGET;
    }
    if (SDL_strncasecmp(name, "topper", 6) == 0) {
        return WHAT_TOPPER;
    }
    if (SDL_strncasecmp(name, "loose part", 10) == 0 || ((SDL_strncasecmp(name, "front", 5) == 0 || SDL_strncasecmp(name, "rear", 4) == 0) && (Has(name, "left") || Has(name, "right")))) {
        return WHAT_CORNER;
    }
    return WHAT_BODY;
}

/* What a picture is in the game: its sides multiples of 4, bottom row first. */
static const char *ReadInto(Picture *p, const void *data, size_t size) {
    int w = 0, h = 0, y;
    u8 *px, *up, *gx = NULL;

    SDL_zerop(p);
    p->id = -1;
    px = data != NULL ? Port_PictureDecode(NULL, data, size, &w, &h) : NULL;
    if (px == NULL || w < 4 || h < 4 || w > MAX_SIDE || h > MAX_SIDE) {
        const char *why = px == NULL ? "a picture in it is no PNG or JPEG" : "a picture in it is over 4096 pixels a side";

        SDL_free(px);
        return why;
    }
    if ((w | h) & 3) {          /* what sticks out over a multiple of 4 is left off */
        for (y = 0; y < (h & ~3); y++) {
            SDL_memmove(px + (size_t)y * (size_t)(w & ~3) * 4, px + (size_t)y * (size_t)w * 4, (size_t)(w & ~3) * 4);
        }
        w &= ~3;
        h &= ~3;
    }
    if ((up = SDL_malloc((size_t)w * (size_t)h * 4)) != NULL) {
        for (y = 0; y < h; y++) {
            SDL_memcpy(up + (size_t)(h - 1 - y) * (size_t)w * 4, px + (size_t)y * (size_t)w * 4, (size_t)w * 4);
        }
        for (y = 0; y < w * h; y++) {   /* (a car's paint is as shiny as its see-through part says) */
            up[y * 4 + 3] = 0xFF;
        }
        gx = Port_PictureToGX(up, w, h);
        SDL_free(up);
    }
    SDL_free(px);
    if (gx == NULL) {
        return "out of memory";
    }
    p->head[0] = SDL_Swap16(1);         /* RGBA8 */
    p->head[1] = SDL_Swap16((u16)w);
    p->head[2] = SDL_Swap16((u16)h);
    p->head[3] = 0;                     /* no smaller copies */
    p->data = HND(gx);
    return NULL;
}

static void ReadPicture(CarModel *c, const void *data, size_t size) {
    const char *why = ReadInto(&c->image[c->numImages++], data, size);

    if (why != NULL) {
        Fail(c, why);
    }
}

/* A picture of one colour, for a material without one: its number, or -1. */
static int PlainPicture(CarModel *c, u8 r, u8 g, u8 b) {
    u8 px[4 * 4 * 4];
    Picture *p = &c->image[c->numImages];
    u8 *gx;
    int i;

    for (i = 0; i < 16; i++) {
        px[i * 4] = r;
        px[i * 4 + 1] = g;
        px[i * 4 + 2] = b;
        px[i * 4 + 3] = 0xFF;
    }
    if (c->numImages == MAX_IMAGES || (gx = Port_PictureToGX(px, 4, 4)) == NULL) {
        return -1;
    }
    p->head[0] = SDL_Swap16(1);
    p->head[1] = p->head[2] = SDL_Swap16(4);
    p->head[3] = 0;
    p->data = HND(gx);
    p->id = -1;
    return c->numImages++;
}

/* Colours: linear as glTF has them, sRGB as the game does. */
static u8 Shown(f32 v) {
    v = SDL_clamp(v, 0.0f, 1.0f);
    return (u8)((v <= 0.0031308f ? v * 12.92f : 1.055f * SDL_powf(v, 1.0f / 2.4f) - 0.055f) * 255.0f + 0.5f);
}

static void ReadMaterials(CarModel *c) {
    const JsonNode *x = Json_Get(c->doc, "materials");

    for (x = x != NULL ? x->child : NULL; x != NULL && c->numMaterials < MAX_MATERIALS; x = x->next) {
        const JsonNode *pbr = Json_Get(x, "pbrMetallicRoughness"), *tex = Json_Get(pbr, "baseColorTexture");
        const char *name = Json_GetString(x, "name", ""), *shine = Json_GetString(Json_Get(x, "extras"), "shine", NULL);
        const JsonNode *set = Json_Get(Json_Get(c->setup, "materials"), name);
        const char *look = Json_GetString(set, "look", ""), *color = Json_GetString(set, "color", "");
        const JsonNode *coat = Json_Get(Json_Get(x, "extensions"), "KHR_materials_clearcoat");
        Material *m = &c->material[c->numMaterials++];
        f32 rgb[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        int k;
        long long i = tex != NULL ? Json_GetInt(Json_At(Json_Get(c->doc, "textures"), (int)Json_GetInt(tex, "index", -1)), "source", -1) : -1;

        Floats(Json_Get(pbr, "baseColorFactor"), rgb, 4);
        SDL_strlcpy(m->name, name, sizeof(m->name));
        m->image = i >= 0 && i < c->numOfFile ? (int)i : -1;
        m->set = set != NULL;
        for (k = 0; k < 3; k++) {
            m->rgb[k] = Shown(rgb[k]);
        }
        if (SDL_strlen(color) == 6) {
            u32 v = (u32)SDL_strtoul(color, NULL, 16);

            m->rgb[0] = (u8)(v >> 16);
            m->rgb[1] = (u8)(v >> 8);
            m->rgb[2] = (u8)v;
        }
        if (SDL_strncasecmp(name, "chrome", 6) == 0 || (m->image < 0 && Json_GetInt(pbr, "metallicFactor", 1) > 0)) {
            m->look = LOOK_CHROME;
        } else if (SDL_strncasecmp(name, "glass", 5) == 0 || SDL_strncasecmp(name, "window", 6) == 0) {
            m->look = LOOK_GLASS;
        } else if (SDL_strncasecmp(name, "metal", 5) == 0 && SDL_strncasecmp(name, "metallic", 8) != 0) {
            m->look = LOOK_METAL;
        } else if (SDL_strncasecmp(name, "glow", 4) == 0) {
            m->look = LOOK_GLOW;
        } else if (SDL_strncasecmp(name, "paint", 5) == 0 || coat != NULL) {
            m->look = LOOK_PAINT;
        } else {
            m->look = LOOK_PLAIN;
        }
        for (k = 0; k < NUM_LOOKS; k++) {
            if (SDL_strcasecmp(look, s_looks[k]) == 0 && k != m->look) {
                m->look = (u8)k;
                shine = NULL;           /* (the file's is of another look) */
            }
        }
        m->flags = 0x0804;
        SDL_zero(m->color);
        switch (m->look) {
        case LOOK_CHROME:
            m->flags = 0x0806;
            m->image = -1;
            m->color.r = m->rgb[0];
            m->color.g = m->rgb[1];
            m->color.b = m->rgb[2];
            m->color.a = 0xFF;
            break;
        case LOOK_GLASS:
            m->flags = 0x0814;
            m->color.r = 0x66;
            m->color.g = 0x70;
            m->color.b = 0x7E;
            m->color.a = 0x30;
            break;
        case LOOK_METAL:
            m->metal = 1;
            m->color.r = m->color.g = m->color.b = 0xFF;
            m->color.a = 0x50;
            break;
        case LOOK_GLOW:
            m->flags = 0x0800;          /* (not lit) */
            break;
        case LOOK_PAINT:
            m->flags = 0x0814;
            m->color.r = m->color.g = m->color.b = 0x59;
            m->color.a = 0x28;
            break;
        }
        if (m->image < 0 && m->look != LOOK_CHROME) {
            m->image = PlainPicture(c, m->rgb[0], m->rgb[1], m->rgb[2]);
        }
        shine = Json_GetString(set, "shine", m->look == LOOK_CHROME && color[0] != 0 ? NULL : shine);
        if (shine != NULL && SDL_strlen(shine) == 8) {
            u32 v = (u32)SDL_strtoul(shine, NULL, 16);

            m->color.r = (u8)(v >> 24);
            m->color.g = (u8)(v >> 16);
            m->color.b = (u8)(v >> 8);
            m->color.a = (u8)v;
        }
    }
    if (c->numMaterials == 0) {
        c->material[0].flags = 0x0804;
        c->material[0].image = -1;
        c->numMaterials = 1;
    }
}

static void ReadNodes(CarModel *c) {
    const JsonNode *list = Json_Get(c->doc, "nodes"), *x;
    int i, k, round;

    if (list == NULL || list->count < 1 || list->count > MAX_NODES) {
        Fail(c, "it has no objects, or more than 512");
        return;
    }
    for (x = list->child, i = 0; x != NULL; x = x->next, i++) {
        Node *n = &c->node[i];
        const JsonNode *m = Json_Get(x, "matrix");

        SDL_zerop(n);
        SDL_strlcpy(n->name, Json_GetString(x, "name", ""), sizeof(n->name));
        n->parent = -1;
        n->mesh = (int)Json_GetInt(x, "mesh", -1);
        n->r[3] = n->s[0] = n->s[1] = n->s[2] = 1.0f;
        if (m != NULL) {                /* (its own way: Identity's place in rest until all are read) */
            Identity(n->rest);
            Floats(m, n->rest, 16);
        } else {
            Floats(Json_Get(x, "translation"), n->t, 3);
            Floats(Json_Get(x, "rotation"), n->r, 4);
            Floats(Json_Get(x, "scale"), n->s, 3);
            Place(n->t, n->r, n->s, n->rest);
        }
    }
    c->numNodes = list->count;
    for (x = list->child, i = 0; x != NULL; x = x->next, i++) {
        const JsonNode *kids = Json_Get(x, "children");

        for (k = 0; kids != NULL && k < kids->count; k++) {
            long long kid = Json_At(kids, k)->integer;

            if (kid >= 0 && kid < c->numNodes && kid != i) {
                c->node[kid].parent = i;
            }
        }
    }
    {
        Frame *own = SDL_malloc((size_t)c->numNodes * sizeof(*own));

        if (own == NULL) {
            Fail(c, "out of memory");
            return;
        }
        for (i = 0; i < c->numNodes; i++) {
            SDL_memcpy(own[i], c->node[i].rest, sizeof(Frame));
        }
        for (i = 0; i < c->numNodes; i++) {     /* where each stands, up to the top */
            int up = c->node[i].parent;

            for (round = 0; up >= 0 && round < MAX_NODES; round++, up = c->node[up].parent) {
                Times(c->node[i].rest, own[up], c->node[i].rest);
            }
        }
        SDL_free(own);
    }
    for (i = 0; i < c->numNodes; i++) {         /* what each is, by its name or that of what it hangs on */
        Node *n = &c->node[i];
        int up = i;
        const JsonNode *prims = Json_Get(Json_At(Json_Get(c->doc, "meshes"), n->mesh), "primitives"), *p;

        n->what = WHAT_BODY;
        for (round = 0; up >= 0 && round < MAX_NODES && n->what == WHAT_BODY; round++, up = c->node[up].parent) {
            n->what = WhatIs(c->node[up].name);
            n->standIn = n->what == WHAT_WHEEL && (Has(c->node[up].name, "stand-in") || Has(c->node[up].name, "stand in"));
        }
        Empty(n->lo, n->hi);
        for (p = n->mesh >= 0 && prims != NULL ? prims->child : NULL; p != NULL; p = p->next) {
            int count = 0;
            f32 *pos = Numbers(c, Json_GetInt(Json_Get(p, "attributes"), "POSITION", -1), 3, &count), at[3];

            for (k = 0; k < count; k++) {
                Through(n->rest, &pos[k * 3], 1.0f, at);
                Grow(n->lo, n->hi, at);
            }
            SDL_free(pos);
        }
        if (n->lo[0] > n->hi[0]) {
            if (n->what < WHAT_HEADLIGHT) {
                n->what = WHAT_NOTHING;
            }
            SDL_memcpy(n->lo, &n->rest[12], sizeof(n->lo));
            SDL_memcpy(n->hi, &n->rest[12], sizeof(n->hi));
            n->mesh = -1;
        }
    }
}

/* Whether what it is called, or else where it is, puts it at the front and on the left (x up: Port_ModelExport.c). */
static void Sides(CarModel *c) {
    f32 mid = 0.0f, lo[3], hi[3];
    int i;

    Empty(lo, hi);
    for (i = 0; i < c->numNodes; i++) {
        if (c->node[i].mesh >= 0 && c->node[i].what < WHAT_HEADLIGHT) {
            Grow(lo, hi, c->node[i].lo);
            Grow(lo, hi, c->node[i].hi);
        }
    }
    if (hi[2] - lo[2] > 1e-6f && (hi[2] - lo[2] < 8.0f || hi[2] - lo[2] > 40.0f)) {     /* in metres, or inches */
        f32 k = 19.0f / (hi[2] - lo[2]);
        Frame m;

        Identity(m);
        m[0] = m[5] = m[10] = k;
        for (i = 0; i < c->numNodes; i++) {
            int j;

            Times(c->node[i].rest, m, c->node[i].rest);
            for (j = 0; j < 3; j++) {
                c->node[i].lo[j] *= k;
                c->node[i].hi[j] *= k;
            }
        }
        lo[2] *= k;
        hi[2] *= k;
        c->scale = k;
        Port_Log("cars: %s is %.2f long: drawn %.2f times as large", c->path, (double)(19.0f / k), (double)k);
    }
    mid = lo[2] <= hi[2] ? (lo[2] + hi[2]) * 0.5f : 0.0f;
    for (i = 0; i < c->numNodes; i++) {
        Node *n = &c->node[i];

        n->front = Has(n->name, "front") ? 1 : Has(n->name, "rear") || Has(n->name, "back") ? 0 : (n->lo[2] + n->hi[2]) * 0.5f > mid;
        n->left = Has(n->name, "left") ? 1 : Has(n->name, "right") ? 0 : n->lo[0] + n->hi[0] > 0.0f;
    }
}

/* The wheels where the car's setup has them, and as large: about their middles. */
static void MoveWheels(CarModel *c) {
    const JsonNode *wheels = Json_Get(c->setup, "wheels");
    int front, left, i, k;

    for (front = 0; front < 2; front++) {
        const JsonNode *x = Json_Get(wheels, front ? "front" : "rear");
        WheelSet *set = &c->wheelSet[front];

        SDL_zerop(set);
        set->size = set->wide = 1.0f;
        if (x == NULL) {
            continue;
        }
        set->set = 1;
        Floats(Json_Get(x, "move"), set->move, 3);
        set->size = SDL_clamp((f32)Json_GetNumber(x, "size", 1.0), 0.2f, 5.0f);
        set->wide = SDL_clamp((f32)Json_GetNumber(x, "wide", 1.0), 0.2f, 5.0f);
        for (left = 0; left < 2; left++) {
            f32 lo[3], hi[3], grow[3] = { set->wide, set->size, set->size };
            Frame way;

            Empty(lo, hi);
            for (i = 0; i < c->numNodes; i++) {
                const Node *n = &c->node[i];

                if (n->what == WHAT_WHEEL && n->front == front && n->left == left) {
                    Grow(lo, hi, n->lo);
                    Grow(lo, hi, n->hi);
                }
            }
            Identity(way);
            for (k = 0; k < 3; k++) {
                way[k * 5] = grow[k];
                way[12 + k] = (lo[k] + hi[k]) * 0.5f * (1.0f - grow[k]) + (k == 0 && !left ? -set->move[k] : set->move[k]);
            }
            for (i = 0; i < c->numNodes; i++) {
                Node *n = &c->node[i];

                if (n->what == WHAT_WHEEL && n->front == front && n->left == left) {
                    Times(n->rest, way, n->rest);
                    for (k = 0; k < 3; k++) {
                        n->lo[k] = n->lo[k] * grow[k] + way[12 + k];
                        n->hi[k] = n->hi[k] * grow[k] + way[12 + k];
                    }
                }
            }
        }
    }
}

/* ---- as the game draws --------------------------------------------------------------------------- */

typedef struct Corners {                /* a shape being made */
    f32 (*pos)[4], (*nrm)[4], (*uv)[2];
    int num, cap;
    u16 *tri[MAX_MATERIALS];
    int numTri[MAX_MATERIALS], capTri[MAX_MATERIALS];
} Corners;

static int MoreCorners(Corners *s, int n) {
    if (s->num + n > s->cap) {
        int cap = SDL_max(s->cap * 2, s->num + n);
        void *p = SDL_aligned_alloc(16, (size_t)cap * 16), *q = SDL_aligned_alloc(16, (size_t)cap * 16), *t = SDL_aligned_alloc(16, (size_t)cap * 8);

        if (p == NULL || q == NULL || t == NULL) {
            return 0;
        }
        SDL_memset(p, 0, (size_t)cap * 16);
        SDL_memset(q, 0, (size_t)cap * 16);
        SDL_memset(t, 0, (size_t)cap * 8);
        if (s->num > 0) {
            SDL_memcpy(p, s->pos, (size_t)s->num * 16);
            SDL_memcpy(q, s->nrm, (size_t)s->num * 16);
            SDL_memcpy(t, s->uv, (size_t)s->num * 8);
        }
        SDL_aligned_free(s->pos);
        SDL_aligned_free(s->nrm);
        SDL_aligned_free(s->uv);
        s->pos = p;
        s->nrm = q;
        s->uv = t;
        s->cap = cap;
    }
    return 1;
}

/* Node n's mesh, its corners put through m. */
static void AddMesh(CarModel *c, Corners *s, const Node *n, const f32 *m) {
    const JsonNode *list = Json_Get(Json_At(Json_Get(c->doc, "meshes"), n->mesh), "primitives"), *x;
    Frame way;
    f32 det;

    Times(n->rest, m, way);
    det = way[0] * (way[5] * way[10] - way[6] * way[9]) - way[1] * (way[4] * way[10] - way[6] * way[8]) + way[2] * (way[4] * way[9] - way[5] * way[8]);
    for (x = list != NULL ? list->child : NULL; x != NULL; x = x->next) {
        const JsonNode *at = Json_Get(x, "attributes");
        int num = 0, nn = 0, nu = 0, ni = 0, i, k, mat = (int)Json_GetInt(x, "material", 0);
        f32 *p, *q, *t, *ix;
        int corners;

        if (Json_GetInt(x, "mode", 4) != 4) {
            continue;                   /* (lines, points) */
        }
        p = Numbers(c, Json_GetInt(at, "POSITION", -1), 3, &num);
        q = Numbers(c, Json_GetInt(at, "NORMAL", -1), 3, &nn);
        t = Numbers(c, Json_GetInt(at, "TEXCOORD_0", -1), 2, &nu);
        ix = Numbers(c, Json_GetInt(x, "indices", -1), 1, &ni);
        corners = (ix != NULL ? ni : num) / 3 * 3;
        mat = mat >= 0 && mat < c->numMaterials ? mat : 0;
        if (p == NULL || corners == 0) {
            goto next;
        }
        if (s->num + num > 0xFFF0) {
            Fail(c, "one piece of it has over 65,000 corners: use fewer triangles (Blender's Decimate) or more pieces");
            goto next;
        }
        if (s->numTri[mat] + corners > s->capTri[mat]) {
            int cap = SDL_max(s->capTri[mat] * 2, s->numTri[mat] + corners);
            u16 *more = SDL_realloc(s->tri[mat], (size_t)cap * 2);

            if (more == NULL) {
                Fail(c, "out of memory");
                goto next;
            }
            s->tri[mat] = more;
            s->capTri[mat] = cap;
        }
        if (!MoreCorners(s, num)) {
            Fail(c, "out of memory");
            goto next;
        }
        for (i = 0; i < num; i++) {
            f32 *o = s->pos[s->num + i], *d = s->nrm[s->num + i], len;

            Through(way, &p[i * 3], 1.0f, o);
            if (q != NULL && i < nn) {
                Through(way, &q[i * 3], 0.0f, d);
                len = SDL_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                for (k = 0; k < 3; k++) {
                    d[k] = len > 1e-9f ? d[k] / len : 0.0f;
                }
            }
            if (t != NULL && i < nu) {
                s->uv[s->num + i][0] = t[i * 2];
                s->uv[s->num + i][1] = 1.0f - t[i * 2 + 1];
            }
        }
        for (i = 0; i < corners; i += 3) {
            u16 *o = &s->tri[mat][s->numTri[mat]];

            for (k = 0; k < 3; k++) {
                int v = ix != NULL ? (int)ix[i + k] : i + k;

                o[det < 0.0f && k > 0 ? 3 - k : k] = (u16)(s->num + SDL_clamp(v, 0, num - 1));
            }
            s->numTri[mat] += 3;
        }
        if (q == NULL) {                /* none written: each corner's from its triangles */
            for (i = s->numTri[mat] - corners; i < s->numTri[mat]; i += 3) {
                const u16 *v = &s->tri[mat][i];
                const f32 *a = s->pos[v[0]], *b = s->pos[v[1]], *e = s->pos[v[2]];
                f32 u[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] }, w[3] = { e[0] - a[0], e[1] - a[1], e[2] - a[2] };
                f32 f[3] = { u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0] };

                for (k = 0; k < 9; k++) {
                    s->nrm[v[k / 3]][k % 3] += f[k % 3];
                }
            }
            for (i = 0; i < num; i++) {
                f32 *d = s->nrm[s->num + i], len = SDL_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);

                for (k = 0; k < 3; k++) {
                    d[k] = len > 1e-9f ? d[k] / len : 0.0f;
                }
            }
        }
        s->num += num;
    next:
        SDL_free(p);
        SDL_free(q);
        SDL_free(t);
        SDL_free(ix);
    }
}

/* How high the shape is at x, z: the highest triangle over it, or -1e9. */
static f32 Height(const Corners *s, f32 x, f32 z) {
    f32 best = -1e9f;
    int i, m;

    for (m = 0; m < MAX_MATERIALS; m++) {
        for (i = 0; i < s->numTri[m]; i += 3) {
            const f32 *a = s->pos[s->tri[m][i]], *b = s->pos[s->tri[m][i + 1]], *c = s->pos[s->tri[m][i + 2]];
            f32 det = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]), u, v;

            if (SDL_fabsf(det) < 1e-9f) {
                continue;
            }
            u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / det;
            v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / det;
            if (u >= -0.001f && v >= -0.001f && u + v <= 1.001f) {
                best = SDL_max(best, u * a[1] + v * b[1] + (1.0f - u - v) * c[1]);
            }
        }
    }
    return best;
}

/* The outline of a ring of `around` points about the car's length, of `rings` one behind another, closed at both ends:
 * what a shadow is cast by has to be closed, of few triangles, and need not be much like the car (Port_ProtoCars.c). */
static void Tube(Corners *out, int group, const f32 (*p)[3], int rings, int around) {
    int i, k, n = 0, first = out->num;
    u16 *t = SDL_malloc((size_t)(rings * around * 6 + around * 6) * 2);

    if (t == NULL || !MoreCorners(out, rings * around)) {
        SDL_free(t);
        return;
    }
    for (i = 0; i < rings * around; i++) {
        SDL_memcpy(out->pos[out->num++], p[i], 3 * sizeof(f32));
    }
    for (i = 0; i + 1 < rings; i++) {
        for (k = 0; k < around; k++) {
            int a = first + i * around + k, b = first + i * around + (k + 1) % around;

            t[n++] = (u16)a; t[n++] = (u16)b; t[n++] = (u16)(b + around);
            t[n++] = (u16)a; t[n++] = (u16)(b + around); t[n++] = (u16)(a + around);
        }
    }
    for (k = 1; k + 1 < around; k++) {
        int a = first + (rings - 1) * around;

        t[n++] = (u16)first; t[n++] = (u16)(first + k + 1); t[n++] = (u16)(first + k);
        t[n++] = (u16)a; t[n++] = (u16)(a + k); t[n++] = (u16)(a + k + 1);
    }
    if (out->numTri[group] + n > out->capTri[group]) {
        u16 *more = SDL_realloc(out->tri[group], (size_t)(out->numTri[group] + n) * 2);

        if (more == NULL) {
            SDL_free(t);
            return;
        }
        out->tri[group] = more;
        out->capTri[group] = out->numTri[group] + n;
    }
    SDL_memcpy(&out->tri[group][out->numTri[group]], t, (size_t)n * 2);
    out->numTri[group] += n;
    SDL_free(t);
}

/* Cut across the body at z: how far it goes each way round, as the corners of a ring. */
static int Section(const Corners *s, f32 z, f32 (*ring)[3], int around) {
    f32 far[16], mid[2] = { 0.0f, 0.0f };
    int i, k, m, n = 0;

    for (k = 0; k < around; k++) {
        far[k] = -1e9f;
    }
    for (m = 0; m < MAX_MATERIALS; m++) {
        for (i = 0; i < s->numTri[m]; i++) {
            const f32 *a = s->pos[s->tri[m][i]], *b = s->pos[s->tri[m][i - i % 3 + (i + 1) % 3]];

            if ((a[2] - z) * (b[2] - z) <= 0.0f && a[2] != b[2]) {
                f32 at = (z - a[2]) / (b[2] - a[2]), x = a[0] + (b[0] - a[0]) * at, y = a[1] + (b[1] - a[1]) * at;

                for (k = 0; k < around; k++) {
                    f32 way = 6.2831853f * (f32)k / (f32)around;

                    far[k] = SDL_max(far[k], x * SDL_cosf(way) + y * SDL_sinf(way));
                }
                n++;
            }
        }
    }
    for (k = 0; k < around && n > 0; k++) {         /* where one side meets the next */
        f32 a = 6.2831853f * (f32)k / (f32)around, b = 6.2831853f * (f32)(k + 1) / (f32)around, det = SDL_sinf(b - a), p = far[k], q = far[(k + 1) % around];

        ring[k][0] = (p * SDL_sinf(b) - q * SDL_sinf(a)) / det;
        ring[k][1] = (q * SDL_cosf(a) - p * SDL_cosf(b)) / det;
        ring[k][2] = z;
        mid[0] += ring[k][0] / (f32)around;
        mid[1] += ring[k][1] / (f32)around;
    }
    for (k = 0; k < around && n > 0; k++) {         /* a little inside, so that it isn't cast on the car's own sides */
        ring[k][0] = mid[0] + (ring[k][0] - mid[0]) * 0.9f;
        ring[k][1] = mid[1] + (ring[k][1] - mid[1]) * 0.9f;
    }
    return n > 0;
}

static f32 s_always[1] = { 1e9f };

/* What was gathered as the game draws a model (PORT_LAYOUT_INDEXED_NOCULL): one level, however far. */
static Geometry *Shape(CarModel *c, Corners *s) {
    enum { HEAD = 0x50 };
    Geometry *top, *lod;
    GeometryGroup *grp;
    PTR32(void) *vb;
    u8 *clr;
    f32 lo[3], hi[3], away = 0.0f, across = 0.0f;
    int groups = 0, i, k;

    for (i = 0; i < c->numMaterials; i++) {
        groups += s->numTri[i] > 0;
    }
    if (groups == 0) {
        return NULL;
    }
    top = SDL_aligned_alloc(16, HEAD);
    lod = SDL_aligned_alloc(16, HEAD);
    grp = SDL_aligned_alloc(16, (size_t)groups * sizeof(GeometryGroup));
    vb = SDL_aligned_alloc(16, 32);
    clr = SDL_aligned_alloc(16, (size_t)s->num * 4 + 16);
    if (c->numUses + groups > c->capUses) {
        Use *more = SDL_realloc(c->use, (size_t)(c->capUses + groups + 64) * sizeof(Use));

        if (more != NULL) {
            c->use = more;
            c->capUses += groups + 64;
        }
    }
    if (top == NULL || lod == NULL || grp == NULL || vb == NULL || clr == NULL || c->numUses + groups > c->capUses) {
        Fail(c, "out of memory");
        return NULL;
    }
    SDL_memset(top, 0, HEAD);
    SDL_memset(lod, 0, HEAD);
    SDL_memset(grp, 0, (size_t)groups * sizeof(GeometryGroup));
    SDL_memset(vb, 0, 32);
    SDL_memset(clr, 0xFF, (size_t)s->num * 4 + 16);
    Empty(lo, hi);
    for (i = 0; i < s->num; i++) {
        const f32 *p = s->pos[i];

        Grow(lo, hi, p);
        away = SDL_max(away, SDL_sqrtf(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]));
    }
    for (i = groups = 0; i < c->numMaterials; i++) {
        u16 *tris;

        if (s->numTri[i] == 0 || (tris = SDL_aligned_alloc(16, ((size_t)s->numTri[i] + 1) * 2 + 16)) == NULL) {
            continue;
        }
        SDL_memcpy(tris, s->tri[i], (size_t)s->numTri[i] * 2);
        tris[s->numTri[i]] = 0;
        grp[groups].flags = c->material[i].flags;
        grp[groups].color = c->material[i].color;
        if (c->material[i].metal) {
            SDL_memcpy(grp[groups].pad08, PORT_METAL, 4);
        }
        grp[groups].texture = 0xFFFF;
        grp[groups].dlSize = (u32)s->numTri[i] / 3;
        SETP(grp[groups].displayList, (void *)tris);
        c->use[c->numUses].group = &grp[groups++];
        c->use[c->numUses++].image = c->material[i].image;
        c->triangles += s->numTri[i] / 3;
    }
    SETP(vb[0], (void *)s->pos);
    SETP(vb[1], (void *)clr);
    SETP(vb[2], (void *)s->uv);
    SETP(vb[3], (void *)s->nrm);
    lod->portLayout = PORT_LAYOUT_INDEXED_NOCULL;
    lod->numGroups = (u16)groups;
    *(u32 *)&lod->skipDraw = (u32)s->num;       /* (a level has its corners' count there) */
    SETP(lod->groups, grp);
    SETP(lod->lodDistances, (f32 *)vb);
    top->numGroups = 1;
    SETP(top->groups, (GeometryGroup *)lod);
    SETP(top->lodDistances, (f32 *)s_always);
    for (k = 0; k < 3; k++) {
        top->bboxMin[k] = lo[k];
        top->bboxMax[k] = hi[k];
        top->center[k] = (lo[k] + hi[k]) * 0.5f;
        across += (hi[k] - lo[k]) * (hi[k] - lo[k]) * 0.25f;
    }
    top->bboxMin[3] = away;
    top->bboxMax[3] = SDL_sqrtf(across);
    top->center[3] = 1.0f;
    s->pos = NULL;                              /* the shape's now */
    s->nrm = NULL;
    s->uv = NULL;
    return top;
}

static void DropCorners(Corners *s) {
    int i;

    SDL_aligned_free(s->pos);
    SDL_aligned_free(s->nrm);
    SDL_aligned_free(s->uv);
    for (i = 0; i < MAX_MATERIALS; i++) {
        SDL_free(s->tri[i]);
    }
    SDL_zerop(s);
}

/* ---- in place of the car it is made from ------------------------------------------------------------ */

/* A drawn geometry's nearest level: every corner through m, into lo and hi. */
static void Measure(const Geometry *geom, const f32 *m, f32 *lo, f32 *hi, u32 *triangles) {
    const Geometry *lod = geom != NULL && geom->numGroups != 0 ? (const Geometry *)GETP(geom->groups) : NULL;
    const u32 *arrays = lod != NULL ? (const u32 *)GETP(lod->lodDistances) : NULL;
    u32 g, i;

    if (arrays == NULL || arrays[0] == 0 || (lod->portLayout != PORT_LAYOUT_INDEXED && lod->portLayout != PORT_LAYOUT_INDEXED_NOCULL)) {
        return;
    }
    for (g = 0; g < lod->numGroups; g++) {
        const GeometryGroup *grp = &GETP(lod->groups)[g];
        const u16 *list = GETP(grp->displayList);
        const f32 (*pos)[4] = PTR(arrays[0]);
        f32 p[3];

        if (list == NULL || (grp->flags & 0x4000) || grp->dlSize > 0x20000 || (list[0] & 0x8000)) {
            continue;
        }
        *triangles += grp->dlSize;
        for (i = 0; i < grp->dlSize * 3; i++) {
            Through(m, pos[list[i]], 1.0f, p);
            Grow(lo, hi, p);
        }
    }
}

/* Each bone's parent, from the order they are walked in (Gfx_AnimTraverseHeirarchyToMatrices); -1: none. */
static void Parents(const AnimNode *pose, u32 num, int *parent) {
    int stack[MAX_BONES], left[MAX_BONES], depth = 0;
    u32 i;

    for (i = 0; i < num; i++) {
        while (depth > 0 && left[depth - 1] == 0) {
            depth--;
        }
        parent[i] = depth > 0 ? stack[depth - 1] : -1;
        if (depth > 0) {
            left[depth - 1]--;
        }
        if (pose[i].numChildren > 0 && depth < MAX_BONES) {
            stack[depth] = (int)i;
            left[depth++] = pose[i].numChildren;
        }
    }
}

/* Which of the model's wheels a wheel of the car it is made from becomes, -1: none. */
static int WheelFor(const CarModel *c, int front, int left) {
    int i, best = -1, most = -1;

    for (i = 0; i < c->numNodes; i++) {
        const Node *n = &c->node[i];
        int fit = (n->front == front) * 2 + (n->left == left);

        if (n->what == WHAT_WHEEL && fit > most) {
            most = fit;
            best = i;
        }
    }
    return best;
}

/* A wheel may be several objects (rim, tyre): all of the same corner's. */
static int SameWheel(const Node *a, const Node *b) {
    return a->what == WHAT_WHEEL && b->what == WHAT_WHEEL && a->front == b->front && a->left == b->left;
}

/* A wheel's bone goes where its middle is to be; the one a front wheel is steered by goes with it. */
static void PutBone(CarModel *c, const f32 *bones, const int *parent, u32 num, u32 bone, int body, const f32 *hub) {
    int up = bone < num ? parent[bone] : -1, k;
    Frame back;

    Identity(back);
    if (up >= 0 && up != body && c->pose[up].numChildren == 1) {
        int top = parent[up];
        f32 at[3];

        for (k = 0; k < 3; k++) {
            at[k] = hub[k] - (bones[bone * 16 + 12 + (u32)k] - bones[up * 16 + 12 + k]);
        }
        if (top < 0 || Back(&bones[top * 16], back)) {
            Through(back, at, 1.0f, c->pose[up].pos);
        }
    } else if (up < 0 || Back(&bones[up * 16], back)) {
        f32 local[3];

        Through(back, hub, 1.0f, local);
        SDL_memcpy(c->pose[bone].pos, local, sizeof(local));
    }
}

static void MeasureWheel(const MotionAnim *model, u32 bone, PortCarWheel *o);

/* A list of places of the car's setup, in the car's space: how many, 0 for no such list, -1 for an empty one. size: how
 * large each is, or NULL. */
static int Spots(const CarModel *c, const char *key, f32 (*out)[3], f32 *size, int max) {
    const JsonNode *list = Json_Get(c->setup, key), *x;
    int n = 0, k;

    if (list == NULL || list->type != JSON_ARRAY) {
        return 0;
    }
    for (x = list->child; x != NULL && n < max; x = x->next) {
        if (x->type == JSON_ARRAY && x->count >= 3) {
            SDL_zeroa(out[n]);
            Floats(x, out[n], 3);
            for (k = 0; k < 3; k++) {
                out[n][k] = SDL_clamp(out[n][k], -60.0f, 60.0f) + c->shift[k];
            }
            if (size != NULL) {
                f32 all[4] = { 0.0f, 0.0f, 0.0f, 1.0f };

                Floats(x, all, SDL_min(x->count, 4));
                size[n] = SDL_clamp(all[3], 0.1f, 10.0f);
            }
            n++;
        }
    }
    return n > 0 ? n : -1;
}

static int Spot(const CarModel *c, const char *key, f32 *out) {
    const JsonNode *x = Json_Get(c->setup, key);
    int k;

    if (x == NULL || x->type != JSON_ARRAY || x->count < 3) {
        return 0;
    }
    Floats(x, out, 3);
    for (k = 0; k < 3; k++) {
        out[k] = SDL_clamp(out[k], -60.0f, 60.0f) + c->shift[k];
    }
    return 1;
}

static void Build(CarModel *c, CarAInfo *ci, MotionAnim *model, CreatureSkeleton *skel) {
    static f32 bones[MAX_BONES * 16] __attribute__((aligned(16)));
    const CarPartList *was = GETP(model->parts);
    int parent[MAX_BONES], wheelNode[MAX_WHEELS], body = -1, i, k, w, numWheels = (int)SDL_min(ci->numWheels, (u32)MAX_WHEELS), own = 0, corners;
    f32 mlo[3], mhi[3], shift[3] = { 0.0f, 0.0f, 0.0f }, mid = 0.0f, drop[3] = { 0.0f, 0.0f, 0.0f };
    Frame toBody, move, m;
    u32 most = 0;
    Corners s;
    Corner corner[MAX_PARTS / 2];

    SDL_zero(s);
    /* as the car it is made from stands: its own pose, then the first key frame over it (Port_ModelExport.c) */
    SDL_memcpy(c->pose, GETP(skel->nodes), skel->numBones * sizeof(AnimNode));
    if (GETP(model->keys) != NULL) {
        Gfx_AnimExtractKeyFrame(GETP(model->keys), 0.0f, c->pose, (s32)skel->numBones);
    }
    for (w = 0; w < numWheels; w++) {           /* (a wheel's turn is the game's: CarA_Extract_Keyframes) */
        Quaternion *r = &c->pose[GETP(ci->wheels)[w].bone].rot;

        r->x = r->y = r->z = 0.0f;
        r->w = 1.0f;
    }
    Gfx_AnimTraverseHeirarchyToMatrices(c->pose, skel->numBones, bones);
    Parents(c->pose, skel->numBones, parent);
    Empty(c->from[0], c->from[1]);
    for (i = 0; i < (int)model->numRigid; i++) {
        const MotionPart *p = &GETP(model->rigid)[i];
        u32 n = 0;

        for (w = 0; w < numWheels && GETP(ci->wheels)[w].bone != p->mtxIndex; w++) {
        }
        if (w == numWheels && p->mtxIndex < skel->numBones) {
            Measure(GETP(p->geom), &bones[p->mtxIndex * 16], c->from[0], c->from[1], &n);
            if (n > most) {
                most = n;
                body = p->mtxIndex;
            }
        }
    }
    for (i = 0; was != NULL && i < (int)was->count; i++) {
        const CarPart *p = &GETP(was->parts)[i];
        u32 n = 0;

        if (!(p->flags & 1) && p->mtxIndex < skel->numBones) {
            SDL_memcpy(m, &bones[p->mtxIndex * 16], sizeof(m));
            if (p->xform && GETP(p->offset) != NULL) {
                Through(&bones[p->mtxIndex * 16], &GETP(p->offset)->x, 1.0f, &m[12]);
            }
            Measure(GETP(p->geom), m, c->from[0], c->from[1], &n);
        }
    }
    if (body < 0 || !Back(&bones[body * 16], toBody)) {
        Fail(c, "the car it is made from has no body to take the place of");
        return;
    }

    /* its wheels, and with them where all of it goes */
    for (i = 0; i < c->numNodes; i++) {
        own += c->node[i].what == WHAT_WHEEL;
    }
    for (w = 0; w < numWheels; w++) {
        mid += bones[GETP(ci->wheels)[w].bone * 16 + 14] / (f32)numWheels;
    }
    if (own > 0) {
        f32 ground[2] = { 0.0f, 0.0f }, lo[2] = { 1e9f, 1e9f }, hi[2] = { -1e9f, -1e9f };

        for (w = 0; w < numWheels; w++) {
            const f32 *at = &bones[GETP(ci->wheels)[w].bone * 16 + 12];
            const Node *n;
            f32 nlo[3], nhi[3];

            wheelNode[w] = WheelFor(c, at[2] >= mid, at[0] >= 0.0f);
            n = &c->node[wheelNode[w]];
            Empty(nlo, nhi);
            for (i = 0; i < c->numNodes; i++) {
                if (SameWheel(&c->node[i], n)) {
                    Grow(nlo, nhi, c->node[i].lo);
                    Grow(nlo, nhi, c->node[i].hi);
                }
            }
            c->radius[w] = SDL_max(nhi[1] - nlo[1], nhi[2] - nlo[2]) * 0.5f;
            ground[0] += (at[1] - GETP(ci->wheels)[w].offset) / (f32)numWheels;
            ground[1] += ((nlo[1] + nhi[1]) * 0.5f - c->radius[w]) / (f32)numWheels;
            lo[0] = SDL_min(lo[0], at[2]);
            hi[0] = SDL_max(hi[0], at[2]);
            lo[1] = SDL_min(lo[1], (nlo[2] + nhi[2]) * 0.5f);
            hi[1] = SDL_max(hi[1], (nlo[2] + nhi[2]) * 0.5f);
        }
        if (numWheels > 0) {
            shift[1] = ground[0] - ground[1];
            shift[2] = (lo[0] + hi[0] - lo[1] - hi[1]) * 0.5f;
        }
    } else {                    /* on the other car's wheels: as low as its body, and its middle there */
        Empty(mlo, mhi);
        for (i = 0; i < c->numNodes; i++) {
            if (c->node[i].mesh >= 0 && (c->node[i].what == WHAT_BODY || c->node[i].what == WHAT_CORNER)) {
                Grow(mlo, mhi, c->node[i].lo);
                Grow(mlo, mhi, c->node[i].hi);
            }
        }
        if (mlo[0] <= mhi[0] && c->from[0][0] <= c->from[1][0]) {
            shift[1] = c->from[0][1] - mlo[1];
            shift[2] = (c->from[0][2] + c->from[1][2] - mlo[2] - mhi[2]) * 0.5f;
        }
        if (numWheels > 0 && (c->wheelSet[0].set || c->wheelSet[1].set)) {      /* they stay on the ground: the body goes up or down */
            f32 z[2][2] = { { 1e9f, -1e9f }, { 1e9f, -1e9f } };

            for (w = 0; w < numWheels; w++) {
                const f32 *at = &bones[GETP(ci->wheels)[w].bone * 16 + 12];
                const WheelSet *set = &c->wheelSet[at[2] >= mid];

                drop[1] += (GETP(ci->wheels)[w].offset * (set->size - 1.0f) - set->move[1]) / (f32)numWheels;
                z[0][0] = SDL_min(z[0][0], at[2]);
                z[0][1] = SDL_max(z[0][1], at[2]);
                z[1][0] = SDL_min(z[1][0], at[2] + set->move[2]);
                z[1][1] = SDL_max(z[1][1], at[2] + set->move[2]);
            }
            drop[2] = (z[0][0] + z[0][1] - z[1][0] - z[1][1]) * 0.5f;
            shift[1] += drop[1];
            shift[2] += drop[2];
        }
    }
    SDL_memcpy(c->shift, shift, sizeof(c->shift));
    Identity(move);
    SDL_memcpy(&move[12], shift, sizeof(shift));

    /* the body, and the corners that break */
    corners = 0;
    for (i = 0; i < c->numNodes; i++) {
        int d, found = -1;

        if (c->node[i].what != WHAT_CORNER) {
            continue;
        }
        for (d = 0; d < c->numNodes; d++) {
            if (c->node[d].what == WHAT_DAMAGED && c->node[d].front == c->node[i].front && c->node[d].left == c->node[i].left) {
                found = d;
            }
        }
        for (k = 0; k < corners && found >= 0; k++) {
            found = corner[k].damaged == found ? -1 : found;
        }
        if (found < 0 || corners == (int)SDL_arraysize(corner)) {
            c->node[i].what = WHAT_BODY;
            continue;
        }
        corner[corners].node = i;
        corner[corners++].damaged = found;
    }
    Empty(mlo, mhi);
    Times(move, toBody, m);
    for (i = 0; i < c->numNodes; i++) {
        const Node *n = &c->node[i];

        if (n->mesh >= 0 && (n->what == WHAT_BODY || n->what == WHAT_CORNER)) {
            Grow(mlo, mhi, n->lo);
            Grow(mlo, mhi, n->hi);
        }
        if (n->what == WHAT_BODY && n->mesh >= 0) {
            AddMesh(c, &s, n, m);
        }
    }
    c->numRigid = 0;
    SETP(c->rigid[0].geom, Shape(c, &s));
    c->rigid[0].mtxIndex = (u16)body;
    if (GETP(c->rigid[0].geom) == NULL) {
        Fail(c, "it has no body");
        DropCorners(&s);
        return;
    }
    c->numRigid = 1;
    DropCorners(&s);
    for (k = 0; k < 3; k++) {
        c->to[0][k] = mlo[k] + shift[k];
        c->to[1][k] = mhi[k] + shift[k];
    }
    c->parts.count = 0;
    for (k = 0; k < 2; k++) {                   /* whole ones first, as in the game's */
        for (i = 0; i < corners; i++) {
            const Node *n = &c->node[corner[i].node], *d = &c->node[k == 0 ? corner[i].node : corner[i].damaged];
            f32 at[3] = { (n->lo[0] + n->hi[0]) * 0.5f + shift[0], (n->lo[1] + n->hi[1]) * 0.5f + shift[1], (n->lo[2] + n->hi[2]) * 0.5f + shift[2] };
            CarPart *p = &c->part[c->parts.count];
            Geometry *geom;
            Frame off;

            Through(toBody, at, 1.0f, &c->partAt[c->parts.count].x);
            Identity(off);
            off[12] = -c->partAt[c->parts.count].x;
            off[13] = -c->partAt[c->parts.count].y;
            off[14] = -c->partAt[c->parts.count].z;
            Times(m, off, off);
            AddMesh(c, &s, d, off);
            geom = Shape(c, &s);
            DropCorners(&s);
            if (geom == NULL) {
                Fail(c, "a corner of it is empty");
                return;
            }
            SDL_zerop(p);
            p->flags = k == 0 ? 2 : 1;
            p->xform = 1;
            p->mtxIndex = (u16)body;
            SETP(p->geom, geom);
            SETP(p->offset, &c->partAt[c->parts.count]);
            c->parts.count++;
        }
    }
    SETP(c->parts.parts, c->part);

    /* the wheels on their bones; the one a front wheel is steered by goes with it */
    for (w = 0; w < numWheels; w++) {
        u32 bone = GETP(ci->wheels)[w].bone;
        MotionPart *p = &c->rigid[c->numRigid];

        if (own == 0) {                         /* those of the car it is made from */
            const f32 *was_ = &bones[bone * 16 + 12];
            int front = was_[2] >= mid, left = was_[0] >= 0.0f;
            const WheelSet *set = &c->wheelSet[front];
            Theirs *t = &c->theirs[c->numTheirs++];
            PortCarWheel size;
            f32 hub[3];

            t->bone = (int)bone;
            SDL_zero(size);
            MeasureWheel(model, bone, &size);
            hub[0] = was_[0] + (size.first >= 0 ? (size.x[0] + size.x[1]) * 0.5f : 0.0f) + (left ? set->move[0] : -set->move[0]);
            hub[1] = was_[1] + set->move[1] + drop[1];
            hub[2] = was_[2] + set->move[2] + drop[2];
            if (size.first >= 0 && (c->wheelSet[0].set || c->wheelSet[1].set)) {
                t->wide = (size.x[1] - size.x[0]) * set->wide;
                t->radius = size.radius * set->size;
                c->radius[w] = GETP(ci->wheels)[w].offset * set->size;
                PutBone(c, bones, parent, skel->numBones, bone, body, hub);
            }
            if (left || c->wheelSize[front][0] == 0.0f) {
                for (k = 0; k < 3; k++) {
                    c->wheelAt[front][k] = (k == 0 ? SDL_fabsf(hub[0]) : hub[k]) - shift[k];
                }
                c->wheelSize[front][0] = size.radius * set->size;
                c->wheelSize[front][1] = (size.x[1] - size.x[0]) * set->wide;
            }
        } else {
            const Node *n = &c->node[wheelNode[w]];
            f32 nlo[3], nhi[3], hub[3];
            Frame back;

            Empty(nlo, nhi);
            for (i = 0; i < c->numNodes; i++) {
                if (SameWheel(&c->node[i], n)) {
                    Grow(nlo, nhi, c->node[i].lo);
                    Grow(nlo, nhi, c->node[i].hi);
                }
            }
            for (k = 0; k < 3; k++) {
                hub[k] = (nlo[k] + nhi[k]) * 0.5f + shift[k];
            }
            if (n->left || c->wheelSize[n->front][0] == 0.0f) {
                for (k = 0; k < 3; k++) {
                    c->wheelAt[n->front][k] = k == 0 ? SDL_fabsf(hub[0]) : hub[k] - shift[k];
                }
                c->wheelSize[n->front][0] = c->radius[w];
                c->wheelSize[n->front][1] = nhi[0] - nlo[0];
            }
            PutBone(c, bones, parent, skel->numBones, bone, body, hub);
            /* about its own middle, turned as the bone is */
            SDL_memcpy(m, &bones[bone * 16], sizeof(m));
            SDL_memcpy(&m[12], hub, sizeof(hub));
            if (!Back(m, back)) {
                continue;
            }
            Times(move, back, back);
            if (n->standIn) {
                c->theirs[c->numTheirs].bone = (int)bone;
                c->theirs[c->numTheirs].wide = nhi[0] - nlo[0];
                c->theirs[c->numTheirs++].radius = c->radius[w];
                continue;
            }
            for (i = 0; i < c->numNodes; i++) {
                if (SameWheel(&c->node[i], n)) {
                    AddMesh(c, &s, &c->node[i], back);
                }
            }
            SETP(p->geom, Shape(c, &s));
            p->mtxIndex = (u16)bone;
            c->numRigid += GETP(p->geom) != NULL;
            DropCorners(&s);
        }
    }

    /* the body once more, to measure it: for a gadget's place and the shadow's shape */
    for (i = 0; i < c->numNodes; i++) {
        if (c->node[i].mesh >= 0 && (c->node[i].what == WHAT_BODY || c->node[i].what == WHAT_CORNER)) {
            AddMesh(c, &s, &c->node[i], move);
        }
    }
    /* a gadget goes where the roof is highest in the middle, unless the model says where */
    c->gadget[1] = -1e9f;
    for (i = 0; i <= 40; i++) {
        f32 z = c->to[0][2] + (c->to[1][2] - c->to[0][2]) * (0.3f + 0.4f * (f32)i / 40.0f), y = Height(&s, 0.013f, z);

        if (y > c->gadget[1] + 0.02f) {
            c->gadget[1] = y;
            c->gadget[2] = z;
        }
    }
    i = c->triangles;
    k = c->numUses;
    {
        enum { RINGS = 9, AROUND = 10 };
        static const f32 cut[RINGS] = { 0.03f, 0.08f, 0.2f, 0.35f, 0.5f, 0.65f, 0.8f, 0.92f, 0.97f };
        f32 ring[RINGS * AROUND][3];
        Corners hull;
        int rings = 0, j;

        SDL_zero(hull);
        for (j = 0; j < RINGS; j++) {
            rings += Section(&s, c->to[0][2] + (c->to[1][2] - c->to[0][2]) * cut[j], &ring[rings * AROUND], AROUND);
        }
        if (rings >= 2) {
            Tube(&hull, 0, (const f32 (*)[3])ring, rings, AROUND);
        }
        for (w = 0; w < numWheels && own > 0; w++) {        /* (a wheel lies across: its ring goes round x) */
            const Node *n = &c->node[wheelNode[w]];
            f32 r = c->radius[w] * 0.94f;

            for (j = 0; j < 2 * AROUND; j++) {
                f32 way = 6.2831853f * (f32)(j % AROUND) / (f32)AROUND;

                ring[j][0] = (j < AROUND ? n->lo[0] + 0.05f : n->hi[0] - 0.05f) + shift[0];
                ring[j][1] = (n->lo[1] + n->hi[1]) * 0.5f + shift[1] + SDL_sinf(way) * r;
                ring[j][2] = (n->lo[2] + n->hi[2]) * 0.5f + shift[2] + SDL_cosf(way) * r;
            }
            Tube(&hull, c->numMaterials > 1, (const f32 (*)[3])ring, 2, AROUND);
        }
        c->shadow = Shape(c, &hull);
        DropCorners(&hull);
    }
    c->triangles = i;                           /* (none that is drawn) */
    c->numUses = k;
    DropCorners(&s);

    for (i = 0; i < c->numNodes; i++) {
        const Node *n = &c->node[i];
        int end = n->what == WHAT_HEADLIGHT ? 0 : n->what == WHAT_TAILLIGHT ? 1 : -1;
        f32 at[3];

        for (k = 0; k < 3; k++) {
            at[k] = (n->lo[k] + n->hi[k]) * 0.5f + shift[k];
        }
        if (end >= 0 && at[0] >= 0.0f && c->numLamps[end] < 2) {        /* (the left ones; the right are as they are) */
            SDL_memcpy(c->lamps[end][c->numLamps[end]++], at, sizeof(at));
        } else if (n->what == WHAT_EXHAUST && c->numExhaust < MAX_EXHAUSTS) {
            SDL_memcpy(c->exhaust[c->numExhaust++], at, sizeof(at));
        } else if (n->what == WHAT_GADGET) {
            SDL_memcpy(c->gadget, at, sizeof(at));
        } else if (n->what == WHAT_TOPPER) {
            SDL_memcpy(c->topper, at, sizeof(at));
            c->hasTopper = 1;
        }
    }
    /* the setup's word on them */
    for (i = 0; i < 2; i++) {
        f32 at[2][3];
        int n = Spots(c, i == 0 ? "headlights" : "taillights", at, NULL, 2);

        for (k = 0; k < n; k++) {
            at[k][0] = SDL_fabsf(at[k][0]);
        }
        if (n != 0) {
            SDL_memcpy(c->lamps[i], at, sizeof(at));
            c->numLamps[i] = n;
        }
        if (c->numLamps[i] == 1) {
            SDL_memcpy(c->lamps[i][1], c->lamps[i][0], sizeof(c->lamps[i][0]));
        }
    }
    {
        f32 at[MAX_EXHAUSTS][3];

        for (i = 0; i < MAX_EXHAUSTS; i++) {
            c->exhaustSize[i] = 1.0f;
        }
        i = Spots(c, "exhausts", at, c->exhaustSize, MAX_EXHAUSTS);
        if (i != 0) {
            SDL_memcpy(c->exhaust, at, sizeof(at));
            c->numExhaust = i;
        }
        c->numTrails = Spots(c, "trails", c->trail, c->trailSize, MAX_TRAILS);
        Spot(c, "gadget", c->gadget);
        c->hasTopper |= Spot(c, "topper", c->topper);
    }
    c->numOwn = c->numRigid;
    c->built = 1;
}

/* p, from where the car it is made from has it to where this one does: in the middle still, out by as much more. */
static void Fit(const CarModel *c, f32 *p) {
    int k;

    for (k = 0; k < 3; k++) {
        f32 was = c->from[1][k] - c->from[0][k], is = c->to[1][k] - c->to[0][k];

        p[k] = (c->to[0][k] + c->to[1][k]) * 0.5f + (p[k] - (c->from[0][k] + c->from[1][k]) * 0.5f) * (was > 0.01f ? is / was : 1.0f);
    }
}

/* What the nitro sets off, where this car has its exhausts and where its ribbons start: each exhaust has a flame, a glow and
 * sparks, as the last of the pipes on its side does on the car it is made from, however many pipes that one has. */
static void Turbo(CarModel *c, CarASlaveSet *set) {
    static const u8 kinds[3] = { TRIGGER_GLOW, TRIGGER_FLAME, TRIGGER_SPARKS };
    const SlaveTrigger *was = GETP(set->list.triggers), *like[2][3] = { { NULL } }, *ribbon[2] = { NULL, NULL };
    u32 i, n = 0;
    int k, e, side;

    for (i = 0; i < set->count && was != NULL; i++) {
        const SlaveTrigger *t = &was[i];

        side = t->pos.x >= 0.0f;
        for (k = 0; k < 3 && kinds[k] != t->type; k++) {
        }
        if (t->id == 0 && (t->pos.x != 0.0f || t->pos.y != 0.0f || t->pos.z != 0.0f)) {
            if (k < 3 && c->numExhaust != 0) {
                like[side][k] = like[side][k] == NULL || t->pos.z < like[side][k]->pos.z ? t : like[side][k];
                continue;
            }
            if (t->type == TRIGGER_RIBBON && c->numTrails != 0) {
                ribbon[side] = ribbon[side] == NULL ? t : ribbon[side];
                continue;
            }
        } else {
            k = -1;
            if (t->type == TRIGGER_RIBBON && c->numTrails != 0) {       /* (most cars have theirs on the rear wheels) */
                ribbon[ribbon[0] != NULL] = t;
                continue;
            }
        }
        if (n == MAX_TURBO) {
            continue;
        }
        c->turbo[n] = *t;
        c->turboSize[n] = 1.0f;
        if (k < 0) {
            /* (on a wheel, or of all of the car) */
        } else if (t->type == TRIGGER_RIBBON && c->numExhaust > 0) {     /* behind the exhaust that is the furthest out on its side */
            f32 out = -1e9f;

            for (e = 0; e < c->numExhaust; e++) {
                f32 x = side ? c->exhaust[e][0] : -c->exhaust[e][0];

                if (x > out) {
                    out = x;
                    SDL_memcpy(&c->turbo[n].pos.x, c->exhaust[e], sizeof(c->exhaust[e]));
                }
            }
        } else {
            Fit(c, &c->turbo[n].pos.x);
        }
        n++;
    }
    for (e = 0; e < c->numExhaust; e++) {
        side = c->exhaust[e][0] >= 0.0f;
        for (k = 0; k < 3; k++) {
            const SlaveTrigger *t = like[side][k] != NULL ? like[side][k] : like[!side][k];

            if (t != NULL && n < MAX_TURBO) {
                c->turbo[n] = *t;
                c->turboSize[n] = c->exhaustSize[e];
                SDL_memcpy(&c->turbo[n++].pos.x, c->exhaust[e], sizeof(c->exhaust[e]));
            }
        }
    }
    for (e = 0; e < c->numTrails; e++) {
        side = c->trail[e][0] >= 0.0f;
        if ((ribbon[0] != NULL || ribbon[1] != NULL) && n < MAX_TURBO) {
            c->turbo[n] = *(ribbon[side] != NULL ? ribbon[side] : ribbon[!side]);
            c->turbo[n].id = 0;
            c->turboSize[n] = c->trailSize[e];
            SDL_memcpy(&c->turbo[n++].pos.x, c->trail[e], sizeof(c->trail[e]));
        }
    }
    SETP(set->list.triggers, c->turbo);
    set->count = n;
}

/* What hangs on the car it is made from (its lamps' glow, the nitro's flames, where a gadget sits), where it belongs on
 * this one. */
static void Hang(CarModel *c, CarAInfo *ci) {
    u32 i, j, lamps[2] = { 0, 0 };

    for (i = 0; i < ci->numSlaves; i++) {
        CarASlaveSet *set = &GETP(ci->slaves)[i];

        if (i == 1 && set->count != 0 && GETP(set->list.triggers) != NULL) {
            Turbo(c, set);
            continue;
        }
        for (j = 0; j < set->count && GETP(set->list.triggers) != NULL; j++) {
            SlaveTrigger *t = &GETP(set->list.triggers)[j];
            f32 *p = &t->pos.x;
            int side = p[0] >= 0.0f;

            if (t->id != 0 || (i != 0 && p[0] == 0.0f && p[1] == 0.0f && p[2] == 0.0f)) {
                continue;               /* (on a wheel; all of the car) */
            }
            if (i == 0 && t->type == TRIGGER_GADGET) {
                SDL_memcpy(p, c->gadget, sizeof(c->gadget));
            } else if (i == 0 && t->type == TRIGGER_GLOW && p[2] > 0.0f && c->numLamps[0] != 0) {
                u32 n = lamps[side]++;

                if (n < 2 && c->numLamps[0] > 0 && (n == 0 || SDL_memcmp(c->lamps[0][0], c->lamps[0][1], sizeof(c->lamps[0][0])) != 0)) {
                    p[0] = side ? c->lamps[0][n][0] : -c->lamps[0][n][0];
                    p[1] = c->lamps[0][n][1];
                    p[2] = c->lamps[0][n][2] + 0.15f;
                } else {
                    t->type = TRIGGER_NONE;
                }
            } else if (i != 0) {
                Fit(c, p);
            }
        }
    }
}

/* The file's own: its pictures, materials and objects. Closed by Shut once its shapes are made. */
static void Open(CarModel *c, const char *path) {
    size_t size = 0;
    const JsonNode *x;
    char err[96] = "";
    u32 n;
    int i;

    c->file = SDL_LoadFile(path, &size);
    n = c->file != NULL && size >= 20 ? SDL_Swap32LE(*(const u32 *)(const void *)(c->file + 12)) : 0;
    if (c->file == NULL || size < 28 || SDL_memcmp(c->file, "glTF", 4) != 0 || SDL_memcmp(c->file + 16, "JSON", 4) != 0 || n > size - 28) {
        Fail(c, "it is no .glb file (in Blender: File, Export, glTF 2.0, the format \"glTF Binary\")");
        return;
    }
    c->bin = c->file + 20 + n + 8;
    c->binSize = SDL_min((size_t)SDL_Swap32LE(*(const u32 *)(const void *)(c->file + 20 + n)), size - 28 - n);
    if ((c->doc = Json_Parse((const char *)c->file + 20, n, err, sizeof(err))) == NULL) {
        Fail(c, "it is damaged");
        return;
    }
    x = Json_Get(c->doc, "extensionsRequired");
    if (x != NULL && x->count > 0) {
        Fail(c, "it is compressed: export it without \"Compression\"");
        return;
    }
    x = Json_Get(c->doc, "images");
    for (i = 0; x != NULL && i < x->count && i < MAX_IMAGES; i++) {
        const JsonNode *view = Json_At(Json_Get(c->doc, "bufferViews"), (int)Json_GetInt(Json_At(x, i), "bufferView", -1));
        long long at = Json_GetInt(view, "byteOffset", 0), len = Json_GetInt(view, "byteLength", 0);

        if (view == NULL || at < 0 || len < 8 || at + len > (long long)c->binSize) {
            Fail(c, "a picture isn't inside it");
        } else {
            ReadPicture(c, c->bin + at, (size_t)len);
        }
    }
    c->numOfFile = c->numImages;
    ReadMaterials(c);
    ReadNodes(c);
}

static void Shut(CarModel *c) {
    Json_Free(c->doc);
    SDL_free(c->file);
    c->doc = NULL;
    c->file = NULL;
    c->bin = NULL;
}

/* Whether two values are the same. */
static int Same(const JsonNode *a, const JsonNode *b) {
    if (a == NULL || b == NULL || a->type != b->type || a->count != b->count) {
        return a == b;
    }
    if ((a->type == JSON_NUMBER && a->number != b->number) || (a->type == JSON_STRING && SDL_strcmp(a->string, b->string) != 0) ||
        (a->type == JSON_BOOL && a->boolean != b->boolean)) {
        return 0;
    }
    for (a = a->child, b = b->child; a != NULL && b != NULL; a = a->next, b = b->next) {
        if (((a->key == NULL) != (b->key == NULL)) || (a->key != NULL && SDL_strcmp(a->key, b->key) != 0) || !Same(a, b)) {
            return 0;
        }
    }
    return a == NULL && b == NULL;
}

static void DropSized(CarModel *c);

static void DropPicture(Picture *p) {
    if (p->id >= 0) {
        Gfx_UnLoadTexture((u16)p->id);
    }
    SDL_free(PTR(p->data));
    SDL_zerop(p);
    p->id = -1;
}

static void DropShape(Geometry *g) {
    if (g != NULL) {
        u32 size;
        const void *corners = Port_PropModelCorners(g, &size);

        GX_MeshInvalidate(corners, size);
        Port_PropModelLetGo(g);
    }
}

/* What Build made goes: nothing draws it any more. */
static void Unbuild(CarModel *c) {
    u32 i;

    DropSized(c);
    for (i = 0; i < c->numOwn; i++) {
        DropShape(GETP(c->rigid[i].geom));
    }
    for (i = 0; i < c->parts.count; i++) {
        DropShape(GETP(c->part[i].geom));
    }
    DropShape(c->shadow);
    SDL_zeroa(c->rigid);
    SDL_zeroa(c->part);
    SDL_zero(c->parts);
    SDL_zeroa(c->radius);
    SDL_zeroa(c->numLamps);
    SDL_zeroa(c->wheelSize);
    c->shadow = NULL;
    c->numRigid = c->numOwn = 0;
    c->numTheirs = c->numUses = c->triangles = c->numExhaust = c->numTrails = c->hasTopper = c->built = 0;
}

/* It with another setup: only while it is worked on. */
static void Again(CarModel *c, const JsonNode *setup) {
    Unbuild(c);
    Json_Free(c->setup);
    c->setup = setup != NULL ? Json_Clone(setup) : NULL;
    while (c->numImages > c->numOfFile) {
        DropPicture(&c->image[--c->numImages]);
    }
    c->numMaterials = 0;
    SDL_zeroa(c->material);
    ReadMaterials(c);
    SDL_memcpy(c->node, c->asRead, sizeof(c->node));
    MoveWheels(c);
}

static void Free(CarModel *c) {
    int i;

    Unbuild(c);
    for (i = 0; i < c->numImages; i++) {
        DropPicture(&c->image[i]);
    }
    for (i = 0; i < MAX_IMAGES; i++) {
        DropPicture(&c->dress[i]);
    }
    Shut(c);
    Json_Free(c->setup);
    SDL_free(c->asRead);
    SDL_free(c->use);
    SDL_free(c->path);
    SDL_aligned_free(c);
}

static int s_workshop;

void Port_CarModelWorkshop(int on) {
    s_workshop = on;
}

static CarModel *Read(const char *path, unsigned number, const JsonNode *setup) {
    CarModel *c;
    SDL_PathInfo info;
    int i;

    if (!SDL_GetPathInfo(path, &info)) {
        Port_Log("cars: no file %s", path);
        return NULL;
    }
    setup = setup != NULL && setup->type == JSON_OBJECT && setup->count > 0 ? setup : NULL;
    for (i = 0; i < s_num; i++) {
        c = s_car[i];
        if (c->number == number && SDL_strcmp(c->path, path) == 0 && c->time == info.modify_time && c->keep == s_workshop && (s_workshop || Same(c->setup, setup))) {
            if (s_workshop && c->why[0] == 0 && !Same(c->setup, setup)) {
                Again(c, setup);
            }
            return c;
        }
    }
    for (i = s_num - 1; s_workshop && i >= 0; i--) {        /* (one at a time is worked on) */
        if (s_car[i]->keep && s_car[i]->pack == NULL) {
            Free(s_car[i]);
            s_car[i] = s_car[--s_num];
        }
    }
    /* (one that was changed since is read again; what was made of it before stays: something may still draw it) */
    if (s_num == MAX_CARS) {
        for (i = 0; i < s_num && s_car[i]->pack != NULL; i++) {
        }
        if (i == s_num) {
            Port_Log("cars: too many models at once; %s isn't read", path);
            return NULL;
        }
        s_car[i] = s_car[--s_num];
    }
    if ((c = SDL_aligned_alloc(16, sizeof(*c))) == NULL) {
        return NULL;
    }
    SDL_zerop(c);
    for (i = 0; i < MAX_IMAGES; i++) {
        c->image[i].id = c->dress[i].id = -1;
    }
    c->path = SDL_strdup(path);
    c->time = info.modify_time;
    c->number = number;
    c->setup = setup != NULL ? Json_Clone(setup) : NULL;
    c->scale = 1.0f;
    c->keep = s_workshop;
    s_car[s_num++] = c;
    Open(c, path);
    if (c->why[0] == 0) {
        Sides(c);
        if (c->keep && (c->asRead = SDL_malloc(sizeof(c->node))) != NULL) {
            SDL_memcpy(c->asRead, c->node, sizeof(c->node));
        } else {
            c->keep = 0;
        }
        MoveWheels(c);
    }
    if (c->why[0]) {
        Port_Log("cars: %s can't be used: %s", path, c->why);
    }
    return c;
}

/* What is on a wheel's bone: its first part, how large the tyre is and where it is across. */
static void MeasureWheel(const MotionAnim *model, u32 bone, PortCarWheel *o) {
    int pass, i;

    o->first = -1;
    o->bone = (int)bone;
    o->radius = 0.0f;
    o->x[0] = 1e9f;
    o->x[1] = -1e9f;
    /* the tyre is what is furthest out: how wide it is, without an axle or a brake that goes with it */
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < (int)model->numRigid; i++) {
            const MotionPart *p = &GETP(model->rigid)[i];
            const Geometry *g = p->mtxIndex == bone ? GETP(p->geom) : NULL;
            const Geometry *lod = g != NULL && g->numGroups != 0 ? (const Geometry *)GETP(g->groups) : NULL;
            const u32 *arrays = lod != NULL ? (const u32 *)GETP(lod->lodDistances) : NULL;
            u32 k, v;

            if (arrays == NULL || arrays[0] == 0 || (lod->portLayout != PORT_LAYOUT_INDEXED && lod->portLayout != PORT_LAYOUT_INDEXED_NOCULL)) {
                continue;
            }
            o->first = o->first < 0 ? i : o->first;
            for (k = 0; k < lod->numGroups; k++) {
                const GeometryGroup *grp = &GETP(lod->groups)[k];
                const u16 *list = GETP(grp->displayList);
                const f32 (*pos)[4] = PTR(arrays[0]);

                if (list == NULL || (grp->flags & 0x4000) || grp->dlSize > 0x20000 || (list[0] & 0x8000)) {
                    continue;
                }
                for (v = 0; v < grp->dlSize * 3; v++) {
                    const f32 *q = pos[list[v]];
                    f32 r = SDL_sqrtf(q[1] * q[1] + q[2] * q[2]);

                    if (pass == 0) {
                        o->radius = SDL_max(o->radius, r);
                    } else if (r > o->radius * 0.8f) {
                        o->x[0] = SDL_min(o->x[0], q[0]);
                        o->x[1] = SDL_max(o->x[1], q[0]);
                    }
                }
            }
        }
    }
}

/* A shape of the pack's, made wider and larger: its first level, with corners of its own; the rest stays the pack's. */
static Geometry *Sized(const Geometry *g, const f32 *scale, const f32 *shift) {
    enum { HEAD = 0x50 };
    const Geometry *from = g != NULL && g->numGroups != 0 ? (const Geometry *)GETP(g->groups) : NULL;
    const u32 *was = from != NULL ? (const u32 *)GETP(from->lodDistances) : NULL;
    u32 num = 0, i, v;                          /* its corners: as many as its triangles name */
    Geometry *top, *lod;
    PTR32(void) *vb;
    f32 (*pos)[4], (*nrm)[4] = NULL;
    f32 lo[3], hi[3], away = 0.0f, across = 0.0f;
    int k;

    if (was == NULL || was[0] == 0 || (from->portLayout != PORT_LAYOUT_INDEXED && from->portLayout != PORT_LAYOUT_INDEXED_NOCULL)) {
        return NULL;
    }
    for (i = 0; i < from->numGroups; i++) {
        const GeometryGroup *grp = &GETP(from->groups)[i];
        const u16 *list = GETP(grp->displayList);

        for (v = 0; list != NULL && grp->dlSize <= 0x20000 && v < grp->dlSize * 3; v++) {
            num = SDL_max(num, (u32)(list[v] & 0x7FFF) + 1);
        }
    }
    if (num == 0) {
        return NULL;
    }
    top = SDL_aligned_alloc(16, HEAD);
    lod = SDL_aligned_alloc(16, HEAD);
    vb = SDL_aligned_alloc(16, 32);
    pos = SDL_aligned_alloc(16, (size_t)num * sizeof(*pos));
    nrm = was[3] != 0 ? SDL_aligned_alloc(16, (size_t)num * sizeof(*nrm)) : NULL;
    if (top == NULL || lod == NULL || vb == NULL || pos == NULL || (was[3] != 0 && nrm == NULL)) {
        SDL_aligned_free(top);
        SDL_aligned_free(lod);
        SDL_aligned_free(vb);
        SDL_aligned_free(pos);
        SDL_aligned_free(nrm);
        return NULL;
    }
    SDL_memset(top, 0, HEAD);
    SDL_memset(lod, 0, HEAD);
    SDL_memcpy(top, g, sizeof(*top));
    SDL_memcpy(lod, from, sizeof(*lod));
    SDL_memset(vb, 0, 32);
    SDL_memcpy(vb, was, 16);
    Empty(lo, hi);
    for (i = 0; i < num; i++) {
        const f32 *p = ((const f32 (*)[4])PTR(was[0]))[i];

        for (k = 0; k < 3; k++) {
            pos[i][k] = p[k] * scale[k] + shift[k];
        }
        pos[i][3] = p[3];
        Grow(lo, hi, pos[i]);
        away = SDL_max(away, SDL_sqrtf(pos[i][0] * pos[i][0] + pos[i][1] * pos[i][1] + pos[i][2] * pos[i][2]));
        if (nrm != NULL) {
            const f32 *q = ((const f32 (*)[4])PTR(was[3]))[i];
            f32 n[3] = { q[0] / scale[0], q[1] / scale[1], q[2] / scale[2] }, len = SDL_sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);

            for (k = 0; k < 3; k++) {
                nrm[i][k] = len > 1e-9f ? n[k] / len : q[k];
            }
            nrm[i][3] = q[3];
        }
    }
    SETP(vb[0], (void *)pos);
    if (nrm != NULL) {
        SETP(vb[3], (void *)nrm);
    }
    *(u32 *)&lod->skipDraw = num;               /* (a level has its corners' count there) */
    SETP(lod->lodDistances, (f32 *)vb);
    top->numGroups = 1;
    SETP(top->groups, (GeometryGroup *)lod);
    SETP(top->lodDistances, (f32 *)s_always);
    for (k = 0; k < 3; k++) {
        top->bboxMin[k] = lo[k];
        top->bboxMax[k] = hi[k];
        top->center[k] = (lo[k] + hi[k]) * 0.5f;
        across += (hi[k] - lo[k]) * (hi[k] - lo[k]) * 0.25f;
    }
    top->bboxMin[3] = away;
    top->bboxMax[3] = SDL_sqrtf(across);
    return top;
}

static void DropSized(CarModel *c) {
    int i;

    for (i = 0; i < c->numSized; i++) {
        Geometry *lod = (Geometry *)GETP(c->sized[i]->groups);
        u32 *vb = (u32 *)GETP(lod->lodDistances);

        GX_MeshInvalidate(PTR(vb[0]), *(const u32 *)&lod->skipDraw * 16);
        SDL_aligned_free(PTR(vb[0]));
        SDL_aligned_free(PTR(vb[3]));
        SDL_aligned_free(vb);
        SDL_aligned_free(lod);
        SDL_aligned_free(c->sized[i]);
    }
    c->numSized = 0;
}

/* The wheels of the car it is made from: found again each time its pack is loaded, which is where they are. */
static void PutTheirs(CarModel *c, const MotionAnim *model) {
    int i, t;

    DropSized(c);
    c->numRigid = c->numOwn;
    for (t = 0; t < c->numTheirs; t++) {
        f32 scale[3] = { 1.0f, 1.0f, 1.0f }, shift[3] = { 0.0f, 0.0f, 0.0f };
        PortCarWheel size;

        SDL_zero(size);
        MeasureWheel(model, (u32)c->theirs[t].bone, &size);
        if (c->theirs[t].radius > 0.05f && size.first >= 0 && size.radius > 0.05f && size.x[1] - size.x[0] > 0.05f) {
            scale[0] = c->theirs[t].wide / (size.x[1] - size.x[0]);
            scale[1] = scale[2] = c->theirs[t].radius / size.radius;
            shift[0] = -(size.x[0] + size.x[1]) * 0.5f * scale[0];
        }
        for (i = 0; i < (int)model->numRigid && c->numRigid < SDL_arraysize(c->rigid); i++) {
            const MotionPart *p = &GETP(model->rigid)[i];
            Geometry *g = NULL;

            if (p->mtxIndex != c->theirs[t].bone) {
                continue;
            }
            if (c->theirs[t].radius > 0.05f && c->numSized < (int)SDL_arraysize(c->sized)) {
                g = Sized(GETP(p->geom), scale, shift);
                if (g != NULL) {
                    c->sized[c->numSized++] = g;
                } else {
                    Port_Log("cars: a wheel of the car %s is made from can't be fitted to it", c->path);
                }
            }
            c->rigid[c->numRigid] = *p;
            if (g != NULL) {
                SETP(c->rigid[c->numRigid].geom, g);
            }
            c->numRigid++;
        }
    }
}

/* Its pictures, or a skin's in their place, on what is drawn with them. */
static void Pictures(CarModel *c) {
    int i, k;

    for (i = 0; i < c->numImages; i++) {
        Picture *p = &c->image[i];
        u8 *at = (u8 *)p;

        for (k = 0; k < 2; k++, p = &c->dress[i], at = (u8 *)p) {
            if (p->id < 0 && p->data != 0) {
                p->id = Gfx_LoadTexture_RAM(&at);
            }
        }
    }
    for (i = 0; i < c->numUses; i++) {
        const Picture *p = (k = c->use[i].image) >= 0 ? (c->dress[k].id >= 0 ? &c->dress[k] : &c->image[k]) : NULL;

        c->use[i].group->texture = p != NULL && p->id >= 0 ? (u16)p->id : 0xFFFF;
    }
}

void Port_CarModelPackLoaded(DataPack *pack, unsigned number, const char *path, const struct JsonNode *entry) {
    u8 *base = GETP(pack->base);
    const u32 *table = base != NULL ? PTR(*(u32 *)(base + 4)) : NULL;
    CarAInfo *ci = table != NULL && table[0] != 0 ? PTR(table[0]) : NULL;
    MotionAnim *model = ci != NULL && GETP(ci->modelRef) != NULL ? GETP(GETP(ci->modelRef)->data) : NULL;
    CreatureSkeleton *skel = model != NULL ? GETP(model->skeleton) : NULL;
    CarModel *c;
    CarACollider *coll;
    u32 i;

    if (skel == NULL || skel->numBones == 0 || skel->numBones > MAX_BONES || (c = Read(path, number, Json_Get(entry, "setup"))) == NULL || c->why[0]) {
        return;
    }
    if (!c->built) {
        Build(c, ci, model, skel);
        if (c->why[0]) {
            Port_Log("cars: %s can't be used: %s", path, c->why);
            return;
        }
        Port_Log("cars: %s is car %u: %d triangles, %d pictures, %u pieces that break, %.1f long", path, number, c->triangles, c->numImages,
                 (unsigned)c->parts.count / 2, (double)(c->to[1][2] - c->to[0][2]));
        if (!c->keep) {
            Shut(c);
        }
    }
    Pictures(c);
    PutTheirs(c, model);
    SETP(model->rigid, c->rigid);
    model->numRigid = c->numRigid;
    model->numGeoms = 0;
    SETP(model->parts, c->parts.count > 0 ? &c->parts : NULL);
    SDL_memcpy(GETP(skel->nodes), c->pose, skel->numBones * sizeof(AnimNode));
    s_still.kind = 2;
    s_still.numFrames = 1;
    SETP(model->keys, (void *)&s_still);
    for (i = 0; i < ci->numWheels && i < MAX_WHEELS; i++) {
        if (c->radius[i] > 0.05f) {
            GETP(ci->wheels)[i].offset = c->radius[i];
        }
    }
    coll = GETP(ci->collider);
    if (coll != NULL && coll->type == 0 && GETP(coll->box) != NULL) {
        Fit(c, &GETP(coll->box)[0].x);
        Fit(c, &GETP(coll->box)[1].x);
    } else if (coll != NULL && coll->type == 1 && GETP(coll->hull) != NULL) {
        CarAHull *hull = GETP(coll->hull);

        for (i = 0; i < hull->numVerts; i++) {
            Fit(c, &GETP(hull->verts)[i].x);
        }
    }
    Hang(c, ci);
    SETP(ci->reflectionGeom, c->shadow);
    if (c->keep) {
        SETP(ci->reflectionGeom, NULL);         /* (made for good: not at each change) */
    } else if (c->shadow != NULL) {
        Port_ProtoCarShadow(pack, ci);
    }
    c->pack = pack;
    c->info = ci;
}

void Port_CarModelPackReleased(const DataPack *pack) {
    int i, k;

    for (k = 0; k < s_num; k++) {
        CarModel *c = s_car[k];

        if (c->pack != pack || pack == NULL) {
            continue;
        }
        c->pack = NULL;
        c->info = NULL;
        DropSized(c);
        for (i = 0; i < c->numImages; i++) {
            Picture *p[2] = { &c->image[i], &c->dress[i] };
            int j;

            for (j = 0; j < 2; j++) {
                if (p[j]->id >= 0) {
                    Gfx_UnLoadTexture((u16)p[j]->id);
                    p[j]->id = -1;
                }
            }
        }
    }
}

static const CarModel *Of(const void *info) {
    int i;

    for (i = 0; info != NULL && i < s_num; i++) {
        if (s_car[i]->pack != NULL && s_car[i]->info == info) {
            return s_car[i];
        }
    }
    return NULL;
}

static const CarModel *In(const DataPack *pack) {
    int i;

    for (i = 0; pack != NULL && i < s_num; i++) {
        if (s_car[i]->pack == pack) {
            return s_car[i];
        }
    }
    return NULL;
}

int Port_CarModelHas(const DataPack *pack) {
    return In(pack) != NULL;
}

void Port_CarModelSkins(DataPack *pack, unsigned number) {
    const CarModel *c = In(pack);
    char name[8];
    int i;

    for (i = 0; c != NULL && i < c->numImages; i++) {
        if (c->image[i].id >= 0) {
            SDL_snprintf(name, sizeof(name), "%d", i);
            Port_SkinsTexture((int)number, name, Gfx_PortTextureImage((u16)c->image[i].id), pack);
        }
    }
}

int Port_CarModelIs(const void *info) {
    return Of(info) != NULL;
}

int Port_CarModelLamps(const void *info, int back, float at[2][3]) {
    const CarModel *c = Of(info);

    if (c == NULL || c->numLamps[back] == 0) {
        return 0;
    }
    SDL_memcpy(at, c->lamps[back], sizeof(c->lamps[back]));
    return c->numLamps[back];
}

f32 Port_CarModelSize(const SlaveTrigger *trigger) {
    int i;

    for (i = 0; i < s_num; i++) {
        const CarModel *c = s_car[i];

        if (trigger >= c->turbo && trigger < c->turbo + MAX_TURBO) {
            return c->turboSize[trigger - c->turbo];
        }
    }
    return 0.0f;
}

/* ---- while one is worked on (HWVX Editor: src/port/viewer_car.c) -------------------------------------- */

void Port_CarModelDress(const DataPack *pack, const char *dir) {
    CarModel *c = (CarModel *)In(pack);
    int i;

    for (i = 0; c != NULL && i < c->numOfFile; i++) {
        char *path = NULL;
        size_t size = 0;
        void *data = NULL;

        DropPicture(&c->dress[i]);
        if (dir != NULL && dir[0] != 0 && SDL_asprintf(&path, "%s/%d.png", dir, i) >= 0) {
            data = SDL_LoadFile(path, &size);
        }
        if (data != NULL && ReadInto(&c->dress[i], data, size) != NULL) {
            DropPicture(&c->dress[i]);
        }
        SDL_free(data);
        SDL_free(path);
    }
    if (c != NULL) {
        Pictures(c);
    }
}

const char *Port_CarModelWhy(const char *path) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (s_car[i]->keep && SDL_strcmp(s_car[i]->path, path) == 0) {
            return s_car[i]->why[0] ? s_car[i]->why : NULL;
        }
    }
    return "there is no such file";
}

static void WritePlace(JsonWriter *w, const char *key, const CarModel *c, const f32 *at) {
    int k;

    Jw_BeginArray(w, key, 1);
    for (k = 0; k < 3; k++) {
        Jw_Float(w, NULL, at[k] - c->shift[k]);
    }
    Jw_EndArray(w);
}

int Port_CarModelReport(const CarAInfo *ci, const Matrix4 *bones, const f32 *topper, JsonWriter *w) {
    static const char *const ends[2] = { "headlights", "taillights" }, *const sides[2] = { "rear", "front" };
    static const f32 none[3] = { 0.0f, 0.0f, 0.0f };
    const CarModel *c = Of(ci);
    const CarASlaveSet *turbo = ci != NULL && ci->numSlaves > 1 ? &GETP(ci->slaves)[1] : NULL;
    f32 lamps[2][2][3], seen[MAX_EXHAUSTS][3], size[MAX_EXHAUSTS], wide = 0.0f;
    int i, k, n, num[2] = { 0, 0 };
    u32 j;

    if (c == NULL) {
        return 0;
    }
    Jw_BeginArray(w, "shift", 1);
    for (k = 0; k < 3; k++) {
        Jw_Float(w, NULL, c->shift[k]);
    }
    Jw_EndArray(w);
    Jw_Float(w, "scale", c->scale);
    Jw_Int(w, "triangles", c->triangles);
    WritePlace(w, "lo", c, c->to[0]);
    WritePlace(w, "hi", c, c->to[1]);
    Port_LightsPlaces(ci, lamps, num);
    for (i = 0; i < 2; i++) {
        Jw_BeginArray(w, ends[i], 0);
        for (k = 0; k < num[i]; k++) {
            WritePlace(w, NULL, c, lamps[i][k]);
        }
        Jw_EndArray(w);
    }
    for (i = 0; i < 2; i++) {       /* the exhausts, the trails: as they are set off now */
        Jw_BeginArray(w, i == 0 ? "exhausts" : "trails", 0);
        for (j = 0, n = 0; turbo != NULL && j < turbo->count && n < (i == 0 ? MAX_EXHAUSTS : MAX_TRAILS); j++) {
            const SlaveTrigger *t = &GETP(turbo->list.triggers)[j];
            f32 at[3];

            SDL_memcpy(at, &t->pos.x, sizeof(at));
            if (t->id != 0 && bones != NULL && i == 1) {
                Through(&bones[t->id].v[0].x, &t->pos.x, 1.0f, at);
            } else if (t->id != 0 || SDL_memcmp(at, none, sizeof(none)) == 0) {
                continue;
            }
            if (i == 0 ? t->type != TRIGGER_FLAME && t->type != TRIGGER_GLOW && t->type != TRIGGER_SPARKS : t->type != TRIGGER_RIBBON) {
                continue;
            }
            for (k = 0; k < n && SDL_memcmp(seen[k], at, sizeof(seen[k])) != 0; k++) {
            }
            if (k == n) {
                SDL_memcpy(seen[n++], at, sizeof(seen[0]));
                WritePlace(w, NULL, c, at);
                size[n - 1] = Port_CarModelSize(t);
                if (i == 1 && GETP(t->data) != NULL) {
                    wide = ((const f32 *)GETP(t->data))[12] * 0.72f;      /* TracerDef.length (Tracer.c): half of it; its picture
                                                                           * is bright on 36 % of its width */
                }
            }
        }
        Jw_EndArray(w);
        Jw_BeginArray(w, i == 0 ? "exhaust_sizes" : "trail_sizes", 1);
        for (k = 0; k < n; k++) {
            Jw_Float(w, NULL, size[k] > 0.0f ? size[k] : 1.0f);
        }
        Jw_EndArray(w);
    }
    if (wide > 0.0f) {
        Jw_Float(w, "trail_width", wide);        /* (what is seen of it at the car, of one that is 1 large) */
    }
    WritePlace(w, "gadget", c, c->gadget);
    if (c->hasTopper || topper != NULL) {
        WritePlace(w, "topper", c, c->hasTopper ? c->topper : topper);
    }
    Jw_BeginObject(w, "wheels", 0);
    for (i = 0; i < 2; i++) {
        if (c->wheelSize[i][0] > 0.0f) {
            Jw_BeginObject(w, sides[i], 1);
            Jw_BeginArray(w, "at", 1);
            for (k = 0; k < 3; k++) {
                Jw_Float(w, NULL, c->wheelAt[i][k]);
            }
            Jw_EndArray(w);
            Jw_Float(w, "radius", c->wheelSize[i][0]);
            Jw_Float(w, "width", c->wheelSize[i][1]);
            Jw_EndObject(w);
        }
    }
    Jw_EndObject(w);
    Jw_BeginArray(w, "materials", 0);
    for (i = 0; i < c->numMaterials; i++) {
        const Material *m = &c->material[i];
        char hex[12];

        Jw_BeginObject(w, NULL, 1);
        Jw_String(w, "name", m->name);
        Jw_String(w, "look", s_looks[m->look]);
        SDL_snprintf(hex, sizeof(hex), "%02X%02X%02X%02X", m->color.r, m->color.g, m->color.b, m->color.a);
        Jw_String(w, "shine", hex);
        SDL_snprintf(hex, sizeof(hex), "%02X%02X%02X", m->rgb[0], m->rgb[1], m->rgb[2]);
        Jw_String(w, "color", hex);
        Jw_Int(w, "picture", m->image >= 0 && m->image < c->numOfFile ? m->image : -1);
        Jw_EndObject(w);
    }
    Jw_EndArray(w);
    return 1;
}

/* ---- a wheel alone, put on any car (Port_Rims.c) ----------------------------------------------------- */

struct CarModel *Port_PropModelOpen(const char *path, const char **why) {
    CarModel *c = SDL_aligned_alloc(16, sizeof(*c));
    Frame whole;
    int i;

    if (c == NULL) {
        return NULL;
    }
    SDL_zerop(c);
    Identity(whole);
    Open(c, path);
    Empty(c->to[0], c->to[1]);
    c->radius[0] = 0.0f;
    for (i = 0; i < c->numNodes && c->why[0] == 0; i++) {
        Corners s;
        int k;

        if (c->node[i].mesh < 0) {
            continue;
        }
        SDL_zero(s);
        AddMesh(c, &s, &c->node[i], whole);
        for (k = 0; k < s.num; k++) {
            const f32 *p = s.pos[k];

            Grow(c->to[0], c->to[1], p);
            c->radius[0] = SDL_max(c->radius[0], SDL_sqrtf(p[1] * p[1] + p[2] * p[2]));
        }
        DropCorners(&s);
    }
    if (c->why[0] == 0 && c->radius[0] < 1e-6f) {
        Fail(c, "no object in it has a shape");
    }
    *why = c->why[0] ? c->why : NULL;
    return c;
}

int Port_PropModelPictures(const struct CarModel *c) {
    return c->numImages;
}

const void *Port_PropModelPicture(const struct CarModel *c, int i, int *w, int *h) {
    *w = SDL_Swap16(c->image[i].head[1]);
    *h = SDL_Swap16(c->image[i].head[2]);
    return PTR(c->image[i].data);
}

void Port_PropModelBounds(const struct CarModel *c, f32 *lo, f32 *hi) {
    SDL_memcpy(lo, c->to[0], sizeof(c->to[0]));
    SDL_memcpy(hi, c->to[1], sizeof(c->to[1]));
}

int Port_PropModelSpins(const struct CarModel *c, f32 *at) {
    int i;

    for (i = 0; i < c->numNodes; i++) {
        if (c->node[i].mesh >= 0 && SDL_strncasecmp(c->node[i].name, "spin", 4) == 0) {
            SDL_memcpy(at, &c->node[i].rest[12], sizeof(f32) * 3);
            return 1;
        }
    }
    return 0;
}

struct Geometry *Port_PropModelShape(struct CarModel *c, const f32 *m, const u16 *textures, int spin) {
    Corners s;
    Geometry *g;
    int i, uses;

    SDL_zero(s);
    for (i = 0; i < c->numNodes; i++) {
        if (c->node[i].mesh >= 0 && (spin < 0 || (SDL_strncasecmp(c->node[i].name, "spin", 4) == 0) == spin)) {
            AddMesh(c, &s, &c->node[i], m);
        }
    }
    if (s.num == 0) {
        DropCorners(&s);
        return NULL;
    }
    uses = c->numUses;
    g = c->why[0] == 0 ? Shape(c, &s) : NULL;
    for (i = uses; i < c->numUses; i++) {
        c->use[i].group->texture = c->use[i].image >= 0 ? textures[c->use[i].image] : 0xFFFF;
    }
    c->numUses = uses;
    DropCorners(&s);
    return g;
}

/* The corners that triangles still use, about `at`. */
static void Tidy(Corners *s, const f32 *at, int materials) {
    int *now = SDL_malloc((size_t)SDL_max(s->num, 1) * sizeof(int)), i, k, n = 0;

    if (now == NULL) {
        return;
    }
    for (i = 0; i < s->num; i++) {
        now[i] = -1;
    }
    for (i = 0; i < materials; i++) {
        for (k = 0; k < s->numTri[i]; k++) {
            now[s->tri[i][k]] = 0;
        }
    }
    for (i = 0; i < s->num; i++) {
        if (now[i] == 0) {
            SDL_memcpy(s->pos[n], s->pos[i], sizeof(s->pos[0]));
            SDL_memcpy(s->nrm[n], s->nrm[i], sizeof(s->nrm[0]));
            SDL_memcpy(s->uv[n], s->uv[i], sizeof(s->uv[0]));
            for (k = 0; k < 3; k++) {
                s->pos[n][k] -= at[k];
            }
            now[i] = n++;
        }
    }
    for (i = 0; i < materials; i++) {
        for (k = 0; k < s->numTri[i]; k++) {
            s->tri[i][k] = (u16)now[s->tri[i][k]];
        }
    }
    s->num = n;
    SDL_free(now);
}

struct Geometry *Port_PropModelChunk(struct CarModel *c, const f32 *m, const u16 *textures, int chunk, f32 *at) {
    f32 lo[3], hi[3], mid[3];
    Corners s;
    Geometry *g;
    int i, k, j, uses;

    SDL_zero(s);
    for (i = 0; i < c->numNodes; i++) {
        if (c->node[i].mesh >= 0) {
            AddMesh(c, &s, &c->node[i], m);
        }
    }
    Empty(lo, hi);
    for (i = 0; i < s.num; i++) {
        Grow(lo, hi, s.pos[i]);
    }
    for (k = 0; k < 3; k++) {
        mid[k] = (lo[k] + hi[k]) * 0.5f;
    }
    Empty(lo, hi);
    for (i = 0; i < c->numMaterials; i++) {
        int n = 0;

        for (k = 0; k + 2 < s.numTri[i]; k += 3) {
            u16 *t = &s.tri[i][k];
            int in = 0;

            for (j = 0; j < 3; j++) {
                in |= (s.pos[t[0]][j] + s.pos[t[1]][j] + s.pos[t[2]][j] > mid[j] * 3.0f) << j;
            }
            if (in == chunk) {
                for (j = 0; j < 3; j++) {
                    Grow(lo, hi, s.pos[t[j]]);
                    s.tri[i][n + j] = t[j];
                }
                n += 3;
            }
        }
        s.numTri[i] = n;
    }
    for (k = 0; k < 3; k++) {
        at[k] = (lo[k] + hi[k]) * 0.5f;
    }
    Tidy(&s, at, c->numMaterials);
    uses = c->numUses;
    g = c->why[0] == 0 && s.num > 0 ? Shape(c, &s) : NULL;
    for (i = uses; i < c->numUses; i++) {
        c->use[i].group->texture = c->use[i].image >= 0 ? textures[c->use[i].image] : 0xFFFF;
    }
    c->numUses = uses;
    DropCorners(&s);
    return g;
}

struct Geometry *Port_WheelModelFit(struct CarModel *c, f32 x0, f32 x1, f32 radius, int left, const u16 *textures) {
    Frame m;
    f32 wide, round;

    if (c->radius[0] < 1e-6f || c->to[1][0] - c->to[0][0] < 1e-6f) {
        return NULL;            /* (flat) */
    }
    /* its outside is at +x, as a left wheel's; a right one is its mirror image */
    wide = (x1 - x0) / (c->to[1][0] - c->to[0][0]);
    round = radius / c->radius[0];
    Identity(m);
    m[0] = left ? wide : -wide;
    m[5] = m[10] = round;
    m[12] = left ? x0 - c->to[0][0] * wide : x1 + c->to[0][0] * wide;
    return Port_PropModelShape(c, m, textures, -1);
}

void Port_PropModelLetGo(struct Geometry *g) {
    Geometry *lod = g != NULL ? (Geometry *)GETP(g->groups) : NULL;
    const u32 *vb = lod != NULL ? (const u32 *)GETP(lod->lodDistances) : NULL;
    u32 i;

    if (vb == NULL) {
        return;
    }
    for (i = 0; i < lod->numGroups; i++) {
        SDL_aligned_free(GETP(GETP(lod->groups)[i].displayList));
    }
    for (i = 0; i < 4; i++) {
        SDL_aligned_free(PTR(vb[i]));
    }
    SDL_aligned_free(GETP(lod->groups));
    SDL_aligned_free((void *)vb);
    SDL_aligned_free(lod);
    SDL_aligned_free(g);
}

const void *Port_PropModelCorners(const struct Geometry *g, u32 *size) {
    const Geometry *lod = (const Geometry *)GETP(g->groups);

    *size = *(const u32 *)&lod->skipDraw * 16;
    return PTR(((const u32 *)GETP(lod->lodDistances))[0]);
}

int Port_CarWheels(const CarAInfo *ci, PortCarWheel *out, int max) {
    static f32 bones[MAX_BONES * 16] __attribute__((aligned(16)));
    static AnimNode pose[MAX_BONES] __attribute__((aligned(16)));
    const MotionAnim *model = ci != NULL && GETP(ci->modelRef) != NULL ? GETP(GETP(ci->modelRef)->data) : NULL;
    const CreatureSkeleton *skel = model != NULL ? GETP(model->skeleton) : NULL;
    int n = 0, w;

    if (skel == NULL || skel->numBones == 0 || skel->numBones > MAX_BONES) {
        return 0;
    }
    SDL_memcpy(pose, GETP(skel->nodes), skel->numBones * sizeof(AnimNode));
    if (GETP(model->keys) != NULL) {
        Gfx_AnimExtractKeyFrame(GETP(model->keys), 0.0f, pose, (s32)skel->numBones);
    }
    Gfx_AnimTraverseHeirarchyToMatrices(pose, skel->numBones, bones);
    for (w = 0; w < (int)ci->numWheels && n < max; w++) {
        u32 bone = GETP(ci->wheels)[w].bone;
        PortCarWheel *o = &out[n];

        if (bone >= skel->numBones) {
            continue;
        }
        o->left = bones[bone * 16 + 12] >= 0.0f;
        MeasureWheel(model, bone, o);
        if (o->first >= 0 && o->radius > 0.05f && o->x[1] - o->x[0] > 0.05f) {
            n++;
        }
    }
    return n;
}

/* ---- where a topper goes */

typedef struct Roof {               /* triangles of what is on the body, in its bone's space */
    f32 (*p)[3];
    int num, cap;
    f32 lo[3], hi[3];
} Roof;

static void OnRoof(Roof *r, const Geometry *g, const f32 *off) {
    const Geometry *lod = g != NULL && g->numGroups != 0 ? (const Geometry *)GETP(g->groups) : NULL;
    const u32 *arrays = lod != NULL ? (const u32 *)GETP(lod->lodDistances) : NULL;
    u32 k, v;
    int c;

    if (arrays == NULL || arrays[0] == 0 || (lod->portLayout != PORT_LAYOUT_INDEXED && lod->portLayout != PORT_LAYOUT_INDEXED_NOCULL)) {
        return;
    }
    for (k = 0; k < lod->numGroups; k++) {
        const GeometryGroup *grp = &GETP(lod->groups)[k];
        const u16 *list = GETP(grp->displayList);
        const f32 (*pos)[4] = PTR(arrays[0]);

        if (list == NULL || (grp->flags & 0x4000) || grp->dlSize > 0x20000 || (list[0] & 0x8000)) {
            continue;
        }
        for (v = 0; v < grp->dlSize * 3; v++) {
            if (r->num == r->cap) {
                f32 (*more)[3] = SDL_realloc(r->p, (size_t)(r->cap + 3072) * sizeof(*more));

                if (more == NULL) {
                    return;
                }
                r->p = more;
                r->cap += 3072;
            }
            for (c = 0; c < 3; c++) {
                r->p[r->num][c] = pos[list[v]][c] + (off != NULL ? off[c] : 0.0f);
            }
            Grow(r->lo, r->hi, r->p[r->num]);
            r->num++;
        }
    }
}

static f32 RoofAt(const Roof *r, f32 x, f32 z) {
    f32 top = -1e9f;
    int i;

    for (i = 0; i + 2 < r->num; i += 3) {
        const f32 *a = r->p[i], *b = r->p[i + 1], *c = r->p[i + 2];
        f32 d = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]), u, v;

        if (SDL_fabsf(d) < 1e-7f) {
            continue;
        }
        u = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / d;
        v = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / d;
        if (u >= -1e-4f && v >= -1e-4f && u + v <= 1.0002f) {
            top = SDL_max(top, u * a[1] + v * b[1] + (1.0f - u - v) * c[1]);
        }
    }
    return top;
}

int Port_PropModelTriangles(const struct Geometry *g, f32 (*out)[3], int max) {
    Roof r;
    int n;

    if (out == NULL) {
        const Geometry *lod = g != NULL && g->numGroups != 0 ? (const Geometry *)GETP(g->groups) : NULL;
        u32 k;

        for (n = 0, k = 0; lod != NULL && k < lod->numGroups; k++) {
            n += (int)GETP(lod->groups)[k].dlSize;
        }
        return n;
    }
    SDL_zero(r);
    Empty(r.lo, r.hi);
    OnRoof(&r, g, NULL);
    n = SDL_min(r.num / 3, max);
    if (n > 0) {
        SDL_memcpy(out, r.p, (size_t)n * 3 * sizeof(*out));
    }
    SDL_free(r.p);
    return n;
}

/* How it leans at z, forward: over about a topper's length. */
static f32 LeanAt(const Roof *r, f32 z, f32 wide) {
    f32 a = RoofAt(r, 0.0f, z - wide * 0.08f), b = RoofAt(r, 0.0f, z + wide * 0.08f), lean = a > -1e8f && b > -1e8f ? SDL_atan2f(a - b, wide * 0.16f) : 0.0f;

    return SDL_fabsf(lean) < 0.6f ? lean : 0.0f;
}

int Port_CarRoof(const CarAInfo *ci, const f32 *gadget, const f32 *where, PortCarRoof *out) {
    enum { STEPS = 60 };
    const MotionAnim *model = ci != NULL && GETP(ci->modelRef) != NULL ? GETP(GETP(ci->modelRef)->data) : NULL;
    const CarPartList *parts = model != NULL ? GETP(GETP(GETP(ci->modelRef)->data)->parts) : NULL;
    const CarModel *own = Of(ci);
    f32 best = -1.0f, h[STEPS], wide, len, top = -1e9f;
    int wheel[MAX_WHEELS], flat[STEPS], i, k, bone = -1, from = 0, to = -1;
    Roof r;

    if (model == NULL) {
        return 0;
    }
    for (k = 0; k < MAX_WHEELS; k++) {
        wheel[k] = k < (int)ci->numWheels ? (int)GETP(ci->wheels)[k].bone : -1;
    }
    /* the body's bone: the one with the largest part that is no wheel */
    for (i = 0; i < (int)model->numRigid; i++) {
        const MotionPart *p = &GETP(model->rigid)[i];
        f32 size;

        for (k = 0; k < MAX_WHEELS && wheel[k] != (int)p->mtxIndex; k++) {
        }
        SDL_zero(r);
        Empty(r.lo, r.hi);
        if (k == MAX_WHEELS) {
            OnRoof(&r, GETP(p->geom), NULL);
        }
        size = r.num > 0 ? (r.hi[0] - r.lo[0]) * (r.hi[2] - r.lo[2]) : -1.0f;
        SDL_free(r.p);
        if (size > best) {
            best = size;
            bone = (int)p->mtxIndex;
        }
    }
    if (bone < 0) {
        return 0;
    }
    SDL_zero(r);
    Empty(r.lo, r.hi);
    for (i = 0; i < (int)model->numRigid; i++) {
        const MotionPart *p = &GETP(model->rigid)[i];

        if ((int)p->mtxIndex == bone) {
            OnRoof(&r, GETP(p->geom), NULL);
        }
    }
    for (i = 0; parts != NULL && i < (int)parts->count; i++) {
        const CarPart *p = &GETP(parts->parts)[i];

        if (p->mtxIndex == bone && !(p->flags & 1)) {       /* (what comes off, while it is on) */
            OnRoof(&r, GETP(p->geom), p->xform && GETP(p->offset) != NULL ? &GETP(p->offset)->x : NULL);
        }
    }
    if (r.num == 0) {
        SDL_free(r.p);
        return 0;
    }
    SDL_zerop(out);
    out->bone = bone;
    out->wide = wide = r.hi[0] - r.lo[0];
    len = r.hi[2] - r.lo[2];
    /* the car from above, along its middle: where it is level to both sides, and how high */
    for (i = 0; i < STEPS; i++) {
        f32 z = r.lo[2] + ((f32)i + 0.5f) * len / STEPS, side[2];

        h[i] = RoofAt(&r, 0.0f, z);
        side[0] = RoofAt(&r, wide * 0.10f, z);
        side[1] = RoofAt(&r, wide * -0.10f, z);
        flat[i] = h[i] > -1e8f && SDL_fabsf(side[0] - h[i]) < wide * 0.05f && SDL_fabsf(side[1] - h[i]) < wide * 0.05f;
    }
    for (i = 2; i < STEPS - 2; i++) {       /* the highest place that isn't an edge (a wing, a scoop) */
        f32 low = 1e9f;

        for (k = i - 2; k <= i + 2; k++) {
            low = flat[k] ? SDL_min(low, h[k]) : -1e9f;
            if (low < -1e8f) {
                break;
            }
        }
        top = SDL_max(top, low);
    }
    for (i = 0; i < STEPS && top > -1e8f; i++) {        /* the longest level run about that high */
        for (k = i; k < STEPS && flat[k] && h[k] > top - wide * 0.05f; k++) {
        }
        if (k - i > to - from + 1) {
            from = i;
            to = k - 1;
        }
        i = SDL_max(i, k - 1);
    }
    if (to < from) {
        from = to = STEPS / 2;
    }
    out->front = r.lo[2] + ((f32)to + 1.0f) * len / STEPS;
    out->back = r.lo[2] + (f32)from * len / STEPS;
    out->at[2] = where != NULL ? *where : (out->front + out->back) * 0.5f;
    if (own != NULL && own->hasTopper) {
        SDL_memcpy(out->at, own->topper, sizeof(out->at));
    } else {
        out->at[1] = RoofAt(&r, 0.0f, out->at[2]);
        out->at[1] = out->at[1] < -1e8f ? r.hi[1] : out->at[1];
        out->tilt = LeanAt(&r, out->at[2], wide);
    }
    /* beside a gadget: behind it, where the camera sees it, else before it */
    SDL_memcpy(out->aside, out->at, sizeof(out->at));
    out->asideTilt = out->tilt;
    if (gadget != NULL) {
        f32 z = gadget[2] - wide * 0.31f, ahead = gadget[2] + wide * 0.31f;

        if (z < out->back - wide * 0.06f) {
            z = ahead < out->front ? ahead : SDL_max(z, out->back - wide * 0.12f);
        }
        z = SDL_clamp(z, r.lo[2] + wide * 0.12f, r.hi[2] - wide * 0.12f);
        if (RoofAt(&r, 0.0f, z) > -1e8f) {
            out->aside[0] = 0.0f;
            out->aside[1] = RoofAt(&r, 0.0f, z);
            out->aside[2] = z;
            out->asideTilt = LeanAt(&r, z, wide);
        }
    }
    SDL_free(r.p);
    return 1;
}
