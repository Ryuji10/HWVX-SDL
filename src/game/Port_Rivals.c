/* The roads a level's rivals know and what each of them does (Port_LevelPlay.h). Port-only file.
 *
 *   "roads": {"game": true},
 *   "routes": [{"points": [[x, y, z], ...], "loop": true, "oneWay": false, "speed": 90, "chance": 100, "race": true}],
 *   "rivals": [{"car": 1, "does": "race", "speed": 150, "tough": 1}]
 *
 * Roads. The AI finds its way over a graph of points (Nav.h). The game's missions, races and arenas have one each; its
 * free-roam worlds, but for one, have none, though they are the same places: a mission's roads are true of its free
 * roam too. So a level there takes them from that mission, out of the player's own copy of the game: its world is
 * loaded for a moment and the graph copied. A level's routes are laid over them, linked where they come near one
 * another. No link goes through a wall that is always there, and with an arena's ring only what is in it counts.
 *
 * Rivals. What an AI car does is a small tree of things to go for (AICarScript, AI.h). A mission or an arena has its
 * own; a free-roam world has none, and a car without one is told nothing. Here are the port's: a rival fights, hunts the
 * player, races the route, races and fights, roams, guards, or stands. Each is made for the four difficulties. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "AI.h"
#include "Nav.h"
#include "World.h"
#include "Port_Level.h"
#include "Port_LevelPlay.h"
#include "Port_OwnLevels.h"
#include "jsonc.h"
#include "Port_Cutscene.h"

extern s32 g_iDeltaTimeMS;

enum { MAX_POINTS = 640, EACH = 18 };       /* (each point is an object of the world's grid, which holds 1024) */
enum { CLOSE = 14, REACH = 160 };           /* routes this near join; a road this near can be got to */
enum { WAY_EVERY = 450 };                   /* a race's way points are this far apart at least, the rest just road */
#define ASIDE 3.0f                          /* with a race, the way over other roads counts this much longer */
enum { MAX_RIVALS = 40, DIFFICULTIES = 4, MAX_STATES = 6 };
#define MPH (5280.0f / 3600.0f)             /* the game's speeds are feet a second */

/* ---- the roads -------------------------------------------------------------------------------- */

static NavData s_nav;
static NavPoint s_points[MAX_POINTS];
static s32 s_next[MAX_POINTS][EACH], s_prev[MAX_POINTS][EACH];
static f32 s_costs[MAX_POINTS][EACH];
static int s_num, s_race;                   /* s_race: they have a race to go round, */
static int s_raceFrom, s_raceEnd, s_raceLoop;   /* these points in their order */

static World *s_world;                      /* the world that has s_nav now */
static u32 s_wasNav;

static f32 Apart(const Vector4 *a, const Vector4 *b) {
    f32 x = a->x - b->x, y = a->y - b->y, z = a->z - b->z;

    return SDL_sqrtf(x * x + y * y + z * z);
}

static int AddPoint(const f32 *pos, f32 radius, f32 speed, int chance, int enabled) {
    NavPoint *p = &s_points[s_num];

    if (s_num == MAX_POINTS) {
        return -1;
    }
    SDL_zerop(p);
    p->pos.x = pos[0];
    p->pos.y = pos[1];
    p->pos.z = pos[2];
    p->pos.w = 1.0f;
    p->radius = radius;
    p->speed = speed;
    p->index = s_num;
    p->chance = (u8)SDL_clamp(chance, 0, 100);
    p->enabled = (u8)(enabled != 0);
    p->nextWayPoint = -1;
    SETP(p->next, s_next[s_num]);
    SETP(p->prev, s_prev[s_num]);
    SETP(p->prevCosts, s_costs[s_num]);
    return s_num++;
}

static void Link(int from, int to, f32 cost) {
    NavPoint *a, *b;
    const f32 *p, *q;
    u32 i;

    if (from < 0 || to < 0 || from == to || from >= s_num || to >= s_num) {
        return;
    }
    a = &s_points[from];
    b = &s_points[to];
    for (i = 0; i < a->numNext; i++) {
        if (s_next[from][i] == to) {
            return;
        }
    }
    p = &a->pos.x;
    q = &b->pos.x;
    if (a->numNext == EACH || b->numPrev == EACH || Port_WallsBetween(p, q)) {
        return;
    }
    s_next[from][a->numNext++] = to;
    s_costs[to][b->numPrev] = cost;
    s_prev[to][b->numPrev++] = from;
}

