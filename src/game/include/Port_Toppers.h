/* Toppers (Port_Toppers.c): something on the roof of a car, a hat, a cone, a propeller (Port_Wear.h). A topper is a .glb file
 * in a toppers folder, with a picture of the same name beside it. It rides on a spring, for looks only. Port-only. */
#ifndef PORT_TOPPERS_H
#define PORT_TOPPERS_H

#include "common.h"

struct CarA;
struct Geometry;

/* For Port_Wear.c: the folder's README, and the files changed. */
extern const char g_toppersHelp[];
void Port_ToppersForget(void);
/* 1: this car has a roof for one, as far as is known (its model has to have been loaded once). */
int Port_TopperFits(int car);

/* A car moved on: its topper leans. */
void Port_ToppersMoved(const struct CarA *car);

/* The topper of the car being drawn, between Port_SkinCarBegin and End (Port_Skins.h), which call these. Piece: its shape k
 * (from 0) and where it goes, the car's bones being at `bones`; 0: there is no more of it. */
void Port_TopperCarBegin(struct CarA *car);
int Port_TopperPiece(int k, const Matrix4 *bones, struct Geometry **shape, Matrix4 *mtx);
void Port_TopperCarEnd(void);

#endif
