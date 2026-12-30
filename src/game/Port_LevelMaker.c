/* The level maker (Port_OwnLevels.h): in a free-roam world, with the launcher's Level maker on,
 * a panel at the side of the screen and six keys make challenges and battle arenas while driving.
 *
 *   F4  which level: those of this world, a new challenge, a new arena (Shift: back)
 *   F5  what to put down, or the next setting (Shift: back)
 *   F6  put it where the car is, facing its way; a setting up
 *   F7  take the nearest away; a setting down
 *   F8  its settings and back
 *   F9  drive the challenge, or stop
 *
 * Every change is saved at once, to levels/ in the save folder. Port-only file. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "Port_Content.h"
#include "Port_Online.h"
#include "Port_OwnLevels.h"

/* port/hud.c: a line of the panel, gone when it isn't said again */
void Port_PanelLine(int line, const char *text);

extern s32 g_iDeltaTimeMS;

enum { START, GATE, ITEM, POST };       /* what F6 puts down */
enum { S_NAME, S_TIME, S_GOLD, S_SILVER, S_BRONZE, S_SIZE, S_ORDER, S_HEALTH, S_AIR, S_STUNTS, S_AFTER, S_WAYS, S_DELETE, S_NUM };

static struct {
    int world;                  /* -1: not in one */
    OwnLevel *level;
    int fresh;                  /* not in level yet: a new OWN_CHALLENGE + 1, OWN_ARENA + 1 */
    int what, item, size;
    int page, row, sure;
    int keys, shift;            /* pressed, not yet seen to: a bit per key */
    int typing;
    char name[40];
    char note[96];              /* what was just done */
    s32 noteFor;
    int trying;                 /* the state last seen */
    int way;                    /* the opponents' way the car was at last + 1 */
    int flown;                  /* it left the ground since */
    int unsaved;                /* ways not written yet */
    int played;                 /* a level made here is being played: its world, else -1 */
} m = { .world = -1, .size = 22, .played = -1 };

/* The level being made, across the way to a battle in it and back. */
static char s_back[64];

OwnLevel *Port_LevelMakerLevel(void) {
    return m.world >= 0 ? m.level : NULL;
}

void Port_LevelMakerWorld(void) {
    int size = m.size, i;

    SDL_zero(m);
    m.size = size;
    m.world = m.played = -1;
    if (!Port_LevelMakerOn() || Port_OnlineActive() || GameSettings_GetCodeVariable(0x198, 0) != 0 || PlayerManager_PlayerHumanCount() > 1) {
        return;
    }
    m.world = Port_OwnWorldNow();
    if (m.world < 0 && Port_OwnLevelNow() != NULL) {
        m.played = Port_OwnLevelNow()->world;       /* F9 goes back to making it */
        return;
    }
    for (i = 0; m.world >= 0 && s_back[0] && i < Port_OwnLevelCount(); i++) {
        if (SDL_strcmp(Port_OwnLevelAt(i)->file, s_back) == 0 && Port_OwnLevelAt(i)->world == m.world) {
            m.level = Port_OwnLevelAt(i);
            m.item = Port_OwnItemNext(-1, m.level->kind);
        }
    }
    s_back[0] = 0;
}

void Port_LevelMakerKey(int key, int shift, int repeat) {
    if (m.played >= 0 && key == 5 && !repeat) {
        m.keys |= 1 << key;
    } else if (m.world >= 0 && key >= 0 && key < 6 && !m.typing && (!repeat || (m.page && m.row != S_NAME && m.row != S_DELETE && (key == 2 || key == 3)))) {
        m.keys |= 1 << key;
        m.shift = shift;
    }
}

int Port_LevelMakerTyping(void) {
    return m.typing;
}

void Port_LevelMakerType(const char *text, int key) {
    size_t n = SDL_strlen(m.name);

    if (!m.typing) {
        return;
    }
    if (key == 8 && n > 0) {
        m.name[n - 1] = 0;
    } else if (key == 13 || key == 27) {
        m.typing = key == 13 ? 2 : 0;   /* 2: done, seen to by the heartbeat */
    }
    for (; text != NULL && *text && n + 1 < 28; text++) {
        if ((*text >= '0' && *text <= '9') || (*text >= 'A' && *text <= 'Z') || (*text >= 'a' && *text <= 'z') ||
            SDL_strchr(" '-!.&", *text) != NULL) {
            m.name[n++] = *text;
            m.name[n] = 0;
        }
    }
}


