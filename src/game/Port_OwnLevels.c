/* The port's own challenges and battle arenas (Port_OwnLevels.h). Port-only file.
 *
 * One small file is one level, in levels/ of the save folder or extras/levels/ beside the program
 * (those the game comes with are in the program, from assets/levels):
 *
 *   {
 *     "format_version": 1,
 *     "kind": "challenge",                    or "arena"
 *     "name": "Cold Start",
 *     "world": "Burnout Glacier",             one of the five free-roam worlds
 *     "text": "Reach every checkpoint before time runs out",
 *     "time": 60,                             seconds; without it there is no limit
 *     "medals": {"gold": 38, "silver": 45, "bronze": 55},
 *     "after": "Challenge 3",                 locked until that one (or another of these) is won
 *     "start": {"pos": [x, y, z], "turn": 90},
 *     "checkpoints": [{"pos": [x, y, z], "size": 22, "time": 5}, ...],
 *     "pickups": [{"item": "gold gear", "pos": [x, y, z]}, ...],
 *     "any_order": true, "keep_health": 75, "air_time": 10, "stunt_points": 3000
 *   }
 *
 * An arena has "starts" (two or more: the first is the player's), "pickups" (weapons, a gadget of the port's
 * own by its name too (Port_Gadgets.h), "any weapon",
 * "bonus points"; "back": seconds) and "edge": points round it, joined by a wall nothing gets through.
 * "ways" are where its opponents can drive, "links" which of them lead to which (a third number, 1: that
 * way only): most free-roam worlds have none of the game's own. The maker writes them as it is driven.
 *
 * Where a file goes. It becomes a track of the content registry (Port_Content.h), so the challenge or
 * battle select lists it after the game's own, on its free-roam world. When that world loads, the flow
 * every level of the mode has (the intro box, the start's lights, the results) is written here as a level
 * file (Port_Level.h) and applied to it: the mode's own screens, borrowed from its first level. What is
 * won and lost is decided here (Referee), which then sets the variable the flow waits for.
 *
 * Best times and medals are kept by the levels' file names for each save, in records.jsonc. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "AI.h"
#include "ItemThing.h"
#include "Nav.h"
#include "ThingManager.h"
#include "Trigger.h"
#include "World.h"
#include "Port_BattleItems.h"
#include "Port_Gadgets.h"
#include "Port_Collect.h"
#include "Port_Content.h"
#include "Port_Level.h"
#include "Port_LevelPlay.h"
#include "Port_Online.h"
#include "Port_OwnLevels.h"
#include "level_data.h"              /* generated: s_shipped (CMakeLists.txt) */
#include "jsonc.h"

extern s32 g_iDeltaTimeMS;

enum { MAX_LEVELS = 200 };
enum { NEAR = 420, FAR = 500, DRAW = 380 };     /* pickups: made within, let go beyond, drawn within */

static OwnLevel *s_levels[MAX_LEVELS];
static int s_num;

static const char *const s_worlds[OWN_WORLDS] = { "Monument City", "Turbine Sands", "Crankshaft Bay", "Burnout Glacier", "Underworld" };

enum { FOR_CHALLENGE = 1, FOR_ARENA = 2, GOAL = 4 };    /* GOAL: a challenge is won with all of them */
#define ANY 0xFFFF
enum { OWN = 80, OWN_GADGETS = 32 };            /* packs from OWN on: the port's own gadgets (Port_Gadgets.h), in their order */
static struct {
    const char *name;
    u16 pack;                   /* in the item archive */
    u8 use;
    s16 seconds;                /* on the clock */
} s_items[18 + OWN_GADGETS] = {
    { "any weapon", ANY, FOR_ARENA, 0 },
    { "ripper wheels", 0, FOR_ARENA, 0 }, { "armor repair", 1, FOR_ARENA | FOR_CHALLENGE, 0 }, { "oil drum", 2, FOR_ARENA, 0 },
    { "laser cannon", 3, FOR_ARENA, 0 }, { "sonic boom", 4, FOR_ARENA, 0 }, { "atom blaster", 5, FOR_ARENA, 0 },
    { "freon bomb", 6, FOR_ARENA, 0 }, { "energy shield", 7, FOR_ARENA, 0 }, { "jet boosters", 8, FOR_ARENA | FOR_CHALLENGE, 0 },
    { "super zapper", 9, FOR_ARENA, 0 }, { "magnet mine", 10, FOR_ARENA, 0 }, { "doom disks", 11, FOR_ARENA, 0 },
    { "bonus points", 62, FOR_ARENA | FOR_CHALLENGE, 0 },
    { "gold gear", 23, FOR_CHALLENGE | GOAL, 0 }, { "silver gear", 20, FOR_CHALLENGE | GOAL, 0 },
    { "time bonus", 70, FOR_CHALLENGE, 5 }, { "time penalty", 76, FOR_CHALLENGE, -5 },
};
static int s_numItems = 18;
enum { PASSED = 70 };                           /* the item whose effect a checkpoint gives */

/* The level the world loaded is one of, or the one being tried in the maker. */
static struct {
    OwnLevel *level;
    int trying;
    int state;                  /* WAIT.. */
    s32 wait;                   /* of the maker's countdown */
    s32 time, left;             /* ms gone; ms left (a limit's) */
    int passed[OWN_MAX_GATES], numPassed, next;
    int goals, numGoals;
    s32 air;
    int health, points;         /* at the start */
    WorldTimer *clock;
    WorldVariable *goal, *lost;
    char *result;               /* the won screen's line */
    s32 flash;                  /* of the edge, near the player's car */
    char said[96];
    int won;                    /* the drive's time, once it is */
} s_run;
enum { WAIT, COUNT, RUN, OVER };

static struct Spawn {
    QuadItem spawn;             /* what the thing calls its spawn point */
    int of;                     /* the level's pickup; -1: none */
    int live;                   /* its thing was there when last seen */
    s32 wait;                   /* ms before it may be made */
    int taken;                  /* for good */
} s_spawn[OWN_MAX_ITEMS];
static ItemRecord *s_record[OWN + OWN_GADGETS]; /* by pack */
static Vector4 s_target __attribute__((aligned(16)));

/* ---- names ---------------------------------------------------------------------------------- */

const char *Port_OwnWorldName(int world) {
    return world >= 0 && world < OWN_WORLDS ? s_worlds[world] : "?";
}

int Port_OwnItemCount(void) {
    return s_numItems;
}

const char *Port_OwnItemName(int item) {
    return item >= 0 && item < s_numItems ? s_items[item].name : "?";
}

int Port_OwnItemNext(int item, int kind) {
    int i, use = kind == OWN_ARENA ? FOR_ARENA : FOR_CHALLENGE;

    for (i = 1; i <= s_numItems; i++) {
        int k = (item + i + s_numItems) % s_numItems;

        if (s_items[k].use & use) {
            return k;
        }
    }
    return 0;
}

static int ItemOf(const char *name) {
    int i;

    for (i = 0; i < s_numItems; i++) {
        if (SDL_strcasecmp(s_items[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

void Port_OwnTimeText(s32 ms, char *out, size_t size) {
    if (ms % 1000 == 0) {
        SDL_snprintf(out, size, "%d:%02d", (int)(ms / 60000), (int)(ms / 1000 % 60));
        return;
    }
    SDL_snprintf(out, size, "%d:%02d.%d", (int)(ms / 60000), (int)(ms / 1000 % 60), (int)(ms / 100 % 10));
}

static const char *const s_medals[] = { "no medal", "bronze", "silver", "gold" };

static int MedalFor(const OwnLevel *l, s32 ms) {
    int m;

    for (m = OWN_GOLD; m > OWN_NO_MEDAL; m--) {
        if (l->medal[m] > 0 && ms <= l->medal[m]) {
            return m;
        }
    }
    return OWN_NO_MEDAL;
}

/* ---- the files ------------------------------------------------------------------------------ */

static int ReadPos(const JsonNode *x, f32 *pos) {
    const JsonNode *p = x != NULL && x->type == JSON_OBJECT ? Json_Get(x, "pos") : x;
    int i;

    if (p == NULL || p->type != JSON_ARRAY || p->count != 3) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        const JsonNode *n = Json_At(p, i);

        if (n->type != JSON_NUMBER || n->number < -20000.0 || n->number > 20000.0) {
            return 0;
        }
        pos[i] = (f32)n->number;
    }
    return 1;
}

static int ReadPoints(const JsonNode *l, OwnPoint *to, int max) {
    const JsonNode *x;
    int n = 0;

    for (x = l != NULL && l->type == JSON_ARRAY ? l->child : NULL; x != NULL && n < max; x = x->next) {
        OwnPoint *p = &to[n];

        SDL_zerop(p);
        if (!ReadPos(x, p->pos)) {
            continue;
        }
        p->turn = (f32)Json_GetNumber(x, "turn", 0.0);
        p->size = SDL_clamp((f32)Json_GetNumber(x, "size", 22.0), 6.0f, 200.0f);
        p->extra = (s32)Json_GetNumber(x, "time", 0.0);
        n++;
    }
    return n;
}

static s32 Ms(const JsonNode *o, const char *key) {
    double v = Json_GetNumber(o, key, 0.0);

    return v > 0.0 && v < 36000.0 ? (s32)(v * 1000.0 + 0.5) : 0;
}

/* A name as a file's: letters, digits and dashes. */
static void Slug(const char *name, char *out, size_t size) {
    size_t n = 0;

    for (; *name && n + 1 < size; name++) {
        char c = (char)SDL_tolower((unsigned char)*name);

        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            out[n++] = c;
        } else if (n > 0 && out[n - 1] != '-') {
            out[n++] = '-';
        }
    }
    while (n > 0 && out[n - 1] == '-') {
        n--;
    }
    out[n] = 0;
    if (n == 0) {
        SDL_strlcpy(out, "level", size);
    }
}

static OwnLevel *Find(const char *file) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (SDL_strcasecmp(s_levels[i]->file, file) == 0) {
            return s_levels[i];
        }
    }
    return NULL;
}

static OwnLevel *Add(void) {
    OwnLevel *l = s_num < MAX_LEVELS ? SDL_calloc(1, sizeof(*l)) : NULL;

    if (l != NULL) {
        l->track = -1;
        s_levels[s_num++] = l;
    }
    return l;
}

static void Drop(OwnLevel *l) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (s_levels[i] == l) {
            SDL_memmove(&s_levels[i], &s_levels[i + 1], (size_t)(--s_num - i) * sizeof(s_levels[0]));
            break;
        }
    }
    SDL_free(l);
}

