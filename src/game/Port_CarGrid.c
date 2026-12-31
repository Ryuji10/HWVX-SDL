/* Getting around the select screens faster (Port_CarGrid.h). Port-only file.
 *
 * The vehicle, item, world and challenge selects are one strip of windows
 * (Port_Carousel.c) that a press moves by one entry; with the 33 cars that is
 * up to 16 presses. This adds, without changing the strip itself:
 *
 * - The shoulder buttons (or triggers, Page Up / Page Down) move it JUMP
 *   entries at once: the press the strip knows, its steps multiplied.
 * - A held direction repeats faster the longer it is held, and the cars it
 *   passes on the way aren't loaded (each is a pack read from the disk).
 * - In the vehicle select, the four stats always show. The release has them
 *   behind the Info button.
 * - That button opens a grid of every car instead, drawn over the screen with
 *   the pack's own pictures, frames and padlocks. The strip stays the one
 *   choice there is: moving in the grid moves its variables, so A leaves the
 *   turntable at the car picked, padlocks and unlock hints work as they do,
 *   and B (or the button again) puts the strip back where it was.
 *
 * - Y puts the car in its next skin (Port_Skins.c), if it has any.
 * - A, once a car is picked, goes on to what it wears, its rims and more (Port_WearSelect.c), if there is any.
 *
 * The two-player vehicle selects have no Info button and half the screen each,
 * so they get the jump, the faster repeat and the skins only.
 *
 * How the strip is told apart: a constant variable of -1..1 (the way it is
 * sliding), and a selection record whose left/right steps change it together
 * with the variables numbering the windows' entries. */
#include "common.h"
#include "Interface.h"
#include "Gfx.h"
#include "Input.h"
#include "SoundSequence.h"
#include "Port_Content.h"
#include "Port_Online.h"
#include "Port_CarGrid.h"
#include "Port_SelectUi.h"
#include "Port_Shop.h"
#include "Port_WearSelect.h"
#include "Port_Skins.h"
#include "CarA.h"

extern VehicleInterfaceData g_vehicleInterfaceData[4];

#define NUM_IFACES 0x12
#define JUMP 5                  /* entries per shoulder press; a third of a short strip */
#define REPEAT_FIRST 250        /* ms between a held direction's steps (the release's) */
#define REPEAT_FAST 120         /* ... from its RUN_FAST'th step in a row */
#define RUN_FAST 3
#define RUN_GAP 330             /* ms: steps closer than this are one run */
#define SETTLE 180              /* ms without a step before the car is loaded */
#define PAGE_REPEAT 350         /* ms: a held shoulder button */

/* ---- the strip ----------------------------------------------------------- */

static int StripOf(const InterfaceHeader *h, SelectStrip *s) {
    const IfaceVarList *vl = h != NULL ? GETP(h->vars) : NULL;
    const IfaceObjectDef *objs = h != NULL ? GETP(h->objects) : NULL;
    u32 i, j;

    if (vl == NULL || objs == NULL) {
        return 0;
    }
    s->vars = GETP(vl->vars);
    for (i = 0; i < vl->count; i++) {
        if (s->vars[i].type == IFACE_VAR_CONST && s->vars[i].min == -1 && s->vars[i].max == 1) {
            break;
        }
    }
    if (i == vl->count) {
        return 0;
    }
    s->dirVar = i;
    for (i = 0; i < h->numObjects; i++) {
        const IfaceRecord *r = objs[i].active ? GETP(objs[i].record) : NULL;
        const IfaceStep *st;
        u32 other = vl->count;
        int slides = 0;

        if (r == NULL || r->next[2] == 0 || r->next[3] == 0) {
            continue;
        }
        st = GETP(r->steps);
        for (j = 0; j < r->numSteps; j++) {
            if (st[j].var == s->dirVar) {
                slides = 1;
            } else if (st[j].var < vl->count && st[j].val[3] != 0 && !st[j].set[3]) {
                other = st[j].var;
            }
        }
        if (slides && other < vl->count) {
            s->rec = r;
            s->min = s->vars[other].min;
            s->count = s->vars[other].max - s->vars[other].min + 1;
            return 1;
        }
    }
    return 0;
}

static int FindStrip(const Interface *iface, SelectStrip *s) {
    return StripOf(GETP(iface->header), s);
}

static s32 Wrap(s32 v, s32 min, s32 n) {
    return min + (((v - min) % n) + n) % n;
}

/* ---- held directions and the shoulder buttons ---------------------------- */

static SelectPace s_pace[NUM_IFACES];

SelectPace *Port_SelectPace(const Interface *iface) {
    SelectPace *p = &s_pace[iface->index < NUM_IFACES ? iface->index : 0];

    if (p->header != iface->header.h) {
        memset(p, 0, sizeof(*p));
        p->header = iface->header.h;
        p->clock = p->last = 10000;
        p->last = 0;
    }
    return p;
}

void Port_SelectTick(SelectPace *p, const Interface *iface) {
    extern s32 g_iDeltaTimeMS;
    s32 i, page = 0;

    p->clock += g_iDeltaTimeMS;
    if (iface->input != -2 && !iface->inputDisabled && !Port_OnlineMenuBlocked()) {
        if (iface->input >= 0) {
            page = Port_PadPage(iface->input);
        }
        for (i = 0; iface->input == -1 && i < 4 && page == 0; i++) {
            page = Port_PadPage(i);
        }
    }
    if (page != p->page) {
        p->page = (s8)page;
        p->pageWaiting = (s8)page;
        p->pageAt = p->clock + PAGE_REPEAT;
    } else if (page != 0 && p->clock >= p->pageAt) {
        p->pageWaiting = (s8)page;
        p->pageAt = p->clock + PAGE_REPEAT;
    }
}

/* A step was taken: the held keys' next repeat, sooner in a long run. */
void Port_SelectStepped(SelectPace *p, Interface *iface) {
    s32 i, j;

    p->run = p->clock - p->last < RUN_GAP ? p->run + 1 : 1;
    p->last = p->clock;
    p->settling = 1;
    if (p->run < RUN_FAST) {
        return;
    }
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            if (iface->dir[i][j].timer > REPEAT_FAST) {
                iface->dir[i][j].timer = REPEAT_FAST;
            }
        }
    }
}

s32 Port_SelectSteps(Interface *iface, s8 up, s8 down, s8 *left, s8 *right) {
    SelectStrip s;
    SelectPace *p;
    s32 steps = 1;

    if (!FindStrip(iface, &s)) {
        return 1;
    }
    p = Port_SelectPace(iface);
    Port_SelectTick(p, iface);
    if (GETP(iface->selected) == NULL || GETP(GETP(GETP(iface->selected)->def)->record)->numSteps == 0) {
        return 1;   /* sliding */
    }
    if (p->pageWaiting != 0 && !up && !down && !*left && !*right) {
        *left = p->pageWaiting < 0;
        *right = p->pageWaiting > 0;
        steps = s.count / 3 < JUMP ? s.count / 3 : JUMP;
        steps = steps < 1 ? 1 : steps;
        p->pageWaiting = 0;
    }
    if (*left || *right) {
        Port_SelectStepped(p, iface);
    }
    return steps;
}