/* Another world's points and links, those inside() keeps. */
typedef struct Taking {
    int (*inside)(const f32 *pos);
    f32 longer;                             /* what the links count, times this */
    int num;
} Taking;

static void Take(const NavData *nav, Taking *t) {
    static s16 to[4096];
    u32 i, k, n = nav != NULL && GETP(nav->nodes) != NULL ? SDL_min(nav->numNodes, SDL_arraysize(to)) : 0;

    for (i = 0; i < n; i++) {
        const NavPoint *p = &GETP(nav->nodes)[i];

        to[i] = -1;
        if (SDL_fabsf(p->pos.x) < 20000.0f && SDL_fabsf(p->pos.y) < 20000.0f && SDL_fabsf(p->pos.z) < 20000.0f &&
            (t->inside == NULL || t->inside(&p->pos.x))) {
            to[i] = (s16)AddPoint(&p->pos.x, p->radius, p->speed, p->chance, p->enabled);
            t->num += to[i] >= 0;
        }
    }
    for (i = 0; i < n; i++) {
        const NavPoint *p = &GETP(nav->nodes)[i];
        const s32 *prev = GETP(p->prev);
        const f32 *costs = GETP(p->prevCosts);

        for (k = 0; to[i] >= 0 && prev != NULL && k < p->numPrev && k < 64; k++) {
            if (prev[k] >= 0 && (u32)prev[k] < n && to[prev[k]] >= 0) {
                f32 dist = Apart(&p->pos, &GETP(nav->nodes)[prev[k]].pos), cost = costs != NULL ? costs[k] : dist;

                Link(to[prev[k]], to[i], (cost >= 0.0f && cost < 1e6f ? cost : dist) * t->longer);
            }
        }
    }
}

/* The roads taken from the game's last, as they were: a level that is played again, or edited with the 3D view open,
 * needn't load a whole mission for them each time. */
static struct Kept {
    char name[64];                          /* the free-roam world they are for */
    char from[64];
    NavData nav;
    NavPoint point[MAX_POINTS];
    s32 prev[MAX_POINTS][EACH];
    f32 cost[MAX_POINTS][EACH];
} s_kept;

static void Keep(World *w, void *arg) {
    const NavData *nav = w != NULL ? GETP(w->nav) : NULL;
    u32 i, k, n = nav != NULL && GETP(nav->nodes) != NULL ? SDL_min(nav->numNodes, MAX_POINTS) : 0;

    (void)arg;
    for (i = 0; i < n; i++) {
        const NavPoint *p = &GETP(nav->nodes)[i];
        const s32 *prev = GETP(p->prev);
        const f32 *costs = GETP(p->prevCosts);
        NavPoint *q = &s_kept.point[i];

        SDL_zerop(q);
        q->pos = p->pos;
        q->radius = p->radius;
        q->speed = p->speed;
        q->chance = p->chance;
        q->enabled = p->enabled;
        SETP(q->prev, s_kept.prev[i]);
        SETP(q->prevCosts, s_kept.cost[i]);
        for (k = 0; prev != NULL && k < p->numPrev && q->numPrev < EACH; k++) {
            if (prev[k] >= 0 && (u32)prev[k] < n) {
                s_kept.prev[i][q->numPrev] = prev[k];
                s_kept.cost[i][q->numPrev++] = costs != NULL ? costs[k] : -1.0f;
            }
        }
    }
    SETP(s_kept.nav.nodes, s_kept.point);
    s_kept.nav.numNodes = n;
}

static void Use(World *world, int first) {
    SETP(s_nav.nodes, s_points);
    s_nav.numNodes = (u32)s_num;
    s_nav.firstWayPoint = first;
    s_wasNav = world->nav.h;
    s_world = world;
    SETP(world->nav, &s_nav);
}

/* Where the roads of the free-roam world `name` ("worlds_\\sp_\\joyride_\\world4") are had from, the k-th try: its
 * missions, else a challenge on the same map. NULL: no more. */
