/* Scenery of a level's own (Port_Pieces.h). Port-only file.
 *
 * A piece is a thing like the world's own placed objects (Destructible.c), so it is drawn, lit, mirrored and shadowed as they
 * are; its record is made here, from the model's shape at the piece's size. One that breaks falls apart into eighths of its
 * shape, which are knocked about for a few seconds. One that is loose stands still, too, until it is hit; then it flies as a
 * rigid body (PhysicalObject.c) and stands again where it comes to rest.
 *
 * One that is solid is no thing to run into, but part of the ground: its triangles, where it stands, are tested after the
 * world's own collision, with the functions the game has for a world made of triangles (CollisionPoly.c); its worlds hold BSPs.
 * All of a level's are in one tree of boxes. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "Destructible.h"
#include "Gfx.h"
#include "ItemThing.h"
#include "ThingManager.h"
#include "WildCard.h"
#include "World.h"
#include "Port_CarModel.h"
#include "Port_OwnLevels.h"
#include "Port_Shop.h"
#include "Port_Pieces.h"
#include "jsonc.h"

enum { MAX_PIECES = 200, MAX_MODELS = 64, MAX_PICTURES = 16, MAX_SHAPES = 128, MAX_TRIANGLES = 60000, LEAF = 4, MAX_BITS = 64 };
enum { SOLID, BREAKS, LOOSE, LOOK, PICKUP, PAD };
enum { NITRO, REPAIR, BOOST, JUMP, GEARS, GADGET, GIVES };
static const char *const s_gives[GIVES] = { "nitro", "repair", "boost", "jump", "gears", "gadget" };
#define GRAVITY -110.0f                 /* (a car's is 130) */

extern GXTexObj m_gxTexObjArray[];
extern s32 g_iDeltaTimeMS, g_sfxvol;
void GX_TexInvalidate(const void *p, u32 size);
void GX_MeshInvalidate(const void *p, u32 size);

/* ---- the models ----------------------------------------------------------------------------------- */

typedef struct Model {
    char *path;
    SDL_Time time;                  /* of the file */
    u64 size;
    struct CarModel *model;         /* NULL: it can't be used */
    int surface[MAX_PICTURES];      /* of s_surface, -1: none */
    int wanted;                     /* by the level there is now */
} Model;
static Model s_model[MAX_MODELS];

/* A model at a piece's size. */
typedef struct Shape {
    int model;                      /* + 1; 0: free */
    f32 scale;
    Geometry *g;
    Geometry *chunk[8];             /* for one that breaks; NULL: none there, or not made yet */
    f32 at[8][3];                   /* their middles */
    int chunks, wanted;             /* chunks: they are made */
} Shape;
static Shape s_shape[MAX_SHAPES];

static struct {
    const void *px;
    int w, h, uses;
} s_surface[PORT_PIECE_TEXTURES];

static int Surface(const void *px, int w, int h) {
    int i, k = -1;

    for (i = 0; i < PORT_PIECE_TEXTURES; i++) {
        if (s_surface[i].uses == 0) {
            k = k < 0 ? i : k;
        } else if (s_surface[i].w == w && s_surface[i].h == h && SDL_memcmp(s_surface[i].px, px, (size_t)w * (size_t)h * 4) == 0) {
            s_surface[i].uses++;
            return i;
        }
    }
    if (k < 0) {
        Port_Log("scenery: too many different pictures: some of it is drawn without");
        return -1;
    }
    s_surface[k].px = px;
    s_surface[k].w = w;
    s_surface[k].h = h;
    s_surface[k].uses = 1;
    GX_TexInvalidate(px, (u32)w * (u32)h * 4);
    GXInitTexObj(&m_gxTexObjArray[PORT_PIECE_TEXTURE + k], (void *)px, (u16)w, (u16)h, 6, 1, 1, 0);
    return k;
}

static void DropGeometry(Geometry *g) {
    if (g != NULL) {
        u32 size;
        const void *corners = Port_PropModelCorners(g, &size);

        GX_MeshInvalidate(corners, size);
        Port_PropModelLetGo(g);
    }
}

static void DropShape(Shape *s) {
    int i;

    DropGeometry(s->g);
    for (i = 0; i < 8; i++) {
        DropGeometry(s->chunk[i]);
    }
    SDL_zerop(s);
}

/* (Its reader keeps the pictures' pixels, which a texture shared with another model may still be drawn from: they stay.) */
static void DropModel(Model *m) {
    int i;

    for (i = 0; i < MAX_SHAPES; i++) {
        if (s_shape[i].model == (int)(m - s_model) + 1) {
            DropShape(&s_shape[i]);
        }
    }
    for (i = 0; i < MAX_PICTURES; i++) {
        if (m->path != NULL && m->surface[i] >= 0) {
            s_surface[m->surface[i]].uses--;
        }
    }
    SDL_free(m->path);
    SDL_zerop(m);
}