void Port_StartNext(const char *what);      /* Port_Start.c */

static void Go(const char *mode, const char *world) {
    char what[160];

    SDL_strlcpy(s_back, m.level != NULL ? m.level->file : Port_OwnLevelNow()->file, sizeof(s_back));
    SDL_snprintf(what, sizeof(what), "race:mode=%s,world=%s,car=%d,item=%d%s", mode, world,
                 (int)SDL_max((s32)GameSettings_GetCodeVariable(0xCB, 1), 0), (int)SDL_max((s32)GameSettings_GetCodeVariable(0xCC, 1), 0),
                 SDL_strcmp(mode, "battle") == 0 ? ",opponents=3" : "");
    Port_Log("levels: the maker goes to %s", what);
    Port_StartNext(what);
}

static void Note(const char *fmt, ...) {
    va_list a;

    va_start(a, fmt);
    SDL_vsnprintf(m.note, sizeof(m.note), fmt, a);
    va_end(a);
    m.noteFor = 6000;
}

static void Save(void) {
    m.unsaved = 0;
    if (!Port_OwnLevelSave(m.level)) {
        Note("Not saved! See log.txt");
    }
}

/* ---- the level ------------------------------------------------------------------------------ */

static int Mine(const OwnLevel *l) {
    return l != NULL && l->world == m.world;
}

/* The level after (or before) the one shown, then a new challenge, a new arena, and round again. */
static void Other(int back) {
    OwnLevel *was = m.level;
    int n = Port_OwnLevelCount(), i, k, at = m.fresh ? n + m.fresh - 1 : -1;

    for (i = 0; i < n && m.level != NULL; i++) {
        if (Port_OwnLevelAt(i) == m.level) {
            at = i;
        }
    }
    if (at < 0 && back) {
        at = 0;
    }
    for (i = 1; i <= n + 2; i++) {
        k = ((at + (back ? -i : i)) % (n + 2) + (n + 2)) % (n + 2);
        if (k >= n || Mine(Port_OwnLevelAt(k))) {
            m.level = k < n ? Port_OwnLevelAt(k) : NULL;
            m.fresh = k < n ? 0 : k - n + 1;
            break;
        }
    }
    if (m.unsaved && was != NULL) {
        Port_OwnLevelSave(was);
    }
    m.unsaved = m.way = 0;
    m.page = m.row = m.sure = 0;
    m.what = START;
    m.item = Port_OwnItemNext(-1, m.level != NULL ? m.level->kind : m.fresh == OWN_ARENA + 1 ? OWN_ARENA : OWN_CHALLENGE);
}

static int Kind(void) {
    return m.level != NULL ? m.level->kind : m.fresh == OWN_ARENA + 1 ? OWN_ARENA : OWN_CHALLENGE;
}

static const char *WhatName(void) {
    if (m.what == ITEM) {
        return Port_OwnItemName(m.item);
    }
    return m.what == POST ? "edge post" : m.what == GATE ? "checkpoint" : "start";
}

static void NextWhat(int back) {
    int first = Port_OwnItemNext(-1, Kind()), n = Port_OwnItemCount(), k;

    if (m.what == ITEM) {           /* the pickups one by one, between the rest */
        if (!back) {
            k = Port_OwnItemNext(m.item, Kind());
            if (k > m.item) {
                m.item = k;
                return;
            }
            m.item = first;
        } else if (m.item != first) {
            for (k = first; Port_OwnItemNext(k, Kind()) != m.item; k = Port_OwnItemNext(k, Kind())) {
            }
            m.item = k;
            return;
        }
        m.what = back ? (Kind() == OWN_ARENA ? POST : GATE) : START;
        return;
    }
    if (m.what == START) {
        if (back) {                 /* the last pickup */
            for (k = first; Port_OwnItemNext(k, Kind()) > k && k < n; k = Port_OwnItemNext(k, Kind())) {
            }
            m.item = k;
            m.what = ITEM;
        } else {
            m.what = Kind() == OWN_ARENA ? POST : GATE;
        }
        return;
    }
    m.what = back ? START : ITEM;
    m.item = first;
}

