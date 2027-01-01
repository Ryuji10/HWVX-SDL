/* port: lamps where it is dark. The cars' own light the road ahead and, red, the ground behind; the world's lamps,
 * windows and signs have a glow round them. By day none of it shows, but in a tunnel, by night (Port_Daylight.c), in a
 * storm and in the Underworld it comes on by itself.
 *
 * A beam is a picture thrown on the world: what stands in it is drawn once more, its own texture times the beam's
 * picture and its fading with the distance, and added to what is there (Port_RenderLit, Render_Geometry_.c). So it
 * falls on every wall, kerb and car as it would, at any distance between the corners, whatever the world's own light
 * is painted on them.
 *
 * Where the game's cars have their lamps painted is written down (Port_LightsCars.inc); another's are found from its
 * model, once for each: where its front and its back are at lamp height.
 *
 * Only for the eye: nothing here is read by the game. The Graphics menu's "Car Lights" turns it off. */
#include <SDL3/SDL.h>
#include <math.h>
#include "common.h"
#include "World.h"
#include "CarA.h"
#include "ThingManager.h"
#include "Destructible.h"
#include "Gfx.h"
#include "gx.h"
#include "port.h"
#include "Port_Sky.h"
#include "Port_Rims.h"
#include "Port_Toppers.h"
#include "Port_Skins.h"
#include "Port_CarModel.h"
#include "Port_Stage.h"
#include "Port_Daylight.h"

#undef far                      /* (windows.h defines both, as nothing) */
#undef near

extern f32 g_identity[4][4];
extern u8 g_CurrentViews;
void Render_Geometry(Geometry *geom, f32 *m);
void Render_StateBlendMode(u32 mode);
void Render_SetTextureHandle(u16 id);
void Gfx_SetWorldMatrix(f32 (*matrix)[4]);
GfxWindow *GetRenderWindow(void);
s32 Gfx_GetRenderWindowIndex(void);
int Port_ViewerOn(void);

enum { MAX_CARS = 24, SHOWN = 8, MAX_MODELS = 80 };

#define AHEAD 480.0f            /* how far the lamps reach */
#define BEHIND 80.0f
#define SEEN 1500.0f            /* farther cars' lamps aren't drawn, */
#define THROWN 850.0f           /* nor these' light on the ground */

/* Where a model has its lamps, on the bone its body hangs on: [which, two a side][right, left]. */
typedef struct Places {
    const void *model;
    u32 bone;
    f32 front[2][2][3], back[2][2][3];
    f32 mid[2][3];                  /* between the first two, front and back: where the light comes from */
    int numFront, numBack, known;
} Places;

static const struct {
    const char *car;
    f32 front[2][3], back[2][3];
} s_cars[] = {
#include "Port_LightsCars.inc"
};

typedef struct Lit {            /* a car's */
    const CarA *car;
    f32 dark, on, brake;        /* 0..1 */
    u32 tick;
    u64 seen;                   /* the last frame it was in the game */
} Lit;

static Places s_places[MAX_MODELS];
static int s_numPlaces;
static Lit s_lit[MAX_CARS];
static u64 s_frame;
static int s_window;

enum { MAX_BONES = 64 };

/* A place on a bone, in the space the bones are in; and the other way. */
static void OnBone(const f32 *m, const f32 *p, f32 *out) {
    int k;

    for (k = 0; k < 3; k++) {
        out[k] = p[0] * m[k] + p[1] * m[4 + k] + p[2] * m[8 + k] + m[12 + k];
    }
}

static void ToBone(const f32 *m, const f32 *p, f32 *out) {
    f32 d[3] = { p[0] - m[12], p[1] - m[13], p[2] - m[14] };
    int k;

    for (k = 0; k < 3; k++) {
        const f32 *axis = &m[k * 4];
        f32 len = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];

        out[k] = (d[0] * axis[0] + d[1] * axis[1] + d[2] * axis[2]) / (len > 1e-6f ? len : 1.0f);
    }
}

typedef struct PCBuffer {
    PTR32(u8) pos;
} PCBuffer;

