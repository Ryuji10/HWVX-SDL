/* The nitro's looks (Port_Nitro.h). Port-only file.
 *
 * A car's nitro is slave set 1 of its record, the same for every car: at each exhaust a flash (a sprite), a flame (a
 * shape) and a stream of sparks and smoke (sprites), and a ribbon from each rear wheel. All of their pictures are painted
 * as fire is: red outside, then yellow, white in the middle. So a pixel's red over its green is how much of the outside's
 * colour it has, its green over its blue how much of the ring's, and its blue how much of the middle's; a look says three
 * other colours for them, and a 3x4 matrix (gx_texmod.h) does the rest, for the textures as for the colours they are
 * drawn in.
 *
 * Shapes are drawn in a skin of ours (gx_skin.h); sprites and ribbons, which are listed by their texture, from texture
 * objects of our own that are copies of the game's with that skin in them (GX_TexObjSetSkin). */
#include <SDL3/SDL.h>

#include "common.h"
#include "AttachThing.h"
#include "CarA.h"
#include "Gfx.h"
#include "Motion.h"
#include "Particle.h"
#include "ThingManager.h"
#include "Port_CarModel.h"
#include "Port_Nitro.h"
#include "Port_Stage.h"
#include "Port_Skins.h"
#include "Port_Wear.h"
#include "gx_skin.h"
#include "jsonc.h"

extern GXTexObj m_gxTexObjArray[];
extern s32 g_iDeltaTimeMS;
void GX_TexInvalidate(const void *p, u32 size);

enum { PHASES = 24, PICTURES = 24, COPIES = PORT_NITRO_TEXTURES - PICTURES };
enum { OUTER, RING, MIDDLE };

typedef struct Part {               /* the flames, or the trail */
    f32 color[3][3];
    f32 cycle;                      /* seconds for once through all colours; 0: it keeps its own */
    int recolor;                    /* its picture is painted as fire is */
    char *picture;                  /* of the sparks, or the ribbon; NULL: the game's */
    GXTexMod mod[PHASES], grey;     /* all the same without a cycle; grey: only how bright it is */
} Part;

typedef struct Look {
    Part part[2];
    f32 size;                       /* of a spark: the game's is 1 */
    int upright;
    f32 smoke[3];
    int smokes;                     /* the smoke has a colour of its own */
} Look;

const char g_nitroHelp[] =
    "NITRO LOOKS OF YOUR OWN\r\n"
    "\r\n"
    "Every .jsonc file here is a look you can pick for a car's flames and for its trail, after the car on the\r\n"
    "vehicle select. The file's name is the look's name. For example, Blue Burner.jsonc:\r\n"
    "\r\n"
    "{\r\n"
    "    \"flame\": {\r\n"
    "        \"colors\": [\"#0028ff\", \"#28b4ff\", \"#ffffff\"]    // outside, ring, middle\r\n"
    "    },\r\n"
    "    \"trail\": {\r\n"
    "        \"colors\": [\"#2000ff\", \"#00d0ff\", \"#ffffff\"]\r\n"
    "    }\r\n"
    "}\r\n"
    "\r\n"
    "All else can be left out:\r\n"
    "- \"cycle\": 3 goes through all the colors of the rainbow, once in three seconds.\r\n"
    "- \"picture\": \"Heart.png\", a file here. For the flame it is what the sparks look like, for the trail it is\r\n"
    "  what the ribbon is made of, over and over, its top towards the car. Black is clear: the pictures glow,\r\n"
    "  as light does. 4 to 1024 pixels a side, in steps of 4.\r\n"
    "- \"recolor\": true: the picture is painted in red, yellow and white, and gets the look's colors.\r\n"
    "- For the flame: \"size\": 2 makes the sparks twice as large, \"upright\": true keeps them from turning,\r\n"
    "  \"smoke\": \"#8030ff\" gives the smoke a color.\r\n"
    "- Without a \"trail\", the trail has the flame's colors.\r\n"
    "\r\n"
    "The game looks here again whenever you open the vehicle select.\r\n";

/* ---- the files -------------------------------------------------------------------------------- */

static int Color(const char *text, f32 *c) {
    char *end;
    unsigned long v;
    int i;

    if (text == NULL || text[0] != '#' || SDL_strlen(text) != 7) {
        return 0;
    }
    v = SDL_strtoul(text + 1, &end, 16);
    for (i = 0; i < 3; i++) {
        c[i] = (f32)(v >> (16 - 8 * i) & 255) / 255.0f;
    }
    return *end == 0;
}

static void Hue(f32 h, f32 *c) {
    int i;

    for (i = 0; i < 3; i++) {
        f32 x = SDL_fmodf(h + (f32)(3 - i) / 3.0f, 1.0f) * 6.0f;

        c[i] = SDL_clamp(SDL_fabsf(x - 3.0f) - 1.0f, 0.0f, 1.0f);
    }
}

/* Fire's colours for others: outer * (r - g) + ring * (g - b) + middle * b. */
static void Matrix(const f32 (*c)[3], f32 *m) {
    int i;

    for (i = 0; i < 3; i++) {
        m[i * 4] = c[OUTER][i];
        m[i * 4 + 1] = c[RING][i] - c[OUTER][i];
        m[i * 4 + 2] = c[MIDDLE][i] - c[RING][i];
        m[i * 4 + 3] = 0.0f;
    }
}

