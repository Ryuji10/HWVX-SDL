/* Cutscenes of a level made in the editor (Port_Cutscene.h). Port-only file.
 *
 *   "cutscenes": [{"name": "intro", "start": true, "when": {"var": 240, "at": 1}, "then": {"var": 241, "set": 1},
 *                  "waits": true, "freeze": false, "again": false, "bars": true, "back": "cut",
 *                  "shots": [{"seconds": 4, "in": "cut", "text": "...",
 *                             "views": [{"eye": [x, y, z], "look": [x, y, z], "fov": 60}, ...], "car": 0,
 *                             "rides": 0,
 *                             "orbit": {"at": [x, y, z], "radius": 40, "height": 12, "from": 180, "turn": 90, "fov": 60}}]}]
 *
 * A shot is one of three. views: the camera at one, or on a smooth way from the first through each to the last; with
 * `car` it looks at that car all along (the number of its start in the world), wherever the views look. rides: on a
 * car, its first view's eye and look being places as the car sees them: x to its right, y up, z ahead. orbit: about a
 * car or a place, `from` degrees (about a car 0 is behind it, 180 before it) `turn` further by the end.
 *
 * in: how it comes: "cut", "glide" from the shot before it (or from the driver's view), "fade" through black. back: the
 * same for the way back to the driver.
 *
 * It plays as the level starts, or as a variable of the world gets to a value; then it can set one, for the triggers to
 * go on from. What is on the screen makes room for it, and no clock runs. With freeze (as a rule for one in the middle of
 * a level) time stands still: cars, smoke, all of it, and it goes on after as fast as it was. Without, the cars are held
 * by their brakes, and with waits (as a rule for one at the start) the level's triggers wait, so that an intro box comes
 * after it. The A button leaves it, asked twice. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "Gfx.h"
#include "ThingManager.h"
#include "World.h"
#include "Port_Cutscene.h"
#include "Port_Online.h"
#include "jsonc.h"

#undef near
#undef far

extern s32 g_iDeltaTimeMS;

enum { MAX_SCENES = 16, MAX_SHOTS = 128, MAX_VIEWS = 512 };
enum { CUT, GLIDE, FADE };
enum { GLIDE_MS = 1100, FADE_MS = 350, BAR_MS = 350 };

typedef struct View {
    f32 eye[3], look[3], fov;
} View;

typedef struct Shot {
    s32 ms;
    u8 in;
    s16 car, rides;                         /* numbers of the world's starts, -1: none */
    int first, num;                         /* its views */
    u8 orbits;
    s16 around;                             /* -1: `at` */
    f32 at[3], radius, height, from, turn, fov;
    char text[200];
} Shot;

static struct Scene {
    char name[48];
    u8 start, waits, freeze, again, bars, back;
    const WorldVariable *when;
    f32 whenAt;
    WorldVariable *then;
    f32 thenSet;
    int first, num;                         /* its shots */
    u8 armed;                               /* `when` hasn't been so since it played */
} s_scene[MAX_SCENES];
static int s_numScenes;
static Shot s_shot[MAX_SHOTS];
static int s_numShots;
static View s_view[MAX_VIEWS];
static int s_numViews;
static World *s_world;
static int s_frozen;                        /* time stands still for one */
static char s_id[64], s_seen[64];           /* the level; the last one whose beginning was seen */

static struct {
    int scene;                              /* -1: none plays */
    int shot;                               /* of s_shot */
    s32 ms;                                 /* since it came */
    View now, was;                          /* its view; the one it glides from */
    int wasKnown;
    s32 back;                               /* ms left of the glide or the fade back to the driver */
    u8 backBy, backFrozen;                  /* time stands still until it is */
    s32 held;                               /* ms the cars are held yet: the start of a level takes hold of them itself */
    f32 bars;                               /* 0 away .. 1 there */
    s32 asked;                              /* ms left to press again */
    f32 heading;                            /* of the car a shot turns about, as it began */
    f32 axes[3][3];                         /* a riding camera's car as it carries it: it shakes less */
    int axesKnown;
    int preview, only;                      /* the editor's: no car, no sound; only this shot */
    int oneFrame;                           /* the game had its camera placed once: what to glide from is known */
} s = { .scene = -1 };

