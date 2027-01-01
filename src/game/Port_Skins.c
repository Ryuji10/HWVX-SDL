/* Vehicle skins: other paint for a car (Port_Skins.h). Port-only.
 *
 * The skins folder has a folder for each car, by the name the vehicle select
 * gives it ("Sho-Stopper") or its number in the export ("car_9"). In it, a
 * skin is either
 *
 *   Electric Blue.json     colours for others, or a colour recipe, over the
 *                          car's own textures: nothing of the game's in it
 *   Flames/                a folder of PNG files drawn instead of the car's
 *                          textures, by the export's numbers (1.png), and
 *                          its own skin.json if it recolours too
 *
 * and its picture on the vehicle select is a PNG too: Electric Blue.png,
 * Flames/icon.png. Without one it is the game's, recoloured as the car is.
 *
 * Every car of a model is drawn from one data pack, so a skin isn't set on the
 * pack's textures: gx_skin.h has what is drawn instead of each texture for
 * each skin, and CarA_Draw and the like say whose car is being drawn. What
 * they only list to be drawn later keeps the skin in the list's entry
 * (Gfx_GeometryHandler.c, Gfx_DisplayList.c, Render_Geometry_.c). */
#include <SDL3/SDL.h>
#include "common.h"
#include "CarA.h"
#include "World.h"
#include "Interface.h"
#include "Port_Content.h"
#include "Port_Mods.h"
#include "Port_Stage.h"
#include "Port_Online.h"
#include "Port_Proto.h"
#include "Port_TexPack.h"
#include "Port_Rims.h"
#include "Port_Toppers.h"
#include "Port_Skins.h"
#include "Port_Collect.h"
#include "jsonc.h"
#include "gx_skin.h"
#include "gx_render.h"

extern StreamingPack *g_StreamingDataPacks[11];
extern u32 g_MaxStreamingDataPacks[11];
extern VehicleInterfaceData g_vehicleInterfaceData[4];

#define NUM_IFACES 0x12
#define RETAIL 33
#define OWN (RETAIL + 36)       /* the release's cars, then the PS2 prototype's own numbers (Port_Proto.h), then */
#define CARS (OWN + 24)         /* the mods' cars with a model of their own (s_own); another mod's car has the skins of the
                                 * one it is made from */
#define PLAYERS 8
#define MAX_PAINTS 8
#define MAX_TEXS 16

typedef struct Skin {
    int car;
    char *name, *path;
    int folder;                 /* of pictures; else a file */
    GXTexMod mod;
    int recolours;
    GXTexPaint paint[MAX_PAINTS];
    char only[MAX_TEXS][8];     /* the textures recoloured; none: all */
    int numOnly;
    char pic[MAX_TEXS][8];      /* its pictures, files firstPic.. of s_pics */
    int numPics, firstPic;
    const char *error;          /* what is wrong with it, for the vehicle select; NULL: nothing */
    char *icon;                 /* the car's picture on the vehicle select while it wears this: a PNG's path */
    GXTexMod iconMod;           /* else the game's own through these colours */
    GXTexPaint iconPaint[MAX_PAINTS];
    int shipped;                /* beside the program (Port_ExtrasDir), not in the player's folder */
    int locked;                 /* until its hidden pickup is found (Port_Collect.h); see Locks */
} Skin;

static Skin *s_skins;           /* by car, then name; a skin's number is its place, from 1 */
static int s_count, s_cap;
static int s_first[CARS], s_num[CARS];
static const char **s_pics;     /* all the skins' picture files */
static int s_numPics, s_capPics, s_picBase;

static char *s_wanted[PLAYERS][CARS];   /* the skin picked, by name: a file may go and come back */
static int s_pick[PLAYERS][CARS];       /* its place among the car's, from 1; 0 none */
static int s_inited;
static u64 s_signature;         /* of the folder as read */

/* ---- the folder, and what comes with the port -------------------------------- */

static const char s_help[] =
    "HOW TO MAKE A SKIN\r\n"
    "\r\n"
    "Each car has a folder here. Every skin in a car's folder can be picked on the vehicle\r\n"
    "select with the Y button (Triangle; C on the keyboard). The game keeps your pick for\r\n"
    "each car. There are two kinds:\r\n"
    "\r\n"
    "COLOR SKINS are one small text file. Copy one from the Sho-Stopper folder, rename it\r\n"
    "(the file's name is the skin's name) and open it in Notepad:\r\n"
    "\r\n"
    "    {\r\n"
    "        \"colors\": [\r\n"
    "            { \"from\": \"#FF6A00\", \"to\": \"#1258F0\", \"range\": 24 }\r\n"
    "        ]\r\n"
    "    }\r\n"
    "\r\n"
    "- \"from\" is the paint's color in the car's own texture, \"to\" what it becomes. The\r\n"
    "  shading stays. Up to 8 lines, for cars with stripes or flames.\r\n"
    "- \"range\" is how close to \"from\" a color must be to change: 24 is only that color,\r\n"
    "  60 takes its neighbors too. Leave it out for 30.\r\n"
    "- A white, grey or black \"from\" changes the white, grey and black parts.\r\n"
    "- \"textures\": [\"1\"] after the colors keeps it to that texture.\r\n"
    "- The colors to start from are in the exported textures (the launcher, Mods, Export\r\n"
    "  textures): texturepacks/_exported/HW_Cars. car_9 is the Sho-Stopper; the README\r\n"
    "  there lists the rest. Pick the color with Paint's dropper.\r\n"
    "\r\n"
    "PICTURE SKINS are a folder, for example Deora II/Flames. Copy the car's pictures from\r\n"
    "the exported textures, edit them, and save them there as PNG with the same names.\r\n"
    "\r\n"
    "- Only the pictures you changed need to be there.\r\n"
    "- See-through parts set how shiny the paint is. Without them, the original's are used.\r\n"
    "- If a car's paint isn't in its exported folder, _exported/same.txt says which other\r\n"
    "  picture it is the same as. Save it under the car's own number.\r\n"
    "- A skin.json next to the pictures, like the file above, recolors them too.\r\n"
    "- The beta cars' pictures are in _exported/HW_Cars_beta.\r\n"
    "\r\n"
    "THE MENU PICTURE. While a car wears a skin, its picture on the vehicle select changes\r\n"
    "too. The game recolors its own by itself. To use yours:\r\n"
    "\r\n"
    "- For a color skin, save a PNG with the same name next to it: Electric Blue.png.\r\n"
    "- For a picture skin, save icon.png in its folder.\r\n"
    "- Up to 1024 x 1024. It is shown 3 wide by 2 high: 480 x 320 is a good size. The game's\r\n"
    "  own are square and get stretched to that, so a copy of one works as it is. The README\r\n"
    "  in _exported lists where each car's is.\r\n"
    "- Or give the game other colors for it: \"icon\": [ ... ] in the file, like \"colors\".\r\n"
    "\r\n"
    "The game looks here again whenever you open the vehicle select, so you can leave it\r\n"
    "running: save, go back to the main menu and in again. If a file has a mistake, its name\r\n"
    "is red on the vehicle select and says what is wrong.\r\n"
    "\r\n"
    "Color skins hold nothing of the game's, so they are fine to share.\r\n";

