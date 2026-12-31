/* Medal times of a level made in the editor (Port_LevelPlay.h). Port-only file.
 *
 *   "medals": {"gold": 36, "silver": 42, "bronze": 50, "won": 246, "line": 2}
 *
 * The seconds count from when the car is let go to when the level is won, and only while it can be driven: a cutscene
 * on the way costs nothing. won: the id of the world's variable that turns 1 as it is won; a level without one is
 * timed to the last moment the car was free before it ended. line: the id of the objective line (the intro box's)
 * that says the times, and the best one once there is one.
 *
 * Best times are kept for each save by the level's id, in the same file as the port's own levels' (records.jsonc). */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "World.h"
#include "Port_LevelPlay.h"
#include "Port_OwnLevels.h"
#include "jsonc.h"
#include "Port_Cutscene.h"

extern s32 g_iDeltaTimeMS;

static const char *const s_names[] = { "no medal", "bronze", "silver", "gold" };

static struct {
    int on;
    char id[64];
    s32 medal[4];                           /* ms, by OWN_BRONZE..; 0: none */
    const WorldVariable *won;
    WorldObjectiveInfo *line;               /* the intro box's, NULL: none */
    int state;
    s32 time;
    f32 from[3];                            /* where the car stood */
    int stood, freed;
} s;
enum { WAIT, RUN, STOPPED, OVER };

static struct {
    u32 slot[2];                            /* a table of one string, as the packs have them */
    char text[128];
} s_text, s_said;

typedef struct Record {
    char id[64];
    s32 best, stash;
} Record;
static Record *s_rec;
static int s_num, s_cap;

/* ---- the records ------------------------------------------------------------------------------- */

static Record *Of(const char *id, int add) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (SDL_strcmp(s_rec[i].id, id) == 0) {
            return &s_rec[i];
        }
    }
    if (!add || SDL_strlen(id) >= sizeof(s_rec[0].id)) {
        return NULL;
    }
    if (s_num == s_cap) {
        Record *r = SDL_realloc(s_rec, (size_t)(s_cap + 32) * sizeof(*r));

        if (r == NULL) {
            return NULL;
        }
        s_rec = r;
        s_cap += 32;
    }
    SDL_zero(s_rec[s_num]);
    SDL_strlcpy(s_rec[s_num].id, id, sizeof(s_rec[0].id));
    return &s_rec[s_num++];
}

static int MedalFor(s32 ms) {
    int m;

    for (m = OWN_GOLD; m > OWN_NO_MEDAL; m--) {
        if (s.medal[m] > 0 && ms <= s.medal[m]) {
            return m;
        }
    }
    return OWN_NO_MEDAL;
}

void Port_MedalsNew(void) {
    int i;

    for (i = 0; i < s_num; i++) {
        s_rec[i].best = 0;
    }
}

void Port_MedalsRead(const JsonNode *ofSave) {
    const JsonNode *x;

    Port_MedalsNew();
    for (x = ofSave != NULL && ofSave->type == JSON_OBJECT ? ofSave->child : NULL; x != NULL; x = x->next) {
        Record *r = x->key != NULL && SDL_strncmp(x->key, "uid://", 6) == 0 ? Of(x->key, 1) : NULL;

        if (r != NULL) {
            r->best = (s32)SDL_clamp(Json_GetInt(x, "ms", 0), 0, 36000000);
        }
    }
}

int Port_MedalsAny(void) {
    int i, any = 0;

    for (i = 0; i < s_num; i++) {
        any |= s_rec[i].best > 0;
    }
    return any;
}

void Port_MedalsWrite(JsonNode *ofSave) {
    int i;

    for (i = 0; i < s_num; i++) {
        JsonNode *l;

        Json_RemoveMember(ofSave, s_rec[i].id);
        if (s_rec[i].best > 0 && (l = Json_ObjectMember(ofSave, s_rec[i].id)) != NULL) {
            Json_Append(l, Json_NewInt(s_rec[i].best), "ms");
        }
    }
}

void Port_MedalsStash(int restore) {
    int i;

    for (i = 0; i < s_num; i++) {
        if (restore) {
            s_rec[i].best = s_rec[i].stash;
        } else {
            s_rec[i].stash = s_rec[i].best;
        }
    }
}

/* ---- what is said -------------------------------------------------------------------------------- */

static void Line(void) {
    const Record *r = Of(s.id, 0);
    char a[16], b[16], c[16];
    int m;

    if (s.line == NULL) {
        return;
    }
    s_text.text[0] = 0;
    if (r != NULL && r->best > 0) {
        Port_OwnTimeText(r->best, a, sizeof(a));
        m = MedalFor(r->best);
        SDL_snprintf(s_text.text, sizeof(s_text.text), "Your best: %s", a);
        for (m++; m <= OWN_GOLD; m++) {
            if (s.medal[m] > 0) {
                Port_OwnTimeText(s.medal[m], b, sizeof(b));
                SDL_snprintf(s_text.text, sizeof(s_text.text), "Your best: %s   %c%s: %s", a, SDL_toupper(s_names[m][0]), s_names[m] + 1, b);
                break;
            }
        }
    } else {
        for (m = OWN_GOLD; m > OWN_NO_MEDAL; m--) {
            if (s.medal[m] > 0) {
                Port_OwnTimeText(s.medal[m], c, sizeof(c));
                SDL_snprintf(s_text.text + SDL_strlen(s_text.text), sizeof(s_text.text) - SDL_strlen(s_text.text), "%s%c%s %s",
                             s_text.text[0] ? "  " : "", SDL_toupper(s_names[m][0]), s_names[m] + 1, c);
            }
        }
    }
    s_text.slot[0] = HND(s_text.text);
    s_said.slot[0] = HND(s_said.text);
    SETP(s.line->text, (void *)s_text.slot);
    SETP(s.line->doneText, (void *)s_said.slot);
}