static const char *ReadPart(Part *p, const JsonNode *n) {
    static const f32 grey[4] = { 0.45f, 0.35f, 0.2f, 0.0f };
    const JsonNode *l = Json_Get(n, "colors");
    const char *file = Json_GetString(n, "picture", NULL);
    int i, k;

    for (i = 0; l != NULL && i < 3; i++) {
        const JsonNode *c = Json_At(l, i);

        if (c == NULL || c->type != JSON_STRING || !Color(c->string, p->color[i])) {
            return "\"colors\" takes three of them, as \"#ff8000\"";
        }
    }
    p->cycle = (f32)Json_GetNumber(n, "cycle", 0.0);
    p->recolor = Json_GetBool(n, "recolor", 0);
    if (p->cycle != 0.0f && (p->cycle < 0.2f || p->cycle > 60.0f)) {
        return "\"cycle\" takes 0.2 to 60 seconds";
    }
    if (file != NULL && (SDL_strchr(file, '/') != NULL || SDL_strchr(file, '\\') != NULL)) {
        return "\"picture\" takes a file of this folder";
    }
    p->picture = file != NULL ? SDL_strdup(file) : NULL;
    for (i = 0; i < PHASES; i++) {
        f32 c[3][3];

        SDL_memcpy(c, p->color, sizeof(c));
        if (p->cycle > 0.0f) {
            Hue((f32)i / PHASES, c[OUTER]);
            for (k = 0; k < 3; k++) {
                c[RING][k] = 0.35f + 0.65f * c[OUTER][k];
                c[MIDDLE][k] = 1.0f;
            }
        }
        Matrix(c, p->mod[i].m);
        p->mod[i].key = GX_TexModKey(&p->mod[i]);
    }
    for (i = 0; i < 12; i++) {
        p->grey.m[i] = grey[i & 3];
    }
    p->grey.key = GX_TexModKey(&p->grey);
    return NULL;
}

static Look *LookOf(int look) {
    static const f32 fire[3][3] = { { 1.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 0.0f }, { 1.0f, 1.0f, 1.0f } };
    PortWare *w = Port_WearWare(PORT_WEAR_FLAME, look);
    const JsonNode *flame, *trail;
    char *text, err[128] = "";
    size_t size = 0;
    JsonNode *doc;
    Look *l;
    const char *why;

    if (w == NULL || w->error != NULL || w->data != NULL) {
        return w != NULL && w->error == NULL ? w->data : NULL;
    }
    text = SDL_LoadFile(w->path, &size);
    doc = text != NULL ? Json_Parse(text, size, err, sizeof(err)) : NULL;
    l = SDL_calloc(1, sizeof(*l));
    if (doc == NULL || l == NULL) {
        SDL_free(l);
        w->error = "its text can't be read";
        Port_Log("nitro: %s: %s", w->path, err[0] ? err : SDL_GetError());
    } else {
        flame = Json_Get(doc, "flame");
        trail = Json_Get(doc, "trail");
        SDL_memcpy(l->part[0].color, fire, sizeof(fire));
        why = ReadPart(&l->part[0], flame);
        SDL_memcpy(l->part[1].color, trail != NULL && Json_Get(trail, "colors") == NULL ? fire : l->part[0].color, sizeof(fire));
        if (why == NULL) {
            why = trail != NULL ? ReadPart(&l->part[1], trail) : NULL;
        }
        if (trail == NULL) {
            l->part[1] = l->part[0];
            l->part[1].picture = NULL;
        }
        l->size = SDL_clamp((f32)Json_GetNumber(flame, "size", 1.0), 0.1f, 10.0f);
        l->upright = Json_GetBool(flame, "upright", 0);
        l->smokes = Color(Json_GetString(flame, "smoke", NULL), l->smoke);
        w->error = why;
        w->data = l;
        if (why != NULL) {
            Port_Log("nitro: %s: %s", w->path, why);
        }
    }
    Json_Free(doc);
    SDL_free(text);
    return w->error == NULL ? l : NULL;
}

/* ---- their textures ------------------------------------------------------------------------------ */

/* The skins: a look's flames or trail, at a place of its cycle. */
enum { SKINS = GX_NITRO_SKINS };
static struct {
    const GXTexMod *mod;
    u32 used;
} s_skin[SKINS];
static u32 s_clock;

static u32 SkinOf(const GXTexMod *mod) {
    int i, k = 0;

    s_clock++;
    for (i = 0; i < SKINS; i++) {
        if (s_skin[i].mod == mod) {
            break;
        }
        k = s_skin[i].used < s_skin[k].used ? i : k;
    }
    if (i == SKINS) {
        i = k;
        s_skin[i].mod = mod;
        GX_SkinAll((u32)(GX_MAX_SKINS + 1 + i), mod);
    }
    s_skin[i].used = s_clock;
    return (u32)(GX_MAX_SKINS + 1 + i);
}

/* Where in its cycle a part is, 0 to 1. */
static f32 Turn(const Part *p) {
    u32 ms = (u32)(p->cycle * 1000.0f);

    return ms != 0 ? (f32)(SDL_GetTicks() % ms) / (f32)ms : 0.0f;
}