static void Here(const CarA *car, OwnPoint *p) {
    const Vector4 *f = &car->base.axis[2];

    SDL_zerop(p);
    p->pos[0] = car->base.pos.x;
    p->pos[1] = car->base.pos.y;
    p->pos[2] = car->base.pos.z;
    p->turn = SDL_atan2f(f->x, f->z) * (180.0f / SDL_PI_F);
    p->turn += p->turn < 0.0f ? 360.0f : 0.0f;
    p->size = (f32)m.size;
    p->item = m.item;
    p->extra = m.what == ITEM ? 20 : 0;
}

static void PutDown(CarA *car) {
    OwnPoint p, *list;
    int *n, max;

    if (m.level == NULL) {
        if (m.fresh == 0) {
            Note("F4 first: a level, or a new one");
            return;
        }
        m.level = Port_OwnLevelNew(Kind(), m.world);
        m.fresh = 0;
        if (m.level == NULL) {
            Note("No more levels fit");
            return;
        }
    }
    Here(car, &p);
    if (m.what == START && m.level->kind == OWN_CHALLENGE) {
        m.level->start = p;
        m.level->hasStart = 1;
        Note("The start is here now");
        Save();
        return;
    }
    list = m.what == START ? m.level->starts : m.what == GATE ? m.level->gate : m.what == POST ? m.level->post : m.level->item;
    n = m.what == START ? &m.level->numStarts : m.what == GATE ? &m.level->numGates : m.what == POST ? &m.level->numPosts : &m.level->numItems;
    max = m.what == START ? OWN_MAX_STARTS : m.what == GATE ? OWN_MAX_GATES : m.what == POST ? OWN_MAX_POSTS : OWN_MAX_ITEMS;
    if (*n >= max) {
        Note("No more than %d of those", max);
        return;
    }
    list[(*n)++] = p;
    if (m.what == START) {
        Note(*n == 1 ? "Your start is here" : "Start %d is here", *n);
    } else {
        Note("%c%s %d is here", SDL_toupper(WhatName()[0]), WhatName() + 1, *n);
    }
    Save();
}

static f32 Away(const CarA *car, const OwnPoint *p) {
    f32 x = car->base.pos.x - p->pos[0], y = car->base.pos.y - p->pos[1], z = car->base.pos.z - p->pos[2];

    return x * x + y * y + z * z;
}

/* The nearest of all that is put down: which list (START..), which one; -1 when none is near. */
static int NearestThing(const CarA *car, int *at) {
    const OwnLevel *l = m.level;
    f32 best = 260.0f * 260.0f;
    int which = -1, i, k;

    for (k = START; l != NULL && k <= POST; k++) {
        const OwnPoint *p = k == START ? (l->kind == OWN_CHALLENGE ? &l->start : l->starts) : k == GATE ? l->gate : k == ITEM ? l->item : l->post;
        int n = k == START ? (l->kind == OWN_CHALLENGE ? l->hasStart : l->numStarts) : k == GATE ? l->numGates : k == ITEM ? l->numItems : l->numPosts;

        for (i = 0; i < n; i++) {
            if (Away(car, &p[i]) < best) {
                best = Away(car, &p[i]);
                which = k;
                *at = i;
            }
        }
    }
    return which;
}

static void TakeAway(CarA *car) {
    int at = 0, k = NearestThing(car, &at);
    OwnLevel *l = m.level;
    OwnPoint *p;
    int *n;

    if (k < 0) {
        Note("Nothing of this level is near");
        return;
    }
    if (k == START && l->kind == OWN_CHALLENGE) {
        l->hasStart = 0;
        Note("Took the start away");
    } else {
        p = k == START ? l->starts : k == GATE ? l->gate : k == ITEM ? l->item : l->post;
        n = k == START ? &l->numStarts : k == GATE ? &l->numGates : k == ITEM ? &l->numItems : &l->numPosts;
        Note("Took %s %d away", k == START ? "start" : k == GATE ? "checkpoint" : k == ITEM ? Port_OwnItemName(p[at].item) : "edge post", at + 1);
        SDL_memmove(&p[at], &p[at + 1], (size_t)(--*n - at) * sizeof(*p));
    }
    Save();
}