/* The ready-made skins, written once: `set` is the first version of the port that had them
 * (skins.cfg's ready=), so later ones are added and what was deleted stays so. */
#define READY_SETS 1
typedef struct Ready {
    int set, car;
    const char *name;
    struct {                    /* the paint, and what it becomes */
        const char *from, *to;
        int range;
    } colors[2], icon[2];       /* the car's; its menu picture's, which is in another light */
} Ready;
#define SHO(name, to) { 1, 9, name, { { "#FF6A00", to, 24 } }, { { "#B8801A", to, 40 } } }
#define SUZUKA(name, body, flames) \
    { 1, 3, name, { { "#2C7A0A", body, 40 }, { "#FFB010", flames, 26 } }, { { "#2C9010", body, 42 }, { "#C89010", flames, 24 } } }
static const Ready s_ready[] = {
    SHO("Electric Blue", "#1258F0"), SHO("Lime", "#6CD810"), SHO("Midnight Purple", "#5A18B8"),
    SHO("Pearl White", "#ECECF2"), SHO("Stealth", "#26282E"),
    SUZUKA("Ice", "#C8D4E4", "#1258F0"), SUZUKA("Inferno", "#A01008", "#FFC020"), SUZUKA("Violet", "#5A18B8", "#20D8F8"),
};
static int s_readyDone;

static int CarOf(unsigned id);

/* The mods' cars that are drawn with a model of their own: their numbers and names now. */
static struct {
    unsigned car;
    char *name, *skins;         /* skins: the mod's folder of them */
} s_own[CARS - OWN];
static int s_numOwn;
/* Player 1's skins for such cars, by the car's name: kept while its mod is off. */
static struct {
    char *car, *skin;
} s_ownPick[64];
static int s_numOwnPicks;

static void OwnPick(const char *car, const char *skin) {
    int i;

    for (i = 0; i < s_numOwnPicks && SDL_strcasecmp(s_ownPick[i].car, car) != 0; i++) {
    }
    if (i == s_numOwnPicks) {
        if (skin == NULL || i == (int)SDL_arraysize(s_ownPick)) {
            return;
        }
        s_ownPick[s_numOwnPicks++].car = SDL_strdup(car);
    }
    SDL_free(s_ownPick[i].skin);
    s_ownPick[i].skin = skin != NULL ? SDL_strdup(skin) : NULL;
}

static void FindOwn(void) {
    unsigned i;
    int k, p;

    for (p = 0; p < PLAYERS; p++) {     /* (the numbers may be other cars' now) */
        for (k = OWN; k < CARS; k++) {
            SDL_free(s_wanted[p][k]);
            s_wanted[p][k] = NULL;
        }
    }

    while (s_numOwn > 0) {
        SDL_free(s_own[--s_numOwn].name);
        SDL_free(s_own[s_numOwn].skins);
    }
    for (i = Port_ContentRetailCount(PORT_CONTENT_CAR); i < Port_ContentCount(PORT_CONTENT_CAR) && s_numOwn < CARS - OWN; i++) {
        const char *name = NULL, *suffix, *thumb;

        if (Port_ContentLook(PORT_CONTENT_CAR, i, &name, &suffix, &thumb) == 1 && name != NULL && Port_ModsCarModel(i, &s_own[s_numOwn].skins)) {
            for (k = 0; k < s_numOwnPicks; k++) {
                if (SDL_strcasecmp(s_ownPick[k].car, name) == 0 && s_ownPick[k].skin != NULL) {
                    s_wanted[0][OWN + s_numOwn] = SDL_strdup(s_ownPick[k].skin);
                }
            }
            s_own[s_numOwn].car = i;
            s_own[s_numOwn++].name = SDL_strdup(name);
        }
    }
}

/* Skin car i's folder: its name. *inGame: 0 for a beta car this game hasn't. */
static const char *FolderOf(int i, int *inGame) {
    *inGame = 1;
    return i < RETAIL ? Port_TexPackCarName(i) : i < OWN ? Port_ProtoCarName((u32)(i - RETAIL), inGame) : i < OWN + s_numOwn ? s_own[i - OWN].name : NULL;
}

static char *ConfigPath(void) {
    char *pref = Port_PrefPath(), *path = NULL;

    if (pref != NULL) {
        SDL_asprintf(&path, "%sskins.cfg", pref);
    }
    SDL_free(pref);
    return path;
}