/* put(point, arg) for every corner of the car but its wheels', as the model stands. */
static void EachCorner(const CarA *car, const f32 *bones, void (*put)(const f32 *p, f32 *arg), f32 *arg) {
    MotionAnim *model = GETP(car->motionState.model);
    const CarAInfo *info = GETP(car->vehicleIface);
    u32 i, g, k, w;

    for (i = 0; i < model->numRigid; i++) {
        const MotionPart *part = &GETP(model->rigid)[i];
        const Geometry *geom = GETP(part->geom), *lod = geom != NULL ? (const Geometry *)GETP(geom->groups) : NULL;
        const PCBuffer *vb = lod != NULL ? (const PCBuffer *)GETP(lod->lodDistances) : NULL;

        for (w = 0; w < info->numWheels && GETP(info->wheels)[w].bone != part->mtxIndex; w++) {
        }
        if (w < info->numWheels || part->mtxIndex >= MAX_BONES || vb == NULL || (lod->portLayout != PORT_LAYOUT_INDEXED && lod->portLayout != PORT_LAYOUT_INDEXED_NOCULL)) {
            continue;
        }
        for (g = 0; g < lod->numGroups; g++) {
            const GeometryGroup *grp = &GETP(lod->groups)[g];
            const u16 *ix = (const u16 *)GETP(grp->displayList);

            for (k = 0; ix != NULL && k < grp->dlSize * 3; k++) {
                f32 p[3];

                OnBone(&bones[part->mtxIndex * 16], (const f32 *)(GETP(vb->pos) + ix[k] * 16), p);
                put(p, arg);
            }
        }
    }
}

static void Size(const f32 *p, f32 *box) {
    int k;

    for (k = 0; k < 3; k++) {
        box[k] = p[k] < box[k] ? p[k] : box[k];
        box[3 + k] = p[k] > box[3 + k] ? p[k] : box[3 + k];
    }
}

/* The farthest ahead (a[6] 1) or behind (-1) near the place wanted, a[0] and a[1]: a[2] the distance found. */
static void Tip(const f32 *p, f32 *a) {
    f32 dx = fabsf(p[0]) - a[0], dy = p[1] - a[1], far = p[2] * a[6] - (fabsf(dx) * a[4] + fabsf(dy) * a[5]);

    if (far > a[2]) {
        a[2] = far;
        a[3] = p[2];
    }
}

/* The bone the body is on: the largest part's that is no wheel. */
static u32 BodyBone(const CarA *car) {
    MotionAnim *model = GETP(car->motionState.model);
    const CarAInfo *info = GETP(car->vehicleIface);
    u32 i, g, w, most = 0, bone = 0;

    for (i = 0; i < model->numRigid; i++) {
        const MotionPart *part = &GETP(model->rigid)[i];
        const Geometry *geom = GETP(part->geom), *lod = geom != NULL ? (const Geometry *)GETP(geom->groups) : NULL;
        u32 n = 0;

        for (w = 0; w < info->numWheels && GETP(info->wheels)[w].bone != part->mtxIndex; w++) {
        }
        if (w < info->numWheels || part->mtxIndex >= MAX_BONES || lod == NULL) {
            continue;
        }
        for (g = 0; g < lod->numGroups; g++) {
            n += GETP(lod->groups)[g].dlSize;
        }
        if (n > most) {
            most = n;
            bone = part->mtxIndex;
        }
    }
    return bone;
}

/* The model at rest: each bone's matrix (as Port_ModelExport.c has it). 0: it has none. */
static int Stand(MotionAnim *model, f32 *bones) {
    static AnimNode pose[MAX_BONES] __attribute__((aligned(16)));
    CreatureSkeleton *skel = model != NULL ? GETP(model->skeleton) : NULL;

    if (skel == NULL || skel->numBones == 0 || skel->numBones > MAX_BONES) {
        return 0;
    }
    SDL_memcpy(pose, GETP(skel->nodes), skel->numBones * sizeof(*pose));
    if (GETP(model->keys) != NULL) {
        Gfx_AnimExtractKeyFrame(GETP(model->keys), 0.0f, pose, (s32)skel->numBones);
    }
    Gfx_AnimTraverseHeirarchyToMatrices(pose, skel->numBones, bones);
    return 1;
}

