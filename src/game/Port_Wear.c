/* What a car wears (Port_Wear.h): the folders, the pictures for the menus, the picks. Port-only file.
 *
 * A folder's files come from the player's own (rims/, toppers/, nitro/ in the preferences folder) and from the one shipped
 * beside the program (Port_ExtrasDir); one in the player's own with the same name is used instead. A .png of the same name
 * is its picture in the menus. What is worn is kept for each car by the file's name (rims.cfg and its kin), so a file may
 * go and come back. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "Port_CarModel.h"
#include "Port_Collect.h"
#include "Port_Nitro.h"
#include "Port_Rims.h"
#include "Port_Shop.h"
#include "Port_Skins.h"
#include "Port_Toppers.h"
#include "Port_Wear.h"

enum { MAX_WARES = 512, PLAYERS = 8, MAX_PICKS = 512, SHELVES = 3 };

extern GXTexObj m_gxTexObjArray[];
void GX_TexInvalidate(const void *p, u32 size);

/* ---- the kinds ------------------------------------------------------------------------------ */

typedef struct Shelf {
    const char *dir, *env, *ending, *help;
    void (*forget)(void);           /* its files changed: what was made of them goes */
    PortWare *ware[MAX_WARES];
    int num;
    u64 signature;
    int read;
} Shelf;

static Shelf s_shelf[SHELVES] = {
    { "rims", "HWVX_RIMS_DIR", ".glb", g_rimsHelp, Port_RimsForget, { 0 }, 0, 0, 0 },
    { "toppers", "HWVX_TOPPERS_DIR", ".glb", g_toppersHelp, Port_ToppersForget, { 0 }, 0, 0, 0 },
    { "nitro", "HWVX_NITRO_DIR", ".jsonc", g_nitroHelp, Port_NitroForget, { 0 }, 0, 0, 0 },
};

static const struct {
    int shelf, shop;
    const char *config, *stock;     /* stock: the car as it comes */
} s_kind[PORT_WEAR_KINDS] = {
    { 0, PORT_SHOP_RIM, "rims.cfg", "Stock Wheels" },
    { 1, PORT_SHOP_TOPPER, "toppers.cfg", "No Topper" },
    { 2, PORT_SHOP_NITRO, "flames.cfg", "Stock Flames" },
    { 2, PORT_SHOP_NITRO, "trails.cfg", "Stock Trail" },
};

static unsigned s_changes = 1;      /* another number each time a pick or the files changed */

static Shelf *ShelfOf(int wear) {
    return &s_shelf[s_kind[wear].shelf];
}

/* ---- the folders ------------------------------------------------------------------------------ */

static char *OwnDir(const Shelf *sh) {
    const char *env = SDL_getenv(sh->env);
    char *pref, *dir = NULL, *path = NULL;
    SDL_PathInfo info;

    if (env != NULL && *env != 0) {
        size_t n = SDL_strlen(env);

        SDL_asprintf(&dir, "%s%s", env, env[n - 1] == '/' || env[n - 1] == '\\' ? "" : "/");
        return dir;
    }
    if ((pref = Port_PrefPath()) == NULL) {
        return NULL;
    }
    SDL_asprintf(&dir, "%s%s/", pref, sh->dir);
    SDL_free(pref);
    if (dir != NULL && !sh->read && !SDL_GetPathInfo(dir, &info) && SDL_CreateDirectory(dir) &&
        SDL_asprintf(&path, "%sREADME.txt", dir) >= 0) {
        SDL_SaveFile(path, sh->help, SDL_strlen(sh->help));
    }
    SDL_free(path);
    return dir;
}

char *Port_WearDir(int wear) {
    return OwnDir(ShelfOf(wear));
}

static char *ShippedDir(const Shelf *sh) {
    char *extras = Port_ExtrasDir(), *dir = NULL;

    if (extras != NULL) {
        SDL_asprintf(&dir, "%s%s/", extras, sh->dir);
        SDL_free(extras);
    }
    return dir;
}

typedef struct Adding {
    Shelf *shelf;
    int shipped;
} Adding;