static const GXTexMod *ModOf(const Part *p) {
    return &p->mod[(int)(Turn(p) * PHASES) % PHASES];
}

/* The pictures from the files. */
static struct Picture {
    const Part *part;               /* NULL: free */
    int phase;
    u8 *image;                      /* NULL: it can't be read */
    u32 size, used;
} s_picture[PICTURES];

static void DropPicture(struct Picture *c) {
    if (c->image != NULL) {
        GX_TexInvalidate(c->image, c->size);
        SDL_free(c->image);
    }
    SDL_zerop(c);
}

/* RGBA, top row first; a trail's stands on its head: what is up in it is towards the car. */
static u8 *ReadPicture(int look, const Part *p, int trail, int *w, int *h) {
    const PortWare *ware = Port_WearWare(PORT_WEAR_FLAME, look);
    const char *end = SDL_strrchr(ware->path, '/'), *back = SDL_strrchr(ware->path, '\\');
    char *path = NULL;
    u8 *px;
    int x, y;

    end = back != NULL && (end == NULL || back > end) ? back : end;
    SDL_asprintf(&path, "%.*s%s", end != NULL ? (int)(end - ware->path) + 1 : 0, ware->path, p->picture);
    px = path != NULL ? Port_PictureDecode(path, NULL, 0, w, h) : NULL;
    if (px != NULL && (*w > 1024 || *h > 1024 || *w < 4 || *h < 4 || (*w & 3) != 0 || (*h & 3) != 0)) {
        Port_Log("nitro: %s is %d x %d: 4 to 1024 a side, in steps of 4", path, *w, *h);
        SDL_free(px);
        px = NULL;
    } else if (px == NULL) {
        Port_Log("nitro: %s can't be read", path);
    }
    for (y = 0; px != NULL && trail && y < *h / 2; y++) {
        u32 *a = (u32 *)px + y * *w, *b = (u32 *)px + (*h - 1 - y) * *w, was;

        for (x = 0; x < *w; x++) {
            was = a[x];
            a[x] = b[x];
            b[x] = was;
        }
    }
    SDL_free(path);
    return px;
}

static u16 PictureOf(int look, const Part *p, int trail) {
    struct Picture *c = NULL;
    const GXTexMod *mod = ModOf(p);
    int i, w, h, phase = p->recolor && !trail ? (int)(mod - p->mod) : 0;
    u8 *px;

    s_clock++;
    for (i = 0; i < PICTURES; i++) {
        if (s_picture[i].part == p && s_picture[i].phase == phase) {
            s_picture[i].used = s_clock;
            return s_picture[i].image != NULL ? (u16)(PORT_NITRO_TEXTURE + COPIES + i) : 0xFFFF;
        }
        c = c == NULL || s_picture[i].used < c->used ? &s_picture[i] : c;
    }
    DropPicture(c);
    c->part = p;
    c->phase = phase;
    c->used = s_clock;
    if ((px = ReadPicture(look, p, trail, &w, &h)) == NULL) {
        return 0xFFFF;
    }
    for (i = 0; i < w * h; i++) {   /* it glows: what is see-through is black */
        px[i * 4] = (u8)(px[i * 4] * px[i * 4 + 3] / 255);
        px[i * 4 + 1] = (u8)(px[i * 4 + 1] * px[i * 4 + 3] / 255);
        px[i * 4 + 2] = (u8)(px[i * 4 + 2] * px[i * 4 + 3] / 255);
        px[i * 4 + 3] = 255;
    }
    if (p->recolor) {
        GX_TexModApply(mod, px, w, h, 0);
    }
    c->image = Port_PictureToGX(px, w, h);
    c->size = (u32)w * (u32)h * 4;
    SDL_free(px);
    if (c->image == NULL) {
        return 0xFFFF;
    }
    i = (int)(c - s_picture);
    GXInitTexObj(&m_gxTexObjArray[PORT_NITRO_TEXTURE + COPIES + i], c->image, (u16)w, (u16)h, 6, (u8)trail, (u8)trail, 0);
    return (u16)(PORT_NITRO_TEXTURE + COPIES + i);
}

/* A texture of the game's in a skin. */
static struct {
    u16 tex;
    u32 skin, used;
} s_copy[COPIES];

static u16 CopyOf(u16 tex, u32 skin) {
    int i, k = 0;

    if (tex >= PORT_MAX_TEXTURES) {
        return tex;
    }
    s_clock++;
    for (i = 0; i < COPIES; i++) {
        if (s_copy[i].tex == tex && s_copy[i].skin == skin) {
            break;
        }
        k = s_copy[i].used < s_copy[k].used ? i : k;
    }
    i = i == COPIES ? k : i;
    s_copy[i].tex = tex;
    s_copy[i].skin = skin;
    s_copy[i].used = s_clock;
    m_gxTexObjArray[PORT_NITRO_TEXTURE + i] = m_gxTexObjArray[tex];     /* (every time: the slot may have another level's) */
    GX_TexObjSetSkin(&m_gxTexObjArray[PORT_NITRO_TEXTURE + i], skin);
    return (u16)(PORT_NITRO_TEXTURE + i);
}