static const char *Mission(const char *name, int k) {
    static const char *const from[5][4] = {
        { "worlds_\\sp_\\miss_\\world1l1", "worlds_\\sp_\\miss_\\world1l2", "worlds_\\sp_\\miss_\\world1l3", "worlds_\\sp_\\chal1_\\ch1_l2" },
        { "worlds_\\sp_\\miss_\\world2l1", "worlds_\\sp_\\miss_\\world2l2", "worlds_\\sp_\\miss_\\world2l3", "worlds_\\sp_\\chal2_\\ch2_l4" },
        { "worlds_\\sp_\\miss_\\world3l1", "worlds_\\sp_\\miss_\\world3l2", "worlds_\\sp_\\miss_\\world3l3", "worlds_\\sp_\\chal3_\\ch3_l2" },
        { "worlds_\\sp_\\miss_\\world4l1", "worlds_\\sp_\\miss_\\world4l2", "worlds_\\sp_\\miss_\\world4l3", "worlds_\\sp_\\drag_\\race6l2" },
        { "worlds_\\sp_\\miss_\\world5l1", "worlds_\\sp_\\miss_\\world5l2", "worlds_\\sp_\\chal5_\\ch5_l1", "worlds_\\sp_\\drag_\\race5l2" },
    };
    size_t n = name != NULL ? SDL_strlen(name) : 0;
    int world = n >= 7 && SDL_strncasecmp(name + n - 6, "world", 5) == 0 ? name[n - 1] - '1' : -1;

    return world >= 0 && world < 5 && k < 4 ? from[world][k] : NULL;
}

static int OfTheGame(const char *name, int (*inside)(const f32 *pos), f32 longer) {
    Taking t = { inside, longer, 0 };
    const char *from;
    char err[200];
    int k;

    if (name == NULL || SDL_strcasecmp(s_kept.name, name) != 0) {
        s_kept.name[0] = 0;
        s_kept.nav.numNodes = 0;
        for (k = 0; (from = Mission(name, k)) != NULL && s_kept.nav.numNodes < 2; k++) {
            if (!Port_LevelBorrow(from, Keep, NULL, err, sizeof(err))) {
                Port_Log("level: roads: %s", err);
            }
            SDL_strlcpy(s_kept.from, from, sizeof(s_kept.from));
        }
        if (s_kept.nav.numNodes < 2) {
            return 0;
        }
        SDL_strlcpy(s_kept.name, name, sizeof(s_kept.name));
    }
    Take(&s_kept.nav, &t);
    if (t.num > 0) {
        Port_Log("level: %d points of the game's own roads, from %s", t.num, s_kept.from);
    }
    return t.num;
}

int Port_RoadsOfTheGame(World *world, const char *name, int (*inside)(const f32 *pos)) {
    s_num = 0;
    if (OfTheGame(name, inside, 1.0f) < 2) {
        s_num = 0;
        return 0;
    }
    Use(world, -1);
    return s_num;
}

/* ---- a level's routes -------------------------------------------------------------------------- */

static int ReadPos(const JsonNode *p, f32 *out) {
    int i;

    for (i = 0; i < 3; i++) {
        const JsonNode *n = p != NULL && p->type == JSON_ARRAY ? Json_At(p, i) : NULL;

        if (n == NULL || n->type != JSON_NUMBER || !(SDL_fabs(n->number) < 20000.0)) {
            return 0;
        }
        out[i] = (f32)n->number;
    }
    return 1;
}

/* A point's nearest of those before `num`, no more than `most` away and about as high. */
static int NearestOf(int point, int first, int num, f32 most) {
    const Vector4 *p = &s_points[point].pos;
    int i, best = -1;

    for (i = first; i < num; i++) {
        f32 d = Apart(p, &s_points[i].pos);

        if (d < most && s_points[i].enabled && SDL_fabsf(s_points[i].pos.y - p->y) < 25.0f) {
            most = d;
            best = i;
        }
    }
    return best;
}

