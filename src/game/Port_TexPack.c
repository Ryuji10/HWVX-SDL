/* Texture packs (Port_TexPack.h). Port-only file.
 *
 * A pack is a folder in the texture packs folder. Each PNG in it stands for one texture of the
 * game, by its path there:
 *
 *   My Pack/HW_Cars/car_7/1.png      texture 1 of HW_Cars' car pack 7
 *
 * which is the texture's id in the mods and the editor (base://HW_Cars/car_7/texture/1), and so
 * the same texture on the GameCube's, the PC's and the PS2's data and in a mixed game: the
 * pairing table (Port_MixPairs.c) gives each release's own number for it. A texture the GameCube
 * hasn't got goes by the first release that has it (pc_3.png, ps2_5.png), as there.
 *
 * Many packs carry copies of one texture (a world's, in each of its races). The export writes the
 * first and lists the others in same.txt ("the copy = the one there is a file for"), which a pack
 * brings along, so that one PNG does for them all; a file of the copy's own comes first.
 *
 * As a data pack's textures are set up, the ones the pack has files for are registered with the
 * renderer (gx_texrep.h), which reads the files in the background. The game's own data, its
 * textures' sizes (the fonts' glyphs are measured by them) and online play are as without a pack:
 * only what is drawn changes. A mod's recolour goes over a pack's picture too.
 *
 * The colours are the ones drawn in the GameCube look, the port's default (the PC's and PS2's are
 * stored brighter): the export squares those, the renderer undoes it for the PC look. */
#include <SDL3/SDL.h>
#include "common.h"
#include "World.h"
#include "Port_Content.h"
#include "Port_Mix.h"
#include "Port_TexPack.h"
#include "gx_texrep.h"

int GX_PortDecodeTexObj(const GXTexObj *obj, int level, u8 *rgba);   /* gx_tex.c */
void *Gfx_PortTextureImage(u16 id);                                  /* Gfx_TextureHandler.c */

extern GXTexObj m_gxTexObjArray[];
extern StreamingPack *g_StreamingDataPacks[11];
extern u32 g_MaxStreamingDataPacks[11];

#define SAME_FILE "same.txt"

/* ---- names ------------------------------------------------------------------ */

/* The archive's name as the ids spell it, and the pack's pairs. */
static const PortMixPairPack *PairPack(const char *name, u32 type, u32 id, const char **archive) {
    const char *stem = name, *c;
    u32 i;

    for (c = name; *c; c++) {
        if (*c == '/' || *c == '\\') {
            stem = c + 1;
        }
    }
    *archive = stem;
    for (i = 0; i < g_portMixNumPairPacks; i++) {
        const PortMixPairPack *pp = &g_portMixPairPacks[i];

        if (SDL_strcasecmp(pp->archive, stem) == 0) {
            *archive = pp->archive;     /* (the PS2's are in capitals) */
            if (pp->type == type && pp->id == id) {
                return pp;
            }
        }
    }
    return NULL;
}

/* Texture `index` of release `rel`'s copy of a pack: its path in a texture pack, without .png. */
static void TexName(char *out, size_t size, const char *archive, const PortMixPairPack *pp, u32 type, u32 id, int rel,
                    u32 index) {
    static const char *const types[] = { "car", "interface", "item", "link", "world", "collision", "world_texture",
                                         "geometry", "share", "audio", "music" };
    static const char *const rels[PORT_MIX_RELS] = { "", "pc_", "ps2_", "proto_" };
    u32 i;
    int r = rel;

    for (i = 0; pp != NULL && i < pp->numTextures; i++) {
        const u16 *pair = g_portMixPairs[pp->first + i];

        if (pair[rel] == index) {
            for (r = 0; r < PORT_MIX_RELS - 1 && pair[r] == 0xFFFF; r++) {
            }
            index = pair[r];
            break;
        }
    }
    SDL_snprintf(out, size, "%s/%s_%u/%s%u", archive, type < SDL_arraysize(types) ? types[type] : "pack", (unsigned)id,
                 rels[r], (unsigned)index);
}

