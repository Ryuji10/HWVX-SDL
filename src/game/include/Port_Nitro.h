/* The nitro's looks (Port_Nitro.c): the flames at the exhausts and the trails behind the wheels in other colours, with
 * other pictures. A look is a .jsonc file in a nitro folder; Port_Wear.h keeps the folder and which flames and which
 * trail each car has. Port-only. */
#ifndef PORT_NITRO_H
#define PORT_NITRO_H

#include "common.h"

struct CarA;

/* For Port_Wear.c: the folder's README; the files changed; a look's picture for the menus (as GX has it, SDL_free it),
 * of its flames or its trail. */
extern const char g_nitroHelp[];
void Port_NitroForget(void);
u8 *Port_NitroIcon(int look, int trail, int *w, int *h);

/* What is made between Begin and End, the slaves of a car's nitro, is in the car's looks: each asks for its own and keeps
 * it (0: as the game has it). Again: the same for what one of them makes in turn. */
void Port_NitroBegin(const struct CarA *car);
void Port_NitroAgain(u16 look, f32 size);
void Port_NitroEnd(void);
u16 Port_NitroFlame(void);
u16 Port_NitroTrail(void);
/* How large what is being set off is, 1: as it says itself. SizeOf: from now on, as large as the trigger it is set off by has
 * it (a car with a model of its own: Port_CarModelSize), or as large as what sets it off; the size before, for SizeEnd. */
f32 Port_NitroSize(void);
f32 Port_NitroSizeOf(const struct SlaveTrigger *trigger);
void Port_NitroSizeEnd(f32 before);

/* What a texture is drawn from in a look, and a colour it is drawn in. */
u16 Port_NitroTextureIn(u16 look, int trail, u16 tex);
void Port_NitroColorIn(u16 look, int trail, GXColor *c);
static inline u16 Port_NitroTexture(u16 look, int trail, u16 tex) {
    return look != 0 ? Port_NitroTextureIn(look, trail, tex) : tex;
}
static inline void Port_NitroColor(u16 look, int trail, GXColor *c) {
    if (look != 0) {
        Port_NitroColorIn(look, trail, c);
    }
}
/* The skin (gx_skin.h) of a shape drawn in a look: what was worn, to put back. */
u32 Port_NitroShape(u16 look);

/* A spark of the flames, or a puff of their smoke. */
enum { PORT_NITRO_SPARK = 1, PORT_NITRO_SMOKE };
int Port_NitroBit(const GXColor *first);
u16 Port_NitroBitTexture(u16 look, int bit, u16 tex);
void Port_NitroBitColor(u16 look, int bit, GXColor *c);
/* How much larger than the game's its sparks are; upright: they don't turn. */
f32 Port_NitroSparkSize(u16 look, int *upright);

/* On the vehicle select's turntable: player's (from 1) car burns while its flames are being picked (part 0), or its trail
 * (1); said every frame. Turntable: the car there is about to have its slaves drawn, its bones ready. */
void Port_NitroShow(int player, int part);
void Port_NitroTurntable(struct CarA *car);

#endif
