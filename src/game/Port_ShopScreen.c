/* The shop's screen (Port_Shop.h), One Player's "Shop". Port-only file.
 *
 * Port_Menu.c makes the screen from the One Player menu's own: its ground, its prompts and its B back. All else is drawn
 * here, in the vehicle select's style (Port_SelectLookOf): the gears the player has at the top, the ware chosen large on
 * the left, all of its kind on the right with their prices. The shoulder buttons go on to another kind. A asks before it
 * buys. */
#include <SDL3/SDL.h>

#include "common.h"
#include "Interface.h"
#include "Gfx.h"
#include "SoundSequence.h"
#include "Port_CarGrid.h"
#include "Port_Collect.h"
#include "Port_SelectUi.h"
#include "Port_Shop.h"
#include "Port_Wear.h"

extern GXTexObj m_gxTexObjArray[];

enum { MAX_SHOWN = 512 };
#define TITLE_Y 78.0f           /* the select screens' */
#define TABS_Y 107.0f           /* the kinds' names */
#define TOP 114.0f
#define BOTTOM 418.0f
#define CELL 92.0f              /* about a ware's width */
#define PRICE_H 15.0f           /* its price, under its picture */
#define WARE_W 190.0f           /* the large one */

/* The kinds as they are here, by what a car wears of them; a nitro is its flames and its trail. */
static const struct {
    int shop, wear;
    const char *name;
} s_tabs[] = {
    { PORT_SHOP_RIM, PORT_WEAR_RIM, "Rims" }, { PORT_SHOP_TOPPER, PORT_WEAR_TOPPER, "Toppers" }, { PORT_SHOP_NITRO, PORT_WEAR_FLAME, "Nitro" },
};
enum { TABS = (int)SDL_arraysize(s_tabs) };

static const InterfaceHeader *s_header;
static SelectLook s_look;
static SoundSeqInfo *s_sound;

static struct {
    u32 header;                 /* the live screen's, 0: not open */
    s16 ware[MAX_SHOWN];        /* those there are here: a rim's file may be missing */
    s32 num, at, top;
    s32 tab, offered;           /* the kind shown; those there are something of, a bit each */
    int ask;                    /* A was pressed: buy it? */
    f32 age, moved, said, spent;        /* ms since it opened, the last step, the last word, a purchase */
    const char *word;
    int was;                    /* the gears before it: they count down */
} s;

void Port_ShopScreenIs(const InterfaceHeader *header, const InterfaceHeader *look, void *sound) {
    s_header = header;
    s_sound = sound;
    s.header = 0;
    if (!Port_SelectLookOf(look, &s_look)) {
        Port_Log("shop: no vehicle select to look like");
    }
}

int Port_ShopOpen(const Interface *iface) {
    return s_header != NULL && GETP(iface->header) == s_header;
}

static u16 Gear(void) {
    static int tried;
    static u16 tex = 0xFFFF;
    char *dir, *path = NULL;
    int w, h;

    if (!tried) {
        tried = 1;
        dir = Port_ExtrasDir();
        if (dir != NULL && SDL_asprintf(&path, "%sshop/gear.png", dir) >= 0) {
            u8 *image = Port_PictureLoad(path, 256, &w, &h);

            if (image != NULL) {
                GXInitTexObj(&m_gxTexObjArray[PORT_SHOP_TEXTURE], image, (u16)w, (u16)h, 6, 0, 0, 0);
                tex = PORT_SHOP_TEXTURE;
            }
        }
        SDL_free(path);
        SDL_free(dir);
    }
    return tex;
}

static void Stock(void) {
    int i, k, n = Port_ShopCount(), kind, price, bought;

    s.num = s.at = s.top = 0;
    s.offered = 0;
    for (i = 0; i < n; i++) {
        const char *name = Port_ShopWare(i, &kind, &price, &bought);

        for (k = 0; k < TABS; k++) {
            if (s_tabs[k].shop == kind && Port_WearNamed(s_tabs[k].wear, name) > 0) {
                s.offered |= 1 << k;
                if (k == s.tab && s.num < MAX_SHOWN) {
                    s.ware[s.num++] = (s16)i;
                }
            }
        }
    }
}

/* The next kind there is something of, by step. */
static s32 Tab(s32 step) {
    s32 i, k = s.tab;

    for (i = 0; i < TABS; i++) {
        k = (k + step + TABS) % TABS;
        if (s.offered & 1 << k) {
            return k;
        }
    }
    return s.tab;
}

/* large: the one chosen, which shows all there is of it. */
static u16 Picture(const char *name, int large) {
    int wear = s_tabs[s.tab].wear;

    wear = wear == PORT_WEAR_FLAME && large && (s32)(s.moved / 1400.0f) % 2 != 0 ? PORT_WEAR_TRAIL : wear;
    return Port_WearPicture(wear, Port_WearNamed(wear, name), 0xFFFF);
}