/* The first of its race's points, -1: it is no race's way. */
static int Route(const JsonNode *r, int numRoads) {
    const JsonNode *list = Json_Get(r, "points"), *x;
    int first = s_num, i, k, loop = Json_GetBool(r, "loop", 0), oneWay = Json_GetBool(r, "oneWay", 0);
    int chance = (int)Json_GetNumber(r, "chance", 100.0), race = Json_GetBool(r, "race", 0), was, last;
    f32 speed = SDL_clamp((f32)Json_GetNumber(r, "speed", 0.0), 0.0f, 500.0f) * MPH, pos[3];

    for (x = list != NULL && list->type == JSON_ARRAY ? list->child : NULL; x != NULL; x = x->next) {
        if (ReadPos(x, pos) && AddPoint(pos, 30.0f, speed, chance, 1) < 0) {
            Port_Log("level: more than %d points of road: the rest are left out", MAX_POINTS);
            break;
        }
    }
    if (s_num - first < 2) {
        return -1;
    }
    for (i = first; i < s_num; i++) {
        int next = i + 1 < s_num ? i + 1 : loop ? first : -1;
        f32 gap = 1e9f;

        was = i > first ? i - 1 : loop ? s_num - 1 : -1;
        if (next >= 0) {
            gap = Apart(&s_points[i].pos, &s_points[next].pos);
            Link(i, next, gap);
            if (!oneWay) {
                Link(next, i, gap);
            }
        }
        if (was >= 0) {
            gap = SDL_min(gap, Apart(&s_points[i].pos, &s_points[was].pos));
        }
        s_points[i].radius = SDL_clamp(gap * 0.55f, 14.0f, 45.0f);
    }
    for (i = first; i < s_num; i++) {
        /* where it meets another route (or itself, but for a race's: they would cut it short), and the way to it
         * from the roads about: the long way for the search, so that who is on one keeps to it */
        for (k = numRoads; k < (race ? first : s_num); k++) {
            f32 d = Apart(&s_points[i].pos, &s_points[k].pos);

            if ((k < first || SDL_abs(k - i) > 1) && d < CLOSE) {
                Link(i, k, d + 1.0f);
                Link(k, i, d + 1.0f);
            }
        }
        if ((k = NearestOf(i, 0, numRoads, REACH)) >= 0) {
            f32 d = Apart(&s_points[i].pos, &s_points[k].pos);

            Link(i, k, d * 3.0f + 10.0f);
            Link(k, i, d * 3.0f + 10.0f);
        }
    }
    if (!race) {
        return -1;
    }
    /* every so far a way point: the first, and where a way ends the last. Between them they go by the points as by
     * any road, and see round the corners. */
    was = last = first;
    for (i = first + 1; i <= s_num; i++) {
        int end = i == s_num;
        f32 gone = 0.0f;

        for (k = was; k < SDL_min(i, s_num - 1); k++) {
            gone += Apart(&s_points[k].pos, &s_points[k + 1].pos);
        }
        if (end ? loop : (gone >= WAY_EVERY && (loop || i + 1 < s_num)) || (!loop && i + 1 == s_num)) {
            s_points[was].type = NAV_TYPE_WAYPOINT;
            s_points[was].nextWayPoint = last = end ? first : i;
            was = i;
        }
    }
    if (loop && s_points[first].nextWayPoint == first) {        /* a small ring: all of them */
        for (i = first; i < s_num; i++) {
            s_points[i].type = NAV_TYPE_WAYPOINT;
            s_points[i].nextWayPoint = i + 1 < s_num ? i + 1 : first;
        }
    }
    return first;
}

static void Roads(World *world, const JsonNode *doc) {
    const JsonNode *routes = Json_Get(doc, "routes"), *roads = Json_Get(doc, "roads"), *rivals = Json_Get(doc, "rivals"), *r;
    const NavData *own = GETP(world->nav);
    int has = own != NULL && GETP(own->nodes) != NULL && own->numNodes > 1, first = -1, numRoads;
    int game = Json_GetBool(roads, "game", rivals != NULL && rivals->type == JSON_ARRAY && rivals->count > 0);
    f32 longer = 1.0f;

    if ((routes == NULL || routes->type != JSON_ARRAY || routes->count == 0) && (has ? game || roads == NULL : !game)) {
        return;                             /* as the world has it */
    }
    for (r = routes != NULL && routes->type == JSON_ARRAY ? routes->child : NULL; r != NULL; r = r->next) {
        longer = Json_GetBool(r, "race", 0) ? ASIDE : longer;
    }
    if (game && has) {
        Taking t = { NULL, longer, 0 };

        Take(own, &t);
        first = own->firstWayPoint;
        for (numRoads = 0; numRoads < s_num; numRoads++) {      /* its races' way (none is left out: the numbers are the same) */
            const NavPoint *p = &GETP(own->nodes)[numRoads];

            s_points[numRoads].type = p->type;
            s_points[numRoads].nextWayPoint = p->nextWayPoint;
        }
    } else if (game) {
        OfTheGame(Json_GetString(roads, "world", Json_GetString(doc, "world", "")), NULL, longer);
    }
    numRoads = s_num;
    for (r = routes != NULL && routes->type == JSON_ARRAY ? routes->child : NULL; r != NULL; r = r->next) {
        int way = Route(r, numRoads);

        first = way >= 0 ? way : first;
        if (way >= 0) {
            s_race = 1;
            s_raceFrom = way;
            s_raceEnd = s_num;
            s_raceLoop = Json_GetBool(r, "loop", 0);
        }
    }
    if (s_num < 2) {
        s_num = 0;
        return;
    }
    Port_Log("level: its rivals know %d points of road, %d of its own routes%s", s_num, s_num - numRoads,
             first >= 0 ? ", and a race's way" : "");
    Use(world, first);
}