static const char *Read(const JsonNode *doc, OwnLevel *l) {
    const char *kind = Json_GetString(doc, "kind", ""), *world = Json_GetString(doc, "world", "");
    const JsonNode *m = Json_Get(doc, "medals"), *x;

    l->kind = SDL_strcasecmp(kind, "arena") == 0 ? OWN_ARENA : OWN_CHALLENGE;
    if (l->kind == OWN_CHALLENGE && SDL_strcasecmp(kind, "challenge") != 0) {
        return "\"kind\" is \"challenge\" or \"arena\"";
    }
    for (l->world = 0; l->world < OWN_WORLDS && SDL_strcasecmp(world, s_worlds[l->world]) != 0; l->world++) {
    }
    if (l->world == OWN_WORLDS) {
        return "\"world\" is not one of the free-roam worlds";
    }
    SDL_strlcpy(l->name, Json_GetString(doc, "name", l->file), sizeof(l->name));
    SDL_strlcpy(l->text, Json_GetString(doc, "text", ""), sizeof(l->text));
    SDL_strlcpy(l->after, Json_GetString(doc, "after", ""), sizeof(l->after));
    l->time = Ms(doc, "time");
    l->medal[OWN_GOLD] = Ms(m, "gold");
    l->medal[OWN_SILVER] = Ms(m, "silver");
    l->medal[OWN_BRONZE] = Ms(m, "bronze");
    l->anyOrder = Json_GetBool(doc, "any_order", 0);
    l->health = SDL_clamp((int)Json_GetNumber(doc, "keep_health", 0.0), 0, 100);
    l->air = Ms(doc, "air_time");
    l->stunts = (s32)Json_GetNumber(doc, "stunt_points", 0.0);
    l->hasStart = ReadPos(Json_Get(doc, "start"), l->start.pos);
    l->start.turn = (f32)Json_GetNumber(Json_Get(doc, "start"), "turn", 0.0);
    l->numGates = ReadPoints(Json_Get(doc, "checkpoints"), l->gate, OWN_MAX_GATES);
    l->numStarts = ReadPoints(Json_Get(doc, "starts"), l->starts, OWN_MAX_STARTS);
    l->numPosts = ReadPoints(Json_Get(doc, "edge"), l->post, OWN_MAX_POSTS);
    x = Json_Get(doc, "ways");
    for (x = x != NULL && x->type == JSON_ARRAY ? x->child : NULL; x != NULL && l->numWays < OWN_MAX_WAYS; x = x->next) {
        if (!ReadPos(x, l->way[l->numWays])) {
            l->numWays = 0;             /* the links go by their numbers */
            break;
        }
        l->numWays++;
    }
    x = Json_Get(doc, "links");
    for (x = x != NULL && x->type == JSON_ARRAY ? x->child : NULL; x != NULL && l->numLinks < OWN_MAX_LINKS; x = x->next) {
        const JsonNode *a = Json_At(x, 0), *b = Json_At(x, 1), *c = Json_At(x, 2);

        if (a != NULL && b != NULL && a->type == JSON_NUMBER && b->type == JSON_NUMBER && a->number >= 0.0 && b->number >= 0.0 &&
            a->number < l->numWays && b->number < l->numWays && a->integer != b->integer) {
            l->link[l->numLinks][0] = (s16)a->integer;
            l->link[l->numLinks][1] = (s16)b->integer;
            l->link[l->numLinks++][2] = c != NULL && c->type == JSON_NUMBER && c->integer == 1;
        }
    }
    x = Json_Get(doc, "pickups");
    for (x = x != NULL && x->type == JSON_ARRAY ? x->child : NULL; x != NULL && l->numItems < OWN_MAX_ITEMS; x = x->next) {
        OwnPoint *p = &l->item[l->numItems];

        p->item = ItemOf(Json_GetString(x, "item", ""));
        if (p->item < 0) {
            Port_Log("levels: %s: no pickup is called \"%s\"", l->file, Json_GetString(x, "item", ""));
            continue;
        }
        p->extra = SDL_clamp((s32)Json_GetNumber(x, "back", 20.0), 2, 600);
        l->numItems += ReadPos(x, p->pos);
    }
    return NULL;
}

static void ReadText(const char *name, const char *text, size_t size, int shipped) {
    char file[64], err[160] = "";
    const char *why;
    size_t n = SDL_strlen(name);
    JsonNode *doc;
    OwnLevel *l;

    if (n < 7 || n - 6 >= sizeof(file) || SDL_strcasecmp(name + n - 6, ".jsonc") != 0) {
        return;
    }
    SDL_strlcpy(file, name, n - 6 + 1);
    if (Find(file) != NULL) {           /* the player's own was read first */
        return;
    }
    doc = Json_Parse(text, size, err, sizeof(err));
    if (doc != NULL && (l = Add()) != NULL) {
        SDL_strlcpy(l->file, file, sizeof(l->file));
        l->shipped = shipped;
        if ((why = Read(doc, l)) != NULL) {
            SDL_strlcpy(err, why, sizeof(err));
            Drop(l);
        }
    }
    if (err[0]) {
        Port_Log("levels: %s: %s", name, err);
    }
    Json_Free(doc);
}

static void ReadFile(const char *dir, const char *name, int shipped) {
    char *path = NULL, *text;
    size_t size = 0;

    if (SDL_asprintf(&path, "%s%s", dir, name) >= 0 && (text = SDL_LoadFile(path, &size)) != NULL) {
        ReadText(name, text, size, shipped);
        SDL_free(text);
    }
    SDL_free(path);
}

static char *OwnDir(void) {
    const char *env = SDL_getenv("HWVX_LEVELS_DIR");
    char *pref = env != NULL && *env ? SDL_strdup(env) : Port_PrefPath(), *dir = NULL;

    if (pref != NULL) {
        SDL_asprintf(&dir, env != NULL && *env ? "%s/" : "%slevels/", pref);
        SDL_free(pref);
    }
    return dir;
}

static void ReadDir(char *dir, int shipped) {
    int i, n = 0;
    char **names = dir != NULL ? SDL_GlobDirectory(dir, "*.jsonc", SDL_GLOB_CASEINSENSITIVE, &n) : NULL;

    for (i = 0; names != NULL && i < n; i++) {
        ReadFile(dir, names[i], shipped);
    }
    SDL_free(names);
    SDL_free(dir);
}

static void WritePoint(JsonWriter *w, const char *key, const OwnPoint *p, int what) {
    int i;

    Jw_BeginObject(w, key, 1);
    if (what == 'p') {
        Jw_String(w, "item", s_items[p->item].name);
    }
    Jw_BeginArray(w, "pos", 1);
    for (i = 0; i < 3; i++) {
        Jw_Int(w, NULL, i == 1 ? (s32)SDL_ceilf(p->pos[i]) : SDL_lroundf(p->pos[i]));    /* (never into the ground) */
    }
    Jw_EndArray(w);
    if (what == 's') {
        Jw_Int(w, "turn", SDL_lroundf(p->turn));
    } else if (what == 'c') {
        Jw_Int(w, "size", SDL_lroundf(p->size));
        if (p->extra != 0) {
            Jw_Int(w, "time", p->extra);
        }
    } else if (what == 'p' && !(s_items[p->item].use & GOAL)) {
        Jw_Int(w, "back", p->extra);
    }
    Jw_EndObject(w);
}

static void WritePoints(JsonWriter *w, const char *key, const OwnPoint *p, int n, int what) {
    int i;

    if (n == 0) {
        return;
    }
    Jw_BeginArray(w, key, 0);
    for (i = 0; i < n; i++) {
        WritePoint(w, NULL, &p[i], what);
    }
    Jw_EndArray(w);
}

static void Seconds(JsonWriter *w, const char *key, s32 ms) {
    if (ms > 0) {
        Jw_Float(w, key, (f32)(ms / 100) / 10.0f);
    }
}

static void Register(OwnLevel *l);
static void Refresh(void);

int Port_OwnLevelSave(OwnLevel *l) {
    char *dir = OwnDir(), *path = NULL;
    JsonWriter w;
    int ok;

    Jw_Init(&w);
    Jw_BeginObject(&w, NULL, 0);
    Jw_Comment(&w, "A level of the player's own (HWVX, src/game/Port_OwnLevels.c). Change it here or with the level maker.");
    Jw_Int(&w, "format_version", 1);
    Jw_String(&w, "kind", l->kind == OWN_ARENA ? "arena" : "challenge");
    Jw_String(&w, "name", l->name);
    Jw_String(&w, "world", s_worlds[l->world]);
    if (l->text[0]) {
        Jw_String(&w, "text", l->text);
    }
    if (l->after[0]) {
        Jw_String(&w, "after", l->after);
    }
    if (l->kind == OWN_CHALLENGE) {
        Seconds(&w, "time", l->time);
        if (l->medal[OWN_GOLD] > 0 || l->medal[OWN_SILVER] > 0 || l->medal[OWN_BRONZE] > 0) {
            Jw_BeginObject(&w, "medals", 1);
            Seconds(&w, "gold", l->medal[OWN_GOLD]);
            Seconds(&w, "silver", l->medal[OWN_SILVER]);
            Seconds(&w, "bronze", l->medal[OWN_BRONZE]);
            Jw_EndObject(&w);
        }
        if (l->anyOrder) {
            Jw_Bool(&w, "any_order", 1);
        }
        if (l->health > 0) {
            Jw_Int(&w, "keep_health", l->health);
        }
        Seconds(&w, "air_time", l->air);
        if (l->stunts > 0) {
            Jw_Int(&w, "stunt_points", l->stunts);
        }
        if (l->hasStart) {
            WritePoint(&w, "start", &l->start, 's');
        }
        WritePoints(&w, "checkpoints", l->gate, l->numGates, 'c');
    } else {
        WritePoints(&w, "starts", l->starts, l->numStarts, 's');
        WritePoints(&w, "edge", l->post, l->numPosts, 'e');
    }
    WritePoints(&w, "pickups", l->item, l->numItems, 'p');
    if (l->numWays > 0) {
        int i, k;

        Jw_BeginArray(&w, "ways", 1);
        for (i = 0; i < l->numWays; i++) {
            Jw_BeginArray(&w, NULL, 1);
            for (k = 0; k < 3; k++) {
                Jw_Int(&w, NULL, SDL_lroundf(l->way[i][k]));
            }
            Jw_EndArray(&w);
        }
        Jw_EndArray(&w);
        Jw_BeginArray(&w, "links", 1);
        for (i = 0; i < l->numLinks; i++) {
            Jw_BeginArray(&w, NULL, 1);
            for (k = 0; k < 2 + (l->link[i][2] != 0); k++) {
                Jw_Int(&w, NULL, l->link[i][k]);
            }
            Jw_EndArray(&w);
        }
        Jw_EndArray(&w);
    }
    Jw_EndObject(&w);
    ok = dir != NULL && !w.failed && SDL_CreateDirectory(dir) && SDL_asprintf(&path, "%s%s.jsonc", dir, l->file) >= 0 &&
         SDL_SaveFile(path, w.buf, w.len);
    if (!ok) {
        Port_Log("levels: %s not written: %s", path != NULL ? path : l->file, SDL_GetError());
    }
    Jw_Free(&w);
    SDL_free(path);
    SDL_free(dir);
    l->shipped = l->shipped && !ok;     /* (one that came with the game: the player's from now on) */
    if (ok && l->track < 0) {       /* fit to be played now: into the menus */
        Register(l);
        if (l->track >= 0) {
            Port_ContentForgetTracks();
            Refresh();
        }
    }
    return ok;
}

static void FileFor(const char *name, const OwnLevel *but, char *out, size_t size) {
    char base[56];
    OwnLevel *l;
    int n = 1;

    Slug(name, base, sizeof(base));
    SDL_strlcpy(out, base, size);
    while ((l = Find(out)) != NULL && l != but) {
        SDL_snprintf(out, size, "%s-%d", base, ++n);
    }
}

static int Remove(const OwnLevel *l) {
    char *dir = OwnDir(), *path = NULL;
    int ok = dir != NULL && SDL_asprintf(&path, "%s%s.jsonc", dir, l->file) >= 0 && SDL_RemovePath(path);

    SDL_free(path);
    SDL_free(dir);
    return ok;
}

/* ---- the menus -------------------------------------------------------------------------------- */

/* A challenge has something to win, an arena two cars. */
static int Playable(const OwnLevel *l) {
    int i, goals = 0;

    for (i = 0; i < l->numItems; i++) {
        goals += (s_items[l->item[i].item].use & GOAL) != 0;
    }
    return l->kind == OWN_ARENA ? l->numStarts >= 2
                                : l->hasStart && (l->numGates > 0 || goals > 0 || l->air > 0 || l->stunts > 0);
}

static void Register(OwnLevel *l) {
    char id[96], world[64];
    PortContentEntry e;

    if (l->track >= 0 || !Playable(l)) {
        return;
    }
    SDL_snprintf(id, sizeof(id), "uid://own-level-%s", l->file);
    SDL_snprintf(world, sizeof(world), "worlds_\\sp_\\joyride_\\world%d", l->world + 1);
    SDL_zero(e);
    e.id = id;
    e.number = -1;
    e.alias = l->kind == OWN_ARENA ? 19 : 39;       /* the mode's first: its loading screen, how it ends */
    e.def = 0;
    e.name = l->name;
    e.world = world;
    l->track = Port_ContentRegisterEntry(PORT_CONTENT_TRACK, &e);
}