s32 Port_SelectScale(const Interface *iface, u32 var, s32 steps) {
    const IfaceVar *v;

    if (steps == 1) {
        return 1;
    }
    v = &GETP(GETP(GETP(iface->header)->vars)->vars)[var];
    return v->min == -1 && v->max == 1 ? 1 : steps;
}

int Port_SelectScrolling(u32 index) {
    SelectPace *p;

    if (index >= NUM_IFACES || g_interfaces[index].count == 0) {
        return 0;
    }
    p = Port_SelectPace(&g_interfaces[index]);
    if (p->settling && (p->run >= RUN_FAST || Port_CarGridOpen(&g_interfaces[index])) && p->clock - p->last < SETTLE) {
        return 1;
    }
    p->settling = 0;
    return 0;
}

/* ---- the vehicle select's data ------------------------------------------- */

/* The button that shows the stats: X, doing nothing but step a variable. */
static const IfaceEvent *InfoEvent(const InterfaceHeader *h) {
    u32 i;

    for (i = 0; i < h->events.count; i++) {
        const IfaceEvent *e = &GETP(h->events.events)[i];

        if (e->type == 2 && GETP(e->def)->type == 0xC && GETP(e->def)->numMods == 1) {
            return e;
        }
    }
    return NULL;
}

int Port_SelectHasInfo(const Interface *iface) {
    return InfoEvent(GETP(iface->header)) != NULL;
}

static IfaceConditionList s_always = { 1, { 0 }, 0, { 0 } };    /* no conditions: shown */

/* What only shows while the info variable is 1: the stats. */
static void AlwaysShowStats(InterfaceHeader *h) {
    const IfaceEvent *e = InfoEvent(h);
    IfaceObjectDef *objs = GETP(h->objects);
    u32 i, var;

    if (e == NULL) {
        return;
    }
    var = GETP(GETP(e->def)->mods)[0].var;
    for (i = 0; i < h->numObjects; i++) {
        const IfaceConditionList *cl = GETP(objs[i].conditions);
        const IfaceCondition *c = cl != NULL && cl->type == 1 && cl->count == 1 ? GETP(cl->conds) : NULL;
        const IfaceVarValue *v = c != NULL && c->type == 1 ? GETP(c->data) : NULL;

        if (v != NULL && !v->isVar && v->value == var && c->value == 1) {
            SETP(objs[i].conditions, &s_always);
        }
    }
}

/* A text object's words: its own, or the first of its list's. */
static const char *FirstText(const IfaceObjectDef *d) {
    const IfaceText *t = d->type == IFACE_DEF_TEXT ? GETP(d->sub) : NULL;
    const IfaceStringList *l = t != NULL && t->listMode == 1 ? GETP(t->list) : NULL;

    if (l != NULL) {
        return l->count != 0 && GETP(l->texts)[0] != 0 ? SLOT_LOAD(const char *, PTR(GETP(l->texts)[0])) : NULL;
    }
    return t != NULL && GETP(t->strings) != NULL ? GETP(*GETP(t->strings)) : NULL;
}

/* "Info" in the prompts under a vehicle select, now the grid's. A prompt's
 * text is a list of two, at rest and as its button is pressed. The text and
 * its list are copies (one per screen: the fonts are the pack's), as other
 * screens may show the same. */
#define MAX_LABELS 16
static char s_gridLabel[] = "Grid";
static char s_backLabel[] = "Back";
static u32 s_labelSlots[2];
static u32 s_labelTexts[2];
static struct {
    IfaceText text;
    IfaceStringList list;
} s_labels[MAX_LABELS];
static u32 s_nextLabel;

static void RenameInfo(InterfaceHeader *prompts) {
    IfaceObjectDef *objs = GETP(prompts->objects);
    u32 i;

    for (i = 0; i < prompts->numObjects; i++) {
        const char *was = FirstText(&objs[i]);

        if (was != NULL && (strcmp(was, "Info") == 0 || strcmp(was, "INFO") == 0)) {
            IfaceText *t = &s_labels[s_nextLabel % MAX_LABELS].text;
            IfaceStringList *l = &s_labels[s_nextLabel++ % MAX_LABELS].list;

            s_labelSlots[0] = HND(s_gridLabel);
            s_labelTexts[0] = s_labelTexts[1] = HND(s_labelSlots);
            *t = *(IfaceText *)GETP(objs[i].sub);
            if (t->listMode == 1) {
                *l = *GETP(t->list);
                l->count = 2;
                SETP(l->texts, s_labelTexts);
                SETP(t->list, l);
            } else {
                SETP(t->strings, (void *)s_labelSlots);
            }
            SETP(objs[i].sub, t);
        }
    }
}

static InterfaceHeader *ChildOf(const IfaceObjectDef *d) {
    return (d->type == IFACE_DEF_CHILD || d->type == IFACE_DEF_CHILD_SYNC) && GETP(d->child) != NULL
               ? GETP(*GETP(d->child)) : NULL;
}

/* ---- the grid ------------------------------------------------------------ */

#define MAX_CELLS 512

static struct {
    u32 header;                 /* the vehicle select it is open on, 0: closed */
    u32 index;
    s32 from;                   /* the entry it was opened at */
    f32 age;                    /* ms since */
    f32 moved;                  /* ms since the last move */
    s32 top;                    /* first row shown */
} s_grid;

int Port_CarGridOpen(const Interface *iface) {
    return s_grid.header != 0 && s_grid.header == iface->header.h && s_grid.index == iface->index;
}

void Port_CarGridPatch(InterfaceHeader *h) {
    IfaceObjectDef *objs = GETP(h->objects);
    u32 i, j;

    if (h->id == 2) {
        AlwaysShowStats(h);
        Port_WearSelectReset(HND(h));
        if (s_grid.header == HND(h)) {
            s_grid.header = 0;  /* the screen is made anew */
        }
        return;
    }
    if (h->id != 8 || objs == NULL) {
        return;
    }
    /* the screen around a vehicle select, with its prompts */
    for (i = 0; i < h->numObjects; i++) {
        const InterfaceHeader *c = ChildOf(&objs[i]);

        if (c == NULL || c->id != 2 || InfoEvent(c) == NULL) {
            continue;
        }
        for (j = 0; j < h->numObjects; j++) {
            InterfaceHeader *p = ChildOf(&objs[j]);

            if (p != NULL && p->id == 0) {
                RenameInfo(p);
            }
        }
        return;
    }
}