void Port_NitroForget(void) {
    int i, n = Port_WearCount(PORT_WEAR_FLAME);

    for (i = 0; i < PICTURES; i++) {
        DropPicture(&s_picture[i]);
    }
    for (i = 0; i < SKINS; i++) {
        GX_SkinAll((u32)(GX_MAX_SKINS + 1 + i), NULL);
    }
    SDL_zeroa(s_skin);
    for (i = 1; i <= n; i++) {
        PortWare *w = Port_WearWare(PORT_WEAR_FLAME, i);
        Look *l = w->data;

        if (l != NULL) {
            SDL_free(l->part[0].picture);
            SDL_free(l->part[1].picture);
            SDL_free(l);
            w->data = NULL;
        }
    }
}

/* ---- what is drawn in them ----------------------------------------------------------------------- */

static struct {
    u16 flame, trail;
    f32 size;                       /* 0: as it is */
} s_now;

void Port_NitroBegin(const CarA *car) {
    s_now.flame = (u16)Port_WearOn(PORT_WEAR_FLAME, car);
    s_now.trail = (u16)Port_WearOn(PORT_WEAR_TRAIL, car);
}

void Port_NitroAgain(u16 look, f32 size) {
    s_now.flame = look;
    s_now.size = size;
}

f32 Port_NitroSize(void) {
    return s_now.size > 0.0f ? s_now.size : 1.0f;
}

f32 Port_NitroSizeOf(const SlaveTrigger *trigger) {
    f32 was = s_now.size, size = Port_CarModelSize(trigger);

    s_now.size = size > 0.0f ? size : was;
    return was;
}

void Port_NitroSizeEnd(f32 before) {
    s_now.size = before;
}

void Port_NitroEnd(void) {
    SDL_zero(s_now);
}

u16 Port_NitroFlame(void) {
    return s_now.flame;
}

u16 Port_NitroTrail(void) {
    return s_now.trail;
}

static void Through(const f32 *m, GXColor *c) {
    f32 in[3], v;
    u8 *out[3];
    int i;

    in[0] = c->r;
    in[1] = c->g;
    in[2] = c->b;
    out[0] = &c->r;
    out[1] = &c->g;
    out[2] = &c->b;
    for (i = 0; i < 3; i++) {
        v = m[i * 4] * in[0] + m[i * 4 + 1] * in[1] + m[i * 4 + 2] * in[2] + 0.5f;
        *out[i] = v <= 0.0f ? 0 : v >= 255.0f ? 255 : (u8)v;
    }
}

static void Plain(GXColor *c) {
    c->r = c->g = c->b = SDL_max(c->r, SDL_max(c->g, c->b));
}

u16 Port_NitroTextureIn(u16 look, int trail, u16 tex) {
    const Look *l = LookOf(look);
    const Part *p = l != NULL ? &l->part[trail] : NULL;
    u16 own;

    if (p == NULL) {
        return tex;
    }
    if (trail && p->picture != NULL && (own = PictureOf(look, p, 1)) != 0xFFFF) {
        return own;
    }
    /* a trail through all colours has each piece in the one it was made in: its points' */
    return CopyOf(tex, SkinOf(trail && p->cycle > 0.0f ? &p->grey : ModOf(p)));
}

void Port_NitroColorIn(u16 look, int trail, GXColor *c) {
    const Look *l = LookOf(look);
    const Part *p = l != NULL ? &l->part[trail] : NULL;

    if (p == NULL) {
        return;
    }
    if (trail && p->cycle > 0.0f) {
        f32 hue[3];

        Hue(Turn(p), hue);
        Plain(c);
        c->r = (u8)((f32)c->r * (0.15f + 0.85f * hue[0]));
        c->g = (u8)((f32)c->g * (0.15f + 0.85f * hue[1]));
        c->b = (u8)((f32)c->b * (0.15f + 0.85f * hue[2]));
    } else if (trail && p->picture != NULL) {       /* it has its colours: only how bright it is */
        Plain(c);
    } else {
        Through(ModOf(p)->m, c);
    }
}

u32 Port_NitroShape(u16 look) {
    const Look *l = look != 0 ? LookOf(look) : NULL;
    u32 was = g_gxSkin;

    if (l != NULL) {
        g_gxSkin = SkinOf(ModOf(&l->part[0]));
    }
    return was;
}

int Port_NitroBit(const GXColor *first) {
    return SDL_max(first->r, SDL_max(first->g, first->b)) < 0x50 ? PORT_NITRO_SMOKE : PORT_NITRO_SPARK;
}

u16 Port_NitroBitTexture(u16 look, int bit, u16 tex) {
    const Look *l = look != 0 ? LookOf(look) : NULL;
    u16 own;

    if (l == NULL || bit == PORT_NITRO_SMOKE) {
        return tex;
    }
    if (l->part[0].picture != NULL && (own = PictureOf(look, &l->part[0], 0)) != 0xFFFF) {
        return own;
    }
    return CopyOf(tex, SkinOf(ModOf(&l->part[0])));
}