static int ReleaseOf(const DataPack *pack) {
    return pack->portProto ? PORT_MIX_PROTO : pack->portFormat < PORT_DATA_COUNT ? pack->portFormat : PORT_DATA_GC;
}

/* ---- the packs ---------------------------------------------------------------- */

typedef struct Entry {
    char *name;                 /* lower case */
    char *value;                /* the file's path; same.txt: the name it is the same as */
} Entry;

typedef struct List {
    Entry *e;
    int count, cap;
} List;

static List s_packs;            /* name: the folder's */
static List s_files, s_same;    /* the chosen pack's */
static int s_chosen = -1;       /* in s_packs, -1: none */
static int s_inited;

static int Add(List *l, const char *name, const char *value, int lower) {
    char *p;

    if (l->count == l->cap) {
        int cap = l->cap ? l->cap * 2 : 64;
        Entry *e = SDL_realloc(l->e, (size_t)cap * sizeof(*e));

        if (e == NULL) {
            return 0;
        }
        l->e = e;
        l->cap = cap;
    }
    l->e[l->count].name = SDL_strdup(name);
    l->e[l->count].value = SDL_strdup(value);
    for (p = l->e[l->count].name; lower && p != NULL && *p; p++) {
        *p = *p == '\\' ? '/' : (char)SDL_tolower((unsigned char)*p);
    }
    l->count++;
    return 1;
}

static void Empty(List *l) {
    int i;

    for (i = 0; i < l->count; i++) {
        SDL_free(l->e[i].name);
        SDL_free(l->e[i].value);
    }
    SDL_free(l->e);
    SDL_zerop(l);
}

static int SDLCALL ByName(const void *a, const void *b) {
    return SDL_strcmp(((const Entry *)a)->name, ((const Entry *)b)->name);
}

static int SDLCALL ByNameNoCase(const void *a, const void *b) {
    return SDL_strcasecmp(((const Entry *)a)->name, ((const Entry *)b)->name);
}

static int Find(const List *l, const char *name) {
    int lo = 0, hi = l->count - 1;

    while (lo <= hi) {
        int mid = (lo + hi) / 2, c = SDL_strcmp(name, l->e[mid].name);

        if (c == 0) {
            return mid;
        }
        if (c < 0) {
            hi = mid - 1;
        } else {
            lo = mid + 1;
        }
    }
    return -1;
}

char *Port_TexPacksDir(void) {
    const char *env = SDL_getenv("HWVX_TEXTUREPACKS_DIR");
    char *pref, *dir = NULL;

    if (env != NULL && *env != 0) {
        size_t n = SDL_strlen(env);

        SDL_asprintf(&dir, "%s%s", env, env[n - 1] == '/' || env[n - 1] == '\\' ? "" : "/");
        return dir;
    }
    if ((pref = Port_PrefPath()) == NULL) {
        return NULL;
    }
    SDL_asprintf(&dir, "%stexturepacks/", pref);
    SDL_free(pref);
    return dir;
}

static SDL_EnumerationResult SDLCALL AddPack(void *userdata, const char *dirname, const char *fname) {
    char *path = NULL;
    SDL_PathInfo info;

    (void)userdata;
    if (fname[0] != '_' && fname[0] != '.' && SDL_asprintf(&path, "%s%s", dirname, fname) >= 0 &&
        SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY) {
        Add(&s_packs, fname, path, 0);
    }
    SDL_free(path);
    return SDL_ENUM_CONTINUE;
}

static const char *Wanted(void) {
    static const char *env;
    static int read;

    if (!read) {
        read = 1;
        env = SDL_getenv("HWVX_TEXTUREPACK");
    }
    return env != NULL ? env : Port_TexPackSetting();
}

