/* Gold gears in the missions (Port_Shop.h). Port-only file.
 *
 * A car the player disables in a mission, alone and off line, leaves a few of the item archive's gold gears: items like
 * the level's own, thrown up where the car was, that bounce and come to rest by themselves (Item_Move). They belong to
 * no spawn point of the level's, so the mission's own counting never sees them. Touching one adds it to the save's
 * (Port_ShopEarn). They wait LIFE, blinking at the end; those still lying when the mission is won are the player's too,
 * as the last car down often ends it.
 *
 * Testing: HWVX_GEARS=all drops them in every mode a player is alone in; HWVX_GEARS=rain also has some fall ahead of
 * the car every few seconds. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "ItemThing.h"
#include "ThingManager.h"
#include "World.h"
#include "Port_Online.h"
#include "Port_Shop.h"

extern s32 g_iDeltaTimeMS;

enum { GOLD_GEAR = 23, MAX_GEARS_OUT = 48 };       /* in the item archive */
enum { LIFE = 45000, BLINK = 6000, DRAW = 400, DELAY = 120, SETTLED = 2000 };
#define REACH 20.0f             /* how near the car takes one */

static struct {
    int on;
    ItemRecord *record;
    struct Gear {
        QuadItem spawn;         /* what the thing calls its spawn point: how it is known as one of these */
        int out;                /* 1: in the level (or about to be) */
        s32 age;                /* ms; below 0: not there yet */
        Vector4 vel;
        f32 lift;               /* how far it has risen from where it came to rest */
    } gear[MAX_GEARS_OUT];
    int rain;
    s32 unsaved;                /* ms since the last one was taken; 0: all are in the save */
} s;

static struct Gear *GearOf(const void *spawner) {
    const u8 *p = spawner;

    return p >= (const u8 *)s.gear && p < (const u8 *)(s.gear + MAX_GEARS_OUT) ? &s.gear[(p - (const u8 *)s.gear) / sizeof(s.gear[0])] : NULL;
}

static void LetGo(struct Gear *g) {
    Thing *thing = (Thing *)GETP(g->spawn.thing);

    if (thing != NULL) {
        THING_VFN(thing, THING_V_RELEASE, void (*)(void *))(thing);
        SETP(g->spawn.thing, NULL);
    }
    g->out = 0;
}

static void Save(void) {
    if (s.unsaved > 0) {
        s.unsaved = 0;
        GameSettings_PortNoteFound();
    }
}

void Port_GearsWorld(const char *itemPack) {
    const char *test = SDL_getenv("HWVX_GEARS");
    s32 prog = 0, level = 0, slot;
    DataPack *pack;

    Save();
    SDL_zero(s);                /* (the last level's things went with it) */
    StateProgressionManager_GetProgressionID(&prog, &level);
    if ((prog != 0 && test == NULL) || level < 0 || Port_ShopPerCar() == 0 || Port_OnlineActive() || GameSettings_GetCodeVariable(0x198, 0) != 0 ||
        PlayerManager_PlayerHumanCount() > 1) {
        return;
    }
    slot = FileStreaming_LoadDataPack((void *)(itemPack != NULL ? itemPack : "HW_Items"), 2, GOLD_GEAR, 0);
    pack = slot >= 0 ? FileStreaming_InitializeDataPack((u32)slot, 2, 1) : NULL;
    s.record = pack != NULL ? (ItemRecord *)DataPack_GetScript(pack, GOLD_GEAR) : NULL;
    s.on = s.record != NULL;
    s.rain = test != NULL && SDL_strcmp(test, "rain") == 0;
    if (!s.on) {
        Port_Log("gears: the gold gear's pack did not load");
    }
}

void Port_GearsRestart(void) {
    int i;

    for (i = 0; s.on && i < MAX_GEARS_OUT; i++) {
        LetGo(&s.gear[i]);
    }
}

static void Drop(const Vector4 *pos, const Vector4 *vel) {
    int i, k, n = Port_ShopPerCar();

    for (i = k = 0; k < n && i < MAX_GEARS_OUT; i++) {
        struct Gear *g = &s.gear[i];
        f32 turn, much, sine, cosine;

        if (g->out) {
            continue;
        }
        SDL_zerop(g);
        turn = 360.0f * ((f32)k + 0.6f * SDL_randf()) / (f32)n;
        much = 9.0f + 7.0f * SDL_randf();
        SinCos(&sine, &cosine, turn);
        g->out = 1;
        g->age = -DELAY * (1 + k);
        g->spawn.id = GOLD_GEAR;
        SETP(g->spawn.record, s.record);
        g->spawn.pos = *pos;
        g->spawn.pos.y += 4.0f;
        g->spawn.pos.w = 1.0f;
        /* on along the car's way, a little */
        g->vel.x = cosine * much + 0.25f * vel->x;
        g->vel.z = sine * much + 0.25f * vel->z;
        g->vel.y = 34.0f + 10.0f * SDL_randf();
        k++;
    }
    Port_Log("gears: %d dropped at %.0f %.0f %.0f", k, (double)pos->x, (double)pos->y, (double)pos->z);
}