static Model *ModelOf(const char *dir, const char *file) {
    SDL_PathInfo info;
    Model *m = NULL;
    const char *why = NULL;
    char *path = NULL;
    int i, w, h;

    if (file == NULL || SDL_strstr(file, "..") != NULL || file[0] == '/' || file[0] == '\\' || SDL_strchr(file, ':') != NULL ||
        SDL_asprintf(&path, "%s%s%s", dir != NULL ? dir : "", dir != NULL && dir[0] ? "/" : "", file) < 0) {
        Port_Log("scenery: \"%s\" isn't a file of the level's folder", file != NULL ? file : "");
        return NULL;
    }
    if (!SDL_GetPathInfo(path, &info)) {
        Port_Log("scenery: %s isn't there", path);
        SDL_free(path);
        return NULL;
    }
    for (i = 0; i < MAX_MODELS; i++) {
        if (s_model[i].path != NULL && SDL_strcmp(s_model[i].path, path) == 0 && s_model[i].time == info.modify_time && s_model[i].size == info.size) {
            SDL_free(path);
            s_model[i].wanted = 1;
            return s_model[i].model != NULL ? &s_model[i] : NULL;
        }
    }
    for (i = 0; i < MAX_MODELS; i++) {
        if (!s_model[i].wanted && (m == NULL || s_model[i].path == NULL)) {
            m = &s_model[i];
        }
    }
    if (m == NULL) {
        Port_Log("scenery: more than %d different models", (int)MAX_MODELS);
        SDL_free(path);
        return NULL;
    }
    DropModel(m);
    m->path = path;
    m->time = info.modify_time;
    m->size = info.size;
    m->wanted = 1;
    m->model = Port_PropModelOpen(path, &why);
    for (i = 0; i < MAX_PICTURES; i++) {
        const void *px = m->model != NULL && why == NULL && i < Port_PropModelPictures(m->model) ? Port_PropModelPicture(m->model, i, &w, &h) : NULL;

        m->surface[i] = px != NULL ? Surface(px, w, h) : -1;
    }
    if (m->model == NULL || why != NULL) {
        Port_Log("scenery: %s can't be used: %s", path, why != NULL ? why : "out of memory");
        m->model = NULL;
        return NULL;
    }
    return m;
}

static Shape *ShapeOf(Model *m, f32 scale, int breaks) {
    int model = (int)(m - s_model) + 1, i, k;
    u16 texture[32];
    f32 grow[16] = { 0 };
    Shape *s = NULL;

    for (i = 0; i < MAX_SHAPES; i++) {
        if (s_shape[i].model == model && s_shape[i].scale == scale) {
            s = &s_shape[i];
            s->wanted = 1;
            break;
        }
        if (!s_shape[i].wanted && (s == NULL || s_shape[i].model == 0)) {
            s = &s_shape[i];
        }
    }
    if (s == NULL) {
        return NULL;
    }
    for (k = 0; k < (int)SDL_arraysize(texture); k++) {
        texture[k] = k < MAX_PICTURES && m->surface[k] >= 0 ? (u16)(PORT_PIECE_TEXTURE + m->surface[k]) : 0xFFFF;
    }
    grow[0] = grow[5] = grow[10] = scale * PORT_PIECE_METRE;
    grow[15] = 1.0f;
    if (i == MAX_SHAPES) {
        DropShape(s);
        s->model = model;
        s->scale = scale;
        s->wanted = 1;
        s->g = Port_PropModelShape(m->model, grow, texture, -1);
    }
    for (k = 0; k < 8 && breaks && !s->chunks; k++) {
        s->chunk[k] = Port_PropModelChunk(m->model, grow, texture, k, s->at[k]);
    }
    s->chunks |= breaks;
    return s->g != NULL ? s : NULL;
}

/* ---- the pieces ------------------------------------------------------------------------------------- */

typedef struct Piece {
    ThingRecord record;
    DestructibleInfo info __attribute__((aligned(16)));
    OBox box __attribute__((aligned(16)));
    Vector4 pos, home;              /* where it is; where the level has it */
    Quaternion quat, homeQuat;
    const Shape *shape;
    Geometry *g;
    int is, back;
    Thing *thing;
    int gone;                       /* broken, or knocked out of the world */
    int flies;                      /* a loose one was hit */
    s32 falls;                      /* ms until it goes, too: what it stood on did; 0: no */
    s32 wait;                       /* ms since then */
    int gives;                      /* a pickup, a pad: what */
    f32 much;
    s32 after;                      /* ms till a pickup is there again */
    char gadget[48];
    u16 on;                         /* the players whose cars are on this pad: once each time */
    u8 spin;                        /* a pickup's turn: each its own, so that a row of them ripples */
} Piece;
static Piece *s_piece;              /* MAX_PIECES, 16-aligned */
static int s_num;
static World *s_world;

/* The thing is still this piece's: its slot wasn't let go, or let go and taken by another. */
static int Stands(const Piece *p) {
    const Thing *t = p->thing;

    return t != NULL && !(t->flags & (THING_FLAG_RELEASED | THING_FLAG_FREE)) && (t->type == THING_TYPE_DESTRUCTIBLE || t->type == THING_TYPE_PHYSICAL_OBJECT) &&
           GETP(((const Destructible *)t)->record) == &p->record;
}

static void Make(Piece *p) {
    DestructibleParams sp __attribute__((aligned(16)));

    SDL_zero(sp);
    sp.pos = p->pos;
    sp.quat = p->quat;
    SETP(sp.record, &p->record);
    sp.moveType = DESTRUCTIBLE_STATIC;
    p->info.type = p->is == SOLID || p->is >= LOOK ? 4 : 0;
    p->thing = ThingManager_DARYL_CreateThing(THING_TYPE_DESTRUCTIBLE, &sp);
    p->gone = p->flies = 0;
    p->falls = p->wait = 0;
}

/* Where the level has it. */
static void Home(Piece *p) {
    p->pos = p->home;
    p->quat = p->homeQuat;
}

static void LetGo(Piece *p) {
    if (Stands(p)) {
        THING_VFN(p->thing, THING_V_RELEASE, void (*)(void *))(p->thing);
    }
    p->thing = NULL;
}

/* What things are made of in this world, for how a piece bounces and sounds: that of the first breakable object there is. */
static u32 Stuff(const World *world) {
    static SurfaceMaterial own;
    u32 q, i;

    for (q = 0; world != NULL && q < world->numQuads; q++) {
        const QuadContents *c = GETP(GETP(world->quads)[q].contents);

        for (i = 0; c != NULL && i < c->numInstances; i++) {
            const ThingRecord *r = GETP(GETP(c->instances)[i].record);
            const DestructibleInfo *f = r != NULL && !r->isStatic && r->collides ? GETP(r->info) : NULL;

            if (f != NULL && f->takesDamage && GETP(f->material) != NULL) {
                return f->material.h;
            }
        }
    }
    own.friction = 0.7f;
    own.restitution = 0.3f;
    return HND(&own);
}

