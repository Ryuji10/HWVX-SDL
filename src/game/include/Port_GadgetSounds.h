/* What the port's gadgets sound like: mixed from the sounds of the game's own gadgets, out of the player's copy
 * (Port_GadgetSounds.c). */
#ifndef PORT_GADGETSOUNDS_H
#define PORT_GADGETSOUNDS_H

#include "common.h"

struct JsonNode;

enum { PORT_MIX_PARTS = 8 };

typedef struct PortMixPart {
    int item, sound;                    /* which of the game's gadgets, and which of its samples */
    f32 speed, volume, at, start, length, fade, low, high;
    int back;
} PortMixPart;

typedef struct PortSoundMix {
    int num;
    PortMixPart part[PORT_MIX_PARTS];
} PortSoundMix;

/* A "mix" as a gadget's file has it; 0: none. Its samples are looked out for from then on. */
int Port_GadgetMixRead(const struct JsonNode *list, PortSoundMix *out);

/* A pack's samples (SFX records, 16 bits), before the game takes them (DataGamePackLoad.c). */
void Port_GadgetMixSeen(u32 type, u32 id, const void *sfx, u32 count);

/* Loads the packs of what is still missing, once. Not while a pack loads. */
void Port_GadgetMixFetch(void);

/* The mix as 16-bit samples (SDL_free), or NULL: something of it isn't there. */
s16 *Port_GadgetMix(const PortSoundMix *m, u32 *samples, u32 *rate);

#endif
