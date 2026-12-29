/* Hidden pickups and what finding them opens (Port_Collect.c): gears and keys put in the game's levels
 * from a list of the port's own, collectibles.jsonc, and the skins (Port_Skins.h) locked until they are
 * found. Without a list nothing is placed and nothing is locked. Port-only. */
#ifndef PORT_COLLECT_H
#define PORT_COLLECT_H

#include <stddef.h>

struct CarA;
struct ItemThing;

/* The folder of what is shipped beside the program, with its trailing slash (HWVX_EXTRAS_DIR, else
 * extras/ where the program is); SDL_free it. In it: skins/ (as the player's own skins folder) and
 * collectibles.jsonc. NULL without one. */
char *Port_ExtrasDir(void);

/* ---- what is locked ------------------------------------------------------- */

/* Skin "<Car>/<Skin>": 1 if it is locked, and how it is opened in hint ("Hidden in Challenge 4", "Gold
 * gears: 3 of 10"). */
int Port_CollectLocked(const char *skin, char *hint, size_t size);
/* Another number each time that could have changed. */
unsigned Port_CollectGeneration(void);

/* ---- the save ------------------------------------------------------------ */

/* The game's own save has no room for what was found, so it is in collected.jsonc in the preferences
 * folder, by the save's name. New: a new game, nothing found. Loaded, Saved:
 * the game loaded or wrote the save of that name. Stash: around an online session (0: put aside, 1:
 * back). All from GameSettings.c. */
void Port_CollectNew(void);
void Port_CollectLoaded(const char *save);
void Port_CollectSaved(const char *save);
void Port_CollectStash(int restore);

/* ---- a level --------------------------------------------------------------- */

/* A level's item packs are being loaded (State_ProgressionManager.c): this one's hidden pickups. */
void Port_CollectWorld(const char *itemPack);
/* Each frame of a level; its things are started over (a round, a retry). */
void Port_CollectHeartbeat(void);
void Port_CollectRestart(void);
/* CarA_ProcessItemPickup. Owns: it is one of them, not the level's. Refuses: a hidden one is for the player alone. Picked: it was taken. */
int Port_CollectOwns(const struct ItemThing *item);
int Port_CollectRefuses(const struct CarA *car, const struct ItemThing *item);
void Port_CollectPicked(struct CarA *car, const void *spawner);

/* ---- placing them ------------------------------------------------------------ */

/* The launcher's "Place collectibles" (graphics.cfg collectedit=on): in one-player levels, keys choose a
 * kind (0), put one where the car is (1) and take the nearest away (2); the list is written each time. */
void Port_CollectKey(int what);

#endif
