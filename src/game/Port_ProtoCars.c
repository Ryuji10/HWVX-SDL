/* The prototype's own three cars, finished (Port_Proto.h). Port-only file.
 *
 * Fandango, Sweet 16 II and Jester were cut before the release, so their
 * packs stop where the prototype did. Measured against all 33 release cars
 * (docs-pending/beta-cars-finished.md), what the release's have and they don't:
 *
 *   nitrous      no trails off the rear tyres, no sounds; Sweet 16 II has no
 *                exhaust flames either
 *   cameras      six (three the same, a car-park orbit, a zoom) for three
 *   stunts       75/60/35 points for 120/100/60, landings scored from 10 ms
 *                on, no "Stunt Failed"
 *   sounds       no idling engine, an engine whose pitch hardly moves
 *   hits         an item is dropped at the first touch, ramming does nearly
 *                nothing, no explosion for a computer's car
 *   looks        no headlights, tyre trails in the air from four fixed
 *                points, an earlier HUD, no shadow; Jester's brake lights are
 *                two red blocks under its lamps
 *
 * Their mass, engine, tyres, health and stat bars are within the release's
 * range already (each close to one release car's), so those stay theirs.
 *
 * The missing pieces are taken from a finished car, whose pack is loaded
 * beside theirs for the race. Its effects are records on the car's bones; a
 * car gets lists of its own that point to them, on its own wheels and at its
 * own exhausts (s_finish).
 * The game's car records are only changed in memory. The other 33 prototype
 * cars are early versions of cars the release has, there to be seen as they
 * were, and only get their shadow.
 *
 * HWVX_PROTO_UNFINISHED=1, or proto_unfinished=1 in sources.cfg: as they were. */
#include <SDL3/SDL.h>
#include "common.h"
#include "AttachThing.h"
#include "CarA.h"
#include "Gfx.h"
#include "Interface.h"
#include "Motion.h"
#include "Port_Content.h"
#include "Port_Proto.h"
#include "Port_Swap.h"

/* SlaveTrigger.type (ThingManagerList_TriggerSlaves), as far as they matter here. */
enum {
    TRIG_EVENT = 1,         /* an event sequence: sparks, a flash */
    TRIG_SOUND = 3,
    TRIG_RACK = 4,          /* the weapon rack */
    TRIG_FLAME = 5,         /* a turning flame */
    TRIG_GLOW = 6,          /* a glow, headlights too */
    TRIG_TRAIL = 7,         /* a ribbon a bone leaves behind */
    TRIG_RADAR = 9,
};
/* CarAInfo.slaves */
enum { SET_ALWAYS, SET_TURBO, SET_BRAKES = 3, SET_SPIN_LEFT = 5, SET_SPIN_RIGHT = 6, SET_LANDED = 7, SET_AIR = 8, NUM_SETS = 10 };

typedef struct Spot {
    f32 x, y, z;            /* on the car's right; its twin is at -x. x 0: no more */
} Spot;

typedef struct Finish {
    u8 car;                 /* the prototype's number */
    u8 donor;               /* the release's car it takes from: the nearest in shape and exhausts */
    f32 driverY;            /* the in-car camera's height */
    f32 ramming;            /* CarAEngine.damageScale */
    f32 bodyZ;              /* CarAEngine.bodyOffset z, 0: its own */
    Spot pipes[8];
    Spot light;
    Spot brake;             /* x 0: its own brake lights */
} Finish;

#define DONOR_PACKS "HW_Cars"

static const Finish s_finish[] = {
    /* Fandango: a side pipe ahead of each rear wheel, where the prototype has its flames */
    { 1, 1, 2.2f, 0.06f, 0.0f, { { 4.0f, -2.0f, -2.75f } }, { 2.85f, 0.25f, 8.6f }, { 0 } },
    /* Sweet 16 II: the eight stacks on each side of its engine */
    { 12, 18, 2.0f, 0.05f, 0.0f,
      { { 2.6f, 0.85f, 1.15f }, { 2.6f, 0.85f, 1.65f }, { 2.6f, 0.85f, 2.15f }, { 2.6f, 0.85f, 2.65f },
        { 2.6f, 0.85f, 3.15f }, { 2.6f, 0.85f, 3.7f }, { 2.6f, 0.85f, 4.2f }, { 2.6f, 0.85f, 4.75f } },
      { 1.05f, -0.05f, 6.95f }, { 0 } },
    /* Jester: side pipes, as in the prototype. Nitrous at the start stands a
     * short car on its tail; the release's come down again, it went over */
    { 17, 1, 1.9f, 0.05f, -0.3f, { { 3.75f, -0.5f, -3.0f } }, { 1.22f, 0.12f, 7.2f },
      { 3.2f, 0.1f, -7.7f } },
};