/* ---- where things are ---------------------------------------------------------------- */

typedef struct Places {
    f32 left, right;            /* the screen's, less a margin */
    f32 x, w, h;                /* the wares: the first one's left edge, one's size with its price */
    s32 cols, shown;
} Places;

static void Lay(Places *p) {
    f32 wx, wy, room;

    Port_ViewWiden(&wx, &wy);
    wx = SDL_clamp(wx, 1.0f, 1.6f);
    p->left = SCREEN_W / 2.0f - 300.0f * wx;
    p->right = SCREEN_W / 2.0f + 300.0f * wx;
    p->x = p->left + WARE_W + 26.0f;
    room = p->right - 8.0f - p->x;
    p->cols = SDL_max((s32)(room / CELL + 0.3f), 1);
    p->w = room / (f32)p->cols;
    p->h = p->w * 0.6f + PRICE_H;
    p->shown = (s32)((BOTTOM - TOP) / p->h);
}

/* ---- input --------------------------------------------------------------------------- */

static int Pressed(Interface *iface, u8 key) {
    return InterfaceManager_KeyPress(iface, iface->input, key) != 0;
}

static void Play(SoundSeqInfo *sound) {
    if (sound != NULL) {
        SoundSequence_Play(sound, NULL);
    }
}

static void Say(const char *word) {
    s.word = word;
    s.said = 0.0f;
}

int Port_ShopInput(Interface *iface, f32 dt) {
    SoundSeqInfo *move = (SoundSeqInfo *)GETP(GETP(iface->header)->moveSound);
    SelectPace *pace;
    Places l;
    s32 to;
    int kind = 0, price = 0, bought = 0;

    if (s.header != iface->header.h || (iface->state < 2 && s.age > 1000.0f)) {
        SDL_zero(s);
        s.header = iface->header.h;
        s.moved = s.said = s.spent = 10000.0f;
        Port_WearRefresh();
        Stock();
        if (s.num == 0 && s.offered != 0) {
            s.tab = Tab(1);
            Stock();
        }
    }
    s.age += dt;
    s.moved += dt;
    s.said += dt;
    s.spent += dt;
    if (iface->state != 2) {
        return 0;
    }
    pace = Port_SelectPace(iface);
    Port_SelectTick(pace, iface);
    if (s.num == 0) {
        return 0;
    }
    Port_ShopWare(s.ware[s.at], &kind, &price, &bought);
    if (Pressed(iface, KEY_A) || Pressed(iface, KEY_START)) {
        if (bought) {
            Say("You own it already");
        } else if (price > Port_ShopGears()) {
            Say("Not enough gears");
        } else if (!s.ask) {
            s.ask = 1;
        } else {
            s.was = Port_ShopGears();
            s.ask = 0;
            if (Port_ShopBuy(s.ware[s.at])) {
                s.spent = 0.0f;
                Say("It's yours!");
            }
        }
        Play(s_sound);
        Port_SelectReleased(iface);
        return 1;
    }
    if (Pressed(iface, KEY_B)) {
        if (!s.ask) {
            s.header = 0;
            return 0;           /* the screen's own: back */
        }
        s.ask = 0;
        Port_SelectSound(iface, 3);
        Port_SelectReleased(iface);
        return 1;
    }
    Lay(&l);
    to = s.at;
    if (pace->run >= 3 && pace->clock - pace->last < 50) {
        ;                       /* (a held key at the keyboard's own repeat: Port_CarGrid.c) */
    } else if (Pressed(iface, KEY_LEFT)) {
        to = (s.at + s.num - 1) % s.num;
    } else if (Pressed(iface, KEY_RIGHT)) {
        to = (s.at + 1) % s.num;
    } else if (Pressed(iface, KEY_UP)) {
        to = s.at >= l.cols ? s.at - l.cols : (s.num - 1) / l.cols * l.cols + s.at;
    } else if (Pressed(iface, KEY_DOWN)) {
        to = s.at / l.cols < (s.num - 1) / l.cols ? s.at + l.cols : s.at % l.cols;
    } else if (pace->pageWaiting != 0) {
        s32 tab = Tab(pace->pageWaiting);

        pace->pageWaiting = 0;
        if (tab != s.tab) {
            s.tab = tab;
            Stock();
            s.ask = 0;
            s.moved = 0.0f;
            s.said = 10000.0f;
            Play(move);
            Port_SelectReleased(iface);
            return 1;
        }
    }
    to = SDL_min(to, s.num - 1);
    if (to != s.at) {
        s.at = to;
        s.ask = 0;
        s.moved = 0.0f;
        s.said = 10000.0f;
        Port_SelectStepped(pace, iface);
        pace->settling = 0;     /* (no car to load) */
        Play(move);
    }
    Port_SelectReleased(iface);
    return 1;
}

