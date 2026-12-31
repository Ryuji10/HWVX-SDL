/* Cutscenes of a level made in the editor: shots one after the other, each a camera that stands, moves along a way,
 * turns about something or rides on a car (Port_Cutscene.c). Port-only. */
#ifndef PORT_CUTSCENE_H
#define PORT_CUTSCENE_H

#include "common.h"

struct World;
struct JsonNode;

/* Read from a level's document or a track's entry (doc NULL: none) once its world is loaded. */
void Port_CutscenesSet(struct World *world, const struct JsonNode *doc, const char *id);

/* Before anything else of a frame: one begins, goes on, ends. */
void Port_CutsceneHeartbeat(int paused);
/* The game's camera has been placed: where it is instead. */
void Port_CutsceneCamera(Camera *camera);
/* On the 2D layer: the bars, the text, the black. 1: nothing else is drawn there (but a pause menu). */
int Port_CutsceneDraw(int paused);
/* One plays: the cars stand. */
int Port_CutsceneHolds(void);
/* It is about to begin, or its camera isn't there yet: what it is to show waits. */
int Port_CutsceneSettling(void);
/* And time stands still: nothing moves but what shows the level. */
int Port_CutsceneFreezes(void);
void Port_SoundHold(int on);                /* AudioManager.c: the world's sounds, not the music */
/* And the level's triggers and their actions wait for it (its clocks always do). */
int Port_CutsceneWaits(void);

/* The title screen's menus are there again: what begins a level plays anew the next time. */
void Port_CutscenesForget(void);
int Port_GamePaused(void);      /* State_GamePlay.c: the pause menu is open */

int Port_CutsceneByName(const char *name);      /* -1: none */
/* For the editor's 3D view: scene i (or by its place in the document) from its shot, in real time. -1: stop. */
int Port_CutscenePreview(int scene, int shot, int one);
/* Its view now: 1, and the camera's place, where it looks, the field of view; 0: none plays. */
int Port_CutsceneView(f32 dt, f32 *eye, f32 *look, f32 *fov, int *shot, f32 *at);

#endif