/* ---- the rivals --------------------------------------------------------------------------------- */

enum { FIGHT, HUNT, RACE, RACE_FIGHT, ROAM, GUARD, STAND, NUM_ROLES };
static const char *const s_roles[NUM_ROLES] = { "fight", "hunt", "race", "race and fight", "roam", "guard", "stand" };

/* What a role goes for, in order: a state, and below it what is done on the way there. The first that finds
 * something is the one. `from`: the difficulty it starts at. */
typedef struct Want {
    u8 role, below, from;
    u8 type, subtype, sort, hold;
    f32 min, max, range;                    /* how far; degrees to either side, 0: all round */
    f32 stop;
    u32 again;                              /* ms it stays with one */
    s32 think[2];
} Want;

static const Want s_wants[] = {
    { FIGHT, 0, 0, AI_TARGET_WILDCARD, AI_SUBTYPE_LOCAL_STATS, AI_SORT_NEAREST, 1, 0, 220, 0, 10, 5000, { 200, 100 } },
    { FIGHT, 1, 0, AI_TARGET_CAR, 0, AI_SORT_NEAREST, 1, 0, 60, 100, 0, 4000, { 250, 100 } },
    { FIGHT, 0, 0, AI_TARGET_CAR, 0, AI_SORT_SPECIAL, 1, 0, 0, 0, 0, 9000, { 300, 100 } },
    { FIGHT, 1, 1, AI_TARGET_ITEM, 0, AI_SORT_NEAREST, 0, 0, 80, 30, 0, 0, { 200, 80 } },
    { HUNT, 0, 0, AI_TARGET_WILDCARD, AI_SUBTYPE_LOCAL_STATS, AI_SORT_NEAREST, 1, 0, 180, 0, 10, 5000, { 200, 100 } },
    { HUNT, 1, 0, AI_TARGET_HUMAN_CAR, 0, AI_SORT_NEAREST, 1, 0, 60, 100, 0, 4000, { 120, 60 } },
    { HUNT, 0, 0, AI_TARGET_HUMAN_CAR, 0, AI_SORT_NEAREST, 1, 0, 0, 0, 0, 5000, { 300, 100 } },
    { HUNT, 1, 1, AI_TARGET_ITEM, 0, AI_SORT_NEAREST, 0, 0, 80, 30, 0, 0, { 200, 80 } },
    { RACE, 0, 0, AI_TARGET_WAY_POINT, 0, AI_SORT_SPECIAL, 0, 0, 0, 0, 10, 0, { 300, 100 } },
    { RACE, 1, 1, AI_TARGET_ITEM, 0, AI_SORT_NEAREST, 0, 0, 80, 30, 0, 0, { 200, 80 } },
    { RACE_FIGHT, 0, 0, AI_TARGET_WAY_POINT, 0, AI_SORT_SPECIAL, 0, 0, 0, 0, 10, 0, { 300, 100 } },
    { RACE_FIGHT, 1, 0, AI_TARGET_CAR, 0, AI_SORT_NEAREST, 1, 0, 60, 100, 0, 4000, { 120, 60 } },
    { RACE_FIGHT, 1, 0, AI_TARGET_WILDCARD, AI_SUBTYPE_LOCAL_STATS, AI_SORT_NEAREST, 0, 0, 110, 45, 0, 0, { 200, 80 } },
    { ROAM, 0, 0, AI_TARGET_NAV_POINT, 0, AI_SORT_RANDOM, 0, 150, 1600, 0, 10, 0, { 300, 100 } },
    { GUARD, 0, 0, AI_TARGET_HUMAN_CAR, 0, AI_SORT_NEAREST, 1, 0, 280, 0, 0, 4000, { 250, 100 } },
    { GUARD, 0, 0, AI_TARGET_NAV_POINT, 0, AI_SORT_RANDOM, 0, 40, 420, 0, 10, 0, { 300, 100 } },
};

/* Easy, normal, hard, insane: how fast against what the level says (0: no limit), how much it takes, how long it
 * waits to fire again, how hard it hits. */
static const struct { f32 speed, tough, wait[2], hit; int range; } s_hard[DIFFICULTIES] = {
    { 0.88f, 0.45f, { 1.6f, 0.9f }, 0.10f, 0 }, { 1.0f, 1.0f, { 1.0f, 0.7f }, 0.40f, 1 },
    { 1.12f, 1.7f, { 0.75f, 0.5f }, 1.0f, 2 }, { 0.0f, 2.6f, { 0.5f, 0.25f }, 1.5f, 3 },
};
static const f32 s_usual[NUM_ROLES] = { 130, 125, 155, 145, 70, 110, 0 };     /* mph */