/* Is what `after` names won? The game's own say so by the next one being open. */
static int Won(const char *after) {
    int i, n = 0;

    if (after[0] == 0) {
        return 1;
    }
    if (SDL_strncasecmp(after, "Challenge ", 10) == 0 && (n = SDL_atoi(after + 10)) >= 1 && n <= 18) {
        return Port_ContentUnlocked(PORT_CONTENT_TRACK, (u32)SDL_min(38 + n + 1, 56)) != 0;
    }
    if (SDL_strncasecmp(after, "Mission ", 8) == 0 && (n = SDL_atoi(after + 8)) >= 1 && n <= 14) {
        return Port_ContentUnlocked(PORT_CONTENT_TRACK, (u32)SDL_min(4 + n + 1, 18)) != 0;
    }
    for (i = 0; i < s_num; i++) {
        if (SDL_strcasecmp(s_levels[i]->name, after) == 0 || SDL_strcasecmp(s_levels[i]->file, after) == 0) {
            return s_levels[i]->best > 0;
        }
    }
    return 1;                   /* nothing of that name: not locked for good */
}

static void Refresh(void) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (s_levels[i]->track >= 0) {
            Port_ContentSetUnlocked(PORT_CONTENT_TRACK, (u32)s_levels[i]->track, (s8)Won(s_levels[i]->after));
        }
    }
}

/* Challenges in the order they open in: one after what it waits for. */
static int ByName(const void *a, const void *b) {
    const OwnLevel *x = *(OwnLevel *const *)a, *y = *(OwnLevel *const *)b;

    return SDL_strcasecmp(x->file, y->file);
}

static void Order(void) {
    int i, j, k;

    SDL_qsort(s_levels, (size_t)s_num, sizeof(s_levels[0]), ByName);
    for (k = 0; k < s_num; k++) {
        int moved = 0;

        for (i = 0; i < s_num; i++) {
            for (j = i + 1; j < s_num; j++) {
                if (s_levels[i]->after[0] && (SDL_strcasecmp(s_levels[i]->after, s_levels[j]->name) == 0 ||
                                              SDL_strcasecmp(s_levels[i]->after, s_levels[j]->file) == 0)) {
                    OwnLevel *l = s_levels[i];

                    SDL_memmove(&s_levels[i], &s_levels[i + 1], (size_t)(j - i) * sizeof(l));
                    s_levels[j] = l;
                    moved = 1;
                    break;
                }
            }
        }
        if (!moved) {
            break;
        }
    }
}

void Port_OwnLevelsInit(void) {
    char *dir = Port_ExtrasDir(), *shipped = NULL;
    int i;

    for (i = 0; i < SDL_min(Port_GadgetCount(), OWN_GADGETS); i++) {
        s_items[s_numItems].name = SDL_strlwr(SDL_strdup(Port_GadgetName(i)));
        s_items[s_numItems].pack = (u16)(OWN + i);
        s_items[s_numItems++].use = FOR_ARENA;
    }
    ReadDir(OwnDir(), 0);
    if (dir != NULL) {
        SDL_asprintf(&shipped, "%slevels/", dir);
        SDL_free(dir);
    }
    ReadDir(shipped, 1);
    for (i = 0; s_shipped[i].file[0]; i++) {
        ReadText(s_shipped[i].file, (const char *)s_shipped[i].data, s_shipped[i].size, 1);
    }
    Order();
    for (i = 0; i < s_num; i++) {
        Register(s_levels[i]);
        if (s_levels[i]->track < 0) {
            Port_Log("levels: %s is not in the menus yet: %s", s_levels[i]->file,
                     s_levels[i]->kind == OWN_ARENA ? "an arena needs two starts" : "a challenge needs a start and a goal");
        }
    }
    if (s_num > 0) {
        Port_Log("levels: %d of the port's own", s_num);
    }
    Refresh();
}

int Port_OwnLevelCount(void) {
    return s_num;
}

OwnLevel *Port_OwnLevelAt(int i) {
    return i >= 0 && i < s_num ? s_levels[i] : NULL;
}

static OwnLevel *OfTrack(s32 track) {
    int i;

    for (i = 0; track >= 0 && i < s_num; i++) {
        if (s_levels[i]->track == track) {
            return s_levels[i];
        }
    }
    return NULL;
}

OwnLevel *Port_OwnLevelNow(void) {
    return s_run.trying ? NULL : s_run.level;
}

int Port_OwnWorldNow(void) {
    s32 prog = -1, level = -1;

    StateProgressionManager_GetProgressionID(&prog, &level);
    return prog == 4 && level >= 0 && level < OWN_WORLDS && Port_ContentTrackOfLevel(4, (u32)level) < 0 ? (int)level : -1;
}

OwnLevel *Port_OwnLevelNew(int kind, int world) {
    OwnLevel *l = Add();
    char file[64];
    int n = 1;

    if (l == NULL) {
        return NULL;
    }
    l->kind = kind;
    l->world = world;
    do {
        SDL_snprintf(l->name, sizeof(l->name), "My %s %d", kind == OWN_ARENA ? "Arena" : "Challenge", n++);
        Slug(l->name, file, sizeof(file));
    } while (Find(file) != NULL);
    SDL_strlcpy(l->file, file, sizeof(l->file));
    SDL_strlcpy(l->text, kind == OWN_ARENA ? "" : "Reach every checkpoint!", sizeof(l->text));
    return l;
}

/* A level that wasn't in the menus, or is there by another name: the selects take it in anew. */
static void Relist(OwnLevel *l) {
    s32 was = l->track;

    if (was >= 0) {
        Port_ContentRename(PORT_CONTENT_TRACK, (u32)was, l->name);
    } else {
        Register(l);
    }
    if (l->track >= 0) {
        Port_ContentForgetTracks();
        Refresh();
    }
}

int Port_OwnLevelRename(OwnLevel *l, const char *name) {
    char file[64];

    if (name[0] == 0) {
        return 0;
    }
    FileFor(name, l, file, sizeof(file));
    Remove(l);
    SDL_strlcpy(l->name, name, sizeof(l->name));
    if (l->track < 0) {         /* (in the menus: its records are kept by the file's name it came with) */
        SDL_strlcpy(l->file, file, sizeof(l->file));
    }
    Relist(l);
    return Port_OwnLevelSave(l);
}

static s32 s_gone[32];          /* tracks of levels deleted since the start, + 1 */

int Port_OwnLevelOpen(u32 track) {
    int i;

    for (i = 0; i < (int)SDL_arraysize(s_gone); i++) {
        if (s_gone[i] == (s32)track + 1) {
            return 0;
        }
    }
    return OfTrack((s32)track) == NULL || !Port_OnlineActive();
}

int Port_OwnLevelDelete(OwnLevel *l) {
    int ok = Remove(l), i;

    if (l->track >= 0) {        /* its place in the menus stays till the game starts again: closed */
        for (i = 0; i < (int)SDL_arraysize(s_gone); i++) {
            if (s_gone[i] == 0) {
                s_gone[i] = l->track + 1;
                break;
            }
        }
        Port_ContentSetUnlocked(PORT_CONTENT_TRACK, (u32)l->track, 0);
    }
    Drop(l);
    return ok;
}

/* ---- the level file it is played by ------------------------------------------------------------- */

typedef struct Text {
    char *s;
    size_t n, cap;
} Text;

static void Put(Text *t, const char *fmt, ...) {
    va_list a, b;
    int n;

    va_start(a, fmt);
    va_copy(b, a);
    n = SDL_vsnprintf(NULL, 0, fmt, a);
    va_end(a);
    if (n >= 0 && t->n + (size_t)n + 1 > t->cap) {
        size_t cap = (t->n + (size_t)n + 1) * 2;
        char *s = SDL_realloc(t->s, cap);

        if (s == NULL) {
            va_end(b);
            return;
        }
        t->s = s;
        t->cap = cap;
    }
    if (n >= 0) {
        SDL_vsnprintf(t->s + t->n, t->cap - t->n, fmt, b);
        t->n += (size_t)n;
    }
    va_end(b);
}

/* A record of the level's own: its bytes, its links as JSON ("[offset, LINK], ..."). */
static void Part(Text *t, const char *id, const char *kind, const void *data, size_t size, const char *links) {
    const u8 *b = data;
    size_t i;

    Put(t, "%s{\"id\":\"%s\",\"kind\":\"%s\",\"hex\":\"", t->s[t->n - 1] == '[' ? "" : ",\n", id, kind);
    for (i = 0; i < size; i++) {
        Put(t, "%02x", b[i]);
    }
    Put(t, "\",\"links\":[%s]}", links != NULL ? links : "");
}

#define CAR "{\"root\":\"world\",\"index\":0,\"steps\":[[\"p\",12]]}"
#define SLOT(id) "{\"slot\":\"" id "\"}"
#define PART(id) "{\"part\":\"" id "\"}"
#define SCREEN(trigger, steps) "{\"root\":\"mode\",\"index\":" #trigger ",\"steps\":[" steps "]}"

/* A text a script or an objective names: a table of one string. room: bytes kept for a longer one. */
static void String(Text *t, const char *id, const char *text, size_t room) {
    char buf[160], sub[64], link[96];
    u32 zero[2] = { 0, 0 };
    size_t n = SDL_strlen(text) + 1;

    SDL_zeroa(buf);
    SDL_strlcpy(buf, text, sizeof(buf));
    n = SDL_min(SDL_max((SDL_min(n, sizeof(buf)) + 3) & ~(size_t)3, room), sizeof(buf));
    SDL_snprintf(sub, sizeof(sub), "%s/0", id);
    SDL_snprintf(link, sizeof(link), "[0," PART("%s") "]", sub);
    Part(t, sub, "data", buf, n, NULL);
    Part(t, id, "data", zero, sizeof(zero), link);
}

typedef struct Act {
    u32 type;
    u32 wait;                   /* ms */
    const char *links;          /* of its data */
    u32 words[20];
    int n;
} Act;

/* A trigger, its actions run `count` times. guard: only while the variable "done" is 0. */
static void Rule(Text *t, const char *id, u32 type, const u32 *param, int numParam, const char *paramLinks, int guard,
                 const Act *acts, int numActs, u32 count) {
    char sub[96], links[1024];
    Trigger tr;
    TriggerAction a[12];
    int i;

    SDL_zero(tr);
    tr.type = type;
    tr.numActions = (u32)numActs;
    tr.numConditions = guard ? 1 : 0;
    SDL_snprintf(links, sizeof(links), "[20," PART("%s/a") "]", id);
    if (numParam > 0) {
        SDL_snprintf(links + SDL_strlen(links), sizeof(links) - SDL_strlen(links), ",[4," PART("%s/p") "]", id);
    }
    if (guard) {
        SDL_snprintf(links + SDL_strlen(links), sizeof(links) - SDL_strlen(links), ",[12," PART("%s/c") "]", id);
    }
    Part(t, id, "trigger", &tr, sizeof(tr), links);
    if (numParam > 0) {
        SDL_snprintf(sub, sizeof(sub), "%s/p", id);
        Part(t, sub, "data", param, (size_t)numParam * 4, paramLinks);
    }
    if (guard) {
        static const u32 is0[5] = { 1, 0, 0, 0, 0x16 };

        SDL_zero(tr);
        tr.type = TRIGGER_VARIABLE_VALUE_CHECK;
        SDL_snprintf(sub, sizeof(sub), "%s/c", id);
        SDL_snprintf(links, sizeof(links), "[4," PART("%s/cp") "]", id);
        Part(t, sub, "data", &tr, sizeof(tr), links);
        SDL_snprintf(sub, sizeof(sub), "%s/cp", id);
        Part(t, sub, "data", is0, sizeof(is0), "[4," SLOT("v/done") "]");
    }
    SDL_zeroa(a);
    links[0] = 0;
    for (i = 0; i < numActs; i++) {
        a[i].type = acts[i].type;
        a[i].delayInit = acts[i].wait;
        a[i].count = count;
        a[i].delay = acts[i].wait;
        SDL_snprintf(links + SDL_strlen(links), sizeof(links) - SDL_strlen(links), "%s[%d," PART("%s/%d") "]",
                     i ? "," : "", i * (int)sizeof(TriggerAction) + 4, id, i);
    }
    SDL_snprintf(sub, sizeof(sub), "%s/a", id);
    Part(t, sub, "data", a, (size_t)numActs * sizeof(a[0]), links);
    for (i = 0; i < numActs; i++) {
        SDL_snprintf(sub, sizeof(sub), "%s/%d", id, i);
        Part(t, sub, "data", acts[i].words, (size_t)acts[i].n * 4, acts[i].links);
    }
}