/* ---- the finished cars they take from -------------------------------------- */

static int Unfinished(void) {
    static int on = -1;

    if (on < 0) {
        const char *env = SDL_getenv("HWVX_PROTO_UNFINISHED");
        char *v = env != NULL ? NULL : Port_ProtoSetting("proto_unfinished");

        on = env != NULL ? SDL_atoi(env) != 0 : v != NULL && SDL_atoi(v) != 0;
        SDL_free(v);
    }
    return on;
}

/* What to do for the car pack `name`#id the game loads, NULL: nothing. In
 * mode "replace" every car is the prototype's, and nothing is there to take. */
static const Finish *FinishOf(const char *name, u32 id) {
    const char *source = name;
    u32 car = Port_ContentPackSource(name, 0, id, &source), i;

    if (source == NULL || source[0] != PORT_PROTO_PREFIX || Port_ProtoMode() == PORT_PROTO_REPLACE || Unfinished()) {
        return NULL;
    }
    for (i = 0; i < SDL_arraysize(s_finish); i++) {
        if (s_finish[i].car == car) {
            return &s_finish[i];
        }
    }
    return NULL;
}

/* The donor is loaded as an opponent's car is, into a slot of the streaming
 * pool: it goes with the race's other packs, as what it refers to does (the
 * shared packs don't outlive a world, World.c). */
void Port_ProtoCarLoading(DataPack *pack, const char *name, u32 type, u32 id) {
    extern s8 g_bSoundLoadingEnabled;
    const Finish *fin;

    /* the vehicle select loads cars without their sounds; it shows none of this */
    if (type == 0 && pack->portProto && GETP(pack->base) != NULL && g_bSoundLoadingEnabled &&
        (fin = FinishOf(name, id)) != NULL && FileStreaming_LoadDataPack(DONOR_PACKS, 0, fin->donor, 0) < 0) {
        Port_Log("prototype: car %u stays unfinished, no room for the release's car %u", fin->car, fin->donor);
    }
}

/* The donor's car record, NULL if it isn't there. */
static const CarAInfo *DonorInfo(u32 car) {
    s32 slot = FileStreaming_GetPackID(DONOR_PACKS, 0, car);
    DataPack *pack = slot >= 0 ? FileStreaming_InitializeDataPack((u32)slot, 0, 1) : NULL;
    const CarAInfo *ci =
        pack != NULL && GETP(pack->base) != NULL && !pack->portProto ? (const CarAInfo *)DataPack_GetScript(pack, (s32)car) : NULL;

    return ci != NULL && ci->numSlaves >= NUM_SETS && ci->numWheels >= 4 && GETP(ci->slaves) != NULL &&
                   GETP(ci->wheels) != NULL && GETP(ci->engine) != NULL && GETP(ci->stunt) != NULL && GETP(ci->hud) != NULL
               ? ci
               : NULL;
}

/* ---- a car's own lists ------------------------------------------------------ */

#define MAX_TRIGGERS 256
#define MAX_WEAPONS 8
#define MAX_CAMERAS 8
#define CAMERA_SIZE 12              /* an entry of CarACameras.list: CameraSubMode, 4 more */
#define CAMERA_IN_CAR 4

/* A sprite that glows in one colour: AttachInfo and its tracks of one key (ExtractKeys.c). */
typedef struct SizeKey {
    Vector4 size;
    u8 rest[0x10];
} SizeKey;

typedef struct Glow {
    SizeKey size, turn;
    AttachInfo info;
    struct {
        GXColor color;
        u8 rest[8];
    } color;
} Glow;

/* Everything the car gets of its own, kept with its pack. */
typedef struct Parts {
    SlaveTrigger triggers[MAX_TRIGGERS];
    Glow brake;
    f32 inCar[2][8];
    CarASlaveSet sets[NUM_SETS];
    CarASlaveSet weapons[MAX_WEAPONS];
    u8 cameras[2][MAX_CAMERAS * CAMERA_SIZE];
    CarAStuntInfo stunt;
    u32 numTriggers;
} Parts;