/* Its lamps, front and back, the two of the left side (the same one twice: one), and how many each. 0: it has no shape. */
static int LampsOf(const CarA *car, const f32 *bones, f32 at[2][2][3], int *num) {
    const char *name = Port_CarFolderName(GETP(car->vehicleIface));
    f32 box[6] = { 1e9f, 1e9f, 1e9f, -1e9f, -1e9f, -1e9f };
    int i, end;

    for (i = 0; i < (int)SDL_arraysize(s_cars) && (name == NULL || SDL_strcmp(s_cars[i].car, name) != 0); i++) {
    }
    for (end = 0; end < 2; end++) {
        num[end] = Port_CarModelLamps(GETP(car->vehicleIface), end, at[end]);
        if (num[end] != 0) {
            num[end] = SDL_max(num[end], 0);            /* (a model of its own says where, or that it has none) */
        } else if (i < (int)SDL_arraysize(s_cars) && !Port_CarModelIs(GETP(car->vehicleIface))) {
            SDL_memcpy(at[end], end == 0 ? s_cars[i].front : s_cars[i].back, sizeof(at[end]));
            num[end] = 2;
        } else {
            f32 way = end == 0 ? 1.0f : -1.0f, a[7];

            if (box[0] > box[3]) {
                EachCorner(car, bones, Size, box);
            }
            if (box[0] > box[3]) {
                return 0;
            }
            a[0] = 0.70f * SDL_min(-box[0], box[3]);
            a[1] = box[1] + (end == 0 ? 0.42f : 0.52f) * (box[4] - box[1]);
            a[2] = -1e9f;
            a[3] = 0.0f;
            a[4] = a[5] = 0.55f;
            a[6] = way;
            EachCorner(car, bones, Tip, a);
            at[end][0][0] = a[0];
            at[end][0][1] = a[1];
            at[end][0][2] = a[2] > -1e8f ? a[3] : way * 0.5f * (box[5] - box[2]);
            num[end] = 1;
        }
        if (num[end] == 1) {
            SDL_memcpy(at[end][1], at[end][0], sizeof(at[end][1]));
        } else if (num[end] == 2 && SDL_memcmp(at[end][0], at[end][1], sizeof(at[end][0])) == 0) {
            num[end] = 1;
        }
    }
    return 1;
}

int Port_LightsPlaces(const struct CarAInfo *ci, f32 at[2][2][3], int *num) {
    static f32 bones[MAX_BONES * 16] __attribute__((aligned(16)));
    const CarA *car = Port_StageCar(ci, NULL);

    num[0] = num[1] = 0;
    return car != NULL && Stand(GETP(car->motionState.model), bones) && LampsOf(car, bones, at, num);
}

static const Places *PlacesOf(const CarA *car) {
    static f32 bones[MAX_BONES * 16] __attribute__((aligned(16)));
    MotionAnim *model = GETP(car->motionState.model);
    f32 at[2][2][3];
    int num[2], i, j, end, side;
    Places *p;

    for (i = 0; i < s_numPlaces; i++) {
        if (s_places[i].model == model) {
            return s_places[i].known ? &s_places[i] : NULL;
        }
    }
    if (s_numPlaces == MAX_MODELS) {
        s_numPlaces = 0;
    }
    p = &s_places[s_numPlaces++];
    SDL_zerop(p);
    p->model = model;
    if (!Stand(model, bones)) {
        return NULL;
    }
    p->bone = BodyBone(car);
    if (!LampsOf(car, bones, at, num)) {
        return NULL;
    }
    for (end = 0; end < 2; end++) {
        f32 mid[3] = { 0.0f, 0.0f, 0.0f };

        if (num[end] == 0) {
            continue;
        }
        mid[1] = at[end][0][1] + (end == 0 ? 1.0f : 2.2f);
        mid[2] = at[end][0][2] + (end == 0 ? -4.0f : 7.0f);
        for (j = 0; j < 2; j++) {
            for (side = 0; side < 2; side++) {
                f32 q[3] = { side == 0 ? -at[end][j][0] : at[end][j][0], at[end][j][1], at[end][j][2] + (end == 0 ? 0.35f : -0.35f) };

                ToBone(&bones[p->bone * 16], q, end == 0 ? p->front[j][side] : p->back[j][side]);
            }
        }
        ToBone(&bones[p->bone * 16], mid, p->mid[end]);
    }
    p->numFront = num[0];
    p->numBack = num[1];
    p->known = 1;
    return p;
}

void Port_LightsForget(void) {
    s_numPlaces = 0;
    SDL_zeroa(s_lit);
}