static void SaveConfig(void) {
    char *path = ConfigPath();
    SDL_IOStream *f = path != NULL ? SDL_IOFromFile(path, "wb") : NULL;
    int i;

    if (f != NULL) {
        SDL_IOprintf(f, "# HWVX vehicle skins: the one picked for each car. ready= is which of the\n"
                        "# port's own have been put in the skins folder.\nready=%d\n", s_readyDone);
        for (i = 0; i < s_numOwn; i++) {
            OwnPick(s_own[i].name, s_wanted[0][OWN + i]);
        }
        for (i = 0; i < s_numOwnPicks; i++) {
            if (s_ownPick[i].skin != NULL) {
                SDL_IOprintf(f, "own %s=%s\n", s_ownPick[i].car, s_ownPick[i].skin);
            }
        }
        for (i = 0; i < OWN; i++) {
            if (s_wanted[0][i] != NULL) {
                SDL_IOprintf(f, "%s_%d=%s\n", i < RETAIL ? "car" : "beta", i < RETAIL ? i : i - RETAIL, s_wanted[0][i]);
            }
        }
        if (!SDL_CloseIO(f)) {
            f = NULL;
        }
    }
    if (f == NULL) {
        Port_Log("skins: %s can't be written: %s", path != NULL ? path : "skins.cfg", SDL_GetError());
    }
    SDL_free(path);
}

static void Want(int player, int car, const char *name) {
    SDL_free(s_wanted[player][car]);
    s_wanted[player][car] = name != NULL ? SDL_strdup(name) : NULL;
}

static void LoadConfig(void) {
    static int loaded;
    char *path = !loaded ? ConfigPath() : NULL, *text = path != NULL ? SDL_LoadFile(path, NULL) : NULL, *line, *save = NULL;

    loaded = 1;
    for (line = text != NULL ? SDL_strtok_r(text, "\r\n", &save) : NULL; line != NULL; line = SDL_strtok_r(NULL, "\r\n", &save)) {
        char *eq = SDL_strchr(line, '=');

        if (line[0] == '#' || eq == NULL) {
            continue;
        }
        if (SDL_strncmp(line, "ready=", 6) == 0) {
            s_readyDone = SDL_atoi(eq + 1);
        } else if (eq[1] != 0 && (SDL_strncmp(line, "car_", 4) == 0 || SDL_strncmp(line, "beta_", 5) == 0)) {
            const char *n = SDL_strchr(line, '_') + 1;
            int car = *n >= '0' && *n <= '9' ? SDL_atoi(n) + (line[0] == 'b' ? RETAIL : 0) : CARS;

            if (car < OWN) {
                Want(0, car, eq + 1);
            }
        } else if (eq[1] != 0 && SDL_strncmp(line, "own ", 4) == 0) {
            *eq = 0;
            OwnPick(line + 4, eq + 1);
        }
    }
    SDL_free(text);
    SDL_free(path);
}

static void WriteNew(const char *path, const char *text) {
    SDL_PathInfo info;

    if (!SDL_GetPathInfo(path, &info)) {
        SDL_SaveFile(path, text, SDL_strlen(text));
    }
}

char *Port_SkinsDir(int game) {
    static int made;
    const char *env = SDL_getenv("HWVX_SKINS_DIR");
    const char *name;
    char *pref, *dir = NULL, *path = NULL;
    SDL_PathInfo info;
    size_t i;
    int inGame;

    LoadConfig();
    if (env != NULL && *env != 0) {
        i = SDL_strlen(env);
        SDL_asprintf(&dir, "%s%s", env, env[i - 1] == '/' || env[i - 1] == '\\' ? "" : "/");
        return dir;
    }
    if ((pref = Port_PrefPath()) == NULL) {
        return NULL;
    }
    SDL_asprintf(&dir, "%sskins/", pref);
    SDL_free(pref);
    if (dir == NULL || (made & (game ? 2 : 1))) {
        return dir;
    }
    made |= game ? 3 : 1;
    if (!SDL_GetPathInfo(dir, &info)) {     /* the first time, or the folder was deleted to start over */
        s_readyDone = 0;
    }
    if (!SDL_CreateDirectory(dir)) {
        Port_Log("skins: %s can't be made: %s", dir, SDL_GetError());
        return dir;
    }
    for (i = s_readyDone >= READY_SETS ? RETAIL : 0; (game || i < RETAIL) && (name = FolderOf((int)i, &inGame)) != NULL; i++) {
        path = NULL;                        /* (the beta cars' each time: they come and go with the launcher's setting) */
        if (inGame && SDL_asprintf(&path, "%s%s", dir, name) >= 0) {
            SDL_CreateDirectory(path);
        }
        SDL_free(path);
    }
    if (s_readyDone >= READY_SETS) {
        return dir;
    }
    path = NULL;
    if (SDL_asprintf(&path, "%sREADME.txt", dir) >= 0) {
        SDL_SaveFile(path, s_help, sizeof(s_help) - 1);
    }
    SDL_free(path);
    for (i = 0; i < SDL_arraysize(s_ready); i++) {
        const Ready *r = &s_ready[i];
        char text[640];
        int k, l;

        text[0] = 0;
        for (k = 0; k < 2; k++) {
            size_t n = SDL_strlcat(text, k == 0 ? "{\r\n    \"colors\": [\r\n" : "    ],\r\n    \"icon\": [\r\n", sizeof(text));

            for (l = 0; l < 2 && (k == 0 ? r->colors : r->icon)[l].from != NULL; l++) {
                const char *from = (k == 0 ? r->colors : r->icon)[l].from, *to = (k == 0 ? r->colors : r->icon)[l].to;

                n += (size_t)SDL_snprintf(text + n, sizeof(text) - n, "%s        { \"from\": \"%s\", \"to\": \"%s\", \"range\": %d }",
                                          l > 0 ? ",\r\n" : "", from, to, (k == 0 ? r->colors : r->icon)[l].range);
            }
            SDL_strlcat(text, "\r\n", sizeof(text));
        }
        SDL_strlcat(text, "    ]\r\n}\r\n", sizeof(text));
        path = NULL;
        if (r->set > s_readyDone && SDL_asprintf(&path, "%s%s/%s.json", dir, Port_TexPackCarName(r->car), r->name) >= 0) {
            WriteNew(path, text);
        }
        SDL_free(path);
    }
    s_readyDone = READY_SETS;
    SaveConfig();
    return dir;
}