static SDL_EnumerationResult SDLCALL Add(void *userdata, const char *dirname, const char *fname) {
    const Adding *a = userdata;
    Shelf *sh = a->shelf;
    PortWare *r;
    SDL_PathInfo info;
    int i, n = (int)SDL_strlen(fname) - (int)SDL_strlen(sh->ending);

    if (fname[0] == '.' || n < 1 || n > 47 || SDL_strcasecmp(fname + n, sh->ending) != 0) {
        return SDL_ENUM_CONTINUE;
    }
    for (i = 0; i < sh->num; i++) {
        if (SDL_strncasecmp(sh->ware[i]->name, fname, (size_t)n) == 0 && sh->ware[i]->name[n] == 0) {
            return SDL_ENUM_CONTINUE;       /* (the player's own comes first) */
        }
    }
    if (sh->num == MAX_WARES || (r = SDL_calloc(1, sizeof(*r))) == NULL) {
        return SDL_ENUM_CONTINUE;
    }
    r->shipped = a->shipped;
    SDL_asprintf(&r->name, "%.*s", n, fname);
    SDL_asprintf(&r->path, "%s%s", dirname, fname);
    if (SDL_asprintf(&r->picture, "%s%.*s.png", dirname, n, fname) >= 0 && !SDL_GetPathInfo(r->picture, &info)) {
        SDL_free(r->picture);
        r->picture = NULL;
    }
    if (r->name != NULL && r->path != NULL) {
        sh->ware[sh->num++] = r;
    }
    return SDL_ENUM_CONTINUE;
}

/* By name, numbers in them by how much they are: 3 Spoke before 10 Spoke. */
static int SDLCALL ByName(const void *a, const void *b) {
    const char *p = (*(PortWare *const *)a)->name, *q = (*(PortWare *const *)b)->name;

    while (*p && *q) {
        if (SDL_isdigit((u8)*p) && SDL_isdigit((u8)*q)) {
            char *pe, *qe;
            long x = SDL_strtol(p, &pe, 10), y = SDL_strtol(q, &qe, 10);

            if (x != y) {
                return x < y ? -1 : 1;
            }
            p = pe;
            q = qe;
        } else {
            int x = SDL_tolower((u8)*p++), y = SDL_tolower((u8)*q++);

            if (x != y) {
                return x - y;
            }
        }
    }
    return (u8)*p - (u8)*q;
}

static SDL_EnumerationResult SDLCALL LookAt(void *userdata, const char *dirname, const char *fname) {
    char *path = NULL;
    SDL_PathInfo info;
    u64 h = 0xCBF29CE484222325ull;
    const char *p;

    if (SDL_asprintf(&path, "%s%s", dirname, fname) >= 0 && SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE) {
        for (p = fname; *p; p++) {
            h = (h ^ (u8)*p) * 0x100000001B3ull;
        }
        h = (h ^ info.size) * 0x100000001B3ull;
        *(u64 *)userdata += (h ^ (u64)info.modify_time) * 0x100000001B3ull;
    }
    SDL_free(path);
    return SDL_ENUM_CONTINUE;
}

static void DropIcons(const Shelf *sh);
static void LoadPicks(void);

static void ReadShelf(Shelf *sh) {
    char *own = OwnDir(sh), *shipped = ShippedDir(sh);
    Adding a = { sh, 0 };
    u64 now = 1;
    int i;

    if (own != NULL) {
        SDL_EnumerateDirectory(own, LookAt, &now);
    }
    if (shipped != NULL) {
        SDL_EnumerateDirectory(shipped, LookAt, &now);
    }
    if (!sh->read || now != sh->signature) {
        sh->read = 1;
        sh->signature = now;
        s_changes++;
        DropIcons(sh);
        sh->forget();
        for (i = 0; i < sh->num; i++) {
            SDL_free(sh->ware[i]->name);
            SDL_free(sh->ware[i]->path);
            SDL_free(sh->ware[i]->picture);
            SDL_free(sh->ware[i]);
            sh->ware[i] = NULL;
        }
        sh->num = 0;
        if (own != NULL) {
            SDL_EnumerateDirectory(own, Add, &a);
        }
        a.shipped = 1;
        if (shipped != NULL) {
            SDL_EnumerateDirectory(shipped, Add, &a);
        }
        if (sh->num > 0) {
            SDL_qsort(sh->ware, (size_t)sh->num, sizeof(sh->ware[0]), ByName);
            Port_Log("%s: %d", sh->dir, sh->num);
        }
    }
    SDL_free(own);
    SDL_free(shipped);
}

void Port_WearRefresh(void) {
    int i;

    LoadPicks();
    for (i = 0; i < SHELVES; i++) {
        ReadShelf(&s_shelf[i]);
    }
}

