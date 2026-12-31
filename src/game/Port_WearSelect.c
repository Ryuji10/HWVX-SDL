/* What a car wears, picked after it (Port_WearSelect.h). Port-only file.
 *
 * A on a car of the vehicle select doesn't leave for the item select yet: the row of cars becomes a row of rims, the car
 * stays on the turntable and wears the one in the middle. Up and down go on to the other kinds of things (Port_Wear.h), a row
 * each: toppers, flames, trails. Left and right (the shoulder buttons, by five) go through a row, X opens it all as a grid, B
 * goes back to the cars, and A keeps what is on the car and lets the screen's own A through. The windows are drawn where the
 * strip has its own (Port_SelectSlots), so it looks the same at any width and in a player's half of the screen. What the shop
 * still sells can be looked at but not kept.
 *
 * Without a file in the folders none of this shows, and the screen is as it was. */
#include "common.h"
#include "Interface.h"
#include "Gfx.h"
#include "SoundSequence.h"
#include "Port_CarGrid.h"
#include "Port_Nitro.h"
#include "Port_SelectUi.h"
#include "Port_Wear.h"
#include "Port_WearSelect.h"

#define NUM_IFACES 0x12
#define JUMP 5
#define SLIDE 130.0f            /* ms for a window to go to the next place */

typedef struct WearSelect {
    u32 header;                 /* the vehicle select it is open on; 0: closed */
    s32 car, kind;              /* the row it is at: PORT_WEAR_RIM and so on */
    s32 at[PORT_WEAR_KINDS], was[PORT_WEAR_KINDS];      /* what each row is at, and what the car wore */
    f32 age, moved, refused;    /* ms since it opened, the last step, an A on a locked one */
    f32 slide;                  /* windows the row is behind by */
    f32 leaving;                /* ms since it was kept; 0: it isn't yet */
    s32 from, top;              /* the grid: what it was opened at, the first row shown */
    f32 grid;                   /* ms since it opened; 0: the row */
    f32 turned;                 /* ms since another kind came up */
    PTR32(InterfaceObject) title;
    u32 titleString;
    u16 titleLen;
    u32 titleWords;
} WearSelect;
static WearSelect s_open[NUM_IFACES];

static WearSelect *OpenOn(const Interface *iface) {
    WearSelect *r = iface->index < NUM_IFACES ? &s_open[iface->index] : NULL;

    return r != NULL && r->header != 0 && r->header == iface->header.h ? r : NULL;
}

int Port_WearSelectOpen(const Interface *iface) {
    return OpenOn(iface) != NULL;
}

int Port_WearSelectRow(const Interface *iface) {
    const WearSelect *r = OpenOn(iface);

    return r != NULL && r->grid == 0.0f;
}

int Port_WearSelectSkins(const Interface *iface) {
    const WearSelect *r = OpenOn(iface);

    return r != NULL && r->grid == 0.0f && r->leaving == 0.0f;
}

void Port_WearSelectReset(u32 header) {
    s32 i;

    for (i = 0; i < NUM_IFACES; i++) {
        if (s_open[i].header == header) {
            s_open[i].header = 0;
        }
    }
}

/* ---- the title --------------------------------------------------------------- */

/* The screen's two words, or a half's one; and what they become. */
static char s_titles[2][16] = { "Vehicle", "Select Vehicle" };
static char s_kinds[PORT_WEAR_KINDS][2][16] = {
    { "Rims", "Select Rims" }, { "Topper", "Select Topper" }, { "Flames", "Select Flames" }, { "Trail", "Select Trail" },
};

static void Title(const Interface *iface, WearSelect *r) {
    u32 i, k;

    for (i = 0; i < iface->count; i++) {
        InterfaceObject *o = &GETP(iface->objects)[i];
        const char *was = o->kind == IFACE_KIND_TEXT ? (GETP(o->string) != NULL ? GETP(o->string) : o->text) : NULL;

        for (k = 0; was != NULL && k < 2; k++) {
            if (strcasecmp(was, s_titles[k]) == 0) {
                SETP(r->title, o);
                r->titleString = o->string.h;
                r->titleLen = o->textLen;
                r->titleWords = k;
                return;
            }
        }
    }
}

static void Retitle(WearSelect *r) {
    InterfaceObject *o = GETP(r->title);

    if (o != NULL) {
        SETP(o->string, s_kinds[r->kind][r->titleWords]);
        o->textLen = o->textShown = (u16)strlen(s_kinds[r->kind][r->titleWords]);
    }
}