/* ---- reading it -------------------------------------------------------------- */

static int CarNamed(const char *folder) {
    const char *name;
    int i, in;

    for (i = 0; (name = FolderOf(i, &in)) != NULL; i++) {
        if (SDL_strcasecmp(folder, name) == 0) {
            return i;
        }
    }
    if (SDL_strncasecmp(folder, "car_", 4) == 0 && folder[4] >= '0' && folder[4] <= '9') {
        char *end;
        long n = SDL_strtol(folder + 4, &end, 10);

        return *end == 0 && n < RETAIL ? (int)n : -1;
    }
    return -1;
}

/* "#RRGGBB" */
static int Colour(const JsonNode *obj, const char *key, f32 c[3]) {
    const char *s = Json_GetString(obj, key, NULL);
    char *end = NULL;
    unsigned long v;
    int i;

    s = s != NULL && *s == '#' ? s + 1 : s;
    v = s != NULL ? SDL_strtoul(s, &end, 16) : 0;
    if (s == NULL || end != s + 6) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        c[i] = (f32)(v >> (16 - 8 * i) & 0xFF) / 255.0f;
    }
    return 1;
}

/* A list of colours for others: how many. */
static int ReadColours(Skin *s, const char *path, const JsonNode *l, GXTexPaint *paint) {
    const JsonNode *x;
    int n = 0;

    for (x = l != NULL && l->type == JSON_ARRAY ? l->child : NULL; x != NULL && n < MAX_PAINTS; x = x->next) {
        GXTexPaint *p = &paint[n];

        if (!Colour(x, "from", p->from) || !Colour(x, "to", p->to)) {
            Port_Log("skins: %s: a color needs \"from\" and \"to\", like \"#FF6A00\"", path);
            s->error = "color not understood";
            continue;
        }
        p->range = (f32)Json_GetNumber(x, "range", 30);
        p->range = p->range < 1.0f ? 1.0f : p->range > 180.0f ? 180.0f : p->range;
        n++;
    }
    return n;
}

