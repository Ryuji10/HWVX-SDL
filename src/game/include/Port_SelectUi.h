/* What the select screens' port-drawn parts share (Port_CarGrid.c): the grid of cars, what a car wears (Port_WearSelect.c),
 * the shop (Port_Shop.c). Port-only. */
#ifndef PORT_SELECTUI_H
#define PORT_SELECTUI_H

#include "common.h"
#include "Interface.h"
#include "Gfx.h"

enum { KEY_LEFT = 2, KEY_RIGHT = 3, KEY_UP = 4, KEY_DOWN = 5, KEY_B = 6, KEY_X = 7, KEY_Y = 8, KEY_A = 9, KEY_START = 0 };

typedef struct SelectStrip {
    const IfaceVar *vars;
    u32 dirVar;
    const IfaceRecord *rec;     /* one that steps it */
    s32 min, count;             /* the entries */
} SelectStrip;

typedef struct SelectPace {
    u32 header;                 /* the screen this is about */
    u32 clock;                  /* ms */
    u32 last;                   /* the last step */
    u32 run;                    /* steps in a row */
    s8 page, pageWaiting;       /* shoulder held; a press not used yet */
    u32 pageAt;                 /* when it repeats */
    s8 settling;                /* the car at the strip isn't loaded yet */
} SelectPace;

/* What the windows of a vehicle select look like: textures (0xFFFF: none), how they are blended, the frame's size, in pictures.
 * plate: the ground of the title's words. */
typedef struct SelectLook {
    u16 frame, lock, plate;
    u8 pictureBlend, frameBlend, lockBlend, plateBlend;
    f32 frameW, frameH, plateW, plateH;
    f32 plateUV[4];             /* the plate's part of its texture: left, top, right, bottom */
} SelectLook;
int Port_SelectLookOf(const InterfaceHeader *vehicleSelect, SelectLook *look);

/* What a vehicle select's windows are drawn from, found in the live screen. Those at rest in the strip are the images
 * shown while it isn't sliding: a picture by a variable, a frame, and a padlock on a code variable (Port_Carousel.c). */
typedef struct SelectParts {
    SelectStrip s;
    const IfaceTexAnim *pictures;
    s32 pictureShift;           /* a picture's number, less its entry's */
    u32 lockCode;               /* the code variable of an entry's unlock */
    const InterfaceObject *picture, *frame, *lock, *name;
    const IfaceStringList *names, *hints;
    s32 current;                /* the entry the strip is at */
    SelectLook look;            /* (without the plate) */
    s32 player;
} SelectParts;
int Port_SelectParts(const Interface *iface, SelectParts *p);
/* The car a vehicle select is at (p: its parts), or -1: not one. */
int Port_SelectCar(const Interface *iface, SelectParts *p);
/* 1: a whole screen's, with the button that opens a grid; a player's half has none. */
int Port_SelectHasInfo(const Interface *iface);
/* 0: a player's half, with the other player's right under it. */
int Port_SelectWhole(const Interface *iface);
u16 Port_SelectPicture(const SelectParts *p, s32 entry);
int Port_SelectLocked(const SelectParts *p, s32 entry);

/* How fast a held direction repeats, and the shoulder buttons: Tick every frame, Stepped after a step. Released: the
 * directions are read again next frame. */
SelectPace *Port_SelectPace(const Interface *iface);
void Port_SelectTick(SelectPace *p, const Interface *iface);
void Port_SelectStepped(SelectPace *p, Interface *iface);
void Port_SelectReleased(Interface *iface);

/* The sound of the screen's own event of a type (3: back, 4: on). */
void Port_SelectSound(const Interface *iface, u8 type);
/* The prompt for B reads Back, while something is open over the screen; or as it was. */
void Port_SelectBackPrompt(const Interface *iface, int open);

/* A grid's rows and cells, the biggest that fit. */
#define SCREEN_W 640.0f
typedef struct SelectLayout {
    s32 cols, rows, shown;      /* rows in all, and on the screen */
    f32 x, y, w, h;             /* the first cell's corner, a cell's size */
} SelectLayout;
void Port_SelectLayOut(s32 n, SelectLayout *l);

/* The darker ground behind a grid, and where in it the rows shown are (top: the first). */
void Port_SelectGround(const SelectLayout *l, s32 top, f32 in);

/* Where the strip has its windows at rest, by how far from the middle: slot[0 .. 2 * side], the middle at side (returned).
 * x, y: the middle of a window; w: its picture's width. */
#define SELECT_SIDE 7
typedef struct SelectSlot {
    f32 x, y, w;
} SelectSlot;
int Port_SelectSlots(const Interface *iface, const SelectParts *p, SelectSlot *slot);
/* The shoulder buttons' names under the ends of a row of so many. */
void Port_SelectPages(const Interface *iface, s32 count);

GXColor Port_SelectGrey(f32 level, f32 alpha);
/* tex 0xFFFF: a plain colour (blend 5). */
void Port_SelectQuad(f32 x, f32 y, f32 w, f32 h, u16 tex, u8 blend, GXColor c);
void Port_SelectPlate(const SelectLook *look, f32 x, f32 y, GXColor c);      /* its middle */
/* Text in the font of one of the screen's objects; anchor 0 left, 0.5 centre, 1 right. The width it took. */
f32 Port_SelectText(const InterfaceObject *like, const char *s, f32 x, f32 y, f32 size, f32 anchor, GXColor c);
/* A window of the strip's kind: its frame, a picture (0xFFFF: none yet), a padlock. glow: the cursor's. */
void Port_SelectWindow(const SelectLook *look, u16 picture, int locked, f32 x, f32 y, f32 w, f32 light, f32 alpha, f32 glow);

#endif