int Port_TexPacksScan(void) {
    char *dir = Port_TexPacksDir();
    int i;

    Empty(&s_packs);
    s_chosen = -1;
    if (dir != NULL) {
        SDL_EnumerateDirectory(dir, AddPack, NULL);
        SDL_free(dir);
    }
    if (s_packs.count > 0) {
        SDL_qsort(s_packs.e, (size_t)s_packs.count, sizeof(Entry), ByNameNoCase);
    }
    for (i = 0; i < s_packs.count; i++) {
        if (SDL_strcasecmp(s_packs.e[i].name, Wanted()) == 0) {
            s_chosen = i;
        }
    }
    return s_packs.count + 1;
}

int Port_TexPacksCount(void) {
    return s_packs.count + 1;
}

const char *Port_TexPacksName(int i) {
    return i >= 1 && i <= s_packs.count ? s_packs.e[i - 1].name : "Original";
}

int Port_TexPacksChosen(void) {
    return s_chosen + 1;
}

/* Every PNG under the pack's folder, by its path there. */
typedef struct Walk {
    char rel[256];
} Walk;

static SDL_EnumerationResult SDLCALL AddFile(void *userdata, const char *dirname, const char *fname) {
    const Walk *w = userdata;
    char *path = NULL;
    SDL_PathInfo info;
    size_t n = SDL_strlen(fname);

    if (fname[0] == '.' || SDL_asprintf(&path, "%s%s", dirname, fname) < 0) {
        return SDL_ENUM_CONTINUE;
    }
    if (SDL_GetPathInfo(path, &info)) {
        Walk sub;

        if (info.type == SDL_PATHTYPE_DIRECTORY) {
            if ((size_t)SDL_snprintf(sub.rel, sizeof(sub.rel), "%s%s/", w->rel, fname) < sizeof(sub.rel)) {
                SDL_EnumerateDirectory(path, AddFile, &sub);
            }
        } else if (n > 4 && SDL_strcasecmp(fname + n - 4, ".png") == 0 &&
                   (size_t)SDL_snprintf(sub.rel, sizeof(sub.rel), "%s%.*s", w->rel, (int)(n - 4), fname) < sizeof(sub.rel)) {
            Add(&s_files, sub.rel, path, 1);
        }
    }
    SDL_free(path);
    return SDL_ENUM_CONTINUE;
}

/* same.txt's lines: "copy = original", '#' a comment. */
static void ReadSame(const char *dir) {
    char *path = NULL, *text, *line, *save = NULL;

    SDL_asprintf(&path, "%s/%s", dir, SAME_FILE);
    text = path != NULL ? SDL_LoadFile(path, NULL) : NULL;
    SDL_free(path);
    for (line = text != NULL ? SDL_strtok_r(text, "\r\n", &save) : NULL; line != NULL; line = SDL_strtok_r(NULL, "\r\n", &save)) {
        char copy[256], first[256];

        if (line[0] != '#' && SDL_sscanf(line, "%255s = %255s", copy, first) == 2) {
            char *p;

            for (p = first; *p; p++) {
                *p = (char)SDL_tolower((unsigned char)*p);
            }
            Add(&s_same, copy, first, 1);
        }
    }
    SDL_free(text);
}

static int FileFor(const char *name) {
    char low[256];
    int i, s;

    SDL_strlcpy(low, name, sizeof(low));
    SDL_strlwr(low);
    i = Find(&s_files, low);
    if (i < 0 && (s = Find(&s_same, low)) >= 0) {
        i = Find(&s_files, s_same.e[s].value);
    }
    return i;
}

void Port_TexPackLoaded(void *dataPack, const char *name, unsigned type, unsigned id) {
    DataPack *pack = dataPack;
    const PortMixPairPack *pp;
    const char *archive;
    const u16 *ids;
    u32 i;
    int rel;

    if (pack == NULL || name == NULL || s_files.count == 0 || (ids = GETP(pack->textureIDs)) == NULL) {
        return;
    }
    if (type == 0 && id >= Port_ContentRetailCount(PORT_CONTENT_CAR) && id < Port_ContentCount(PORT_CONTENT_CAR) &&
        !pack->portProto && Port_ContentDataOf(PORT_CONTENT_CAR, id) >= 0) {
        id = (unsigned)Port_ContentDataOf(PORT_CONTENT_CAR, id);    /* a mod's car: the one it is made from */
    }
    pp = PairPack(name, type, id, &archive);
    rel = ReleaseOf(pack);
    for (i = 0; i < pack->numTextures; i++) {
        char tex[256];
        int file;

        TexName(tex, sizeof(tex), archive, pp, type, id, rel, i);
        if ((file = FileFor(tex)) >= 0) {
            GX_TexRepSet(Gfx_PortTextureImage(ids[i]), file, pack);
        }
    }
}