/* How a piece behaves when it is hit; size: its largest side. */
static void Behave(DestructibleInfo *f, const Geometry *g, OBox *box, f32 size, u32 stuff) {
    SDL_zerop(f);
    f->inertia[0] = f->inertia[1] = f->inertia[2] = 0.35f;
    f->mass = SDL_clamp(size * 1.2f, 3.0f, 60.0f);
    f->gravityScale = GRAVITY;
    f->angDamping = f->mass * 2.0f;
    f->material.h = stuff;
    f->deathTime = -1;              /* (it doesn't go by itself) */
    *box = *(const OBox *)g->bboxMin;
    SETP(f->box, box);
}

static f32 SizeOf(const Geometry *g) {
    return SDL_max(g->bboxMax[0] - g->bboxMin[0], SDL_max(g->bboxMax[1] - g->bboxMin[1], g->bboxMax[2] - g->bboxMin[2]));
}

/* ---- what is left of one that broke ---- */

typedef struct Bit {
    ThingRecord record;
    DestructibleInfo info __attribute__((aligned(16)));
    OBox box __attribute__((aligned(16)));
} Bit;
static Bit s_bit[MAX_BITS] __attribute__((aligned(16)));
static int s_nextBit;
static u32 s_stuff;

static f32 Any(f32 lo, f32 hi) {
    return lo + (hi - lo) * SDL_randf();
}

/* Into the air: with what hit it (vel, at speed `fast`; still: 0), up, and apart from there. */
static void Push(DestructibleParams *sp, const Vector4 *from, const Vector4 *vel, f32 fast) {
    f32 away[3], len;

    away[0] = sp->pos.x - from->x;
    away[1] = sp->pos.y - from->y;
    away[2] = sp->pos.z - from->z;
    len = SDL_max(SDL_sqrtf(away[0] * away[0] + away[1] * away[1] + away[2] * away[2]), 0.1f);
    sp->vel.x = vel->x * Any(0.55f, 1.0f) + away[0] / len * fast * Any(0.15f, 0.4f);
    sp->vel.y = SDL_max(vel->y, 0.0f) * 0.5f + fast * Any(0.12f, 0.36f);
    sp->vel.z = vel->z * Any(0.55f, 1.0f) + away[2] / len * fast * Any(0.15f, 0.4f);
    sp->angVel.x = Any(-9.0f, 9.0f);
    sp->angVel.y = Any(-9.0f, 9.0f);
    sp->angVel.z = Any(-9.0f, 9.0f);
}

static void Break(Piece *p, const Vector4 *from, const Vector4 *vel, f32 fast) {
    Matrix4 mtx __attribute__((aligned(16)));
    int i;

    p->gone = 1;
    p->wait = 0;
    p->thing = NULL;
    QuaternionToSubMatrix(&p->quat, &mtx);
    mtx.v[3] = p->pos;
    for (i = 0; i < 8; i++) {
        DestructibleParams sp __attribute__((aligned(16)));
        Vector4 at __attribute__((aligned(16)));
        Bit *b = &s_bit[s_nextBit];

        if (p->shape->chunk[i] == NULL) {
            continue;
        }
        s_nextBit = (s_nextBit + 1) % MAX_BITS;
        SDL_zerop(b);
        Behave(&b->info, p->shape->chunk[i], &b->box, SizeOf(p->shape->chunk[i]), s_stuff);
        b->info.deathTime = 2500 + (s32)Any(0.0f, 1800.0f);
        SETP(b->record.geometry, p->shape->chunk[i]);
        SETP(b->record.info, &b->info);
        b->record.collides = 1;
        SDL_zero(sp);
        at.x = p->shape->at[i][0];
        at.y = p->shape->at[i][1];
        at.z = p->shape->at[i][2];
        at.w = 1.0f;
        XformVec(&mtx, &at, &sp.pos);
        sp.pos.w = 1.0f;
        sp.quat = p->quat;
        SETP(sp.record, &b->record);
        sp.moveType = DESTRUCTIBLE_PHYSICAL;
        Push(&sp, from, vel, fast);
        ThingManager_DARYL_CreateThing(THING_TYPE_PHYSICAL_OBJECT, &sp);
    }
}

/* (Its thing is gone, or about to be.) */
static void Fly(Piece *p, const Vector4 *from, const Vector4 *vel, f32 fast) {
    DestructibleParams sp __attribute__((aligned(16)));

    SDL_zero(sp);
    sp.pos = p->pos;
    sp.pos.y += 0.3f;
    sp.quat = p->quat;
    SETP(sp.record, &p->record);
    sp.moveType = DESTRUCTIBLE_PHYSICAL;
    Push(&sp, from, vel, fast);
    p->thing = ThingManager_DARYL_CreateThing(THING_TYPE_PHYSICAL_OBJECT, &sp);
    p->flies = 1;
    p->wait = 0;
}

/* What stood on it goes a moment later. */
static void Undermine(const Piece *p) {
    f32 top = p->pos.y + p->box.v[1].y, wide = SDL_max(p->box.v[1].x - p->box.v[0].x, p->box.v[1].z - p->box.v[0].z) * 0.5f;
    int i;

    for (i = 0; i < s_num; i++) {
        Piece *o = &s_piece[i];
        f32 low = o->pos.y + o->box.v[0].y, reach = wide + SDL_max(o->box.v[1].x - o->box.v[0].x, o->box.v[1].z - o->box.v[0].z) * 0.5f, dx = o->pos.x - p->pos.x, dz = o->pos.z - p->pos.z;

        if (o != p && (o->is == BREAKS || o->is == LOOSE) && !o->gone && !o->flies && o->falls == 0 && SDL_fabsf(low - top) < SDL_max(1.0f, wide * 0.15f) &&
            dx * dx + dz * dz < reach * reach * 0.8f) {
            o->falls = 140;
        }
    }
}