/* The bone of the car's that stands where the donor's `bone` does: the same wheel's, else the body's. */
static u16 BoneFor(const CarAInfo *to, const CarAInfo *from, u16 bone) {
    u32 i;

    for (i = 0; bone != 0 && i < 4; i++) {
        if (GETP(from->wheels)[i].bone == bone) {
            return GETP(to->wheels)[i].bone;
        }
    }
    return 0;
}

static SlaveTrigger *Add(Parts *p, SlaveList *list, const SlaveTrigger *t) {
    SlaveTrigger *out;

    if (p->numTriggers == MAX_TRIGGERS) {
        return NULL;
    }
    out = &p->triggers[p->numTriggers++];
    *out = *t;
    if (list->count++ == 0) {
        SETP(list->triggers, out);
    }
    return out;
}

/* A list of the donor's, on the car's wheels. */
static void AddAll(Parts *p, SlaveList *list, const SlaveList *from, const CarAInfo *to, const CarAInfo *donor) {
    u32 i;

    list->count = 0;
    for (i = 0; i < from->count; i++) {
        SlaveTrigger *t = Add(p, list, &GETP(from->triggers)[i]);

        if (t != NULL) {
            t->id = BoneFor(to, donor, t->id);
        }
    }
}

/* The last of that type on that side (a hot rod's first lights are its red eyes). */
static const SlaveTrigger *OneOf(const SlaveList *list, u8 type, int side) {
    u32 i;

    for (i = list->count; i-- > 0;) {
        const SlaveTrigger *t = &GETP(list->triggers)[i];

        if (t->type == type && (side > 0 ? t->pos.x > 0.0f : t->pos.x < 0.0f)) {
            return t;
        }
    }
    return NULL;
}

/* The donor's effect of `type` on that side, moved to the car's spot. */
static void AddAt(Parts *p, SlaveList *list, const SlaveList *from, u8 type, int side, const Spot *at) {
    const SlaveTrigger *t = OneOf(from, type, side);
    SlaveTrigger *out = t != NULL ? Add(p, list, t) : NULL;

    if (out != NULL) {
        out->pos.x = side > 0 ? at->x : -at->x;
        out->pos.y = at->y;
        out->pos.z = at->z;
    }
}

/* Brake lights: the flare of the donor's headlights, red. */
static void Brakes(Parts *p, SlaveList *list, const SlaveList *lights, const Spot *at) {
    const SlaveTrigger *t = OneOf(lights, TRIG_GLOW, 1);
    const AttachInfo *flare = t != NULL ? GETP(t->data) : NULL;
    static const GXColor red = { 255, 24, 12, 255 };
    Glow *g = &p->brake;
    int side;

    if (flare == NULL) {
        return;
    }
    g->info.blend = flare->blend;
    g->info.visual = flare->visual;
    g->info.scaleKeys.count = g->info.scale2Keys.count = g->info.colorKeys.count = 1;
    g->size.size.x = 1.5f;
    SETP(g->info.scaleKeys.keys, &g->size);
    SETP(g->info.scale2Keys.keys, &g->turn);
    g->color.color = red;
    SETP(g->info.colorKeys.keys, &g->color);
    list->count = 0;
    for (side = 1; side >= -1; side -= 2) {
        SlaveTrigger *out = Add(p, list, t);

        if (out != NULL) {
            out->pos.x = side > 0 ? at->x : -at->x;
            out->pos.y = at->y;
            out->pos.z = at->z;
            SETP(out->data, &g->info);
        }
    }
}

static const SlaveList *SetOf(const CarAInfo *ci, u32 i) {
    return &GETP(ci->slaves)[i].list;
}