static void At(const CarA *car, const Places *p, const f32 *place, f32 *out) {
    const Matrix4 *bones = GETP(car->motionState.animMatrices);

    if (bones != NULL) {
        OnBone((const f32 *)&bones[p->bone], place, out);
    } else {
        out[0] = car->base.pos.x, out[1] = car->base.pos.y, out[2] = car->base.pos.z;
    }
}

/* The cars there are, and their lamps a little nearer to what the dark asks for: once a frame. */
static void Watch(void) {
    static u64 last;
    u64 now = SDL_GetTicks();
    f32 dt = SDL_min((now - last) * 0.001f, 0.1f);
    Thing *thing;
    int i, spare;

    last = now;
    s_frame++;
    for (thing = GETP(g_thingManager_DARYL.activeList); thing != NULL; thing = GETP(thing->next)) {
        CarA *car = (CarA *)thing;
        Lit *l = NULL;
        Player *player;
        f32 brake = 0.0f, want;

        if (thing->type != THING_TYPE_CAR || (thing->flags & (THING_FLAG_RELEASED | THING_FLAG_HIDDEN))) {
            continue;
        }
        for (i = 0, spare = -1; i < MAX_CARS && l == NULL; i++) {
            if (s_lit[i].car == car && s_lit[i].seen + 1 >= s_frame) {
                l = &s_lit[i];
            } else if (spare < 0 && s_lit[i].seen + 1 < s_frame) {
                spare = i;
            }
        }
        if (l == NULL) {
            if (spare < 0) {
                continue;
            }
            l = &s_lit[spare];
            SDL_zerop(l);
            l->car = car;
            l->tick = (u32)spare;
            l->dark = Port_SkyDark(&car->base.pos.x);
            l->on = l->dark > 0.4f;
        }
        l->seen = s_frame;
        if (++l->tick % 12 == 0) {
            l->dark = Port_SkyDark(&car->base.pos.x);
        }
        /* (on at dusk, off at daybreak, and not to and fro between) */
        want = car->base.health > 0 && l->dark > (l->on > 0.5f ? 0.25f : 0.45f) ? 1.0f : 0.0f;     /* (a wreck has none) */
        l->on += SDL_clamp(want - l->on, -dt * 2.5f, dt * 4.0f);
        player = GETP(car->base.player);
        if (player != NULL) {
            brake = car->rpm < -1.0f ? 0.0f : player->brake / 255.0f;
        }
        l->brake += (brake - l->brake) * SDL_min(dt * 14.0f, 1.0f);
    }
}

/* ---- beams --------------------------------------------------------------------------- */

typedef struct Aim {
    LitBeam beam;
    f32 from[3], dir[3];
    f32 reach, lo[3], hi[3];
    f32 side[5][3];             /* its four sides and its start: inwards */
} Aim;