enum { PAUSE = 7, RESUME = 8, SPAWN_HOLD = 9, SHOW = 0x17, LOCK = 0x22, UNLOCK = 0x23, SET = 0x11, EQUAL = 0x16 };

#define ACT_HUD(on, ms) { ACTION_HUD_CHANGE_MODE, ms, NULL, { 1, on }, 2 }
#define ACT_CLOCK(run, ms) { ACTION_TIMER_CHANGE_MODE, ms, "[12," SLOT("t/clock") "]", { SHOW, run, 1, 0 }, 4 }
#define ACT_SCREEN(link, ms) { ACTION_INTERFACE_PLAY, ms, "[0," link "]", { 0 }, 1 }
#define ACT_CONTROL(how, ms) { ACTION_VEHICLE_CHANGE_CONTROL, ms, "[12," CAR "]", { how, 0, 1, 0 }, 4 }
#define ACT_SET(var, ms) { ACTION_VARIABLE_CHANGE_VALUE, ms, "[8," SLOT(var) "]", { SET, 1, 0, 0, 0x3F800000 }, 5 }
/* the camera round the car */
#define ACT_ROUND(ms) { ACTION_CAMERA_SET_TARGETS, ms, "[28," CAR "],[48," CAR "]", \
    { 0, 0x1C, 0x42D20000, 0x41900000, 0x3F000000, 0x3F800000, 1, 0, 0x41200000, 0x41200000, 0, 1, 0, 0, 0, 0, 0x1F }, 17 }

/* the world's song goes on to its main part */
#define ACT_MUSIC(order, ms) { ACTION_MUSIC_CHANGE, ms, NULL, { 0x3F800000, 0, 0x3F800000, 0, 0x3F800000, 0, 0x29, order, 0x28, 0 }, 10 }
static const u8 s_song[OWN_WORLDS] = { 31, 10, 2, 2, 2 };      /* where that is, as its free roam has it */

/* What a world's own triggers do that is scenery and music, not its free roam's rules. */
static int Scenery(const Trigger *t) {
    u32 i;

    for (i = 0; i < t->numActions; i++) {
        switch (GETP(t->actions)[i].type) {
        case ACTION_AIRBOX_CHANGE_MODE:
        case ACTION_DESTRUCTIBLE_CHANGE_MODE:
        case ACTION_FX_POINT_CHANGE_MODE:
        case ACTION_MOVEABLE_CHANGE_MODE:
        case ACTION_MUSIC_CHANGE:
        case ACTION_MUSIC_SET_SONG:
        case ACTION_SPEAKER_CHANGE_MODE:
        case ACTION_VERTEX_COLOR_SEQ_CHANGE_MODE:
        case ACTION_VEHICLE_TELEPORT:
        case ACTION_SCRIPT_LIGHT_CHANGE_MODE:
        case ACTION_CREATURE_CHANGE_MODE:
            break;
        default:
            return 0;
        }
    }
    return t->numActions > 0;
}

static void Base(Text *t, DataPack *pack) {
    World *w = (World *)GETP(pack->base);
    const Trigger *tr = (const Trigger *)GETP(pack->triggers);
    u32 i, j;

    Put(t, ",\n\"baseTriggers\":[");
    for (i = 0; i < pack->numTriggers; i++) {
        if (Scenery(&tr[i])) {
            Put(t, "%s%u", t->s[t->n - 1] == '[' ? "" : ",", (unsigned)i);
        }
    }
    Put(t, "],\n\"removes\":[");
    for (i = 0; i < w->numQuads; i++) {     /* the free roam's ten gears and its key */
        const QuadContents *c = GETP(GETP(w->quads)[i].contents);

        for (j = 0; c != NULL && j < c->numItems; j++) {
            u32 id = GETP(c->items)[j].id;

            if ((id >= 19 && id <= 24) || (id >= 52 && id <= 56)) {
                Put(t, "%s{\"kind\":\"item\",\"path\":\"World/0/quads/%u/contents/items/%u\",\"target\":{\"root\":\"world\","
                       "\"index\":0,\"steps\":[[\"p\",36],[\"a\",%u],[\"p\",48],[\"p\",24],[\"a\",%u]]}}",
                    t->s[t->n - 1] == '[' ? "" : ",\n", (unsigned)i, (unsigned)j, (unsigned)(i * sizeof(WorldQuad)),
                    (unsigned)(j * sizeof(QuadItem)));
            }
        }
    }
    for (i = 0; i < w->numObjectives; i++) {
        Put(t, "%s{\"kind\":\"objective\",\"path\":\"World/0/objectives/%u\",\"target\":{\"root\":\"world\",\"index\":0,"
               "\"steps\":[[\"p\",92],[\"a\",%u]]}}", t->s[t->n - 1] == '[' ? "" : ",\n", (unsigned)i, (unsigned)(i * sizeof(WorldObjective)));
    }
    Put(t, "]");
}

static void Hex(const void *data, size_t size, char *out) {
    size_t i;

    for (i = 0; i < size; i++) {
        SDL_snprintf(out + i * 2, 3, "%02x", ((const u8 *)data)[i]);
    }
}

/* Player 1's start, moved. */
static void Start(Text *t, const OwnPoint *p) {
    char pos[32], turn[16];
    f32 r = p->turn * (SDL_PI_F / 180.0f);

    Hex(p->pos, 12, pos);
    Hex(&r, 4, turn);
    Put(t, "{\"target\":" CAR ",\"offset\":0,\"hex\":\"%s\"},{\"target\":" CAR ",\"offset\":20,\"hex\":\"%s\"}", pos, turn);
}

static void Clock(Text *t, s32 time) {
    static const u32 mode = SHOW | PAUSE << 8;
    WorldTimer clock;
    u32 var[4] = { 0x00F90000, 0, 0, 0 };

    Part(t, "t/clock/mode", "data", &mode, 4, NULL);
    SDL_zero(clock);
    clock.active = 1;
    clock.type = 12;
    clock.countUp = time <= 0;
    clock.time = (f32)SDL_max(time, 0);
    Part(t, "t/clock", "timer", &clock, sizeof(clock), "[12," PART("t/clock/mode") "]");
    Part(t, "v/done", "variable", var, sizeof(var), NULL);
    var[0] = 0x00F80000;
    Part(t, "v/briefed", "variable", var, sizeof(var), NULL);
    var[0] = 0x00F70000;
    Part(t, "v/lost", "variable", var, sizeof(var), NULL);
    var[0] = 0x00F60000;
    Part(t, "v/goal", "variable", var, sizeof(var), NULL);
}

static void Goal(Text *t, const char *id, u8 hud, const char *text, const char *done) {
    char sub[48], links[256];
    WorldObjectiveInfo info;
    u32 el[2] = { 0, 0 };

    SDL_zero(info);
    info.mode = SHOW;
    info.id = hud;
    SDL_snprintf(sub, sizeof(sub), "%s/info", id);
    SDL_snprintf(links, sizeof(links), "[12," PART("v/briefed") "],[20," PART("%s") "],[24," PART("%s") "]", text, done);
    Part(t, sub, "data", &info, sizeof(info), links);
    SDL_snprintf(links, sizeof(links), "[4," PART("%s") "]", sub);
    Part(t, id, "element", el, sizeof(el), links);
}

/* The challenge: as its first retail level goes (tools/level-samples/joyride-dash), with the referee's word for
 * its goal, and for its end. */
#define INTRO SCREEN(18, "[\"p\",4],[\"p\",0]")
#define LIGHTS SCREEN(18, "[\"p\",20],[\"p\",4],[\"p\",0]")
#define COMPLETE SCREEN(15, "[\"p\",20],[\"a\",96],[\"p\",4],[\"p\",0]")
#define FAILED SCREEN(15, "[\"p\",20],[\"a\",288],[\"p\",4],[\"p\",4]")
static void Challenge(Text *t, const OwnLevel *l) {
    static const Act start[] = {
        { ACTION_PRINT_DEBUG_STRING, 0, "[8," PART("s/blank") "]", { 4, 60, 0 }, 3 },
        ACT_ROUND(0),
        { ACTION_CAMERA_SET_TARGETS, 3500, "[12," CAR "],[32," CAR "]", { 0, 0x1E, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0x1F }, 13 },
        ACT_HUD(0, 0),
        { ACTION_VEHICLE_CHANGE_MODE, 0, "[8," CAR "]", { SPAWN_HOLD, 1, 0 }, 3 },
        ACT_SCREEN(INTRO, 2000),
        ACT_CLOCK(PAUSE, 0),
    };
    const Act go[] = {
        ACT_SCREEN(LIGHTS, 0), ACT_HUD(1, 1000), ACT_CONTROL(LOCK, 0), ACT_CONTROL(UNLOCK, 3500), ACT_CLOCK(RESUME, 3500),
        ACT_MUSIC(s_song[l->world], 3500),
    };
    static const Act won[] = {
        ACT_SET("v/done", 0), ACT_SET("v/briefed", 0), ACT_CLOCK(PAUSE, 0), ACT_CONTROL(LOCK, 1000), ACT_ROUND(0), ACT_HUD(0, 200),
        ACT_SCREEN(COMPLETE, 4000),
    };
    static const Act lost[] = {
        ACT_SET("v/done", 0), ACT_CLOCK(PAUSE, 0), ACT_SCREEN(FAILED, 2000), ACT_CONTROL(LOCK, 0), ACT_ROUND(0), ACT_HUD(0, 200),
    };
    static const u32 is1[5] = { 1, 0, 0, 0x3F800000, EQUAL }, none = 0;
    char brief[128], more[128], a[16], b[16], c[16];

    SDL_strlcpy(brief, l->text[0] ? l->text : l->name, sizeof(brief));
    more[0] = 0;
    Port_OwnTimeText(l->medal[OWN_GOLD], a, sizeof(a));
    Port_OwnTimeText(l->medal[OWN_SILVER], b, sizeof(b));
    Port_OwnTimeText(l->medal[OWN_BRONZE], c, sizeof(c));
    if (l->best > 0) {
        Port_OwnTimeText(l->best, a, sizeof(a));
        SDL_snprintf(more, sizeof(more), "Your best: %s", a);
        if (l->medalWon < OWN_GOLD && l->medal[l->medalWon + 1] > 0) {
            Port_OwnTimeText(l->medal[l->medalWon + 1], b, sizeof(b));
            SDL_snprintf(more, sizeof(more), "Your best: %s   %c%s: %s", a, SDL_toupper(s_medals[l->medalWon + 1][0]),
                         s_medals[l->medalWon + 1] + 1, b);
        }
    } else if (l->medal[OWN_GOLD] > 0 && l->medal[OWN_SILVER] > 0 && l->medal[OWN_BRONZE] > 0) {
        SDL_snprintf(more, sizeof(more), "Gold %s  Silver %s  Bronze %s", a, b, c);
    }
    Clock(t, l->time);
    String(t, "s/blank", "     ", 0);
    String(t, "s/brief", brief, 0);
    String(t, "s/result", brief, 96);
    Goal(t, "o/brief", 1, "s/brief", "s/result");
    if (more[0]) {
        String(t, "s/more", more, 0);
        Goal(t, "o/more", 2, "s/more", "s/blank");
    }
    Rule(t, "r/start", TRIGGER_LEVEL_START, NULL, 0, NULL, 0, start, (int)SDL_arraysize(start), 1);
    Rule(t, "r/go", TRIGGER_INTERFACE_END, &none, 1, "[0," INTRO "]", 0, go, (int)SDL_arraysize(go), 1);
    Rule(t, "r/won", TRIGGER_VARIABLE_VALUE_CHECK, is1, 5, "[4," SLOT("v/goal") "]", 1, won, (int)SDL_arraysize(won), 1);
    Rule(t, "r/lost", TRIGGER_VARIABLE_VALUE_CHECK, is1, 5, "[4," SLOT("v/lost") "]", 1, lost, (int)SDL_arraysize(lost), 1);
    Put(t, "],\n\"patches\":[");
    Start(t, &l->start);
    Put(t, "],\n\"appends\":[{\"record\":{\"root\":\"world\",\"index\":0,\"steps\":[]},\"pointer\":92,\"count\":88,\"elemSize\":8,"
           "\"what\":\"World/0/objectives\",\"elems\":[{\"part\":\"o/brief\"}%s]}]", more[0] ? ",{\"part\":\"o/more\"}" : "");
}