void Port_NitroBitColor(u16 look, int bit, GXColor *c) {
    const Look *l = look != 0 ? LookOf(look) : NULL;

    if (l == NULL) {
        return;
    }
    if (bit == PORT_NITRO_SMOKE) {
        if (l->smokes) {
            f32 k = 3.0f * (f32)SDL_max(c->r, SDL_max(c->g, c->b));

            c->r = (u8)SDL_min(l->smoke[0] * k, 255.0f);
            c->g = (u8)SDL_min(l->smoke[1] * k, 255.0f);
            c->b = (u8)SDL_min(l->smoke[2] * k, 255.0f);
        }
    } else if (l->part[0].picture != NULL) {
        Plain(c);
    } else {
        Through(ModOf(&l->part[0])->m, c);
    }
}

f32 Port_NitroSparkSize(u16 look, int *upright) {
    const Look *l = look != 0 ? LookOf(look) : NULL;

    *upright = l != NULL && l->upright;
    return l != NULL ? l->size : 1.0f;
}

/* ---- on the turntable ----------------------------------------------------------------------------- */

enum { TRIGGER_SPARKS = 1, TRIGGER_FLAME = 5, TRIGGER_FLASH = 6, TRIGGER_RIBBON = 7, TAG = 1, SPARKS = 9, PIECES = 13 };

typedef struct Ribbon {             /* the start of a tracer's description (Tracer.c) */
    u8 pad00[0x20];
    u8 blend, axis;
    u8 pad22[0x30 - 0x22];
    f32 length, endLength;          /* half of how wide it is at the car, and at its end */
    u8 pad38[0x54 - 0x38];
    u32 numFrames;
    PTR32(u32) frames;
} Ribbon;

static struct {
    int part;                       /* + 1 */
    u32 at;                         /* the clock then */
} s_show[8];

void Port_NitroShow(int player, int part) {
    int who = player <= 1 ? 0 : player - 1;

    if (who < 8) {
        s_show[who].part = part + 1;
        s_show[who].at = Port_WearClock();
    }
}

/* The jet of an exhaust: flashes one behind the other. tex: a flash's. */
static void Jet(u16 tex, const Vector4 *from, const CarA *car, u16 look, f32 large) {
    const Vector4 *axis = car->base.axis;
    int i;

    for (i = 0; i < 6; i++) {
        f32 t = (f32)i / 5.0f, back = (0.2f + 2.9f * t) * large, flicker = 0.85f + 0.15f * SDL_sinf((f32)(SDL_GetTicks() % 100000) * 0.05f + (f32)i * 2.1f);
        FxBillboard *b = Gfx_AddBillBoardSprite(Port_NitroTexture(look, 0, tex));
        GXColor c = { 0xFF, 0xFF, 0xA0, 255 };

        c.r = c.g = (u8)(255.0f * (1.0f - 0.55f * t));
        c.b = (u8)(160.0f * (1.0f - t));
        Port_NitroColor(look, 0, &c);
        b->blend = 2;
        b->color = c;
        b->rot = 40.0f * (f32)i;
        b->size = (2.7f - 1.5f * t) * flicker * large;
        b->x = from->x - axis[2].x * back;
        b->y = from->y - axis[2].y * back;
        b->z = from->z - axis[2].z * back;
    }
}

/* The sparks of an exhaust: always as many, each on its way back and up, over and over. */
static void Sparks(const CarASlaveSet *set, const Vector4 *from, const CarA *car, u16 look, f32 large) {
    const Vector4 *axis = car->base.axis;
    u16 tex = 0xFFFF;
    u32 i, k;
    int upright;
    f32 size = 1.1f * Port_NitroSparkSize(look, &upright) * large;

    typedef struct Script {         /* EventSequence.c's */
        u32 count;
        PTR32(u32) entries;
    } Script;

    for (i = 0; i < set->count && tex == 0xFFFF; i++) {
        const SlaveTrigger *t = &GETP(set->list.triggers)[i];
        const Script *s = t->type == TRIGGER_SPARKS ? (const Script *)GETP(t->data) : NULL;

        for (k = 0; s != NULL && k < s->count && tex == 0xFFFF; k++) {
            const u32 *e = &GETP(s->entries)[k * 3];
            const ParticleInfo *p = e[0] == 1 ? PTR(e[1]) : NULL;
            const ParticleSpriteAnim *a = p != NULL && p->type == PARTICLE_SPRITE ? GETP(p->anim) : NULL;

            if (a != NULL && a->numFrames > 0) {
                tex = (u16)GETP(a->frames)[0];
            }
        }
    }
    for (i = 0; i < SPARKS && tex != 0xFFFF; i++) {
        u32 h = (i + 1) * 2654435761u ^ (u32)(SDL_fabsf(from->x) * 100.0f);
        f32 age = SDL_fmodf((f32)(SDL_GetTicks() % 100000) / 650.0f + (f32)i / SPARKS, 1.0f), side = ((f32)(h & 255) / 255.0f - 0.5f) * 2.0f;
        f32 up = ((f32)(h >> 8 & 255) / 255.0f - 0.3f) * 1.5f, back = age * (4.0f + (f32)(h >> 16 & 255) / 70.0f) + 0.6f;
        GXColor c = { 255, 255, 87, 255 };
        FxBillboard *b;

        c.g = (u8)(255.0f - 200.0f * age);
        c.b = (u8)(87.0f * (1.0f - age));
        Port_NitroBitColor(look, PORT_NITRO_SPARK, &c);
        c.r = (u8)((f32)c.r * (1.0f - age * age));
        c.g = (u8)((f32)c.g * (1.0f - age * age));
        c.b = (u8)((f32)c.b * (1.0f - age * age));
        b = Gfx_AddBillBoardSprite(Port_NitroBitTexture(look, PORT_NITRO_SPARK, tex));
        b->blend = 2;
        b->color = c;
        b->rot = upright ? 360.0f : (f32)(h % 360);
        b->size = size * (0.7f + 0.6f * age);
        b->x = from->x - axis[2].x * back + axis[0].x * side * age + axis[1].x * up * age;
        b->y = from->y - axis[2].y * back + axis[0].y * side * age + axis[1].y * up * age;
        b->z = from->z - axis[2].z * back + axis[0].z * side * age + axis[1].z * up * age;
    }
}