static void Close(Interface *iface, WearSelect *r) {
    InterfaceObject *o = GETP(r->title);
    s32 k;

    if (o != NULL && o->string.h == HND(s_kinds[r->kind][r->titleWords])) {
        o->string.h = r->titleString;
        o->textLen = o->textShown = r->titleLen;
    }
    if (Port_SelectHasInfo(iface)) {
        Port_SelectBackPrompt(iface, 0);
    }
    for (k = 0; k < PORT_WEAR_KINDS; k++) {
        Port_WearTry(iface->player, k, r->car, -1);
    }
    r->header = 0;
}

/* ---- input ---------------------------------------------------------------------- */

static int Entries(const WearSelect *r) {
    return Port_WearCount(r->kind) + 1;     /* 0: as the car comes */
}

/* 1: there is a row of this kind for the car. */
static int Offered(s32 kind, s32 car) {
    return Port_WearCount(kind) > 0 && Port_WearFits(kind, car);
}

static s32 Next(s32 kind, s32 car, s32 step) {
    s32 i, k = kind;

    for (i = 0; i < PORT_WEAR_KINDS; i++) {
        k = (k + step + PORT_WEAR_KINDS) % PORT_WEAR_KINDS;
        if (Offered(k, car)) {
            return k;
        }
    }
    return -1;
}

static void Play(const Interface *iface) {
    if (GETP(GETP(iface->header)->moveSound) != NULL) {
        SoundSequence_Play((SoundSeqInfo *)GETP(GETP(iface->header)->moveSound), NULL);
    }
}

static int Pressed(Interface *iface, u8 key) {
    return InterfaceManager_KeyPress(iface, iface->input, key) != 0;
}

/* What the car has on for now, of every kind; and the nitro burns for its two. */
static void Show(const Interface *iface, const WearSelect *r) {
    s32 k;

    for (k = 0; k < PORT_WEAR_KINDS; k++) {
        Port_WearTry(iface->player, k, r->car, r->at[k]);
    }
    if (r->kind == PORT_WEAR_FLAME || r->kind == PORT_WEAR_TRAIL) {
        Port_NitroShow(iface->player, r->kind == PORT_WEAR_TRAIL);
    }
}

static int CanOpen(Interface *iface, SelectParts *p) {
    int car;

    if (iface->index >= NUM_IFACES || GETP(iface->header)->id != 2 || iface->state != 2 ||
        GameSettings_GetCodeVariable(0xC9, iface->player) == 3 ||          /* chosen, waiting for the others */
        !(Pressed(iface, KEY_A) || Pressed(iface, KEY_START))) {
        return 0;
    }
    car = Port_SelectCar(iface, p);
    return car >= 0 && iface->vars[p->s.dirVar] == 0 && !Port_SelectLocked(p, car) && Next(PORT_WEAR_KINDS - 1, car, 1) >= 0;
}

/* The steps the keys ask for: along the row, or about the grid. */
static s32 Moved(Interface *iface, WearSelect *r, SelectPace *pace) {
    s32 n = Entries(r), at = r->at[r->kind], to = at;
    int up, down, left, right;
    SelectLayout l;

    left = Pressed(iface, KEY_LEFT);
    right = Pressed(iface, KEY_RIGHT);
    up = r->grid > 0.0f && Pressed(iface, KEY_UP);
    down = r->grid > 0.0f && Pressed(iface, KEY_DOWN);
    if (pace->run >= 3 && pace->clock - pace->last < 50) {
        return 0;               /* (a held key at the keyboard's own repeat: Port_CarGrid.c) */
    }
    if (r->grid > 0.0f) {
        Port_SelectLayOut(n, &l);
        if (up) {
            to = at >= l.cols ? at - l.cols : (l.rows - 1) * l.cols + at;
        } else if (down) {
            to = at / l.cols < l.rows - 1 ? at + l.cols : at % l.cols;
        } else if (pace->pageWaiting != 0) {
            to = at + pace->pageWaiting * (l.shown > 1 ? l.shown - 1 : 1) * l.cols;
            to = to < 0 ? 0 : to;
        } else {
            to = (at + right - left + n) % n;
        }
        to = to >= n ? n - 1 : to;
    } else {
        s32 jump = n / 3 < JUMP ? n / 3 : JUMP;

        to = at + right - left;
        if (to == at) {
            to += pace->pageWaiting * (jump < 1 ? 1 : jump);
        }
    }
    pace->pageWaiting = 0;
    return to - at;
}

