/* What a car wears, picked after it on the vehicle select (Port_WearSelect.c): its rims, a topper, its nitro's flames and
 * its trail (Port_Wear.h). From Port_CarGrid.c, whose hooks these are part of. Port-only. */
#ifndef PORT_WEARSELECT_H
#define PORT_WEARSELECT_H

#include "common.h"
#include "Interface.h"
#include "Port_SelectUi.h"

int Port_WearSelectOpen(const Interface *iface);
/* It is a row in place of the cars', not a grid of them all. */
int Port_WearSelectRow(const Interface *iface);
/* The car's skins can be changed now. */
int Port_WearSelectSkins(const Interface *iface);
/* A screen of this header is made: none is open on it. */
void Port_WearSelectReset(u32 header);
/* 1: it had the input. p: room for the screen's parts. */
int Port_WearSelectInput(Interface *iface, f32 dt, SelectParts *p);
/* What the vehicle select draws of its own with it. */
enum { WEARSELECT_ALONE, WEARSELECT_STATS, WEARSELECT_STATS_AND_SKIN };
int Port_WearSelectDraw(Interface *iface);

#endif
