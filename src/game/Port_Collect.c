/* Hidden pickups and what finding them opens (Port_Collect.h). Port-only file.
 *
 * The game's item archive has gears and keys in five colours, and its levels
 * use four of the ten. collectibles.jsonc puts them where it likes:
 *
 *   {
 *     "format_version": 1,
 *     "pickups": {
 *       "silver-key-1": { "level": "Challenge 4", "item": "silver key", "pos": [-3856, 20, -1346] }
 *     },
 *     "skins": {
 *       "MS-T Suzuka/Techno": { "find": "silver-key-1" },
 *       "Twin Mill 2/Gold": { "find": "gold gear", "count": 10 },
 *       "Jaded/Night": { "find": "gold gear", "count": 5, "level": "Crankshaft Bay", "hint": "..." }
 *     }
 *   }
 *
 * A level is named as the select screens name it (LevelName). "find" is one
 * pickup's name, or a kind of item and how many of them (in one level, or in
 * all). A skin asks no more than there are: one whose pickups don't exist is
 * open, so nothing is locked for good. "hint" replaces the line the vehicle
 * select shows for it.
 *
 * The list is the player's own collectibles.jsonc in the preferences folder
 * when there is one (HWVX_COLLECTIBLES names another), else the one shipped
 * in extras/. What was found is kept by the pickups' names, for each save
 * (Port_CollectSaved).
 *
 * The pickups are items like the level's own, with spawn points of ours
 * instead of a quadrant's: made when the car comes near, so they take none of
 * the game's things until then. Only in one-player levels, off line, and never
 * in the title's demos. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "ItemThing.h"
#include "ThingManager.h"
#include "World.h"
#include "Port_Collect.h"
#include "Port_Content.h"
#include "Port_Online.h"
#include "Port_Shop.h"
#include "jsonc.h"

extern s32 g_iDeltaTimeMS;

enum { MAX_PICKUPS = 512, MAX_RULES = 512, MAX_HERE = 64 };
enum { NEAR = 380, FAR = 460, DRAW = 340 };     /* made within, let go beyond, drawn within */

static const struct {
    const char *name;
    u32 pack;                   /* in the item archive */
} s_kinds[] = {
    { "gold gear", 23 }, { "silver gear", 20 }, { "blue gear", 19 }, { "green gear", 22 }, { "red gear", 21 },
    { "silver key", 56 }, { "red key", 55 }, { "gold key", 53 }, { "blue key", 52 }, { "green key", 54 },
};
#define NUM_KINDS ((int)SDL_arraysize(s_kinds))

typedef struct Pickup {
    char id[40];
    char level[40];
    int kind;
    f32 pos[3];
    int found;
} Pickup;

typedef struct Rule {
    char skin[96];
    char find[40];
    char level[40];             /* of a kind: only there; "": anywhere */
    char hint[64];
    int kind;                   /* -1: `find` is one pickup */
    int count;
} Rule;

static Pickup *s_pickups;
static int s_numPickups;
static Rule *s_rules;
static int s_numRules;
static int s_loaded;
static u8 *s_stash;             /* found, online (Port_CollectStash) */
static unsigned s_generation = 1;

static struct {
    int on, edit, kind;         /* kind: the next one placed */
    char level[40];
    ItemRecord *record[SDL_arraysize(s_kinds)];
    struct Here {
        QuadItem spawn;         /* what the thing calls its spawn point */
        int pickup;             /* in s_pickups; -1: none */
        s32 wait;               /* ms before it may be made */
    } here[MAX_HERE];
    int key[3];                 /* pressed, not yet seen to */
} s;

/* ---- the list --------------------------------------------------------------------- */

char *Port_ExtrasDir(void) {
    const char *env = SDL_getenv("HWVX_EXTRAS_DIR"), *base = SDL_GetBasePath();
    char *dir = NULL;

    if (env != NULL && *env != 0) {
        size_t n = SDL_strlen(env);

        SDL_asprintf(&dir, "%s%s", env, env[n - 1] == '/' || env[n - 1] == '\\' ? "" : "/");
    } else if (base != NULL) {
        SDL_asprintf(&dir, "%sextras/", base);
    }
    return dir;
}