int Port_WearSelectInput(Interface *iface, f32 dt, SelectParts *p) {
    WearSelect *r = OpenOn(iface);
    SelectPace *pace;
    s32 step, n, to;

    if (r == NULL) {
        if (Port_CarGridOpen(iface) || !CanOpen(iface, p)) {
            return 0;
        }
        r = &s_open[iface->index];
        memset(r, 0, sizeof(*r));
        r->header = iface->header.h;
        r->car = p->current;
        r->kind = Next(PORT_WEAR_KINDS - 1, r->car, 1);
        for (n = 0; n < PORT_WEAR_KINDS; n++) {
            r->at[n] = r->was[n] = Port_WearAt(iface->player, n, r->car);
        }
        r->moved = r->refused = r->turned = 1000.0f;
        Title(iface, r);
        Retitle(r);
        if (Port_SelectHasInfo(iface)) {
            Port_SelectBackPrompt(iface, 1);
        }
        Port_SelectSound(iface, 4);
        Show(iface, r);
        return 1;
    }
    if (r->leaving > 0.0f) {    /* the screen goes on by itself; if it didn't, the cars are back */
        r->leaving += dt;
        if (iface->state == 2 && (r->leaving > 500.0f || GameSettings_GetCodeVariable(0xC9, iface->player) == 3)) {
            Close(iface, r);
        }
        return 0;
    }
    n = Entries(r);
    if (Port_SelectCar(iface, p) != r->car || iface->state != 2) {
        Close(iface, r);
        return 0;
    }
    if (r->at[r->kind] >= n) {
        r->at[r->kind] = 0;     /* (files taken away) */
    }
    r->age += dt;
    r->moved += dt;
    r->refused += dt;
    r->turned += dt;
    r->grid += r->grid > 0.0f ? dt : 0.0f;
    if (r->slide != 0.0f) {
        f32 go = dt / SLIDE * (1.0f + (r->slide < 0.0f ? -r->slide : r->slide));

        r->slide = r->slide > go ? r->slide - go : r->slide < -go ? r->slide + go : 0.0f;
    }
    pace = Port_SelectPace(iface);
    Port_SelectTick(pace, iface);
    if (Pressed(iface, KEY_A) || Pressed(iface, KEY_START)) {
        if (r->grid > 0.0f) {
            Port_SelectSound(iface, 4);
            r->grid = 0.0f;
        } else if (Port_WearLocked(r->kind, r->at[r->kind], NULL)) {
            Port_SelectSound(iface, 3);
            r->refused = 0.0f;
        } else {
            for (n = 0; n < PORT_WEAR_KINDS; n++) {
                if (r->at[n] != r->was[n]) {
                    Port_WearPick(iface->player, n, r->car, r->at[n]);
                }
                Port_WearTry(iface->player, n, r->car, -1);
            }
            r->leaving = 1.0f;
            return 0;           /* the screen's own A, now */
        }
    } else if (Pressed(iface, KEY_B)) {
        Port_SelectSound(iface, 3);
        if (r->grid > 0.0f) {
            r->at[r->kind] = r->from;
            r->grid = 0.0f;
        } else {
            Close(iface, r);
            Port_SelectReleased(iface);
            return 1;
        }
    } else if (Port_SelectHasInfo(iface) && Pressed(iface, KEY_X)) {
        Port_SelectSound(iface, r->grid > 0.0f ? 3 : 4);
        if (r->grid > 0.0f) {
            r->at[r->kind] = r->from;
            r->grid = 0.0f;
        } else {
            r->from = r->at[r->kind];
            r->grid = 0.01f;
        }
    } else if (r->grid == 0.0f && Pressed(iface, KEY_UP) + Pressed(iface, KEY_DOWN) == 1 &&
               (to = Next(r->kind, r->car, Pressed(iface, KEY_DOWN) ? 1 : -1)) != r->kind) {
        if (pace->run < 3 || pace->clock - pace->last >= 50) {
            if (Port_WearLocked(r->kind, r->at[r->kind], NULL)) {
                r->at[r->kind] = r->was[r->kind];   /* (only looked at) */
            }
            r->kind = to;
            r->slide = 0.0f;
            r->turned = r->moved = 0.0f;
            r->refused = 1000.0f;
            Retitle(r);
            Port_SelectStepped(pace, iface);
            pace->settling = 0;
            Play(iface);
        }
    } else if ((step = Moved(iface, r, pace)) != 0) {
        r->at[r->kind] = ((r->at[r->kind] + step) % n + n) % n;
        r->slide = r->grid > 0.0f ? 0.0f : r->slide + (f32)step;
        r->moved = 0.0f;
        Port_SelectStepped(pace, iface);
        pace->settling = 0;     /* (no car to load) */
        Play(iface);
    }
    Port_SelectReleased(iface);
    Show(iface, r);
    return 1;
}