/* The arena: as the first retail one's rounds go (bat1_l1's five triggers), for all its cars. The rounds, the time
 * and the target stay what the battle's menu says. */
#define RESULTS SCREEN(0, "[\"p\",4],[\"p\",0]")
#define COUNTDOWN SCREEN(0, "[\"p\",20],[\"a\",72],[\"p\",4],[\"p\",0]")
static int ArenaCars(const OwnLevel *l) {
    return 1 + 3 + (l->numStarts - 1);      /* the player's, ports 2-4, one for an opponent at every other start */
}

static void Arena(Text *t, const OwnLevel *l) {
    char links[OWN_MAX_STARTS * 64 + 256];
    int i, cars = ArenaCars(l);
    Act lock, unlock, unlockNow;
    static const u32 none = 0;

    SDL_strlcpy(links, "[12," CAR "]", sizeof(links));
    for (i = 1; i < cars; i++) {
        SDL_snprintf(links + SDL_strlen(links), sizeof(links) - SDL_strlen(links), ",[%d,{\"append\":0,\"elem\":%d,\"add\":0}]",
                     12 + i * 4, i - 1);
    }
    SDL_zero(lock);
    lock.type = ACTION_VEHICLE_CHANGE_CONTROL;
    lock.links = links;
    lock.words[0] = LOCK;
    lock.words[2] = (u32)cars;
    lock.n = 3 + cars;
    unlock = lock;
    unlock.words[0] = UNLOCK;
    unlock.wait = 3500;
    unlockNow = unlock;
    Clock(t, 1);
    {
        const Act start[] = {
            ACT_SCREEN(COUNTDOWN, 0), lock, unlock, ACT_HUD(0, 0), ACT_HUD(1, 1000), ACT_CLOCK(PAUSE, 0), ACT_CLOCK(RESUME, 3500),
            { ACTION_CODE_VARIABLE_MODIFY_VALUE, 0, NULL, { SET, 0x12C, 0, 0, 0x3F800000 }, 5 },
            ACT_MUSIC(s_song[l->world], 3500),
        };
        const Act over[] = { ACT_HUD(0, 0), lock, ACT_CLOCK(PAUSE, 0), ACT_SCREEN(RESULTS, 3000) };
        const Act again[] = {
            { ACTION_RESET_GAME_ROUND, 0, NULL, { 1, 1, 1 }, 3 },
            ACT_HUD(1, 1000), unlockNow, ACT_SCREEN(COUNTDOWN, 0), ACT_CLOCK(RESUME, 3500),
        };

        Rule(t, "r/start", TRIGGER_LEVEL_START, NULL, 0, NULL, 0, start, (int)SDL_arraysize(start), 0xFFFFFFFF);
        Rule(t, "r/round", TRIGGER_GAME_ROUND_X_COMPLETE, NULL, 0, NULL, 0, over, (int)SDL_arraysize(over), 0xFFFFFFFF);
        Rule(t, "r/over", TRIGGER_GAME_ROUNDS_COMPLETE, NULL, 0, NULL, 0, over, (int)SDL_arraysize(over), 0xFFFFFFFF);
        Rule(t, "r/again", TRIGGER_INTERFACE_END, &none, 1, "[0," RESULTS "]", 0, again, (int)SDL_arraysize(again), 0xFFFFFFFF);
    }
    Put(t, "],\n\"patches\":[");
    Start(t, &l->starts[0]);
    Put(t, "],\n\"appends\":[{\"record\":{\"root\":\"world\",\"index\":0,\"steps\":[]},\"pointer\":12,\"count\":8,\"elemSize\":%d,"
           "\"what\":\"World/0/tileCars\",\"elems\":[", (int)sizeof(TileCar));
    for (i = 1; i < cars; i++) {
        /* players 2 to 4 at starts 2 to 4, as far as there are any; the opponents from the last start on, so that
         * a full arena and a second player don't meet at one; beside each other where they do */
        int human = i <= 3, at = human ? SDL_min(i, l->numStarts - 1) : l->numStarts - 1 - (i - 4);
        const OwnPoint *p = &l->starts[at];
        f32 r = p->turn * (SDL_PI_F / 180.0f), side = human ? 14.0f * (f32)(i - at + 1) : 0.0f, range[2] = { 500.0f, 1000.0f }, pos[3];
        char h[4][32];

        pos[0] = p->pos[0] + SDL_cosf(r) * side;
        pos[1] = p->pos[1];
        pos[2] = p->pos[2] - SDL_sinf(r) * side;
        Hex(pos, 12, h[0]);
        Hex(&r, 4, h[1]);
        Hex(range, 8, h[2]);
        Put(t, "%s{\"fromPort\":1,\"set\":[[0,\"%s\"],[20,\"%s\"],[48,\"ffffffff\"],[52,\"00\"],[53,\"%02x\"],[55,\"20\"],[56,\"%s\"]]}",
            i > 1 ? ",\n" : "", h[0], h[1], human ? i + 1 : 6, h[2]);
    }
    Put(t, "]}]");
}

char *Port_OwnLevelText(s32 track, DataPack *pack) {
    OwnLevel *l = OfTrack(track);
    Text t = { NULL, 0, 0 };

    SDL_zero(s_run);
    if (l == NULL || pack == NULL || GETP(pack->base) == NULL) {
        return NULL;
    }
    Put(&t, "{\"format\":\"hwvx-level\",\"format_version\":1,\"id\":\"uid://own-level-%s\",\"world\":\"worlds_\\\\sp_\\\\joyride_\\\\world%d\","
            "\n\"modeWorld\":\"%s\"", l->file, l->world + 1,
        l->kind == OWN_ARENA ? "worlds_\\\\mp_\\\\battle_\\\\bat1_l1" : "worlds_\\\\sp_\\\\chal1_\\\\ch1_l2");
    Base(&t, pack);
    Put(&t, ",\n\"parts\":[");
    if (l->kind == OWN_ARENA) {
        Arena(&t, l);
    } else {
        Challenge(&t, l);
    }
    Put(&t, "}\n");
    return t.s;
}

void Port_OwnLevelApplied(s32 track) {
    OwnLevel *l = OfTrack(track);
    World *w = WORLD(), *mode = Port_LevelModeWorld();
    u32 i;

    if (l == NULL || w == NULL || w->numTimers == 0 || w->numVariables < 2) {
        return;
    }
    SDL_zero(s_run);
    s_run.level = l;
    s_run.clock = GETP(GETP(w->timers)[w->numTimers - 1]);
    s_run.lost = GETP(GETP(w->variables)[w->numVariables - 2]);
    s_run.goal = GETP(GETP(w->variables)[w->numVariables - 1]);
    if (l->kind == OWN_ARENA && mode != NULL && mode->numTileCars > 0) {
        /* the opponents fight: the arena's own cars' scripts, not the free roam's */
        const TileCar *from = GETP(mode->tileCars);

        for (i = 1; i < w->numTileCars; i++) {
            SDL_memcpy(GETP(w->tileCars)[i].scripts, from->scripts, sizeof(from->scripts));
        }
    }
    if (l->kind == OWN_CHALLENGE) {
        for (i = 0; i < w->numObjectives; i++) {
            WorldObjectiveInfo *info = GETP(GETP(w->objectives)[i].info);

            if (info != NULL && info->id == 1 && info->mode == SHOW && GETP(info->doneText) != NULL) {
                s_run.result = GETP(GETP(info->doneText)[0]);
            }
        }
    }
}

static int Within(const OwnLevel *l, f32 x, f32 z);

/* ---- the pickups ------------------------------------------------------------------------------------ */

static ItemRecord *Record(const char *itemPack, u32 pack) {
    if (pack >= SDL_arraysize(s_record)) {
        return NULL;
    }
    if (s_record[pack] == NULL) {
        u32 real = pack >= OWN ? Port_ContentItemPack(Port_GadgetItem((int)pack - OWN)) : pack;
        s32 slot = FileStreaming_LoadDataPack((void *)(itemPack != NULL ? itemPack : "HW_Items"), 2, real, 0);
        DataPack *p = slot >= 0 ? FileStreaming_InitializeDataPack((u32)slot, 2, 1) : NULL;

        if (p != NULL) {
            s_record[pack] = (ItemRecord *)DataPack_GetScript(p, (s32)real);
        } else {
            Port_Log("levels: pickup pack %u did not load", (unsigned)pack);
        }
    }
    return s_record[pack];
}

static const char *s_itemPack;

/* A name of s_items', or another gadget's (its file's name). */
static int Named(const char *name) {
    int i = ItemOf(name);

    if (i < 0) {
        for (i = 0; i < Port_GadgetCount(); i++) {
            if (SDL_strcasecmp(Port_GadgetKey(i), name) == 0) {
                return ItemOf(s_items[18 + i].name);
            }
        }
        i = -1;
    }
    return i;
}

void Port_OwnItemWanted(const char *name) {
    int i = Named(name), k;

    if (i >= 0 && s_items[i].pack != ANY) {
        Record(s_itemPack, s_items[i].pack);
    }
    for (k = 0; i >= 0 && s_items[i].pack == ANY && k < OWN + Port_GadgetCount(); k = k == 11 ? OWN : k + 1) {
        if (k > 1) {                            /* (not the ripper wheels, which are the car's, nor a repair) */
            Record(s_itemPack, (u32)k);
        }
    }
}

struct ItemRecord *Port_OwnItemRecord(const char *name) {
    int i = Named(name), k, n = 0;
    u32 on[12 + OWN_GADGETS];

    if (i < 0 || s_items[i].pack != ANY) {
        return i >= 0 ? s_record[s_items[i].pack] : NULL;
    }
    for (k = 2; k < OWN + Port_GadgetCount(); k = k == 11 ? OWN : k + 1) {
        if (s_record[k] != NULL && s_record[k]->type == ITEM_TYPE_WILDCARD) {
            on[n++] = (u32)k;
        }
    }
    return n > 0 ? s_record[on[RandomNumberGenerator_GetRandomInteger(0, n - 1)]] : NULL;
}

static void Spawns(const OwnLevel *l) {
    int i;

    for (i = 0; i < OWN_MAX_ITEMS; i++) {
        SDL_zero(s_spawn[i]);
        s_spawn[i].of = l != NULL && i < l->numItems ? i : -1;
    }
}

static const char *WorldPath(int world) {
    static char path[48];

    SDL_snprintf(path, sizeof(path), "worlds_\\sp_\\joyride_\\world%d", world + 1);
    return path;
}

static int InTheRing(const f32 *pos) {
    return s_run.level == NULL || s_run.level->numPosts < 3 || Within(s_run.level, pos[0], pos[2]);
}

/* The arena's own roads for its opponents, in place of the world's: its ways within the edge; without any those the
 * game's missions there have (Port_Rivals.c), or a straight line between all starts and pickups that are near each
 * other. */