static void Go(Piece *p, const Vector4 *from, const Vector4 *vel, f32 fast) {
    Undermine(p);
    if (p->is == LOOSE) {
        Fly(p, from, vel, fast);
    } else {
        Break(p, from, vel, fast);
    }
}

void Port_PiecesBroke(const Destructible *d, const CollisionInfo *hit) {
    static const Vector4 still;
    const Thing *by = hit != NULL ? PTR(CollisionInfo_GetOther((CollisionInfo *)hit, HND(d))) : NULL;
    int i;

    for (i = 0; i < s_num; i++) {
        Piece *p = &s_piece[i];

        if (GETP(d->record) == &p->record && (p->is == BREAKS || p->is == LOOSE) && !p->gone && !p->flies) {
            const Vector4 *vel = by != NULL ? &by->vel : &still;
            f32 fast = SDL_max(SDL_sqrtf(vel->x * vel->x + vel->y * vel->y + vel->z * vel->z), 25.0f);

            Go(p, by != NULL ? &by->pos : hit != NULL ? &hit->pos : &p->pos, vel, fast);
            return;
        }
    }
}

static void Triangles(void);
static void Grounds(void);

void Port_PiecesSet(World *world, const JsonNode *list, const char *dir) {
    static const char *const kinds[] = { "solid", "breaks", "loose", "pickup", "pad", "look" };
    static const int is_[] = { SOLID, BREAKS, LOOSE, PICKUP, PAD, LOOK };
    const JsonNode *x;
    int i, k, n = 0, solid = 0;

    for (i = 0; i < s_num; i++) {
        LetGo(&s_piece[i]);
    }
    if (s_num > 0) {
        ThingManagerList_RemoveReleasedThings(&g_thingManager_DARYL.activeList);
    }
    s_num = 0;
    s_world = world;
    for (i = 0; i < MAX_MODELS; i++) {
        s_model[i].wanted = 0;
    }
    for (i = 0; i < MAX_SHAPES; i++) {
        s_shape[i].wanted = 0;
    }
    if (world != NULL && list != NULL && list->type == JSON_ARRAY && list->child != NULL) {
        if (s_piece == NULL && (s_piece = SDL_aligned_alloc(16, MAX_PIECES * sizeof(*s_piece))) == NULL) {
            return;
        }
        s_stuff = Stuff(world);
        for (x = list->child; x != NULL && s_num < MAX_PIECES; x = x->next, n++) {
            const char *is = Json_GetString(x, "is", "solid");
            const JsonNode *at = Json_Get(x, "pos"), *turn = Json_Get(x, "quat");
            f32 scale = (f32)Json_GetNumber(x, "scale", 1.0), size, draw = (f32)Json_GetNumber(x, "draw", 0.0), q[4] = { 0.0f, 0.0f, 0.0f, 1.0f }, v[3], len;
            Piece *p = &s_piece[s_num];
            Model *m = ModelOf(dir, Json_GetString(x, "model", NULL));
            Shape *s = m != NULL && scale > 0.001f && scale < 1000.0f ? ShapeOf(m, scale, SDL_strcasecmp(is, "breaks") == 0) : NULL;

            if (s == NULL) {
                continue;
            }
            for (k = 0; k < 3; k++) {
                const JsonNode *c = at != NULL && at->type == JSON_ARRAY ? Json_At(at, k) : NULL;

                v[k] = c != NULL && c->type == JSON_NUMBER && SDL_fabs(c->number) < 50000.0 ? (f32)c->number : 0.0f;
            }
            for (k = 0; k < 4 && turn != NULL && turn->type == JSON_ARRAY && turn->count == 4; k++) {
                q[k] = (f32)Json_At(turn, k)->number;
            }
            len = SDL_sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            if (!(len > 0.01f && len < 100.0f)) {
                q[0] = q[1] = q[2] = 0.0f;
                q[3] = len = 1.0f;
            }
            SDL_zerop(p);
            for (k = 0; k < (int)SDL_arraysize(kinds) - 1 && SDL_strcasecmp(is, kinds[k]) != 0; k++) {
            }
            p->is = is_[k];
            p->back = Json_GetBool(x, "back", p->is == PICKUP);
            if (p->is >= PICKUP) {
                const char *gives = Json_GetString(x, "gives", "nitro");

                for (k = 0; k < GIVES - 1 && SDL_strcasecmp(gives, s_gives[k]) != 0; k++) {
                }
                p->gives = k;
                p->much = SDL_clamp((f32)Json_GetNumber(x, "much", k == GEARS ? 1.0 : 100.0), 0.0f, 1000.0f);
                p->after = (s32)(1000.0 * SDL_clamp(Json_GetNumber(x, "after", 10.0), 0.5, 3600.0));
                SDL_strlcpy(p->gadget, Json_GetString(x, "gadget", ""), sizeof(p->gadget));
                p->spin = (u8)(s_num * 20);
            }
            p->g = s->g;
            p->pos.x = v[0];
            p->pos.y = v[1];
            p->pos.z = v[2];
            p->quat.x = q[0] / len;
            p->quat.y = q[1] / len;
            p->quat.z = q[2] / len;
            p->quat.w = q[3] / len;
            p->home = p->pos;
            p->homeQuat = p->quat;
            p->shape = s;
            size = SizeOf(s->g);
            Behave(&p->info, s->g, &p->box, size, s_stuff);
            p->info.takesDamage = 1;            /* (with no health: the first hit is enough) */
            SETP(p->record.geometry, s->g);
            SETP(p->record.info, &p->info);
            p->record.collides = 1;
            p->record.hasDrawDist = 1;
            p->record.drawDist = draw > 0.0f ? draw : SDL_clamp(size * 28.0f, 350.0f, 4000.0f);
            solid += p->is == SOLID;
            s_num++;
        }
        Port_Log("scenery: %d of the level's own, %d of them solid", s_num, solid);
        if (n > s_num) {
            Port_Log("scenery: %d are left out", n - s_num);
        }
    }
    for (i = 0; i < MAX_SHAPES; i++) {
        if (s_shape[i].model != 0 && !s_shape[i].wanted) {
            DropShape(&s_shape[i]);
        }
    }
    for (i = 0; i < MAX_MODELS; i++) {
        if (s_model[i].path != NULL && !s_model[i].wanted) {
            DropModel(&s_model[i]);
        }
    }
    Triangles();
    if (GETP(g_worldData.world) == s_world) {       /* (else once it is in: what is there now is emptied before) */
        Port_PiecesHeartbeat();
    }
}