static int TestsVar(const IfaceObjectDef *d, u32 var, s32 value) {
    const IfaceConditionList *cl = GETP(d->conditions);
    u32 i;

    for (i = 0; cl != NULL && cl->type == 1 && i < cl->count; i++) {
        const IfaceCondition *c = &GETP(cl->conds)[i];
        const IfaceVarValue *v = c->type == 1 ? GETP(c->data) : NULL;

        if (v != NULL && !v->isVar && v->value == var && c->value == value) {
            return 1;
        }
    }
    return 0;
}

static const IfaceCodeVar *LockCode(const IfaceObjectDef *d) {
    const IfaceConditionList *cl = GETP(d->conditions);
    u32 i;

    for (i = 0; cl != NULL && i < cl->count; i++) {
        const IfaceCondition *c = &GETP(cl->conds)[i];
        const IfaceCodeVar *cv = c->type == 2 ? GETP(c->data) : NULL;

        if (cv != NULL && GETP(cv->arg) != NULL && GETP(cv->arg)->isVar) {
            return cv;
        }
    }
    return NULL;
}

static int FirstScale(const IfaceObjectDef *d, f32 *w, f32 *h) {
    const IfaceObjAnim *a = GETP(d->anim);
    const f32 *k = a != NULL && a->scale.count != 0 ? GETP(a->scale.keys) : NULL;

    if (k == NULL || k[0] <= 0.0f || k[1] <= 0.0f) {
        return 0;
    }
    *w = k[0];
    *h = k[1];
    return 1;
}

static u8 BlendOf(const IfaceObjectDef *d) {
    return ((IfaceImageDef *)GETP(d->sub))->blendMode;
}

/* What the windows of a vehicle select look like, from its data: it needn't be up. */
int Port_SelectLookOf(const InterfaceHeader *h, SelectLook *look) {
    const IfaceObjectDef *objs = h != NULL ? GETP(h->objects) : NULL;
    f32 w, y, pw = 0.0f, ph = 0.0f, fw = 0.0f, fh = 0.0f;
    SelectStrip s;
    u32 i;

    memset(look, 0, sizeof(*look));
    look->frame = look->lock = look->plate = 0xFFFF;
    look->plateUV[2] = look->plateUV[3] = 1.0f;
    if (objs == NULL || h->id != 2 || !StripOf(h, &s)) {
        return 0;
    }
    for (i = 0; i < h->numObjects; i++) {
        const IfaceObjectDef *d = &objs[i];
        const IfaceImageDef *im = d->type == IFACE_DEF_IMAGE ? GETP(d->sub) : NULL;

        if (im == NULL || !FirstScale(d, &w, &y)) {
            continue;
        }
        if (!TestsVar(d, s.dirVar, 0)) {
            if (im->type == 0 && (GETP(d->conditions) == NULL || GETP(d->conditions)->count == 0) && look->plate == 0xFFFF && w < 300.0f && y < w / 2.0f) {
                look->plate = (u16)im->value;       /* the title's ground, the first */
                look->plateBlend = im->blendMode;
                look->plateW = w;
                look->plateH = y;
                if (GETP(d->anim)->uv.count != 0) {     /* a part of its texture: four corners, as InterfaceObject.uv has them */
                    const f32 *uv = GETP(GETP(d->anim)->uv.keys);

                    look->plateUV[0] = uv[0];
                    look->plateUV[1] = uv[1];
                    look->plateUV[2] = uv[6];
                    look->plateUV[3] = uv[7];
                }
            }
        } else if (im->type == 3) {
            if (GETP(im->anim)->fromVar && w > pw) {
                pw = w;
                ph = y;
                look->pictureBlend = im->blendMode;
            }
        } else if (im->type != 0) {
        } else if (LockCode(d) != NULL) {
            look->lock = (u16)im->value;
            look->lockBlend = im->blendMode;
        } else if (w > fw) {
            fw = w;
            fh = y;
            look->frame = (u16)im->value;
            look->frameBlend = im->blendMode;
        }
    }
    if (pw <= 0.0f || look->frame == 0xFFFF) {
        return 0;
    }
    look->frameW = fw / pw;
    look->frameH = fh / ph;
    return 1;
}

int Port_SelectParts(const Interface *iface, SelectParts *p) {
    f32 w, h, pw = 0.0f, ph = 0.0f;
    u32 i;

    memset(p, 0, sizeof(*p));
    p->player = iface->player;
    if (!FindStrip(iface, &p->s) || p->s.count > MAX_CELLS) {
        return 0;
    }
    for (i = 0; i < iface->count; i++) {
        const InterfaceObject *o = &GETP(iface->objects)[i];
        const IfaceObjectDef *d = GETP(o->def);

        if (d->type == IFACE_DEF_TEXT) {
            const IfaceText *t = GETP(d->sub);
            const IfaceStringList *l = t->listMode == 1 ? GETP(t->list) : NULL;

            if (l != NULL && l->fromVar && !t->paragraph && p->names == NULL) {
                p->names = l;
                p->name = o;
                p->current = iface->vars[l->var];
            } else if (l != NULL && l->fromVar && t->paragraph && p->hints == NULL) {
                p->hints = l;
            }
        }
    }
    for (i = 0; p->names != NULL && i < iface->count; i++) {
        const InterfaceObject *o = &GETP(iface->objects)[i];
        const IfaceObjectDef *d = GETP(o->def);
        const IfaceImageDef *im = d->type == IFACE_DEF_IMAGE ? GETP(d->sub) : NULL;

        if (im == NULL || !TestsVar(d, p->s.dirVar, 0) || !FirstScale(d, &w, &h)) {
            continue;
        }
        if (im->type == 3) {
            const IfaceTexAnim *ta = GETP(im->anim);

            if (ta->fromVar && ta->anim.numKeys > 0 && (p->picture == NULL || w > pw)) {   /* the middle one: the biggest */
                p->picture = o;
                p->pictures = ta;
                pw = w;
                ph = h;
                p->pictureShift = iface->vars[ta->var] - p->current;
            }
        } else if (LockCode(d) != NULL) {
            if (p->lock == NULL) {
                p->lock = o;
                p->lockCode = LockCode(d)->id;
            }
        } else if (p->frame == NULL || w > p->look.frameW) {
            p->frame = o;
            p->look.frameW = w;
            p->look.frameH = h;
        }
    }
    if (p->picture == NULL || p->frame == NULL) {
        return 0;
    }
    p->look.frameW /= pw;
    p->look.frameH /= ph;
    p->look.pictureBlend = BlendOf(GETP(p->picture->def));
    p->look.frameBlend = BlendOf(GETP(p->frame->def));
    p->look.frame = p->frame->texture;
    p->look.lock = p->lock != NULL ? p->lock->texture : 0xFFFF;
    p->look.lockBlend = p->lock != NULL ? BlendOf(GETP(p->lock->def)) : 0;
    return 1;
}

