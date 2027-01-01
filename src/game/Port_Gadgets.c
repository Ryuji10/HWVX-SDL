/* Gadgets of the port's own (Port_Gadgets.h). Port-only file.
 *
 * A gadget is <name>.jsonc, which says what it does, and the files it names beside it, in gadgets/ of the save
 * folder, extras/gadgets/ where the program is, or in the program (assets/gadgets):
 *
 *   {
 *     "format_version": 1,
 *     "name": "Scattergun",
 *     "model": "scattergun.glb",              see below
 *     "scale": 1, "turn": 0, "place": [0, 0, 0],      its size, degrees about, and where on the roof; the game's units
 *     "icon": "scattergun-icon.png",          for the HUD: a flat shape, the rest clear
 *     "picture": "scattergun-select.png",     for the gadget select; without it, the icon
 *     "shots": 8, "max_shots": 16,
 *     "reload": 1.2, "kick": 1,               without a clip "fire": seconds from shot to shot, how hard it kicks
 *     "aim": {"part": "gun", "up_down": 10},  the part that tips towards a target, and how far (degrees)
 *     "fire": {
 *       "at": 0.03,                           seconds into the clip "fire"
 *       "from": "muzzle",                     a bone or object of the model; without one, the middle of its front
 *       "back": true,                         out of the back instead
 *       "count": 10, "spread": [5, 8],        how many at once; degrees up and down, left and right
 *       "burst": [3, 0.1],                    so many times, seconds apart
 *       "speed": 1300, "range": 170,          units a second, units (a car is about 18 long)
 *       "life": 20,                           seconds, instead of a range
 *       "drop": 200, "bounce": true,          how fast it falls; it jumps off what it meets, and goes off at the end
 *       "near": 14,                           it goes off this near to a car
 *       "homing": 1,                          it turns towards a target ahead, so sharply
 *       "damage": 45, "weight": 0.1,          of each; how hard it pushes what it hits
 *       "blast": {"size": 60, "damage": 50, "push": 500},      it goes off where it hits
 *       "model": "pellet",                    a mesh of the model that stands alone, or one of fx/shots.glb
 *       "size": 1, "stretch": 2,              drawn this much larger, longer
 *       "glow": [255, 150, 40],               the colour of the flash and the sparks
 *       "flash": 1, "smoke": 1, "trail": 1    sizes, 0: none
 *     },
 *     "shell": {"at": 0.4, "from": "eject", "model": "shell", "way": [-1, 0.6, -0.2], "speed": 16},
 *     "sounds": [{"clip": "fire", "at": 0, "file": "scattergun-fire.wav", "volume": 0.9, "far": 700}],
 *     "hit_sound": {"file": "fx/pellet-hit.wav", "volume": 0.2},      (of the game's own samples: Port_GadgetSounds.c)
 *     "rivals": {"near": 0, "far": 140, "angle": 25}      when a rival thinks of using it
 *   }
 *
 * The model is a .glb as Blender exports it: +Z forward, +Y up, a car's length about 18 units, the roof at 0.
 * Each mesh is a stiff part that moves with the bone (or object) it is parented to; nothing bends. Its picture
 * is the material's base colour, or its colour alone; a material that gives off light (or whose name begins with
 * "Glow") is drawn at full brightness, "Chrome" without a picture is a mirror in its colour, "Metal" one in its picture's. The clips (actions) "equip", "fire" and "stow" are played as the gadget
 * comes out, is used and is put away; between them it stands as at the start of "fire". A clip that isn't there:
 * it grows out of the roof, kicks back with each shot, and shrinks away; objects named "Spin..." turn about the way it
 * points while it fires, those named "Slide..." jump back.
 *
 * How it gets into the game. Each is an item of the content registry (Port_Content.h) made from one of the game's
 * own (BASE), whose pack loads under a number of its own. As it does, the pack's item record is pointed at a
 * weapon made here: the same records the game's gadgets have (WeaponInfo, MotionAnim, Geometry, ProjectileInfo,
 * EventSeqScript), so the rack on the car, the HUD, the shots and the damage are the game's. Two things are
 * done here instead: the pose, from the file's own keys, and the coming out and putting away. */
#include <SDL3/SDL.h>

#include "common.h"
#include "AttachThing.h"
#include "CarA.h"
#include "EventSequence.h"
#include "Gfx.h"
#include "ItemThing.h"
#include "Motion.h"
#include "Particle.h"
#include "Projectile.h"
#include "ThingManager.h"
#include "Voice.h"
#include "WildCard.h"
#include "Port_Collect.h"
#include "Port_Content.h"
#include "Port_Gadgets.h"
#include "Port_Stage.h"
#include "Port_GadgetSounds.h"
#include "jsonc.h"
#include "versions.h"
#include "gadget_data.h"            /* generated: s_gadgetFiles (CMakeLists.txt) */

enum { BASE = 5 };                  /* the item each is made from: the Atom Blaster */
enum { MAX_NODES = 200, MAX_OUT = 14, MAX_PARTS = 40, MAX_EVENTS = 24, MAX_SOUNDS = 12, MAX_IMAGES = 14, MAX_USES = 256, SHOT = 200, FPS = 30, STILL = 1000 };
#define POP 0.18f                       /* seconds one without clips takes to come out, and to go */
enum { EQUIP, FIRE, STOW, CLIPS, IDLE = CLIPS };
static const char *const s_clips[CLIPS] = { "equip", "fire", "stow" };

typedef f32 Frame[16];                /* rows as the game has them: three axes, then the place */

typedef struct Node {
    char name[40];
    int parent, mesh;
    int does;                         /* SPINS, SLIDES */
    int apart;                        /* not of the model: its place is the gadget's already */
    f32 t[3], r[4], s[3];
    Frame rest, back;                 /* its place in the model as it stands, and the way back from it */
} Node;

enum { SPINS = 1, SLIDES = 2 };
enum { MIRROR = 1, METAL = 2 };

typedef struct Track {
    int node, path;                 /* 0 place, 1 turn, 2 size */
    int n, step;
    f32 *time, *value;
} Track;

typedef struct Clip {
    f32 length;
    int numTracks;
    Track *track;
} Clip;

typedef struct Picture {            /* as a pack has it (LoadBTF_RAM): the header, then the pixels it points at */
    u16 head[4];
    u32 data, unused;
    s32 id;                         /* its texture while the pack is loaded, else -1 */
} Picture;

typedef struct Event {
    int clip;
    f32 at;
    SlaveTrigger trigger;
} Event;

/* The records of one effect made of the soft pictures (fx/). */
typedef struct Puff {
    ParticleInfo info;
    ParticleSpriteAnim anim;
    u32 frame;
    int picture;
    struct { u8 c[4]; u8 active, interp, pad[2]; f32 ms; } colour[3];
    struct { f32 v; u8 active, interp, pad[2]; f32 ms; } size[3];
    EventSeqEmit emit;
    f32 cone[6], box[6];
} Puff;

typedef struct Noise {
    char file[64];
    EventSeqSound sound;
    EventSeqEmit emit;
    f32 range[2];
    SFX sfx;                        /* host samples; made one of the game's while the pack is loaded */
    PortSoundMix mix;               /* or these of the game's own, together (Port_GadgetSounds.c) */
    int mixed;
    u32 made;
} Noise;

typedef struct Gadget {
    char key[40], name[40], picture[96];
    PTR32(char) names[8];           /* its name, whatever the language */
    const char *dir;                /* NULL: in the program */
    s32 item;                       /* among the registry's */
    int ok;

    Node node[MAX_NODES];
    int numNodes, aimNode;
    Frame put;                      /* the model's size, turn and place */
    f32 lo[3], hi[3];               /* its box, as it is put */
    f32 kick, burst[2];             /* without a clip "fire"; how many shots, seconds apart */
    Clip clip[CLIPS];
    int out[MAX_OUT], numOut;       /* the nodes a part or an effect hangs on: the rack's matrices, and after them
                                     * where the part that aims turns, and `steady` as it is before the clip "fire" */
    int back;                       /* it fires out of its back */
    int steady;                     /* the node shots leave from: their way isn't the kick's */

    Picture image[MAX_IMAGES];      /* the model's, then the icon, then fx/ */
    int numImages, icon, fx;
    struct { GeometryGroup *group; int image; } use[MAX_USES];
    int numUses;

    WeaponInfo weapon;
    MotionAnim anim;
    MotionRange phase[3];
    CreatureSkeleton skeleton;
    MotionPart part[MAX_PARTS];

    ProjectileInfo shot;
    struct { Vector4 v; u8 active, interp, pad[2]; f32 ms; u8 pad2[8]; } shotSize;
    struct { u8 c[4]; u8 active, interp, pad[2]; f32 ms; } shotColour;
    EventSeqEmit shotEmit;
    f32 shotCone[6], shotBox[6];
    Puff flash, halo, sparks, smoke, hit, hitGlow, boom, boomGlow, boomSparks, boomSmoke, trail;
    BlastInfo blast;
    BlastDamage blastDamage;
    f32 blastSize[2];
    EventSeqEmit blastEmit;
    SmartProjParams smart;
    u32 trailEvery[2];
    DebrisPartList pieces;
    DebrisPartDesc piece;
    EventSeqEmit pieceEmit;
    Noise noise[MAX_SOUNDS];
    int numNoises, hitNoise;

    EventSeqScript script[MAX_EVENTS + 2];
    EventSeqEntry entry[MAX_EVENTS + 2][8];
    int numScripts;
    Event event[MAX_EVENTS];
    int numEvents;

    DataPack *pack;                 /* the item pack it is in now */
} Gadget;

static Gadget *s_gadget[32];
static int s_num;

/* ---- files -------------------------------------------------------------------------------------- */

/* A file of the gadget's: beside its .jsonc, else one of the program's. *mine: to be freed. */
static const void *File(const Gadget *g, const char *name, size_t *size, void **mine) {
    char *path = NULL;
    int i;

    *mine = NULL;
    if (name == NULL || name[0] == 0 || SDL_strstr(name, "..") != NULL || name[0] == '/' || SDL_strchr(name, ':') != NULL) {
        return NULL;
    }
    if (g->dir != NULL && SDL_asprintf(&path, "%s%s", g->dir, name) >= 0) {
        *mine = SDL_LoadFile(path, size);
        SDL_free(path);
        if (*mine != NULL) {
            return *mine;
        }
    }
    for (i = 0; s_gadgetFiles[i].name[0]; i++) {
        if (SDL_strcasecmp(s_gadgetFiles[i].name, name) == 0) {
            *size = (size_t)(s_gadgetFiles[i].end - s_gadgetFiles[i].data);
            return s_gadgetFiles[i].data;
        }
    }
    Port_Log("gadgets: %s: no file %s", g->key, name);
    return NULL;
}

static void Fail(Gadget *g, const char *why) {
    if (g->ok) {
        Port_Log("gadgets: %s: %s", g->key, why);
    }
    g->ok = 0;
}

