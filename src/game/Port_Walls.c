/* A level's own walls (Port_LevelPlay.h): posts in a row, joined by a wall of light no car gets through. A row
 * closes a road, a ring makes an arena's edge. Port-only file.
 *
 *   "walls": [{"posts": [[x, y, z], ...], "ring": true, "hold": true, "height": 0, "color": "#ff7a18",
 *              "show": "near", "opens": {"var": 240, "at": 1}, "closes": {"var": 241, "at": 3}}]
 *
 * opens: gone once the world's variable of that id has the value; closes: there only once it has. An arena of the
 * port's own (Port_OwnLevels.c) has its edge through Port_WallHold and Port_WallDraw too.
 *
 * A wall is met from above, as lines on the map: a car's middle stays WALL from them. Which side a car belongs on is
 * where it was the frame before, so one as fast as a wall is thin doesn't slip through; a car put somewhere else (back
 * on the track, by a teleporter) is where it is put, unless the ring holds it. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "ThingManager.h"
#include "World.h"
#include "Port_Cutscene.h"
#include "Port_LevelPlay.h"
#include "Port_OwnLevels.h"
#include "jsonc.h"

extern s32 g_iDeltaTimeMS;

enum { MAX_WALLS = 64, MAX_POSTS = 2048, MAX_FEET = 16384 };
enum { WALL = 7 };                      /* how near a wall a car's middle gets */
enum { BELOW = 12 };                    /* a wall with a height starts this far under its posts */

static struct Wall {
    PortWall w;
    const WorldVariable *opens, *closes;
    f32 opensAt, closesAt;
    f32 there;                          /* 0 gone .. 1: it comes and goes in a moment */
    s32 flash;                          /* ms since the player's car hit it */
    u8 stands;                          /* its feet are known */
} s_wall[MAX_WALLS];
static int s_num;
static f32 s_foot[MAX_FEET];
static int s_numFeet;
static f32 s_post[MAX_POSTS][3];
static int s_numPosts;

/* Where each car was when it was last seen to. */
static struct Was {
    const Thing *thing;
    f32 x, z;
    u32 seen;
} s_was[64];
static u32 s_frame;

static void Feet(struct Wall *wall);

/* ---- reading --------------------------------------------------------------------------------- */

static const WorldVariable *Variable(const World *world, int id) {
    const u32 *slots = GETP(world->variables);
    u32 i;

    for (i = 0; slots != NULL && i < world->numVariables; i++) {
        const WorldVariable *v = Port_HandleToPtr(slots[i]);

        if (v != NULL && v->id == id) {
            return v;
        }
    }
    return NULL;
}

static int Post(const JsonNode *p, f32 *out) {
    int i;

    for (i = 0; i < 3; i++) {
        const JsonNode *n = p != NULL && p->type == JSON_ARRAY ? Json_At(p, i) : NULL;

        if (n == NULL || n->type != JSON_NUMBER || !(SDL_fabs(n->number) < 50000.0)) {
            return 0;
        }
        out[i] = (f32)n->number;
    }
    return 1;
}