/* Each window has its own copy of the cars' pictures. */
static int SamePictures(const IfaceTexAnim *a, const IfaceTexAnim *b) {
    return a->anim.numKeys == b->anim.numKeys && a->anim.numKeys > 0 && GETP(a->anim.keys)[0] == GETP(b->anim.keys)[0];
}

int Port_SelectSlots(const Interface *iface, const SelectParts *p, SelectSlot *slot) {
    SelectSlot found[2 * SELECT_SIDE + 1];
    u32 have = 0, i;
    s32 side = 0, k;

    for (i = 0; i < iface->count; i++) {
        const InterfaceObject *o = &GETP(iface->objects)[i];
        const IfaceObjectDef *d = GETP(o->def);
        const IfaceImageDef *im = d->type == IFACE_DEF_IMAGE ? GETP(d->sub) : NULL;
        const IfaceTexAnim *ta = im != NULL && im->type == 3 ? GETP(im->anim) : NULL;
        f32 w, h;

        if (ta == NULL || !ta->fromVar || !SamePictures(ta, p->pictures) || !TestsVar(d, p->s.dirVar, 0) || !FirstScale(d, &w, &h)) {
            continue;
        }
        k = Wrap(iface->vars[ta->var] - p->pictureShift - p->current + p->s.count / 2, 0, p->s.count) - p->s.count / 2;
        if (k < -SELECT_SIDE || k > SELECT_SIDE) {
            continue;
        }
        k += SELECT_SIDE;
        found[k].x = o->pos.v.x - 0.5f * w * d->anchorX + (GETP(o->parent) != NULL ? GETP(o->parent)->pos.v.x : 0.0f);
        found[k].y = o->pos.v.y - 0.5f * h * d->anchorY + (GETP(o->parent) != NULL ? GETP(o->parent)->pos.v.y : 0.0f);
        found[k].w = w;
        have |= 1u << k;
    }
    while (side < SELECT_SIDE && (have >> (SELECT_SIDE + side + 1) & 1) && (have >> (SELECT_SIDE - side - 1) & 1)) {
        side++;
    }
    for (k = -side; k <= side; k++) {
        slot[k + side] = found[k + SELECT_SIDE];
    }
    return side;
}

/* The entries with a car: a registry's numbers include reserved ones. */
static s32 Cells(const SelectParts *p, s16 *cells, s32 *at) {
    s32 i, n = 0;

    *at = 0;
    for (i = p->s.min; i < p->s.min + p->s.count; i++) {
        if (Port_ContentReserved(PORT_CONTENT_CAR, (u32)i)) {
            continue;
        }
        if (i <= p->current) {
            *at = n;
        }
        cells[n++] = (s16)i;
    }
    return n;
}

#define STAT_TEXT 0.45f         /* the stats' words and numbers, as the screen's own */
#define GRID_TOP 97.0f          /* under the Vehicle Select title */
#define DARK_TOP 95.0f          /* the darker ground behind it */
#define GRID_BOTTOM 354.0f      /* over the name and the stats */
#define ROW_PITCH 0.6f          /* a cell's height to its width */
#define CELL_MIN 60.0f

/* The biggest cells that show every car; past CELL_MIN the rows scroll. */
void Port_SelectLayOut(s32 n, SelectLayout *l) {
    f32 wx, wy, room, high = GRID_BOTTOM - GRID_TOP;
    s32 c;

    Port_ViewWiden(&wx, &wy);
    wx = wx < 1.0f ? 1.0f : wx > 1.6f ? 1.6f : wx;
    room = 600.0f * wx;
    l->cols = (s32)(room / CELL_MIN);
    for (c = 4; c < l->cols; c++) {
        if ((f32)((n + c - 1) / c) * (room / c) * ROW_PITCH <= high) {
            l->cols = c;
        }
    }
    l->w = room / l->cols;
    l->h = l->w * ROW_PITCH;
    l->rows = (n + l->cols - 1) / l->cols;
    l->shown = (s32)(high / l->h);
    l->shown = l->shown > l->rows ? l->rows : l->shown;
    l->x = SCREEN_W / 2.0f - room / 2.0f;
    l->y = GRID_TOP + (high - l->shown * l->h) / 2.0f;
}

/* The strip to entry n: every variable a press right would step, by as many. */
static void GoTo(Interface *iface, const SelectParts *p, s32 n) {
    const IfaceStep *st = GETP(p->s.rec->steps);
    s32 delta = n - p->current;
    u32 i;

    for (i = 0; i < p->s.rec->numSteps; i++) {
        const IfaceVar *v = &p->s.vars[st[i].var];

        if (st[i].var != p->s.dirVar && !st[i].set[3]) {
            iface->vars[st[i].var] = Wrap(iface->vars[st[i].var] + delta * st[i].val[3], v->min, v->max - v->min + 1);
        }
    }
}

void Port_SelectSound(const Interface *iface, u8 type) {
    const InterfaceHeader *h = GETP(iface->header);
    u32 i;

    for (i = 0; i < h->events.count; i++) {
        const IfaceEvent *e = &GETP(h->events.events)[i];

        if (e->type == type && GETP(GETP(e->def)->sound) != NULL) {
            SoundSequence_Play((SoundSeqInfo *)GETP(GETP(e->def)->sound), NULL);
            return;
        }
    }
}

/* The prompt for B says where B leaves the screen for ("Main Menu" in the
 * adventure); while the grid is open it only closes that. Its text is the one
 * before the grid's in the prompts, a sibling of the vehicle select. */
static struct {
    PTR32(InterfaceObject) text; /* the Back prompt's, and what it said */
    u32 string;
    u16 len;
} s_back;

void Port_SelectBackPrompt(const Interface *iface, int open) {
    InterfaceObject *o = GETP(s_back.text);
    const Interface *parent;
    u32 i, j;

    if (!open) {
        if (o != NULL && o->string.h == HND(s_backLabel)) {
            o->string.h = s_back.string;
            o->textLen = o->textShown = s_back.len;
        }
        SETP(s_back.text, NULL);
        return;
    }
    if (!iface->isChild || iface->parent >= NUM_IFACES) {
        return;
    }
    parent = &g_interfaces[iface->parent];
    for (i = 0; i < parent->count; i++) {
        const InterfaceObject *c = &GETP(parent->objects)[i];
        const Interface *f = c->kind == IFACE_KIND_CHILD && (u32)c->child < NUM_IFACES ? &g_interfaces[c->child] : NULL;

        o = NULL;
        for (j = 0; f != NULL && f != iface && j < f->count; j++) {
            InterfaceObject *t = &GETP(f->objects)[j];

            if (t->kind != IFACE_KIND_TEXT || t->string.h == 0) {
                continue;
            }
            if (t->string.h == HND(s_gridLabel) && o != NULL) {
                SETP(s_back.text, o);
                s_back.string = o->string.h;
                s_back.len = o->textLen;
                SETP(o->string, s_backLabel);
                o->textLen = o->textShown = (u16)strlen(s_backLabel);
                return;
            }
            o = t;
        }
    }
}