/* A ribbon as the car would leave it, but short enough for the turntable and leaning in, so that it is seen from the side,
 * too. HWVX Editor's car has it flat and as wide as it is in a race. left: 1 or -1. */
static void Trail(const Ribbon *def, const Vector4 *from, const CarA *car, u16 look, f32 large, f32 left) {
    typedef struct Tri {            /* Tracer_Render's */
        s32 color[3][4];
        f32 pos[3][4];
        f32 uv[4];
    } Tri;
    const Vector4 *axis = car->base.axis;
    int flat = Port_StageIs(car);
    f32 scroll = (f32)(SDL_GetTicks() % 60000) / 1000.0f * 0.9f;
    f32 edge[PIECES + 1][2][3], v[PIECES + 1];
    s32 color[PIECES + 1][4];
    Tri *tri;
    int i, k, c;

    if (def->numFrames == 0) {
        return;
    }
    for (i = 0; i <= PIECES; i++) {
        f32 t = (f32)i / PIECES, wide = (flat ? def->length + (def->endLength - def->length) * 0.3f * t : 1.2f + 1.6f * t) * large, back = 13.0f * t, bright = 1.0f - t * t * t;
        GXColor col = { 0xDD, 0xE1, 0xA7, 255 };

        Port_NitroColor(look, 1, &col);
        for (k = 0; k < 2; k++) {
            f32 s = k == 0 ? wide : -wide, x = flat ? s : s * 0.72f, y = flat ? 0.0f : s * left * 0.69f + (wide - 1.2f * large) * 0.69f;

            edge[i][k][0] = from->x + axis[0].x * x + axis[1].x * y - axis[2].x * back;
            edge[i][k][1] = from->y + axis[0].y * x + axis[1].y * y - axis[2].y * back;
            edge[i][k][2] = from->z + axis[0].z * x + axis[1].z * y - axis[2].z * back;
        }
        v[i] = scroll - t * 2.6f;
        color[i][0] = (s32)((f32)col.r * bright);
        color[i][1] = (s32)((f32)col.g * bright);
        color[i][2] = (s32)((f32)col.b * bright);
        color[i][3] = 255;
    }
    tri = Gfx_Begin_GroupTriShaded(Port_NitroTexture(look, 1, (u16)GETP(def->frames)[0]), def->blend, 0);
    for (i = 0; i < PIECES; i++) {
        /* (corner: which end, which edge); the first corner's u and v are in the places' fourth words */
        static const u8 corner[2][3][2] = { { { 0, 0 }, { 0, 1 }, { 1, 1 } }, { { 1, 0 }, { 0, 0 }, { 1, 1 } } };

        for (k = 0; k < 2; k++, tri++) {
            for (c = 0; c < 3; c++) {
                int e = i + corner[k][c][0], side = corner[k][c][1];

                SDL_memcpy(tri->color[c], color[e], sizeof(tri->color[c]));
                SDL_memcpy(tri->pos[c], edge[e][side], sizeof(edge[e][side]));
                *(c == 0 ? &tri->pos[0][3] : &tri->uv[c * 2 - 2]) = side ? 1.0f : 0.0f;
                *(c == 0 ? &tri->pos[1][3] : &tri->uv[c * 2 - 1]) = v[e];
            }
        }
    }
    Gfx_End_GroupTri(PIECES * 2);
}

/* All the exhausts' (part 0), or all the ribbons (1). */
static void Put(CarA *car, const CarASlaveSet *set, const Matrix4 *bones, int part, u16 flame, u16 trail) {
    u32 i;

    for (i = 0; i < set->count; i++) {
        const SlaveTrigger *x = &GETP(set->list.triggers)[i];
        Vector4 at __attribute__((aligned(16))), pos __attribute__((aligned(16))) = x->pos;
        f32 large = Port_CarModelSize(x);

        large = large > 0.0f ? large : 1.0f;

        XformVec((Matrix4 *)&bones[x->id], &pos, &at);
        if (part == 0 && x->type == TRIGGER_SPARKS && (x->pos.x != 0.0f || x->pos.z != 0.0f)) {
            Sparks(set, &at, car, flame, large);
        } else if (part == 0 && x->type == TRIGGER_FLASH && GETP(x->data) != NULL) {
            Jet((u16)((const AttachInfo *)GETP(x->data))->visual, &at, car, flame, large);
        } else if (part == 1 && x->type == TRIGGER_RIBBON) {
            Trail((const Ribbon *)GETP(x->data), &at, car, trail, large, at.x * car->base.axis[0].x + at.y * car->base.axis[0].y + at.z * car->base.axis[0].z >
                                                                       car->base.pos.x * car->base.axis[0].x + car->base.pos.y * car->base.axis[0].y + car->base.pos.z * car->base.axis[0].z ? 1.0f : -1.0f);
        }
    }
}