/* ---- the run --------------------------------------------------------------------------------------- */

void Port_MedalsRestart(void) {
    s.state = WAIT;
    s.time = 0;
    s.stood = s.freed = 0;
    s_said.text[0] = 0;
    if (s.on) {
        Line();
    }
}

static s32 Seconds(const JsonNode *m, const char *key) {
    double v = Json_GetNumber(m, key, 0.0);

    return v > 0.0 && v < 36000.0 ? (s32)(v * 1000.0 + 0.5) : 0;
}

void Port_MedalsSet(World *world, const JsonNode *doc, const char *id) {
    const JsonNode *m = Json_Get(doc, "medals");
    long long won = Json_GetInt(m, "won", -1), line = Json_GetInt(m, "line", -1);
    const u32 *slots;
    u32 i;

    SDL_zero(s);
    if (world == NULL || m == NULL || m->type != JSON_OBJECT || id == NULL) {
        return;
    }
    s.medal[OWN_GOLD] = Seconds(m, "gold");
    s.medal[OWN_SILVER] = Seconds(m, "silver");
    s.medal[OWN_BRONZE] = Seconds(m, "bronze");
    if (s.medal[OWN_GOLD] + s.medal[OWN_SILVER] + s.medal[OWN_BRONZE] == 0) {
        return;
    }
    s.on = 1;
    SDL_strlcpy(s.id, id, sizeof(s.id));
    slots = GETP(world->variables);
    for (i = 0; slots != NULL && i < world->numVariables; i++) {
        const WorldVariable *v = Port_HandleToPtr(slots[i]);

        if (v != NULL && v->id == won) {
            s.won = v;
        }
    }
    for (i = 0; GETP(world->objectives) != NULL && i < world->numObjectives; i++) {
        WorldObjectiveInfo *info = GETP(GETP(world->objectives)[i].info);

        if (info != NULL && info->id == line && line >= 0) {
            s.line = info;
        }
    }
    Port_MedalsRestart();
    Port_Log("level: medals: %s", s_text.text[0] ? s_text.text : "times to beat");
}

/* The run is won in the time it took. */
static void Won(void) {
    Record *r = Of(s.id, 1);
    int medal = MedalFor(s.time);
    CarA *car = Port_OwnPlayersCar();
    char time[16], best[16], text[96];
    s32 was = r != NULL ? r->best : 0;

    s.state = OVER;
    Port_OwnTimeText(s.time, time, sizeof(time));
    Port_OwnTimeText(was, best, sizeof(best));
    if (medal != OWN_NO_MEDAL) {
        SDL_snprintf(text, sizeof(text), "%c%s medal! %s", SDL_toupper(s_names[medal][0]), s_names[medal] + 1, time);
    } else {
        SDL_snprintf(text, sizeof(text), "Your time: %s", time);
    }
    if (was > 0) {
        SDL_snprintf(text + SDL_strlen(text), sizeof(text) - SDL_strlen(text), s.time < was ? "  New best!" : "  Best: %s", best);
    }
    SDL_strlcpy(s_said.text, text, sizeof(s_said.text));
    if (car != NULL) {
        SDL_snprintf(text, sizeof(text), medal ? "%s: %s" : "%s", time, s_names[medal]);
        Port_OwnSay(car, text);
    }
    Port_Log("level: won in %d ms (%s)", (int)s.time, s_names[medal]);
    Port_RouteRecordWon(s.time);
    if (r != NULL && (was == 0 || s.time < was)) {
        r->best = SDL_max(s.time, 1);
        GameSettings_PortNoteFound();       /* saved as an unlock is */
    }
}

void Port_MedalsHeartbeat(void) {
    CarA *car;
    const Player *player;
    int held;

    if (!s.on || (car = Port_OwnPlayersCar()) == NULL || (player = CARA_PLAYER(car)) == NULL) {
        return;
    }
    held = (player->flags & 1) != 0 || Port_CutsceneHolds();
    if (s.state == WAIT) {
        const f32 *p = &car->base.pos.x;
        f32 x = p[0] - s.from[0], z = p[2] - s.from[2];

        if (held || !s.stood) {             /* (where it is held, till it is let go) */
            SDL_memcpy(s.from, p, sizeof(s.from));
            s.stood = 1;
            s.freed |= held;
            return;
        }
        /* let go; a level that never held it: it drives off */
        if (!s.freed && x * x + z * z < 36.0f) {
            return;
        }
        s.state = RUN;
    }
    if (s.state == RUN && !held) {
        s.time += g_iDeltaTimeMS;
    }
    if (s.won != NULL) {
        if (s.state == RUN && s.won->value != 0.0f) {
            Won();
        } else if (s.state == OVER && s.won->value == 0.0f) {
            Port_MedalsRestart();           /* the level again */
        }
    }
}

void Port_MedalsLevelEnds(int won) {
    if (s.on && s.state == RUN) {
        if (won) {
            Won();
        } else {
            s.state = STOPPED;
        }
    }
}