/* RGBA8, top row first, as a texture of the game's, bottom row first as the game's pictures are; its number, or -1. */
static int AddPixels(Gadget *g, const u8 *px, int w, int h) {
    Picture *p = &g->image[g->numImages];
    int W = SDL_clamp((w + 3) & ~3, 4, 512), H = SDL_clamp((h + 3) & ~3, 4, 512), x, y;
    u8 *up, *gx = NULL;

    if (g->numImages == MAX_IMAGES || px == NULL || w < 1 || h < 1) {
        return -1;
    }
    if ((up = SDL_malloc((size_t)W * H * 4)) != NULL) {        /* (sides in fours: another size is drawn at the nearest) */
        for (y = 0; y < H; y++) {
            for (x = 0; x < W; x++) {
                SDL_memcpy(up + ((size_t)(H - 1 - y) * W + x) * 4, px + ((size_t)(y * h / H) * w + (size_t)(x * w / W)) * 4, 4);
            }
        }
        gx = Port_PictureToGX(up, W, H);
        SDL_free(up);
    }
    if (gx == NULL) {
        return -1;
    }
    p->head[0] = SDL_Swap16(1);         /* RGBA8 */
    p->head[1] = SDL_Swap16((u16)W);
    p->head[2] = SDL_Swap16((u16)H);
    p->head[3] = 0;                     /* no smaller copies */
    p->data = HND(gx);
    p->id = -1;
    return g->numImages++;
}

/* A picture file's bytes. light: what is clear is black as well, for what the game adds to the screen (an icon). */
static int AddPicture(Gadget *g, const void *png, size_t size, int light) {
    int w = 0, h = 0, i;
    u8 *px = png != NULL ? Port_PictureDecode(NULL, png, size, &w, &h) : NULL;

    for (i = 0; px != NULL && light && i < w * h * 4; i++) {
        px[i] = i % 4 != 3 ? (u8)(px[i] * px[i | 3] / 255) : px[i];
    }
    i = AddPixels(g, px, w, h);
    SDL_free(px);
    return i;
}

static int AddPictureFile(Gadget *g, const char *name, int light) {
    void *mine;
    size_t size = 0;
    const void *png = File(g, name, &size, &mine);
    int i = AddPicture(g, png, size, light);

    SDL_free(mine);
    return i;
}

/* ---- the model (.glb) ----------------------------------------------------------------------------- */

typedef struct Glb {
    JsonNode *doc;
    const u8 *bin;
    size_t binSize;
    int glow[64], image[64], numMaterials;      /* image: of the gadget's, white: none */
    u8 colour[64][4], shine[64][4];             /* shine: the reflection's colour, then how much */
    u8 mirror[64];                              /* all reflection, in its colour (MIRROR), or in its picture's (METAL) */
    int plain;                                  /* the picture of those without one: a square of its colour for each */
} Glb;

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

/* The way back through a placement (turned, sized, moved). */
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

