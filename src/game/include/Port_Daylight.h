/* The time of day of a level (Port_Daylight.c). Port-only. */
#ifndef PORT_DAYLIGHT_H
#define PORT_DAYLIGHT_H

#include <stddef.h>

struct JsonNode;
struct WorldQuad;

/* What a level (its file, or its track's entry; NULL: nothing) asks for, by its members, each of which may be missing:
 *   daylight  a time by name (of a world under the ground, a mood), or {time, brightness, haze, turn, sky}
 *   weather   a kind by name, or {kind, strength, from}
 *   lights    lights of its own: [{pos: [x, y, z], color: "#rrggbb", reach, strength, glow}]
 * 1, or 0 and why. A world that is on show is lit again at once. dir: the folder a sky's path is from. */
int Port_DaylightSet(const struct JsonNode *doc, const char *dir, char *err, size_t errSize);
/* Whether a time of day is on. */
int Port_DaylightOn(void);
/* The same, but not when all there is are lights of the level's own at the world's own hour. */
int Port_DaylightHour(void);

/* A quadrant's geometry is ready to draw (the game's copy or the draw distance's own). */
void Port_DaylightQuad(struct WorldQuad *quad);
/* The world goes: its models get their own colours back, and all of this is forgotten. */
void Port_DaylightWorldGone(void);

/* Whether a piece of the world is its own sky, which ours is drawn instead of. */
int Port_DaylightHides(const void *geometry);
/* Ours, before anything else of the current window's view. */
void Port_DaylightSky(void);
/* The fog as it is to be: rgb, near and far in and out. inside: a volume's of its own. */
void Port_DaylightFog(unsigned char *rgb, float *nearAt, float *farAt, int inside);
/* A car's light at pos, 0..255: parallel and ambient in and out, and where the light comes from. 0: no time of
 * day, nothing changed. */
int Port_DaylightCar(const float *pos, float *parallel, float *ambient);
const float *Port_DaylightSunDir(void);
/* How much of the fixed picture shines on paint and chrome, 0..1. */
float Port_DaylightShine(void);

/* Whether the world has a sky: 1, or 0 (it is under the ground); -1: it hasn't loaded yet. */
int Port_DaylightHasSky(void);

/* The names of the times, or of the moods of a world under the ground, for the tools: NULL past the end. */
const char *Port_DaylightTime(int i, int under);

#endif