static AIStateInfo s_state[SDL_arraysize(s_wants)];
static AILocalStats s_unarmed;
static struct Rival {
    AICarScript script[DIFFICULTIES];
    AIStateNode top[DIFFICULTIES][MAX_STATES], below[DIFFICULTIES][MAX_STATES];
    TileCar *tile;
    u32 was[4];
    u8 races;
    f32 at[3];                              /* where it last got away from, and since when it hasn't (ms) */
    s32 since, stuckFor;                    /* the way point it was put back for */
} s_rival[MAX_RIVALS];
static int s_numRivals;

static void States(void) {
    size_t i;

    s_unarmed.weapons = 1;                  /* fewer loaded weapons than one */
    s_unarmed.weaponCount = 1;
    for (i = 0; i < SDL_arraysize(s_wants); i++) {
        const Want *w = &s_wants[i];
        AIStateInfo *s = &s_state[i];

        SDL_zerop(s);
        s->type = w->type;
        s->subtype = w->subtype;
        s->sortMode = w->sort;
        s->holdTarget = w->hold;
        s->minDist = w->min;
        s->maxDist = w->max;
        s->range = w->range;
        s->approachFar = w->stop;
        s->retargetTime = w->again;
        s->heartbeat[0] = w->think[0];
        s->heartbeat[1] = w->think[1];
        if (w->subtype == AI_SUBTYPE_LOCAL_STATS) {
            SETP(s->stats, &s_unarmed);
        }
    }
}

static void Script(struct Rival *r, int d, int role, f32 mph, f32 tough) {
    AICarScript *s = &r->script[d];
    AIStateNode *top = NULL;
    size_t i;
    int numBelow = 0;

    SDL_zerop(s);
    SDL_zeroa(r->top[d]);
    SDL_zeroa(r->below[d]);
    s->healthScale = tough * s_hard[d].tough;
    s->gripScale = 1.0f;
    *(f32 *)s->pad08 = *(f32 *)s->pad10 = 1.0f;
    s->speed = mph * s_hard[d].speed * MPH;
    if (s_hard[d].speed == 0.0f && role != FIGHT && role != HUNT) {
        s->speed = mph * 1.25f * MPH;       /* (one told how fast to go is never let loose altogether) */
    }
    s->reloadScale[0] = s_hard[d].wait[0];
    s->reloadScale[1] = s_hard[d].wait[1];
    s->damageScale = s_hard[d].hit;
    s->preferredWeapon = (u8)(7 - 2 * d);
    for (i = 0; i < SDL_arraysize(s_wants); i++) {
        const Want *w = &s_wants[i];

        if (w->role != role || w->from > d) {
            continue;
        }
        if (!w->below && s->root.numChildren < MAX_STATES) {
            top = &r->top[d][s->root.numChildren++];
            SETP(top->info, &s_state[i]);
        } else if (w->below && top != NULL && numBelow < MAX_STATES) {
            AIStateNode *n = &r->below[d][numBelow++];

            if (top->numChildren++ == 0) {
                SETP(top->children, n);
            }
            SETP(n->info, &s_state[i]);
        }
    }
    SETP(s->root.children, r->top[d]);
}

static void Rivals(World *world, const JsonNode *list) {
    const JsonNode *x;
    int d;

    States();
    for (x = list != NULL && list->type == JSON_ARRAY ? list->child : NULL; x != NULL && s_numRivals < MAX_RIVALS; x = x->next) {
        long long car = Json_GetInt(x, "car", -1);
        const char *does = Json_GetString(x, "does", "");
        struct Rival *r = &s_rival[s_numRivals];
        TileCar *tile;
        f32 mph, tough;
        int role = 0;

        while (role < NUM_ROLES && SDL_strcmp(s_roles[role], does) != 0) {
            role++;
        }
        if (role == NUM_ROLES || car < 0 || car >= (long long)world->numTileCars || GETP(world->tileCars) == NULL ||
            (tile = &GETP(world->tileCars)[car])->port <= 4) {
            Port_Log("level: rival %d (car %lld, \"%s\") can't be: left as it was", s_numRivals, car, does);
            continue;
        }
        mph = SDL_clamp((f32)Json_GetNumber(x, "speed", s_usual[role]), 0.0f, 400.0f);
        tough = SDL_clamp((f32)Json_GetNumber(x, "tough", 1.0), 0.05f, 100.0f);
        SDL_zerop(r);
        r->tile = tile;
        r->races = role == RACE || role == RACE_FIGHT;
        r->stuckFor = -1;
        for (d = 0; d < DIFFICULTIES; d++) {
            r->was[d] = tile->scripts[d];
            Script(r, d, role, mph, tough);
            tile->scripts[d] = HND(&r->script[d]);
        }
        s_numRivals++;
    }
    if (s_numRivals > 0) {
        Port_Log("level: %d rivals know what to do", s_numRivals);
    }
}

