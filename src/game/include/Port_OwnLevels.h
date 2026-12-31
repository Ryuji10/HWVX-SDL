/* The port's own challenges and battle arenas: small text files (levels/NAME.jsonc)
 * that become levels of the game's own menus, and the tool that makes them while
 * driving (Port_LevelMaker.c). Port-only. */
#ifndef PORT_OWNLEVELS_H
#define PORT_OWNLEVELS_H

#include "common.h"

struct CarA;
struct ItemThing;
struct DataPack;

enum { OWN_CHALLENGE, OWN_ARENA };
enum { OWN_MAX_GATES = 64, OWN_MAX_ITEMS = 96, OWN_MAX_STARTS = 16, OWN_MAX_POSTS = 64, OWN_WORLDS = 5,
       OWN_MAX_WAYS = 400, OWN_MAX_LINKS = 900 };
enum { OWN_NO_MEDAL, OWN_BRONZE, OWN_SILVER, OWN_GOLD };

typedef struct OwnPoint {
    f32 pos[3];
    f32 turn;                   /* a start: degrees */
    f32 size;                   /* a checkpoint: its radius */
    int item;                   /* a pickup: Port_OwnItemName */
    s32 extra;                  /* a checkpoint: seconds it gives; a pickup: seconds until it is back */
} OwnPoint;

typedef struct OwnLevel {
    char file[64];              /* its file's name without .jsonc: what records are kept by */
    char name[40], text[100], after[40];
    int kind, world;
    int shipped;                /* came with the game; changed by the maker, it is saved as the player's */
    int hasStart;
    OwnPoint start;             /* a challenge's */
    s32 time;                   /* ms, 0: no limit */
    s32 medal[4];               /* ms, by OWN_BRONZE..; 0: none */
    int anyOrder, health;       /* health: percent of the car's it has to keep, 0: any */
    s32 air, stunts;            /* ms in the air, points; 0: not asked for */
    OwnPoint gate[OWN_MAX_GATES];
    OwnPoint item[OWN_MAX_ITEMS];
    OwnPoint starts[OWN_MAX_STARTS];    /* an arena's: the first the player's */
    OwnPoint post[OWN_MAX_POSTS];       /* an arena's edge, round it */
    int numGates, numItems, numStarts, numPosts;
    f32 way[OWN_MAX_WAYS][3];           /* an arena's: where its opponents drive, from one to the next */
    s16 link[OWN_MAX_LINKS][3];         /* from, to, 1: that way only */
    int numWays, numLinks;
    s32 track;                  /* its number in the content registry, -1: not in the menus */
    s32 best, stash[2];         /* this save's best time, 0: not won yet */
    int medalWon;
} OwnLevel;

/* ---- the levels ------------------------------------------------------------------- */

/* Port_ContentInit: reads the player's own levels folder, extras/levels and those in the program (assets/levels), and puts them after the
 * game's own challenges and arenas. */
void Port_OwnLevelsInit(void);
int Port_OwnLevelCount(void);
/* 0: the track is one of these and can't be chosen: online (what happens in it is not sent), or deleted. */
int Port_OwnLevelOpen(u32 track);
OwnLevel *Port_OwnLevelAt(int i);
/* The level being played (not one being made), or NULL. */
OwnLevel *Port_OwnLevelNow(void);
const char *Port_OwnWorldName(int world);
/* The free-roam world being played, 0-4, else -1. */
int Port_OwnWorldNow(void);
/* A new level in memory, in the player's own folder once saved. NULL: no room. */
OwnLevel *Port_OwnLevelNew(int kind, int world);
int Port_OwnLevelSave(OwnLevel *l);
/* Another name, and the file's with it. */
int Port_OwnLevelRename(OwnLevel *l, const char *name);
int Port_OwnLevelDelete(OwnLevel *l);

int Port_OwnItemCount(void);
const char *Port_OwnItemName(int item);
/* The item to be offered after this one for a kind of level. */
int Port_OwnItemNext(int item, int kind);

/* ---- a level loading ----------------------------------------------------------------- */

/* Port_LevelWorldLoaded: the level file (Port_Level.h's JSON) of track `track` when it is one of
 * these, for the world pack it goes into; the caller frees it. NULL: not one of these. */
char *Port_OwnLevelText(s32 track, struct DataPack *pack);
/* The same, once it is in the world. */
void Port_OwnLevelApplied(s32 track);
/* With the level's pickups' archive, after the world's records are in place. */
void Port_OwnLevelWorld(const char *itemPack);
void Port_OwnLevelRestart(void);        /* the round's things are being let go */

/* ---- playing --------------------------------------------------------------------------- */

void Port_OwnLevelHeartbeat(void);      /* once a frame: checkpoints, goals, pickups */
void Port_OwnLevelFence(void);          /* after the cars moved: the arena's edge */
void Port_OwnLevelRender(void);
/* Within that drawing: an upright sheet of light from a to b, fading upwards; colour 0xRRGGBB00. */
void Port_OwnSheet(const f32 *a, const f32 *b, f32 height, u32 colour, u32 alpha);         /* checkpoints and the edge, with the world's own see-through things */
int Port_OwnLevelOwns(const struct ItemThing *item);

/* A drive of a challenge from the maker, in the free-roam world: 1 if one starts. */
int Port_OwnTryStart(OwnLevel *l);
void Port_OwnTryStop(void);
int Port_OwnTrying(void);               /* 0, or 1 counting down, 2 driving, 3 over */
int Port_OwnTryWon(void);               /* the time it was won in, ms; 0 */
/* What to say of the drive (the clock, what is left), or "" */
void Port_OwnTryText(char *out, size_t size);

/* A line where the HUD names the item picked up. */
void Port_OwnSay(struct CarA *car, const char *text);
void Port_OwnTimeText(s32 ms, char *out, size_t size);
struct CarA *Port_OwnPlayersCar(void);
void Port_OwnPlaceCar(struct CarA *car, const f32 *pos, f32 turn);

/* ---- the save ----------------------------------------------------------------------------- */

void Port_OwnLevelsNew(void);
void Port_OwnLevelsLoaded(const char *save);
void Port_OwnLevelsSaved(const char *save);
void Port_OwnLevelsStash(int restore);

/* ---- the maker (Port_LevelMaker.c) -------------------------------------------------------- */

int Port_LevelMakerOn(void);            /* the launcher's switch (port/gfx_settings.c) */
/* F4..F9 (0-5); shift held steps back. repeat: the key is held (a setting runs on) */
void Port_LevelMakerKey(int key, int shift, int repeat);
/* Typing a name: 1 while the keyboard is the maker's. text NULL: a key of its own (8 back, 13 done, 27 leave) */
int Port_LevelMakerTyping(void);
void Port_LevelMakerType(const char *text, int key);
void Port_LevelMakerHeartbeat(void);
/* What is on show in the world: the level being made, or NULL. */
OwnLevel *Port_LevelMakerLevel(void);
void Port_LevelMakerWorld(void);        /* a world was loaded */

/* An item by its name, as an arena's file has it, or a gadget's by its file's: loaded with the level's items, and there. */
void Port_OwnItemWanted(const char *name);
struct ItemRecord *Port_OwnItemRecord(const char *name);

#endif
