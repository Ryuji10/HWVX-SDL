/* port: getting around the select screens faster (src/game/Port_CarGrid.c):
 * the shoulder buttons jump along the strip, holding a direction speeds it up,
 * the car's stats always show, and the button that showed them opens a grid of
 * every car. */
#ifndef PORT_CARGRID_H
#define PORT_CARGRID_H

#include "common.h"
#include "Interface.h"

/* From Port_MenuPatch, after the strip is widened: the vehicle select's stats
 * without their switch, and "Grid" for the button that was "Info". */
void Port_CarGridPatch(InterfaceHeader *h);

/* From InterfaceManager_MoveInterface. Port_CarGridInput, before the screen's
 * own input: 1 if the grid took it. Port_SelectSteps, once the direction keys
 * are read: how many entries this press moves the strip (a shoulder button
 * counts as left or right). Port_SelectScale: that, for one of the variables
 * the press steps (not the one that says which way the strip slides). */
int Port_CarGridInput(Interface *iface, f32 dt);
s32 Port_SelectSteps(Interface *iface, s8 up, s8 down, s8 *left, s8 *right);
s32 Port_SelectScale(const Interface *iface, u32 var, s32 steps);

/* From InterfaceManager_RenderInterface: whether the open grid covers object
 * i, and what's drawn over the screen (the grid, or the shoulder buttons). */
/* Whether the grid is open on this screen. */
int Port_CarGridOpen(const Interface *iface);
int Port_CarGridHides(const Interface *iface, u32 i);
/* The texture an image of the screen is drawn with: a car's picture in the strip is the one of the skin
 * it wears (Port_Skins.h). */
u16 Port_CarGridPicture(const Interface *iface, const InterfaceObject *o);
void Port_CarGridDraw(Interface *iface);

/* From the vehicle select's callback: the strip is still running, so the car
 * it is passing isn't loaded. */
int Port_SelectScrolling(u32 index);

#endif
