/* The shop: gold gears, which the cars a player disables in a mission leave behind (Port_Gears.c), and what they buy.
 * Port_Shop.c keeps the list of wares, the gears and what was bought; Port_ShopScreen.c is the screen in the One Player
 * menu. Without a list nothing is for sale and nothing is locked. Port-only. */
#ifndef PORT_SHOP_H
#define PORT_SHOP_H

#include "common.h"

struct CarA;
struct ItemThing;

/* ---- the wares ---------------------------------------------------------------- */

enum { PORT_SHOP_RIM, PORT_SHOP_SKIN, PORT_SHOP_TOPPER, PORT_SHOP_NITRO, PORT_SHOP_KINDS };

/* 1: the shop sells it and this save hasn't bought it; price: in gold gears (or NULL). A rim, a topper, a nitro
 * look by its name, a skin as "<Car>/<Skin>". */
int Port_ShopLocked(int kind, const char *name, int *price);
/* The wares, the cheapest first: 0 .. Count - 1. */
int Port_ShopCount(void);
const char *Port_ShopWare(int i, int *kind, int *price, int *bought);
/* 1: it was bought; 0: too few gears, or it was already. */
int Port_ShopBuy(int i);
/* Another number each time what is locked could have changed. */
unsigned Port_ShopGeneration(void);

/* ---- the gears ------------------------------------------------------------------ */

int Port_ShopGears(void);
void Port_ShopEarn(int gears);
/* How many a disabled car leaves. */
int Port_ShopPerCar(void);

/* The game has no room for any of it in its save: it is in garage.jsonc in the preferences folder, by the save's name.
 * As Port_CollectNew and its kin (Port_Collect.h), from GameSettings.c. */
void Port_ShopNew(void);
void Port_ShopLoaded(const char *save);
void Port_ShopSaved(const char *save);
void Port_ShopStash(int restore);

/* ---- in a mission (Port_Gears.c) --------------------------------------------------- */

/* A level is loaded, starts over, goes on, ends. */
void Port_GearsWorld(const char *itemPack);
void Port_GearsRestart(void);
void Port_GearsHeartbeat(void);
void Port_GearsLevelEnds(int won);
/* car is disabled, by what (a thing, with its player; or NULL). */
void Port_GearsDisabled(struct CarA *car, struct CarA *by);
/* CarA_ProcessItemPickup: it is one of them, and what comes of touching it (1: taken). */
int Port_GearsOwns(const struct ItemThing *item);
int Port_GearsPicked(struct CarA *car, struct ItemThing *item);

/* ---- the screen (Port_ShopScreen.c) --------------------------------------------------- */

struct Interface;
struct InterfaceHeader;

/* The screen is header, a menu screen with nothing on it but its ground and prompts; look: a vehicle select, for the
 * windows' frames; sound: what a row of the menu plays (a SoundSeqInfo). From Port_Menu.c. */
void Port_ShopScreenIs(const struct InterfaceHeader *header, const struct InterfaceHeader *look, void *sound);
int Port_ShopOpen(const struct Interface *iface);
int Port_ShopInput(struct Interface *iface, f32 dt);        /* 1: it had the input */
void Port_ShopDraw(struct Interface *iface);

#endif