/* ---- pickups and pads ---- */

/* The sounds they make: a few tones and some air, one after another. */
static struct {
    int kind;                       /* + 1; 0: none */
    f32 loud, t;
} s_note[6];

void Port_PiecesMix(float *out, int n) {
    static u32 seed = 5;
    static f32 low[6];
    f32 volume = SDL_clamp(g_sfxvol / 32767.0f, 0.0f, 1.0f) * 0.32f;
    int i, k;

    for (k = 0; k < (int)SDL_arraysize(s_note); k++) {
        int kind = s_note[k].kind - 1;
        f32 t = s_note[k].t, loud = s_note[k].loud * volume;

        if (kind < 0) {
            continue;
        }
        for (i = 0; i < n; i++, t += 1.0f / 48000.0f) {
            f32 x = 0.0f, air;
            int b;

            seed = seed * 1664525u + 1013904223u;
            air = (f32)(s32)seed * (1.0f / 2147483648.0f);
            if (kind == NITRO || kind == BOOST) {               /* air that rises and rushes off */
                f32 f = 0.04f + 0.30f * SDL_min(t / 0.18f, 1.0f), e = SDL_min(t / 0.03f, 1.0f) * SDL_expf(-t * (kind == BOOST ? 4.5f : 7.0f));

                low[k] += (air - low[k]) * f;
                x = low[k] * 1.6f * e + 0.35f * SDL_sinf(6.2831853f * (180.0f * t + 420.0f * t * t)) * e;
            } else if (kind == JUMP) {                          /* a spring */
                x = 0.9f * SDL_sinf(6.2831853f * (150.0f * t + 520.0f * t * t) + 1.8f * SDL_sinf(6.2831853f * 31.0f * t)) * SDL_expf(-t * 7.0f);
            } else {                                            /* a few notes up */
                static const f32 notes[3][4] = { { 523.3f, 659.3f, 784.0f, 0.0f }, { 1046.5f, 1318.5f, 1568.0f, 2093.0f }, { 392.0f, 587.3f, 784.0f, 0.0f } };
                const f32 *r = notes[kind == REPAIR ? 0 : kind == GEARS ? 1 : 2];

                for (b = 0; b < 4 && r[b] > 0.0f; b++) {
                    f32 at = t - 0.065f * (f32)b;

                    if (at > 0.0f) {
                        x += 0.42f * (SDL_sinf(6.2831853f * r[b] * at) + 0.3f * SDL_sinf(6.2831853f * 2.0f * r[b] * at)) * SDL_expf(-at * 9.0f);
                    }
                }
            }
            out[i * 2] += x * loud;
            out[i * 2 + 1] += x * loud;
        }
        s_note[k].t = t;
        if (t > 1.0f) {
            low[k] = 0.0f;
            s_note[k].kind = 0;
        }
    }
}

static void Sound(int kind, const Vector4 *at) {
    f32 far = SDL_sqrtf(Gfx_GetMinCameraDistSquared((Vector4 *)at)), loud = SDL_clamp(1.0f - far / 450.0f, 0.0f, 1.0f);
    int k;

    for (k = 0; k < (int)SDL_arraysize(s_note) && loud > 0.02f; k++) {
        if (s_note[k].kind == 0) {
            s_note[k].loud = loud * loud;
            s_note[k].t = 0.0f;
            s_note[k].kind = kind + 1;
            return;
        }
    }
}

/* Gives a car what it is good for. 0: it needs none of that. */
static int Give(const Piece *p, CarA *car) {
    Vector4 *v = &car->base.vel;
    s32 max = GETP(GETP(car->vehicleIface)->collider)->maxHealth;
    f32 way[3], along;

    switch (p->gives) {
    case NITRO:
        if (car->turboTime >= 30000 && p->is == PICKUP) {
            return 0;
        }
        car->turboTime = SDL_min(SDL_max(car->turboTime, 0) + (s32)(300.0f * p->much), 30000);
        return 1;
    case REPAIR:
        if ((car->base.health >= max && p->is == PICKUP) || car->base.health <= 0) {
            return 0;
        }
        car->base.health = SDL_min(car->base.health + (s32)((f32)max * p->much / 100.0f), max);
        return 1;
    case BOOST:
        if (p->is == PAD) {                     /* the way it points: away from its front */
            Matrix4 m __attribute__((aligned(16)));

            QuaternionToSubMatrix((Quaternion *)&p->quat, &m);
            way[0] = -m.v[2].x;
            way[1] = -m.v[2].y;
            way[2] = -m.v[2].z;
        } else {
            way[0] = car->base.axis[2].x;
            way[1] = car->base.axis[2].y;
            way[2] = car->base.axis[2].z;
        }
        along = v->x * way[0] + v->y * way[1] + v->z * way[2];
        along = SDL_max(2.6f * p->much - along, 0.0f);
        v->x += way[0] * along;
        v->y += way[1] * along;
        v->z += way[2] * along;
        return 1;
    case JUMP:
        v->y = SDL_max(v->y, 0.0f) + 0.85f * p->much;
        car->base.pos.y += 0.6f;
        return 1;
    case GEARS:
        if (GETP(car->base.player) == NULL || !Player_IsHuman(GETP(car->base.player))) {
            return 0;
        }
        Port_ShopEarn((int)p->much);
        return 1;
    default: {
        ItemRecord *item = Port_OwnItemRecord(p->gadget);
        Thing *rack = ThingManagerList_GetByType(&car->motionState.slaves, THING_TYPE_WILDCARD_RACK);

        if (item == NULL || rack == NULL) {
            return 0;
        }
        if (item->type == ITEM_TYPE_WILDCARD) {
            WildCardRack_Add((WildCardRack *)rack, item, (s16)GETP(item->weapon)->ammo);
        }
        return 1;
    }
    }
}

