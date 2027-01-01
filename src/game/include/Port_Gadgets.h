/* Gadgets of the port's own (Port_Gadgets.c): a model made in Blender (.glb) and a small file that says what it
 * does, listed in the gadget select after the game's twelve. Port-only file. */
#ifndef PORT_GADGETS_H
#define PORT_GADGETS_H

#include "common.h"

struct ItemRecord;
struct WildCardSlot;
struct WildCardRack;

/* Port_ContentInit: reads gadgets/ of the save folder, extras/gadgets/ and those in the program (assets/gadgets),
 * and registers them as items. */
void Port_GadgetsInit(void);
/* They are never locked: a new game, a save loaded. */
void Port_GadgetsUnlock(void);
int Port_GadgetCount(void);
/* The nth's number among the items. */
u32 Port_GadgetItem(int n);
const char *Port_GadgetName(int n);
/* Its file's name, without what it ends with. */
const char *Port_GadgetKey(int n);

/* FileStreaming.c, DataGamePackLoad.c: a pack is about to be loaded; an item pack was loaded, is about to go. */
void Port_GadgetPackWanted(u32 type, u32 id);
void Port_GadgetPackLoaded(DataPack *pack, u32 type, u32 id);
void Port_GadgetPackReleased(DataPack *pack);
/* The PNG file behind an entry's picture link ("@gadget\\..."), or NULL. */
const void *Port_GadgetPicture(const char *link, size_t *size);

/* WildCard.c, AnimHandler.c. Is the item one of these? */
int Port_GadgetIs(const struct ItemRecord *item);
/* How much of the way out (WildCardSlot.scale) a slot's gadget comes a second; the game's own: 6. */
f32 Port_GadgetRise(const struct WildCardSlot *slot);
/* Where the slot's gadget aims at a target: the game's aim at a car's roof, where its own weapons burst; these
 * at its middle. */
void Port_GadgetAimAt(const struct WildCardSlot *slot, void *target, Vector4 *pos);
/* Seconds the slot's gadget takes to be put away, 0: it is just gone. */
f32 Port_GadgetStowTime(const struct WildCardSlot *slot);
/* A frame of the selected slot: its clip played, its parts placed at mtx (the rack's), what the clip sets off. */
void Port_GadgetHeartbeat(struct WildCardSlot *slot, Matrix4 *mtx, struct WildCardRack *rack);

#endif