/* ---- reading ---------------------------------------------------------------------------------- */

static int Triple(const JsonNode *p, f32 *out) {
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

static u8 How(const JsonNode *n, const char *key) {
    const char *h = Json_GetString(n, key, "cut");

    return SDL_strcmp(h, "glide") == 0 ? GLIDE : SDL_strcmp(h, "fade") == 0 ? FADE : CUT;
}

static f32 Between(const JsonNode *n, const char *key, f32 usual, f32 least, f32 most) {
    f32 v = (f32)Json_GetNumber(n, key, usual);

    return v >= least && v <= most ? v : v > most ? most : v < least ? least : usual;
}

static WorldVariable *Variable(const World *world, const JsonNode *n) {
    long long id = Json_GetInt(n, "var", -1);
    const u32 *slots = GETP(world->variables);
    u32 i;

    for (i = 0; slots != NULL && i < world->numVariables; i++) {
        WorldVariable *v = Port_HandleToPtr(slots[i]);

        if (v != NULL && v->id == id) {
            return v;
        }
    }
    return NULL;
}

static int ReadShot(const World *world, const JsonNode *x, Shot *shot) {
    const JsonNode *views = Json_Get(x, "views"), *orbit = Json_Get(x, "orbit"), *v;
    long long cars = world->numTileCars;

#define CAR(node, key) ((s16)(Json_GetInt(node, key, -1) >= 0 && Json_GetInt(node, key, -1) < cars ? Json_GetInt(node, key, -1) : -1))
    SDL_zerop(shot);
    shot->ms = (s32)(Between(x, "seconds", 4.0f, 0.2f, 120.0f) * 1000.0f);
    shot->in = How(x, "in");
    shot->car = CAR(x, "car");
    shot->rides = CAR(x, "rides");
    SDL_strlcpy(shot->text, Json_GetString(x, "text", ""), sizeof(shot->text));
    shot->first = s_numViews;
    for (v = views != NULL && views->type == JSON_ARRAY ? views->child : NULL; v != NULL && s_numViews < MAX_VIEWS; v = v->next) {
        View *w = &s_view[s_numViews];

        if (Triple(Json_Get(v, "eye"), w->eye) && Triple(Json_Get(v, "look"), w->look)) {
            w->fov = Between(v, "fov", 60.0f, 8.0f, 120.0f);
            s_numViews++;
        }
    }
    shot->num = s_numViews - shot->first;
    if (orbit != NULL && orbit->type == JSON_OBJECT) {
        shot->orbits = 1;
        shot->around = CAR(orbit, "car");
        if (shot->around < 0 && !Triple(Json_Get(orbit, "at"), shot->at)) {
            return 0;
        }
        shot->radius = Between(orbit, "radius", 30.0f, 1.0f, 5000.0f);
        shot->height = Between(orbit, "height", 10.0f, -2000.0f, 5000.0f);
        shot->from = Between(orbit, "from", 0.0f, -3600.0f, 3600.0f);
        shot->turn = Between(orbit, "turn", 90.0f, -3600.0f, 3600.0f);
        shot->fov = Between(orbit, "fov", 60.0f, 8.0f, 120.0f);
        return 1;
    }
#undef CAR
    return shot->num > 0;
}

static void ReadScene(World *world, const JsonNode *x) {
    struct Scene *c = &s_scene[s_numScenes];
    const JsonNode *shots = Json_Get(x, "shots"), *v;

    SDL_zerop(c);
    SDL_strlcpy(c->name, Json_GetString(x, "name", "?"), sizeof(c->name));
    c->start = (u8)Json_GetBool(x, "start", 0);
    c->waits = (u8)Json_GetBool(x, "waits", c->start);
    c->freeze = (u8)Json_GetBool(x, "freeze", !c->start);
    c->again = (u8)Json_GetBool(x, "again", 0);
    c->bars = (u8)Json_GetBool(x, "bars", 1);
    c->back = How(x, "back");
    if ((v = Json_Get(x, "when")) != NULL) {
        c->when = Variable(world, v);
        c->whenAt = (f32)Json_GetNumber(v, "at", 1.0);
    }
    if ((v = Json_Get(x, "then")) != NULL) {
        c->then = Variable(world, v);
        c->thenSet = (f32)Json_GetNumber(v, "set", 1.0);
    }
    c->armed = 1;
    c->first = s_numShots;
    for (v = shots != NULL && shots->type == JSON_ARRAY ? shots->child : NULL; v != NULL && s_numShots < MAX_SHOTS; v = v->next) {
        s_numShots += ReadShot(world, v, &s_shot[s_numShots]);
    }
    c->num = s_numShots - c->first;
    if (c->num == 0) {
        Port_Log("level: cutscene %s has no shot", c->name);
    }
    s_numScenes++;
}

/* Time stands still, or goes on. Again every frame: a pause menu that closes lets it go. */
static void Freeze(int on) {
    extern u8 g_bFreezeWorld;

    if (on || s_frozen) {
        g_bFreezeWorld = (u8)(on || Port_OnlineHolding());
        Port_SoundHold(on);
    }
    s_frozen = on;
}

void Port_CutscenesSet(World *world, const JsonNode *doc, const char *id) {
    const JsonNode *list = Json_Get(doc, "cutscenes"), *x;

    s_numScenes = s_numShots = s_numViews = 0;
    SDL_zero(s);
    s.scene = -1;
    Freeze(0);
    s_world = world;
    if (world == NULL || list == NULL || list->type != JSON_ARRAY) {
        return;
    }
    SDL_strlcpy(s_id, id != NULL ? id : "", sizeof(s_id));
    for (x = list->child; x != NULL && s_numScenes < MAX_SCENES; x = x->next) {
        ReadScene(world, x);
    }
    if (s_numScenes > 0) {
        Port_Log("level: %d cutscenes, %d shots", s_numScenes, s_numShots);
    }
}

/* ---- where the camera is ------------------------------------------------------------------------ */

static const TileCar *TileOf(int car) {
    return s_world != NULL && car >= 0 && (u32)car < s_world->numTileCars && GETP(s_world->tileCars) != NULL ? &GETP(s_world->tileCars)[car] : NULL;
}

/* A car's axes and place; before it is there (and in the editor) as it will stand at its start. */
static int CarAt(int car, Matrix4 *m) {
    const TileCar *t = TileOf(car);
    CarA *c = t != NULL && !s.preview ? GETP(t->car) : NULL;

    if (t == NULL) {
        return 0;
    }
    if (c != NULL && !(c->base.flags & THING_FLAG_FREE)) {
        *m = *THING_MTX(&c->base);
        m->v[3].x = c->base.pos.x;
        m->v[3].y = c->base.pos.y;
        m->v[3].z = c->base.pos.z;
        return 1;
    }
    SetOrientation(m, t->rotY, t->rotX, t->rotZ);
    m->v[3] = t->pos;
    m->v[3].y += 3.0f;                      /* (a start is on the ground, a car's middle isn't) */
    return 1;
}

/* p: to its right, up, ahead (the game's x axis is to the left of who looks along z). */
static void On(const Matrix4 *m, const f32 *p, f32 *out) {
    int k;

    for (k = 0; k < 3; k++) {
        out[k] = (&m->v[3].x)[k] - (&m->v[0].x)[k] * p[0] + (&m->v[1].x)[k] * p[1] + (&m->v[2].x)[k] * p[2];
    }
}

static f32 Smooth(f32 t) {
    t = SDL_clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static f32 Far(const f32 *a, const f32 *b) {
    f32 x = a[0] - b[0], y = a[1] - b[1], z = a[2] - b[2];

    return SDL_sqrtf(x * x + y * y + z * z);
}

/* The curve through p1 (t 0) and p2 (t 1), as p0 and p3 bend it. */
static f32 Curve(f32 p0, f32 p1, f32 p2, f32 p3, f32 t) {
    return 0.5f * (2.0f * p1 + (p2 - p0) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t * t + (3.0f * p1 - p0 - 3.0f * p2 + p3) * t * t * t);
}

/* Along a shot's views: u 0..1 of its time. Every stretch takes as long as it is far to go or to turn. */
static void Along(const Shot *shot, f32 u, View *out) {
    const View *v = &s_view[shot->first];
    f32 all = 0.0f, gone = 0.0f, at = Smooth(u), step = 0.0f, t = 0.0f;
    int i, k, n = shot->num;

#define STRETCH(i) (Far(v[i].eye, v[(i) + 1].eye) + 0.35f * Far(v[i].look, v[(i) + 1].look) + 0.5f * SDL_fabsf(v[i].fov - v[(i) + 1].fov) + 0.01f)
    for (i = 0; i + 1 < n; i++) {
        all += STRETCH(i);
    }
    for (i = 0; i + 1 < n; i++) {
        step = STRETCH(i);
        if (gone + step >= at * all || i + 2 == n) {
            t = SDL_clamp((at * all - gone) / step, 0.0f, 1.0f);
            break;
        }
        gone += step;
    }
#undef STRETCH
    if (n < 2) {
        *out = v[0];
        return;
    }
    {
        const View *p0 = &v[i > 0 ? i - 1 : 0], *p1 = &v[i], *p2 = &v[i + 1], *p3 = &v[i + 2 < n ? i + 2 : n - 1];

        for (k = 0; k < 3; k++) {
            out->eye[k] = Curve(p0->eye[k], p1->eye[k], p2->eye[k], p3->eye[k], t);
            out->look[k] = Curve(p0->look[k], p1->look[k], p2->look[k], p3->look[k], t);
        }
        out->fov = p1->fov + (p2->fov - p1->fov) * t;
    }
}

/* Not into a wall: nearer to what it looks at instead. */
static void Clear(View *v) {
    Vector4 a __attribute__((aligned(16))), b __attribute__((aligned(16)));
    f32 t = 1.0f;
    int k;

    a.x = v->look[0];
    a.y = v->look[1];
    a.z = v->look[2];
    b.x = v->eye[0];
    b.y = v->eye[1];
    b.z = v->eye[2];
    a.w = b.w = 0.0f;
    if (RayHitsTerrain(&a, &b, &t, NULL) && t > 0.02f && t < 1.0f) {
        t = SDL_max(t - 1.5f / SDL_max(Far(v->look, v->eye), 1.0f), t * 0.6f);
        for (k = 0; k < 3; k++) {
            v->eye[k] = v->look[k] + (v->eye[k] - v->look[k]) * t;
        }
    }
}

static f32 Heading(const Matrix4 *m) {
    return SDL_atan2f(m->v[2].x, m->v[2].z);
}

static void Look(const Shot *shot, s32 ms, f32 dt, View *out) {
    f32 u = shot->ms > 0 ? SDL_clamp((f32)ms / (f32)shot->ms, 0.0f, 1.0f) : 1.0f;
    static const f32 above[3] = { 0.0f, 2.0f, 0.0f };
    Matrix4 m;
    int k;

    SDL_zerop(out);
    out->fov = 60.0f;
    if (shot->orbits) {
        f32 mid[3], a = 0.0f;

        SDL_memcpy(mid, shot->at, sizeof(mid));
        if (CarAt(shot->around, &m)) {
            On(&m, above, mid);
            if (ms == 0) {
                s.heading = Heading(&m);
            }
            a = s.heading + SDL_PI_F;       /* (0 is behind it) */
        }
        a += (shot->from + shot->turn * u) * (SDL_PI_F / 180.0f);
        SDL_memcpy(out->look, mid, sizeof(mid));
        out->eye[0] = mid[0] + SDL_sinf(a) * shot->radius;
        out->eye[1] = mid[1] + shot->height;
        out->eye[2] = mid[2] + SDL_cosf(a) * shot->radius;
        out->fov = shot->fov;
        Clear(out);
        return;
    }
    if (shot->rides >= 0 && CarAt(shot->rides, &m)) {
        /* (a car shakes more than one wants to see) */
        f32 by = s.axesKnown && ms > 0 ? 1.0f - SDL_expf(-dt * 10.0f) : 1.0f;
        View v;
        int a;

        for (a = 0; a < 3; a++) {
            for (k = 0; k < 3; k++) {
                s.axes[a][k] += ((&m.v[a].x)[k] - s.axes[a][k]) * by;
                (&m.v[a].x)[k] = s.axes[a][k];
            }
        }
        s.axesKnown = 1;
        Along(shot, u, &v);
        On(&m, v.eye, out->eye);
        On(&m, v.look, out->look);
        out->fov = v.fov;
        return;
    }
    Along(shot, u, out);
    if (shot->car >= 0 && CarAt(shot->car, &m)) {
        On(&m, above, out->look);
    }
}

/* ---- playing -------------------------------------------------------------------------------------- */

static void Come(int shot) {
    s.was = s.now;
    s.shot = shot;
    s.ms = 0;
    s.axesKnown = 0;
}

static void Begin(int scene) {
    int preview = s.preview, only = s.only;
    f32 bars = s.bars;

    SDL_zero(s);
    s.preview = preview;
    s.only = only;
    s.bars = bars;
    s.scene = scene;
    s.shot = s_scene[scene].first;
    s_scene[scene].armed = 0;
    if (!preview) {
        Port_Log("level: cutscene %s begins", s_scene[scene].name);
    }
}

static void End(int left) {
    struct Scene *c = &s_scene[s.scene];

    if (!s.preview) {
        Port_Log("level: cutscene %s %s", c->name, left ? "left" : "ends");
        if (c->then != NULL) {
            c->then->value = c->thenSet;
        }
        if (c->start) {
            SDL_strlcpy(s_seen, s_id, sizeof(s_seen));
        }
    }
    s.was = s.now;
    s.backBy = left ? FADE : c->back;
    s.backFrozen = c->freeze;
    s.held = c->freeze ? 0 : s.back + 400;
    s.back = s.backBy == GLIDE ? GLIDE_MS : s.backBy == FADE ? FADE_MS : 0;
    s.scene = -1;
}

/* On by so many ms; the view is made anew. */
static void On_(s32 dt) {
    const struct Scene *c = &s_scene[s.scene];

    s.ms += dt;
    while (s.ms >= s_shot[s.shot].ms) {
        s32 over = s.ms - s_shot[s.shot].ms;

        if (s.shot + 1 >= c->first + c->num || (s.preview && s.only)) {
            s.ms = s_shot[s.shot].ms;
            Look(&s_shot[s.shot], s.ms, (f32)dt * 0.001f, &s.now);
            End(0);
            return;
        }
        Look(&s_shot[s.shot], s_shot[s.shot].ms, (f32)dt * 0.001f, &s.now);
        Come(s.shot + 1);
        s.wasKnown = 1;
        Look(&s_shot[s.shot], 0, 0.0f, &s.now);
        s.ms = SDL_min(over, 100);
    }
    Look(&s_shot[s.shot], s.ms, (f32)dt * 0.001f, &s.now);
}

int Port_CutsceneHolds(void) {
    return !s.preview && (s.scene >= 0 || s.held > 0 || Port_CutsceneFreezes());
}

int Port_CutsceneFreezes(void) {
    return !s.preview && (s.scene >= 0 ? s_scene[s.scene].freeze : s.back > 0 && s.backFrozen);
}

int Port_CutsceneWaits(void) {
    return Port_CutsceneFreezes() || (s.scene >= 0 && !s.preview && s_scene[s.scene].waits);
}

/* What one was called for is to be seen: it waits for the camera to be there (a gate that opens). */
int Port_CutsceneSettling(void) {
    int i;

    if (s.preview) {
        return 0;
    }
    if (s.scene >= 0) {
        const Shot *shot = &s_shot[s.shot];

        return s.shot == s_scene[s.scene].first && s.ms < SDL_min((shot->in == GLIDE ? GLIDE_MS : shot->in == FADE ? FADE_MS : 0) + 500, shot->ms / 2);
    }
    for (i = 0; i < s_numScenes; i++) {     /* (called for, and begins with the next frame) */
        const struct Scene *c = &s_scene[i];

        if (c->armed && c->num > 0 && c->when != NULL && c->when->value == c->whenAt && !Port_OnlineActive()) {
            return 1;
        }
    }
    return 0;
}

static int Pressed(void) {
    u32 i, n = PlayerManager_PlayerHumanCount();

    for (i = 0; i < n; i++) {
        const Player *p = PlayerManager_GetHumanPlayerByIndex(i);

        if (p != NULL && Input_KeyPress(p->device, 9)) {
            return 1;
        }
    }
    return 0;
}

void Port_CutsceneHeartbeat(int paused) {
    s32 dt = SDL_clamp(g_iDeltaTimeMS, 0, 100);
    int i;

    if (s_numScenes == 0 && s.scene < 0 && s.back <= 0 && s.held <= 0 && s.bars <= 0.0f) {
        return;
    }
    if (paused || s.preview) {
        return;
    }
    s.asked -= s.asked > 0 ? dt : 0;
    for (i = 0; s.scene < 0 && i < s_numScenes; i++) {
        struct Scene *c = &s_scene[i];
        int now = c->when != NULL && c->when->value == c->whenAt;

        if (c->start) {
            /* the first time only, unless it is wanted again: a retry is another go, not another film */
            now = c->armed && (c->again || SDL_strcmp(s_seen, s_id) != 0);
            c->armed = 0;
        } else if (!now) {
            c->armed = 1;
        } else {
            now = c->armed;
        }
        if (now && c->num > 0) {
            if (Port_OnlineActive()) {      /* (nobody waits for anybody's film) */
                c->armed = 0;
                if (c->then != NULL) {
                    c->then->value = c->thenSet;
                }
                continue;
            }
            Begin(i);
        }
    }
    if (s.scene >= 0) {
        On_(s.ms == 0 && !s.oneFrame ? 0 : dt);
        if (s.scene >= 0 && Pressed() && (s.ms > 400 || s.shot > s_scene[s.scene].first)) {
            if (s.asked > 0) {
                End(1);
            } else {
                s.asked = 2500;
            }
        }
    } else {
        s.back -= s.back > 0 ? dt : 0;
        s.held -= s.held > 0 ? dt : 0;
    }
    Freeze(Port_CutsceneFreezes());
    {
        f32 to = s.scene >= 0 && s_scene[s.scene].bars ? 1.0f : 0.0f, by = (f32)dt / (f32)BAR_MS;

        s.bars = s.bars < to ? SDL_min(s.bars + by, to) : SDL_max(s.bars - by, to);
    }
}

/* ---- the camera ------------------------------------------------------------------------------------- */

static void Mix(const View *a, const View *b, f32 t, View *out) {
    int k;

    for (k = 0; k < 3; k++) {
        out->eye[k] = a->eye[k] + (b->eye[k] - a->eye[k]) * t;
        out->look[k] = a->look[k] + (b->look[k] - a->look[k]) * t;
    }
    out->fov = a->fov + (b->fov - a->fov) * t;
}

/* What is seen: the shot's view, on its way from the one before while it glides in. */
static View Seen(void) {
    const Shot *shot = &s_shot[s.shot];
    View v = s.now;

    if (shot->in == GLIDE && s.wasKnown) {
        s32 t = SDL_min(GLIDE_MS, shot->ms);

        if (s.ms < t) {
            Mix(&s.was, &s.now, Smooth((f32)s.ms / (f32)t), &v);
        }
    }
    return v;
}

static void Put(Camera *c, const View *v) {
    Vector4 up = { 0.0f, 1.0f, 0.0f, 0.0f };

    c->pos.x = v->eye[0];
    c->pos.y = v->eye[1];
    c->pos.z = v->eye[2];
    c->dir.x = v->look[0] - v->eye[0];
    c->dir.y = v->look[1] - v->eye[1];
    c->dir.z = v->look[2] - v->eye[2];
    c->dir.w = 0.0f;
    if (PSVECSquareMag(&c->dir) < 0.0001f) {
        c->dir.z = 1.0f;
    }
    PSVECNormalize(&c->dir, &c->dir);
    if (SDL_fabsf(c->dir.y) > 0.999f) {     /* (straight down: north is up) */
        up.y = 0.0f;
        up.z = 1.0f;
    }
    PSVECCrossProduct(&up, &c->dir, &c->right);
    PSVECNormalize(&c->right, &c->right);
    PSVECCrossProduct(&c->dir, &c->right, &c->up);
    PSVECNormalize(&c->up, &c->up);
    c->vel.x = c->vel.y = c->vel.z = 0.0f;
    Gfx_SetProjectionMatrix(v->fov);
}

void Port_CutsceneCamera(Camera *camera) {
    View v, game;
    int k;

    if (s.preview || (s.scene < 0 && s.back <= 0)) {
        return;
    }
    for (k = 0; k < 3; k++) {               /* the driver's view, as the game has it now */
        game.eye[k] = (&camera->pos.x)[k];
        game.look[k] = game.eye[k] + (&camera->dir.x)[k] * 30.0f;
    }
    game.fov = Gfx_GetProjectionMatrix();
    if (s.scene >= 0) {
        if (!s.oneFrame) {
            s.oneFrame = 1;
            s.was = game;
            s.wasKnown = 1;
        }
        v = Seen();
    } else if (s.backBy == GLIDE) {
        View from = s.was;
        f32 far_ = Far(from.look, from.eye);

        for (k = 0; k < 3 && far_ > 0.01f; k++) {   /* (turning at an even pace: the same way ahead of both) */
            from.look[k] = from.eye[k] + (from.look[k] - from.eye[k]) * 30.0f / far_;
        }
        Mix(&from, &game, Smooth(1.0f - (f32)s.back / (f32)GLIDE_MS), &v);
    } else {
        return;
    }
    Put(camera, &v);
}

/* ---- what is over it --------------------------------------------------------------------------------- */

static void FlatQuad(f32 x, f32 y, f32 w, f32 h, f32 alpha) {
    GDLRect *r = Gfx_Add2DRectangle();
    int i;

    r->tex = 0xFFFF;
    r->blendMode = 5;
    for (i = 0; i < 4; i++) {
        r->v[i].x = i == 1 || i == 2 ? x + w : x;
        r->v[i].y = i >= 2 ? y + h : y;
        r->v[i].z = 0.0f;
        r->v[i].s = i == 1 || i == 2 ? 1.0f : 0.0f;
        r->v[i].t = i >= 2 ? 0.0f : 1.0f;
        r->v[i].color.r = r->v[i].color.g = r->v[i].color.b = 0;
        r->v[i].color.a = (u8)(255.0f * SDL_clamp(alpha, 0.0f, 1.0f));
    }
}

static f32 Black(void) {
    f32 b = 0.0f;

    if (s.scene >= 0) {
        const struct Scene *c = &s_scene[s.scene];
        const Shot *shot = &s_shot[s.shot];
        int last = s.shot + 1 >= c->first + c->num, next = last ? c->back : s_shot[s.shot + 1].in;
        s32 left = shot->ms - s.ms;

        if (shot->in == FADE && s.ms < FADE_MS) {
            b = 1.0f - (f32)s.ms / (f32)FADE_MS;
        }
        if (next == FADE && left < FADE_MS) {
            b = SDL_max(b, 1.0f - (f32)left / (f32)FADE_MS);
        }
    } else if (s.back > 0 && s.backBy == FADE) {
        b = (f32)s.back / (f32)FADE_MS;
    }
    return b;
}

/* A line of text in the middle of the screen's foot, in whatever font of the game's is there. */
static void Line(const char *text, size_t len, f32 y, f32 tall, f32 alpha) {
    s32 font = Port_FontForText();
    f32 w;

    if (font < 0 || len == 0) {
        return;
    }
    w = Port_FontText(font, text, len, tall, 0.0f, 0.0f, 0);
    if (w > 610.0f) {
        tall *= 610.0f / w;
        w = 610.0f;
    }
    y -= tall * 0.5f;
    Gfx_SetTextColor(0, 0, 0, (u8)(200.0f * alpha));
    Port_FontText(font, text, len, tall, 320.0f - w * 0.5f + 1.5f, y + 1.5f, 1);
    Gfx_SetTextColor(255, 255, 255, (u8)(255.0f * alpha));
    Port_FontText(font, text, len, tall, 320.0f - w * 0.5f, y, 1);
}

/* At most two lines. */
static void Caption(const char *text, f32 alpha) {
    size_t n = SDL_strlen(text), cut = n;

    if (n > 60) {
        for (cut = SDL_min(n / 2 + 6, 100); cut > 10 && text[cut] != ' '; cut--) {
        }
        if (text[cut] != ' ') {
            cut = SDL_min(n, 100);
        }
        Line(text, cut, 432.0f, 19.0f, alpha);
        Line(text + cut + (text[cut] == ' '), n - cut, 453.0f, 19.0f, alpha);
    } else {
        Line(text, n, 441.0f, 20.0f, alpha);
    }
}

int Port_CutsceneDraw(int paused) {
    f32 black;

    if (s.preview || (s.scene < 0 && s.back <= 0 && s.bars <= 0.0f)) {
        return 0;
    }
    if (s.bars > 0.0f) {
        f32 h = 62.0f * Smooth(s.bars);

        FlatQuad(-1000.0f, -200.0f, 2640.0f, 200.0f + h, 1.0f);
        FlatQuad(-1000.0f, 480.0f - h, 2640.0f, 200.0f + h, 1.0f);
    }
    if (s.scene >= 0) {
        const Shot *shot = &s_shot[s.shot];

        if (s.asked > 0) {
            Line("Press again to leave", 20, 441.0f, 17.0f, SDL_min((f32)s.asked / 300.0f, 1.0f));
        } else if (shot->text[0]) {
            Caption(shot->text, SDL_clamp(SDL_min((f32)s.ms, (f32)(shot->ms - s.ms)) / 250.0f, 0.0f, 1.0f));
        }
    }
    if ((black = Black()) > 0.0f) {
        FlatQuad(-1000.0f, -200.0f, 2640.0f, 880.0f, black);
    }
    return s.scene >= 0 && !paused;
}

/* ---- the editor's 3D view -------------------------------------------------------------------------------- */

int Port_CutsceneByName(const char *name) {
    int i;

    for (i = 0; i < s_numScenes && SDL_strcmp(s_scene[i].name, name) != 0; i++) {
    }
    return i < s_numScenes ? i : -1;
}

void Port_CutscenesForget(void) {
    s_seen[0] = '\0';
}

int Port_CutscenePreview(int scene, int shot, int one) {
    if (scene < 0 || scene >= s_numScenes || s_scene[scene].num == 0) {
        SDL_zero(s);
        s.scene = -1;
        return scene < 0;
    }
    s.preview = 1;
    s.only = one;
    Begin(scene);
    s.shot += SDL_clamp(shot, 0, s_scene[scene].num - 1);
    Look(&s_shot[s.shot], 0, 0.0f, &s.now);
    return 1;
}

int Port_CutsceneView(f32 dt, f32 *eye, f32 *look, f32 *fov, int *shot, f32 *at) {
    View v;

    if (!s.preview || s.scene < 0) {
        return 0;
    }
    On_((s32)(SDL_clamp(dt, 0.0f, 0.2f) * 1000.0f + 0.5f));
    if (s.scene < 0) {                      /* it ended */
        s.preview = 0;
        s.back = 0;
        return 0;
    }
    v = Seen();
    SDL_memcpy(eye, v.eye, sizeof(v.eye));
    SDL_memcpy(look, v.look, sizeof(v.look));
    *fov = v.fov;
    *shot = s.shot - s_scene[s.scene].first;
    *at = (f32)s.ms * 0.001f;
    return 1;
}