/* An accessor's numbers, `wide` of them an element, or NULL. SDL_free it. */
static f32 *Numbers(const Glb *b, long long index, int wide, int *count) {
    static const struct { const char *name; int n; } types[] = { { "SCALAR", 1 }, { "VEC2", 2 }, { "VEC3", 3 }, { "VEC4", 4 } };
    const JsonNode *a = index >= 0 ? Json_At(Json_Get(b->doc, "accessors"), (int)index) : NULL;
    const JsonNode *view = a != NULL ? Json_At(Json_Get(b->doc, "bufferViews"), (int)Json_GetInt(a, "bufferView", -1)) : NULL;
    long long n = Json_GetInt(a, "count", 0), type = Json_GetInt(a, "componentType", 0), at, stride, size;
    const char *shape = Json_GetString(a, "type", "");
    f32 *out;
    int i, k, have = 0;

    for (i = 0; i < (int)SDL_arraysize(types); i++) {
        have = SDL_strcmp(shape, types[i].name) == 0 ? types[i].n : have;
    }
    size = type == 5126 || type == 5125 ? 4 : type == 5123 || type == 5122 ? 2 : type == 5121 || type == 5120 ? 1 : 0;
    if (view == NULL || have != wide || size == 0 || n < 1 || n > 1000000) {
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
            } else {
                v = type == 5121 ? (f32)p[0] : (f32)(s8)p[0];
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

static int FindNode(const Gadget *g, const char *name) {
    int i, found = -1;

    for (i = 0; name != NULL && i < g->numNodes; i++) {         /* (a bone before the mesh of its name) */
        if (SDL_strcasecmp(g->node[i].name, name) == 0 && (found < 0 || g->node[found].mesh >= 0)) {
            found = i;
        }
    }
    return found;
}

/* The place among the rack's matrices of the one that carries node i, or -1. */
static int OutOf(Gadget *g, int i) {
    int k;

    for (k = 0; k < g->numOut; k++) {
        if (g->out[k] == i) {
            return k;
        }
    }
    if (i < 0 || g->numOut == MAX_OUT) {
        return -1;
    }
    g->out[g->numOut] = i;
    return g->numOut++;
}

static void ReadNodes(Gadget *g, const Glb *b) {
    const JsonNode *list = Json_Get(b->doc, "nodes"), *x;
    int i, k, round;

    if (list == NULL || list->count >= MAX_NODES) {
        Fail(g, "a model needs 1 to 199 objects and bones");
        return;
    }
    for (x = list->child, i = 0; x != NULL; x = x->next, i++) {
        Node *n = &g->node[i];

        SDL_strlcpy(n->name, Json_GetString(x, "name", ""), sizeof(n->name));
        n->parent = -1;
        n->mesh = (int)Json_GetInt(x, "mesh", -1);
        n->does = SDL_strncasecmp(n->name, "spin", 4) == 0 ? SPINS : SDL_strncasecmp(n->name, "slide", 5) == 0 ? SLIDES : 0;
        n->r[3] = n->s[0] = n->s[1] = n->s[2] = 1.0f;
        Floats(Json_Get(x, "translation"), n->t, 3);
        Floats(Json_Get(x, "rotation"), n->r, 4);
        Floats(Json_Get(x, "scale"), n->s, 3);
    }
    g->numNodes = list->count;
    for (x = list->child, i = 0; x != NULL; x = x->next, i++) {
        const JsonNode *kids = Json_Get(x, "children");

        for (k = 0; kids != NULL && k < kids->count; k++) {
            long long c = Json_At(kids, k)->integer;

            if (c >= 0 && c < g->numNodes && c != i) {
                g->node[c].parent = i;
            }
        }
    }
    for (i = 0; i < g->numNodes; i++) {         /* where each stands, down from the top */
        int up = i;

        Identity(g->node[i].rest);
        for (round = 0; up >= 0 && round < MAX_NODES; round++, up = g->node[up].parent) {
            Frame m;

            Place(g->node[up].t, g->node[up].r, g->node[up].s, m);
            Times(g->node[i].rest, m, g->node[i].rest);
        }
        Times(g->node[i].rest, g->put, g->node[i].rest);
        if (up >= 0 || !Back(g->node[i].rest, g->node[i].back)) {
            Fail(g, "an object of the model has no size");
            return;
        }
    }
}

static void ReadClips(Gadget *g, const Glb *b) {
    const JsonNode *list = Json_Get(b->doc, "animations"), *x, *c;
    int k;

    for (x = list != NULL ? list->child : NULL; x != NULL; x = x->next) {
        const JsonNode *channels = Json_Get(x, "channels");
        Clip *clip = NULL;

        for (k = 0; k < CLIPS; k++) {
            clip = SDL_strcasecmp(Json_GetString(x, "name", ""), s_clips[k]) == 0 ? &g->clip[k] : clip;
        }
        if (clip == NULL || clip->track != NULL || channels == NULL ||
            (clip->track = SDL_calloc((size_t)channels->count, sizeof(Track))) == NULL) {
            continue;
        }
        for (c = channels->child; c != NULL; c = c->next) {
            const JsonNode *sampler = Json_At(Json_Get(x, "samplers"), (int)Json_GetInt(c, "sampler", -1)), *target = Json_Get(c, "target");
            const char *path = Json_GetString(target, "path", ""), *how = Json_GetString(sampler, "interpolation", "LINEAR");
            Track *t = &clip->track[clip->numTracks];
            int n = 0, m = 0;

            t->node = (int)Json_GetInt(target, "node", -1);
            t->path = SDL_strcmp(path, "translation") == 0 ? 0 : SDL_strcmp(path, "rotation") == 0 ? 1 : SDL_strcmp(path, "scale") == 0 ? 2 : -1;
            t->step = SDL_strcmp(how, "STEP") == 0;
            if (t->node < 0 || t->node >= g->numNodes || t->path < 0 || SDL_strcmp(how, "CUBICSPLINE") == 0) {
                continue;
            }
            t->time = Numbers(b, Json_GetInt(sampler, "input", -1), 1, &n);
            t->value = Numbers(b, Json_GetInt(sampler, "output", -1), t->path == 1 ? 4 : 3, &m);
            if (t->time == NULL || t->value == NULL || n != m) {
                SDL_free(t->time);
                SDL_free(t->value);
                SDL_zerop(t);
                continue;
            }
            t->n = n;
            clip->length = SDL_min(SDL_max(clip->length, t->time[n - 1]), 20.0f);
            clip->numTracks++;
        }
    }
}

static f32 s_always[1] = { 0.0f };

/* The corners of a primitive, in order: how many; at: NULL, or where each goes (its place in the mesh's list). */
static int Corners(const Glb *b, const JsonNode *x, int first, u16 *at) {
    int n = (int)Json_GetInt(Json_At(Json_Get(b->doc, "accessors"), (int)Json_GetInt(Json_Get(x, "attributes"), "POSITION", -1)), "count", 0), ni = 0, i, c;
    f32 *ix = Numbers(b, Json_GetInt(x, "indices", -1), 1, &ni);

    c = (ix != NULL ? ni : n) / 3 * 3;
    for (i = 0; at != NULL && i < c; i++) {
        at[i] = (u16)(first + SDL_clamp(ix != NULL ? (int)ix[i] : i, 0, n - 1));
    }
    SDL_free(ix);
    return Json_GetInt(x, "mode", 4) == 4 && n > 0 ? c : 0;
}

/* The meshes of some nodes as the game draws one (PORT_LAYOUT_INDEXED), each put through its m: a group for every material. */
static Geometry *Shape(Gadget *g, const Glb *b, const int *nodes, Frame *ms, int num, int measure) {
    enum { HEAD = 0x50 };
    f32 *pos, *nrm, *uv, lo[3] = { 1e9f, 1e9f, 1e9f }, hi[3] = { -1e9f, -1e9f, -1e9f }, away = 0.0f;
    u8 *clr;
    int verts = 0, groups = 0, k, i, c, mat;
    int have[65] = { 0 };                   /* corners of each material; the last: none */
    u16 *tris[65] = { NULL };
    Geometry *top, *lod;
    GeometryGroup *grp;
    PTR32(void) *vb;
    const JsonNode *x;

#define EACH for (k = 0; k < num; k++) for (x = Json_Get(Json_At(Json_Get(b->doc, "meshes"), g->node[nodes[k]].mesh), "primitives"), x = x != NULL ? x->child : NULL; x != NULL; x = x->next)
#define MATERIAL ((mat = (int)Json_GetInt(x, "material", -1)) < 0 || mat >= b->numMaterials ? 64 : mat)
    EACH {
        verts += (int)Json_GetInt(Json_At(Json_Get(b->doc, "accessors"), (int)Json_GetInt(Json_Get(x, "attributes"), "POSITION", -1)), "count", 0);
        have[MATERIAL] += Corners(b, x, 0, NULL);
    }
    for (i = 0; i < 65; i++) {
        groups += have[i] > 0;
    }
    if (groups < 1 || verts < 3 || verts > 0x7FFF || g->numUses + groups > MAX_USES) {
        return NULL;
    }
    top = SDL_aligned_alloc(16, HEAD);
    lod = SDL_aligned_alloc(16, HEAD);
    grp = SDL_aligned_alloc(16, (size_t)groups * sizeof(GeometryGroup));
    vb = SDL_aligned_alloc(16, 32);
    pos = SDL_aligned_alloc(16, (size_t)verts * 16);
    nrm = SDL_aligned_alloc(16, (size_t)verts * 16);
    uv = SDL_aligned_alloc(16, (size_t)verts * 8);
    clr = SDL_aligned_alloc(16, (size_t)verts * 4);
    if (top == NULL || lod == NULL || grp == NULL || vb == NULL || pos == NULL || nrm == NULL || uv == NULL || clr == NULL) {
        return NULL;
    }
    SDL_memset(top, 0, HEAD);
    SDL_memset(lod, 0, HEAD);
    SDL_memset(grp, 0, (size_t)groups * sizeof(GeometryGroup));
    SDL_memset(vb, 0, 32);
    SDL_memset(pos, 0, (size_t)verts * 16);
    SDL_memset(nrm, 0, (size_t)verts * 16);
    SDL_memset(uv, 0, (size_t)verts * 8);
    SDL_memset(clr, 0xFF, (size_t)verts * 4);
    for (i = groups = 0; i < 65; i++) {
        if (have[i] > 0) {
            int glow = i < 64 && b->glow[i];

            if ((tris[i] = SDL_aligned_alloc(16, ((size_t)have[i] + 1) * 2 + 16)) == NULL) {
                return NULL;
            }
            tris[i][have[i]] = 0;
            grp[groups].flags = glow ? 0x800 : i < 64 && b->shine[i][3] ? 0x814 : 0x804;     /* as it is; in the scene's light; and it shines */
            grp[groups].color.r = grp[groups].color.g = grp[groups].color.b = grp[groups].color.a = 0xFF;
            if (grp[groups].flags == 0x814) {
                grp[groups].color.r = b->shine[i][0];
                grp[groups].color.g = b->shine[i][1];
                grp[groups].color.b = b->shine[i][2];
                grp[groups].color.a = b->shine[i][3];
            }
            if (!glow && i < 64 && b->mirror[i] == MIRROR) {
                grp[groups].flags = 0x806;
                grp[groups].color.r = b->colour[i][0];
                grp[groups].color.g = b->colour[i][1];
                grp[groups].color.b = b->colour[i][2];
                grp[groups].color.a = 0xFF;
            } else if (!glow && i < 64 && b->mirror[i] == METAL) {
                grp[groups].flags = 0x804;
                SDL_memcpy(grp[groups].pad08, PORT_METAL, 4);
            }
            grp[groups].dlSize = (u32)have[i] / 3;
            SETP(grp[groups].displayList, (void *)tris[i]);
            g->use[g->numUses].group = &grp[groups++];
            g->use[g->numUses++].image = i < 64 ? b->image[i] : b->plain;
            have[i] = 0;
        }
    }
    verts = 0;
    EACH {
        const JsonNode *at = Json_Get(x, "attributes");
        const f32 *m = ms[k];
        int n = 0, nn = 0, nu = 0, w = MATERIAL;
        f32 *p = Numbers(b, Json_GetInt(at, "POSITION", -1), 3, &n), *q = Numbers(b, Json_GetInt(at, "NORMAL", -1), 3, &nn), *t = Numbers(b, Json_GetInt(at, "TEXCOORD_0", -1), 2, &nu);

        for (i = 0; p != NULL && i < n; i++) {
            f32 *o = &pos[(verts + i) * 4], *d = &nrm[(verts + i) * 4], len = 0.0f;

            Through(m, &p[i * 3], 1.0f, o);
            for (c = 0; c < 3; c++) {
                lo[c] = SDL_min(lo[c], o[c]);
                hi[c] = SDL_max(hi[c], o[c]);
                len += o[c] * o[c];
            }
            away = SDL_max(away, SDL_sqrtf(len));
            if (q != NULL && i < nn) {
                Through(m, &q[i * 3], 0.0f, d);
                len = SDL_sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
                for (c = 0; c < 3; c++) {
                    d[c] = len > 1e-6f ? d[c] / len : 0.0f;
                }
            }
            if (t != NULL && i < nu) {
                uv[(verts + i) * 2] = t[i * 2];
                uv[(verts + i) * 2 + 1] = 1.0f - t[i * 2 + 1];
            }
            if (w == 64 || b->image[w] == b->plain) {        /* the middle of its square */
                uv[(verts + i) * 2] = ((f32)(w % 8) + 0.5f) / 8.0f;
                uv[(verts + i) * 2 + 1] = 1.0f - ((f32)(w / 8) + 0.5f) / 9.0f;
            }
        }
        if (tris[w] != NULL) {
            have[w] += Corners(b, x, verts, &tris[w][have[w]]);
        }
        verts += p != NULL ? n : 0;
        SDL_free(p);
        SDL_free(q);
        SDL_free(t);
    }
#undef EACH
#undef MATERIAL
    SETP(vb[0], (void *)pos);
    SETP(vb[1], (void *)clr);
    SETP(vb[2], (void *)uv);
    SETP(vb[3], (void *)nrm);
    lod->portLayout = PORT_LAYOUT_INDEXED_NOCULL;
    lod->numGroups = (u16)groups;
    *(u32 *)&lod->skipDraw = (u32)verts;                /* (a level has its corners' count there) */
    SETP(lod->groups, grp);
    SETP(lod->lodDistances, (f32 *)vb);
    top->numGroups = 1;                                 /* one level, however far */
    SETP(top->groups, (GeometryGroup *)lod);
    SETP(top->lodDistances, (f32 *)s_always);
    for (c = 0; c < 3; c++) {
        top->bboxMin[c] = lo[c];
        top->bboxMax[c] = hi[c];
        top->center[c] = (lo[c] + hi[c]) * 0.5f;
        if (measure) {
            g->lo[c] = SDL_min(g->lo[c], lo[c]);
            g->hi[c] = SDL_max(g->hi[c], hi[c]);
        }
    }
    top->bboxMin[3] = away;
    top->bboxMax[3] = top->center[3] = 1.0f;
    return top;
}

static u8 Bright(f32 c) {                /* a material's colour, as a picture has it */
    c = SDL_clamp(c, 0.0f, 1.0f);
    return (u8)(255.0f * (c <= 0.0031308f ? c * 12.92f : 1.055f * SDL_powf(c, 1.0f / 2.4f) - 0.055f) + 0.5f);
}

/* How much of the sky a material throws back: told by its name or how it is made, as for cars (Port_CarModel.c). */
static void Shine(const char *name, const char *said, const JsonNode *pbr, Glb *b, int i) {
    static const u8 paint[4] = { 0x59, 0x59, 0x59, 0x28 }, chrome[4] = { 0x88, 0x90, 0x9C, 0x98 };
    u8 *o = b->shine[i];

    if (said != NULL && SDL_strlen(said) == 8) {
        u32 v = (u32)SDL_strtoul(said, NULL, 16);

        o[0] = (u8)(v >> 24);
        o[1] = (u8)(v >> 16);
        o[2] = (u8)(v >> 8);
        o[3] = (u8)v;
    } else if (SDL_strncasecmp(name, "paint", 5) == 0) {
        SDL_memcpy(o, paint, 4);
    } else if (SDL_strncasecmp(name, "chrome", 6) == 0 && Json_Get(pbr, "baseColorTexture") == NULL) {
        b->mirror[i] = MIRROR;
    } else if (SDL_strncasecmp(name, "metal", 5) == 0 && SDL_strncasecmp(name, "metallic", 8) != 0 && Json_Get(pbr, "baseColorTexture") != NULL) {
        static const u8 metal[4] = { 0xC4, 0xC4, 0xC8, 0x2E };

        b->mirror[i] = METAL;
        SDL_memcpy(o, metal, 4);
    } else if (SDL_strcasestr(name, "chrome") != NULL || (Json_GetNumber(pbr, "metallicFactor", 1.0) > 0.7 && Json_GetNumber(pbr, "roughnessFactor", 1.0) < 0.35)) {
        SDL_memcpy(o, chrome, 4);
    }
}

static int OpenGlb(Gadget *g, Glb *b, const u8 *data, size_t size) {
    u32 n = size >= 20 ? SDL_Swap32LE(*(const u32 *)(const void *)(data + 12)) : 0;
    const JsonNode *x;
    char err[160] = "";
    static u8 squares[36 * 32][4];
    int i, images[MAX_IMAGES];

    SDL_zerop(b);
    if (size < 20 || SDL_memcmp(data, "glTF", 4) != 0 || SDL_memcmp(data + 16, "JSON", 4) != 0 || n > size - 20) {
        return 0;
    }
    if (20 + (size_t)n + 8 <= size) {
        b->bin = data + 20 + n + 8;
        b->binSize = SDL_min((size_t)SDL_Swap32LE(*(const u32 *)(const void *)(data + 20 + n)), size - 28 - n);
    }
    if ((b->doc = Json_Parse((const char *)data + 20, n, err, sizeof(err))) == NULL) {
        return 0;
    }
    /* the pictures in it, then what each material draws with */
    x = Json_Get(b->doc, "images");
    for (i = 0; i < MAX_IMAGES; i++) {
        images[i] = -1;
    }
    for (i = 0; x != NULL && i < x->count && g->numImages < MAX_IMAGES - 5; i++) {
        const JsonNode *view = Json_At(Json_Get(b->doc, "bufferViews"), (int)Json_GetInt(Json_At(x, i), "bufferView", -1));
        long long at = Json_GetInt(view, "byteOffset", 0), len = Json_GetInt(view, "byteLength", 0);

        if (view == NULL || at < 0 || len < 8 || at + len > (long long)b->binSize || (images[i] = AddPicture(g, b->bin + at, (size_t)len, 0)) < 0) {
            Port_Log("gadgets: %s: a picture in the model isn't one the game can use", g->key);
        }
    }
    x = Json_Get(b->doc, "materials");
    for (x = x != NULL ? x->child : NULL; x != NULL && b->numMaterials < (int)SDL_arraysize(b->glow); x = x->next) {
        const JsonNode *pbr = Json_Get(x, "pbrMetallicRoughness"), *tex = Json_Get(pbr, "baseColorTexture"), *light = Json_Get(x, "emissiveFactor");
        f32 e[3] = { 0.0f, 0.0f, 0.0f }, base[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        int c;

        Floats(Json_Get(pbr, "baseColorFactor"), base, 4);
        for (c = 0; c < 4; c++) {
            b->colour[b->numMaterials][c] = c < 3 ? Bright(base[c]) : 0xFF;
        }
        Floats(light, e, 3);
        i = tex != NULL ? (int)Json_GetInt(Json_At(Json_Get(b->doc, "textures"), (int)Json_GetInt(tex, "index", -1)), "source", 0) : -1;
        b->image[b->numMaterials] = i >= 0 && i < MAX_IMAGES ? images[i] : -1;
        Shine(Json_GetString(x, "name", ""), Json_GetString(Json_Get(x, "extras"), "shine", NULL), pbr, b, b->numMaterials);
        b->glow[b->numMaterials++] = e[0] + e[1] + e[2] > 0.01f || SDL_strncasecmp(Json_GetString(x, "name", ""), "glow", 4) == 0;
    }
    SDL_memset(squares, 0xFF, sizeof(squares));
    for (i = 0; i < b->numMaterials * 16; i++) {
        SDL_memcpy(squares[(i / 16 / 8 * 4 + i % 16 / 4) * 32 + i / 16 % 8 * 4 + i % 4], b->colour[i / 16], 4);
    }
    b->plain = AddPixels(g, squares[0], 32, 36);
    for (i = 0; i < b->numMaterials; i++) {
        b->image[i] = b->image[i] < 0 ? b->plain : b->image[i];
    }
    return b->plain >= 0;
}

static Geometry *Ready(Gadget *g, const char *name);

/* The mesh of the model that stands alone under this name (what is fired, an empty shell), else one of fx/shots.glb, or NULL. */
static Geometry *Loose(Gadget *g, const Glb *b, const char *name) {
    Frame m[1];
    int i, k;

    for (i = 0; name[0] && i < g->numNodes; i++) {
        if (g->node[i].mesh >= 0 && SDL_strcasecmp(g->node[i].name, name) == 0) {
            SDL_memcpy(m[0], g->node[i].rest, sizeof(m[0]));
            for (k = 12; k < 15; k++) {
                m[0][k] = 0.0f;                    /* about its own middle, wherever it was put */
            }
            return Shape(g, b, &i, m, 1, 0);
        }
    }
    return name[0] ? Ready(g, name) : NULL;
}

/* One of the shots the program has (fx/shots.glb). */
static Geometry *Ready(Gadget *g, const char *name) {
    void *mine;
    size_t size = 0;
    const void *data = File(g, "fx/shots.glb", &size, &mine);
    const JsonNode *x;
    Geometry *out = NULL;
    int last = g->numNodes, i;
    Frame m[1];
    Glb b;

    if (data != NULL && last < MAX_NODES && OpenGlb(g, &b, data, size)) {
        x = Json_Get(b.doc, "nodes");
        for (x = x != NULL ? x->child : NULL, i = 0; x != NULL && out == NULL; x = x->next, i++) {
            if (SDL_strcasecmp(Json_GetString(x, "name", ""), name) == 0) {
                Identity(m[0]);
                g->node[last].mesh = (int)Json_GetInt(x, "mesh", -1);       /* (a node of the gadget's no longer than this) */
                out = Shape(g, &b, &last, m, 1, 0);
                SDL_zero(g->node[last]);
            }
        }
        Json_Free(b.doc);
    }
    SDL_free(mine);
    if (out == NULL) {
        Port_Log("gadgets: %s: no shot called %s", g->key, name);
    }
    return out;
}

/* ---- the effects ------------------------------------------------------------------------------------ */

enum { FX_FLASH, FX_SPARK, FX_SMOKE, FX_NUM };
static const char *const s_fx[FX_NUM] = { "fx/flash.png", "fx/spark.png", "fx/smoke.png" };

/* n + more soft pictures: born at ms life + lifeMore, each colour and size key reached after its ms. */
static void SetPuff(Puff *p, int picture, int n, int more, int life, int lifeMore, int blend) {
    p->picture = picture;
    p->info.type = PARTICLE_SPRITE;
    SETP(p->info.anim, (void *)&p->anim);
    p->info.lifeBase = life;
    p->info.lifeRange = lifeMore;
    p->info.colorKeys.count = p->anim.sizeKeys.count = 3;
    SETP(p->info.colorKeys.keys, (void *)p->colour);
    SETP(p->anim.sizeKeys.keys, (void *)p->size);
    p->anim.blend = (u8)blend;
    p->anim.rotRange = 180.0f;
    p->anim.sizeBase = 1.0f;
    p->anim.numFrames = 1;
    SETP(p->anim.frames, &p->frame);
    p->emit.countBase = n;
    p->emit.countRange = more;
    p->emit.inheritVel = 1;
    p->emit.inheritScale = 1.0f;
    p->emit.offsetType = 1;
    p->emit.dirType = 2;
    SETP(p->emit.offsetData, (void *)p->box);
    SETP(p->emit.dirData, (void *)p->cone);
}

static void PuffKey(Puff *p, int i, f32 ms, f32 size, const f32 *rgb, f32 bright, f32 alpha) {
    int c;

    for (c = 0; c < 3; c++) {
        p->colour[i].c[c] = (u8)SDL_clamp(rgb[c] * bright, 0.0f, 255.0f);
    }
    p->colour[i].c[3] = (u8)(alpha * 255.0f);
    p->colour[i].ms = p->size[i].ms = ms;
    p->size[i].v = size;
}

static void PuffWay(Puff *p, f32 speed, f32 more, f32 cone, f32 fall) {
    p->emit.speedBase = speed;
    p->emit.speedRange = more;
    p->emit.extraBase = fall;
    p->cone[1] = p->cone[3] = cone;
}

static void Add(Gadget *g, int script, int type, void *what, EventSeqEmit *how) {
    EventSeqScript *s = &g->script[script];
    EventSeqEntry *e = &g->entry[script][s->count];

    if (s->count < SDL_arraysize(g->entry[0])) {
        SETP(s->entries, g->entry[script]);
        e->type = (u32)type;
        SETP(e->a, what);
        SETP(e->b, how);
        s->count++;
    }
}

static void AddPuff(Gadget *g, int script, Puff *p) {
    Add(g, script, EVENTSEQ_PARTICLES, &p->info, &p->emit);
}

enum { STEADY = 0xFF };

/* A script set off `at` seconds into a clip, at a node (or where the steady one is). */
static void AddEvent(Gadget *g, int script, int clip, f32 at, int node) {
    Event *e = &g->event[g->numEvents];
    int out = node == STEADY ? STEADY : OutOf(g, node), k;

    node = node == STEADY ? g->steady : node;

    if (g->numEvents == MAX_EVENTS || out < 0) {
        Fail(g, "too many parts, or a bone it names isn't there");
        return;
    }
    e->clip = clip;
    e->at = at;
    for (k = 0; k < 3; k++) {
        (&e->trigger.pos.x)[k] = g->node[node].rest[12 + k];
    }
    e->trigger.pos.w = 1.0f;
    e->trigger.type = 1;
    e->trigger.id = (u16)out;
    SETP(e->trigger.data, (void *)&g->script[script]);
    g->numEvents++;
}

/* A sound file as the game plays one; its number, or -1. */
static int AddNoise(Gadget *g, const JsonNode *x) {
    Noise *n = &g->noise[g->numNoises];
    SDL_AudioSpec spec, to;
    void *mine;
    size_t size = 0;
    const void *data = File(g, Json_GetString(x, "file", ""), &size, &mine);
    u8 *wav = NULL, *pcm = NULL;
    u32 len = 0;
    int got = 0, own;
    const JsonNode *mix = Json_Get(x, "mix");
    JsonNode *mixes = NULL;
    char err[80];

    if (data == NULL || g->numNoises == MAX_SOUNDS || !SDL_LoadWAV_IO(SDL_IOFromConstMem(data, size), true, &spec, &wav, &len)) {
        SDL_free(mine);
        return -1;
    }
    own = mine != NULL;
    SDL_free(mine);
    to.format = SDL_AUDIO_S16;
    to.channels = 1;
    to.freq = SDL_clamp(spec.freq, 8000, 48000);
    if (!SDL_ConvertAudioSamples(&spec, wav, (int)len, &to, &pcm, &got) || got < 64 || got > 0x200000) {
        SDL_free(wav);
        SDL_free(pcm);
        return -1;
    }
    SDL_free(wav);
    n->sfx.data = HND(pcm);
    n->sfx.length = (u32)got;
    n->sfx.loop = 0xFFFFFFFF;
    n->sfx.rate = (u32)to.freq;
    n->sfx.bits = 16;
    n->sfx.vol = 0x7FFF;
    n->sound.volume = (f32)SDL_clamp(Json_GetNumber(x, "volume", 0.8), 0.0, 1.0);
    n->sound.pitchMin = (f32)SDL_clamp(Json_GetNumber(x, "pitch", 0.96), 0.1, 4.0);
    n->sound.pitchMax = (f32)SDL_clamp(Json_GetNumber(x, "pitch_more", 0.08), 0.0, 2.0);    /* (added at random: RandomAdd) */
    n->range[1] = (f32)SDL_clamp(Json_GetNumber(x, "far", 500.0), 10.0, 5000.0);
    n->range[0] = n->range[1] * 0.1f;
    SETP(n->sound.range, n->range);
    if (mix == NULL && !own && (data = File(g, "fx/mixes.jsonc", &size, &mine)) != NULL) {    /* one of the program's: of the game's own samples */
        mixes = Json_Parse(data, size, err, sizeof(err));
        mix = Json_Get(mixes, Json_GetString(x, "file", ""));
        SDL_free(mine);
    }
    n->mixed = Port_GadgetMixRead(mix, &n->mix) == 0;
    Json_Free(mixes);
    return g->numNoises++;
}

/* ---- the gadget's file ---------------------------------------------------------------------------------- */

static f32 Num(const JsonNode *x, const char *key, f32 otherwise, f32 lo, f32 hi) {
    return (f32)SDL_clamp(Json_GetNumber(x, key, otherwise), (double)lo, (double)hi);
}

static int NextScript(Gadget *g) {
    return g->numScripts < (int)SDL_arraysize(g->script) ? g->numScripts++ : g->numScripts - 1;
}

static void Fire(Gadget *g, const Glb *b, const JsonNode *x) {
    static const f32 grey[3] = { 120.0f, 116.0f, 112.0f }, white[3] = { 255.0f, 244.0f, 220.0f };
    const char *from = Json_GetString(x, "from", "");
    const JsonNode *spread = Json_Get(x, "spread");
    const JsonNode *burst = Json_Get(x, "burst"), *blast = Json_Get(x, "blast");
    f32 rgb[3] = { 255.0f, 190.0f, 90.0f }, cone[2] = { 0.0f, 0.0f }, speed = Num(x, "speed", 1200.0f, 0.0f, 5000.0f);
    f32 flash = Num(x, "flash", 1.0f, 0.0f, 10.0f), smoke = Num(x, "smoke", 1.0f, 0.0f, 10.0f), wide = Num(x, "wide", 0.0f, 0.0f, 10.0f);
    f32 drawn = Num(x, "size", 1.0f, 0.05f, 20.0f), life = Num(x, "life", 0.0f, 0.0f, 60.0f), homing = Num(x, "homing", 0.0f, 0.0f, 5.0f), trail = Num(x, "trail", 0.0f, 0.0f, 10.0f);
    f32 at = Num(x, "at", 0.0f, 0.0f, 20.0f);
    int back = Json_GetBool(x, "back", 0), bounce = Json_GetBool(x, "bounce", 0), k;
    const char *flies = Json_GetString(x, "model", "");
    Geometry *what = Loose(g, b, flies);
    int node = FindNode(g, from), s = NextScript(g), seen = NextScript(g), hit = NextScript(g), n;
    ProjectileInfo *p = &g->shot;

    if (node < 0) {                     /* the middle of its front, or of its back */
        Node *o = &g->node[node = g->numNodes++];

        o->parent = o->mesh = -1;
        o->apart = 1;
        o->t[0] = (g->lo[0] + g->hi[0]) * 0.5f;
        o->t[1] = g->lo[1] + (g->hi[1] - g->lo[1]) * (back ? 0.3f : 0.6f);
        o->t[2] = back ? g->lo[2] : g->hi[2];
        o->r[3] = o->s[0] = o->s[1] = o->s[2] = 1.0f;
        Place(o->t, o->r, o->s, o->rest);
        Back(o->rest, o->back);
    }
    g->back = back;
    g->burst[0] = 1.0f;
    Floats(burst, g->burst, 2);
    g->burst[0] = SDL_clamp(g->burst[0], 1.0f, 10.0f);
    g->burst[1] = SDL_clamp(g->burst[1], 0.03f, 2.0f);
    Floats(spread, cone, 2);
    Floats(Json_Get(x, "glow"), rgb, 3);
    /* what flies */
    p->draw = what != NULL;
    SETP(p->geometry, (void *)what);
    p->lifeBase = (s32)(1000.0f * (life > 0.0f ? life : Num(x, "range", 300.0f, 10.0f, 5000.0f) / SDL_max(speed, 20.0f)));
    p->damageBase = (s32)Num(x, "damage", 50.0f, 0.0f, 5000.0f);
    p->mass = Num(x, "weight", 0.1f, 0.001f, 10.0f);
    p->maxSpeed = 100000.0f;
    p->impactOrient = 1;
    p->impactFx = HND(&g->script[hit]);
    p->collideMode = bounce ? 1 : 0;
    p->proximityRadius = Num(x, "near", 0.0f, 0.0f, 200.0f);
    p->proximityInterval = 60;
    if (homing > 0.0f) {                /* (as the game's homing missile, at 1) */
        p->guidance = 1;
        p->mass = SDL_max(p->mass, 0.5f);
        g->smart.delay = 100;
        g->smart.turnMax = 3.0f * homing;
        g->smart.turnOut = 100.0f * homing;
        g->smart.turnIn = 75.0f * homing;
        g->smart.dropRange = 300.0f;
        g->smart.gain = 250.0f * homing;
        g->smart.fov = 60.0f;
        g->smart.minRange = 10.0f;
        SETP(p->smart, &g->smart);
    }
    g->shotSize.v.x = g->shotSize.v.y = drawn;
    g->shotSize.v.w = 1.0f;
    g->shotSize.v.z = drawn * Num(x, "stretch", 1.0f, 0.1f, 20.0f);
    p->scaleKeys.count = p->colorKeys.count = 1;
    SETP(p->scaleKeys.keys, (void *)&g->shotSize);
    for (k = 0; k < 4; k++) {           /* light takes the colour of the flash */
        g->shotColour.c[k] = k < 3 && (SDL_strcasecmp(flies, "bolt") == 0 || SDL_strcasecmp(flies, "ball") == 0) ? (u8)SDL_clamp(rgb[k] * 0.6f + 102.0f, 0.0f, 255.0f) : 0xFF;
    }
    SETP(p->colorKeys.keys, (void *)&g->shotColour);
    g->shotEmit.countBase = (s32)Num(x, "count", 1.0f, 1.0f, 40.0f);
    g->shotEmit.speedBase = speed * 0.92f;
    g->shotEmit.speedRange = speed * 0.16f;
    g->shotEmit.extraBase = -Num(x, "drop", 0.0f, 0.0f, 1000.0f);
    g->shotEmit.inheritVel = 1;
    g->shotEmit.inheritScale = 1.0f;
    g->shotEmit.offsetType = 1;
    g->shotEmit.dirType = 2;
    g->shotCone[1] = SDL_clamp(cone[0], 0.0f, 90.0f);
    g->shotCone[3] = SDL_clamp(cone[1], 0.0f, 180.0f);
    g->shotBox[0] = -wide;
    g->shotBox[1] = wide * 2.0f;
    SETP(g->shotEmit.offsetData, (void *)g->shotBox);
    SETP(g->shotEmit.dirData, (void *)g->shotCone);
    Add(g, s, EVENTSEQ_PROJECTILES, p, &g->shotEmit);
    g->steady = node;
    for (k = 0; k < (int)g->burst[0]; k++) {
        AddEvent(g, s, FIRE, at + g->burst[1] * (f32)k, STEADY);
    }
    /* at the muzzle */
    if (flash > 0.0f) {
        SetPuff(&g->flash, FX_FLASH, 2, 0, 80, 30, 2);
        PuffKey(&g->flash, 0, 0.0f, 2.2f * flash, white, 1.0f, 1.0f);
        PuffKey(&g->flash, 1, 35.0f, 4.6f * flash, rgb, 1.0f, 1.0f);
        PuffKey(&g->flash, 2, 60.0f, 1.0f * flash, rgb, 0.0f, 0.0f);
        g->flash.box[0] = -wide;
        g->flash.box[1] = wide * 2.0f;
        g->flash.box[4] = 0.4f;
        SetPuff(&g->halo, FX_SPARK, 1, 0, 120, 0, 2);
        PuffKey(&g->halo, 0, 0.0f, 9.0f * flash, rgb, 0.55f, 1.0f);
        PuffKey(&g->halo, 1, 40.0f, 7.0f * flash, rgb, 0.40f, 1.0f);
        PuffKey(&g->halo, 2, 80.0f, 3.0f * flash, rgb, 0.0f, 0.0f);
        SetPuff(&g->sparks, FX_SPARK, 9, 5, 140, 160, 2);
        PuffWay(&g->sparks, 90.0f, 190.0f, 16.0f, -120.0f);
        PuffKey(&g->sparks, 0, 0.0f, 0.42f * flash, white, 1.0f, 1.0f);
        PuffKey(&g->sparks, 1, 60.0f, 0.34f * flash, rgb, 1.0f, 1.0f);
        PuffKey(&g->sparks, 2, 80.0f, 0.10f * flash, rgb, 0.2f, 0.0f);
        g->sparks.box[0] = -wide;
        g->sparks.box[1] = wide * 2.0f;
        AddPuff(g, seen, &g->flash);
        AddPuff(g, seen, &g->halo);
        AddPuff(g, seen, &g->sparks);
    }
    if (smoke > 0.0f) {
        SetPuff(&g->smoke, FX_SMOKE, 3, 2, 420, 320, 5);
        PuffWay(&g->smoke, 12.0f, 30.0f, 14.0f, 25.0f);
        PuffKey(&g->smoke, 0, 0.0f, 1.2f * smoke, grey, 1.4f, 0.0f);
        PuffKey(&g->smoke, 1, 60.0f, 2.2f * smoke, grey, 1.2f, 0.42f);
        PuffKey(&g->smoke, 2, 360.0f, 5.0f * smoke, grey, 0.8f, 0.0f);
        g->smoke.box[0] = -wide;
        g->smoke.box[1] = wide * 2.0f;
        g->smoke.emit.inheritScale = 0.75f;
        AddPuff(g, seen, &g->smoke);
    }
    for (k = 0; k < (int)g->burst[0]; k++) {
        AddEvent(g, seen, FIRE, at + g->burst[1] * (f32)k, node);
    }
    if (trail > 0.0f) {
        SetPuff(&g->trail, FX_SMOKE, 1, 0, 420, 200, 5);
        PuffWay(&g->trail, 2.0f, 5.0f, 90.0f, 8.0f);
        g->trail.emit.inheritVel = 0;
        PuffKey(&g->trail, 0, 0.0f, 0.9f * trail, rgb, 0.9f, 0.55f);
        PuffKey(&g->trail, 1, 90.0f, 1.5f * trail, grey, 1.3f, 0.40f);
        PuffKey(&g->trail, 2, 330.0f, 3.2f * trail, grey, 0.9f, 0.0f);
        k = NextScript(g);
        AddPuff(g, k, &g->trail);
        p->trailMode = 1;
        g->trailEvery[0] = 28;
        SETP(p->trailSpacing, (void *)g->trailEvery);
        p->trailFx = HND(&g->script[k]);
    }
    /* where it lands */
    SetPuff(&g->hit, FX_SPARK, 3, 3, 160, 180, 2);
    PuffWay(&g->hit, 25.0f, 75.0f, 60.0f, -160.0f);
    g->hit.emit.inheritVel = 0;
    PuffKey(&g->hit, 0, 0.0f, 0.40f, white, 1.0f, 1.0f);
    PuffKey(&g->hit, 1, 70.0f, 0.32f, rgb, 1.0f, 1.0f);
    PuffKey(&g->hit, 2, 90.0f, 0.08f, rgb, 0.2f, 0.0f);
    SetPuff(&g->hitGlow, FX_FLASH, 1, 0, 90, 40, 2);
    g->hitGlow.emit.inheritVel = 0;
    PuffKey(&g->hitGlow, 0, 0.0f, 1.6f, white, 1.0f, 1.0f);
    PuffKey(&g->hitGlow, 1, 30.0f, 1.9f, rgb, 0.9f, 1.0f);
    PuffKey(&g->hitGlow, 2, 60.0f, 0.4f, rgb, 0.0f, 0.0f);
    AddPuff(g, hit, &g->hit);
    AddPuff(g, hit, &g->hitGlow);
    if (blast != NULL) {
        f32 size = Num(blast, "size", 60.0f, 5.0f, 400.0f), look = size / 60.0f;

        p->expireFx = p->impactFx;      /* (its time is up: it goes off too) */
        g->blast.blast = 1;
        /* no .flash, no .rumble: the screen's flash and the rumble read their colours, times and
         * strengths from this same record (FlashDef, ForceFeedbackEffect), which has none here */
        g->blastDamage.targets = 3;
        g->blastDamage.effect = 1;
        g->blastDamage.damageType = (s32)Num(blast, "damage", 50.0f, 0.0f, 5000.0f);
        g->blastDamage.force = Num(blast, "push", 500.0f, 0.0f, 5000.0f);
        g->blastSize[0] = size * 0.35f;
        g->blastSize[1] = size;
        SETP(g->blast.damage, &g->blastDamage);
        SETP(g->blast.radius, (f32 *)g->blastSize);
        Add(g, hit, EVENTSEQ_BLAST, &g->blast, &g->blastEmit);
        SetPuff(&g->boom, FX_FLASH, 3, 0, 160, 80, 2);
        g->boom.emit.inheritVel = 0;
        PuffKey(&g->boom, 0, 0.0f, 9.0f * look, white, 1.0f, 1.0f);
        PuffKey(&g->boom, 1, 60.0f, 22.0f * look, rgb, 1.0f, 1.0f);
        PuffKey(&g->boom, 2, 100.0f, 14.0f * look, rgb, 0.0f, 0.0f);
        SetPuff(&g->boomGlow, FX_SPARK, 1, 0, 300, 0, 2);
        g->boomGlow.emit.inheritVel = 0;
        PuffKey(&g->boomGlow, 0, 0.0f, 40.0f * look, rgb, 0.8f, 1.0f);
        PuffKey(&g->boomGlow, 1, 90.0f, 46.0f * look, rgb, 0.55f, 1.0f);
        PuffKey(&g->boomGlow, 2, 210.0f, 20.0f * look, rgb, 0.0f, 0.0f);
        SetPuff(&g->boomSparks, FX_SPARK, 22, 10, 420, 380, 2);
        PuffWay(&g->boomSparks, 60.0f * look, 130.0f * look, 180.0f, -150.0f);
        g->boomSparks.emit.inheritVel = 0;
        PuffKey(&g->boomSparks, 0, 0.0f, 1.2f * look, white, 1.0f, 1.0f);
        PuffKey(&g->boomSparks, 1, 180.0f, 0.9f * look, rgb, 1.0f, 1.0f);
        PuffKey(&g->boomSparks, 2, 240.0f, 0.2f, rgb, 0.3f, 0.0f);
        SetPuff(&g->boomSmoke, FX_SMOKE, 9, 4, 800, 500, 5);
        PuffWay(&g->boomSmoke, 8.0f * look, 26.0f * look, 180.0f, 14.0f);
        g->boomSmoke.emit.inheritVel = 0;
        PuffKey(&g->boomSmoke, 0, 0.0f, 5.0f * look, rgb, 0.5f, 0.0f);
        PuffKey(&g->boomSmoke, 1, 120.0f, 11.0f * look, grey, 0.8f, 0.55f);
        PuffKey(&g->boomSmoke, 2, 680.0f, 20.0f * look, grey, 0.6f, 0.0f);
        AddPuff(g, hit, &g->boomSmoke);
        AddPuff(g, hit, &g->boom);
        AddPuff(g, hit, &g->boomGlow);
        AddPuff(g, hit, &g->boomSparks);
    }
    if ((n = g->hitNoise) >= 0) {
        Add(g, hit, EVENTSEQ_SOUND, &g->noise[n].sound, &g->noise[n].emit);
    }
}

static void ThrowOut(Gadget *g, const Glb *b, const JsonNode *x) {
    Geometry *what = Loose(g, b, Json_GetString(x, "model", ""));
    int node = FindNode(g, Json_GetString(x, "from", "")), s;
    f32 way[3] = { -1.0f, 0.5f, 0.0f };

    if (what == NULL || node < 0) {
        Fail(g, "\"shell\" needs \"model\", a mesh that stands alone, and \"from\", a bone");
        return;
    }
    Floats(Json_Get(x, "way"), way, 3);
    g->piece.dir.x = way[0];
    g->piece.dir.y = way[1];
    g->piece.dir.z = way[2];
    g->piece.mass = 0.2f;
    g->piece.spinMin = 300.0f;
    g->piece.spinMax = 700.0f;
    g->piece.geometry = HND(what);
    g->pieces.lifeBase = 2200;
    g->pieces.lifeRange = 800;
    g->pieces.count = 1;
    SETP(g->pieces.parts, &g->piece);
    g->pieceEmit.countBase = 1;
    g->pieceEmit.speedBase = Num(x, "speed", 16.0f, 0.0f, 500.0f);
    g->pieceEmit.speedRange = g->pieceEmit.speedBase * 0.3f;
    g->pieceEmit.extraBase = -90.0f;
    g->pieceEmit.inheritVel = 1;
    g->pieceEmit.inheritScale = 1.0f;
    s = NextScript(g);
    Add(g, s, EVENTSEQ_PIECES, &g->pieces, &g->pieceEmit);
    AddEvent(g, s, FIRE, Num(x, "at", 0.0f, 0.0f, 20.0f), node);
}

/* What the file and its model say, as the game's records. */
static void Read(Gadget *g, const JsonNode *doc) {
    const JsonNode *fire = Json_Get(doc, "fire"), *shell = Json_Get(doc, "shell"), *aim = Json_Get(doc, "aim"), *x;
    const char *loose[2] = { Json_GetString(fire, "model", ""), Json_GetString(shell, "model", "") };
    void *mine;
    size_t size = 0;
    const void *data = File(g, Json_GetString(doc, "model", ""), &size, &mine);
    WeaponInfo *w = &g->weapon;
    MotionAnim *a = &g->anim;
    const JsonNode *put = Json_Get(doc, "place");
    f32 scale = Num(doc, "scale", 1.0f, 0.001f, 1000.0f), turn = Num(doc, "turn", 0.0f, -360.0f, 360.0f) * SDL_PI_F / 360.0f, way[4] = { 0.0f, SDL_sinf(turn), 0.0f, SDL_cosf(turn) };
    f32 sizes[3] = { scale, scale, scale }, at[3] = { 0.0f, 0.0f, 0.0f };
    int nodes[MAX_NODES], carrier[MAX_NODES], done[MAX_NODES] = { 0 };
    static Frame ms[MAX_NODES];
    Glb b;
    int i, k;

    Floats(put, at, 3);
    Place(at, way, sizes, g->put);
    for (k = 0; k < 3; k++) {
        g->lo[k] = 1e9f;
        g->hi[k] = -1e9f;
    }
    g->kick = Num(doc, "kick", 1.0f, 0.0f, 5.0f);
    SDL_zero(b);
    if (data == NULL || !OpenGlb(g, &b, data, size)) {
        Fail(g, "the model isn't a .glb");
    }
    if (g->ok) {
        ReadNodes(g, &b);
    }
    if (g->ok) {
        ReadClips(g, &b);
    }
    g->aimNode = g->ok ? FindNode(g, Json_GetString(aim, "part", "")) : -1;
    /* every other mesh is a part, with the nearest above it that moves; what never moves is one */
    for (i = 0; g->ok && i < g->numNodes; i++) {
        const Node *n = &g->node[i];
        int up, top = -1;

        carrier[i] = -1;
        if (n->mesh < 0 || SDL_strcasecmp(n->name, loose[0]) == 0 || SDL_strcasecmp(n->name, loose[1]) == 0) {
            continue;
        }
        for (up = i; up >= 0 && carrier[i] < 0; up = g->node[up].parent) {
            int moves = up == g->aimNode || (g->node[up].does != 0 && g->clip[FIRE].track == NULL), c, q;

            for (c = 0; c < CLIPS; c++) {
                for (q = 0; q < g->clip[c].numTracks; q++) {
                    moves |= g->clip[c].track[q].node == up;
                }
            }
            carrier[i] = moves ? up : -1;
            top = up;
        }
        if (carrier[i] < 0) {
            for (up = 0; up < i && !(carrier[up] >= 0 && done[carrier[up]] == 2); up++) {
            }
            carrier[i] = up < i ? carrier[up] : top;
            done[carrier[i]] = 2;       /* (the one all that stands still hangs on) */
        }
    }
    for (i = 0; g->ok && i < g->numNodes; i++) {
        int num = 0, corners = 0, j;

        for (j = i; carrier[i] >= 0 && j < g->numNodes; j++) {
            const JsonNode *x2;
            int here = 0;

            if (carrier[j] != carrier[i] || (j != i && carrier[j] < 0)) {
                continue;
            }
            x2 = Json_Get(Json_At(Json_Get(b.doc, "meshes"), g->node[j].mesh), "primitives");
            for (x2 = x2 != NULL ? x2->child : NULL; x2 != NULL; x2 = x2->next) {
                here += (int)Json_GetInt(Json_At(Json_Get(b.doc, "accessors"), (int)Json_GetInt(Json_Get(x2, "attributes"), "POSITION", -1)), "count", 0);
            }
            if (num > 0 && corners + here > 0x7FFF) {
                continue;               /* (into the next) */
            }
            corners += here;
            SDL_memcpy(ms[num], g->node[j].rest, sizeof(Frame));
            nodes[num++] = j;
        }
        if (num > 0) {
            Geometry *shape = NULL;

            if ((k = OutOf(g, carrier[i])) < 0 || a->numRigid == MAX_PARTS || (shape = Shape(g, &b, nodes, ms, num, 1)) == NULL) {
                Fail(g, k < 0 ? "more than 12 of its objects move" : "one of its objects is too big (32767 corners), or there are too many");
                break;
            }
            SETP(g->part[a->numRigid].geom, (void *)shape);
            g->part[a->numRigid++].mtxIndex = (u16)k;
            for (j = 0; j < num; j++) {
                carrier[nodes[j]] = -1;
            }
        }
    }
    if (g->ok && a->numRigid == 0) {
        Fail(g, "the model has no parts");
    }
    g->icon = AddPictureFile(g, Json_GetString(doc, "icon", ""), 1);
    g->fx = g->numImages;
    for (i = 0; i < FX_NUM; i++) {
        AddPictureFile(g, s_fx[i], 0);
    }
    if (g->numImages != g->fx + FX_NUM) {
        Fail(g, "the effects' pictures are missing");
    }
    g->hitNoise = Json_Get(doc, "hit_sound") != NULL ? AddNoise(g, Json_Get(doc, "hit_sound")) : -1;
    if (g->ok && fire != NULL) {
        Fire(g, &b, fire);
    }
    if (g->ok && shell != NULL) {
        ThrowOut(g, &b, shell);
    }
    x = Json_Get(doc, "sounds");
    for (x = g->ok && x != NULL ? x->child : NULL; x != NULL; x = x->next) {
        int n = AddNoise(g, x), clip = -1, s;

        for (k = 0; k < CLIPS; k++) {
            clip = SDL_strcasecmp(Json_GetString(x, "clip", "fire"), s_clips[k]) == 0 ? k : clip;
        }
        if (n >= 0 && clip >= 0) {
            s = NextScript(g);
            Add(g, s, EVENTSEQ_SOUND, &g->noise[n].sound, &g->noise[n].emit);
            AddEvent(g, s, clip, Num(x, "at", 0.0f, 0.0f, 20.0f), SDL_max(FindNode(g, Json_GetString(x, "from", "")), 0));
        }
    }
    SDL_free(mine);
    Json_Free(b.doc);
    /* the weapon: shots counted as the game's gadgets count them, 200 a shot */
    w->ammoPerShot = SHOT;
    w->ammo = SHOT * (s32)Num(doc, "shots", 8.0f, 1.0f, 100.0f);
    w->maxAmmo = SHOT * (s32)Num(doc, "max_shots", (f32)w->ammo / SHOT * 2.0f, 1.0f, 150.0f);
    w->aimLimit = (u8)Num(aim, "up_down", 0.0f, 0.0f, 80.0f);
    w->aimMode = g->aimNode >= 0 && w->aimLimit > 0 ? 2 : 0;
    if (g->clip[FIRE].track == NULL) {
        g->clip[FIRE].length = SDL_max(Num(doc, "reload", 1.0f, 0.05f, 20.0f), g->burst[0] * g->burst[1] + 0.05f);
    }
    w->reloadTime = (u32)(g->clip[FIRE].length * 1000.0f);
    w->priority = 1;
    x = Json_Get(doc, "rivals");
    w->minRange = Num(x, "near", 0.0f, 0.0f, 5000.0f);
    w->maxRange = Num(x, "far", 500.0f, 1.0f, 5000.0f);
    w->nearAngle = w->farAngle = Num(x, "angle", 30.0f, 1.0f, 180.0f);
    SETP(w->anim, a);
    /* as the game's have it: the shot's clip once through, then the pose that waits */
    a->fps = FPS;
    a->hasIntro = a->hasOutro = 1;
    a->loopMode = MOTION_LOOP_WRAP;
    a->maxLoops = 2;
    g->phase[0].start = g->phase[2].start = STILL;
    g->phase[0].end = g->phase[2].end = STILL + 1;
    g->phase[1].start = 1.0f;
    g->phase[1].end = 1.0f + SDL_max(g->clip[FIRE].length * FPS, 1.0f);
    for (i = 0; i < 3; i++) {
        SETP(a->phases[i], &g->phase[i]);
    }
    SETP(a->rigid, g->part);
    SETP(a->skeleton, &g->skeleton);
    g->skeleton.numBones = (u32)g->numOut + 2;
    w->aimBone = (u16)g->numOut;
    for (i = 0; i < g->numEvents; i++) {
        if (g->event[i].trigger.id == STEADY) {
            g->event[i].trigger.id = (u16)(g->numOut + 1);
        }
    }
}

static void ReadOne(const char *dir, const char *file, const char *text, size_t size) {
    char err[160] = "", id[96];
    JsonNode *doc;
    PortContentEntry e;
    Gadget *g;
    int i, n = (int)SDL_strlen(file) - 6;

    if (s_num == (int)SDL_arraysize(s_gadget) || n < 1 || n >= 40) {
        return;
    }
    for (i = 0; i < s_num; i++) {
        if (SDL_strncasecmp(s_gadget[i]->key, file, (size_t)n) == 0 && s_gadget[i]->key[n] == 0) {
            return;                             /* the player's own was read first */
        }
    }
    if ((doc = Json_Parse(text, size, err, sizeof(err))) == NULL || (g = SDL_aligned_alloc(64, sizeof(*g))) == NULL) {
        Port_Log("gadgets: %s: %s", file, err);
        Json_Free(doc);
        return;
    }
    Port_VersionReads(Json_GetInt(doc, "needs", 0), Json_GetString(doc, "name", file));
    SDL_zerop(g);
    SDL_strlcpy(g->key, file, (size_t)n + 1);
    SDL_strlcpy(g->name, Json_GetString(doc, "name", g->key), sizeof(g->name));
    SDL_strlcpy(g->picture, Json_GetString(doc, "picture", Json_GetString(doc, "icon", "")), sizeof(g->picture));
    g->dir = dir != NULL ? SDL_strdup(dir) : NULL;
    g->item = -1;
    g->ok = 1;
    Read(g, doc);
    Json_Free(doc);
    if (!g->ok) {
        SDL_aligned_free(g);                    /* (its few files' memory stays: this is a mistake to mend) */
        return;
    }
    SDL_snprintf(id, sizeof(id), "uid://hwvx-gadget-%s", g->key);
    SDL_snprintf(err, sizeof(err), "@gadget\\%s", g->key);
    SDL_zero(e);
    e.id = id;
    e.number = -1;
    e.alias = BASE;
    e.def = 1;
    e.name = g->name;
    e.thumbnail = err;
    g->item = Port_ContentRegisterEntry(PORT_CONTENT_ITEM, &e);
    s_gadget[s_num++] = g;
    Port_Log("gadgets: %s: item %d, %u parts, %d clips' worth %.2f %.2f %.2f s", g->name, (int)g->item, (unsigned)g->anim.numRigid, CLIPS,
             g->clip[EQUIP].length, g->clip[FIRE].length, g->clip[STOW].length);
}

static void ReadDir(char *dir) {
    int i, n = 0;
    char **names = dir != NULL ? SDL_GlobDirectory(dir, "*.jsonc", SDL_GLOB_CASEINSENSITIVE, &n) : NULL;

    for (i = 0; names != NULL && i < n; i++) {
        char *path = NULL, *text = NULL;
        size_t size = 0;

        if (SDL_strchr(names[i], '/') == NULL && SDL_asprintf(&path, "%s%s", dir, names[i]) >= 0 && (text = SDL_LoadFile(path, &size)) != NULL) {
            ReadOne(dir, names[i], text, size);
        }
        SDL_free(text);
        SDL_free(path);
    }
    SDL_free(names);
    SDL_free(dir);
}

void Port_GadgetsInit(void) {
    char *base = Port_PrefPath(), *dir = NULL;
    const char *given = SDL_getenv("HWVX_GADGETS_DIR");     /* (the editor's test drives: the player's, or one being tried) */
    int i;

    if (given != NULL && given[0] != 0) {
        SDL_asprintf(&dir, "%s/", given);
        ReadDir(dir);
        dir = NULL;
    }
    if (base != NULL) {
        SDL_asprintf(&dir, "%sgadgets/", base);
        SDL_free(base);
    }
    ReadDir(dir);
    dir = NULL;
    if ((base = Port_ExtrasDir()) != NULL) {
        SDL_asprintf(&dir, "%sgadgets/", base);
        SDL_free(base);
    }
    ReadDir(dir);
    for (i = 0; s_gadgetFiles[i].name[0]; i++) {
        const char *end = SDL_strrchr(s_gadgetFiles[i].name, '.');

        if (end != NULL && SDL_strcmp(end, ".jsonc") == 0 && SDL_strchr(s_gadgetFiles[i].name, '/') == NULL) {
            ReadOne(NULL, s_gadgetFiles[i].name, (const char *)s_gadgetFiles[i].data, (size_t)(s_gadgetFiles[i].end - s_gadgetFiles[i].data));
        }
    }
    Port_GadgetsUnlock();
}

void Port_GadgetsUnlock(void) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (s_gadget[i]->item >= 0) {
            Port_ContentSetUnlocked(PORT_CONTENT_ITEM, (u32)s_gadget[i]->item, 1);
        }
    }
}

int Port_GadgetCount(void) {
    return s_num;
}

u32 Port_GadgetItem(int n) {
    return (u32)s_gadget[n]->item;
}

const char *Port_GadgetName(int n) {
    return n >= 0 && n < s_num ? s_gadget[n]->name : "?";
}

const char *Port_GadgetKey(int n) {
    return n >= 0 && n < s_num ? s_gadget[n]->key : "";
}

const void *Port_GadgetPicture(const char *link, size_t *size) {
    static void *mine;                          /* the last one's */
    int i;

    for (i = 0; link != NULL && SDL_strncmp(link, "@gadget\\", 8) == 0 && i < s_num; i++) {
        if (SDL_strcmp(link + 8, s_gadget[i]->key) == 0) {
            SDL_free(mine);
            return File(s_gadget[i], s_gadget[i]->picture, size, &mine);
        }
    }
    return NULL;
}

/* ---- its pack ------------------------------------------------------------------------------------------ */

/* The pickup's picture: wherever the base item's icon is drawn, this one's. */
static void SwapIcon(SlaveList *list, u32 was, u32 now, int deep) {
    u32 i;

    for (i = 0; i < list->count && i < 32; i++) {
        SlaveTrigger *t = &GETP(list->triggers)[i];
        AttachInfo *a = t->type == 5 || t->type == 6 ? GETP(t->data) : NULL;

        if (a != NULL && a->visual == was) {
            a->visual = now;
        } else if (t->type == 10 && deep < 2 && GETP(t->data) != NULL) {
            SwapIcon(&((SharedSlaves *)GETP(t->data))->list, was, now, deep + 1);
        }
    }
}

void Port_GadgetPackWanted(u32 type, u32 id) {
    s32 item = type == 2 && s_num > 0 ? Port_ContentItemOfPack(id) : -1;
    int i;

    for (i = 0; item >= 0 && i < s_num; i++) {
        if (s_gadget[i]->item == item) {
            Port_GadgetMixFetch();
            return;
        }
    }
}

/* Its pictures on what is drawn with them. */
static void Surfaces(Gadget *g) {
    int i;

    for (i = 0; i < g->numImages; i++) {
        u8 *at = (u8 *)&g->image[i];

        if (g->image[i].id < 0) {
            g->image[i].id = Gfx_LoadTexture_RAM(&at);
        }
    }
    for (i = 0; i < g->numUses; i++) {
        g->use[i].group->texture = (u16)g->image[g->use[i].image].id;
    }
}

void Port_GadgetPackLoaded(DataPack *pack, u32 type, u32 id) {
    s32 item = type == 2 ? Port_ContentItemOfPack(id) : -1;
    ItemRecord *record;
    WeaponInfo *base;
    Gadget *g = NULL;
    int i;

    for (i = 0; item >= 0 && i < s_num; i++) {
        g = s_gadget[i]->item == item ? s_gadget[i] : g;
    }
    if (g == NULL || (record = (ItemRecord *)DataPack_GetScript(pack, (s32)id)) == NULL || (base = GETP(record->weapon)) == NULL) {
        return;
    }
    if (g->pack != NULL && g->pack != pack) {
        Port_GadgetPackReleased(g->pack);
    }
    Surfaces(g);
    {
        Puff *all[] = { &g->flash, &g->halo, &g->sparks, &g->smoke, &g->hit, &g->hitGlow, &g->boom, &g->boomGlow, &g->boomSparks, &g->boomSmoke, &g->trail };

        for (i = 0; i < (int)SDL_arraysize(all); i++) {
            all[i]->frame = (u32)g->image[g->fx + all[i]->picture].id;
        }
    }
    for (i = 0; i < g->numNoises; i++) {
        if (!g->noise[i].mixed) {
            u32 num = 0, rate = 0;
            s16 *pcm = Port_GadgetMix(&g->noise[i].mix, &num, &rate);

            if (pcm != NULL) {                  /* (instead of the file's; that one is only let go of) */
                SDL_free(PTR(g->noise[i].sfx.data));
                g->noise[i].sfx.data = HND(pcm);
                g->noise[i].sfx.length = num * 2;
                g->noise[i].sfx.rate = rate;
            }
            g->noise[i].mixed = 1;
        }
        if (g->noise[i].made == 0) {
            SFX copy = g->noise[i].sfx;         /* from the game's own memory, as it reads only that */
            void *block = Allocate(copy.length + 0x40, 0, "");
            u8 *in = block != NULL ? (u8 *)PTR((HND(block) + 0x1F) & ~0x1Fu) : NULL;

            if (in == NULL) {
                continue;
            }
            SDL_memcpy(in, PTR(copy.data), copy.length);
            SDL_memset(in + copy.length, 0, 0x20);
            copy.data = HND(in);
            g->noise[i].made = CreateSFX(&copy);
            Deallocate(block);
            g->noise[i].sound.sample = g->noise[i].made;
        }
    }
    for (i = 0; i < (int)SDL_arraysize(g->names); i++) {
        SETP(g->names[i], g->name);
    }
    g->weapon.hudName = HND(g->names);
    SETP(record->names, g->names);
    g->weapon.hudIcon = g->icon >= 0 ? (u32)g->image[g->icon].id : base->hudIcon;
    if (g->icon >= 0) {
        SwapIcon((SlaveList *)record->sharedSlaves, base->hudIcon, g->weapon.hudIcon, 0);
    }
    SETP(record->weapon, &g->weapon);
    g->pack = pack;
}

void Port_GadgetPackReleased(DataPack *pack) {
    int i, k;

    for (k = 0; k < s_num; k++) {
        Gadget *g = s_gadget[k];

        if (g->pack != pack || pack == NULL) {
            continue;
        }
        g->pack = NULL;
        for (i = 0; i < g->numImages; i++) {
            if (g->image[i].id >= 0) {
                Gfx_UnLoadTexture((u16)g->image[i].id);
                g->image[i].id = -1;
            }
        }
        for (i = 0; i < g->numNoises; i++) {
            if (g->noise[i].made != 0) {
                DestroySFX(g->noise[i].made);
                g->noise[i].made = 0;
            }
        }
    }
}

/* ---- on a car -------------------------------------------------------------------------------------------- */

static Gadget *Of(const ItemRecord *item) {
    int i;

    for (i = 0; item != NULL && i < s_num; i++) {
        if (GETP(item->weapon) == &s_gadget[i]->weapon) {
            return s_gadget[i];
        }
    }
    return NULL;
}

int Port_GadgetIs(const struct ItemRecord *item) {
    return Of(item) != NULL;
}

void Port_GadgetAimAt(const struct WildCardSlot *slot, void *target, Vector4 *pos) {
    const Thing *t = target;

    if (Of(GETP(slot->item)) != NULL && (u8 *)GETP(t->vtable) == g_carAVTable) {
        PSVECScale(&t->axis[1], pos, 1.2f);
        PSVECAdd(pos, &t->pos, pos);
    }
}

f32 Port_GadgetRise(const struct WildCardSlot *slot) {
    const Gadget *g = Of(GETP(slot->item));

    return g != NULL ? 1.0f / SDL_max(g->clip[EQUIP].track != NULL ? g->clip[EQUIP].length : POP * 1.6f, 0.05f) : 6.0f;
}

f32 Port_GadgetStowTime(const struct WildCardSlot *slot) {
    const Gadget *g = Of(GETP(slot->item));

    return g != NULL ? (g->clip[STOW].track != NULL ? g->clip[STOW].length : POP) : 0.0f;
}

static void At(const Track *t, f32 time, f32 *out) {
    int wide = t->path == 1 ? 4 : 3, i, k;
    const f32 *a, *b;
    f32 f, sign = 1.0f, len = 0.0f;

    for (i = 0; i + 1 < t->n && t->time[i + 1] <= time; i++) {
    }
    a = &t->value[i * wide];
    b = i + 1 < t->n && !t->step ? a + wide : a;
    f = b != a && t->time[i + 1] > t->time[i] ? SDL_clamp((time - t->time[i]) / (t->time[i + 1] - t->time[i]), 0.0f, 1.0f) : 0.0f;
    if (wide == 4 && a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.0f) {
        sign = -1.0f;
    }
    for (k = 0; k < wide; k++) {
        out[k] = a[k] + (sign * b[k] - a[k]) * f;
        len += out[k] * out[k];
    }
    for (k = 0; wide == 4 && len > 1e-8f && k < 4; k++) {
        out[k] /= SDL_sqrtf(len);
    }
}

/* The ways from where nodes stand in the model to where they are now, one after another in out. */
static void Pose(const Gadget *g, int clip, f32 time, f32 aim, const f32 *rack, const int *nodes, int num, Matrix4 *out) {
    static f32 t[MAX_NODES][3], r[MAX_NODES][4], s[MAX_NODES][3];
    f32 jump = 0.0f, spun = 0.0f, size = SDL_max(SDL_sqrtf(g->put[2] * g->put[2] + g->put[6] * g->put[6] + g->put[10] * g->put[10]), 1e-4f);
    Frame all;
    int i, k, moved = 0;

    Identity(all);
    if (clip == FIRE && g->clip[FIRE].track == NULL && time > 0.0f) {       /* it kicks, a shot at a time, and swings back */
        f32 since = time, end = g->clip[FIRE].length, up;

        for (i = 1; i < (int)g->burst[0] && time >= g->burst[1] * (f32)i; i++) {
            since = time - g->burst[1] * (f32)i;
        }
        jump = since < 0.03f ? since / 0.03f : SDL_expf(-(since - 0.03f) / SDL_min(0.09f, end * 0.3f));
        jump *= g->kick * SDL_clamp((end - time) / (end * 0.25f), 0.0f, 1.0f);
        up = jump * 0.055f;
        all[5] = all[10] = SDL_cosf(up);
        all[9] = SDL_sinf(up);
        all[6] = -all[9];
        all[14] = -0.32f * jump;
        moved = 1;
        /* round and round: whole turns, quick at first */
        up = time / end;
        spun = SDL_ceilf(end * 2.0f) * 2.0f * SDL_PI_F * (1.0f - (1.0f - up) * (1.0f - up));
    } else if ((clip == EQUIP || clip == STOW) && g->clip[clip].track == NULL) {        /* it grows, a little past its size, or shrinks */
        f32 u = clip == EQUIP ? SDL_clamp(time, 0.0f, 1.0f) - 1.0f : 0.0f, grown = clip == EQUIP ? 1.0f + 2.7f * u * u * u + 1.7f * u * u : 1.0f - SDL_clamp(time / POP, 0.0f, 1.0f);

        all[0] = all[5] = all[10] = SDL_max(grown, 0.001f);
        moved = 1;
    }

    for (i = 0; i < g->numNodes; i++) {
        SDL_memcpy(t[i], g->node[i].t, sizeof(t[i]));
        SDL_memcpy(r[i], g->node[i].r, sizeof(r[i]));
        SDL_memcpy(s[i], g->node[i].s, sizeof(s[i]));
    }
    for (i = 0; i < g->clip[clip].numTracks; i++) {
        const Track *k2 = &g->clip[clip].track[i];

        At(k2, time, k2->path == 0 ? t[k2->node] : k2->path == 1 ? r[k2->node] : s[k2->node]);
    }
    for (i = 0; i < num; i++) {
        Frame m, step;
        int up, aimed = 0;

        SDL_memcpy(m, g->node[nodes[i]].back, sizeof(m));
        for (up = nodes[i], k = 0; up >= 0 && k < MAX_NODES; up = g->node[up].parent, k++) {
            Place(t[up], r[up], s[up], step);
            if (g->node[up].does == SPINS && spun != 0.0f) {        /* about its middle, the way it points */
                f32 at[3] = { step[12], step[13], step[14] }, half = SDL_sinf(spun * 0.5f) / size;
                f32 way[4] = { g->put[2] * half, g->put[6] * half, g->put[10] * half, SDL_cosf(spun * 0.5f) };
                static const f32 none[3] = { 0.0f, 0.0f, 0.0f }, one[3] = { 1.0f, 1.0f, 1.0f };
                Frame round;

                Place(none, way, one, round);
                step[12] = step[13] = step[14] = 0.0f;
                Times(step, round, step);
                SDL_memcpy(&step[12], at, sizeof(at));
            } else if (g->node[up].does == SLIDES) {
                int c;

                for (c = 0; c < 3; c++) {
                    step[12 + c] -= jump * 1.1f * g->put[c * 4 + 2] / (size * size);
                }
            }
            Times(m, step, m);
            if (up == g->aimNode && aim != 0.0f) {      /* tipped about this node's place, in the model's own axes */
                Frame above, tip, way;
                f32 at[3];
                int j = g->node[up].parent, n;

                Identity(above);
                for (n = 0; j >= 0 && n < MAX_NODES; j = g->node[j].parent, n++) {
                    Place(t[j], r[j], s[j], step);
                    Times(above, step, above);
                }
                Times(above, g->put, above);
                Times(m, above, m);
                Through(above, t[up], 1.0f, at);
                Identity(tip);
                tip[5] = tip[10] = SDL_cosf(aim);
                tip[6] = SDL_sinf(aim);
                tip[9] = -tip[6];
                Identity(way);
                for (n = 0; n < 3; n++) {
                    way[12 + n] = -at[n];
                }
                Times(m, way, m);
                Times(m, tip, m);
                for (n = 0; n < 3; n++) {
                    way[12 + n] = at[n];
                }
                Times(m, way, m);
                aimed = 1;
                break;
            }
        }
        if (!aimed && !g->node[nodes[i]].apart) {
            Times(m, g->put, m);
        }
        if (moved) {
            Times(m, all, m);
        }
        Times(m, rack, m);
        SDL_memcpy(&out[i], m, sizeof(m));
    }
}

void Port_GadgetHeartbeat(struct WildCardSlot *slot, Matrix4 *mtx, struct WildCardRack *rack) {
    MotionState *ms = &slot->motion;
    MotionLayer *layer = &ms->layer;
    const Gadget *g = Of(GETP(slot->item));
    int clip = IDLE, i, was = slot->portClip;
    f32 now = 0.0f, from = slot->portTime;
    Vector4 none = { 0.0f, 0.0f, 0.0f, 1.0f };
    Frame place;

    if (g == NULL) {
        return;
    }
    layer->blend = 1.0f;
    Motion_BlendHeartbeat_FPS(layer, 2, GETP(layer->anim), GETP(layer->anim)->fps);
    if (layer->phase == 2 && slot->ammo < (s32)g->weapon.ammoPerShot) {
        layer->time = g->phase[2].end;
    }
    if (rack->portNext != 0) {
        clip = STOW;
        now = rack->portStow;
    } else if (slot->scale < 1.0f) {
        clip = EQUIP;
        now = slot->scale * (g->clip[EQUIP].track != NULL ? g->clip[EQUIP].length : 1.0f);
    } else if (layer->phase == 1) {
        clip = FIRE;
        now = (layer->time - g->phase[1].start) / FPS;
    }
    if (GETP(ms->animMatrices) != NULL) {
        SDL_memcpy(place, mtx, sizeof(place));
        place[3] = place[7] = place[11] = 0.0f;
        place[15] = 1.0f;
        Matrix4 *out = GETP(ms->animMatrices);
        f32 aim = g->weapon.aimMode == 2 ? slot->angle * SDL_min(slot->scale, 1.0f) : 0.0f;

        Pose(g, clip == IDLE ? FIRE : clip, now, aim, place, g->out, g->numOut, out);
        /* what the rack takes aim from (WildCardRack_Move), and the shots' way */
        SDL_memcpy(&out[g->numOut], place, sizeof(place));
        if (g->aimNode >= 0) {
            Through(place, &g->node[g->aimNode].rest[12], 1.0f, &out[g->numOut].v[3].x);
        }
        Pose(g, FIRE, 0.0f, aim, place, &g->steady, 1, &out[g->numOut + 1]);
        if (g->back) {                  /* turned about, where it stands: what leaves goes the other way */
            Frame about;
            f32 at[3], to[3];
            Matrix4 *m = &out[g->numOut + 1];

            Identity(about);
            about[0] = about[10] = -1.0f;
            Through(&m->v[0].x, &g->node[g->steady].rest[12], 1.0f, at);
            Times(about, &m->v[0].x, &m->v[0].x);
            Through(&m->v[0].x, &g->node[g->steady].rest[12], 1.0f, to);
            for (i = 0; i < 3; i++) {
                (&m->v[3].x)[i] += at[i] - to[i];
            }
        }
        /* what the clip sets off between the last frame and this one; and what was left of the one before */
        for (i = 0; i < g->numEvents; i++) {
            const Event *e = &g->event[i];

            if (e->clip == clip ? (was != clip || e->at > from) && e->at <= now : e->clip == was && clip == IDLE && e->at > from) {
                SlaveTrigger one = e->trigger;

                ThingManagerList_TriggerSlaves(&ms->slaves, &one, &one.pos, &none, &rack->base.vel, 0xFF);
            }
        }
    }
    slot->portClip = (u8)clip;
    slot->portTime = now;
    MotionState_MoveSlaves(ms, NULL, &rack->base.vel);
}

int Port_GadgetStage(const char *key, const Matrix4 *at) {
    static Matrix4 out[MAX_OUT] __attribute__((aligned(16)));
    Frame place;
    Gadget *g = NULL;
    u32 k;
    int i;

    for (i = 0; i < s_num; i++) {
        g = SDL_strcasecmp(s_gadget[i]->key, key) == 0 ? s_gadget[i] : g;
    }
    if (g == NULL || !g->ok) {
        return 0;
    }
    Surfaces(g);
    SDL_memcpy(place, at, sizeof(place));
    place[3] = place[7] = place[11] = 0.0f;
    place[15] = 1.0f;
    Pose(g, FIRE, 0.0f, 0.0f, place, g->out, g->numOut, out);
    for (k = 0; k < g->anim.numRigid; k++) {
        const MotionPart *p = &GETP(g->anim.rigid)[k];

        if (GETP(p->geom) != NULL && p->mtxIndex < g->numOut) {
            Gfx_DrawGeometry_MatrixNotCached(HND(GETP(p->geom)), HND(&out[p->mtxIndex]));
        }
    }
    return 1;
}