/* ---- where the opponents drive ----------------------------------------------------------------- */

/* While an arena is made, wherever the car goes a car can go: a way every so far, linked to the last. */
static void Follow(const CarA *car) {
    enum { NEAR = 20, APART = 42, LOST = 110 };
    OwnLevel *l = m.level;
    const f32 at[3] = { car->base.pos.x, car->base.pos.y, car->base.pos.z };
    f32 best = 1e18f, d;
    int i, near = -1, last = m.way - 1;

    if (l == NULL || l->kind != OWN_ARENA) {
        m.way = 0;
        return;
    }
    if (car->airTime > 0) {
        m.flown |= car->airTime > 400;
        return;
    }
    for (i = 0; i < l->numWays; i++) {
        f32 x = l->way[i][0] - at[0], y = l->way[i][1] - at[1], z = l->way[i][2] - at[2];

        if ((d = x * x + y * y * 4.0f + z * z) < best) {
            best = d;
            near = i;
        }
    }
    if (best > (f32)APART * APART) {
        if (l->numWays == OWN_MAX_WAYS) {
            return;
        }
        near = l->numWays++;
        SDL_memcpy(l->way[near], at, sizeof(at));
        best = 0.0f;
        m.unsaved = 1;
    }
    if (best > (f32)NEAR * NEAR || near == last) {
        return;
    }
    if (last >= 0 && last < l->numWays && l->numLinks < OWN_MAX_LINKS) {
        f32 x = l->way[last][0] - at[0], z = l->way[last][2] - at[2];

        for (i = 0; i < l->numLinks; i++) {
            s16 *k = l->link[i];

            if (k[0] == last && k[1] == near) {
                break;
            }
            if (k[0] == near && k[1] == last) {
                if (k[2] && !m.flown) {         /* it goes both ways after all */
                    k[2] = 0;
                    m.unsaved = 1;
                }
                break;
            }
        }
        if (i == l->numLinks && x * x + z * z < (f32)LOST * LOST) {
            l->link[i][0] = (s16)last;
            l->link[i][1] = (s16)near;
            l->link[i][2] = (s16)m.flown;       /* down a drop: not up again */
            l->numLinks++;
            m.unsaved = 1;
        }
    }
    m.way = near + 1;
    m.flown = 0;
}

/* ---- the settings ------------------------------------------------------------------------------ */

static int RowFits(int row) {
    if (row == S_DELETE) {
        return !m.level->shipped;
    }
    return row == S_NAME || (row == S_WAYS) == (Kind() == OWN_ARENA);
}

/* What it is locked behind: nothing, one of the game's challenges, one of the others. */
static void NextAfter(OwnLevel *l, int by) {
    int n = Port_OwnLevelCount(), i, at = 0, k;

    if (SDL_strncasecmp(l->after, "Challenge ", 10) == 0) {
        at = SDL_clamp(SDL_atoi(l->after + 10), 0, 18);
    } else if (l->after[0]) {
        for (i = 0; i < n; i++) {
            if (SDL_strcasecmp(Port_OwnLevelAt(i)->name, l->after) == 0) {
                at = 19 + i;
            }
        }
    }
    for (i = 0, k = at; i < n + 19; i++) {
        k = (k + by + n + 19) % (n + 19);
        if (k < 19 || (Port_OwnLevelAt(k - 19) != l && Port_OwnLevelAt(k - 19)->kind == OWN_CHALLENGE &&
                       SDL_strcasecmp(Port_OwnLevelAt(k - 19)->after, l->name) != 0)) {
            break;
        }
    }
    if (k == 0) {
        l->after[0] = 0;
    } else if (k < 19) {
        SDL_snprintf(l->after, sizeof(l->after), "Challenge %d", k);
    } else {
        SDL_strlcpy(l->after, Port_OwnLevelAt(k - 19)->name, sizeof(l->after));
    }
}