/* A frame of a pickup or a pad: it turns, and cars that touch it get what it is good for. */
static void Driven(Piece *p) {
    u32 i, wasOn = p->on;
    const f32 *lo = &p->box.v[0].x, *hi = &p->box.v[1].x;

    if (p->is == PICKUP) {
        f32 turn = (f32)((SDL_GetTicks() / 2 + p->spin * 40u) % 3142u) / 1000.0f;
        Quaternion q = { 0.0f, SDL_sinf(turn), 0.0f, SDL_cosf(turn) };

        QuaternionMult(&p->homeQuat, &q, &p->quat);
        p->thing->quat = p->quat;
        p->thing->pos.y = p->home.y + 0.5f * SDL_sinf(turn * 2.0f);
    }
    p->on = 0;
    for (i = 0; i < 16; i++) {
        Player *player = PlayerManager_GetPlayerByIndex((u8)i);
        CarA *car = player != NULL ? GETP(player->vehicle) : NULL;
        Vector4 at __attribute__((aligned(16)));
        Matrix4 m __attribute__((aligned(16)));
        f32 more = p->is == PICKUP ? 6.0f : 1.5f;

        if (car == NULL || (u8 *)GETP(car->base.vtable) != g_carAVTable || car->base.health <= 0) {
            continue;
        }
        QuaternionToSubMatrix(&p->homeQuat, &m);
        m.v[3] = p->home;
        InverseXformVec(&m, &car->base.pos, &at);
        if (at.x < lo[0] - more || at.x > hi[0] + more || at.z < lo[2] - more || at.z > hi[2] + more || at.y < lo[1] - 5.0f || at.y > hi[1] + 6.0f) {
            continue;
        }
        p->on |= (u16)(1u << i);
        if ((wasOn & (1u << i)) || !Give(p, car)) {
            continue;
        }
        Sound(p->gives, &p->home);
        if (p->is == PICKUP) {
            LetGo(p);
            p->gone = 1;
            p->wait = 0;
            return;
        }
    }
}

void Port_PiecesWorld(void) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (s_piece[i].is >= PICKUP && s_piece[i].gives == GADGET) {
            Port_OwnItemWanted(s_piece[i].gadget);
        }
    }
}

void Port_PiecesHeartbeat(void) {
    int i;

    if (s_num == 0 || GETP(g_worldData.world) != s_world) {
        return;
    }
    Grounds();
    for (i = 0; i < s_num; i++) {
        Piece *p = &s_piece[i];

        if (p->gone) {
            p->wait += g_iDeltaTimeMS;
            if (p->back && p->wait > (p->is == PICKUP ? p->after : 15000)) {
                Home(p);
                Make(p);
            }
        } else if (p->flies) {
            int there = Stands(p);

            if (there) {
                const Vector4 *v = &p->thing->vel;

                p->pos = p->thing->pos;
                p->quat = p->thing->quat;
                p->wait = v->x * v->x + v->y * v->y + v->z * v->z < 9.0f ? p->wait + g_iDeltaTimeMS : 0;
            }
            if (p->pos.y < p->home.y - 1500.0f) {       /* out of the world */
                LetGo(p);
                p->flies = 0;
                p->gone = 1;
                p->wait = 0;
            } else if (!there || p->wait > 500) {       /* at rest (the game lets go of one that is stuck) */
                LetGo(p);
                Make(p);
            }
        } else if (!Stands(p)) {
            Make(p);                /* (all things went: the world was emptied) */
        } else if (p->is >= PICKUP) {
            Driven(p);
        } else if (p->falls > 0 && (p->falls -= g_iDeltaTimeMS) <= 0) {
            static const Vector4 down = { 0.0f, -10.0f, 0.0f, 0.0f };

            LetGo(p);
            Go(p, &p->pos, &down, 12.0f);
        }
    }
}

void Port_PiecesRestart(void) {
    int i;

    if (s_num == 0 || GETP(g_worldData.world) != s_world) {
        return;
    }
    for (i = 0; i < s_num; i++) {
        LetGo(&s_piece[i]);
        Home(&s_piece[i]);
        Make(&s_piece[i]);
    }
}

/* ---- running into them --------------------------------------------------------------------------------- */

typedef struct Box {                /* of a node: its triangles from `first`, or two nodes, the second at `next` */
    f32 lo[3], hi[3];
    int first, num, next;
} Box;

static TerrainPoly *s_poly;
static Vector4 *s_corner;
static int s_numPolys;
static Box *s_box;
static int s_numBoxes;
static int s_grounded;              /* what the solid ones are made of is known */

static void Bounds(const TerrainPoly *p, f32 *lo, f32 *hi) {
    int i, k;

    for (i = 0; i < 3; i++) {
        const f32 *v = &GETP(p->verts)[i].x;

        for (k = 0; k < 3; k++) {
            lo[k] = SDL_min(lo[k], v[k]);
            hi[k] = SDL_max(hi[k], v[k]);
        }
    }
}

static int s_axis;

static int SDLCALL Along(const void *a, const void *b) {
    const Vector4 *p = GETP(((const TerrainPoly *)a)->verts), *q = GETP(((const TerrainPoly *)b)->verts);
    f32 x = (&p[0].x)[s_axis] + (&p[1].x)[s_axis] + (&p[2].x)[s_axis], y = (&q[0].x)[s_axis] + (&q[1].x)[s_axis] + (&q[2].x)[s_axis];

    return x < y ? -1 : x > y;
}