int Port_WearCount(int wear) {
    Shelf *sh = ShelfOf(wear);

    if (!sh->read) {
        Port_WearRefresh();
    }
    return sh->num;
}

PortWare *Port_WearWare(int wear, int i) {
    return i >= 1 && i <= Port_WearCount(wear) ? ShelfOf(wear)->ware[i - 1] : NULL;
}

const char *Port_WearName(int wear, int i) {
    const PortWare *w = Port_WearWare(wear, i);

    return w != NULL ? w->name : s_kind[wear].stock;
}

int Port_WearNamed(int wear, const char *name) {
    int i, n = Port_WearCount(wear);

    for (i = 0; name != NULL && i < n; i++) {
        if (SDL_strcasecmp(ShelfOf(wear)->ware[i]->name, name) == 0) {
            return i + 1;
        }
    }
    return 0;
}

const char *Port_WearError(int wear, int i) {
    const PortWare *w = Port_WearWare(wear, i);

    return w != NULL ? w->error : NULL;
}

int Port_WearLocked(int wear, int i, int *price) {
    const PortWare *w = Port_WearWare(wear, i);

    return w != NULL && Port_ShopLocked(s_kind[wear].shop, w->name, price);
}

/* ---- the pictures for the menus ------------------------------------------------------------------- */

typedef struct Icon {
    PortWare *ware;             /* NULL: free */
    int side;                   /* which of its two: a nitro has one for its flames, one for its trail */
    u8 *image;                  /* NULL: it can't be read */
    u32 size, used;
} Icon;
static Icon s_icon[PORT_WEAR_ICONS];
static u32 s_iconClock;

static void DropIcon(Icon *c) {
    if (c->image != NULL) {
        GX_TexInvalidate(c->image, c->size);
        SDL_free(c->image);
    }
    if (c->ware != NULL) {
        c->ware->icon[c->side] = 0;
    }
    SDL_zerop(c);
}

static void DropIcons(const Shelf *sh) {
    int i, k;

    for (i = 0; i < PORT_WEAR_ICONS; i++) {
        for (k = 0; s_icon[i].ware != NULL && k < sh->num; k++) {
            if (sh->ware[k] == s_icon[i].ware) {
                DropIcon(&s_icon[i]);
            }
        }
    }
}

u16 Port_WearPicture(int wear, int i, u16 none) {
    static u64 since, spent;
    int k, w = 0, h = 0, nitro = wear == PORT_WEAR_FLAME || wear == PORT_WEAR_TRAIL, side = wear == PORT_WEAR_TRAIL;
    PortWare *r = Port_WearWare(wear, i);
    Icon *c = NULL;
    u64 now;

    if (r == NULL || (r->picture == NULL && !nitro)) {
        return none;
    }
    if (r->icon[side] > 0) {
        c = &s_icon[r->icon[side] - 1];
        c->used = ++s_iconClock;
        return c->image != NULL ? (u16)(PORT_WEAR_TEXTURE + r->icon[side] - 1) : none;
    }
    now = SDL_GetTicksNS();         /* the grid shows them all at once: not all in one frame */
    if (now - since > 12 * SDL_NS_PER_MS) {
        since = now;
        spent = 0;
    } else if (spent > 6 * SDL_NS_PER_MS) {
        return none;
    }
    for (k = 0; k < PORT_WEAR_ICONS; k++) {
        if (c == NULL || s_icon[k].used < c->used) {
            c = &s_icon[k];
        }
    }
    DropIcon(c);
    c->ware = r;
    c->side = side;
    c->used = ++s_iconClock;
    c->image = nitro ? Port_NitroIcon(i, side, &w, &h) : Port_PictureLoad(r->picture, 512, &w, &h);
    c->size = (u32)w * (u32)h * 4;
    r->icon[side] = (int)(c - s_icon) + 1;
    spent += SDL_GetTicksNS() - now;
    if (c->image == NULL) {
        return none;
    }
    GXInitTexObj(&m_gxTexObjArray[PORT_WEAR_TEXTURE + r->icon[side] - 1], c->image, (u16)w, (u16)h, 6, 0, 0, 0);
    return (u16)(PORT_WEAR_TEXTURE + r->icon[side] - 1);
}

/* What they are drawn with: most rims have the same picture of a tyre. */
static struct {
    const void *px;
    int w, h;
} s_surface[PORT_WEAR_SURFACES];
static int s_numSurfaces;