static void StepBy(s32 *ms, int by, s32 unit, s32 first) {
    *ms = *ms == 0 && by > 0 ? first : SDL_clamp(*ms / unit * unit + by * unit, 0, 1800000);
}

static void Change(CarA *car, int by) {
    OwnLevel *l = m.level;
    int at = 0;

    if (m.row != S_DELETE) {
        m.sure = 0;
    }
    switch (m.row) {
    case S_NAME:
        m.typing = 1;
        SDL_strlcpy(m.name, l->name, sizeof(m.name));
        return;
    case S_TIME:
        StepBy(&l->time, by, 5000, 60000);
        break;
    case S_GOLD:
    case S_SILVER:
    case S_BRONZE:
        StepBy(&l->medal[m.row == S_GOLD ? OWN_GOLD : m.row == S_SILVER ? OWN_SILVER : OWN_BRONZE], by, 1000, 30000 + 10000 * (m.row - S_GOLD));
        break;
    case S_SIZE:
        m.size = SDL_clamp(m.size + 2 * by, 8, 80);
        if (NearestThing(car, &at) == GATE) {
            l->gate[at].size = (f32)m.size;
        }
        break;
    case S_ORDER:
        l->anyOrder = !l->anyOrder;
        break;
    case S_HEALTH:
        l->health = SDL_clamp(l->health + 5 * by, 0, 100);
        break;
    case S_AIR:
        StepBy(&l->air, by, 1000, 5000);
        break;
    case S_STUNTS:
        l->stunts = SDL_clamp(l->stunts + 500 * by, 0, 99000);
        break;
    case S_AFTER:
        NextAfter(l, by);
        break;
    case S_WAYS:
        if (by > 0) {
            return;
        }
        l->numWays = l->numLinks = m.way = 0;
        Note("The rivals' ways are gone: drive them anew");
        break;
    case S_DELETE:
        if (by < 0 || !m.sure) {
            m.sure = by > 0;
            return;
        }
        Note("%s is gone", l->name);
        Port_OwnLevelDelete(l);
        m.level = NULL;
        m.page = m.sure = m.row = 0;
        return;
    }
    Save();
}

static void RowText(int row, char *out, size_t size) {
    static const char *const names[S_NUM] = { "Name", "Time limit", "Gold", "Silver", "Bronze", "Checkpoint size", "Checkpoints",
                                              "Keep health", "Air time", "Stunt points", "Locked until won", "Rivals' ways",
                                              "Delete this level" };
    const OwnLevel *l = m.level;
    char v[48] = "";
    s32 ms = row == S_TIME ? l->time : row == S_GOLD ? l->medal[OWN_GOLD] : row == S_SILVER ? l->medal[OWN_SILVER] :
             row == S_BRONZE ? l->medal[OWN_BRONZE] : row == S_AIR ? l->air : 0;

    switch (row) {
    case S_NAME:
        SDL_snprintf(v, sizeof(v), "%s%s", m.typing ? m.name : l->name, m.typing && SDL_GetTicks() % 800 < 400 ? "." : "");
        break;
    case S_TIME: case S_GOLD: case S_SILVER: case S_BRONZE: case S_AIR:
        if (ms > 0) {
            Port_OwnTimeText(ms, v, sizeof(v));
        } else {
            SDL_strlcpy(v, "none", sizeof(v));
        }
        break;
    case S_SIZE:
        SDL_snprintf(v, sizeof(v), "%d", m.size);
        break;
    case S_ORDER:
        SDL_strlcpy(v, l->anyOrder ? "any order" : "in order", sizeof(v));
        break;
    case S_HEALTH:
        SDL_snprintf(v, sizeof(v), l->health > 0 ? "%d percent" : "not asked for", l->health);
        break;
    case S_STUNTS:
        SDL_snprintf(v, sizeof(v), l->stunts > 0 ? "%d" : "not asked for", (int)l->stunts);
        break;
    case S_AFTER:
        SDL_strlcpy(v, l->after[0] ? l->after : "always open", sizeof(v));
        break;
    case S_WAYS:
        SDL_snprintf(v, sizeof(v), "%d (F7 forgets them)", l->numWays);
        break;
    case S_DELETE:
        SDL_strlcpy(v, m.sure ? "F6 again to delete, F7 no" : "", sizeof(v));
        break;
    }
    SDL_snprintf(out, size, "%s %s%s%s", row == m.row ? ">" : " ", names[row], v[0] ? ": " : "", v);
}