void Port_GearsDisabled(CarA *car, CarA *by) {
    if (s.on && by != NULL && GETP(by->base.player) != NULL && Player_IsHuman(GETP(by->base.player)) &&
        (GETP(car->base.player) == NULL || !Player_IsHuman(GETP(car->base.player)))) {
        Drop(&car->base.pos, &car->base.vel);
    }
}

static void Make(struct Gear *g) {
    ItemParams params __attribute__((aligned(16)));
    ItemThing *thing;

    SDL_zero(params);
    params.pos = g->spawn.pos;
    params.vel = g->vel;
    params.quat.w = 1.0f;
    params.drawDist = DRAW;
    SETP(params.record, s.record);
    thing = (ItemThing *)ThingManager_DARYL_CreateThing(THING_TYPE_ITEM, &params);
    if (thing == NULL) {
        g->age = -DELAY;        /* (no room for it now: in a moment) */
        return;
    }
    SETP(g->spawn.thing, thing);
    SETP(thing->spawner, &g->spawn);
    SETP(thing->base.trigger, &g->spawn);
    thing->pickupDelay = 500;
    thing->pickupRadiusSq = REACH * REACH;
    thing->base.vel = g->vel;
}

void Port_GearsHeartbeat(void) {
    int i;

    if (!s.on) {
        return;
    }
    if (s.unsaved > 0 && (s.unsaved += g_iDeltaTimeMS) > SETTLED) {
        Save();
    }
    if (s.rain && (s.rain += g_iDeltaTimeMS) > 4000) {
        Player *player = PlayerManager_GetHumanPlayerByIndex(0);
        Thing *car = player != NULL ? (Thing *)GETP(player->vehicle) : NULL;

        s.rain = 1;
        if (car != NULL) {
            Vector4 pos = car->pos;

            pos.x += 70.0f * car->axis[2].x;
            pos.z += 70.0f * car->axis[2].z;
            Drop(&pos, &car->vel);
        }
    }
    for (i = 0; i < MAX_GEARS_OUT; i++) {
        struct Gear *g = &s.gear[i];
        ItemThing *thing = GETP(g->spawn.thing);

        if (!g->out) {
            continue;
        }
        g->age += g_iDeltaTimeMS;
        if (thing == NULL) {
            if (g->age < 0) {
                continue;
            }
            if (g->age > 500) { /* the level took it away */
                g->out = 0;
                continue;
            }
            Make(g);
            continue;
        }
        if (g->age > LIFE || thing->base.pos.y < g->spawn.pos.y - 400.0f) {
            LetGo(g);
            continue;
        }
        thing->drawDist = g->age > LIFE - BLINK && g->age / 160 % 2 ? 0.01f : (f32)DRAW;
        if ((thing->base.flags & THING_FLAG_AT_REST) && g->lift < s.record->height) {   /* up, to where a level's own stand */
            f32 up = SDL_min(12.0f * (f32)g_iDeltaTimeMS / 1000.0f, s.record->height - g->lift);

            thing->base.pos.y += up;
            g->lift += up;
        }
    }
}

void Port_GearsLevelEnds(int won) {
    int i, n = 0;

    for (i = 0; s.on && i < MAX_GEARS_OUT; i++) {
        n += s.gear[i].out;
        if (won) {
            s.gear[i].out = 0;
        }
    }
    if (won && n > 0) {
        Port_ShopEarn(n);
        s.unsaved = 1;
        Port_Log("gears: %d still lying at the end, %d in all", n, Port_ShopGears());
    }
    Save();
}

int Port_GearsOwns(const ItemThing *item) {
    return s.on && GearOf(GETP(item->spawner)) != NULL;
}

int Port_GearsPicked(CarA *car, ItemThing *item) {
    static struct {
        u32 slot;               /* a table of one string, as the packs have them */
        char text[32];
    } line;
    struct Gear *g = GearOf(GETP(item->spawner));

    if (g == NULL || GETP(car->base.player) == NULL || !Player_IsHuman(GETP(car->base.player))) {
        return 0;
    }
    Port_ShopEarn(1);
    s.unsaved = 1;
    SDL_snprintf(line.text, sizeof(line.text), "Gold gears: %d", Port_ShopGears());
    line.slot = HND(line.text);
    car->pickupId = HND(&line);
    Item_Release(item);
    SETP(g->spawn.thing, NULL);
    g->out = 0;
    return 1;
}