u16 Port_WearSurface(const void *px, int w, int h) {
    int i;

    for (i = 0; i < s_numSurfaces; i++) {
        if (s_surface[i].w == w && s_surface[i].h == h && SDL_memcmp(s_surface[i].px, px, (size_t)w * (size_t)h * 4) == 0) {
            return (u16)(PORT_WEAR_TEXTURE + PORT_WEAR_ICONS + i);
        }
    }
    if (i == PORT_WEAR_SURFACES || px == NULL) {
        Port_Log("rims, toppers: too many different pictures on them: some are drawn without");
        return 0xFFFF;
    }
    s_surface[i].px = px;
    s_surface[i].w = w;
    s_surface[i].h = h;
    s_numSurfaces++;
    GXInitTexObj(&m_gxTexObjArray[PORT_WEAR_TEXTURE + PORT_WEAR_ICONS + i], (void *)px, (u16)w, (u16)h, 6, 1, 1, 0);
    return (u16)(PORT_WEAR_TEXTURE + PORT_WEAR_ICONS + i);
}

const PortWearModel *Port_WearModelOf(PortWare *r) {
    PortWearModel *m;
    int i, w, h;

    if (r == NULL || r->error != NULL) {
        return NULL;
    }
    if (r->data != NULL) {
        return r->data;
    }
    m = SDL_calloc(1, sizeof(*m));
    if (m == NULL || (m->model = Port_PropModelOpen(r->path, &r->error)) == NULL) {
        SDL_free(m);
        r->error = "out of memory";
        return NULL;
    }
    for (i = 0; i < (int)SDL_arraysize(m->surface); i++) {
        const void *px = r->error == NULL && i < Port_PropModelPictures(m->model) ? Port_PropModelPicture(m->model, i, &w, &h) : NULL;

        m->surface[i] = px != NULL ? Port_WearSurface(px, w, h) : 0xFFFF;
    }
    if (r->error != NULL) {     /* (what is wrong is said in the model's own memory) */
        Port_Log("%s can't be used: %s", r->path, r->error);
        SDL_free(m);
        return NULL;
    }
    r->data = m;                /* (it stays in memory with the file gone: its pictures are textures) */
    return m;
}

/* ---- the picks ------------------------------------------------------------------------------- */

typedef struct Pick {
    int player, wear;
    char *car, *ware;               /* Port_SkinsCarKey's; the file's name */
} Pick;
static Pick s_pick[MAX_PICKS * PORT_WEAR_KINDS];
static int s_numPicks, s_loaded;
static struct {
    int on, car, ware;
    u32 at;                         /* the clock then: a menu that is gone no longer says it */
} s_try[PLAYERS][PORT_WEAR_KINDS];
static u32 s_clock;                 /* counts the cars drawn */

static char *ConfigPath(int wear) {
    char *pref = Port_PrefPath(), *path = NULL;

    if (pref != NULL) {
        SDL_asprintf(&path, "%s%s", pref, s_kind[wear].config);
        SDL_free(pref);
    }
    return path;
}

static Pick *PickOf(int player, int wear, const char *car) {
    int i;

    for (i = 0; i < s_numPicks; i++) {
        if (s_pick[i].player == player && s_pick[i].wear == wear && SDL_strcasecmp(s_pick[i].car, car) == 0) {
            return &s_pick[i];
        }
    }
    return NULL;
}

static void Want(int player, int wear, const char *car, const char *ware) {
    Pick *p = PickOf(player, wear, car);

    if (p == NULL && ware != NULL && s_numPicks < MAX_PICKS * PORT_WEAR_KINDS) {
        p = &s_pick[s_numPicks];
        p->player = player;
        p->wear = wear;
        p->car = SDL_strdup(car);
        p->ware = NULL;
        s_numPicks += p->car != NULL;
    }
    if (p != NULL && p->car != NULL) {
        SDL_free(p->ware);
        p->ware = ware != NULL ? SDL_strdup(ware) : NULL;
    }
    s_changes++;
}

static void LoadPicks(void) {
    char *path, *text, *line, *save;
    int wear;

    if (s_loaded) {
        return;
    }
    s_loaded = 1;
    for (wear = 0; wear < PORT_WEAR_KINDS; wear++) {
        path = ConfigPath(wear);
        text = path != NULL ? SDL_LoadFile(path, NULL) : NULL;
        save = NULL;
        for (line = text != NULL ? SDL_strtok_r(text, "\r\n", &save) : NULL; line != NULL; line = SDL_strtok_r(NULL, "\r\n", &save)) {
            char *eq = SDL_strchr(line, '=');

            if (line[0] != '#' && eq != NULL && eq[1] != 0) {
                *eq = 0;
                Want(0, wear, line, eq + 1);
            }
        }
        SDL_free(text);
        SDL_free(path);
    }
}

