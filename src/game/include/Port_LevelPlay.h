/* What a level says of how it is played, beside its triggers: walls no car gets through (Port_Walls.c), the
 * roads its rivals know and what each of them does (Port_Rivals.c), and its medal times (Port_Medals.c).
 * In a level file (Port_Level.h) or on a mod's track (Port_Mods.h) alike. Port-only. */
#ifndef PORT_LEVELPLAY_H
#define PORT_LEVELPLAY_H

#include "common.h"

struct World;
struct CarA;
struct JsonNode;

/* Each is read from a level's document or a track's entry (doc NULL: none) once its world is loaded and its cars are
 * in place; what can't be read is said in the log and left out. */

/* The level goes, its world stays: the world's own roads and scripts again. */
void Port_LevelPlayUndo(struct World *world);

/* ---- walls ---- */

typedef struct PortWall {
    const f32 *post;            /* x, y, z of each */
    int stride;                 /* f32s from one to the next */
    int n;
    u8 ring;                    /* the last joins the first */
    u8 hold;                    /* a ring: a car outside it is put back inside */
    u8 show;                    /* 0 never, 1 brighter the nearer (as an arena's edge), 2 always */
    f32 height;                 /* from its posts up; 0: as high as the sky, and as deep */
    u32 colour;                 /* 0xRRGGBB00 */
    const f32 *foot;            /* the ground along it, by its pieces; NULL: straight from post to post */
} PortWall;

void Port_WallsHeartbeat(void);
void Port_WallsSet(struct World *world, const struct JsonNode *walls);
/* The cars this frame moved, back on their side of it. 1: `mine` ran into it. */
int Port_WallHold(const PortWall *wall, const struct CarA *mine);
void Port_WallsHold(void);
/* It piece by piece, each from its ends' feet. */
void Port_WallPieces(const PortWall *wall, void (*piece)(const f32 *a, const f32 *b, void *arg), void *arg);
/* Within a drawing of Port_OwnLevelRender: the level's walls. bright 0..1. */
void Port_WallDraw(const PortWall *wall, const f32 *eye, f32 bright);
void Port_WallsDraw(const f32 *eye, int all);  /* all: those that aren't there yet too (the editor) */
int Port_WallsAny(void);
/* Is there a wall between two places, one that is there all along? */
int Port_WallsBetween(const f32 *a, const f32 *b);
/* Wall i as it is now (the editor's 3D view); 0: no more. */
int Port_WallsAt(int i, PortWall *out);

/* ---- roads and rivals ---- */

void Port_RivalsSet(struct World *world, const struct JsonNode *doc);
/* The level has any. */
int Port_RivalsAny(void);
/* They race along a route of the level's: from way point to way point without a stop (AI_CarA.c). */
int Port_RivalsRace(void);
/* The way from pos along the race's route to its point `to` and on, into a path of n points (AICar.path); 0: the
 * route isn't near, or `to` isn't of it. */
int Port_RaceWay(const Vector4 *pos, s32 to, void *path, int n);
/* A point of the race's route is behind, though the car went by wide of it. */
int Port_RacePassed(const Vector4 *pos, const struct NavPoint *point, const struct NavPoint *next);
/* Every frame: a racer that is stuck is put back on the route. */
void Port_RivalsHeartbeat(void);
/* A test drive from the editor writes down where the player goes (HWVX_RECORD_ROUTE, a file): a route is made of it. */
void Port_RouteRecord(void);
void Port_RouteRecordWon(s32 ms);
/* The game's own roads of a free-roam world (its missions' map), those that inside() keeps, for a world that has
 * none: an arena of the port's own (Port_OwnLevels.c). How many points; 0: this release's data has none. */
int Port_RoadsOfTheGame(struct World *world, const char *name, int (*inside)(const f32 *pos));

/* ---- medals ---- */

void Port_MedalsSet(struct World *world, const struct JsonNode *doc, const char *id);
void Port_MedalsHeartbeat(void);
/* The level ends: won or lost (ActionEndLevel). */
void Port_MedalsLevelEnds(int won);
void Port_MedalsRestart(void);
/* The best times, kept by save as the port's own levels' are (records.jsonc; Port_OwnLevels.c calls these). */
void Port_MedalsNew(void);
void Port_MedalsRead(const struct JsonNode *ofSave);
int Port_MedalsAny(void);
void Port_MedalsWrite(struct JsonNode *ofSave);
void Port_MedalsStash(int restore);

#endif