/* ---- drawing ------------------------------------------------------------------------ */

static const GXColor s_gold = { 236, 178, 36, 255 };

static u16 Picture(const SelectParts *p, const WearSelect *r, s32 i) {
    return i == 0 ? Port_SelectPicture(p, p->current) : Port_WearPicture(r->kind, i, 0xFFFF);
}

static void DrawRow(const Interface *iface, const SelectParts *p, const WearSelect *r, f32 in) {
    SelectSlot slot[2 * SELECT_SIDE + 1];
    s32 n = Entries(r), at = r->at[r->kind], side = Port_SelectSlots(iface, p, slot), k, pass;

    /* the middle one last, over the others */
    for (pass = 0; pass < 2; pass++) {
        for (k = -side - 1; k <= side + 1; k++) {
            f32 f = (f32)k + r->slide, t, w, light, alpha;
            s32 a = (s32)(f + 100.0f) - 100, b;
            const SelectSlot *u, *v;

            if ((f > -0.5f && f <= 0.5f) != pass || (n < 2 * side + 1 && (k < -(n - 1) / 2 || k > n / 2)) || f < (f32)-side - 0.99f ||
                f > (f32)side + 0.99f) {
                continue;
            }
            t = f - (f32)a;
            b = a + 1;
            a = a < -side ? -side : a > side ? side : a;
            b = b < -side ? -side : b > side ? side : b;
            u = &slot[a + side];
            v = &slot[b + side];
            w = u->w + (v->w - u->w) * t;
            light = 1.0f - 0.3f * (f < 0.0f ? (f < -1.0f ? 1.0f : -f) : (f > 1.0f ? 1.0f : f));
            alpha = f < (f32)-side ? 1.0f + (f + side) : f > (f32)side ? 1.0f - (f - side) : 1.0f;
            {
                s32 i = ((at + k) % n + n) % n;

                Port_SelectWindow(&p->look, Picture(p, r, i), Port_WearLocked(r->kind, i, NULL), u->x + (v->x - u->x) * t, u->y + (v->y - u->y) * t,
                                  w * 1.2f, light, alpha * in, 0.0f);
            }
        }
    }
}

static void DrawGrid(const SelectParts *p, WearSelect *r) {
    SelectLayout l;
    s32 n = Entries(r), at = r->at[r->kind], i, row;
    f32 in = r->grid < 140.0f ? r->grid / 140.0f : 1.0f, grow = r->moved < 90.0f ? r->moved / 90.0f : 1.0f, pulse, cosine;

    Port_SelectLayOut(n, &l);
    row = at / l.cols;
    r->top = row < r->top ? row : row >= r->top + l.shown ? row - l.shown + 1 : r->top;
    r->top = r->top > l.rows - l.shown ? l.rows - l.shown : r->top;
    Port_SelectGround(&l, r->top, in);
    for (i = r->top * l.cols; i < n && i < (r->top + l.shown) * l.cols; i++) {
        if (i != at) {
            Port_SelectWindow(&p->look, Picture(p, r, i), Port_WearLocked(r->kind, i, NULL), l.x + (i % l.cols + 0.5f) * l.w, l.y + (i / l.cols - r->top + 0.5f) * l.h,
                              l.w * (0.8f + 0.2f * in), 0.85f, in, 0.0f);
        }
    }
    SinCos(&pulse, &cosine, r->moved * 0.36f);
    Port_SelectWindow(&p->look, Picture(p, r, at), Port_WearLocked(r->kind, at, NULL), l.x + (at % l.cols + 0.5f) * l.w, l.y + (at / l.cols - r->top + 0.5f) * l.h,
                      l.w * (1.0f + 0.3f * grow) * (0.8f + 0.2f * in), 1.0f, in, in * (0.25f + 0.55f * (0.5f + 0.5f * pulse)));
}