static void ReadJson(Skin *s, const char *path) {
    static const f32 same[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
    char err[160] = "";
    size_t n = 0;
    char *text = SDL_LoadFile(path, &n);
    JsonNode *doc = text != NULL ? Json_Parse(text, n, err, sizeof(err)) : NULL;
    const JsonNode *l, *x;

    if (doc == NULL) {
        Port_Log("skins: %s: %s", path, text != NULL ? err : SDL_GetError());
        s->error = "mistake in the file";
        SDL_free(text);
        return;
    }
    SDL_memcpy(s->mod.m, same, sizeof(same));
    s->mod.numPaint = ReadColours(s, path, Json_Get(doc, "colors"), s->paint);
    l = Json_Get(doc, "recipe");        /* a mod's (Mod.schema.json) */
    if (l != NULL) {
        Port_ModsRecipe("skins", path, l, s->mod.m);
    }
    s->recolours = l != NULL || s->mod.numPaint > 0;
    /* the picture's: its own list, else the car's, wider: it is a picture of the car in some light */
    s->iconMod = s->mod;
    l = Json_Get(doc, "icon");
    s->iconMod.numPaint = ReadColours(s, path, l, s->iconPaint);
    if (l == NULL) {
        int i;

        s->iconMod.numPaint = s->mod.numPaint;
        for (i = 0; i < s->mod.numPaint; i++) {
            s->iconPaint[i] = s->paint[i];
            s->iconPaint[i].range = SDL_min(s->paint[i].range + 18.0f, 180.0f);
        }
    } else {
        SDL_memcpy(s->iconMod.m, same, sizeof(same));
    }
    l = Json_Get(doc, "textures");
    for (x = l != NULL && l->type == JSON_ARRAY ? l->child : NULL; x != NULL && s->numOnly < MAX_TEXS; x = x->next) {
        if (x->type == JSON_NUMBER) {
            SDL_snprintf(s->only[s->numOnly++], sizeof(s->only[0]), "%d", (int)x->number);
        } else if (x->type == JSON_STRING && x->string != NULL) {
            SDL_strlcpy(s->only[s->numOnly++], x->string, sizeof(s->only[0]));
        }
    }
    Json_Free(doc);
    SDL_free(text);
}

static int IsNamed(const char *fname, const char *ext) {
    size_t n = SDL_strlen(fname), e = SDL_strlen(ext);

    return n > e && SDL_strcasecmp(fname + n - e, ext) == 0;
}

static SDL_EnumerationResult SDLCALL AddPicture(void *userdata, const char *dirname, const char *fname) {
    Skin *s = userdata;
    char *path = NULL;

    if (fname[0] == '.' || SDL_asprintf(&path, "%s%s", dirname, fname) < 0) {
        return SDL_ENUM_CONTINUE;
    }
    if (SDL_strcasecmp(fname, "icon.png") == 0) {
        s->icon = path;
        return SDL_ENUM_CONTINUE;
    }
    if (SDL_strcasecmp(fname, "skin.json") == 0) {
        ReadJson(s, path);
    } else if (IsNamed(fname, ".png") && s->numPics < MAX_TEXS && SDL_strlen(fname) - 4 < sizeof(s->pic[0])) {
        if (s_numPics == s_capPics) {
            const char **p = SDL_realloc(s_pics, (size_t)(s_capPics + 64) * sizeof(*p));

            if (p == NULL) {
                SDL_free(path);
                return SDL_ENUM_CONTINUE;
            }
            s_pics = p;
            s_capPics += 64;
        }
        SDL_strlcpy(s->pic[s->numPics++], fname, SDL_strlen(fname) - 3);
        s_pics[s_numPics++] = path;
        return SDL_ENUM_CONTINUE;
    }
    SDL_free(path);
    return SDL_ENUM_CONTINUE;
}

static int s_reading;           /* Skin.shipped of those being listed */

/* One of a car folder's: a skin. */
static SDL_EnumerationResult SDLCALL AddSkin(void *userdata, const char *dirname, const char *fname) {
    int car = *(const int *)userdata, folder;
    char *path = NULL;
    SDL_PathInfo info;

    if (fname[0] == '.' || fname[0] == '_' || SDL_asprintf(&path, "%s%s", dirname, fname) < 0) {
        return SDL_ENUM_CONTINUE;
    }
    folder = SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
    if (!folder && !IsNamed(fname, ".json")) {
        SDL_free(path);
        return SDL_ENUM_CONTINUE;
    }
    if (s_count == s_cap && s_cap < GX_MAX_SKINS) {
        Skin *s = SDL_realloc(s_skins, (size_t)(s_cap + 64) * sizeof(*s));

        if (s != NULL) {
            s_skins = s;
            s_cap += 64;
        }
    }
    if (s_count < s_cap) {
        Skin *s = &s_skins[s_count];

        SDL_zerop(s);
        s->car = car;
        s->folder = folder;
        s->shipped = s_reading;
        s->path = path;
        s->name = SDL_strdup(fname);
        if (s->name != NULL) {
            if (!folder) {
                s->name[SDL_strlen(fname) - 5] = 0;
            }
            s_count++;
            return SDL_ENUM_CONTINUE;
        }
    }
    SDL_free(path);
    return SDL_ENUM_CONTINUE;
}

static SDL_EnumerationResult SDLCALL AddCar(void *userdata, const char *dirname, const char *fname) {
    int car = CarNamed(fname);
    char *path = NULL;

    (void)userdata;
    if (car >= 0 && SDL_asprintf(&path, "%s%s", dirname, fname) >= 0) {
        SDL_EnumerateDirectory(path, AddSkin, &car);
    }
    SDL_free(path);
    return SDL_ENUM_CONTINUE;
}

static int SDLCALL BySkin(const void *a, const void *b) {
    const Skin *x = a, *y = b;

    int c = x->car != y->car ? x->car - y->car : SDL_strcasecmp(x->name, y->name);

    return c != 0 ? c : x->shipped - y->shipped;
}

/* The skins shipped beside the program, or NULL without any. */
static char *ShippedDir(void) {
    char *extras = Port_ExtrasDir(), *dir = NULL;

    if (extras != NULL) {
        SDL_asprintf(&dir, "%sskins/", extras);
        SDL_free(extras);
    }
    return dir;
}

/* Which skins are locked, after anything that may have changed it. */
static void Locks(void) {
    static unsigned seen;
    static const Skin *of;
    char key[160];
    int i, inGame;

    if (seen == Port_CollectGeneration() && of == s_skins) {
        return;
    }
    seen = Port_CollectGeneration();
    of = s_skins;
    for (i = 0; i < s_count; i++) {
        const char *car = FolderOf(s_skins[i].car, &inGame);

        SDL_snprintf(key, sizeof(key), "%s/%s", car != NULL ? car : "", s_skins[i].name);
        s_skins[i].locked = Port_CollectLocked(key, NULL, 0);
    }
}

/* The picks' places, from their names. */
static void FindPicks(void) {
    int p, c, i;

    for (p = 0; p < PLAYERS; p++) {
        for (c = 0; c < CARS; c++) {
            s_pick[p][c] = 0;
            for (i = 0; s_wanted[p][c] != NULL && i < s_num[c]; i++) {
                if (SDL_strcasecmp(s_skins[s_first[c] + i].name, s_wanted[p][c]) == 0) {
                    s_pick[p][c] = i + 1;
                }
            }
        }
    }
}

/* ---- the pictures on the vehicle select --------------------------------------- */

/* Texture objects of the port's own past the game's (Render_Texture_.c), as mods' pictures are
 * (Port_ModImages.c): one for each skin whose picture is on the screen, the longest unused making
 * room. */
#define ICON_MAX 512            /* a side */

extern GXTexObj m_gxTexObjArray[];
void GX_TexInvalidate(const void *p, u32 size);

typedef struct Icon {
    int skin;                   /* from 1; 0 free */
    u16 of;                     /* the game's picture it stands for */
    u32 ofImage;
    u8 *image;                  /* NULL: it can't be read, or there is nothing to change: the game's */
    u32 size;
    u32 used;
} Icon;
static Icon s_icons[PORT_ICON_TEXTURES];
static u32 s_iconClock;

static void DropIcon(Icon *c) {
    if (c->image != NULL) {
        GX_TexInvalidate(c->image, c->size);
        SDL_free(c->image);
    }
    SDL_zerop(c);
}

static void DropIcons(void) {
    int i;

    for (i = 0; i < PORT_ICON_TEXTURES; i++) {
        DropIcon(&s_icons[i]);
    }
}

/* The game's picture `tex` in the skin's colours. */
static u8 *Recoloured(const Skin *s, u16 tex, int *w, int *h) {
    const GXTexObj *obj = &m_gxTexObjArray[tex];
    GXPortTexInfo info;
    u8 *rgba, *out = NULL;

    if (!GX_PortTexObjInfo(obj, &info) || info.w < 4 || info.h < 4 || ((info.w | info.h) & 3) != 0 ||
        (rgba = SDL_malloc((size_t)info.w * info.h * 4)) == NULL) {
        return NULL;
    }
    if (GX_PortDecodeTexObj(obj, 0, rgba)) {
        GX_TexModApply(&s->iconMod, rgba, info.w, info.h, info.fmt >= GX_TF_PORT && !info.squared);
        out = Port_PictureToGX(rgba, info.w, info.h);
        *w = info.w;
        *h = info.h;
    }
    SDL_free(rgba);
    return out;
}

u16 Port_SkinPicture(int player, int car, u16 tex) {
    int at = Port_SkinAt(player, car), skin, i, w = 0, h = 0;
    static u64 since, spent;
    u64 now;
    const Skin *s;
    Icon *c = NULL;
    GXTexObj *obj;

    if (at == 0 || tex >= PORT_ICON_FIRST) {     /* (past the game's own are the mods' pictures: a mod's car) */
        return tex;
    }
    skin = s_first[CarOf((unsigned)car)] + at;
    s = &s_skins[skin - 1];
    if (s->icon == NULL && !s->recolours) {
        return tex;
    }
    for (i = 0; i < PORT_ICON_TEXTURES; i++) {
        if (s_icons[i].skin == skin && s_icons[i].of == tex && s_icons[i].ofImage == m_gxTexObjArray[tex].dummy[0]) {
            s_icons[i].used = ++s_iconClock;
            return s_icons[i].image != NULL ? (u16)(PORT_ICON_FIRST + i) : tex;
        }
        if (c == NULL || s_icons[i].used < c->used) {
            c = &s_icons[i];
        }
    }
    /* the grid shows them all at once: not all in one frame */
    now = SDL_GetTicksNS();
    if (now - since > 12 * SDL_NS_PER_MS) {
        since = now;
        spent = 0;
    } else if (spent > 6 * SDL_NS_PER_MS) {
        return tex;
    }
    DropIcon(c);
    c->skin = skin;
    c->of = tex;
    c->ofImage = m_gxTexObjArray[tex].dummy[0];
    c->used = ++s_iconClock;
    c->image = s->icon != NULL ? Port_PictureLoad(s->icon, ICON_MAX, &w, &h) : NULL;
    c->image = c->image == NULL && s->recolours ? Recoloured(s, tex, &w, &h) : c->image;
    spent += SDL_GetTicksNS() - now;
    if (c->image == NULL) {
        return tex;
    }
    c->size = (u32)w * (u32)h * 4;
    obj = &m_gxTexObjArray[PORT_ICON_FIRST + (c - s_icons)];
    GXInitTexObj(obj, c->image, (u16)w, (u16)h, 6, 0, 0, 0);
    return (u16)(PORT_ICON_FIRST + (c - s_icons));
}

static void Read(void) {
    char *dir;
    int i;

    LoadConfig();
    FindOwn();
    dir = Port_SkinsDir(1);

    GX_SkinClear(NULL);         /* what it has points here */
    DropIcons();
    for (i = 0; i < s_count; i++) {
        SDL_free(s_skins[i].name);
        SDL_free(s_skins[i].path);
        SDL_free(s_skins[i].icon);
    }
    for (i = 0; i < s_numPics; i++) {
        SDL_free((void *)s_pics[i]);
    }
    s_count = s_numPics = 0;
    SDL_zeroa(s_num);
    if (dir != NULL) {
        SDL_EnumerateDirectory(dir, AddCar, NULL);
        SDL_free(dir);
    }
    if ((dir = ShippedDir()) != NULL) {
        s_reading = 1;
        SDL_EnumerateDirectory(dir, AddCar, NULL);
        s_reading = 0;
        SDL_free(dir);
    }
    for (i = 0; i < s_numOwn; i++) {    /* those that come with the car */
        int car = OWN + i;

        if (s_own[i].skins != NULL) {
            s_reading = 1;
            SDL_EnumerateDirectory(s_own[i].skins, AddSkin, &car);
            s_reading = 0;
        }
    }
    if (s_count > 0) {
        SDL_qsort(s_skins, (size_t)s_count, sizeof(Skin), BySkin);
    }
    for (i = 1; i < s_count; i++) {     /* the player's own in place of a shipped one of its name */
        if (s_skins[i].shipped && s_skins[i].car == s_skins[i - 1].car && SDL_strcasecmp(s_skins[i].name, s_skins[i - 1].name) == 0) {
            SDL_free(s_skins[i].name);
            SDL_free(s_skins[i].path);
            SDL_memmove(&s_skins[i], &s_skins[i + 1], (size_t)(--s_count - i) * sizeof(Skin));
            i--;
        }
    }
    for (i = 0; i < s_count; i++) {     /* in their final places: mod.paint points into them */
        Skin *s = &s_skins[i];

        s->firstPic = s_numPics;
        if (s->folder) {
            SDL_EnumerateDirectory(s->path, AddPicture, s);
        } else {
            SDL_PathInfo info;

            ReadJson(s, s->path);
            if (SDL_asprintf(&s->icon, "%.*s.png", (int)SDL_strlen(s->path) - 5, s->path) >= 0 && !SDL_GetPathInfo(s->icon, &info)) {
                SDL_free(s->icon);
                s->icon = NULL;
            }
        }
        if (s->error == NULL && s->numPics == 0 && !s->recolours) {
            s->error = s->folder ? "no pictures in it" : "no colors in it";
        }
        s->mod.paint = s->paint;
        s->mod.key = GX_TexModKey(&s->mod);
        s->iconMod.paint = s->iconPaint;
        if (s_num[s->car]++ == 0) {
            s_first[s->car] = i;
        }
    }
    FindPicks();
    if (s_count > 0) {
        Port_Log("skins: %d, with %d pictures", s_count, s_numPics);
    }
}

/* ---- has it changed? */

static void Mix(u64 *h, u64 v) {
    *h = (*h ^ v) * 0x100000001B3ull;
}

typedef struct Look {
    u64 h;
    int depth;
} Look;

static SDL_EnumerationResult SDLCALL LookAt(void *userdata, const char *dirname, const char *fname) {
    Look *l = userdata, sub = { 0xCBF29CE484222325ull, l->depth + 1 };
    char *path = NULL;
    SDL_PathInfo info;
    const char *p;

    if (SDL_asprintf(&path, "%s%s", dirname, fname) >= 0 && SDL_GetPathInfo(path, &info)) {
        for (p = fname; *p; p++) {
            Mix(&sub.h, (u8)*p);
        }
        if (info.type == SDL_PATHTYPE_DIRECTORY) {
            if (sub.depth < 3) {
                SDL_EnumerateDirectory(path, LookAt, &sub);
            }
        } else {
            Mix(&sub.h, info.size);
            Mix(&sub.h, (u64)info.modify_time);
        }
        l->h += sub.h;          /* in whatever order they come */
    }
    SDL_free(path);
    return SDL_ENUM_CONTINUE;
}

static u64 Signature(void) {
    Look l = { 0, 0 };
    char *dir = Port_SkinsDir(1);
    int i;

    if (dir != NULL) {
        SDL_EnumerateDirectory(dir, LookAt, &l);
        SDL_free(dir);
    }
    if ((dir = ShippedDir()) != NULL) {
        SDL_EnumerateDirectory(dir, LookAt, &l);
        SDL_free(dir);
    }
    for (i = 0; i < s_numOwn; i++) {
        if (s_own[i].skins != NULL) {
            SDL_EnumerateDirectory(s_own[i].skins, LookAt, &l);
        }
    }
    return l.h;
}

void Port_SkinsInit(void) {
    if (s_inited) {
        return;
    }
    s_inited = 1;
    LoadConfig();
    FindOwn();
    s_signature = Signature();
    Read();
}

void Port_SkinsRefresh(void) {
    u64 now;

    if (!s_inited || (now = Signature()) == s_signature) {
        return;
    }
    s_signature = now;
    Read();
    Port_TexPacksReload();      /* its list of files has the skins', and goes through the packs loaded */
}

/* ---- a data pack's textures --------------------------------------------------- */

static int BaseOf(unsigned id) {
    if (id >= Port_ContentRetailCount(PORT_CONTENT_CAR) && id < Port_ContentCount(PORT_CONTENT_CAR)) {
        const char *source;
        u32 data = Port_ContentPackSource("HW_Cars", 0, id, &source);
        s32 of;

        if (source[0] == PORT_PROTO_PREFIX) {
            id = RETAIL + data;     /* a beta car, by its number there: the game's is this player's (ids.lock) */
        } else {
            of = Port_ContentDataOf(PORT_CONTENT_CAR, id);     /* a mod's car: the one it is made from */
            id = of >= 0 ? (unsigned)of : CARS;
        }
    }
    return id < OWN ? (int)id : -1;
}

static int CarOf(unsigned id) {
    int i;

    for (i = 0; i < s_numOwn; i++) {
        if (s_own[i].car == id) {
            return OWN + i;
        }
    }
    return BaseOf(id);
}

int Port_SkinsFiles(const char ***paths, int first) {
    *paths = s_pics;
    s_picBase = first;
    return s_numPics;
}

int Port_SkinsHas(int car) {
    car = car >= 0 ? CarOf((unsigned)car) : -1;
    return car >= 0 && s_num[car] > 0;
}

void Port_SkinsTexture(int car, const char *tex, void *image, void *dataPack) {
    int i, k;

    car = car >= 0 ? CarOf((unsigned)car) : -1;
    for (i = 0; car >= 0 && i < s_num[car]; i++) {
        const Skin *s = &s_skins[s_first[car] + i];
        int file = -1, recolour = s->recolours && s->numOnly == 0;

        for (k = 0; k < s->numPics; k++) {
            if (SDL_strcasecmp(s->pic[k], tex) == 0) {
                file = s_picBase + s->firstPic + k;
            }
        }
        for (k = 0; k < s->numOnly; k++) {
            recolour |= s->recolours && SDL_strcasecmp(s->only[k], tex) == 0;
        }
        if (file >= 0 || recolour) {
            GX_SkinSet((u32)(s_first[car] + i + 1), image, file, recolour ? &s->mod : NULL, dataPack);
        }
    }
}

/* ---- the picks ----------------------------------------------------------------- */

static int PlayerOf(int player) {
    return player <= 1 ? 0 : player <= PLAYERS ? player - 1 : -1;
}

int Port_SkinCount(int car) {
    car = car >= 0 ? CarOf((unsigned)car) : -1;
    return car >= 0 ? s_num[car] : 0;
}

int Port_SkinFile(int car, int at, PortSkinFile *out) {
    char *dir = Port_SkinsDir(1);
    size_t root = dir != NULL ? SDL_strlen(dir) : 0;
    const Skin *s;
    char *p;

    SDL_free(dir);
    car = car >= 0 ? CarOf((unsigned)car) : -1;
    if (car < 0 || at < 1 || at > s_num[car]) {
        return 0;
    }
    out->number = (u32)(s_first[car] + at);
    s = &s_skins[out->number - 1];
    out->name = s->name;
    out->error = s->error;
    if (s->shipped) {
        root = 0;               /* its whole path (os.path.join takes that as it is) */
    }
    if (SDL_strlen(s->path) <= root) {
        return 0;
    }
    if (s->folder) {
        SDL_snprintf(out->icon, sizeof(out->icon), "%s/icon.png", s->path + root);
    } else {
        SDL_snprintf(out->icon, sizeof(out->icon), "%.*s.png", (int)SDL_strlen(s->path + root) - 5, s->path + root);
    }
    for (p = out->icon; *p; p++) {
        *p = *p == '\\' ? '/' : *p;
    }
    return 1;
}

int Port_SkinAt(int player, int car) {
    int p = PlayerOf(player), at;

    car = car >= 0 ? CarOf((unsigned)car) : -1;
    at = p >= 0 && car >= 0 ? s_pick[p][car] : 0;
    Locks();
    return at > 0 && !s_skins[s_first[car] + at - 1].locked ? at : 0;   /* (locked: another save's pick) */
}

/* A locked skin come to on the vehicle select: named there with how it is opened, but not worn. */
static struct {
    int car, at;                /* at: 0 none */
} s_look[PLAYERS];

/* What the vehicle select names for a car: the one worn, or the locked one come to. */
static const Skin *Shown(int player, int car) {
    int p = PlayerOf(player), at = Port_SkinAt(player, car);

    car = car >= 0 ? CarOf((unsigned)car) : -1;
    if (p >= 0 && car >= 0 && s_look[p].at > 0 && s_look[p].car == car && s_look[p].at <= s_num[car] &&
        s_skins[s_first[car] + s_look[p].at - 1].locked) {
        at = s_look[p].at;
    }
    return at > 0 ? &s_skins[s_first[car] + at - 1] : NULL;
}

const char *Port_SkinName(int player, int car) {
    const Skin *sk = Shown(player, car);

    return sk != NULL ? sk->name : NULL;
}

const char *Port_SkinError(int player, int car) {
    const Skin *sk = Shown(player, car);

    return sk != NULL && !sk->locked ? sk->error : NULL;
}

const char *Port_SkinHint(int player, int car) {
    static char hint[64];
    char key[160];
    const Skin *sk = Shown(player, car);
    int inGame;

    if (sk == NULL || !sk->locked) {
        return NULL;
    }
    hint[0] = 0;
    SDL_snprintf(key, sizeof(key), "%s/%s", FolderOf(sk->car, &inGame), sk->name);
    Port_CollectLocked(key, hint, sizeof(hint));
    return hint;
}

void Port_SkinLeave(int player, int car) {
    int p = PlayerOf(player);

    if (p >= 0 && (car < 0 || CarOf((unsigned)car) != s_look[p].car)) {
        s_look[p].at = 0;
    }
}

void Port_SkinNext(int player, int car) {
    int p = PlayerOf(player), at = Port_SkinAt(player, car);

    car = car >= 0 ? CarOf((unsigned)car) : -1;
    if (p < 0 || car < 0 || s_num[car] == 0) {
        return;
    }
    if (s_look[p].at > 0 && s_look[p].car == car && s_look[p].at <= s_num[car]) {
        at = s_look[p].at;
    }
    at = (at + 1) % (s_num[car] + 1);
    s_look[p].at = 0;
    if (at > 0 && s_skins[s_first[car] + at - 1].locked) {
        s_look[p].car = car;
        s_look[p].at = at;
        return;
    }
    s_pick[p][car] = at;
    Want(p, car, at > 0 ? s_skins[s_first[car] + at - 1].name : NULL);
    if (p == 0) {
        SaveConfig();
    }
}

/* ---- the cars ------------------------------------------------------------------- */

/* The number of the car a CarAInfo is, by the pack it is in. */
static int NumberOf(const void *info, int (*of)(unsigned id)) {
    u32 k;

    for (k = 0; g_StreamingDataPacks[0] != NULL && k < g_MaxStreamingDataPacks[0]; k++) {
        StreamingPack *p = &g_StreamingDataPacks[0][k];

        if (p->used && p->loaded && p->refreshed && (const void *)DataPack_GetScript(&p->pack, (s32)p->id) == info) {
            return of(p->id);
        }
    }
    return -1;
}

static int Itself(unsigned id) {
    return (int)id;
}

int Port_CarPackOf(const void *info) {
    return NumberOf(info, Itself);
}

const char *Port_CarFolderName(const void *info) {
    int n = NumberOf(info, BaseOf), inGame;

    return n >= 0 ? FolderOf(n, &inGame) : NULL;
}

/* Whose car: on the vehicle select, whoever is choosing there (both windows' cars are player 1's
 * otherwise); in the game a player here. The computer's and the others' online come as they are. */
static int WhoseCar(const CarA *car) {
    const Player *player = GETP(car->base.player);
    int i, j;

    if (Port_StageIs(car)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        const VehicleInterfaceData *d = &g_vehicleInterfaceData[i];

        for (j = 0; j < 2 && d->iface < NUM_IFACES; j++) {
            if (GETP(d->cars[j]) == car) {
                return PlayerOf(g_interfaces[d->iface].player);
            }
        }
    }
    return player != NULL && Player_IsHuman((void *)player) && !Port_OnlineIsRemote(player) ? PlayerOf((int)player->port) : -1;
}

int Port_SkinsWhoseCar(const CarA *car) {
    return WhoseCar(car);
}

static int Same(unsigned id) {
    return (int)id;
}

int Port_SkinsCarNumber(const void *info) {
    return NumberOf(info, Same);
}

int Port_SkinsCarKey(int car, char *out, size_t size) {
    int i = car >= 0 ? CarOf((unsigned)car) : -1;

    if (i < 0) {
        return 0;
    }
    if (i >= OWN) {
        SDL_snprintf(out, size, "own %s", s_own[i - OWN].name);
    } else {
        SDL_snprintf(out, size, "%s_%d", i < RETAIL ? "car" : "beta", i < RETAIL ? i : i - RETAIL);
    }
    return 1;
}

void Port_SkinCarBegin(CarA *car) {
    int p, n, at;

    g_gxSkin = 0;
    Port_RimCarBegin(car);
    Port_TopperCarBegin(car);
    if (s_count == 0 || car == NULL || (p = WhoseCar(car)) < 0) {
        return;
    }
    n = NumberOf(GETP(car->vehicleIface), CarOf);
    if (n >= 0 && (at = s_pick[p][n]) > 0) {
        Locks();
        if (!s_skins[s_first[n] + at - 1].locked) {
            g_gxSkin = (u32)(s_first[n] + at);
        }
    }
}

void Port_SkinCarEnd(void) {
    g_gxSkin = 0;
    Port_RimCarEnd();
    Port_TopperCarEnd();
}