static void Effects(Parts *p, CarAInfo *ci, const CarAInfo *donor, const Finish *fin) {
    const SlaveList *from;
    SlaveList *list;
    u32 i, k;
    int side;

    for (i = 0; i < NUM_SETS && i < ci->numSlaves; i++) {
        p->sets[i] = GETP(ci->slaves)[i];
    }
    /* always there: its rack where it is, the release's radar blip, headlights */
    from = SetOf(donor, SET_ALWAYS);
    list = &p->sets[SET_ALWAYS].list;
    list->count = 0;
    for (i = 0; i < SetOf(ci, SET_ALWAYS)->count; i++) {
        const SlaveTrigger *t = &GETP(SetOf(ci, SET_ALWAYS)->triggers)[i];

        for (k = 0; t->type == TRIG_RADAR && k < from->count; k++) {
            if (GETP(from->triggers)[k].type == TRIG_RADAR) {
                t = &GETP(from->triggers)[k];
                break;
            }
        }
        Add(p, list, t);
    }
    for (side = 1; side >= -1; side -= 2) {
        AddAt(p, list, from, TRIG_GLOW, side, &fin->light);
    }
    if (fin->brake.x != 0.0f) {
        Brakes(p, &p->sets[SET_BRAKES].list, from, &fin->brake);
    }
    /* nitrous: the flash, a flame at each pipe, a glow at every third, sparks
     * from the first, the two sounds, a trail from each rear wheel */
    from = SetOf(donor, SET_TURBO);
    list = &p->sets[SET_TURBO].list;
    list->count = 0;
    for (i = 0; i < from->count; i++) {
        const SlaveTrigger *t = &GETP(from->triggers)[i];

        if (t->type == TRIG_SOUND || (t->type == TRIG_EVENT && t->pos.x == 0.0f)) {
            Add(p, list, t);
        }
    }
    for (i = 0; i < SDL_arraysize(fin->pipes) && fin->pipes[i].x != 0.0f; i++) {
        for (side = 1; side >= -1; side -= 2) {
            if (i == 0) {
                AddAt(p, list, from, TRIG_EVENT, side, &fin->pipes[i]);
            }
            if (i % 3 == 0) {
                AddAt(p, list, from, TRIG_GLOW, side, &fin->pipes[i]);
            }
            AddAt(p, list, from, TRIG_FLAME, side, &fin->pipes[i]);
        }
    }
    for (i = 0, k = 0; i < from->count && k < 2; i++) {
        const SlaveTrigger *t = &GETP(from->triggers)[i];
        SlaveTrigger *out;

        if (t->type == TRIG_TRAIL && (out = Add(p, list, t)) != NULL) {
            SDL_zero(out->pos);
            out->id = GETP(ci->wheels)[k++].bone;
        }
    }
    /* stunts: the same as every release car's, trails off its own four tyres */
    AddAll(p, &p->sets[SET_SPIN_LEFT].list, SetOf(donor, SET_SPIN_LEFT), ci, donor);
    AddAll(p, &p->sets[SET_SPIN_RIGHT].list, SetOf(donor, SET_SPIN_RIGHT), ci, donor);
    AddAll(p, &p->sets[SET_LANDED].list, SetOf(donor, SET_LANDED), ci, donor);
    AddAll(p, &p->sets[SET_AIR].list, SetOf(donor, SET_AIR), ci, donor);
    SETP(ci->slaves, p->sets);

    if (donor->numSlaveWeapons == ci->numSlaveWeapons && ci->numSlaveWeapons <= MAX_WEAPONS &&
        GETP(donor->slaveWeapons) != NULL) {
        for (i = 0; i < ci->numSlaveWeapons; i++) {
            p->weapons[i] = GETP(donor->slaveWeapons)[i];
            AddAll(p, &p->weapons[i].list, &GETP(donor->slaveWeapons)[i].list, ci, donor);
        }
        SETP(ci->slaveWeapons, p->weapons);
    }
    ci->numPickupSlaves = 0;        /* Jester has one, an empty event */
}

/* The donor's camera modes, the in-car one at this car's height. */
static void Cameras(Parts *p, CarACameras *cams, const CarACameras *from, u32 which, const Finish *fin) {
    u32 i;

    if (from->count == 0 || from->count > MAX_CAMERAS || GETP(from->list) == NULL) {
        return;
    }
    SDL_memcpy(p->cameras[which], GETP(from->list), from->count * CAMERA_SIZE);
    for (i = 0; i < from->count; i++) {
        CameraSubMode *mode = (CameraSubMode *)(p->cameras[which] + i * CAMERA_SIZE);

        if (mode->type == CAMERA_IN_CAR && GETP(mode->params) != NULL) {
            SDL_memcpy(p->inCar[which], GETP(mode->params), 4 * sizeof(f32));
            p->inCar[which][1] = fin->driverY;
            SETP(mode->params, p->inCar[which]);
        }
    }
    cams->count = from->count;
    SETP(cams->list, p->cameras[which]);
}

