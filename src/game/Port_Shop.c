/* What the shop sells, the gold gears and what they bought (Port_Shop.h). Port-only file.
 *
 *   {
 *     "format_version": 1,
 *     "gears_per_car": 3,
 *     "wares": {
 *       "rim/PR5 VX": 25,
 *       "topper/Top Hat": 10,
 *       "nitro/Blue Burner": 15,
 *       "skin/MS-T Suzuka/Techno": 40
 *     }
 *   }
 *
 * A ware is locked until it is bought, for its price in gears; what isn't on the list is free. The list is the player's
 * own shop.jsonc in the preferences folder when there is one (HWVX_SHOP names another), else the one shipped in extras/.
 *
 * garage.jsonc keeps the gears and the wares bought, for each save. */
#include <SDL3/SDL.h>

#include "common.h"
#include "Port_Collect.h"
#include "Port_Shop.h"
#include "jsonc.h"

enum { MAX_WARES = 512, MAX_GEARS = 99999 };

typedef struct Ware {
    int kind, price, bought, stash;
    char name[96];
} Ware;
static Ware *s_ware;
static int s_num, s_loaded, s_perCar = 3;
static int s_gears, s_gearsStash;
static unsigned s_generation = 1;

static const char *const s_kinds[PORT_SHOP_KINDS] = { "rim/", "skin/", "topper/", "nitro/" };

/* ---- the list --------------------------------------------------------------------- */

static char *PrefFile(const char *name) {
    char *pref = Port_PrefPath(), *path = NULL;

    if (pref != NULL) {
        SDL_asprintf(&path, "%s%s", pref, name);
        SDL_free(pref);
    }
    return path;
}

static int SDLCALL Cheaper(const void *a, const void *b) {
    const Ware *p = a, *q = b;

    return p->price != q->price ? p->price - q->price : SDL_strcasecmp(p->name, q->name);
}

static void ReadList(const JsonNode *doc, const char *path) {
    const JsonNode *l = Json_Get(doc, "wares"), *x;
    int k;

    s_perCar = SDL_clamp((int)Json_GetInt(doc, "gears_per_car", 3), 0, 12);
    for (x = l != NULL && l->type == JSON_OBJECT ? l->child : NULL; x != NULL && s_num < MAX_WARES; x = x->next) {
        long long price = Json_GetInt(l, x->key, -1);

        for (k = 0; k < PORT_SHOP_KINDS && SDL_strncasecmp(x->key, s_kinds[k], SDL_strlen(s_kinds[k])) != 0; k++) {
        }
        if (k == PORT_SHOP_KINDS || price < 1 || price > MAX_GEARS) {
            Port_Log("shop: %s: %s left out: %s", path, x->key, k == PORT_SHOP_KINDS ? "it starts with none of rim/, skin/, topper/, nitro/" : "no price");
            continue;
        }
        s_ware[s_num].kind = k;
        s_ware[s_num].price = (int)price;
        SDL_strlcpy(s_ware[s_num].name, x->key + SDL_strlen(s_kinds[k]), sizeof(s_ware[s_num].name));
        s_num++;
    }
    SDL_qsort(s_ware, (size_t)s_num, sizeof(*s_ware), Cheaper);
}

static void Load(void) {
    const char *env = SDL_getenv("HWVX_SHOP");
    char *path, *text, *dir, err[160] = "";
    JsonNode *doc;
    size_t n = 0;

    if (s_loaded) {
        return;
    }
    s_loaded = 1;
    if ((s_ware = SDL_calloc(MAX_WARES, sizeof(*s_ware))) == NULL) {
        return;
    }
    path = env != NULL && *env != 0 ? SDL_strdup(env) : PrefFile("shop.jsonc");
    text = path != NULL ? SDL_LoadFile(path, &n) : NULL;
    if (text == NULL && (dir = Port_ExtrasDir()) != NULL) {
        SDL_free(path);
        path = NULL;
        SDL_asprintf(&path, "%sshop.jsonc", dir);
        text = path != NULL ? SDL_LoadFile(path, &n) : NULL;
        SDL_free(dir);
    }
    if (text != NULL) {
        if ((doc = Json_Parse(text, n, err, sizeof(err))) != NULL) {
            ReadList(doc, path);
            Port_Log("shop: %s: %d wares, %d gears a car", path, s_num, s_perCar);
            Json_Free(doc);
        } else {
            Port_Log("shop: %s: %s", path, err);
        }
    }
    SDL_free(text);
    SDL_free(path);
}

int Port_ShopCount(void) {
    Load();
    return s_num;
}

const char *Port_ShopWare(int i, int *kind, int *price, int *bought) {
    if (i < 0 || i >= Port_ShopCount()) {
        return NULL;
    }
    *kind = s_ware[i].kind;
    *price = s_ware[i].price;
    *bought = s_ware[i].bought;
    return s_ware[i].name;
}

int Port_ShopLocked(int kind, const char *name, int *price) {
    int i, n = Port_ShopCount();

    for (i = 0; i < n; i++) {
        if (s_ware[i].kind == kind && SDL_strcasecmp(s_ware[i].name, name) == 0) {
            if (price != NULL) {
                *price = s_ware[i].price;
            }
            return !s_ware[i].bought && !GameSettings_IsCheatEnabled(1);    /* (the game's own cheat that opens every car) */
        }
    }
    return 0;
}

