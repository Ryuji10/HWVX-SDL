/* Scenery of a level's own (Port_Pieces.c): models of the player's, .glb files (Blender's File > Export > glTF 2.0), placed
 * in a world by a level made in the editor. In a level file (Port_Level.h):
 *
 *   "pieces": [{"model": "models/Ramp.glb", "pos": [x, y, z], "quat": [x, y, z, w], "scale": 1, "is": "solid", "draw": 0,
 *               "back": false}]
 *
 * is: "solid" (its own shape: cars drive on it and into it), "breaks" (a car goes through it: it falls to pieces), "loose" (it is
 * knocked about), "look" (cars pass through), "pickup" (it turns in the air, and is gone for "after" seconds once a car has it)
 * or "pad" (cars get it each time they drive over). Those give "gives": "nitro", "repair", "boost", "jump", "gears" (for the
 * shop) or "gadget" (the one named "gadget"; "any weapon": one of them), "much" of it: 100, or how many gears. draw: how far off it is still drawn; 0: by its size. back: one that is gone
 * comes back. Port-only. */
#ifndef PORT_PIECES_H
#define PORT_PIECES_H

#include "common.h"
#include "Collision.h"

struct World;
struct JsonNode;

/* The level's pieces, read from its document's list (NULL: none, and those of the last one go); dir: the folder of its file,
 * without a slash at its end. */
void Port_PiecesSet(struct World *world, const struct JsonNode *list, const char *dir);
/* The level's items are read: those its pickups give, too. */
void Port_PiecesWorld(void);
/* What its pickups sound like, added to n frames of both speakers (ax.c). */
void Port_PiecesMix(float *out, int n);
/* Every frame a world is on show: they stand where they should. */
void Port_PiecesHeartbeat(void);
/* The level starts over. */
void Port_PiecesRestart(void);

/* One of them broke, by what hit it (Destructible.c). */
struct Destructible;
void Port_PiecesBroke(const struct Destructible *d, const CollisionInfo *hit);

/* The world's collision, after its own (CollisionTerrain.c): 1, a piece is hit, before *t, which it lowers. */
int Port_PiecesRay(const Vector4 *start, const Vector4 *dir, f32 *t, CollisionInfo *info);
int Port_PiecesBox(CollisionOBox *box, Vector4 *vel, f32 *t, CollisionInfo *info);
int Port_PiecesTouch(CollisionOBox *box, CollisionInfo *info);

/* The editor's rays pass the piece the level has at this place (NULL: none), till told otherwise: it is to be put on what is
 * under it. */
void Port_PiecesLeaveOut(const f32 *at);

/* How many units a metre of a model is: a car is about 2 m wide. */
#define PORT_PIECE_METRE 4.25f

#endif
