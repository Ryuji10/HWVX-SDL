#ifndef PORT_STAGE_H
#define PORT_STAGE_H

#include "common.h"

/* A car that is in no race: HWVX Editor's car page (src/port/viewer_car.c) shows one in the 3D view with what the game
 * hangs on a car. Port-only. */

struct CarA;
struct CarAInfo;

/* ci's car at rest in the middle of nowhere, the way its model stands; bones: its bones' matrices, or NULL. It is the only
 * one there is: the next call makes it another. NULL: it has no model. */
struct CarA *Port_StageCar(const struct CarAInfo *ci, Matrix4 *bones);
/* Whether car is that one: it counts as player 1's (Port_SkinsWhoseCar). */
int Port_StageIs(const struct CarA *car);

/* Port_Lights.c: where a car's lamps are (front, back: the two of the left side, the space its bones are in), how many of
 * them a side; and their glows in the frame being queued, where there is no world. brake: 0..1. */
int Port_LightsPlaces(const struct CarAInfo *ci, float at[2][2][3], int *num);
void Port_LightsStage(const struct CarA *car, float brake);
/* Port_Nitro.c: the nitro's flames (part 0) or ribbons (1) as on the turntable, in the looks that are on. */
void Port_NitroStage(struct CarA *car, int part);
/* Port_Toppers.c: where a topper sits on it, in the car's space. 0: nowhere. */
int Port_TopperPlace(const struct CarA *car, const Matrix4 *bones, float *at);
/* Port_Gadgets.c: a gadget by its key, drawn now as it stands on a car when it is out, at a place. 0: there is none. */
int Port_GadgetStage(const char *key, const Matrix4 *at);

#endif