static void Stats(Parts *p, CarAInfo *ci, const CarAInfo *donor, const Finish *fin) {
    CarAEngine *e = GETP(ci->engine);
    const CarAEngine *de = GETP(donor->engine);
    CarAStuntInfo *s = GETP(ci->stunt);

    e->itemDropImpact = de->itemDropImpact;
    e->maxGrade = 10000.0f;
    e->minEnginePitch = de->minEnginePitch;
    e->soundRpmRange = de->soundRpmRange;
    e->damageScale = fin->ramming;
    if (fin->bodyZ != 0.0f) {
        e->bodyOffset[2] = fin->bodyZ;
    }
    ci->explosionThing = donor->explosionThing;
    ci->numSoundSets = donor->numSoundSets;
    ci->soundSets = donor->soundSets;
    SDL_memcpy(ci->aiScripts, donor->aiScripts, sizeof(ci->aiScripts));
    /* scores, times and messages; how fast it turns over is its own */
    p->stunt = *GETP(donor->stunt);
    p->stunt.pitchRate = s->pitchRate;
    p->stunt.rollRate = s->rollRate;
    p->stunt.spinRate = s->spinRate;
    SETP(ci->stunt, &p->stunt);
}

static void Finished(DataPack *pack, CarAInfo *ci, const Finish *fin) {
    const CarAInfo *donor = DonorInfo(fin->donor);
    CarAEngine *e = GETP(ci->engine);
    Parts *p;

    if (donor == NULL || e == NULL || GETP(ci->stunt) == NULL || GETP(ci->slaves) == NULL || GETP(ci->wheels) == NULL ||
        ci->numSlaves != NUM_SETS || ci->numWheels != 4 || (p = Allocate(sizeof(*p), 0, "")) == NULL) {
        return;
    }
    SDL_zerop(p);
    PortGeometry_Keep(pack, p);
    Effects(p, ci, donor, fin);
    Cameras(p, &e->cameras, &GETP(donor->engine)->cameras, 0, fin);
    Cameras(p, &e->splitCameras, &GETP(donor->engine)->splitCameras, 1, fin);
    Stats(p, ci, donor, fin);
    if (!Port_ProtoDebugHud() && GETP(ci->hud) != NULL) {   /* the debug one has the car's position */
        GETP(ci->hud)->layout1 = GETP(donor->hud)->layout1;
        GETP(ci->hud)->layout2 = GETP(donor->hud)->layout2;
        GETP(ci->hud)->layout4 = GETP(donor->hud)->layout4;
    }
}

/* ---- the shadow ------------------------------------------------------------- */

/* The release's shadow volume (CarAInfo 0x54, Render_DrawShadows) is a list
 * of edges per closed piece, each with the normals of its two faces. The
 * prototype has the same pieces at the same place, but as a plain mesh. The
 * edges are worked out from its triangles: faces turned to agree with their
 * neighbours, then the piece turned to face out by its volume. In the
 * release's data an edge runs v0 to v1 the way the face of normal0 goes round
 * it seen from outside, and both normals point in. */
typedef struct ShadowEdge {
    f32 normal0[3];
    u16 v0, v1;
    f32 normal1[3];
    s32 type;
} ShadowEdge;

#define MAX_PIECE 256       /* triangles; the prototype's have 12 to 44 */
#define SHADOW_FLAG 0x4000

typedef struct Shadow {
    Geometry geom;
    u8 level[0x20];         /* a level is 0x18 bytes, the start of a Geometry */
    f32 distance[4];
} Shadow;

static u32 Weld(f32 (*verts)[3], u32 first, u32 *count, const f32 *p) {
    u32 i;

    for (i = first; i < *count; i++) {
        if (SDL_fabsf(verts[i][0] - p[0]) < 0.002f && SDL_fabsf(verts[i][1] - p[1]) < 0.002f &&
            SDL_fabsf(verts[i][2] - p[2]) < 0.002f) {
            return i;
        }
    }
    verts[*count][0] = p[0];
    verts[*count][1] = p[1];
    verts[*count][2] = p[2];
    return (*count)++;
}