static void Roads(const OwnLevel *l) {
    enum { MAX = OWN_MAX_WAYS, EACH = 12 };
    static NavData s_nav;
    static NavPoint s_points[MAX];
    static s32 s_next[MAX][EACH], s_prev[MAX][EACH];
    static f32 s_costs[MAX][EACH];
    s16 at[MAX];
    int i, k, n = 0, own = l->numWays >= 4;

    if (!own && Port_RoadsOfTheGame(WORLD(), WorldPath(l->world), InTheRing) >= 8) {
        return;
    }
    SDL_zeroa(s_points);
    for (i = 0; i < (own ? l->numWays : l->numStarts + l->numItems) && n < MAX; i++) {
        const f32 *p = own ? l->way[i] : i < l->numStarts ? l->starts[i].pos : l->item[i - l->numStarts].pos;
        NavPoint *q = &s_points[n];

        at[i] = -1;
        if (l->numPosts >= 3 && !Within(l, p[0], p[2])) {
            continue;
        }
        at[i] = (s16)n;
        q->pos.x = p[0];
        q->pos.y = p[1];
        q->pos.z = p[2];
        q->pos.w = 1.0f;
        q->radius = 30.0f;
        q->index = n++;
        q->chance = 100;
        q->enabled = 1;
        q->nextWayPoint = -1;
        SETP(q->next, s_next[q->index]);
        SETP(q->prev, s_prev[q->index]);
        SETP(q->prevCosts, s_costs[q->index]);
    }
    for (i = 0; i < (own ? l->numLinks * 2 : n * n); i++) {
        int a = own ? at[l->link[i / 2][i % 2]] : i / n, b = own ? at[l->link[i / 2][1 - i % 2]] : i % n;
        NavPoint *p, *q;
        f32 x, y, z, d;

        if (a < 0 || b < 0 || a == b || (own && i % 2 == 1 && l->link[i / 2][2])) {
            continue;
        }
        p = &s_points[a];
        q = &s_points[b];
        x = p->pos.x - q->pos.x;
        y = p->pos.y - q->pos.y;
        z = p->pos.z - q->pos.z;
        d = SDL_sqrtf(x * x + y * y + z * z);
        for (k = 0; k < (int)p->numNext && s_next[a][k] != b; k++) {
        }
        if (k < (int)p->numNext || p->numNext >= EACH || q->numPrev >= EACH || (!own && d > 350.0f)) {
            continue;
        }
        s_next[a][p->numNext++] = b;
        s_costs[b][q->numPrev] = d;
        s_prev[b][q->numPrev++] = a;
    }
    if (n < 2) {
        return;
    }
    SETP(s_nav.nodes, s_points);
    s_nav.numNodes = (u32)n;
    s_nav.firstWayPoint = -1;
    SETP(WORLD()->nav, &s_nav);
    Port_Log("levels: %s: its opponents have %d ways to drive%s", l->file, n, own ? "" : " (made up from its starts and pickups)");
}

/* Has the battle's menu this weapon off? */
static int WeaponOff(u32 pack) {
    return (pack < 12 || pack >= OWN) && Port_BattleItemsIsOff(pack >= OWN ? Port_GadgetItem((int)pack - OWN) : pack);
}

void Port_OwnLevelWorld(const char *itemPack) {
    OwnLevel *l = s_run.level;
    int i, k, none = GameSettings_GetCodeVariable(0x134, 0) == 0;

    SDL_zeroa(s_record);
    s_itemPack = itemPack;
    Spawns(NULL);
    Port_LevelMakerWorld();
    if (Port_LevelMakerOn() && Port_OwnWorldNow() >= 0) {   /* what a drive in the maker can need */
        for (i = 0; i < s_numItems; i++) {
            if (s_items[i].use & FOR_CHALLENGE) {
                Record(itemPack, s_items[i].pack);
            }
        }
        return;
    }
    if (l == NULL) {
        return;
    }
    if (l->kind == OWN_ARENA) {
        Roads(l);
    }
    if (l->kind == OWN_CHALLENGE) {
        Record(itemPack, PASSED);
    } else if (none) {          /* the battle's menu: no weapons */
        return;
    }
    for (i = 0; i < l->numItems; i++) {
        if (s_items[l->item[i].item].pack != ANY) {
            Record(itemPack, s_items[l->item[i].item].pack);
            continue;
        }
        for (k = 0; k < OWN + Port_GadgetCount(); k = k == 11 ? OWN : k + 1) {
            if (!WeaponOff((u32)k)) {
                Record(itemPack, (u32)k);
            }
        }
    }
    Spawns(l);
}

/* A pickup's kind now: a weapon at random among those the battle's menu leaves on. */
static ItemRecord *Pick(const OwnPoint *p) {
    u32 pack = s_items[p->item].pack, on[12 + OWN_GADGETS];
    int k, n = 0;

    if (pack != ANY) {
        return WeaponOff(pack) ? NULL : s_record[pack];
    }
    for (k = 0; k < OWN + Port_GadgetCount(); k = k == 11 ? OWN : k + 1) {
        if (s_record[k] != NULL && !WeaponOff((u32)k)) {
            on[n++] = (u32)k;
        }
    }
    return n > 0 ? s_record[on[RandomNumberGenerator_GetRandomInteger(0, n - 1)]] : NULL;
}

static void LetGo(struct Spawn *h) {
    Thing *thing = (Thing *)GETP(h->spawn.thing);

    h->live = 0;
    if (thing != NULL) {
        THING_VFN(thing, THING_V_RELEASE, void (*)(void *))(thing);
        SETP(h->spawn.thing, NULL);
    }
}

void Port_OwnLevelRestart(void) {
    int i;

    Port_MedalsRestart();
    for (i = 0; i < OWN_MAX_ITEMS; i++) {
        if (s_spawn[i].of >= 0) {
            LetGo(&s_spawn[i]);
            s_spawn[i].wait = 0;
            s_spawn[i].taken = 0;
        }
    }
}

int Port_OwnLevelOwns(const ItemThing *item) {
    const u8 *p = (const u8 *)GETP(item->spawner);

    return p >= (const u8 *)s_spawn && p < (const u8 *)(s_spawn + OWN_MAX_ITEMS);
}

static void Effect(u32 debris, const Vector4 *pos) {
    DebrisParams p __attribute__((aligned(16)));

    if (debris == 0) {
        return;
    }
    SDL_zero(p);
    p.debris = debris;
    p.pos = *pos;
    p.quat.w = 1.0f;
    ThingManager_DARYL_CreateThing(THING_TYPE_EVENT_SEQ, &p);
}

static void Taken(CarA *car, struct Spawn *h, const OwnPoint *p) {
    const int kind = p->item;
    char text[60];

    if (s_items[kind].use & GOAL) {
        h->taken = 1;
        s_run.goals++;
        SDL_snprintf(text, sizeof(text), "Gear %d of %d", s_run.goals, s_run.numGoals);
        Port_OwnSay(car, text);
    }
    if (s_items[kind].seconds != 0) {
        if (s_run.level->time > 0) {
            s_run.left = SDL_max(s_run.left + s_items[kind].seconds * 1000, 1);
            if (s_run.clock != NULL) {
                s_run.clock->time = (f32)s_run.left;
            }
        }
        SDL_snprintf(text, sizeof(text), "%+d seconds", s_items[kind].seconds);
        Port_OwnSay(car, text);
    }
}

static f32 Away(const CarA *car, const f32 *pos) {
    f32 x = car->base.pos.x - pos[0], y = car->base.pos.y - pos[1], z = car->base.pos.z - pos[2];

    return x * x + y * y + z * z;
}

static void Pickups(CarA *car) {
    int i;

    for (i = 0; i < OWN_MAX_ITEMS; i++) {
        struct Spawn *h = &s_spawn[i];
        const OwnPoint *p = h->of >= 0 && h->of < s_run.level->numItems ? &s_run.level->item[h->of] : NULL;
        ItemParams params __attribute__((aligned(16)));
        ItemRecord *record;
        ItemThing *thing;
        f32 away;

        if (p == NULL || h->taken) {
            continue;
        }
        away = Away(car, p->pos);
        if (GETP(h->spawn.thing) != NULL) {
            h->live = 1;
            if (away > (f32)FAR * FAR && s_run.level->kind == OWN_CHALLENGE) {
                LetGo(h);
            }
            continue;
        }
        if (h->live) {              /* it was there: a car has it */
            h->live = 0;
            h->wait = p->extra * 1000;
            Taken(car, h, p);
            continue;
        }
        h->wait -= h->wait > 0 ? g_iDeltaTimeMS : 0;
        if (h->wait > 0 || (away > (f32)NEAR * NEAR && s_run.level->kind == OWN_CHALLENGE) || (record = Pick(p)) == NULL) {
            continue;
        }
        h->spawn.pos.x = p->pos[0];
        h->spawn.pos.y = p->pos[1];
        h->spawn.pos.z = p->pos[2];
        h->spawn.pos.w = 1.0f;
        SETP(h->spawn.record, record);
        SDL_zero(params);
        params.pos = h->spawn.pos;
        params.pos.y += record->height;
        params.quat.w = 1.0f;
        params.drawDist = s_run.level->kind == OWN_ARENA ? 0.0f : (f32)DRAW;
        params.aiPickup = 1;
        SETP(params.record, record);
        thing = (ItemThing *)ThingManager_DARYL_CreateThing(THING_TYPE_ITEM, &params);
        if (thing != NULL) {
            SETP(h->spawn.thing, thing);
            SETP(thing->spawner, &h->spawn);
            SETP(thing->base.trigger, &h->spawn);
            thing->base.flags |= 1;
            h->live = 1;
        } else {
            h->wait = 500;
        }
    }
}

/* ---- playing ------------------------------------------------------------------------------------------- */

CarA *Port_OwnPlayersCar(void) {
    Player *player = PlayerManager_PlayerHumanCount() > 0 ? PlayerManager_GetHumanPlayerByIndex(0) : NULL;
    Thing *thing = player != NULL ? (Thing *)GETP(player->vehicle) : NULL;

    return thing != NULL && thing->type == THING_TYPE_CAR ? (CarA *)thing : NULL;
}

void Port_OwnSay(CarA *car, const char *text) {
    static struct {
        u32 slot;                   /* a table of one string, as the packs have them */
        char text[60];
    } line;

    SDL_strlcpy(line.text, text, sizeof(line.text));
    line.slot = HND(line.text);
    car->pickupId = HND(&line);
}

/* The car somewhere else, still (Port_FallGuard.c's way back). */
void Port_OwnPlaceCar(CarA *car, const f32 *pos, f32 turn) {
    Thing *t = &car->base;
    Matrix4 mtx;

    SetOrientation(&mtx, turn * (SDL_PI_F / 180.0f), 0.0f, 0.0f);
    *THING_MTX(t) = mtx;
    SubMatrixToQuaternion(THING_MTX(t), &t->quat);
    t->pos.x = pos[0];
    t->pos.y = pos[1] + 2.0f;
    t->pos.z = pos[2];
    t->vel.x = t->vel.y = t->vel.z = 0.0f;
    t->pushVel.x = t->pushVel.y = t->pushVel.z = 0.0f;
    car->localAxis.x = car->localAxis.y = car->localAxis.z = 0.0f;
    car->angularMomentum.x = car->angularMomentum.y = car->angularMomentum.z = 0.0f;
    car->navPointIndex = -1;
    car->stuckCounter = 0;
}

static void Aim(const f32 *pos) {
    extern s32 g_TargetArrow[7];

    if (pos == NULL) {
        g_TargetArrow[0] = 0;
        return;
    }
    s_target.x = pos[0];
    s_target.y = pos[1];
    s_target.z = pos[2];
    s_target.w = 1.0f;
    g_TargetArrow[0] = (s32)HND(&s_target);
    g_TargetArrow[1] = 0;
    g_TargetArrow[2] = 0;
    g_TargetArrow[3] = 0;
}

static void Begin(CarA *car) {
    const Player *player = CARA_PLAYER(car);
    int i;

    s_run.state = RUN;
    s_run.time = 0;
    s_run.left = s_run.level->time;
    s_run.numPassed = s_run.next = s_run.goals = s_run.numGoals = 0;
    s_run.air = 0;
    SDL_zeroa(s_run.passed);
    s_run.health = SDL_max(car->base.health, 1);
    s_run.points = player != NULL ? (int)player->stuntPoints : 0;
    for (i = 0; i < s_run.level->numItems; i++) {
        s_run.numGoals += (s_items[s_run.level->item[i].item].use & GOAL) != 0;
    }
}