/* The kinds there are, at the left, over the car's numbers (in a half: beside the name): up and down go through them. */
static void DrawKinds(const Interface *iface, const SelectParts *p, const WearSelect *r, f32 in) {
    static const char *const names[PORT_WEAR_KINDS] = { "Rims", "Topper", "Flames", "Trail" };
    f32 y = 217.0f, step = 15.0f, grow = r->turned < 120.0f ? r->turned / 120.0f : 1.0f;
    s32 k, n = 0;

    for (k = 0; k < PORT_WEAR_KINDS; k++) {
        n += Offered(k, r->car);
    }
    if (n < 2) {
        return;
    }
    if (!Port_SelectWhole(iface)) {
        step = 13.0f;
        y = p->name->pos.v.y + (GETP(p->name->parent) != NULL ? GETP(p->name->parent)->pos.v.y : 0.0f) - 30.0f;
    }
    for (k = 0; k < PORT_WEAR_KINDS; k++) {
        GXColor c = Port_SelectGrey(0.62f, in * 0.8f);

        if (!Offered(k, r->car)) {
            continue;
        }
        if (k == r->kind) {
            c = s_gold;
            c.a = (u8)(255.0f * in);
        }
        Port_SelectText(p->name, names[k], 21.0f, y, k == r->kind ? 0.5f + 0.1f * grow : 0.5f, 0.0f, c);
        y += step;
    }
}

int Port_WearSelectDraw(Interface *iface) {
    WearSelect *r = OpenOn(iface);
    SelectParts p;
    const char *error;
    char line[96];
    f32 x, y, size, in, shake;
    s32 at;
    int price = 0, locked, half = !Port_SelectHasInfo(iface);

    if (r == NULL || !Port_SelectParts(iface, &p) || iface->state > 2) {
        return WEARSELECT_ALONE;     /* on its way out */
    }
    at = r->at[r->kind];
    in = r->age < 160.0f ? r->age / 160.0f : 1.0f;
    in *= r->leaving > 0.0f ? (r->leaving < 200.0f ? 1.0f - r->leaving / 200.0f : 0.0f) : 1.0f;
    locked = Port_WearLocked(r->kind, at, &price);
    error = Port_WearError(r->kind, at);
    snprintf(line, sizeof(line), "%d gears in the shop", price);
    /* a locked one's price shakes as A is pressed on it */
    shake = r->refused < 300.0f ? ((s32)(r->refused / 40.0f) % 2 ? 4.0f : -4.0f) : 0.0f;
    if (r->grid > 0.0f) {
        DrawGrid(&p, r);
        Port_SelectText(p.name, Port_WearName(r->kind, at), SCREEN_W / 2.0f, 370.0f, 0.75f, 0.5f, Port_SelectGrey(1.0f, 1.0f));
        if (locked) {
            Port_SelectText(p.name, line, SCREEN_W / 2.0f, 398.0f, 0.5f, 0.5f, s_gold);
        }
        return WEARSELECT_ALONE;
    }
    DrawRow(iface, &p, r, in);
    if (!half) {
        Port_SelectPages(iface, Entries(r));
        DrawKinds(iface, &p, r, in);
    }
    x = p.name->pos.v.x + (GETP(p.name->parent) != NULL ? GETP(p.name->parent)->pos.v.x : 0.0f);
    y = p.name->pos.v.y + (GETP(p.name->parent) != NULL ? GETP(p.name->parent)->pos.v.y : 0.0f);
    size = r->moved < 160.0f ? 1.1f - 0.1f * r->moved / 160.0f : 1.0f;
    Port_SelectText(p.name, Port_WearName(r->kind, at), x, y, size, 0.5f + 0.5f * GETP(p.name->def)->anchorX, Port_SelectGrey(1.0f, in));
    if (!locked && error == NULL) {
        return half || r->leaving > 0.0f ? WEARSELECT_STATS : WEARSELECT_STATS_AND_SKIN;
    }
    {
        static const GXColor red = { 255, 70, 50, 255 };

        Port_SelectText(p.name, locked ? line : error, x + shake, y + 24.0f, 0.5f, 0.5f + 0.5f * GETP(p.name->def)->anchorX, locked ? s_gold : red);
    }
    return WEARSELECT_STATS;
}