/* How triangle t goes along the edge a-b: 1 a to b, -1 b to a, 0 not at all. */
static int Along(const u16 *t, u16 a, u16 b) {
    int i;

    for (i = 0; i < 3; i++) {
        if (t[i] == a && t[(i + 1) % 3] == b) {
            return 1;
        }
        if (t[i] == b && t[(i + 1) % 3] == a) {
            return -1;
        }
    }
    return 0;
}

static void Flip(u16 *t) {
    u16 v = t[1];

    t[1] = t[2];
    t[2] = v;
}

static void NormalIn(const f32 (*v)[3], const u16 *t, f32 *n) {
    f32 a[3], b[3], len;
    int i;

    for (i = 0; i < 3; i++) {
        a[i] = v[t[1]][i] - v[t[0]][i];
        b[i] = v[t[2]][i] - v[t[0]][i];
    }
    n[0] = a[2] * b[1] - a[1] * b[2];
    n[1] = a[0] * b[2] - a[2] * b[0];
    n[2] = a[1] * b[0] - a[0] * b[1];
    len = SDL_sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    for (i = 0; i < 3 && len > 0.0f; i++) {
        n[i] /= len;
    }
}

/* One piece's edges, out[] with room for 3 a triangle. Pairs of faces only:
 * an edge a hole leaves open would let the shadow run out. */
static u32 PieceEdges(const f32 (*verts)[3], u16 (*tris)[3], u32 n, ShadowEdge *out) {
    static u16 queue[MAX_PIECE];
    static u8 seen[MAX_PIECE], used[MAX_PIECE][3];
    u32 first, head, tail, i, j, k, num = 0;

    SDL_zeroa(seen);
    SDL_zeroa(used);
    for (first = 0; first < n; first++) {
        f32 volume = 0.0f;

        if (seen[first]) {
            continue;
        }
        head = tail = 0;
        queue[tail++] = (u16)first;
        seen[first] = 1;
        while (head < tail) {
            const u16 *t = tris[queue[head++]];

            for (i = 0; i < 3; i++) {
                for (j = 0; j < n; j++) {
                    int way = seen[j] ? 0 : Along(tris[j], t[i], t[(i + 1) % 3]);

                    if (way != 0) {
                        if (way > 0) {
                            Flip(tris[j]);
                        }
                        seen[j] = 1;
                        queue[tail++] = (u16)j;
                    }
                }
            }
        }
        for (i = 0; i < tail; i++) {
            const u16 *t = tris[queue[i]];
            const f32 *o = verts[tris[first][0]];
            f32 a[3], b[3], c[3];

            for (k = 0; k < 3; k++) {
                a[k] = verts[t[0]][k] - o[k];
                b[k] = verts[t[1]][k] - o[k];
                c[k] = verts[t[2]][k] - o[k];
            }
            volume += a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) +
                      a[2] * (b[0] * c[1] - b[1] * c[0]);
        }
        for (i = 0; volume < 0.0f && i < tail; i++) {
            Flip(tris[queue[i]]);
        }
    }
    for (i = 0; i < n; i++) {
        for (k = 0; k < 3; k++) {
            u16 a = tris[i][k], b = tris[i][(k + 1) % 3];
            u32 e;

            for (j = i + 1; !used[i][k] && j < n; j++) {
                for (e = 0; e < 3; e++) {
                    if (!used[j][e] && tris[j][e] == b && tris[j][(e + 1) % 3] == a) {
                        ShadowEdge *edge = &out[num++];

                        edge->v0 = a;
                        edge->v1 = b;
                        NormalIn(verts, tris[i], edge->normal0);
                        NormalIn(verts, tris[j], edge->normal1);
                        edge->type = 0;
                        used[i][k] = used[j][e] = 1;
                        break;
                    }
                }
            }
        }
    }
    return num;
}