/* ---- drawing ---------------------------------------------------------------------------- */

static GXColor Tint(u8 r, u8 g, u8 b, f32 alpha) {
    GXColor c;

    c.r = r;
    c.g = g;
    c.b = b;
    c.a = (u8)(255.0f * SDL_clamp(alpha, 0.0f, 1.0f));
    return c;
}

/* A gear and a number, both in the middle at x (anchor 0.5) or from it on (0). */
static void Price(const InterfaceObject *like, int gears, f32 x, f32 y, f32 size, f32 anchor, GXColor c) {
    char text[24];
    f32 w, h, wide = size * 26.0f, all;
    u16 gear = Gear();

    SDL_snprintf(text, sizeof(text), gear != 0xFFFF ? "%d" : "%d gears", gears);
    Gfx_FontManager_GetPrintRect(text, like->fontId, &w, &h, like->textSize.v.x);
    wide = gear != 0xFFFF ? wide : 0.0f;
    all = wide * 1.2f + w * size;
    x -= all * anchor;
    if (gear != 0xFFFF) {
        GXColor light = Port_SelectGrey(1.0f, (f32)c.a / 255.0f);

        Port_SelectQuad(x, y - wide / 2.0f, wide, wide, gear, 5, light);
    }
    Port_SelectText(like, text, x + wide * 1.2f, y, size, 0.0f, c);
}

/* Text as large as size, or smaller to fit in room. */
static void Fit(const InterfaceObject *like, const char *text, f32 x, f32 y, f32 size, f32 room, GXColor c) {
    f32 w, h;

    Gfx_FontManager_GetPrintRect((char *)text, like->fontId, &w, &h, like->textSize.v.x);
    Port_SelectText(like, text, x, y, w * size > room ? room / w : size, 0.5f, c);
}

static const InterfaceObject *AnyText(const Interface *iface) {
    u32 i;

    for (i = 0; i < iface->count; i++) {
        const InterfaceObject *o = &GETP(iface->objects)[i];

        if (o->kind == IFACE_KIND_TEXT && GETP(o->data) != NULL) {
            return o;
        }
    }
    return NULL;
}