static int Tree(int first, int num) {
    int at = s_numBoxes++, i, k;
    Box *b = &s_box[at];

    for (k = 0; k < 3; k++) {
        b->lo[k] = 1e9f;
        b->hi[k] = -1e9f;
    }
    for (i = first; i < first + num; i++) {
        Bounds(&s_poly[i], b->lo, b->hi);
    }
    b->first = first;
    b->num = num;
    b->next = 0;
    if (num > LEAF) {
        s_axis = b->hi[0] - b->lo[0] > b->hi[1] - b->lo[1] ? 0 : 1;
        s_axis = b->hi[2] - b->lo[2] > b->hi[s_axis] - b->lo[s_axis] ? 2 : s_axis;
        SDL_qsort(&s_poly[first], (size_t)num, sizeof(*s_poly), Along);
        b->num = 0;
        Tree(first, num / 2);
        k = Tree(first + num / 2, num - num / 2);
        s_box[at].next = k;
    }
    return at;
}

/* What the ground is made of where a piece stands: it sounds and grips as that does. (The world's collision comes after its
 * level.) */
static u32 GroundAt(const Vector4 *pos) {
    const WorldCollision *grid = GETP(s_world->collision);
    CollisionInfo hit __attribute__((aligned(16)));
    Vector4 from __attribute__((aligned(16))) = *pos, down __attribute__((aligned(16))) = { 0.0f, -60.0f, 0.0f, 0.0f };
    f32 t = 1.0f;
    u32 i;

    from.y += 10.0f;
    if (grid == NULL || GETP(grid->materials) == NULL || GETP(g_worldData.world) != s_world || !RayHitsTerrain_Aux3(&from, &down, &t, &hit)) {
        return 0;
    }
    for (i = 0; i < 64; i++) {
        if (GETP(grid->materials)[i] == hit.material) {
            return i;
        }
    }
    return 0;
}

static void Grounds(void) {
    u32 ground[MAX_PIECES];
    int i, n = s_numPolys;

    if (s_grounded || n == 0 || GETP(s_world->collision) == NULL) {
        return;
    }
    s_grounded = 1;
    s_numPolys = 0;                 /* (not of themselves) */
    for (i = 0; i < s_num; i++) {
        ground[i] = s_piece[i].is == SOLID ? GroundAt(&s_piece[i].pos) : 0;
    }
    s_numPolys = n;
    for (i = 0; i < n; i++) {
        s_poly[i].material = ground[s_poly[i].sweep];
    }
}

static void Triangles(void) {
    int i, k, n = 0;

    s_numPolys = s_numBoxes = s_grounded = 0;
    SDL_aligned_free(s_poly);
    SDL_aligned_free(s_corner);
    SDL_free(s_box);
    s_poly = NULL;
    s_corner = NULL;
    s_box = NULL;
    for (i = 0; i < s_num; i++) {
        n += s_piece[i].is == SOLID ? (int)Port_PropModelTriangles(s_piece[i].g, NULL, 0) : 0;
    }
    if (n == 0) {
        return;
    }
    if (n > MAX_TRIANGLES) {
        Port_Log("scenery: %d triangles to run into, %d at most: the last pieces are only to look at", n, (int)MAX_TRIANGLES);
        n = MAX_TRIANGLES;
    }
    s_poly = SDL_aligned_alloc(16, (size_t)n * sizeof(*s_poly));
    s_corner = SDL_aligned_alloc(16, (size_t)n * 3 * sizeof(*s_corner));
    s_box = SDL_malloc((size_t)n * 2 * sizeof(*s_box));
    if (s_poly == NULL || s_corner == NULL || s_box == NULL) {
        return;
    }
    for (i = 0; i < s_num; i++) {
        const Piece *p = &s_piece[i];
        int num = p->is == SOLID ? (int)Port_PropModelTriangles(p->g, NULL, 0) : 0, room = (n - s_numPolys);
        f32 (*own)[3] = num > 0 && num <= room ? SDL_malloc((size_t)num * 3 * sizeof(*own)) : NULL;
        Matrix4 at __attribute__((aligned(16)));

        if (own == NULL) {
            continue;
        }
        num = (int)Port_PropModelTriangles(p->g, own, num);
        QuaternionToSubMatrix((Quaternion *)&p->quat, &at);
        at.v[3] = p->pos;
        for (k = 0; k < num; k++) {
            TerrainPoly *o = &s_poly[s_numPolys];
            Vector4 *v = &s_corner[s_numPolys * 3], a, b;
            f32 len;
            int c;

            for (c = 0; c < 3; c++) {
                Vector4 in __attribute__((aligned(16)));

                in.x = own[k * 3 + c][0];
                in.y = own[k * 3 + c][1];
                in.z = own[k * 3 + c][2];
                in.w = 1.0f;
                XformVec(&at, &in, &v[c]);
            }
            a.x = v[1].x - v[0].x;
            a.y = v[1].y - v[0].y;
            a.z = v[1].z - v[0].z;
            b.x = v[2].x - v[0].x;
            b.y = v[2].y - v[0].y;
            b.z = v[2].z - v[0].z;
            o->plane.x = a.y * b.z - a.z * b.y;
            o->plane.y = a.z * b.x - a.x * b.z;
            o->plane.z = a.x * b.y - a.y * b.x;
            len = SDL_sqrtf(o->plane.x * o->plane.x + o->plane.y * o->plane.y + o->plane.z * o->plane.z);
            if (len < 1e-5f) {
                continue;           /* (no area) */
            }
            o->plane.x /= len;
            o->plane.y /= len;
            o->plane.z /= len;
            o->plane.w = -(o->plane.x * v[0].x + o->plane.y * v[0].y + o->plane.z * v[0].z);
            /* w: the corner across from the edge that ends here (RayHitsPoly) */
            v[0].w = 1.0f;
            v[1].w = 2.0f;
            v[2].w = 0.0f;
            SETP(o->verts, v);
            o->numVerts = 3;
            o->sweep = (u32)i;      /* (the game's stamp for a query, unused here: which piece it is of) */
            o->material = 0;
            s_numPolys++;
        }
        SDL_free(own);
    }
    if (s_numPolys > 0) {
        Tree(0, s_numPolys);
    }
}