/* ---- the panel ------------------------------------------------------------------------------------- */

static void Panel(CarA *car) {
    const OwnLevel *l = m.level;
    char t[128], a[64];
    int n = 0, at = 0, k, i;

    if (Port_OwnTrying()) {
        SDL_snprintf(t, sizeof(t), "%s", l != NULL ? l->name : "");
        Port_PanelLine(n++, t);
        Port_OwnTryText(t, sizeof(t));
        Port_PanelLine(n++, t);
        Port_PanelLine(n++, "F9 back to making it");
        if (m.noteFor > 0) {
            Port_PanelLine(n++, m.note);
        }
        return;
    }
    if (l != NULL) {
        SDL_snprintf(t, sizeof(t), "LEVEL MAKER: %s (%s%s)", l->name, l->kind == OWN_ARENA ? "arena" : "challenge",
                     l->shipped ? ", came with the game" : "");
    } else {
        SDL_snprintf(t, sizeof(t), "LEVEL MAKER: %s", m.fresh == OWN_CHALLENGE + 1 ? "new challenge" : m.fresh == OWN_ARENA + 1 ? "new arena" : "press F4");
    }
    Port_PanelLine(n++, t);
    Port_PanelLine(n++, l != NULL ? "F4 another or a new one" : "F4 next: your levels here, new challenge, new arena");
    if (l == NULL && m.fresh == 0) {
        if (m.noteFor > 0) {
            Port_PanelLine(n, m.note);
        }
        return;
    }
    if (m.page) {
        Port_PanelLine(n++, m.typing ? "Type the name, Enter when done" : "F5 next setting  F6 up  F7 down  F8 back");
        for (i = 0; i < S_NUM; i++) {
            if (RowFits(i)) {
                RowText(i, t, sizeof(t));
                Port_PanelLine(n++, t);
            }
        }
    } else {
        SDL_snprintf(t, sizeof(t), "F5 put down: %s", WhatName());
        Port_PanelLine(n++, t);
        Port_PanelLine(n++, "F6 put it here");
        a[0] = 0;
        if ((k = NearestThing(car, &at)) >= 0) {
            SDL_snprintf(a, sizeof(a), ": %s %d", k == START ? "start" : k == GATE ? "checkpoint" : k == ITEM ? Port_OwnItemName(l->item[at].item) : "edge post", at + 1);
        }
        SDL_snprintf(t, sizeof(t), "F7 take away the nearest%s", a);
        Port_PanelLine(n++, t);
        Port_PanelLine(n++, "F8 settings");
        if (l != NULL && l->kind == OWN_CHALLENGE) {
            Port_PanelLine(n++, l->hasStart && l->numGates + l->numItems > 0 ? "F9 drive it" : "F9 drive it: needs a start and a checkpoint");
            SDL_snprintf(t, sizeof(t), "%d checkpoints  %d pickups", l->numGates, l->numItems);
            Port_PanelLine(n++, t);
        } else if (l != NULL) {
            SDL_snprintf(t, sizeof(t), "%d starts  %d pickups  %d edge posts", l->numStarts, l->numItems, l->numPosts);
            Port_PanelLine(n++, t);
            if (l->numStarts < 2) {
                Port_PanelLine(n++, "Needs 2 starts or more: yours first");
            } else if (l->numPosts > 0 && l->numPosts < 3) {
                Port_PanelLine(n++, "The edge needs 3 posts or more, in a ring");
            } else {
                Port_PanelLine(n++, "F9 fight in it (also in the Battle menu)");
            }
            SDL_snprintf(t, sizeof(t), "Rivals drive where you drive now: %d ways", l->numWays);
            Port_PanelLine(n++, t);
        }
    }
    if (m.noteFor > 0) {
        Port_PanelLine(n++, m.note);
    }
}