static f32 Dot(const f32 *a, const f32 *b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* from: the lamp; dir, side, up: which way it points (unit vectors); wide, high: tangents of half its spread. */
static void Point(Aim *a, const f32 *from, const f32 *dir, const f32 *side, const f32 *up, f32 wide, f32 high, f32 reach) {
    f32 far = SDL_max(wide, high) * reach * 0.8f;
    int k;

    for (k = 0; k < 3; k++) {
        a->beam.across[0][k] = 0.5f * side[k] / wide + 0.5f * dir[k];
        a->beam.across[1][k] = -0.5f * up[k] / high + 0.5f * dir[k];
        a->beam.across[2][k] = dir[k];
        a->beam.along[0][k] = dir[k] / reach;
        a->beam.along[1][k] = a->beam.along[2][k] = 0.0f;
        a->from[k] = from[k];
        a->dir[k] = dir[k];
        a->side[0][k] = wide * dir[k] - side[k];
        a->side[1][k] = wide * dir[k] + side[k];
        a->side[2][k] = high * dir[k] - up[k];
        a->side[3][k] = high * dir[k] + up[k];
        a->side[4][k] = dir[k];
        a->lo[k] = SDL_min(from[k], from[k] + dir[k] * reach) - far * (k == 1 ? 0.5f : 1.0f);
        a->hi[k] = SDL_max(from[k], from[k] + dir[k] * reach) + far * (k == 1 ? 0.5f : 1.0f);
    }
    a->reach = reach;
    for (k = 0; k < 3; k++) {
        a->beam.across[k][3] = -Dot(a->beam.across[k], from);
        a->beam.along[k][3] = 0.0f;
    }
    a->beam.along[0][3] = -Dot(dir, from) / reach;
    a->beam.along[1][3] = 0.5f;
}

static int Outside(const Aim *a, const f32 *lo, const f32 *hi) {
    int i, k;

    for (k = 0; k < 3; k++) {
        if (lo[k] > a->hi[k] || hi[k] < a->lo[k]) {
            return 1;
        }
    }
    for (i = 0; i < 5; i++) {       /* all of it on the outer side of one of the beam's own sides, or behind the lamp */
        const f32 *n = a->side[i];
        f32 most = 0.0f;

        for (k = 0; k < 3; k++) {
            most += n[k] * ((n[k] > 0.0f ? hi[k] : lo[k]) - a->from[k]);
        }
        if (most < 0.0f) {
            return 1;
        }
    }
    return 0;
}

static int BallOutside(const Aim *a, const f32 *at, f32 r) {
    f32 lo[3] = { at[0] - r, at[1] - r, at[2] - r }, hi[3] = { at[0] + r, at[1] + r, at[2] + r };

    return Outside(a, lo, hi);
}

static void OnWorld(const Aim *a) {
    World *world = GETP(g_worldData.world);
    Matrix4 mtx __attribute__((aligned(16)));
    u32 i, j;

    for (i = 0; i < world->numQuads; i++) {
        WorldQuad *quad = &GETP(world->quads)[i];
        QuadContents *c = GETP(quad->contents);

        if (!quad->loaded || GETP(quad->geoms) == NULL || (!quad->visible && GETP(quad->bsp) != NULL)) {
            continue;
        }
        for (j = 0; j < quad->numGeoms; j++) {
            Geometry *geom = GETP(GETP(quad->geoms)[j].geom);

            if (geom != NULL && !Port_DaylightHides(geom) && geom->bboxMax[3] < 4000.0f && !Outside(a, geom->bboxMin, geom->bboxMax)) {
                Render_Geometry(geom, &g_identity[0][0]);
            }
        }
        for (j = 0; c != NULL && j < c->numInstances; j++) {
            QuadInstance *inst = &GETP(c->instances)[j];
            ThingRecord *model = GETP(inst->record);

            if (!THINGRECORD_IS_STATIC(model) || model->noDraw != 0 || GETP(model->geometry) == NULL ||
                BallOutside(a, &inst->pos.x, inst->radius)) {
                continue;
            }
            QuaternionToSubMatrix(&inst->quat, &mtx);
            mtx.v[0].w = mtx.v[1].w = mtx.v[2].w = 0.0f;
            mtx.v[3] = inst->pos;
            mtx.v[3].w = 1.0f;
            Render_Geometry(GETP(model->geometry), (f32 *)&mtx);
        }
    }
}

static void OnThings(const Aim *a, const CarA *but) {
    Matrix4 mtx __attribute__((aligned(16)));
    Thing *thing;
    u32 i;

    for (thing = GETP(g_thingManager_DARYL.activeList); thing != NULL; thing = GETP(thing->next)) {
        if ((thing->type != THING_TYPE_CAR && thing->type != THING_TYPE_DESTRUCTIBLE && thing->type != THING_TYPE_PHYSICAL_OBJECT) ||
            (const void *)thing == (const void *)but || (thing->flags & (THING_FLAG_RELEASED | THING_FLAG_HIDDEN)) ||
            BallOutside(a, &thing->pos.x, thing->radius)) {
            continue;
        }
        if (thing->type == THING_TYPE_CAR) {
            CarA *car = (CarA *)thing;
            Matrix4 *bones = GETP(car->motionState.animMatrices);
            MotionAnim *model = GETP(car->motionState.model);
            Geometry *topper;

            Port_SkinCarBegin(car);
            for (i = 0; bones != NULL && model != NULL && i < model->numRigid; i++) {
                MotionPart *part = &GETP(model->rigid)[i];
                Geometry *drawn = Port_RimPart(i, GETP(part->geom));

                if (drawn != NULL) {
                    Render_Geometry(drawn, (f32 *)&bones[part->mtxIndex]);
                }
            }
            for (i = 0; bones != NULL && Port_TopperPiece((int)i, bones, &topper, &mtx); i++) {
                Render_Geometry(topper, (f32 *)&mtx);
            }
            Port_SkinCarEnd();
        } else {
            ThingRecord *record = GETP(((Destructible *)thing)->record);

            if (record == NULL || record->noDraw != 0 || GETP(record->geometry) == NULL) {
                continue;
            }
            QuaternionToSubMatrix(&thing->quat, &mtx);
            mtx.v[0].w = mtx.v[1].w = mtx.v[2].w = 0.0f;
            mtx.v[3] = thing->pos;
            mtx.v[3].w = 1.0f;
            Render_Geometry(GETP(record->geometry), (f32 *)&mtx);
        }
    }
}

static void Throw(Aim *a, const f32 *rgb, f32 much, f32 sheen, const CarA *but) {
    int k;

    for (k = 0; k < 3; k++) {
        (&a->beam.sheen.r)[k] = (u8)SDL_clamp(rgb[k] * sheen * 255.0f, 0.0f, 255.0f);
        (&a->beam.color.r)[k] = (u8)SDL_clamp(rgb[k] * much * 255.0f, 0.0f, 255.0f);
    }
    a->beam.color.a = a->beam.sheen.a = 255;
    Port_RenderLit(&a->beam);
    OnWorld(a);
    OnThings(a, but);
    Port_SkySnowLit(a->lo, a->hi);
    Port_RenderLit(NULL);
}

/* The nearest cars with their lamps on, nearest first. */
static int Nearest(const f32 *eye, const Lit *out[SHOWN], f32 dist[SHOWN]) {
    int i, k, n = 0;

    for (i = 0; i < MAX_CARS; i++) {
        const Lit *l = &s_lit[i];
        f32 d[3], far;

        if (l->car == NULL || l->seen != s_frame || l->on < 0.02f) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            d[k] = (&l->car->base.pos.x)[k] - eye[k];
        }
        far = Dot(d, d);
        if (far > SEEN * SEEN) {
            continue;
        }
        for (k = n; k > 0 && dist[k - 1] > far; k--) {
            if (k < SHOWN) {
                dist[k] = dist[k - 1];
                out[k] = out[k - 1];
            }
        }
        if (k < SHOWN) {
            dist[k] = far;
            out[k] = l;
            n = SDL_min(n + 1, SHOWN);
        }
    }
    return n;
}