int Port_RivalsAny(void) {
    return s_world != NULL && s_numRivals > 0;
}

int Port_RivalsRace(void) {
    return s_world != NULL && s_race;
}

enum { WIDE = 90 };                         /* this far off the route is still on it */

static int After(int i) {
    return i + 1 < s_raceEnd ? i + 1 : s_raceLoop ? s_raceFrom : -1;
}

static int Before(int i) {
    return i > s_raceFrom ? i - 1 : s_raceLoop ? s_raceEnd - 1 : -1;
}

/* How far pos is from the way between two points, and how far along it (0..1). */
static f32 Off(const Vector4 *pos, const Vector4 *a, const Vector4 *b, f32 *along) {
    f32 x = b->x - a->x, y = b->y - a->y, z = b->z - a->z, l = x * x + y * y + z * z;
    f32 t = l > 0.0f ? ((pos->x - a->x) * x + (pos->y - a->y) * y + (pos->z - a->z) * z) / l : 0.0f;
    Vector4 p;

    *along = t = SDL_clamp(t, 0.0f, 1.0f);
    p.x = a->x + x * t;
    p.y = a->y + y * t;
    p.z = a->z + z * t;
    return Apart(pos, &p);
}

int Port_RaceWay(const Vector4 *pos, s32 to, void *path, int n) {
    u32 *out = path;
    int i, k, at = -1;
    f32 best = WIDE, along;

    if (!Port_RivalsRace() || to < s_raceFrom || to >= s_raceEnd) {
        return 0;
    }
    /* the stretch before it: from the way point before */
    for (i = Before(to), k = 0; i >= 0 && k < s_raceEnd - s_raceFrom; i = Before(i), k++) {
        f32 d = Off(pos, &s_points[i].pos, &s_points[After(i)].pos, &along);

        if (d < best) {
            best = d;
            at = After(i);
        }
        if (s_points[i].type == NAV_TYPE_WAYPOINT || i == to) {
            break;
        }
    }
    if (at < 0) {
        return 0;
    }
    /* on to it, and past it: the corners after it are seen in time */
    for (i = at, k = 0; i >= 0 && k < n && k < s_raceEnd - s_raceFrom; i = After(i), k++) {
        SLOT_STORE(out + k, &s_points[i]);
    }
    return 1;
}

/* A racer that has been in one place for a while (its own way out of a corner is to back off and turn, which can go on
 * for ever) is put back on the route: to where it came from, and if that was no use, to where it is going. */
enum { GOT_AWAY = 60, STUCK_FOR = 9000 };

static void BackOnTheWay(struct Rival *r, CarA *car, AICar *ai) {
    int to = ai->wayPoint, i, k;
    f32 pos[3], turn;

    if (to < s_raceFrom || to >= s_raceEnd) {
        return;
    }
    if (r->stuckFor != to) {
        for (i = Before(to), k = 0; i >= 0 && s_points[i].type != NAV_TYPE_WAYPOINT && k < s_num; i = Before(i), k++) {
        }
        r->stuckFor = to;
    } else {
        i = to;
        r->stuckFor = -1;
    }
    if (i < 0) {
        i = to;
    }
    if ((k = After(i)) < 0) {
        k = i;
        i = Before(k);
    }
    turn = SDL_atan2f(s_points[k].pos.x - s_points[i].pos.x, s_points[k].pos.z - s_points[i].pos.z) * (180.0f / SDL_PI_F);
    SDL_memcpy(pos, &s_points[i].pos, sizeof(pos));
    for (k = 0; k < s_numRivals; k++) {     /* (not onto another) */
        const CarA *o = GETP(s_rival[k].tile->car);

        if (o != NULL && o != car && Apart(&o->base.pos, &s_points[i].pos) < 16.0f) {
            return;
        }
    }
    Port_Log("level: a racer stuck at %.0f %.0f %.0f: back on the route", car->base.pos.x, car->base.pos.y, car->base.pos.z);
    pos[1] += 4.0f;
    Port_OwnPlaceCar(car, pos, turn);
    ai->pathIndex = 32;
    ai->stuckTimer = -120;
}