/* The nearest thing still to do: the next checkpoint, or the nearest gear. */
static const f32 *NextPlace(const CarA *car) {
    const OwnLevel *l = s_run.level;
    const f32 *best = NULL;
    int i;

    if (!l->anyOrder && s_run.next < l->numGates) {
        return l->gate[s_run.next].pos;
    }
    for (i = 0; i < l->numGates; i++) {
        if (!s_run.passed[i] && (best == NULL || Away(car, l->gate[i].pos) < Away(car, best))) {
            best = l->gate[i].pos;
        }
    }
    for (i = 0; best == NULL && i < 1; i++) {
        int k;

        for (k = 0; k < l->numItems; k++) {
            if ((s_items[l->item[k].item].use & GOAL) && !s_spawn[k].taken &&
                (best == NULL || Away(car, l->item[k].pos) < Away(car, best))) {
                best = l->item[k].pos;
            }
        }
    }
    return best;
}

static int Inside(const CarA *car, const OwnPoint *g) {
    f32 x = car->base.pos.x - g->pos[0], z = car->base.pos.z - g->pos[2], y = car->base.pos.y - g->pos[1];

    return x * x + z * z < g->size * g->size && y > -12.0f && y < 40.0f;
}

static void Lose(CarA *car, const char *why) {
    s_run.state = OVER;
    SDL_strlcpy(s_run.said, why, sizeof(s_run.said));
    Port_OwnSay(car, why);
    Aim(NULL);
    if (!s_run.trying && s_run.lost != NULL) {
        s_run.lost->value = 1.0f;
    }
    Port_Log("levels: %s lost after %d ms: %s", s_run.level->file, (int)s_run.time, why);
}

static void Win(CarA *car) {
    OwnLevel *l = s_run.level;
    int medal = MedalFor(l, s_run.time), better = l->best == 0 || s_run.time < l->best, first = l->best == 0;
    char time[16], best[16], text[96];

    s_run.state = OVER;
    Aim(NULL);
    Port_OwnTimeText(s_run.time, time, sizeof(time));
    Port_OwnTimeText(l->best, best, sizeof(best));
    if (medal != OWN_NO_MEDAL) {
        SDL_snprintf(text, sizeof(text), "%c%s medal! %s", SDL_toupper(s_medals[medal][0]), s_medals[medal] + 1, time);
    } else {
        SDL_snprintf(text, sizeof(text), "Your time: %s", time);
    }
    if (!first) {
        SDL_snprintf(text + SDL_strlen(text), sizeof(text) - SDL_strlen(text), better ? "  New best!" : "  Best: %s", best);
    }
    SDL_strlcpy(s_run.said, text, sizeof(s_run.said));
    SDL_snprintf(text, sizeof(text), medal ? "%s: %s" : "%s", time, s_medals[medal]);
    Port_OwnSay(car, text);
    Port_Log("levels: %s won in %d ms (%s)", l->file, (int)s_run.time, s_medals[medal]);
    s_run.won = SDL_max(s_run.time, 1);
    if (s_run.trying) {
        return;
    }
    if (s_run.result != NULL) {
        SDL_strlcpy(s_run.result, s_run.said, 96);
    }
    if (better) {
        l->best = s_run.time;
        l->medalWon = SDL_max(l->medalWon, medal);
        GameSettings_PortNoteFound();       /* saved as an unlock is */
    }
    Refresh();
    if (s_run.goal != NULL) {
        s_run.goal->value = 1.0f;
    }
}

/* The challenge's rules, while its clock runs. */
static void Referee(CarA *car) {
    const OwnLevel *l = s_run.level;
    const Player *player = CARA_PLAYER(car);
    char text[60];
    int i, stunts = player != NULL ? (int)player->stuntPoints - s_run.points : 0;

    s_run.time += g_iDeltaTimeMS;
    if (l->time > 0) {
        s_run.left = s_run.clock != NULL ? (s32)s_run.clock->time : s_run.left - g_iDeltaTimeMS;
    }
    if (car->airTime > 350) {
        s_run.air += g_iDeltaTimeMS;
    }
    for (i = 0; i < l->numGates; i++) {
        const OwnPoint *g = &l->gate[i];

        if (s_run.passed[i] || (!l->anyOrder && i != s_run.next) || !Inside(car, g)) {
            continue;
        }
        s_run.passed[i] = 1;
        s_run.numPassed++;
        s_run.next = i + 1;
        if (s_record[PASSED] != NULL) {
            Effect(s_record[PASSED]->pickupDebris, &car->base.pos);
        }
        SDL_snprintf(text, sizeof(text), "Checkpoint %d of %d", s_run.numPassed, l->numGates);
        if (g->extra != 0 && l->time > 0) {
            s_run.left += g->extra * 1000;
            if (s_run.clock != NULL) {
                s_run.clock->time = (f32)s_run.left;
            }
            SDL_snprintf(text + SDL_strlen(text), sizeof(text) - SDL_strlen(text), "  %+d", (int)g->extra);
        }
        Port_OwnSay(car, text);
        break;
    }
    Aim(NextPlace(car));
    if (l->health > 0 && car->base.health * 100 < s_run.health * l->health) {
        Lose(car, "Too much damage!");
    } else if (s_run.numPassed >= l->numGates && s_run.goals >= s_run.numGoals && s_run.air >= l->air && stunts >= l->stunts) {
        Win(car);
    } else if (l->time > 0 && s_run.left <= 0) {
        Lose(car, "Out of time!");
    } else if (s_run.numPassed >= l->numGates && s_run.goals >= s_run.numGoals && (s_run.time / 1000) % 4 == 0 &&
               (s_run.time - g_iDeltaTimeMS) / 1000 != s_run.time / 1000) {     /* what is left to do */
        if (s_run.air < l->air) {
            SDL_snprintf(text, sizeof(text), "Air time %d.%d of %d", (int)(s_run.air / 1000), (int)(s_run.air / 100 % 10), (int)(l->air / 1000));
        } else {
            SDL_snprintf(text, sizeof(text), "Stunts %d of %d", stunts, (int)l->stunts);
        }
        Port_OwnSay(car, text);
    }
}

/* Is the level's clock let go (the start's lights are out)? */
static int ClockRuns(void) {
    const WorldTimerMode *m = s_run.clock != NULL ? GETP(s_run.clock->mode) : NULL;

    return m != NULL && m->type == RESUME;
}

void Port_OwnLevelHeartbeat(void) {
    CarA *car;

    Port_LevelMakerHeartbeat();
    Port_MedalsHeartbeat();             /* a level made in the editor (Port_Medals.c, Port_Rivals.c) */
    Port_RivalsHeartbeat();
    Port_RouteRecord();
    if (s_run.level == NULL || (car = Port_OwnPlayersCar()) == NULL) {
        return;
    }
    if (s_run.level->kind == OWN_ARENA) {
        Pickups(car);
        return;
    }
    if (s_run.trying && s_run.state == COUNT) {
        static const char *const say[] = { "Go!", "1", "2", "3" };
        s32 was = s_run.wait;

        Port_OwnPlaceCar(car, s_run.level->start.pos, s_run.level->start.turn);
        s_run.wait -= g_iDeltaTimeMS;
        if (s_run.wait <= 0) {
            Port_OwnSay(car, say[0]);
            Begin(car);
        } else if (was == 2400 || was / 800 != s_run.wait / 800) {
            Port_OwnSay(car, say[SDL_min(s_run.wait / 800 + 1, 3)]);
        }
    } else if (!s_run.trying && s_run.state == WAIT && ClockRuns()) {
        Begin(car);
    } else if (!s_run.trying && s_run.state == OVER && s_run.goal != NULL && s_run.goal->value == 0.0f &&
               s_run.lost->value == 0.0f) {
        s_run.state = WAIT;         /* the level again */
    }
    if (s_run.state == RUN) {
        Referee(car);
    }
    if (s_run.state == RUN || s_run.state == COUNT) {
        Pickups(car);
    }
}

int Port_OwnTryStart(OwnLevel *l) {
    Port_OwnTryStop();
    if (!Playable(l) || l->kind != OWN_CHALLENGE || Port_OwnPlayersCar() == NULL) {
        return 0;
    }
    SDL_zero(s_run);
    s_run.level = l;
    s_run.trying = 1;
    s_run.state = COUNT;
    s_run.wait = 2400;
    Spawns(l);
    return 1;
}

void Port_OwnTryStop(void) {
    int i;

    if (!s_run.trying) {
        return;
    }
    for (i = 0; i < OWN_MAX_ITEMS; i++) {
        if (s_spawn[i].of >= 0) {
            LetGo(&s_spawn[i]);
        }
    }
    Spawns(NULL);
    Aim(NULL);
    SDL_zero(s_run);
}

int Port_OwnTrying(void) {
    return s_run.trying ? s_run.state : 0;
}

int Port_OwnTryWon(void) {
    return s_run.trying ? s_run.won : 0;
}

void Port_OwnTryText(char *out, size_t size) {
    char a[16], b[16];

    out[0] = 0;
    if (!s_run.trying) {
        return;
    }
    Port_OwnTimeText(s_run.time, a, sizeof(a));
    if (s_run.state == COUNT) {
        SDL_strlcpy(out, "Ready...", size);
    } else if (s_run.state == OVER) {
        SDL_strlcpy(out, s_run.said, size);
    } else if (s_run.level->time > 0) {
        Port_OwnTimeText(s_run.left, b, sizeof(b));
        SDL_snprintf(out, size, "Time %s   left %s   checkpoint %d of %d", a, b, s_run.numPassed, s_run.level->numGates);
    } else {
        SDL_snprintf(out, size, "Time %s   checkpoint %d of %d", a, s_run.numPassed, s_run.level->numGates);
    }
}

/* ---- an arena's edge -------------------------------------------------------------------------------------- */

static int Within(const OwnLevel *l, f32 x, f32 z) {
    int i, j, in = 0;

    for (i = 0, j = l->numPosts - 1; i < l->numPosts; j = i++) {
        const f32 *a = l->post[i].pos, *b = l->post[j].pos;

        if ((a[2] > z) != (b[2] > z) && x < (b[0] - a[0]) * (z - a[2]) / (b[2] - a[2]) + a[0]) {
            in = !in;
        }
    }
    return in;
}

static PortWall EdgeOf(const OwnLevel *l) {
    PortWall w;

    SDL_zero(w);
    w.post = l->post[0].pos;
    w.stride = (int)(sizeof(l->post[0]) / sizeof(f32));
    w.n = l->numPosts;
    w.ring = w.hold = l->numPosts >= 3;
    w.show = 1;
    w.colour = 0xFF7A1800;
    return w;
}

void Port_OwnLevelFence(void) {
    const OwnLevel *l = s_run.level;
    PortWall w;

    Port_WallsHold();                   /* a level's own, whichever it is (Port_Walls.c) */
    if (l == NULL || l->kind != OWN_ARENA || l->numPosts < 3) {
        return;
    }
    w = EdgeOf(l);
    s_run.flash -= s_run.flash > 0 ? SDL_min(s_run.flash, g_iDeltaTimeMS) : 0;
    if (Port_WallHold(&w, Port_OwnPlayersCar())) {
        s_run.flash = 400;
    }
}

/* ---- what is drawn ------------------------------------------------------------------------------------------ */

typedef struct Tri {                /* Render_QuadTri_.c's GDLGroupLitTriVtx */
    u32 c[3][4];
    f32 x0, y0, z0, s0;
    f32 x1, y1, z1, t0;
    f32 x2, y2, z2, unused5C;
    f32 s1, t1, s2, t2;
} Tri;
_Static_assert(sizeof(Tri) == 0x70, "the lit triangle's size");

static struct {
    Tri *at;
    int n, most;
} s_draw;

