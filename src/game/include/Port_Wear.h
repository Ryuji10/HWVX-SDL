/* What a player puts on a car, picked after the car on the vehicle select (Port_WearSelect.c) and kept for each car:
 * rims (Port_Rims.c), a topper (Port_Toppers.c), and what the nitro's flames and trails look like (Port_Nitro.c). Each
 * is a file in a folder of its kind; Port_Wear.c keeps the folders, the pictures for the menus and the picks. Port-only. */
#ifndef PORT_WEAR_H
#define PORT_WEAR_H

#include "common.h"

/* In the order the menu has them. */
enum { PORT_WEAR_RIM, PORT_WEAR_TOPPER, PORT_WEAR_FLAME, PORT_WEAR_TRAIL, PORT_WEAR_KINDS };

/* A file of one of the folders. */
typedef struct PortWare {
    char *name, *path, *picture;    /* the file's name without its ending; picture: NULL without one */
    int shipped;                    /* from extras/, not the player's own folder */
    const char *error;              /* what is wrong with it, once it has been read; else NULL */
    void *data;                     /* its module's: what was made of the file; NULL until then */
    int icon[2];                    /* Port_Wear.c's */
} PortWare;

/* The player's own folder of a kind, with its trailing slash (HWVX_RIMS_DIR and so on, else rims/, toppers/, nitro/ in the
 * preferences folder), made with a README if it isn't there yet; SDL_free it. Flames and trails share nitro/. */
char *Port_WearDir(int wear);

/* The folders are read, again if anything in one changed. */
void Port_WearRefresh(void);

/* The things there are of a kind, by name: 1 .. Count; 0 is the car as it comes. */
int Port_WearCount(int wear);
const char *Port_WearName(int wear, int i);
int Port_WearNamed(int wear, const char *name);         /* 0: there is none */
PortWare *Port_WearWare(int wear, int i);               /* NULL: 0, or there is none */
const char *Port_WearError(int wear, int i);
/* Its picture's texture; none: until it is read, or without one. */
u16 Port_WearPicture(int wear, int i, u16 none);
/* 1: the shop still sells it (Port_Shop.h); price: in gold gears, or NULL. */
int Port_WearLocked(int wear, int i, int *price);

/* What player's (from 1) car wears; Pick keeps another. Try: shown on it for now, whatever it wears (-1: over). */
int Port_WearAt(int player, int wear, int car);
void Port_WearPick(int player, int wear, int car, int i);
void Port_WearTry(int player, int wear, int car, int i);
/* What a car that is there wears, as picked or tried; 0: nothing, or nobody's car. */
struct CarA;
int Port_WearOn(int wear, const struct CarA *car);
/* 1: this car can wear one, as far as is known (its model has to have been loaded once). */
int Port_WearFits(int wear, int car);

/* What a ware's .glb is (Port_CarModel.h Port_PropModelOpen), read once, and what each picture of it is drawn from; NULL:
 * it can't be used (its error says why). */
typedef struct PortWearModel {
    struct CarModel *model;
    u16 surface[8];
} PortWearModel;
const PortWearModel *Port_WearModelOf(PortWare *w);

/* A picture that things are drawn with (RGBA8, as GX has it, there for good): its texture. The same picture twice is one. */
u16 Port_WearSurface(const void *px, int w, int h);
/* Counts the cars drawn (Drawn: one more), for what is kept by how long ago it was used. */
void Port_WearDrawn(void);
u32 Port_WearClock(void);

#endif