void Port_WallsSet(World *world, const JsonNode *walls) {
    const JsonNode *x, *p;

    s_num = s_numPosts = s_numFeet = 0;
    SDL_zeroa(s_wall);
    SDL_zeroa(s_was);
    for (x = world != NULL && walls != NULL && walls->type == JSON_ARRAY ? walls->child : NULL; x != NULL && s_num < MAX_WALLS; x = x->next) {
        struct Wall *w = &s_wall[s_num];
        const char *colour = Json_GetString(x, "color", ""), *show = Json_GetString(x, "show", "near");
        const JsonNode *when;
        int first = s_numPosts;

        p = Json_Get(x, "posts");
        for (p = p != NULL && p->type == JSON_ARRAY ? p->child : NULL; p != NULL && s_numPosts < MAX_POSTS; p = p->next) {
            s_numPosts += Post(p, s_post[s_numPosts]);
        }
        if (s_numPosts - first < 2) {
            Port_Log("level: wall %d has no two posts", s_num);
            s_numPosts = first;
            continue;
        }
        w->w.post = s_post[first];
        w->w.stride = 3;
        w->w.n = s_numPosts - first;
        w->w.ring = Json_GetBool(x, "ring", 0) && w->w.n >= 3;
        w->w.hold = Json_GetBool(x, "hold", 0) && w->w.ring;
        w->w.show = SDL_strcmp(show, "never") == 0 ? 0 : SDL_strcmp(show, "always") == 0 ? 2 : 1;
        w->w.height = SDL_clamp((f32)Json_GetNumber(x, "height", 0.0), 0.0f, 5000.0f);
        w->w.colour = colour[0] == '#' && SDL_strlen(colour) == 7 ? (u32)SDL_strtoul(colour + 1, NULL, 16) << 8 : 0xFF7A1800;
        if ((when = Json_Get(x, "opens")) != NULL) {
            w->opens = Variable(world, (int)Json_GetInt(when, "var", -1));
            w->opensAt = (f32)Json_GetNumber(when, "at", 1.0);
        }
        if ((when = Json_Get(x, "closes")) != NULL) {
            w->closes = Variable(world, (int)Json_GetInt(when, "var", -1));
            w->closesAt = (f32)Json_GetNumber(when, "at", 1.0);
        }
        w->there = w->closes != NULL ? 0.0f : 1.0f;
        s_num++;
    }
    if (s_num > 0) {
        Port_Log("level: %d walls of its own, %d posts", s_num, s_numPosts);
    }
}

int Port_WallsAny(void) {
    return s_num > 0;
}

int Port_WallsAt(int i, PortWall *out) {
    if (i < 0 || i >= s_num) {
        return 0;
    }
    if (!s_wall[i].stands) {
        Feet(&s_wall[i]);
    }
    *out = s_wall[i].w;
    return 1;
}

/* ---- the lines -------------------------------------------------------------------------------- */

static const f32 *At(const PortWall *w, int i) {
    return w->post + (size_t)(i % w->n) * (size_t)w->stride;
}

static int Lines(const PortWall *w) {
    return w->ring ? w->n : w->n - 1;
}

/* Is x, z in the ring? */
static int Within(const PortWall *w, f32 x, f32 z) {
    int i, in = 0;

    for (i = 0; i < w->n; i++) {
        const f32 *a = At(w, i + 1), *b = At(w, i);

        if ((a[2] > z) != (b[2] > z) && x < (b[0] - a[0]) * (z - a[2]) / (b[2] - a[2]) + a[0]) {
            in = !in;
        }
    }
    return in;
}

/* The nearest place of line a-b to x, z: how far along it, 0..1. */
static f32 Along(const f32 *a, const f32 *b, f32 x, f32 z) {
    f32 dx = b[0] - a[0], dz = b[2] - a[2], n = dx * dx + dz * dz;

    return n > 0.0f ? SDL_clamp(((x - a[0]) * dx + (z - a[2]) * dz) / n, 0.0f, 1.0f) : 0.0f;
}

static f32 Side(const f32 *a, const f32 *b, f32 x, f32 z) {
    return (b[0] - a[0]) * (z - a[2]) - (b[2] - a[2]) * (x - a[0]);
}

/* Does the way from x0, z0 to x1, z1 cross line a-b? */
static int Crosses(const f32 *a, const f32 *b, f32 x0, f32 z0, f32 x1, f32 z1) {
    const f32 p[3] = { x0, 0.0f, z0 }, q[3] = { x1, 0.0f, z1 };
    f32 s0 = Side(a, b, x0, z0), s1 = Side(a, b, x1, z1);

    return (s0 > 0.0f) != (s1 > 0.0f) && (Side(p, q, a[0], a[2]) > 0.0f) != (Side(p, q, b[0], b[2]) > 0.0f);
}

/* Is a place as high up as the wall is there? */
static int Reaches(const PortWall *w, const f32 *a, const f32 *b, f32 t, f32 y) {
    f32 foot = a[1] + (b[1] - a[1]) * t;

    return w->height <= 0.0f || (y > foot - BELOW && y < foot + w->height);
}