void Port_LightsCast(void) {
    static const f32 white[3] = { 1.0f, 0.94f, 0.80f }, red[3] = { 1.0f, 0.05f, 0.03f };
    const GfxWindow *win = GetRenderWindow();
    const Lit *near[SHOWN];
    f32 dist[SHOWN];
    int window = SDL_clamp(Gfx_GetRenderWindowIndex(), 0, 4), i, k, n;
    f32 thrown = g_CurrentViews > 1 ? THROWN * 0.5f : THROWN;     /* (a split screen draws it all again and again) */
    u32 lamps;

    if (!Port_LightsSetting() || GETP(g_worldData.world) == NULL) {
        return;
    }
    Port_SkyLamps(&lamps);
    if (window <= s_window) {
        Watch();
    }
    s_window = window;
    n = Nearest(&win->cameraPos.x, near, dist);
    for (i = 0; i < n; i++) {
        const CarA *car = near[i]->car;
        const Places *p = PlacesOf(car);
        const f32 *side = &car->base.axis[0].x, *up = &car->base.axis[1].x, *ahead = &car->base.axis[2].x;
        f32 from[3], dir[3], over[3], len, on;
        Aim a;

        if (p == NULL || dist[i] > thrown * thrown) {
            continue;
        }
        on = near[i]->on * SDL_min((thrown - sqrtf(dist[i])) / (0.3f * thrown), 1.0f) * (i == 0 ? 1.0f : 0.7f);
        if (p->numFront == 0) {
            goto back;
        }
        At(car, p, p->mid[0], from);
        for (k = 0; k < 3; k++) {
            dir[k] = ahead[k] - up[k] * 0.07f;
        }
        len = sqrtf(Dot(dir, dir));
        for (k = 0; k < 3; k++) {
            dir[k] /= len;
        }
        for (k = 0; k < 3; k++) {
            over[k] = up[k] - dir[k] * Dot(up, dir);
        }
        Point(&a, from, dir, side, over, 0.90f, 0.42f, AHEAD);
        Throw(&a, white, 0.94f * on, 0.21f * on, car);
    back:
        if (p->numBack != 0 && dist[i] < 300.0f * 300.0f) {
            At(car, p, p->mid[1], from);
            for (k = 0; k < 3; k++) {
                dir[k] = -ahead[k] - up[k] * 0.38f;
            }
            len = sqrtf(Dot(dir, dir));
            for (k = 0; k < 3; k++) {
                dir[k] /= len;
            }
            for (k = 0; k < 3; k++) {
                over[k] = up[k] - dir[k] * Dot(up, dir);
            }
            Point(&a, from, dir, side, over, 1.10f, 0.80f, BEHIND);
            Throw(&a, red, (0.22f + 0.26f * near[i]->brake) * on, (0.04f + 0.06f * near[i]->brake) * on, car);
        }
    }
}