/* The streaming slots of these types that hold a pack set up. */
static void LoadedOf(u32 type) {
    u32 k;

    for (k = 0; g_StreamingDataPacks[type] != NULL && k < g_MaxStreamingDataPacks[type]; k++) {
        StreamingPack *p = &g_StreamingDataPacks[type][k];

        if (p->used && p->loaded && p->refreshed) {
            Port_TexPackLoaded(&p->pack, GETP(p->name), type, p->id);
        }
    }
}

void Port_TexPackWorldLoaded(void) {
    if (s_files.count > 0) {
        LoadedOf(4);
        LoadedOf(5);
        LoadedOf(6);
    }
}

void Port_TexPackReleased(void *dataPack) {
    if (g_gxTexReps != 0) {
        GX_TexRepClear(dataPack);
    }
}

/* The chosen pack's files, over the data packs loaded so far. */
static void Apply(void) {
    const char **paths;
    u32 type;
    int i;

    Empty(&s_files);
    Empty(&s_same);
    if (s_chosen >= 0) {
        char *dir = NULL;
        Walk root = { "" };

        SDL_EnumerateDirectory(s_packs.e[s_chosen].value, AddFile, &root);
        ReadSame(s_packs.e[s_chosen].value);
        if (s_same.count == 0 && (dir = Port_TexPacksDir()) != NULL) {     /* one made here, the list not copied */
            char *exported = NULL;

            SDL_asprintf(&exported, "%s%s", dir, PORT_TEXPACK_EXPORT);
            if (exported != NULL) {
                ReadSame(exported);
            }
            SDL_free(exported);
            SDL_free(dir);
        }
        if (s_files.count > 0) {
            SDL_qsort(s_files.e, (size_t)s_files.count, sizeof(Entry), ByName);
        }
        if (s_same.count > 0) {
            SDL_qsort(s_same.e, (size_t)s_same.count, sizeof(Entry), ByName);
        }
        Port_Log("texture pack: %s: %d files", s_packs.e[s_chosen].name, s_files.count);
    }
    paths = SDL_malloc((size_t)(s_files.count + 1) * sizeof(*paths));
    for (i = 0; paths != NULL && i < s_files.count; i++) {
        paths[i] = s_files.e[i].value;
    }
    GX_TexRepFiles(paths, paths != NULL ? s_files.count : 0);
    SDL_free(paths);
    for (type = 0; type < 11 && s_files.count > 0; type++) {
        LoadedOf(type);
    }
}

void Port_TexPacksChoose(int i) {
    if (i < 0 || i > s_packs.count) {
        return;
    }
    s_chosen = i - 1;
    Port_TexPackSet(s_chosen >= 0 ? s_packs.e[s_chosen].name : "");
    if (s_inited) {
        Apply();
    }
}

void Port_TexPackInit(void) {
    if (s_inited || Port_TexPackExporting()) {
        return;
    }
    s_inited = 1;
    Port_TexPacksScan();
    if (s_chosen >= 0) {
        Apply();
    } else if (*Wanted() != 0) {
        Port_Log("texture pack: there is no \"%s\" in the texture packs folder", Wanted());
    }
}

/* ---- the export ---------------------------------------------------------------- */

typedef struct Seen {
    u64 hash;
    u32 size;
    char *name;
} Seen;

static struct {
    int on, files, failed;
    char *dir;                  /* its folder, with a slash */
    SDL_IOStream *same;
    Seen *seen;                 /* open addressing, a power of two */
    u32 slots, used;
    char error[256];
} s_exp;