void Port_ShopDraw(Interface *iface) {
    const InterfaceObject *like = AnyText(iface);
    const char *name;
    Places l;
    s32 i, row;
    int kind, price, bought, gears = Port_ShopGears();
    f32 in, x, y, pulse, cosine, grow;
    GXColor white, gold, grey, red, green;
    SelectLayout bar;

    if (like == NULL || s.header != iface->header.h || iface->hidden) {
        return;
    }
    in = s.age < 160.0f ? s.age / 160.0f : 1.0f;
    in = iface->state > 2 ? 0.0f : in;
    if (in <= 0.0f) {
        return;
    }
    white = Port_SelectGrey(1.0f, in);
    gold = Tint(236, 178, 36, in);
    grey = Tint(150, 156, 176, in);
    red = Tint(255, 70, 50, in);
    green = Tint(110, 230, 90, in);
    Lay(&l);
    /* the title, and the gears between its two words */
    for (i = 0; i < 2; i++) {
        x = i == 0 ? 116.0f : 524.0f;
        Port_SelectPlate(&s_look, x, TITLE_Y, white);
        Port_SelectText(like, i == 0 ? "Gear" : "Shop", x, TITLE_Y, 0.95f, 0.5f, white);
    }
    if (s.spent < 700.0f) {     /* counting down */
        gears += (int)((f32)(s.was - gears) * (1.0f - s.spent / 700.0f));
    }
    Price(like, gears, SCREEN_W / 2.0f, TITLE_Y, 1.05f, 0.5f, gold);
    x = 0.0f;                   /* the kinds, in the middle */
    for (i = 0; i < TABS; i++) {
        f32 w, h;

        if (s.offered & 1 << i) {
            Gfx_FontManager_GetPrintRect((char *)s_tabs[i].name, like->fontId, &w, &h, like->textSize.v.x);
            x += w * 0.5f + 26.0f;
        }
    }
    x = SCREEN_W / 2.0f - (x - 26.0f) / 2.0f;
    if ((s.offered & (s.offered - 1)) != 0) {       /* the keys that go from one to another, at both ends */
        char key[16];

        SDL_snprintf(key, sizeof(key), "< %s", Port_PadPageName(iface->input, 0));
        Port_SelectText(like, key, x - 22.0f, TABS_Y, 0.42f, 1.0f, gold);
        SDL_snprintf(key, sizeof(key), "%s >", Port_PadPageName(iface->input, 1));
        Port_SelectText(like, key, SCREEN_W - x + 22.0f, TABS_Y, 0.42f, 0.0f, gold);
    }
    for (i = 0; i < TABS && (s.offered & (s.offered - 1)) != 0; i++) {
        if (s.offered & 1 << i) {
            x += Port_SelectText(like, s_tabs[i].name, x, TABS_Y, i == s.tab ? 0.55f : 0.5f, 0.0f, i == s.tab ? gold : grey) + 26.0f;
        }
    }
    if (s.num == 0) {
        Port_SelectText(like, "Sold out", SCREEN_W / 2.0f, 240.0f, 0.9f, 0.5f, white);
        return;
    }
    /* the wares */
    bar.cols = l.cols;
    bar.rows = (s.num + l.cols - 1) / l.cols;
    bar.shown = SDL_min(l.shown, bar.rows);
    bar.x = l.x;
    bar.y = TOP + 6.0f;
    bar.w = l.w;
    bar.h = l.h;
    row = s.at / l.cols;
    s.top = row < s.top ? row : row >= s.top + bar.shown ? row - bar.shown + 1 : s.top;
    s.top = SDL_clamp(s.top, 0, bar.rows - bar.shown);
    Port_SelectGround(&bar, s.top, in);
    SinCos(&pulse, &cosine, s.moved * 0.36f);
    pulse = 0.5f + 0.5f * pulse;
    grow = s.moved < 90.0f ? s.moved / 90.0f : 1.0f;
    for (i = s.top * l.cols; i <= s.num && i < (s.top + bar.shown) * l.cols + 1; i++) {
        /* the one chosen last, over its neighbours */
        s32 k = i == s.at ? -1 : i == SDL_min(s.num, (s.top + bar.shown) * l.cols) ? s.at : i;

        if (k < 0 || k >= s.num) {
            continue;
        }
        name = Port_ShopWare(s.ware[k], &kind, &price, &bought);
        x = l.x + ((f32)(k % l.cols) + 0.5f) * l.w;
        y = bar.y + ((f32)(k / l.cols - s.top) + 0.5f) * l.h - PRICE_H / 2.0f;
        Port_SelectWindow(&s_look, Picture(name, 0), 0, x, y, l.w * (k == s.at ? 1.0f + 0.12f * grow : 0.96f),
                          k == s.at ? 1.0f : 0.8f, in, k == s.at ? in * (0.25f + 0.55f * pulse) : 0.0f);
        y += l.w * 0.3f + PRICE_H / 2.0f + (k == s.at ? 3.0f : 0.0f);
        if (bought) {
            Port_SelectText(like, "Owned", x, y, 0.45f, 0.5f, grey);
        } else {
            Price(like, price, x, y, 0.5f, 0.5f, price <= Port_ShopGears() ? gold : grey);
        }
    }
    /* the one chosen, large */
    name = Port_ShopWare(s.ware[s.at], &kind, &price, &bought);
    x = l.left + WARE_W / 2.0f;
    y = TOP + 92.0f;
    grow = s.spent < 300.0f ? 0.12f * (1.0f - s.spent / 300.0f) : 0.0f;
    Port_SelectWindow(&s_look, Picture(name, 1), 0, x, y, WARE_W * (1.0f + grow), 1.0f, in, s.spent < 300.0f ? 1.0f - s.spent / 300.0f : 0.0f);
    y += WARE_W * 0.42f;
    Fit(like, name, x, y, 0.8f, WARE_W, white);
    y += 26.0f;
    if (bought) {
        Port_SelectText(like, s.said < 2500.0f && s.word != NULL ? s.word : "Owned", x, y, 0.6f, 0.5f, green);
        Port_SelectText(like, "Pick it after", x, y + 26.0f, 0.45f, 0.5f, grey);
        Port_SelectText(like, "your vehicle", x, y + 41.0f, 0.45f, 0.5f, grey);
        return;
    }
    Price(like, price, x, y, 0.85f, 0.5f, price <= Port_ShopGears() ? gold : red);
    y += 28.0f;
    if (s.ask) {
        Port_SelectText(like, "Buy it?", x, y, 0.65f + 0.06f * pulse, 0.5f, white);
    } else if (s.said < 2500.0f && s.word != NULL) {
        Port_SelectText(like, s.word, x, y, 0.5f, 0.5f, red);
    } else if (price > Port_ShopGears()) {
        Fit(like, "Disable cars in", x, y, 0.45f, WARE_W, grey);
        Fit(like, "Adventure missions", x, y + 15.0f, 0.45f, WARE_W, grey);
    }
}