int Port_WallsBetween(const f32 *a, const f32 *b) {
    int i, k;

    for (i = 0; i < s_num; i++) {
        const PortWall *w = &s_wall[i].w;

        if (s_wall[i].opens != NULL || s_wall[i].closes != NULL) {
            continue;                   /* (it isn't there all along) */
        }
        for (k = 0; k < Lines(w); k++) {
            const f32 *p = At(w, k), *q = At(w, k + 1);

            if (Crosses(p, q, a[0], a[2], b[0], b[2]) && Reaches(w, p, q, Along(p, q, a[0], a[2]), a[1])) {
                return 1;
            }
        }
    }
    return 0;
}

/* ---- the cars ---------------------------------------------------------------------------------- */

/* Off the wall, along nx, nz (unit, away from it): it bounces, and keeps going along it. */
static int Bounce(Thing *t, f32 nx, f32 nz) {
    f32 into = t->vel.x * nx + t->vel.z * nz;

    if (into >= 0.0f) {
        return 0;
    }
    t->vel.x -= nx * into * 1.35f;
    t->vel.z -= nz * into * 1.35f;
    return into < -4.0f;
}

/* A ring that holds: whatever is outside goes back in. */
static int HoldIn(const PortWall *w, Thing *t) {
    f32 best = 1e18f, px = 0.0f, pz = 0.0f, nx, nz, len;
    int i, in = Within(w, t->pos.x, t->pos.z);

    for (i = 0; i < Lines(w); i++) {
        const f32 *a = At(w, i), *b = At(w, i + 1);
        f32 k = Along(a, b, t->pos.x, t->pos.z), x = a[0] + (b[0] - a[0]) * k, z = a[2] + (b[2] - a[2]) * k;
        f32 d = (x - t->pos.x) * (x - t->pos.x) + (z - t->pos.z) * (z - t->pos.z);

        if (d < best) {
            best = d;
            px = x;
            pz = z;
        }
    }
    if (in && best >= (f32)(WALL * WALL)) {
        return 0;
    }
    nx = in ? t->pos.x - px : px - t->pos.x;    /* inwards */
    nz = in ? t->pos.z - pz : pz - t->pos.z;
    len = SDL_sqrtf(nx * nx + nz * nz);
    if (len < 0.001f) {
        return 0;
    }
    t->pos.x = px + nx / len * WALL;
    t->pos.z = pz + nz / len * WALL;
    return Bounce(t, nx / len, nz / len);
}

/* A row, or a ring that is a wall to both its sides: the car stays on the side it was on. */
static int KeepOff(const PortWall *w, Thing *t, f32 wasX, f32 wasZ) {
    int i, turn, hit = 0;

    for (turn = 0; turn < 2; turn++) {          /* (twice: a corner's other wall) */
        for (i = 0; i < Lines(w); i++) {
            const f32 *a = At(w, i), *b = At(w, i + 1);
            f32 k = Along(a, b, t->pos.x, t->pos.z), x = a[0] + (b[0] - a[0]) * k, z = a[2] + (b[2] - a[2]) * k;
            f32 nx = t->pos.x - x, nz = t->pos.z - z, d = SDL_sqrtf(nx * nx + nz * nz);
            int through = Crosses(a, b, wasX, wasZ, t->pos.x, t->pos.z);

            if ((!through && d >= WALL) || !Reaches(w, a, b, k, t->pos.y)) {
                continue;
            }
            if (through || d < 0.01f) {         /* straight off the line, to where it was */
                f32 len = SDL_sqrtf((b[0] - a[0]) * (b[0] - a[0]) + (b[2] - a[2]) * (b[2] - a[2]));
                f32 s = Side(a, b, wasX, wasZ) > 0.0f ? 1.0f : -1.0f;

                if (len < 0.01f) {
                    continue;
                }
                nx = -(b[2] - a[2]) / len * s;
                nz = (b[0] - a[0]) / len * s;
            } else {
                nx /= d;
                nz /= d;
            }
            t->pos.x = x + nx * WALL;
            t->pos.z = z + nz * WALL;
            hit |= Bounce(t, nx, nz);
        }
    }
    return hit;
}