/* A drive ended: from the first that was won come the medals, when none are set. */
static void AfterDrive(void) {
    OwnLevel *l = m.level;
    int won = Port_OwnTryWon();
    char t[16];

    if (won <= 0 || l == NULL || l->medal[OWN_GOLD] > 0 || l->medal[OWN_SILVER] > 0 || l->medal[OWN_BRONZE] > 0) {
        return;
    }
    l->medal[OWN_GOLD] = (won * 21 / 20 + 999) / 1000 * 1000;
    l->medal[OWN_SILVER] = (won * 6 / 5 + 999) / 1000 * 1000;
    l->medal[OWN_BRONZE] = (won * 7 / 5 + 999) / 1000 * 1000;
    if (l->time == 0) {
        l->time = (won * 8 / 5 + 4999) / 5000 * 5000;
    }
    Port_OwnTimeText(l->medal[OWN_GOLD], t, sizeof(t));
    Note("Medals set from your drive: gold %s", t);
    Save();
}

/* A screen that waits for a button (the free roam's opening message) is up. */
static int ScreenUp(void) {
    u32 i;

    for (i = 0; i < IFACE_MAX; i++) {
        if (g_interfaces[i].count != 0 && g_interfaces[i].state != IFACE_ENDING && GETP(g_interfaces[i].header)->events.count > 0) {
            return 1;
        }
    }
    return 0;
}

void Port_LevelMakerHeartbeat(void) {
    CarA *car;
    int key, keys = m.keys, state;

    m.keys = 0;
    if (m.played >= 0) {
        if (keys & 1 << 5) {
            char world[8];

            SDL_snprintf(world, sizeof(world), "%d", m.played);
            Go("joyride", world);
            m.played = -1;
        } else {
            Port_PanelLine(0, "F9 back to making it");
        }
        return;
    }
    if (m.world < 0 || (car = Port_OwnPlayersCar()) == NULL || ScreenUp()) {
        return;
    }
    m.noteFor -= m.noteFor > 0 ? g_iDeltaTimeMS : 0;
    if (m.typing == 2) {
        m.typing = 0;
        if (m.level != NULL && m.name[0] && !Port_OwnLevelRename(m.level, m.name)) {
            Note("Not saved! See log.txt");
        }
    }
    state = Port_OwnTrying();
    if (state != m.trying) {
        if (state == 3) {
            AfterDrive();
        }
        m.trying = state;
    }
    for (key = 0; key < 6; key++) {
        if (!(keys & (1 << key)) || (state && key != 5)) {
            continue;
        }
        switch (key) {
        case 0:
            Other(m.shift);
            break;
        case 1:
            if (m.page) {
                do {
                    m.row = (m.row + (m.shift ? S_NUM - 1 : 1)) % S_NUM;
                } while (!RowFits(m.row));
                m.sure = 0;
            } else if (m.level != NULL || m.fresh) {
                NextWhat(m.shift);
            }
            break;
        case 2:
            if (m.page) {
                Change(car, 1);
            } else {
                PutDown(car);
            }
            break;
        case 3:
            if (m.page) {
                Change(car, -1);
            } else {
                TakeAway(car);
            }
            break;
        case 4:
            if (m.level != NULL) {
                m.page = !m.page;
                m.row = m.sure = 0;
            } else {
                Note("Put something down first");
            }
            break;
        case 5:
            if (state) {
                Port_OwnTryStop();
            } else if (m.level != NULL && m.level->kind == OWN_CHALLENGE) {
                if (!Port_OwnTryStart(m.level)) {
                    Note("It needs a start and a checkpoint or a goal");
                }
            } else if (m.level != NULL && m.level->numStarts >= 2) {
                char world[96];

                if (m.unsaved) {
                    Save();
                }
                SDL_snprintf(world, sizeof(world), "uid://own-level-%s", m.level->file);
                Go("battle", world);
                m.world = -1;
                return;
            } else if (m.level != NULL) {
                Note("It needs 2 starts or more");
            }
            break;
        }
    }
    if (!state && !m.page && (m.level == NULL || !m.level->shipped)) {      /* (one that came with the game: once it is changed) */
        Follow(car);
    }
    if (m.unsaved && m.level != NULL && (m.unsaved += g_iDeltaTimeMS) > 5000) {
        Save();
    }
    Panel(car);
}