static void Close(Interface *iface) {
    SelectPace *p = Port_SelectPace(iface);

    p->run = 0;                 /* its car now, not once it has settled */
    Port_SelectBackPrompt(iface, 0);
    s_grid.header = 0;
}

/* ---- the skins ----------------------------------------------------------- */

static struct {
    f32 age;                    /* ms since the last change */
} s_skin[NUM_IFACES];

/* The car a vehicle select is at, or -1: not one. */
int Port_SelectCar(const Interface *iface, SelectParts *p) {
    u32 i;

    for (i = 0; i < 4; i++) {
        if (g_vehicleInterfaceData[i].iface == iface->index && Port_SelectParts(iface, p)) {
            return p->current;
        }
    }
    return -1;
}

/* Y: the car's next skin (Port_Skins.c). */
static void SkinInput(Interface *iface, f32 dt) {
    SelectParts p;
    int car;

    if (iface->index >= NUM_IFACES) {
        return;
    }
    s_skin[iface->index].age += dt;
    if (GETP(iface->header)->id != 2) {
        return;
    }
    car = Port_SelectCar(iface, &p);
    Port_SkinLeave(iface->player, car);     /* a locked skin come to is forgotten on moving on */
    if (iface->state != 2 || car < 0 || Port_SkinCount(car) == 0 ||
        GameSettings_GetCodeVariable(0xC9, iface->player) == 3 || !InterfaceManager_KeyPress(iface, iface->input, KEY_Y)) {
        return;
    }
    Port_SkinNext(iface->player, car);
    s_skin[iface->index].age = 0.0f;
    if (GETP(GETP(iface->header)->moveSound) != NULL) {
        SoundSequence_Play((SoundSeqInfo *)GETP(GETP(iface->header)->moveSound), NULL);
    }
}

void Port_SelectReleased(Interface *iface) {
    s32 i, j;

    iface->locked = 0;
    for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++) {
            iface->dir[i][j].held = 0;
        }
    }
}

int Port_CarGridInput(Interface *iface, f32 dt) {
    static s16 cells[MAX_CELLS];
    SelectParts p;
    SelectPace *pace;
    SelectLayout l;
    s32 n, at, to, i;
    s8 up, down, left, right;

    if (Port_ShopOpen(iface)) {
        return Port_ShopInput(iface, dt);
    }
    if (Port_WearSelectInput(iface, dt, &p)) {
        if (Port_WearSelectOpen(iface) && Port_WearSelectSkins(iface)) {
            SkinInput(iface, dt);
        }
        return 1;
    }
    if (!Port_CarGridOpen(iface)) {
        SkinInput(iface, dt);
        if (GETP(iface->header)->id != 2 || iface->state != 2 || InfoEvent(GETP(iface->header)) == NULL ||
            GameSettings_GetCodeVariable(0xC9, iface->player) == 3 ||      /* chosen, waiting for the others */
            !InterfaceManager_KeyPress(iface, iface->input, KEY_X) || !Port_SelectParts(iface, &p)) {
            return 0;
        }
        memset(&s_grid, 0, sizeof(s_grid));
        s_grid.header = iface->header.h;
        s_grid.index = iface->index;
        s_grid.from = p.current;
        s_grid.moved = 1000.0f;
        Port_SelectSound(iface, 4);
        Port_SelectBackPrompt(iface, 1);
        return 1;
    }
    if (!Port_SelectParts(iface, &p)) {
        Close(iface);
        return 0;
    }
    s_grid.age += dt;
    s_grid.moved += dt;
    pace = Port_SelectPace(iface);
    Port_SelectTick(pace, iface);
    n = Cells(&p, cells, &at);
    Port_SelectLayOut(n, &l);
    to = at;
    if (InterfaceManager_KeyPress(iface, iface->input, KEY_A) || InterfaceManager_KeyPress(iface, iface->input, KEY_START)) {
        Port_SelectSound(iface, 4);
        Close(iface);
    } else if (InterfaceManager_KeyPress(iface, iface->input, KEY_B) || InterfaceManager_KeyPress(iface, iface->input, KEY_X)) {
        Port_SelectSound(iface, 3);
        GoTo(iface, &p, s_grid.from);
        Close(iface);
    } else {
        up = InterfaceManager_KeyPress(iface, iface->input, KEY_UP) != 0;
        down = InterfaceManager_KeyPress(iface, iface->input, KEY_DOWN) != 0;
        left = InterfaceManager_KeyPress(iface, iface->input, KEY_LEFT) != 0;
        right = InterfaceManager_KeyPress(iface, iface->input, KEY_RIGHT) != 0;
        if (pace->run >= RUN_FAST && pace->clock - pace->last < 50) {
            up = down = left = right = 0;   /* a held key at the keyboard's own repeat: 20 a second will do */
        }
        if (left) {
            to = at > 0 ? at - 1 : n - 1;
        } else if (right) {
            to = at < n - 1 ? at + 1 : 0;
        } else if (up) {
            to = at >= l.cols ? at - l.cols : (l.rows - 1) * l.cols + at;   /* round to the last row */
            to = to >= n ? n - 1 : to;
        } else if (down) {
            to = at / l.cols < l.rows - 1 ? at + l.cols : at % l.cols;
            to = to >= n ? n - 1 : to;
        } else if (pace->pageWaiting != 0) {    /* a screenful, or the first or last car */
            to = at + pace->pageWaiting * (l.shown > 1 ? l.shown - 1 : 1) * l.cols;
            to = to < 0 ? 0 : to >= n ? n - 1 : to;
            pace->pageWaiting = 0;
        }
        if (to != at) {
            GoTo(iface, &p, cells[to]);
            Port_SelectStepped(pace, iface);
            s_grid.moved = 0.0f;
            if (GETP(GETP(iface->header)->moveSound) != NULL) {
                SoundSequence_Play((SoundSeqInfo *)GETP(GETP(iface->header)->moveSound), NULL);
            }
        }
    }
    Port_SelectReleased(iface);
    for (i = 0; i < (s32)iface->count; i++) {   /* the padlock's and the hint's, for the new car */
        InterfaceManager_CheckConditions(iface, &GETP(iface->objects)[i]);
    }
    return 1;
}