static struct Was *WasAt(const Thing *t) {
    struct Was *w, *oldest = &s_was[0];
    int i;

    for (i = 0; i < (int)SDL_arraysize(s_was); i++) {
        w = &s_was[i];
        if (w->thing == t) {
            return w;
        }
        if (w->seen < oldest->seen) {
            oldest = w;
        }
    }
    oldest->thing = t;
    oldest->seen = 0;
    return oldest;
}

int Port_WallHold(const PortWall *wall, const CarA *mine) {
    extern u8 g_carAVTable[];
    Thing *t;
    int hit = 0;

    for (t = GETP(g_thingManager_DARYL.activeList); t != NULL; t = GETP(t->next)) {
        if ((u8 *)GETP(t->vtable) == g_carAVTable) {
            hit |= HoldIn(wall, t) && mine != NULL && t == &mine->base;
        }
    }
    return hit;
}

/* Gates open and shut, a time that stands still for a cutscene or not. */
void Port_WallsHeartbeat(void) {
    int i, waits;

    if (s_num == 0 || Port_GamePaused()) {
        return;
    }
    waits = Port_CutsceneSettling();        /* (one that shows a gate open has its camera there first) */
    for (i = 0; i < s_num; i++) {
        struct Wall *w = &s_wall[i];
        int there = (w->opens == NULL || w->opens->value < w->opensAt) && (w->closes == NULL || w->closes->value >= w->closesAt);

        if (!waits) {
            w->there = SDL_clamp(w->there + (there ? 1.0f : -1.0f) * (f32)g_iDeltaTimeMS / 600.0f, 0.0f, 1.0f);
        }
        w->flash -= w->flash > 0 ? SDL_min(w->flash, g_iDeltaTimeMS) : 0;
    }
}

void Port_WallsHold(void) {
    extern u8 g_carAVTable[];
    const CarA *mine;
    Thing *t;
    int i;

    if (s_num == 0) {
        return;
    }
    mine = Port_OwnPlayersCar();
    s_frame++;
    for (t = GETP(g_thingManager_DARYL.activeList); t != NULL; t = GETP(t->next)) {
        struct Was *was;
        f32 most, x, z;

        if ((u8 *)GETP(t->vtable) != g_carAVTable) {
            continue;
        }
        was = WasAt(t);
        x = t->pos.x - was->x;
        z = t->pos.z - was->z;
        /* more than it can have driven: put there, not driven */
        most = 25.0f + 3.0f * SDL_sqrtf(t->vel.x * t->vel.x + t->vel.z * t->vel.z) * (f32)SDL_min(g_iDeltaTimeMS, 200) * 0.001f;
        if (was->seen + 1 != s_frame || x * x + z * z > most * most) {
            was->x = t->pos.x;
            was->z = t->pos.z;
        }
        for (i = 0; i < s_num; i++) {
            struct Wall *w = &s_wall[i];

            if (w->there > 0.5f && (w->w.hold ? HoldIn(&w->w, t) : KeepOff(&w->w, t, was->x, was->z)) && mine != NULL && t == &mine->base) {
                w->flash = 400;
            }
        }
        was->x = t->pos.x;
        was->z = t->pos.z;
        was->seen = s_frame;
    }
}

/* ---- what is seen ------------------------------------------------------------------------------- */

/* How many pieces a line of this length is in: it follows the ground, and is brighter near the car. */
static int PiecesOf(const f32 *a, const f32 *b) {
    f32 x = b[0] - a[0], z = b[2] - a[2];

    return SDL_clamp((int)(SDL_sqrtf(x * x + z * z) / 32.0f), 1, 32);
}