static void Triangle(const f32 *a, const f32 *b, const f32 *c, u32 ca, u32 cb, u32 cc) {
    Tri *t = s_draw.at;
    const u32 col[3] = { ca, cb, cc };
    int i;

    if (s_draw.at == NULL || s_draw.n >= s_draw.most) {
        return;
    }
    t += s_draw.n++;
    SDL_memset(t, 0, sizeof(*t));
    t->x0 = a[0], t->y0 = a[1], t->z0 = a[2];
    t->x1 = b[0], t->y1 = b[1], t->z1 = b[2];
    t->x2 = c[0], t->y2 = c[1], t->z2 = c[2];
    for (i = 0; i < 3; i++) {
        t->c[i][0] = col[i] >> 24;
        t->c[i][1] = col[i] >> 16 & 0xFF;
        t->c[i][2] = col[i] >> 8 & 0xFF;
        t->c[i][3] = col[i] & 0xFF;
    }
}

/* An upright sheet of light from a to b, both its sides, fading upwards. */
static void Sheet(const f32 *a, const f32 *b, f32 height, u32 colour, u32 alpha) {
    f32 c[3] = { a[0], a[1] + height, a[2] }, d[3] = { b[0], b[1] + height, b[2] };
    u32 low = (colour & 0xFFFFFF00) | alpha, high = colour & 0xFFFFFF00;

    Triangle(a, b, c, low, low, high);
    Triangle(b, d, c, low, high, high);
}

static void Ring(const f32 *pos, f32 size, f32 height, u32 colour, u32 alpha, int sides) {
    f32 a[3], b[3];
    int i;

    for (i = 0; i <= sides; i++) {
        f32 t = (f32)i / (f32)sides * 2.0f * SDL_PI_F;

        b[0] = pos[0] + SDL_cosf(t) * size;
        b[1] = pos[1] - 3.0f;
        b[2] = pos[2] + SDL_sinf(t) * size;
        if (i > 0) {
            Sheet(a, b, height, colour, alpha);
        }
        SDL_memcpy(a, b, sizeof(a));
    }
}

/* A thin post of light, seen from far. */
static void Beam(const f32 *pos, f32 width, f32 height, u32 colour, u32 alpha) {
    f32 a[3] = { pos[0] - width, pos[1] - 3.0f, pos[2] }, b[3] = { pos[0] + width, pos[1] - 3.0f, pos[2] };
    f32 c[3] = { pos[0], pos[1] - 3.0f, pos[2] - width }, d[3] = { pos[0], pos[1] - 3.0f, pos[2] + width };

    Sheet(a, b, height, colour, alpha);
    Sheet(c, d, height, colour, alpha);
}

static void Arrow(const OwnPoint *p, u32 colour) {
    f32 r = p->turn * (SDL_PI_F / 180.0f), fx = SDL_sinf(r), fz = SDL_cosf(r);
    f32 tip[3] = { p->pos[0] + fx * 14.0f, p->pos[1] - 1.0f, p->pos[2] + fz * 14.0f };
    f32 a[3] = { p->pos[0] - fx * 6.0f + fz * 6.0f, p->pos[1] - 1.0f, p->pos[2] - fz * 6.0f - fx * 6.0f };
    f32 b[3] = { p->pos[0] - fx * 6.0f - fz * 6.0f, p->pos[1] - 1.0f, p->pos[2] - fz * 6.0f + fx * 6.0f };

    Triangle(tip, a, b, colour | 0xE0, colour | 0x60, colour | 0x60);
}

void Port_OwnSheet(const f32 *a, const f32 *b, f32 height, u32 colour, u32 alpha) {
    Sheet(a, b, height, colour, alpha);
}

void Port_OwnLevelRender(void) {
    const OwnLevel *l = s_run.level, *made = Port_LevelMakerLevel();
    CarA *car = Port_OwnPlayersCar();
    const Camera *cam = car == NULL ? CameraManager_GetCameraByIndex(0) : NULL;     /* (the editor's 3D view has no car) */
    const Vector4 *at = car != NULL ? &car->base.pos : cam != NULL ? &cam->pos : NULL;
    f32 eye[3], pulse;
    int i;

    if ((l == NULL && made == NULL && !Port_WallsAny()) || at == NULL) {
        return;
    }
    if (car == NULL) {
        l = made = NULL;
    }
    eye[0] = at->x;
    eye[1] = at->y;
    eye[2] = at->z;
    pulse = 0.75f + 0.25f * SDL_sinf((f32)(SDL_GetTicks() % 1200) / 1200.0f * 2.0f * SDL_PI_F);
    s_draw.at = Gfx_Begin_GroupTriShaded(0xFFFF, 7, 0);
    s_draw.n = 0;
    s_draw.most = SDL_min(Gfx_PortRoomForTris() - 200, 1200);   /* (the frame's list is all windows', and the tracers' too) */
    if (l != NULL && l->kind == OWN_CHALLENGE && s_run.state != OVER) {
        for (i = 0; i < l->numGates; i++) {
            int next = l->anyOrder || i == s_run.next, last = !l->anyOrder && i == l->numGates - 1;
            u32 colour = last ? 0x40FF6000 : 0x30B8FF00;

            if (s_run.passed[i] || (!l->anyOrder && i > s_run.next + 1)) {
                continue;
            }
            Ring(l->gate[i].pos, l->gate[i].size, next ? 22.0f : 10.0f, colour, next ? (u32)(210.0f * pulse) : 70, 28);
            Beam(l->gate[i].pos, next ? 2.5f : 1.0f, next ? 240.0f : 90.0f, colour, next ? 170 : 60);
        }
    } else if (l != NULL && l->kind == OWN_ARENA && l->numPosts >= 3) {
        PortWall w = EdgeOf(l);

        Port_WallDraw(&w, eye, s_run.flash > 0 ? 0.86f : 0.43f);
    }
    Port_WallsDraw(eye, car == NULL);
    if (made != NULL && !s_run.trying) {
        if (made->kind == OWN_CHALLENGE && made->hasStart) {
            Ring(made->start.pos, 9.0f, 7.0f, 0x40FF6000, 180, 16);
            Arrow(&made->start, 0x40FF6000);
        }
        for (i = 0; i < made->numGates; i++) {
            Ring(made->gate[i].pos, made->gate[i].size, 14.0f, 0x30B8FF00, 170, 24);
            Beam(made->gate[i].pos, 1.5f, 120.0f, 0x30B8FF00, 120);
            if (i > 0) {                        /* the way from one to the next */
                f32 a[3], b[3];

                SDL_memcpy(a, made->gate[i - 1].pos, sizeof(a));
                SDL_memcpy(b, made->gate[i].pos, sizeof(b));
                Sheet(a, b, 2.5f, 0x30B8FF00, 70);
            }
        }
        for (i = 0; i < made->numStarts; i++) {
            u32 colour = i == 0 ? 0x40FF6000 : 0xFF404000;

            Ring(made->starts[i].pos, 9.0f, 7.0f, colour, 180, 16);
            Arrow(&made->starts[i], colour);
        }
        for (i = 0; i < made->numItems; i++) {
            Ring(made->item[i].pos, 4.0f, 8.0f, 0xFFD02000, 200, 10);
            Beam(made->item[i].pos, 0.8f, 60.0f, 0xFFD02000, 120);
        }
        for (i = 0; i < made->numPosts; i++) {
            Beam(made->post[i].pos, 2.0f, 70.0f, 0xFF7A1800, 200);
        }
        if (made->numPosts >= 2) {
            PortWall w = EdgeOf(made);

            Port_WallDraw(&w, eye, 0.59f);
        }
        for (i = 0; i < made->numLinks; i++) {      /* the opponents' ways, near the car */
            const f32 *a = made->way[made->link[i][0]], *b = made->way[made->link[i][1]];

            if (Away(car, a) < 500.0f * 500.0f) {
                Sheet(a, b, 1.6f, 0xFFFF6000, 150);
            }
        }
    }
    if (s_draw.n > 0) {
        Gfx_End_GroupTri(s_draw.n);
    }
    s_draw.at = NULL;
}

/* ---- the save ------------------------------------------------------------------------------------------------- */

void Port_OwnLevelsNew(void) {
    int i;

    Port_MedalsNew();
    for (i = 0; i < s_num; i++) {
        s_levels[i]->best = 0;
        s_levels[i]->medalWon = 0;
    }
    Refresh();
}

static char *RecordsPath(void) {
    char *pref = Port_PrefPath(), *path = NULL;

    if (pref != NULL) {
        SDL_asprintf(&path, "%srecords.jsonc", pref);
        SDL_free(pref);
    }
    return path;
}

static JsonNode *ReadRecords(const char *path, int writing) {
    size_t n = 0;
    char err[160] = "", *text = path != NULL ? SDL_LoadFile(path, &n) : NULL, *aside = NULL;
    JsonNode *doc = text != NULL ? Json_Parse(text, n, err, sizeof(err)) : NULL;

    if (text != NULL && (doc == NULL || doc->type != JSON_OBJECT)) {
        Port_Log("levels: %s can't be read: %s", path, err);
        Json_Free(doc);
        doc = NULL;
        if (writing && SDL_asprintf(&aside, "%s.bad", path) >= 0) {
            SDL_RenamePath(path, aside);
            SDL_free(aside);
        }
    }
    SDL_free(text);
    return doc;
}

void Port_OwnLevelsLoaded(const char *save) {
    char *path = RecordsPath();
    JsonNode *doc = ReadRecords(path, 0);
    const JsonNode *of = Json_Get(Json_Get(doc, "saves"), save);
    int i;

    for (i = 0; i < s_num; i++) {
        s32 ms = (s32)Json_GetInt(Json_Get(of, s_levels[i]->file), "ms", 0);

        s_levels[i]->best = SDL_max(ms, 0);
        s_levels[i]->medalWon = ms > 0 ? MedalFor(s_levels[i], ms) : 0;
    }
    Port_MedalsRead(of);
    Json_Free(doc);
    SDL_free(path);
    Refresh();
}

void Port_OwnLevelsSaved(const char *save) {
    char *path = RecordsPath(), *part = NULL;
    JsonNode *doc, *of;
    JsonWriter w;
    int i, any = 0;

    for (i = 0; i < s_num; i++) {
        any |= s_levels[i]->best > 0;
    }
    any |= Port_MedalsAny();
    doc = ReadRecords(path, any);
    if (path == NULL || (doc == NULL && !any) || (doc == NULL && (doc = Json_NewObject()) == NULL) ||
        (of = Json_ObjectMember(doc, "saves")) == NULL || (of = Json_ObjectMember(of, save)) == NULL) {
        Json_Free(doc);
        SDL_free(path);
        return;
    }
    for (i = 0; i < s_num; i++) {           /* (those of levels that aren't there stay as they are) */
        Json_RemoveMember(of, s_levels[i]->file);
        if (s_levels[i]->best > 0) {
            JsonNode *l = Json_ObjectMember(of, s_levels[i]->file);

            if (l != NULL) {
                Json_Append(l, Json_NewInt(s_levels[i]->best), "ms");
            }
        }
    }
    Port_MedalsWrite(of);
    Jw_Init(&w);
    Jw_BeginObject(&w, NULL, 0);
    Jw_Comment(&w, "Best times on the port's own challenges, by the save's name (src/game/Port_OwnLevels.c).");
    Jw_Node(&w, "saves", Json_Get(doc, "saves"));
    Jw_EndObject(&w);
    if (w.failed || SDL_asprintf(&part, "%s.tmp", path) < 0 || !SDL_SaveFile(part, w.buf, w.len) || !SDL_RenamePath(part, path)) {
        Port_Log("levels: %s not written: %s", path, SDL_GetError());
    }
    Jw_Free(&w);
    Json_Free(doc);
    SDL_free(part);
    SDL_free(path);
}

void Port_OwnLevelsStash(int restore) {
    int i;

    Port_MedalsStash(restore);
    for (i = 0; i < s_num; i++) {
        OwnLevel *l = s_levels[i];

        if (restore) {
            l->best = l->stash[0];
            l->medalWon = l->stash[1];
        } else {
            l->stash[0] = l->best;
            l->stash[1] = l->medalWon;
        }
    }
    Refresh();
}
