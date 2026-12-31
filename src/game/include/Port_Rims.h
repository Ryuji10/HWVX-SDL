/* Rims (Port_Rims.c): other wheels for a car (Port_Wear.h). A rim is a .glb file (Blender's File > Export > glTF 2.0) of a
 * whole wheel, tyre and all, in a rims folder, with a picture of the same name beside it. It is put on at the size of the
 * car's own wheels, so nothing changes but the look. Port-only. */
#ifndef PORT_RIMS_H
#define PORT_RIMS_H

#include "common.h"

struct CarA;
struct Geometry;

/* For Port_Wear.c: the folder's README, and the files changed. */
extern const char g_rimsHelp[];
void Port_RimsForget(void);
/* 1: this car's wheels can be changed, as far as is known (its model has to have been loaded once). */
int Port_RimFits(int car);

/* Part: what is drawn for rigid part i of a car's model, own as it is, between Port_SkinCarBegin and End (Port_Skins.h),
 * which call these: itself, or the rim, or NULL, nothing. */
void Port_RimCarBegin(struct CarA *car);
struct Geometry *Port_RimPart(u32 i, struct Geometry *own);
void Port_RimCarEnd(void);

#endif