/* The backdrop, the title and the bars stay; all that belongs to one car goes. */
int Port_CarGridHides(const Interface *iface, u32 i) {
    const IfaceObjectDef *d;
    const IfaceConditionList *cl;
    f32 w, h;

    d = GETP(GETP(iface->objects)[i].def);
    if (Port_ShopOpen(iface)) {
        /* all of it but the ground, the prompts and the bars over and under it */
        return d->type != IFACE_DEF_CHILD && d->type != IFACE_DEF_CHILD_SYNC && !(d->type == IFACE_DEF_IMAGE && FirstScale(d, &w, &h) && w >= 639.0f);
    }
    cl = GETP(d->conditions);
    if (cl == &s_always && d->role != 1) {
        return 1;               /* the stats' bars and numbers: DrawBar's, always */
    }
    if (Port_WearSelectOpen(iface) && Port_WearSelectRow(iface)) {    /* its row in place of the cars', the name in place of theirs */
        SelectStrip s;
        s32 k;

        for (k = -1; FindStrip(iface, &s) && k <= 1; k++) {
            if (TestsVar(d, s.dirVar, k)) {
                return 1;
            }
        }
        return d->type == IFACE_DEF_TEXT && ((IfaceText *)GETP(d->sub))->listMode == 1;
    }
    if (!Port_CarGridOpen(iface) && !Port_WearSelectOpen(iface)) {
        return 0;
    }
    if ((cl != NULL && (cl->count != 0 || cl == &s_always))) {
        return 1;
    }
    switch (d->type) {
    case IFACE_DEF_IMAGE:
        return ((IfaceImageDef *)GETP(d->sub))->type != 0;     /* not the platter (geometry) */
    case IFACE_DEF_TEXT:
        return ((IfaceText *)GETP(d->sub))->listMode == 1 || d->role != 1;
    case IFACE_DEF_CHILD:
    case IFACE_DEF_CHILD_SYNC:
        return 0;
    }
    return 1;
}

u16 Port_CarGridPicture(const Interface *iface, const InterfaceObject *o) {
    const IfaceObjectDef *d = GETP(o->def);
    const IfaceImageDef *im = d != NULL && d->type == IFACE_DEF_IMAGE ? GETP(d->sub) : NULL;
    const IfaceTexAnim *ta = im != NULL && im->type == 3 ? GETP(im->anim) : NULL;
    SelectParts p;

    if (GETP(iface->header)->id != 2 || ta == NULL || !ta->fromVar || o->texture == 0xFFFF || !Port_SelectParts(iface, &p) ||
        !SamePictures(ta, p.pictures)) {
        return o->texture;
    }
    return Port_SkinPicture(iface->player, Wrap(iface->vars[ta->var] - p.pictureShift, p.s.min, p.s.count), o->texture);
}

/* ---- drawing ------------------------------------------------------------- */

GXColor Port_SelectGrey(f32 level, f32 alpha) {
    GXColor c;

    level = level < 0.0f ? 0.0f : level > 1.0f ? 1.0f : level;
    alpha = alpha < 0.0f ? 0.0f : alpha > 1.0f ? 1.0f : alpha;
    c.r = c.g = c.b = (u8)(255.0f * level);
    c.a = (u8)(255.0f * alpha);
    return c;
}

/* tex 0xFFFF: a plain colour. The packs' pictures are stored bottom up. */
static GDLRect *AddQuad(f32 x, f32 y, f32 w, f32 h, u16 tex, u8 blend, GXColor c) {
    GDLRect *r = Gfx_Add2DRectangle();
    s32 i;

    r->tex = tex;
    r->blendMode = blend;
    for (i = 0; i < 4; i++) {
        r->v[i].x = i == 1 || i == 2 ? x + w : x;
        r->v[i].y = i >= 2 ? y + h : y;
        r->v[i].z = 0.0f;
        r->v[i].s = i == 1 || i == 2 ? 1.0f : 0.0f;
        r->v[i].t = i >= 2 ? 0.0f : 1.0f;
        r->v[i].color = c;
    }
    return r;
}

void Port_SelectQuad(f32 x, f32 y, f32 w, f32 h, u16 tex, u8 blend, GXColor c) {
    AddQuad(x, y, w, h, tex, blend, c);
}

void Port_SelectPlate(const SelectLook *look, f32 x, f32 y, GXColor c) {
    const f32 *uv = look->plateUV;
    GDLRect *r;
    s32 i;

    if (look->plate == 0xFFFF) {
        return;
    }
    r = AddQuad(x - look->plateW / 2.0f, y - look->plateH / 2.0f, look->plateW, look->plateH, look->plate, look->plateBlend, c);
    for (i = 0; i < 4; i++) {
        r->v[i].s = i == 1 || i == 2 ? uv[2] : uv[0];
        r->v[i].t = i >= 2 ? uv[1] : uv[3];
    }
}

/* Text in the font of one of the screen's objects; anchor 0 left, 0.5 centre,
 * 1 right. The width it took. */
f32 Port_SelectText(const InterfaceObject *like, const char *s, f32 x, f32 y, f32 size, f32 anchor, GXColor c) {
    char line[128];
    f32 w, h, scale[4] = { size, size, 1.0f, 1.0f };
    u32 i;

    for (i = 0; s[i] != 0 && i < sizeof(line) - 1; i++) {
        line[i] = s[i] == '|' ? ' ' : s[i];     /* a hint's line break */
    }
    line[i] = 0;
    Gfx_FontManager_GetPrintRect(line, like->fontId, &w, &h, like->textSize.v.x);
    w *= size;
    Gfx_SetTextColor(c.r, c.g, c.b, c.a);
    Gfx_FontManager_PrintScale(line, like->fontId, scale, ((IfaceText *)GETP(like->data))->blend, x - w * anchor,
                               y - 0.5f * h * size, like->textSize.v.x);
    return w;
}

static const char *ListText(const IfaceStringList *l, s32 i) {
    const char *s;

    if (l == NULL || i < 0 || (u32)i >= l->count) {
        return "";
    }
    s = SLOT_LOAD(const char *, PTR(GETP(l->texts)[i]));
    return s != NULL ? s : "";
}

u16 Port_SelectPicture(const SelectParts *p, s32 entry) {
    s32 key = Wrap(entry + p->pictureShift, p->s.min, p->s.count);

    key = key >= p->pictures->anim.numKeys ? p->pictures->anim.numKeys - 1 : key;
    return Port_SkinPicture(p->player, entry, GETP(p->pictures->anim.keys)[key]);
}

int Port_SelectLocked(const SelectParts *p, s32 entry) {
    return p->lock != NULL && !GameSettings_GetCodeVariable(p->lockCode, (u32)entry);
}

void Port_SelectWindow(const SelectLook *look, u16 picture, int locked, f32 x, f32 y, f32 w, f32 light, f32 alpha, f32 glow) {
    f32 pw = w * (90.0f / 108.0f), ph = pw * (60.0f / 90.0f);  /* as the strip's outer windows are spaced */

    if (picture != 0xFFFF) {
        Port_SelectQuad(x - pw / 2.0f, y - ph / 2.0f, pw, ph, picture, look->pictureBlend, Port_SelectGrey(locked ? light * 0.6f : light, alpha));
    }
    if (locked && look->lock != 0xFFFF) {   /* small, in the corner: the car is what the grid is for */
        Port_SelectQuad(x - pw * 0.06f, y - ph * 0.16f, pw * 0.56f, ph * 0.66f, look->lock, look->lockBlend, Port_SelectGrey(light, alpha));
    }
    pw *= look->frameW;
    ph *= look->frameH;
    Port_SelectQuad(x - pw / 2.0f, y - ph / 2.0f, pw, ph, look->frame, look->frameBlend, Port_SelectGrey(light, alpha));
    if (glow > 0.0f) {
        Port_SelectQuad(x - pw / 2.0f, y - ph / 2.0f, pw, ph, look->frame, 2, Port_SelectGrey(glow, 1.0f));
    }
}