void Port_ProtoCarShadow(DataPack *pack, CarAInfo *ci) {
    static u16 tris[MAX_PIECE][3];
    Geometry *hull = GETP(ci->reflectionGeom), *level = hull != NULL && hull->numGroups != 0 ? (Geometry *)GETP(hull->groups) : NULL;
    const GeometryGroup *in = level != NULL ? GETP(level->groups) : NULL;
    const u32 *arrays = in != NULL ? (const u32 *)GETP(level->lodDistances) : NULL;
    const f32 (*pos)[4];
    u32 total = 0, numVerts = 0, numEdges = 0, g, i, k;
    f32 (*verts)[3], far2 = 0.0f, origin2 = 0.0f;
    GeometryGroup *groups;
    ShadowEdge *edges;
    Geometry *lod;
    Shadow *s;

    SETP(ci->reflectionGeom, NULL);     /* as it is, it would be drawn over the car (FixCar) */
    if (arrays == NULL || arrays[0] == 0 || (in->flags & SHADOW_FLAG) ||
        (level->portLayout != PORT_LAYOUT_INDEXED && level->portLayout != PORT_LAYOUT_INDEXED_NOCULL)) {
        return;
    }
    for (g = 0; g < level->numGroups; g++) {
        total += in[g].dlSize <= MAX_PIECE ? in[g].dlSize : 0;
    }
    if (total == 0 || total > 0x5000) {
        return;
    }
    s = Allocate((u32)(sizeof(Shadow) + level->numGroups * sizeof(GeometryGroup) + total * 3 * (sizeof(ShadowEdge) + sizeof(*verts))),
                 0, "");
    if (s == NULL) {
        return;
    }
    PortGeometry_Keep(pack, s);
    SDL_zerop(s);
    groups = (GeometryGroup *)(s + 1);
    edges = (ShadowEdge *)(groups + level->numGroups);
    verts = (f32 (*)[3])(edges + total * 3);
    SDL_memset(groups, 0, level->numGroups * sizeof(GeometryGroup));
    pos = PTR(arrays[0]);
    lod = (Geometry *)s->level;
    for (g = 0; g < level->numGroups; g++) {
        const u16 *list = GETP(in[g].displayList);
        u32 first = numVerts, n = 0, made;

        for (i = 0; list != NULL && in[g].dlSize <= MAX_PIECE && i < in[g].dlSize; i++) {
            for (k = 0; k < 3; k++) {
                tris[n][k] = (u16)Weld(verts, first, &numVerts, pos[list[i * 3 + k]]);
            }
            n += tris[n][0] != tris[n][1] && tris[n][1] != tris[n][2] && tris[n][2] != tris[n][0];
        }
        made = PieceEdges((const f32 (*)[3])verts, tris, n, &edges[numEdges]);
        if (made == 0) {
            continue;
        }
        groups[lod->numGroups].flags = SHADOW_FLAG;
        groups[lod->numGroups].dlSize = made;
        SETP(groups[lod->numGroups].displayList, (void *)&edges[numEdges]);
        lod->numGroups++;
        numEdges += made;
    }
    if (lod->numGroups == 0) {
        return;
    }
    SETP(lod->groups, groups);
    SETP(lod->lodDistances, (f32 *)verts);
    s->geom.numGroups = 1;
    SETP(s->geom.groups, (GeometryGroup *)lod);
    s->distance[0] = 1.0e9f;
    SETP(s->geom.lodDistances, s->distance);
    for (k = 0; k < 3; k++) {
        s->geom.bboxMin[k] = s->geom.bboxMax[k] = verts[0][k];
        for (i = 1; i < numVerts; i++) {
            s->geom.bboxMin[k] = SDL_min(s->geom.bboxMin[k], verts[i][k]);
            s->geom.bboxMax[k] = SDL_max(s->geom.bboxMax[k], verts[i][k]);
        }
        s->geom.center[k] = 0.5f * (s->geom.bboxMin[k] + s->geom.bboxMax[k]);
    }
    for (i = 0; i < numVerts; i++) {
        f32 c = 0.0f, o = 0.0f;

        for (k = 0; k < 3; k++) {
            f32 d = verts[i][k] - s->geom.center[k];

            c += d * d;
            o += verts[i][k] * verts[i][k];
        }
        far2 = SDL_max(far2, c);
        origin2 = SDL_max(origin2, o);
    }
    s->geom.bboxMin[3] = SDL_sqrtf(origin2);
    s->geom.bboxMax[3] = SDL_sqrtf(far2);
    SETP(ci->reflectionGeom, &s->geom);
}

void Port_ProtoCarFinish(DataPack *pack, CarAInfo *ci, const char *name, u32 id) {
    const Finish *fin = FinishOf(name, id);

    if (fin != NULL) {
        Finished(pack, ci, fin);
    }
}