/* The triangles near a box, to see(). */
static void Near(const f32 *lo, const f32 *hi, void (*see)(TerrainPoly *p, void *arg), void *arg) {
    int stack[64], num = 0, i;

    if (s_numPolys == 0 || GETP(g_worldData.world) != s_world) {
        return;
    }
    stack[num++] = 0;
    while (num > 0) {
        const Box *b = &s_box[stack[--num]];

        if (lo[0] > b->hi[0] || lo[1] > b->hi[1] || lo[2] > b->hi[2] || hi[0] < b->lo[0] || hi[1] < b->lo[1] || hi[2] < b->lo[2]) {
            continue;
        }
        if (b->next == 0) {
            for (i = b->first; i < b->first + b->num; i++) {
                see(&s_poly[i], arg);
            }
        } else if (num < 62) {
            stack[num++] = b->next;
            stack[num++] = (int)(b - s_box) + 1;
        }
    }
}

static int s_but = -1;

void Port_PiecesLeaveOut(const f32 *at) {
    f32 best = 60.0f;               /* (as far as it was dragged since the level was last read) */
    int i;

    s_but = -1;
    for (i = 0; at != NULL && i < s_num; i++) {
        const Vector4 *p = &s_piece[i].home;
        f32 far = SDL_fabsf(p->x - at[0]) + SDL_fabsf(p->y - at[1]) + SDL_fabsf(p->z - at[2]);

        if (far < best) {
            best = far;
            s_but = i;
        }
    }
}

typedef struct RayQuery {
    Vector4 *start, *dir;
    f32 t;
    const TerrainPoly *hit;
} RayQuery;

static void SeeRay(TerrainPoly *p, void *arg) {
    RayQuery *q = arg;
    f32 t = RayHitsPoly(q->start, q->dir, p, q->t);

    if (t < q->t && (int)p->sweep != s_but) {
        q->t = t;
        q->hit = p;
    }
}

int Port_PiecesRay(const Vector4 *start, const Vector4 *dir, f32 *t, CollisionInfo *info) {
    RayQuery q = { (Vector4 *)start, (Vector4 *)dir, *t, NULL };
    f32 lo[3], hi[3];
    int k;

    if (s_numPolys == 0) {
        return 0;
    }
    for (k = 0; k < 3; k++) {
        f32 a = (&start->x)[k], b = a + (&dir->x)[k] * *t;

        lo[k] = SDL_min(a, b);
        hi[k] = SDL_max(a, b);
    }
    Near(lo, hi, SeeRay, &q);
    if (q.hit == NULL) {
        return 0;
    }
    *t = q.t;
    if (info != NULL) {
        info->normal = q.hit->plane;
        info->pos.x = start->x + dir->x * q.t;
        info->pos.y = start->y + dir->y * q.t;
        info->pos.z = start->z + dir->z * q.t;
        info->material = GETP(GETP(s_world->collision)->materials)[q.hit->material];
        SDL_zero(info->vel);
    }
    return 1;
}

typedef struct BoxQuery {
    CollisionOBox *box;
    Vector4 *vel;
    f32 t;
    CollisionInfo *info;
    int hit;
} BoxQuery;

static void SeeBox(TerrainPoly *p, void *arg) {
    BoxQuery *q = arg;
    CollisionInfo info __attribute__((aligned(16)));
    f32 t;

    if (q->vel == NULL) {
        q->hit = q->hit || OBoxHitsPolyZeroTime(q->box, p, q->info);
        return;
    }
    /* only from its front: what is behind a face is inside the piece, or past a wall without a back */
    if (Distance_Plane(&p->plane, &q->box->center) < 0.0f) {
        return;
    }
    if (q->info != NULL) {
        info = *q->info;
    }
    t = OOBHitsPoly(q->box, p, q->vel, q->info != NULL ? &info : NULL, q->t);
    if (t < q->t) {
        q->t = t;
        q->hit = 1;
        if (q->info != NULL) {
            *q->info = info;
            q->info->thingA = q->info->thingB = 0;
        }
    }
}

static void Around(const CollisionOBox *box, const Vector4 *vel, f32 t, f32 *lo, f32 *hi) {
    int i, k;

    for (k = 0; k < 3; k++) {
        lo[k] = 1e9f;
        hi[k] = -1e9f;
        for (i = 0; i < 8; i++) {
            f32 v = (&box->corners[i].x)[k], w = vel != NULL ? (&vel->x)[k] * t : 0.0f;

            lo[k] = SDL_min(lo[k], SDL_min(v, v + w));
            hi[k] = SDL_max(hi[k], SDL_max(v, v + w));
        }
    }
}

int Port_PiecesBox(CollisionOBox *box, Vector4 *vel, f32 *t, CollisionInfo *info) {
    BoxQuery q = { box, vel, *t, info, 0 };
    f32 lo[3], hi[3];

    if (s_numPolys == 0) {
        return 0;
    }
    Around(box, vel, *t, lo, hi);
    Near(lo, hi, SeeBox, &q);
    *t = q.t;
    return q.hit;
}

int Port_PiecesTouch(CollisionOBox *box, CollisionInfo *info) {
    BoxQuery q = { box, NULL, 0.0f, info, 0 };
    f32 lo[3], hi[3];

    if (s_numPolys == 0) {
        return 0;
    }
    Around(box, NULL, 0.0f, lo, hi);
    Near(lo, hi, SeeBox, &q);
    return q.hit;
}