/* A stat's bar, 0 to 100, and its number; nothing while its car isn't loaded. */
#define BAR_W 92.0f
#define BAR_H 8.0f

static void DrawBar(const InterfaceObject *number, const SelectPace *pace, f32 x, f32 y, f32 alpha) {
    f32 v = pace->settling ? 0.0f : (f32)atoi(number->text);
    GXColor back = { 0, 6, 40, (u8)(190.0f * alpha) }, gold = { 236, 178, 36, (u8)(255.0f * alpha) };

    Port_SelectQuad(x - 1.0f, y - 1.0f, BAR_W + 2.0f, BAR_H + 2.0f, 0xFFFF, 5, back);
    if (v > 0.0f) {
        Port_SelectQuad(x, y, BAR_W * (v > 100.0f ? 100.0f : v) / 100.0f, BAR_H, 0xFFFF, 5, gold);
        Port_SelectText(number, number->text, x + BAR_W + 5.0f, y + BAR_H / 2.0f, STAT_TEXT, 0.0f, gold);
    }
}

/* The stats' numbers: text objects of roles 70-73, each after its label. */
static const InterfaceObject *Stat(const Interface *iface, u32 i) {
    const InterfaceObject *o = &GETP(iface->objects)[i];

    return i > 0 && o->role >= 70 && o->role <= 73 && o->kind == IFACE_KIND_TEXT && (o - 1)->kind == IFACE_KIND_TEXT &&
                   GETP((o - 1)->string) != NULL && GETP(GETP(o->def)->conditions) == &s_always ? o : NULL;
}

/* Beside the car, where the screen has them. */
static void DrawStats(const Interface *iface) {
    u32 i;

    if (iface->state != 2) {
        return;
    }
    for (i = 0; i < iface->count; i++) {
        const InterfaceObject *o = Stat(iface, i);

        if (o != NULL) {
            DrawBar(o, Port_SelectPace(iface), (o - 1)->pos.v.x + 1.0f, o->pos.v.y + 2.0f, 1.0f);
        }
    }
}

/* In a row, under the grid. */
static void DrawStatsRow(const Interface *iface, f32 y, f32 alpha) {
    f32 x = 34.0f;
    u32 i;

    for (i = 0; i < iface->count; i++) {
        const InterfaceObject *o = Stat(iface, i);

        if (o != NULL) {
            Port_SelectText(o - 1, GETP((o - 1)->string), x, y - 6.0f, STAT_TEXT, 0.0f, Port_SelectGrey(1.0f, alpha));
            DrawBar(o, Port_SelectPace(iface), x, y + 3.0f, alpha);
            x += 148.0f;
        }
    }
}

void Port_SelectGround(const SelectLayout *l, s32 top, f32 in) {
    GXColor dark = { 0, 4, 28, 0 };
    f32 wx, wy;

    Port_ViewWiden(&wx, &wy);
    wx = wx < 1.0f ? 1.0f : wx;
    dark.a = (u8)(120.0f * in);
    Port_SelectQuad(SCREEN_W / 2.0f * (1.0f - wx), DARK_TOP, SCREEN_W * wx, 420.0f - DARK_TOP, 0xFFFF, 5, dark);
    if (l->rows > l->shown) {   /* where in the list the rows shown are */
        GXColor bar = { 236, 178, 36, (u8)(200.0f * in) };
        f32 high = l->shown * l->h - 8.0f, x = l->x + l->cols * l->w + 3.0f;

        Port_SelectQuad(x, l->y + 4.0f, 3.0f, high, 0xFFFF, 5, dark);
        Port_SelectQuad(x, l->y + 4.0f + high * top / l->rows, 3.0f, high * l->shown / l->rows, 0xFFFF, 5, bar);
    }
}

static void Cell(const SelectParts *p, s32 entry, f32 x, f32 y, f32 w, f32 light, f32 alpha, f32 glow) {
    Port_SelectWindow(&p->look, Port_SelectPicture(p, entry), Port_SelectLocked(p, entry), x, y, w, light, alpha, glow);
}

static void DrawGrid(Interface *iface) {
    static s16 cells[MAX_CELLS];
    SelectParts p;
    SelectLayout l;
    s32 n, at, i, row;
    f32 in, pulse, cosine;
    const char *hint;

    if (!Port_SelectParts(iface, &p)) {
        return;
    }
    n = Cells(&p, cells, &at);
    Port_SelectLayOut(n, &l);
    row = at / l.cols;
    if (row < s_grid.top) {
        s_grid.top = row;
    } else if (row >= s_grid.top + l.shown) {
        s_grid.top = row - l.shown + 1;
    }
    if (s_grid.top > l.rows - l.shown) {
        s_grid.top = l.rows - l.shown;
    }
    in = s_grid.age < 140.0f ? s_grid.age / 140.0f : 1.0f;
    SinCos(&pulse, &cosine, s_grid.moved * 0.36f);      /* degrees: a second a turn */
    pulse = 0.5f + 0.5f * pulse;
    Port_SelectGround(&l, s_grid.top, in);
    for (i = s_grid.top * l.cols; i < n && i < (s_grid.top + l.shown) * l.cols; i++) {
        if (i != at) {
            Cell(&p, cells[i], l.x + (i % l.cols + 0.5f) * l.w, l.y + (i / l.cols - s_grid.top + 0.5f) * l.h,
                 l.w * (0.8f + 0.2f * in), 0.8f, in, 0.0f);
        }
    }
    {   /* the cursor, over its neighbours */
        f32 grow = s_grid.moved < 90.0f ? s_grid.moved / 90.0f : 1.0f;

        Cell(&p, cells[at], l.x + (at % l.cols + 0.5f) * l.w, l.y + (at / l.cols - s_grid.top + 0.5f) * l.h,
             l.w * (1.0f + 0.3f * grow) * (0.8f + 0.2f * in), 1.0f, in, in * (0.25f + 0.55f * pulse));
    }
    Port_SelectText(p.name, ListText(p.names, cells[at]), SCREEN_W / 2.0f, 370.0f, 0.75f, 0.5f, Port_SelectGrey(1.0f, in));
    hint = p.lock != NULL && !GameSettings_GetCodeVariable(p.lockCode, (u32)cells[at]) ? ListText(p.hints, cells[at]) : "";
    if (hint[strspn(hint, " |")] != 0) {    /* locked: how to get it */
        GXColor gold = { 236, 178, 36, (u8)(255.0f * in) };

        Port_SelectText(p.name, hint, SCREEN_W / 2.0f, 398.0f, 0.5f, 0.5f, gold);
    } else {
        DrawStatsRow(iface, 396.0f, in);
    }
}