void Port_NitroTurntable(CarA *car) {
    const CarAInfo *ci = GETP(car->vehicleIface);
    const Matrix4 *bones = GETP(car->motionState.animMatrices);
    const CarASlaveSet *set = ci != NULL && ci->numSlaves > 1 ? &GETP(ci->slaves)[1] : NULL;
    int who = Port_SkinsWhoseCar(car), part;
    u16 flame, trail;
    Thing *t;
    u32 i;

    if (set == NULL || bones == NULL || who < 0 || who >= 8) {
        return;
    }
    part = s_show[who].part != 0 && Port_WearClock() - s_show[who].at < 60 ? s_show[who].part - 1 : -1;
    for (t = GETP(car->motionState.slaves); t != NULL && t->slaveTag != TAG; t = GETP(t->next)) {
    }
    if (part != 0) {
        if (t != NULL) {
            MotionState_ReleaseSlavesByType(&car->motionState, TAG);
        }
    } else if (t == NULL) {
        for (i = 0; i < set->count; i++) {
            SlaveTrigger *x = &GETP(set->list.triggers)[i];

            if (x->type == TRIGGER_FLAME || x->type == TRIGGER_FLASH) {
                Vector4 dir = { 0.0f, 0.0f, 0.0f, 1.0f }, none = { 0.0f, 0.0f, 0.0f, 0.0f };

                ThingManagerList_TriggerSlaves(&car->motionState.slaves, x, &x->pos, &dir, &none, TAG);
            }
        }
    }
    if (part < 0) {
        return;
    }
    flame = (u16)Port_WearOn(PORT_WEAR_FLAME, car);
    trail = (u16)Port_WearOn(PORT_WEAR_TRAIL, car);
    for (t = part == 0 ? GETP(car->motionState.slaves) : NULL; t != NULL; t = GETP(t->next)) {
        if (t->slaveTag == TAG && t->type == THING_TYPE_ATTACH) {
            ((AttachThing *)t)->look = flame;
            THING_VFN(t, THING_V_MOVE, void (*)(void *))(t);
        }
    }
    Put(car, set, bones, part, flame, trail);
}

void Port_NitroStage(CarA *car, int part) {
    const CarAInfo *ci = GETP(car->vehicleIface);
    const Matrix4 *bones = GETP(car->motionState.animMatrices);

    if (ci->numSlaves > 1 && bones != NULL) {
        Put(car, &GETP(ci->slaves)[1], bones, part, (u16)Port_WearOn(PORT_WEAR_FLAME, car), (u16)Port_WearOn(PORT_WEAR_TRAIL, car));
    }
}

/* ---- the picture for the menus --------------------------------------------------------------------- */

enum { ICON_W = 192, ICON_H = 128 };

static f32 Noise(f32 x, f32 y) {
    int xi = (int)SDL_floorf(x), yi = (int)SDL_floorf(y), i;
    f32 fx = x - (f32)xi, fy = y - (f32)yi, v[4];

    for (i = 0; i < 4; i++) {
        u32 h = (u32)(xi + (i & 1)) * 374761393u + (u32)(yi + (i >> 1)) * 668265263u;

        h = (h ^ (h >> 13)) * 1274126177u;
        v[i] = (f32)((h ^ (h >> 16)) & 0xFFFF) / 65535.0f;
    }
    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    return (v[0] + (v[1] - v[0]) * fx) * (1.0f - fy) + (v[2] + (v[3] - v[2]) * fx) * fy;
}

/* Fire so hot (0 to 1), as it is painted. */
static void Fire(f32 hot, f32 *c) {
    c[0] = SDL_clamp(hot * 2.6f, 0.0f, 1.0f);
    c[1] = SDL_clamp(hot * 2.6f - 0.75f, 0.0f, 1.0f);
    c[2] = SDL_clamp(hot * 2.6f - 1.6f, 0.0f, 1.0f);
}

static void Shine(f32 *out, const f32 *c, const f32 *m, f32 k) {
    int i;

    for (i = 0; i < 3; i++) {
        out[i] += k * (m != NULL ? m[i * 4] * c[0] + m[i * 4 + 1] * c[1] + m[i * 4 + 2] * c[2] : c[i]);
    }
}