static void SavePicks(int wear) {
    char *path = ConfigPath(wear);
    SDL_IOStream *f = path != NULL ? SDL_IOFromFile(path, "wb") : NULL;
    int i, ok = f != NULL;

    if (f != NULL) {
        SDL_IOprintf(f, "# HWVX %.*s: the one picked for each car.\n", (int)SDL_strlen(s_kind[wear].config) - 4, s_kind[wear].config);
        for (i = 0; i < s_numPicks; i++) {
            if (s_pick[i].player == 0 && s_pick[i].wear == wear && s_pick[i].ware != NULL) {
                SDL_IOprintf(f, "%s=%s\n", s_pick[i].car, s_pick[i].ware);
            }
        }
        ok = SDL_CloseIO(f);
    }
    if (!ok) {
        Port_Log("%s can't be written: %s", path != NULL ? path : s_kind[wear].config, SDL_GetError());
    }
    SDL_free(path);
}

static int PlayerOf(int player) {
    return player <= 1 ? 0 : player <= PLAYERS ? player - 1 : -1;
}

int Port_WearAt(int player, int wear, int car) {
    char key[96];
    const Pick *p;
    int who = PlayerOf(player), i;

    if (who < 0 || Port_WearCount(wear) == 0 || !Port_SkinsCarKey(car, key, sizeof(key)) || (p = PickOf(who, wear, key)) == NULL ||
        p->ware == NULL) {
        return 0;
    }
    i = Port_WearNamed(wear, p->ware);
    return i > 0 && !Port_WearLocked(wear, i, NULL) ? i : 0;        /* (another save's pick) */
}

void Port_WearPick(int player, int wear, int car, int i) {
    char key[96];
    int who = PlayerOf(player);

    if (who >= 0 && Port_SkinsCarKey(car, key, sizeof(key))) {
        Want(who, wear, key, i > 0 ? Port_WearName(wear, i) : NULL);
        if (who == 0) {
            SavePicks(wear);
        }
    }
}

void Port_WearTry(int player, int wear, int car, int i) {
    int who = PlayerOf(player);

    if (who >= 0) {
        s_try[who][wear].on = i >= 0;
        s_try[who][wear].car = car;
        s_try[who][wear].ware = i;
        s_try[who][wear].at = s_clock;
    }
}

/* Port_WearAt, for every car drawn: asked again only when what it says could be another. */
static int Worn(int who, int wear, int number) {
    static struct {
        int car, ware;              /* car: its number + 1 */
        unsigned picks, shop;
    } s_worn[PLAYERS][PORT_WEAR_KINDS];

    if (s_worn[who][wear].car != number + 1 || s_worn[who][wear].picks != s_changes || s_worn[who][wear].shop != Port_ShopGeneration()) {
        s_worn[who][wear].ware = Port_WearAt(who + 1, wear, number);
        s_worn[who][wear].car = number + 1;
        s_worn[who][wear].picks = s_changes;
        s_worn[who][wear].shop = Port_ShopGeneration();
    }
    return s_worn[who][wear].ware;
}

int Port_WearOn(int wear, const CarA *car) {
    int who, number, i;

    if (car == NULL || Port_WearCount(wear) == 0 || (who = Port_SkinsWhoseCar(car)) < 0 || who >= PLAYERS ||
        (number = Port_SkinsCarNumber(GETP(car->vehicleIface))) < 0) {
        return 0;
    }
    i = s_try[who][wear].on && s_try[who][wear].car == number && s_clock - s_try[who][wear].at < 60 ? s_try[who][wear].ware
                                                                                                    : Worn(who, wear, number);
    return i <= Port_WearCount(wear) ? i : 0;
}

int Port_WearFits(int wear, int car) {
    switch (wear) {
    case PORT_WEAR_RIM:
        return Port_RimFits(car);
    case PORT_WEAR_TOPPER:
        return Port_TopperFits(car);
    }
    return 1;
}

void Port_WearDrawn(void) {
    s_clock++;
}

u32 Port_WearClock(void) {
    return s_clock;
}