/* Where the player's own list is, or would be. */
static char *OwnPath(void) {
    const char *env = SDL_getenv("HWVX_COLLECTIBLES");
    char *pref, *path = NULL;

    if (env != NULL && *env != 0) {
        return SDL_strdup(env);
    }
    if ((pref = Port_PrefPath()) != NULL) {
        SDL_asprintf(&path, "%scollectibles.jsonc", pref);
        SDL_free(pref);
    }
    return path;
}

static int KindOf(const char *name) {
    int i;

    for (i = 0; name != NULL && i < NUM_KINDS; i++) {
        size_t n = SDL_strlen(s_kinds[i].name);

        if (SDL_strncasecmp(name, s_kinds[i].name, n) == 0 && (name[n] == 0 || SDL_strcasecmp(name + n, "s") == 0)) {
            return i;
        }
    }
    return -1;
}

static int Find(const char *id) {
    int i;

    for (i = 0; i < s_numPickups; i++) {
        if (SDL_strcasecmp(s_pickups[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

static void ReadList(const JsonNode *doc, const char *path) {
    const JsonNode *l = Json_Get(doc, "pickups"), *x;
    int i;

    for (x = l != NULL && l->type == JSON_OBJECT ? l->child : NULL; x != NULL; x = x->next) {
        const JsonNode *pos = Json_Get(x, "pos");
        Pickup *p = &s_pickups[s_numPickups];
        int kind = KindOf(Json_GetString(x, "item", NULL));

        if (s_numPickups == MAX_PICKUPS) {
            Port_Log("collectibles: %s: at most %d pickups", path, MAX_PICKUPS);
            break;
        }
        if (kind < 0 || pos == NULL || pos->type != JSON_ARRAY || pos->count != 3 || *Json_GetString(x, "level", "") == 0 ||
            Find(x->key) >= 0) {
            Port_Log("collectibles: %s: pickup %s left out: %s", path, x->key, kind < 0 ? "no such item" : "no level or place, or twice");
            continue;
        }
        SDL_zerop(p);
        SDL_strlcpy(p->id, x->key, sizeof(p->id));
        SDL_strlcpy(p->level, Json_GetString(x, "level", ""), sizeof(p->level));
        p->kind = kind;
        for (i = 0; i < 3; i++) {
            p->pos[i] = (f32)Json_At(pos, i)->number;
        }
        s_numPickups++;
    }
    l = Json_Get(doc, "skins");
    for (x = l != NULL && l->type == JSON_OBJECT ? l->child : NULL; x != NULL && s_numRules < MAX_RULES; x = x->next) {
        const char *find = Json_GetString(x, "find", "");
        Rule *r = &s_rules[s_numRules++];

        SDL_zerop(r);
        SDL_strlcpy(r->skin, x->key, sizeof(r->skin));
        SDL_strlcpy(r->find, find, sizeof(r->find));
        SDL_strlcpy(r->level, Json_GetString(x, "level", ""), sizeof(r->level));
        SDL_strlcpy(r->hint, Json_GetString(x, "hint", ""), sizeof(r->hint));
        r->kind = Find(find) >= 0 ? -1 : KindOf(find);
        r->count = SDL_clamp((int)Json_GetInt(x, "count", 1), 1, MAX_PICKUPS);
        if (r->kind < 0 && Find(find) < 0) {
            Port_Log("collectibles: %s: skin %s is not locked: there is no pickup \"%s\"", path, x->key, find);
        }
    }
}

static void Load(void) {
    char *path, *text = NULL, *dir;
    size_t n = 0;
    char err[160] = "";
    JsonNode *doc;

    if (s_loaded) {
        return;
    }
    s_loaded = 1;
    s_pickups = SDL_calloc(MAX_PICKUPS, sizeof(*s_pickups));
    s_rules = SDL_calloc(MAX_RULES, sizeof(*s_rules));
    s_stash = SDL_calloc(MAX_PICKUPS, 1);
    if (s_pickups == NULL || s_rules == NULL || s_stash == NULL) {
        return;
    }
    path = OwnPath();
    text = path != NULL ? SDL_LoadFile(path, &n) : NULL;
    if (text == NULL && (dir = Port_ExtrasDir()) != NULL) {
        SDL_free(path);
        path = NULL;
        SDL_asprintf(&path, "%scollectibles.jsonc", dir);
        text = path != NULL ? SDL_LoadFile(path, &n) : NULL;
        SDL_free(dir);
    }
    if (text != NULL) {
        if ((doc = Json_Parse(text, n, err, sizeof(err))) != NULL) {
            ReadList(doc, path);
            Port_Log("collectibles: %s: %d pickups, %d skins with a lock", path, s_numPickups, s_numRules);
            Json_Free(doc);
        } else {
            Port_Log("collectibles: %s: %s", path, err);
        }
    }
    SDL_free(text);
    SDL_free(path);
}

/* The list as it is now, to the player's own file. 1 on success. */
static int Save(void) {
    char *path = OwnPath();
    JsonWriter w;
    int i, ok;

    Jw_Init(&w);
    Jw_BeginObject(&w, NULL, 0);
    Jw_Comment(&w, "HWVX hidden pickups, and the skins locked until they are found (src/game/Port_Collect.c).");
    Jw_Int(&w, "format_version", 1);
    Jw_BeginObject(&w, "pickups", 0);
    for (i = 0; i < s_numPickups; i++) {
        const Pickup *p = &s_pickups[i];
        int k;

        Jw_BeginObject(&w, p->id, 1);
        Jw_String(&w, "level", p->level);
        Jw_String(&w, "item", s_kinds[p->kind].name);
        Jw_BeginArray(&w, "pos", 1);
        for (k = 0; k < 3; k++) {
            Jw_Int(&w, NULL, SDL_lroundf(p->pos[k]));
        }
        Jw_EndArray(&w);
        Jw_EndObject(&w);
    }
    Jw_EndObject(&w);
    Jw_BeginObject(&w, "skins", 0);
    for (i = 0; i < s_numRules; i++) {
        const Rule *r = &s_rules[i];

        Jw_BeginObject(&w, r->skin, 1);
        Jw_String(&w, "find", r->find);
        if (r->count > 1) {
            Jw_Int(&w, "count", r->count);
        }
        if (r->level[0]) {
            Jw_String(&w, "level", r->level);
        }
        if (r->hint[0]) {
            Jw_String(&w, "hint", r->hint);
        }
        Jw_EndObject(&w);
    }
    Jw_EndObject(&w);
    Jw_EndObject(&w);
    ok = path != NULL && !w.failed && SDL_SaveFile(path, w.buf, w.len);
    if (!ok) {
        Port_Log("collectibles: %s not written: %s", path != NULL ? path : "the list", SDL_GetError());
    }
    Jw_Free(&w);
    SDL_free(path);
    return ok;
}

/* ---- what is locked ---------------------------------------------------------------- */

/* How many of a rule's are found, and how many it takes. */
static void Count(const Rule *r, int *have, int *need) {
    int i, there = 0;

    *have = 0;
    for (i = 0; i < s_numPickups; i++) {
        const Pickup *p = &s_pickups[i];

        if (r->kind < 0 ? SDL_strcasecmp(p->id, r->find) == 0
                        : p->kind == r->kind && (r->level[0] == 0 || SDL_strcasecmp(p->level, r->level) == 0)) {
            there++;
            *have += p->found != 0;
        }
    }
    *need = SDL_min(r->count, there);
}

static int Open(const Rule *r) {
    int have, need;

    Count(r, &have, &need);
    return have >= need;
}

/* The game's own cheat that opens every car opens these. */
static int Cheated(void) {
    return GameSettings_IsCheatEnabled(1) != 0;
}

unsigned Port_CollectGeneration(void) {
    Load();
    return (s_generation + Port_ShopGeneration()) * 2 + Cheated();
}

int Port_CollectLocked(const char *skin, char *hint, size_t size) {
    int i, have, need;

    Load();
    if (Port_ShopLocked(PORT_SHOP_SKIN, skin, &need)) {
        if (hint != NULL) {
            SDL_snprintf(hint, size, "%d gold gears in the shop", need);
        }
        return 1;
    }
    for (i = 0; i < s_numRules; i++) {
        const Rule *r = &s_rules[i];

        if (SDL_strcasecmp(r->skin, skin) != 0 || Open(r) || Cheated()) {
            continue;
        }
        Count(r, &have, &need);
        if (hint == NULL) {
        } else if (r->hint[0]) {
            SDL_strlcpy(hint, r->hint, size);
        } else if (r->kind < 0) {
            SDL_snprintf(hint, size, "Hidden in %s", s_pickups[Find(r->find)].level);
        } else {
            SDL_snprintf(hint, size, "%c%ss%s%s: %d of %d", SDL_toupper(s_kinds[r->kind].name[0]), s_kinds[r->kind].name + 1,
                         r->level[0] ? " in " : "", r->level, have, need);
        }
        return 1;
    }
    return 0;
}

/* ---- the save ------------------------------------------------------------------------ */

void Port_CollectNew(void) {
    int i;

    Load();
    for (i = 0; i < s_numPickups; i++) {
        s_pickups[i].found = 0;
    }
    s_generation++;
}

static char *FoundPath(void) {
    char *pref = Port_PrefPath(), *path = NULL;

    if (pref != NULL) {
        SDL_asprintf(&path, "%scollected.jsonc", pref);
        SDL_free(pref);
    }
    return path;
}

/* collected.jsonc: { "saves": { "<the save's name>": { "<pickup>": true } } }; NULL without one. One that
 * can't be read is put aside before a new one is written. */
static JsonNode *ReadFound(const char *path, int writing) {
    size_t n = 0;
    char err[160] = "", *text = path != NULL ? SDL_LoadFile(path, &n) : NULL, *aside = NULL;
    JsonNode *doc = text != NULL ? Json_Parse(text, n, err, sizeof(err)) : NULL;

    if (text != NULL && (doc == NULL || doc->type != JSON_OBJECT)) {
        Port_Log("collectibles: %s can't be read: %s", path, err);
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

void Port_CollectLoaded(const char *save) {
    char *path = FoundPath();
    JsonNode *doc = ReadFound(path, 0);
    const JsonNode *l = Json_Get(Json_Get(doc, "saves"), save), *x;
    int i;

    Port_CollectNew();
    for (x = l != NULL && l->type == JSON_OBJECT ? l->child : NULL; x != NULL; x = x->next) {
        if (x->type == JSON_BOOL && x->boolean && (i = Find(x->key)) >= 0) {
            s_pickups[i].found = 1;
        }
    }
    Json_Free(doc);
    SDL_free(path);
}

void Port_CollectSaved(const char *save) {
    char *path = FoundPath(), *part = NULL;
    JsonNode *doc, *l;
    JsonWriter w;
    int i, any = 0;

    Load();
    for (i = 0; i < s_numPickups; i++) {
        any |= s_pickups[i].found;
    }
    doc = ReadFound(path, any);
    if (path == NULL || (doc == NULL && !any) || (doc == NULL && (doc = Json_NewObject()) == NULL) ||
        (l = Json_ObjectMember(doc, "saves")) == NULL || (l = Json_ObjectMember(l, save)) == NULL) {
        Json_Free(doc);
        SDL_free(path);
        return;
    }
    for (i = 0; i < s_numPickups; i++) {    /* (those of another list stay as they are) */
        Json_RemoveMember(l, s_pickups[i].id);
        if (s_pickups[i].found) {
            Json_Append(l, Json_NewBool(1), s_pickups[i].id);
        }
    }
    Jw_Init(&w);
    Jw_BeginObject(&w, NULL, 0);
    Jw_Comment(&w, "The hidden pickups found, by the save's name (src/game/Port_Collect.c).");
    Jw_Node(&w, "saves", Json_Get(doc, "saves"));
    Jw_EndObject(&w);
    if (w.failed || SDL_asprintf(&part, "%s.tmp", path) < 0 || !SDL_SaveFile(part, w.buf, w.len) || !SDL_RenamePath(part, path)) {
        Port_Log("collectibles: %s not written: %s", path, SDL_GetError());
    }
    Jw_Free(&w);
    Json_Free(doc);
    SDL_free(part);
    SDL_free(path);
}

void Port_CollectStash(int restore) {
    int i;

    Load();
    for (i = 0; i < s_numPickups; i++) {
        if (restore) {
            s_pickups[i].found = s_stash[i];
        } else {
            s_stash[i] = (u8)s_pickups[i].found;
        }
    }
    s_generation++;
}

/* ---- a level ------------------------------------------------------------------------- */

/* The level being played, as the select screens name it; "" for one that has no place here. */
static void LevelName(char *out, size_t size) {
    extern s32 g_GameProgressionID;
    static const char *const worlds[] = { "Monument City", "Turbine Sands", "Crankshaft Bay", "Burnout Glacier", "Underworld" };
    static const char *const battles[] = { "Downtown", "Turbine City", "Warehouse District", "Combustion Caldera",
                                           "Sewer Pipe Arena", "Crankshaft Docks", "Treadwell Plaza", "Underworld Arena" };
    static const char *const drags[] = { "Downtown Race", "Desert Race", "Ghost Town Race", "Bay Street Race",
                                         "Underworld Race", "Glacier Race" };
    s32 prog = 0, level = 0, track;

    out[0] = 0;
    StateProgressionManager_GetProgressionID(&prog, &level);
    track = Port_ContentTrackOfLevel((u32)prog, (u32)level);
    if (level < 0) {
        return;
    }
    if (track >= 0) {           /* a mod's */
        const char *name = NULL, *suffix = NULL, *thumb = NULL;

        if (Port_ContentLook(PORT_CONTENT_TRACK, (u32)track, &name, &suffix, &thumb) == 1 && name != NULL) {
            SDL_strlcpy(out, name, size);
            return;
        }
    }
    switch (prog) {
    case 0:
        SDL_snprintf(out, size, "Mission %d", (int)level + 1);
        break;
    case 1:
        SDL_snprintf(out, size, "Challenge %d", (int)level + 1);
        break;
    case 2:
        SDL_strlcpy(out, level < (s32)SDL_arraysize(drags) ? drags[level] : "", size);
        break;
    case 3:
        SDL_strlcpy(out, level < (s32)SDL_arraysize(battles) ? battles[level] : "", size);
        break;
    case 4:
        SDL_strlcpy(out, level < (s32)SDL_arraysize(worlds) ? worlds[level] : "", size);
        break;
    default:
        break;
    }
}

/* A place of ours for pickup i, or its free place. */
static struct Here *HereOf(int i) {
    int k;

    for (k = 0; k < MAX_HERE; k++) {
        if (s.here[k].pickup == i) {
            return &s.here[k];
        }
    }
    return NULL;
}

static void Put(int i, s32 wait) {
    struct Here *h = HereOf(-1);
    const Pickup *p = &s_pickups[i];

    if (h == NULL) {
        Port_Log("collectibles: %s: more than %d in %s", p->id, MAX_HERE, p->level);
        return;
    }
    if (s.record[p->kind] == NULL) {
        return;
    }
    SDL_zerop(h);
    h->pickup = i;
    h->wait = wait;
    h->spawn.pos.x = p->pos[0];
    h->spawn.pos.y = p->pos[1];
    h->spawn.pos.z = p->pos[2];
    h->spawn.pos.w = 1.0f;
    h->spawn.id = (u16)s_kinds[p->kind].pack;
    SETP(h->spawn.record, s.record[p->kind]);
}

static void LetGo(struct Here *h) {
    Thing *thing = (Thing *)GETP(h->spawn.thing);

    if (thing != NULL) {
        THING_VFN(thing, THING_V_RELEASE, void (*)(void *))(thing);
        SETP(h->spawn.thing, NULL);
    }
}

void Port_CollectWorld(const char *itemPack) {
    int i, any = 0;

    Load();
    for (i = 0; i < MAX_HERE; i++) {    /* the last level's things went with it */
        SDL_zero(s.here[i]);
        s.here[i].pickup = -1;
    }
    SDL_zeroa(s.record);
    SDL_zeroa(s.key);
    s.on = 0;
    s.edit = Port_CollectEditing();
    if (Port_OnlineActive() || GameSettings_GetCodeVariable(0x198, 0) != 0 || PlayerManager_PlayerHumanCount() > 1) {
        return;
    }
    LevelName(s.level, sizeof(s.level));
    if (s.level[0] == 0) {
        return;
    }
    for (i = 0; i < NUM_KINDS; i++) {
        int j, wanted = s.edit;
        s32 slot;
        DataPack *pack;

        for (j = 0; j < s_numPickups && !wanted; j++) {
            wanted = s_pickups[j].kind == i && !s_pickups[j].found && SDL_strcasecmp(s_pickups[j].level, s.level) == 0;
        }
        if (!wanted) {
            continue;
        }
        slot = FileStreaming_LoadDataPack((void *)(itemPack != NULL ? itemPack : "HW_Items"), 2, s_kinds[i].pack, 0);
        pack = slot >= 0 ? FileStreaming_InitializeDataPack((u32)slot, 2, 1) : NULL;
        if (pack != NULL) {
            s.record[i] = (ItemRecord *)DataPack_GetScript(pack, (s32)s_kinds[i].pack);
        } else {
            Port_Log("collectibles: the %s's pack did not load", s_kinds[i].name);
        }
        any = 1;
    }
    s.on = any;
    for (i = 0; any && i < s_numPickups; i++) {
        if (SDL_strcasecmp(s_pickups[i].level, s.level) == 0 && (s.edit || !s_pickups[i].found)) {
            Put(i, 0);
        }
    }
}

void Port_CollectRestart(void) {
    int i;

    for (i = 0; s.on && i < MAX_HERE; i++) {
        if (s.here[i].pickup >= 0) {
            LetGo(&s.here[i]);
        }
    }
}

static CarA *PlayersCar(void) {
    Player *player = PlayerManager_PlayerHumanCount() > 0 ? PlayerManager_GetHumanPlayerByIndex(0) : NULL;
    Thing *thing = player != NULL ? (Thing *)GETP(player->vehicle) : NULL;

    return thing != NULL && thing->type == THING_TYPE_CAR ? (CarA *)thing : NULL;
}

/* A line where the HUD names the item picked up. */
static void Say(CarA *car, const char *text) {
    static struct {
        u32 slot;               /* a table of one string, as the packs have them */
        char text[60];
    } line;

    SDL_strlcpy(line.text, text, sizeof(line.text));
    line.slot = HND(line.text);
    car->pickupId = HND(&line);
}

static void SaySkin(CarA *car, const char *text) {
    static struct {
        u32 slot;
        char text[60];
    } line;

    SDL_strlcpy(line.text, text, sizeof(line.text));
    line.slot = HND(line.text);
    car->stuntPopup.h = HND(&line);
}

static f32 Away(const CarA *car, const f32 *pos) {
    f32 x = car->base.pos.x - pos[0], y = car->base.pos.y - pos[1], z = car->base.pos.z - pos[2];

    return x * x + y * y + z * z;
}

/* The editor's keys. */
static void Place(CarA *car) {
    char text[60];
    int i, n;

    if (s.key[0]) {
        s.kind = (s.kind + 1) % NUM_KINDS;
        SDL_snprintf(text, sizeof(text), "Next: %s", s_kinds[s.kind].name);
        Say(car, text);
    }
    if (s.key[1] && s_numPickups < MAX_PICKUPS) {
        Pickup *p = &s_pickups[s_numPickups];

        SDL_zerop(p);
        n = 1;
        do {
            char *c;

            SDL_snprintf(p->id, sizeof(p->id), "%s-%d", s_kinds[s.kind].name, n++);
            for (c = p->id; *c; c++) {
                *c = *c == ' ' ? '-' : *c;
            }
        } while (Find(p->id) >= 0);
        SDL_strlcpy(p->level, s.level, sizeof(p->level));
        p->kind = s.kind;
        p->pos[0] = car->base.pos.x;
        p->pos[1] = car->base.pos.y - 2.0f;     /* about the ground: the item stands above its point */
        p->pos[2] = car->base.pos.z;
        s_numPickups++;
        Put(s_numPickups - 1, 3000);
        SDL_snprintf(text, sizeof(text), Save() ? "Put down %s" : "%s: not saved", p->id);
        Say(car, text);
        Port_Log("collectibles: %s in %s at %g %g %g", p->id, p->level, p->pos[0], p->pos[1], p->pos[2]);
    }
    if (s.key[2]) {
        int best = -1;

        for (i = 0; i < s_numPickups; i++) {
            if (SDL_strcasecmp(s_pickups[i].level, s.level) == 0 &&
                (best < 0 || Away(car, s_pickups[i].pos) < Away(car, s_pickups[best].pos))) {
                best = i;
            }
        }
        if (best >= 0 && Away(car, s_pickups[best].pos) < 200.0f * 200.0f) {
            struct Here *h = HereOf(best);

            if (h != NULL) {
                LetGo(h);
                h->pickup = -1;
            }
            SDL_snprintf(text, sizeof(text), "Took away %s", s_pickups[best].id);
            SDL_memmove(&s_pickups[best], &s_pickups[best + 1], (size_t)(--s_numPickups - best) * sizeof(*s_pickups));
            for (i = 0; i < MAX_HERE; i++) {
                s.here[i].pickup -= s.here[i].pickup > best;
            }
            Save();
        } else {
            SDL_strlcpy(text, "None near here", sizeof(text));
        }
        Say(car, text);
    }
    s_generation += s.key[1] || s.key[2];
    SDL_zeroa(s.key);
}

void Port_CollectHeartbeat(void) {
    CarA *car;
    int i;

    if (!s.on || (car = PlayersCar()) == NULL) {
        return;
    }
    if (s.edit && (s.key[0] || s.key[1] || s.key[2])) {
        Place(car);
    }
    for (i = 0; i < MAX_HERE; i++) {
        struct Here *h = &s.here[i];
        const Pickup *p = h->pickup >= 0 ? &s_pickups[h->pickup] : NULL;
        ItemRecord *record;
        ItemParams params __attribute__((aligned(16)));
        ItemThing *thing;
        f32 away;

        if (p == NULL) {
            continue;
        }
        h->wait -= h->wait > 0 ? g_iDeltaTimeMS : 0;
        away = Away(car, p->pos);
        if (GETP(h->spawn.thing) != NULL) {
            if (away > (f32)FAR * FAR) {
                LetGo(h);
            }
            continue;
        }
        if (h->wait > 0 || away > (f32)NEAR * NEAR || (s.edit && away < 30.0f * 30.0f)) {
            continue;
        }
        record = GETP(h->spawn.record);
        SDL_zero(params);
        params.pos = h->spawn.pos;
        params.pos.y += record->height;
        params.quat.w = 1.0f;
        params.drawDist = DRAW;
        SETP(params.record, record);
        thing = (ItemThing *)ThingManager_DARYL_CreateThing(THING_TYPE_ITEM, &params);
        if (thing != NULL) {
            SETP(h->spawn.thing, thing);
            SETP(thing->spawner, &h->spawn);
            SETP(thing->base.trigger, &h->spawn);
            thing->base.flags |= 1;
        }
    }
}

static struct Here *Ours(const void *spawner) {
    const u8 *p = spawner;

    return p >= (const u8 *)s.here && p < (const u8 *)(s.here + MAX_HERE) ? &s.here[(p - (const u8 *)s.here) / sizeof(s.here[0])] : NULL;
}

int Port_CollectOwns(const ItemThing *item) {
    return s.on && Ours(GETP(item->spawner)) != NULL;
}

int Port_CollectRefuses(const CarA *car, const ItemThing *item) {
    return Port_CollectOwns(item) && !Player_IsHuman(GETP(car->base.player));
}

void Port_CollectPicked(CarA *car, const void *spawner) {
    struct Here *h = s.on && spawner != NULL ? Ours(spawner) : NULL;
    Pickup *p;
    char text[60];
    int i, opened = 0;

    if (h == NULL || h->pickup < 0) {
        return;
    }
    p = &s_pickups[h->pickup];
    if (s.edit) {               /* it comes back, and counts for nothing */
        h->wait = 4000;
        h->spawn.timer = 0;
        SDL_snprintf(text, sizeof(text), "This is %s", p->id);
        Say(car, text);
        return;
    }
    text[0] = 0;
    for (i = 0; i < s_numRules; i++) {  /* those it opens: closed without it */
        const Rule *r = &s_rules[i];
        const char *name = SDL_strchr(r->skin, '/');
        int have, need;

        p->found = 0;
        if (Open(r)) {
            continue;
        }
        p->found = 1;
        Count(r, &have, &need);
        if (have >= need) {
            if (++opened == 1) {
                SDL_snprintf(text, sizeof(text), "New skin: %s", name != NULL ? name + 1 : r->skin);
            } else {
                SDL_snprintf(text, sizeof(text), "%d new skins", opened);
            }
            Port_Log("collectibles: skin %s opened", r->skin);
        } else if (text[0] == 0 && r->kind == p->kind && (r->level[0] == 0 || SDL_strcasecmp(r->level, p->level) == 0)) {
            SDL_snprintf(text, sizeof(text), "%c%s %d of %d", SDL_toupper(s_kinds[p->kind].name[0]), s_kinds[p->kind].name + 1, have, need);
        }
    }
    if (text[0] != 0) {
        Say(car, text);
    }
    if (opened > 0) {
        SaySkin(car, opened > 1 ? "Skins unlocked!" : "Skin unlocked!");
    }
    p->found = 1;
    h->pickup = -1;
    s_generation++;
    Port_Log("collectibles: found %s in %s", p->id, p->level);
    GameSettings_PortNoteFound();
}

void Port_CollectKey(int what) {
    if (what >= 0 && what < 3) {
        s.key[what] = 1;
    }
}