u8 *Port_NitroIcon(int look, int trail, int *w, int *h) {
    static const f32 spark[7][3] = { { 0.13f, 0.27f, 0.16f }, { 0.31f, 0.80f, 0.22f }, { 0.47f, 0.18f, 0.18f }, { 0.60f, 0.76f, 0.26f },
                                     { 0.74f, 0.25f, 0.22f }, { 0.86f, 0.70f, 0.17f }, { 0.92f, 0.38f, 0.13f } };
    const Look *l = LookOf(look);
    const Part *p = l != NULL ? &l->part[trail] : NULL;
    int x, y, i, k, pw = 0, ph = 0;
    u8 *px, *own = NULL, *out;

    if (p == NULL || (px = SDL_calloc(ICON_W * ICON_H, 4)) == NULL) {
        return NULL;
    }
    if (p->picture != NULL && (own = ReadPicture(look, p, trail, &pw, &ph)) != NULL && p->recolor) {
        for (i = 0; i < pw * ph * 4; i += 4) {
            for (k = 0; k < 3; k++) {
                own[i + k] = (u8)(own[i + k] * own[i + 3] / 255);
            }
        }
    }
    for (y = 0; y < ICON_H; y++) {
        for (x = 0; x < ICON_W; x++) {
            f32 u = ((f32)x + 0.5f) / ICON_W, v = ((f32)y + 0.5f) / ICON_H, c[3] = { 0 }, fire[3], hot, most;
            const f32 *m = p->mod[p->cycle > 0.0f ? (int)((0.9f - 0.8f * u) * PHASES) : 0].m;

            if (trail) {            /* a ribbon, from the far left to the near right */
                f32 mid = 0.36f + 0.32f * u + 0.10f * SDL_sinf(u * 5.0f + 0.6f), wide = 0.05f + 0.29f * u * u + 0.05f * u, s = (v - mid) / wide;

                if (own != NULL) {
                    /* the further away, the closer together */
                    f32 t = 2.3f / (0.22f + u);
                    int sx = (int)((s * 0.5f + 0.5f) * (f32)pw), sy = (int)((t - SDL_floorf(t)) * (f32)ph);

                    if (sx >= 0 && sx < pw) {
                        const u8 *q = &own[(sy * pw + sx) * 4];

                        fire[0] = q[0] / 255.0f;
                        fire[1] = q[1] / 255.0f;
                        fire[2] = q[2] / 255.0f;
                        Shine(c, fire, p->recolor ? m : NULL, SDL_min(1.0f, u * 3.0f) * (p->recolor ? 1.0f : q[3] / 255.0f));
                    }
                } else {
                    hot = 1.12f - SDL_fabsf(s) * (0.9f + 0.5f * Noise(u * 16.0f + 30.0f, v * 11.0f));
                    Fire(SDL_clamp(hot, 0.0f, 1.0f), fire);
                    Shine(c, fire, m, SDL_min(1.0f, u * 3.0f));
                }
            } else {                /* a flame from an exhaust at the left, and its sparks */
                f32 t = (u - 0.10f) / 0.80f, s = SDL_fabsf(v - 0.5f - 0.05f * (Noise(u * 7.0f, 3.0f) - 0.5f) * 4.0f * u);
                f32 wide = t < 0.0f ? 0.0f : 0.20f * SDL_sqrtf(SDL_min(t * 7.0f, 1.0f)) * (1.0f - t) + 0.004f;

                hot = t < 0.0f || t > 1.0f ? 0.0f : 1.15f - (s / wide) * (0.65f + 0.6f * Noise(u * 22.0f - v * 5.0f, v * 15.0f + 9.0f)) - 0.45f * t;
                Fire(SDL_clamp(hot, 0.0f, 1.0f), fire);
                Shine(c, fire, m, 1.0f);
                for (i = 0; i < 7; i++) {
                    f32 dx = (u - spark[i][0]) * 1.5f, dy = v - spark[i][1], r = spark[i][2] * (own != NULL ? SDL_clamp(l->size * 0.75f, 0.8f, 1.4f) : 0.8f);

                    if (own != NULL) {
                        int sx = (int)((dx / r + 0.5f) * (f32)pw), sy = (int)((dy / r + 0.5f) * (f32)ph);

                        if (sx >= 0 && sy >= 0 && sx < pw && sy < ph) {
                            const u8 *q = &own[(sy * pw + sx) * 4];

                            fire[0] = q[0] / 255.0f;
                            fire[1] = q[1] / 255.0f;
                            fire[2] = q[2] / 255.0f;
                            Shine(c, fire, p->recolor ? m : NULL, p->recolor ? 1.0f : q[3] / 255.0f);
                        }
                    } else {
                        f32 d = SDL_sqrtf(dx * dx + dy * dy) / r, star = SDL_max(0.0f, 1.0f - d * 2.0f) * 0.02f / (0.02f + SDL_fabsf(dx * dy) / (r * r) * 4.0f);

                        Fire(SDL_clamp(star * 1.3f, 0.0f, 1.0f), fire);
                        Shine(c, fire, m, 1.0f);
                    }
                }
            }
            most = SDL_max(c[0], SDL_max(c[1], c[2]));
            if (most > 0.004f) {
                f32 a = SDL_min(most, 1.0f);

                for (i = 0; i < 3; i++) {
                    px[(y * ICON_W + x) * 4 + i] = (u8)(SDL_min(c[i] / SDL_max(a, 0.05f), 1.0f) * 255.0f);
                }
                px[(y * ICON_W + x) * 4 + 3] = (u8)(a * 255.0f);
            }
        }
    }
    SDL_free(own);
    out = Port_PictureToGX(px, ICON_W, ICON_H);
    SDL_free(px);
    *w = ICON_W;
    *h = ICON_H;
    return out;
}