unsigned Port_ShopGeneration(void) {
    return s_generation;
}

int Port_ShopBuy(int i) {
    if (i < 0 || i >= Port_ShopCount() || s_ware[i].bought || s_ware[i].price > s_gears) {
        return 0;
    }
    s_gears -= s_ware[i].price;
    s_ware[i].bought = 1;
    s_generation++;
    Port_Log("shop: %s%s bought for %d, %d gears left", s_kinds[s_ware[i].kind], s_ware[i].name, s_ware[i].price, s_gears);
    GameSettings_PortNoteFound();
    return 1;
}

/* ---- the gears, and the save ----------------------------------------------------------- */

int Port_ShopGears(void) {
    return s_gears;
}

void Port_ShopEarn(int gears) {
    s_gears = SDL_clamp(s_gears + gears, 0, MAX_GEARS);
}

int Port_ShopPerCar(void) {
    Load();
    return s_num > 0 ? s_perCar : 0;
}

void Port_ShopNew(void) {
    int i, n = Port_ShopCount();

    s_gears = 0;
    for (i = 0; i < n; i++) {
        s_ware[i].bought = 0;
    }
    s_generation++;
}

/* { "saves": { "<the save's name>": { "gears": 12, "bought": { "rim/PR5 VX": true } } } }; NULL without one. One that
 * can't be read is put aside before a new one is written. */
static JsonNode *ReadGarage(const char *path, int writing) {
    size_t n = 0;
    char err[160] = "", *text = path != NULL ? SDL_LoadFile(path, &n) : NULL, *aside = NULL;
    JsonNode *doc = text != NULL ? Json_Parse(text, n, err, sizeof(err)) : NULL;

    if (text != NULL && (doc == NULL || doc->type != JSON_OBJECT)) {
        Port_Log("shop: %s can't be read: %s", path, err);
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

void Port_ShopLoaded(const char *save) {
    char *path = PrefFile("garage.jsonc"), key[104];
    JsonNode *doc = ReadGarage(path, 0);
    const JsonNode *mine = Json_Get(Json_Get(doc, "saves"), save), *bought = Json_Get(mine, "bought");
    int i;

    Port_ShopNew();
    Port_ShopEarn((int)SDL_clamp(Json_GetInt(mine, "gears", 0), 0, MAX_GEARS));
    for (i = 0; i < s_num; i++) {
        SDL_snprintf(key, sizeof(key), "%s%s", s_kinds[s_ware[i].kind], s_ware[i].name);
        s_ware[i].bought = Json_GetBool(bought, key, 0);
    }
    Json_Free(doc);
    SDL_free(path);
}

void Port_ShopSaved(const char *save) {
    char *path = PrefFile("garage.jsonc"), *part = NULL, key[104];
    JsonNode *doc, *mine, *bought;
    JsonWriter w;
    int i, any = s_gears > 0;

    Load();
    for (i = 0; i < s_num; i++) {
        any |= s_ware[i].bought;
    }
    doc = ReadGarage(path, any);
    if (path == NULL || (doc == NULL && !any) || (doc == NULL && (doc = Json_NewObject()) == NULL) ||
        (mine = Json_ObjectMember(doc, "saves")) == NULL || (mine = Json_ObjectMember(mine, save)) == NULL ||
        (bought = Json_ObjectMember(mine, "bought")) == NULL) {
        Json_Free(doc);
        SDL_free(path);
        return;
    }
    Json_RemoveMember(mine, "gears");
    Json_Append(mine, Json_NewInt(s_gears), "gears");
    for (i = 0; i < s_num; i++) {       /* (those of another list stay as they are) */
        SDL_snprintf(key, sizeof(key), "%s%s", s_kinds[s_ware[i].kind], s_ware[i].name);
        Json_RemoveMember(bought, key);
        if (s_ware[i].bought) {
            Json_Append(bought, Json_NewBool(1), key);
        }
    }
    Jw_Init(&w);
    Jw_BeginObject(&w, NULL, 0);
    Jw_Comment(&w, "The gold gears, and what they bought, by the save's name (src/game/Port_Shop.c).");
    Jw_Node(&w, "saves", Json_Get(doc, "saves"));
    Jw_EndObject(&w);
    if (w.failed || SDL_asprintf(&part, "%s.tmp", path) < 0 || !SDL_SaveFile(part, w.buf, w.len) || !SDL_RenamePath(part, path)) {
        Port_Log("shop: %s not written: %s", path, SDL_GetError());
    }
    Jw_Free(&w);
    Json_Free(doc);
    SDL_free(part);
    SDL_free(path);
}

void Port_ShopStash(int restore) {
    int i, n = Port_ShopCount();

    if (restore) {
        s_gears = s_gearsStash;
    } else {
        s_gearsStash = s_gears;
    }
    for (i = 0; i < n; i++) {
        if (restore) {
            s_ware[i].bought = s_ware[i].stash;
        } else {
            s_ware[i].stash = s_ware[i].bought;
        }
    }
    s_generation++;
}