int Port_TexPackExporting(void) {
    return s_exp.on;
}

static u64 HashOf(const u8 *p, size_t n) {
    u64 h = 0xCBF29CE484222325ull, v;

    for (; n >= 8; n -= 8, p += 8) {
        SDL_memcpy(&v, p, 8);
        h = (h ^ v) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 32;
    }
    for (; n > 0; n--) {
        h = (h ^ *p++) * 0x100000001B3ull;
    }
    return h ^ h >> 29;
}

/* The first texture with this content, else NULL and `name` is noted as it. */
static const char *Seen_Find(u64 hash, u32 size, const char *name) {
    u32 i;

    if (s_exp.used * 2 >= s_exp.slots) {
        u32 n = s_exp.slots ? s_exp.slots * 2 : 4096, k;
        Seen *t = SDL_calloc(n, sizeof(*t));

        if (t == NULL) {
            return NULL;
        }
        for (k = 0; k < s_exp.slots; k++) {
            if (s_exp.seen[k].name != NULL) {
                for (i = (u32)s_exp.seen[k].hash & (n - 1); t[i].name != NULL; i = (i + 1) & (n - 1)) {
                }
                t[i] = s_exp.seen[k];
            }
        }
        SDL_free(s_exp.seen);
        s_exp.seen = t;
        s_exp.slots = n;
    }
    for (i = (u32)hash & (s_exp.slots - 1); s_exp.seen[i].name != NULL; i = (i + 1) & (s_exp.slots - 1)) {
        if (s_exp.seen[i].hash == hash && s_exp.seen[i].size == size) {
            return s_exp.seen[i].name;
        }
    }
    s_exp.seen[i].hash = hash;
    s_exp.seen[i].size = size;
    s_exp.seen[i].name = SDL_strdup(name);
    s_exp.used++;
    return NULL;
}

static void MakeFolders(char *path) {
    char *slash = SDL_strrchr(path, '/');

    if (slash != NULL) {
        *slash = 0;
        SDL_CreateDirectory(path);      /* (its parents too) */
        *slash = '/';
    }
}

static int WriteText(const char *path, const char *text) {
    return SDL_SaveFile(path, text, SDL_strlen(text));
}

static const char s_sameHead[] =
    "# Textures the game has more than one copy of: the copy = the one a PNG was exported for.\n"
    "# Keep this file in your texture pack, so that one PNG changes every copy.\n";

int Port_TexPackExportBegin(void) {
    char *dir = Port_TexPacksDir(), *path = NULL;

    SDL_zero(s_exp);
    s_exp.on = 1;
    if (dir == NULL || SDL_asprintf(&s_exp.dir, "%s%s/", dir, PORT_TEXPACK_EXPORT) < 0 ||
        !SDL_CreateDirectory(s_exp.dir) || SDL_asprintf(&path, "%s%s", s_exp.dir, SAME_FILE) < 0 ||
        (s_exp.same = SDL_IOFromFile(path, "w")) == NULL) {
        printf("@error %s\n", SDL_GetError());
        fflush(stdout);
        SDL_free(dir);
        SDL_free(path);
        return 0;
    }
    SDL_WriteIO(s_exp.same, s_sameHead, sizeof(s_sameHead) - 1);
    SDL_free(dir);
    SDL_free(path);
    return 1;
}

/* The picture right way up, and without its alpha when that is all opaque. */
static int SavePicture(const char *path, const u8 *rgba, int w, int h) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
    int n = w * h, i, x, y, bpp = 3, ok;
    SDL_Surface *surf;

    for (i = 0; i < n; i++) {
        if (rgba[i * 4 + 3] != 255) {
            bpp = 4;
            break;
        }
    }
    surf = SDL_CreateSurface(w, h, bpp == 4 ? SDL_PIXELFORMAT_RGBA32 : SDL_PIXELFORMAT_RGB24);
    if (surf == NULL) {
        return 0;
    }
    for (y = 0; y < h; y++) {
        const u8 *s = rgba + (size_t)(h - 1 - y) * w * 4;
        u8 *d = (u8 *)surf->pixels + (size_t)y * surf->pitch;

        for (x = 0; x < w; x++, s += 4, d += bpp) {
            SDL_memcpy(d, s, (size_t)bpp);
        }
    }
    ok = SDL_SavePNG(surf, path);
    SDL_DestroySurface(surf);
    return ok;