/* ---- glows ------------------------------------------------------------------------------ */

enum { MOST = 700 };

static struct {
    f32 pos[MOST * 4][4];
    f32 uv[MOST * 4][2];
    u32 clr[MOST * 4];
    u16 idx[MOST * 6];
    int n, ready;
} q;

static void Glow(const GfxWindow *win, const f32 *at, f32 size, const f32 *rgb, f32 much) {
    static const s8 corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    u8 c[4];
    int i, k, v = q.n * 4;

    if (q.n == MOST || much < 0.004f) {
        return;
    }
    q.n++;
    for (k = 0; k < 3; k++) {
        c[k] = (u8)SDL_clamp(rgb[k] * much * 255.0f, 0.0f, 255.0f);
    }
    c[3] = 255;
    for (i = 0; i < 4; i++) {
        for (k = 0; k < 3; k++) {
            q.pos[v + i][k] = at[k] + ((&win->cameraAt.x)[k] * corner[i][0] + (&win->cameraUp.x)[k] * corner[i][1]) * size;
        }
        q.uv[v + i][0] = 0.5f + 0.5f * corner[i][0];
        q.uv[v + i][1] = 0.5f + 0.5f * corner[i][1];
        SDL_memcpy(&q.clr[v + i], c, 4);
    }
}

/* How strong a lamp that points towards dir looks from the eye. */
static f32 Facing(const f32 *at, const f32 *dir, const f32 *eye) {
    f32 d[3] = { eye[0] - at[0], eye[1] - at[1], eye[2] - at[2] }, len = sqrtf(Dot(d, d)), c = len > 0.01f ? Dot(d, dir) / len : 0.0f;

    return c <= 0.0f ? 0.0f : c * (0.35f + 0.65f * c * c * c);
}

static void Ready(void) {
    static const u8 of[6] = { 0, 1, 2, 0, 2, 3 };
    int i, k;

    q.n = 0;
    for (i = 0; !q.ready && i < MOST; i++) {
        for (k = 0; k < 6; k++) {
            q.idx[i * 6 + k] = (u16)(i * 4 + of[k]);
        }
    }
    q.ready = 1;
}

/* wide: how large they are, 1 as in the game. */
static void CarGlows(const GfxWindow *win, const CarA *car, const Places *p, f32 on, f32 brake, f32 wide) {
    static const f32 white[3] = { 1.0f, 0.95f, 0.84f }, red[3] = { 1.0f, 0.10f, 0.06f };
    const f32 *ahead = &car->base.axis[2].x, *eye = &win->cameraPos.x;
    f32 back[3] = { -ahead[0], -ahead[1], -ahead[2] }, at[3], see;
    int side, j;

    for (side = 0; side < 2; side++) {
        for (j = 0; j < p->numFront; j++) {
            At(car, p, p->front[j][side], at);
            see = Facing(at, ahead, eye) * on * (j == 0 ? 1.0f : 0.6f);
            Glow(win, at, 5.0f * wide, white, 0.40f * see);
            Glow(win, at, 1.3f * wide, white, 0.95f * see);
        }
        for (j = 0; j < p->numBack; j++) {
            At(car, p, p->back[j][side], at);
            see = Facing(at, back, eye) * on * (j == 0 ? 1.0f : 0.8f);
            Glow(win, at, (2.6f + 1.6f * brake) * wide, red, (0.30f + 0.45f * brake) * see);
            Glow(win, at, (0.9f + 0.3f * brake) * wide, red, (0.60f + 0.40f * brake) * see);
        }
    }
}