void Port_WallPieces(const PortWall *w, void (*piece)(const f32 *a, const f32 *b, void *arg), void *arg) {
    const f32 *foot = w->foot;
    int i, k, m;

    for (i = 0; i < Lines(w); i++) {
        const f32 *a = At(w, i), *b = At(w, i + 1);
        int n = PiecesOf(a, b);
        f32 p[3], q[3];

        for (k = 0; k <= n; k++) {
            for (m = 0; m < 3; m++) {
                p[m] = a[m] + (b[m] - a[m]) * (f32)k / (f32)n;
            }
            p[1] = foot != NULL ? *foot++ : p[1];
            if (k > 0) {
                piece(q, p, arg);
            }
            SDL_memcpy(q, p, sizeof(q));
        }
    }
}

/* The ground along a level's wall, once, the first time it is drawn (the world is all there then). A post on a hill
 * and the next in the valley: the light between them lies on the slope. */
static void Feet(struct Wall *wall) {
    PortWall *w = &wall->w;
    f32 *foot = &s_foot[s_numFeet];
    int i, k, num = 0;

    wall->stands = 1;
    for (i = 0; i < Lines(w); i++) {
        num += PiecesOf(At(w, i), At(w, i + 1)) + 1;
    }
    if (s_numFeet + num > MAX_FEET) {
        return;
    }
    s_numFeet += num;
    for (i = 0; i < Lines(w); i++) {
        const f32 *a = At(w, i), *b = At(w, i + 1);
        int n = PiecesOf(a, b);

        for (k = 0; k <= n; k++) {
            f32 t = (f32)k / (f32)n, y = a[1] + (b[1] - a[1]) * t, hit = 1.0f;
            Vector4 from __attribute__((aligned(16))), to __attribute__((aligned(16)));

            from.x = to.x = a[0] + (b[0] - a[0]) * t;
            from.z = to.z = a[2] + (b[2] - a[2]) * t;
            from.y = y + 30.0f;             /* (not onto a bridge over it) */
            to.y = y - 90.0f;
            from.w = to.w = 0.0f;
            *foot++ = RayHitsTerrain(&from, &to, &hit, NULL) ? from.y + (to.y - from.y) * hit : y;
        }
    }
    w->foot = foot - num;
}

typedef struct Drawing {
    const PortWall *w;
    const f32 *eye;
    f32 bright;
} Drawing;

static void DrawPiece(const f32 *a, const f32 *b, void *arg) {
    const Drawing *d = arg;
    f32 dx = (a[0] + b[0]) * 0.5f - d->eye[0], dz = (a[2] + b[2]) * 0.5f - d->eye[2], away = dx * dx + dz * dz, close;
    f32 p[3] = { a[0], a[1] - 2.0f, a[2] }, q[3] = { b[0], b[1] - 2.0f, b[2] };

    if (away > 2500.0f * 2500.0f) {
        return;
    }
    close = SDL_clamp(1.0f - SDL_sqrtf(away) / 420.0f, d->w->show == 2 ? 0.75f : 0.18f, 1.0f);
    Port_OwnSheet(p, q, 22.0f, d->w->colour, (u32)(255.0f * d->bright * close));
    if (away < 900.0f * 900.0f) {           /* the line it stands on */
        Port_OwnSheet(p, q, 4.0f, d->w->colour, (u32)(255.0f * SDL_min(d->bright * 1.6f, 1.0f) * close));
    }
}

void Port_WallDraw(const PortWall *w, const f32 *eye, f32 bright) {
    Drawing d = { w, eye, bright };

    if (w->show != 0) {
        Port_WallPieces(w, DrawPiece, &d);
    }
}

void Port_WallsDraw(const f32 *eye, int all) {
    int i;

    for (i = 0; i < s_num; i++) {
        f32 there = all ? 1.0f : s_wall[i].there;

        if (!s_wall[i].stands && s_wall[i].w.show != 0) {
            Feet(&s_wall[i]);
        }
        if (there > 0.0f) {
            f32 bright = s_wall[i].flash > 0 ? 0.86f : s_wall[i].w.show == 2 ? 0.6f : 0.43f;

            Port_WallDraw(&s_wall[i].w, eye, bright * there);
        }
    }
}