#else
    SDL_SetError("this build's SDL writes no PNG");
    return 0;
#endif
}

void Port_TexPackExport(void *dataPack, const char *name, unsigned type, unsigned id) {
    DataPack *pack = dataPack;
    const PortMixPairPack *pp;
    const char *archive;
    int rel;
    u32 i;
    u8 *tex;

    if (!s_exp.on || s_exp.same == NULL || pack == NULL || pack->numTextures == 0) {
        return;
    }
    pp = PairPack(name, type, id, &archive);
    rel = ReleaseOf(pack);
    tex = PTR(pack->textureData);
    for (i = 0; i < pack->numTextures; i++) {   /* as DataPack_RefreshTextures steps */
        u16 slot = Gfx_LoadTexture_RAM(&tex);
        const GXTexObj *obj = &m_gxTexObjArray[slot];
        int w = (int)(obj->dummy[1] >> 16), h = (int)(obj->dummy[1] & 0xFFFF);
        u8 *rgba = w > 0 && h > 0 ? SDL_malloc((size_t)w * h * 4) : NULL;
        char key[256], *path = NULL;

        if ((HND(tex) & 0x1F) && pack->portFormat != PORT_DATA_PC && pack->portFormat != PORT_DATA_PS2) {
            tex += 0x20 - (HND(tex) & 0x1F);
        }
        TexName(key, sizeof(key), archive, pp, type, id, rel, i);
        if (rgba != NULL && GX_PortDecodeTexObj(obj, 0, rgba)) {
            size_t bytes = (size_t)w * h * 4;
            const char *first = Seen_Find(HashOf(rgba, bytes), (u32)w << 16 | (u32)h, key);

            if (first != NULL) {
                if (SDL_strcasecmp(first, key) != 0) {
                    SDL_IOprintf(s_exp.same, "%s = %s\n", key, first);
                }
            } else if (SDL_asprintf(&path, "%s%s.png", s_exp.dir, key) >= 0) {
                MakeFolders(path);
                if (SavePicture(path, rgba, w, h)) {
                    s_exp.files++;
                } else {
                    s_exp.failed++;
                    SDL_strlcpy(s_exp.error, SDL_GetError(), sizeof(s_exp.error));
                }
            }
        }
        SDL_free(path);
        SDL_free(rgba);
        Gfx_UnLoadTexture(slot);
    }
}

static const char *const s_cars[] = {   /* as the vehicle select names them */
    "Twin Mill 2", "At-A-Tude", "Overbored 454", "MS-T Suzuka", "Super Tuned", "Sooo Fast", "Flashfire", "Mega-Duty",
    "Muscle Tone", "Sho-Stopper", "Hammered Coupe", "Jaded", "Way 2 Fast", "Deora II", "Hyper Mite", "Power Pistons",
    "Evil Twin", "Surf Crate", "Rigor Motor", "Lakester", "Splittin' Image 2", "Greased Lightnin'", "Hyperliner",
    "Maelstrom", "Sol-Aire CX4", "Surfin' School Bus", "Vulture", "Arachnorod", "Krazy 8s", "Shadow Jet",
    "HW Prototype 12", "Power Rocket", "Jet Threat 3.0",
};

const char *Port_TexPackCarName(int car) {
    return car >= 0 && (size_t)car < SDL_arraysize(s_cars) ? s_cars[car] : NULL;
}

static const char *const s_gadgets[] = {
    "Ripper Wheels", "Armor Repair", "Oil Drum", "Laser Cannon", "Sonic Boom", "Atom Blaster", "Freon Bomb",
    "Energy Shield", "Jet Boosters", "Super Zapper", "Magnet Mine", "Doom Disks",
};