/* All of them drawn. */
static void Flush(void) {
    if (q.n > 0) {
        GXPortMesh mesh;

        SDL_zero(mesh);
        mesh.pos = (const u8 *)q.pos;
        mesh.uv = (const u8 *)q.uv;
        mesh.clr = (const u8 *)q.clr;
        mesh.posStride = 16;
        mesh.uvStride = 8;
        mesh.clrStride = 4;
        g_state.worldIsIdentity = 0;    /* (the sprites drawn before leave the camera's own) */
        Gfx_SetWorldMatrix(NULL);
        Render_StateBlendMode(2);
        Render_SetTextureHandle(Port_SkyPicture(PORT_PIC_HALO));
        GX_PortDrawIndexed(&mesh, GX_TRIANGLES, q.idx, (u32)q.n * 6, GX_PORT_USE_CLR | GX_PORT_USE_UV | GX_PORT_NOCULL);
    }
}

static struct {
    const CarA *car;
    f32 brake;
} s_stage;                          /* in no race (Port_Stage.h): this frame's */

void Port_LightsStage(const CarA *car, f32 brake) {
    s_stage.car = car;
    s_stage.brake = brake;
}

void Port_LightsGlow(void) {
    const GfxWindow *win = GetRenderWindow();
    const f32 *eye = &win->cameraPos.x;
    const SkyLamp *lamps;
    const Lit *near[SHOWN];
    f32 dist[SHOWN];
    f32 dark, far;
    u32 num, i;
    int n, k;

    Ready();
    if (GETP(g_worldData.world) == NULL) {
        const Places *p = s_stage.car != NULL ? PlacesOf(s_stage.car) : NULL;

        if (p != NULL) {
            CarGlows(win, s_stage.car, p, 1.0f, s_stage.brake, 0.6f);
            Flush();
        }
        s_stage.car = NULL;
        return;
    }
    lamps = Port_SkyLamps(&num);
    dark = Port_LightsSetting() ? Port_SkyGlow() : 0.0f;
    for (i = 0; dark > 0.01f && i < num; i++) {
        const SkyLamp *l = &lamps[i];
        f32 d[3] = { l->pos[0] - eye[0], l->pos[1] - eye[1], l->pos[2] - eye[2] }, rgb[3], size;

        far = sqrtf(Dot(d, d));
        if (far > 1900.0f || Dot(d, &win->cameraRight.x) < 0.0f) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            rgb[k] = l->rgb[k] / 255.0f;
        }
        size = SDL_clamp(l->reach * 0.20f, 9.0f, 34.0f);
        far = SDL_clamp((1900.0f - far) / 700.0f, 0.0f, 1.0f) * SDL_clamp((far - size) / (2.0f * size), 0.0f, 1.0f) * dark;
        Glow(win, l->pos, size, rgb, 0.20f * far);
        Glow(win, l->pos, size * 0.30f, rgb, 0.30f * far);
    }
    lamps = Port_SkyMine(&num);
    for (i = 0; i < num; i++) {
        const SkyLamp *l = &lamps[i];
        f32 d[3] = { l->pos[0] - eye[0], l->pos[1] - eye[1], l->pos[2] - eye[2] }, rgb[3], size = SDL_clamp(l->reach * 0.16f, 6.0f, 60.0f);

        far = sqrtf(Dot(d, d));
        if (l->own < 2 || far > 2600.0f || Dot(d, &win->cameraRight.x) < 0.0f) {
            continue;
        }
        for (k = 0; k < 3; k++) {
            rgb[k] = SDL_min(l->rgb[k] / 255.0f, 1.5f);
        }
        far = SDL_clamp((2600.0f - far) / 800.0f, 0.0f, 1.0f) * SDL_clamp((far - size * 0.5f) / (1.5f * size), 0.0f, 1.0f);
        Glow(win, l->pos, size, rgb, 0.40f * far);
        Glow(win, l->pos, size * 0.28f, rgb, 0.65f * far);
    }
    n = Port_LightsSetting() ? Nearest(eye, near, dist) : 0;
    for (i = 0; i < (u32)n; i++) {
        const CarA *car = near[i]->car;
        const Places *p = PlacesOf(car);

        if (p != NULL) {
            CarGlows(win, car, p, near[i]->on, near[i]->brake, 1.0f);
        }
    }
    Flush();
}