/* A whole screen's title, or NULL: a player's half has "First Player" there. */
static const InterfaceObject *WholeTitle(const Interface *iface) {
    u32 i;

    for (i = 0; i < iface->count; i++) {
        const InterfaceObject *o = &GETP(iface->objects)[i];
        const char *t = FirstText(GETP(o->def));

        if (t != NULL && strcmp(t, "Select") == 0 && o->kind == IFACE_KIND_TEXT) {
            return o;
        }
    }
    return NULL;
}

int Port_SelectWhole(const Interface *iface) {
    return WholeTitle(iface) != NULL;
}

/* The shoulder buttons' names under the ends of the strip. */
void Port_SelectPages(const Interface *iface, s32 count) {
    static const GXColor gold = { 200, 150, 30, 255 };
    const InterfaceObject *like = WholeTitle(iface);
    char text[16];
    s32 steps;

    if (count < 6 || iface->state != 2 || like == NULL) {
        return;
    }
    steps = count / 3 < JUMP ? count / 3 : JUMP;
    snprintf(text, sizeof(text), "%s -%d", Port_PadPageName(iface->input, 0), (int)steps);
    Port_SelectText(like, text, 20.0f, 172.0f, 0.5f, 0.0f, gold);
    snprintf(text, sizeof(text), "%s +%d", Port_PadPageName(iface->input, 1), (int)steps);
    Port_SelectText(like, text, 620.0f, 172.0f, 0.5f, 1.0f, gold);
}

#define CAP_H 14.0f             /* a button's cap, and what is on it */
#define CAP_TEXT 0.42f

/* Under the car's name, if it has skins: Y's, and the one it wears. */
static void DrawSkin(const Interface *iface) {
    SelectParts p;
    int car = iface->state == 2 && GETP(iface->header)->id == 2 ? Port_SelectCar(iface, &p) : -1;
    int half = InfoEvent(GETP(iface->header)) == NULL;     /* two players: half a screen, no room for all of it */
    static const char label[] = "Skin: ";
    GXColor gold = { 236, 178, 36, 255 }, cap = { 240, 240, 240, 255 }, ink = { 8, 8, 20, 255 };
    GXColor red = { 255, 70, 50, 255 };
    GXColor grey = { 150, 156, 176, 255 };
    const char *name, *key, *error, *hint;
    char wears[64];
    f32 kw, lw, w, h, x, y, size = 0.5f, bump;

    if (car < 0 || Port_SkinCount(car) == 0 || Port_SelectPace(iface)->settling) {
        return;
    }
    name = Port_SkinName(iface->player, car);
    key = Port_PadYName(iface->input);
    error = Port_SkinError(iface->player, car);
    hint = Port_SkinHint(iface->player, car);
    snprintf(wears, sizeof(wears), "%.24s%s%s", name != NULL ? name : "Original", error != NULL && !half ? ": " : "",
             hint != NULL ? " (locked)" : error != NULL && !half ? error : "");
    Gfx_FontManager_GetPrintRect((char *)key, p.name->fontId, &kw, &h, p.name->textSize.v.x);
    Gfx_FontManager_GetPrintRect((char *)label, p.name->fontId, &lw, &h, p.name->textSize.v.x);
    Gfx_FontManager_GetPrintRect(wears, p.name->fontId, &w, &h, p.name->textSize.v.x);
    kw = kw * CAP_TEXT + 9.0f;
    lw *= size;
    x = p.name->pos.v.x - (kw + 7.0f + lw + w * size) * (0.5f + 0.5f * GETP(p.name->def)->anchorX);
    y = p.name->pos.v.y + 24.0f;
    if (half) {                 /* beside "Select Vehicle", in this player's half */
        lw = 0.0f;
        size = 0.42f;
        x = 12.0f;
        y -= 9.0f;
    }
    if (GETP(p.name->parent) != NULL) {
        x += GETP(p.name->parent)->pos.v.x;
        y += GETP(p.name->parent)->pos.v.y;
    }
    /* the button, as the prompts under the screen draw theirs: a key's cap */
    Port_SelectQuad(x + 1.5f, y - CAP_H / 2.0f, kw - 3.0f, CAP_H, 0xFFFF, 5, cap);
    Port_SelectQuad(x, y - CAP_H / 2.0f + 1.5f, 1.5f, CAP_H - 3.0f, 0xFFFF, 5, cap);
    Port_SelectQuad(x + kw - 1.5f, y - CAP_H / 2.0f + 1.5f, 1.5f, CAP_H - 3.0f, 0xFFFF, 5, cap);
    Port_SelectText(p.name, key, x + kw / 2.0f, y, CAP_TEXT, 0.5f, ink);
    x += kw + 7.0f;
    bump = s_skin[iface->index].age < 160.0f ? 1.18f - 0.18f * s_skin[iface->index].age / 160.0f : 1.0f;
    if (!half) {
        Port_SelectText(p.name, label, x, y, size, 0.0f, gold);
    }
    Port_SelectText(p.name, wears, x + lw, y, size * bump, 0.0f, error != NULL ? red : hint != NULL ? grey : Port_SelectGrey(1.0f, 1.0f));
    /* how it is opened, under it; where the car itself is locked the game's own hint has that place */
    if (hint != NULL && !half && (p.lock == NULL || GameSettings_GetCodeVariable(p.lockCode, (u32)car))) {
        Gfx_FontManager_GetPrintRect((char *)hint, p.name->fontId, &w, &h, p.name->textSize.v.x);
        x = p.name->pos.v.x - w * 0.42f * (0.5f + 0.5f * GETP(p.name->def)->anchorX);
        x += GETP(p.name->parent) != NULL ? GETP(p.name->parent)->pos.v.x : 0.0f;
        Port_SelectText(p.name, hint, x, y + 17.0f, 0.42f, 0.0f, gold);
    }
}

void Port_CarGridDraw(Interface *iface) {
    SelectStrip s;
    int with;

    if (Port_ShopOpen(iface)) {
        Port_ShopDraw(iface);
        return;
    }
    if (iface->hidden || GETP(iface->header) == NULL) {
        return;
    }
    if (Port_CarGridOpen(iface)) {
        DrawGrid(iface);
    } else if (Port_WearSelectOpen(iface)) {
        with = Port_WearSelectDraw(iface);
        if (with != WEARSELECT_ALONE) {
            DrawStats(iface);
        }
        if (with == WEARSELECT_STATS_AND_SKIN) {
            DrawSkin(iface);
        }
    } else {
        if (FindStrip(iface, &s)) {
            Port_SelectPages(iface, s.count);
        }
        DrawStats(iface);
        DrawSkin(iface);
    }
}
