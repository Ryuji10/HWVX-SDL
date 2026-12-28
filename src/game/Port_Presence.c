/* What the player is doing, for their Discord status (Port_Presence.h).
 * Port-only file.
 *
 * Two lines: the mode and the track ("Drag Race: Bay Street"), and the car
 * ("Driving the Deora II"), or "In the menus". The names are the select
 * screens'. Which track it is comes from the progression, the script a mode
 * runs its levels from, and the level in it; the scripts are in the same order
 * on every release, and as the tracks are numbered (Port_ContentData.c), so a
 * mode's first track and the level give the number. Nothing about other
 * players but how many there are, and never an address. */
#include <SDL3/SDL.h>
#include "common.h"
#include "CarA.h"
#include "Port_Content.h"
#include "Port_Online.h"
#include "Port_TexPack.h"
#include "Port_Presence.h"
#include "../../port/discord.h"

enum { STATE_TITLE = 2, STATE_PLAY = 5 };

static const char *const s_worlds[] = {
    "Monument City", "Turbine Sands", "Crankshaft Bay", "Burnout Glacier", "Underworld",
};
static const char *const s_battles[] = {
    "Downtown", "Turbine City", "Warehouse District", "Combustion Caldera", "Sewer Pipe Arena", "Crankshaft Docks",
    "Treadwell Plaza", "Underworld Arena",
};
static const char *const s_drags[] = {
    "Downtown", "Desert", "Ghost Town", "Bay Street", "Underworld", "Glacier",
};

static const char *Name(const char *const *names, u32 count, s32 i) {
    return i >= 0 && (u32)i < count ? names[i] : NULL;
}

/* The name of a registered (a mod's) entry, or NULL. The '*' at the end of
 * some is the game font's trademark sign. */
static const char *ModName(int kind, s32 n, char *buf, size_t size) {
    const char *name = NULL, *suffix = NULL, *thumb = NULL;
    size_t len;

    if (n < 0 || Port_ContentLook(kind, (u32)n, &name, &suffix, &thumb) != 1 || name == NULL) {
        return NULL;
    }
    len = SDL_strlcpy(buf, name, size);
    len = SDL_min(len, size - 1);
    if (len > 0 && buf[len - 1] == '*') {
        buf[len - 1] = '\0';
    }
    return buf;
}

static void Where(char *out, size_t size) {
    extern s32 g_GameProgressionID;
    char buf[64];
    const char *mode, *track = NULL;
    s32 prog = 0, level = 0;

    StateProgressionManager_GetProgressionID(&prog, &level);
    track = ModName(PORT_CONTENT_TRACK, Port_ContentTrackOfLevel((u32)prog, (u32)level), buf, sizeof(buf));
    switch (prog) {
    case 0:
        mode = "Adventure";
        if (track == NULL && level >= 0) {
            /* three missions a world, two in the last */
            const char *world = Name(s_worlds, SDL_arraysize(s_worlds), level / 3);

            if (world != NULL) {
                SDL_snprintf(buf, sizeof(buf), "Mission %d, %s", (int)level + 1, world);
                track = buf;
            }
        }
        break;
    case 1:
        mode = "Challenge";
        if (track == NULL && level >= 0) {
            SDL_snprintf(out, size, "Challenge %d", (int)level + 1);
            return;
        }
        break;
    case 2:
    case 5:
        mode = "Drag Race";
        track = track != NULL ? track : Name(s_drags, SDL_arraysize(s_drags), level);
        break;
    case 3:
    case 7:
        mode = "Battle";
        track = track != NULL ? track : Name(s_battles, SDL_arraysize(s_battles), level);
        break;
    case 4:
        mode = "Joyride";
        track = track != NULL ? track : Name(s_worlds, SDL_arraysize(s_worlds), level);
        break;
    default:
        mode = "Racing";
        break;
    }
    SDL_snprintf(out, size, "%s%s%s", mode, track != NULL ? ": " : "", track != NULL ? track : "");
}

static void Car(char *out, size_t size) {
    char buf[64];
    const char *name = NULL;
    u32 i, players = PlayerManager_PlayerHumanCount();
    int n;

    for (i = 0; i < players && name == NULL; i++) {
        Player *p = PlayerManager_GetHumanPlayerByIndex((u8)i);

        if (p != NULL && !Port_OnlineIsRemote(p)) {
            s32 car = (s32)GameSettings_GetCodeVariable(0xCB, p->port);

            name = ModName(PORT_CONTENT_CAR, car, buf, sizeof(buf));
            name = name != NULL ? name : Port_TexPackCarName(car);
        }
    }
    n = SDL_snprintf(out, size, "%s%s", name != NULL ? "Driving the " : "Driving", name != NULL ? name : "");
    if (players > 1 && n > 0 && (size_t)n < size) {
        SDL_snprintf(out + n, size - (size_t)n, " (%u players%s)", (unsigned)players,
                     Port_OnlineActive() ? " online" : "");
    }
}

void Port_PresenceFrame(void) {
    static u64 next;
    char where[PORT_DISCORD_TEXT], car[PORT_DISCORD_TEXT];
    s32 state;

    if (!Port_DiscordOn() || SDL_GetTicks() < next) {
        return;
    }
    next = SDL_GetTicks() + 1000;
    state = StateManager_CurrState();
    if (state == STATE_PLAY && GameSettings_GetCodeVariable(0x198, 0) == 0) {
        Where(where, sizeof(where));
        Car(car, sizeof(car));
        Port_DiscordStatus(where, car);
    } else if (state == STATE_TITLE) {
        Port_DiscordStatus("In the menus", "");
    }
    /* loading, a briefing, a movie: what it was */
}
