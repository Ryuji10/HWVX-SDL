/* port: live car reflections (src/game/Port_Reflect.c): the surroundings,
 * drawn again from the car as it drives, in place of the track's one fixed
 * picture for the shine on the player's car. */
#ifndef PORT_REFLECT_H
#define PORT_REFLECT_H

#include "common.h"

/* The setting (gfx_settings.c): off, or how many of the six directions are
 * drawn again each frame. */
enum { PORT_REFLECT_OFF, PORT_REFLECT_LOW, PORT_REFLECT_HIGH, PORT_REFLECT_COUNT };

int Port_ReflectSetting(void);

/* State_GamePlay, right after the frame's scene has begun and before anything
 * is drawn: draws the surroundings and wraps them for the car. 1 if it drew,
 * and the scene has to begin again. */
int Port_ReflectFrame(void);
/* ... and once the frame is drawn: the car elsewhere (the vehicle select) has
 * the pictures it always had. */
void Port_ReflectFrameDone(void);

/* CarA_Draw, around the car's own drawing: the car the camera follows gets the
 * live pictures. */
void Port_ReflectCarBegin(void *car);
void Port_ReflectCarEnd(void);

/* EnvMap: whether this environment map state has the live pictures. */
int Port_ReflectLive(s32 state);

#endif