void Port_RivalsHeartbeat(void) {
    int i;

    for (i = 0; s_world != NULL && s_race && i < s_numRivals; i++) {
        struct Rival *r = &s_rival[i];
        CarA *car = r->races ? GETP(r->tile->car) : NULL;
        Player *player = car != NULL ? GETP(car->base.player) : NULL;
        const f32 *p;
        f32 x, z;

        if (player == NULL || Player_IsHuman(player) || (player->flags & 1) || Port_CutsceneHolds() || ((AICar *)player)->base.reset) {
            r->since = 0;
            continue;
        }
        p = &car->base.pos.x;
        x = p[0] - r->at[0];
        z = p[2] - r->at[2];
        r->since += g_iDeltaTimeMS;
        if (x * x + z * z > GOT_AWAY * GOT_AWAY || ((AICar *)player)->wayPoint < 0) {
            SDL_memcpy(r->at, p, sizeof(r->at));
            r->since = 0;
        } else if (r->since > STUCK_FOR) {
            r->since = 0;
            BackOnTheWay(r, car, (AICar *)player);
        }
    }
}

/* ---- the way driven, for the editor ---------------------------------------------------------- */

static SDL_IOStream *Recording(void) {
    static SDL_IOStream *f;
    static int tried;

    if (!tried) {
        const char *path = SDL_getenv("HWVX_RECORD_ROUTE");

        tried = 1;
        f = path != NULL && path[0] ? SDL_IOFromFile(path, "w") : NULL;
    }
    return f;
}

/* A line each 25 feet: "p x y z mph ms", the time only while it can be driven; "new" where it is put somewhere else or
 * starts again. */
void Port_RouteRecord(void) {
    static f32 last[3];
    static int any;
    static s32 time;
    SDL_IOStream *f = Recording();
    CarA *car = f != NULL ? Port_OwnPlayersCar() : NULL;
    const Player *player = car != NULL ? GETP(car->base.player) : NULL;
    const f32 *p;
    f32 x, z, d;

    if (player == NULL || (player->flags & 1) || Port_CutsceneHolds()) {
        return;
    }
    time += g_iDeltaTimeMS;
    p = &car->base.pos.x;
    x = p[0] - last[0];
    z = p[2] - last[2];
    d = x * x + z * z;
    if (!any || d > 200.0f * 200.0f) {
        SDL_IOprintf(f, "new\n");
        time = 0;
    } else if (d < 25.0f * 25.0f) {
        return;
    }
    any = 1;
    SDL_memcpy(last, p, sizeof(last));
    SDL_IOprintf(f, "p %.1f %.1f %.1f %.0f %d\n", p[0], p[1], p[2], MagnitudeVector(&car->base.vel) / MPH, (int)time);
    SDL_FlushIO(f);
}

void Port_RouteRecordWon(s32 ms) {
    SDL_IOStream *f = Recording();

    if (f != NULL) {
        SDL_IOprintf(f, "won %d\n", (int)ms);
        SDL_FlushIO(f);
    }
}

int Port_RacePassed(const Vector4 *pos, const NavPoint *point, const NavPoint *next) {
    f32 along;

    if (!Port_RivalsRace() || next == NULL || point < s_points + s_raceFrom || point >= s_points + s_raceEnd ||
        next < s_points + s_raceFrom || next >= s_points + s_raceEnd) {
        return 0;
    }
    return Off(pos, &point->pos, &next->pos, &along) < WIDE && along > 0.0f;
}

void Port_LevelPlayUndo(World *world) {
    if (world == NULL || s_world != world) {
        return;
    }
    if (GETP(world->nav) == &s_nav) {
        world->nav.h = s_wasNav;
    }
    while (s_numRivals > 0) {
        s_numRivals--;
        SDL_memcpy(s_rival[s_numRivals].tile->scripts, s_rival[s_numRivals].was, sizeof(s_rival[0].was));
    }
    s_world = NULL;
}

void Port_RivalsSet(World *world, const JsonNode *doc) {
    /* (the last world with any is gone by now, or was given back its own: Port_LevelPlayUndo) */
    s_world = NULL;
    s_num = s_numRivals = s_race = 0;
    if (world == NULL || doc == NULL) {
        return;
    }
    s_wasNav = world->nav.h;
    Roads(world, doc);
    Rivals(world, Json_Get(doc, "rivals"));
    s_world = world;
}