static const char s_help[] =
    "HOW TO MAKE A TEXTURE PACK\r\n"
    "\r\n"
    "1. The game's own textures are in the folder " PORT_TEXPACK_EXPORT ", next to this one.\r\n"
    "   Leave those as they are and work on copies.\r\n"
    "2. Edit a picture and save it as a PNG in this folder, in the same folders and with the\r\n"
    "   same name. For example, " PORT_TEXPACK_EXPORT "/HW_Cars/car_7/1.png goes to HW_Cars/car_7/1.png here.\r\n"
    "3. In the game: Options, Graphics, Advanced, Textures. Or the launcher's Mods page.\r\n"
    "\r\n"
    "- Any size works, up to 4096 x 4096. Twice or four times the original looks sharper.\r\n"
    "- Only the pictures you changed need to be here. The rest stay the game's own.\r\n"
    "- See-through parts matter: on cars they set how shiny the paint is. If you save without\r\n"
    "  them, the game uses the original's.\r\n"
    "- " SAME_FILE " lists textures the game has several copies of, so one PNG changes them all.\r\n"
    "  Keep it in the pack.\r\n"
    "- Rename this folder to name your pack (the game's menu has room for 9 letters).\r\n"
    "  To share it, send the whole folder.\r\n";

int Port_TexPackExportEnd(void) {
    char *path = NULL, *dir = Port_TexPacksDir(), *from = NULL, *text = NULL, *cars = NULL;
    SDL_PathInfo info;
    u32 i;

    SDL_CloseIO(s_exp.same);
    s_exp.same = NULL;
    if (s_exp.failed > 0) {
        printf("@error %d pictures could not be written: %s\n", s_exp.failed, s_exp.error);
        fflush(stdout);
        return -1;
    }
    SDL_asprintf(&cars, "The game's own textures, as exported. Work on copies: see README.txt in %s.\r\n\r\n"
                        "The cars, in HW_Cars:\r\n", PORT_TEXPACK_STARTER);
    for (i = 0; cars != NULL && i < SDL_arraysize(s_cars) + SDL_arraysize(s_gadgets); i++) {
        u32 g = i - (u32)SDL_arraysize(s_cars);
        char *more = NULL;

        if (i < SDL_arraysize(s_cars)) {
            SDL_asprintf(&more, "%s  car_%u  %s\r\n", cars, (unsigned)i, s_cars[i]);
        } else {
            SDL_asprintf(&more, "%s%s  item_%u  %s\r\n", cars, g == 0 ? "\r\nThe gadgets, in HW_Items:\r\n" : "", (unsigned)g,
                         s_gadgets[g]);
        }
        SDL_free(cars);
        cars = more;
    }
    if (cars != NULL && SDL_asprintf(&path, "%sREADME.txt", s_exp.dir) >= 0) {
        WriteText(path, cars);
    }
    SDL_free(cars);
    SDL_free(path);
    path = NULL;
    /* a pack to start in, the first time */
    if (dir != NULL && SDL_asprintf(&path, "%s%s", dir, PORT_TEXPACK_STARTER) >= 0 && !SDL_GetPathInfo(path, &info) &&
        SDL_CreateDirectory(path)) {
        char *file = NULL;
        size_t n = 0;

        if (SDL_asprintf(&file, "%s/README.txt", path) >= 0) {
            WriteText(file, s_help);
        }
        SDL_free(file);
        file = NULL;
        SDL_asprintf(&from, "%s%s", s_exp.dir, SAME_FILE);
        text = from != NULL ? SDL_LoadFile(from, &n) : NULL;
        if (text != NULL && SDL_asprintf(&file, "%s/%s", path, SAME_FILE) >= 0) {
            SDL_SaveFile(file, text, n);
        }
        SDL_free(file);
    }
    SDL_free(text);
    SDL_free(from);
    SDL_free(path);
    SDL_free(dir);
    return s_exp.files;
}
