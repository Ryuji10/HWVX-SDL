#ifndef PORT_CARMODEL_H
#define PORT_CARMODEL_H

#include "common.h"

/* Cars with a model of their own (a mod's car, its "model": a .glb file, Blender's File > Export > glTF 2.0).
 * Port-only. Port_CarModel.c says how the file is read. */

struct DataPack;
struct JsonNode;

/* The pack of a mod's car is ready, its patches done: entry is the car's in mod.json, path its model (kept by the
 * caller). number: the car's. */
void Port_CarModelPackLoaded(struct DataPack *pack, unsigned number, const char *path, const struct JsonNode *entry);
void Port_CarModelPackReleased(const struct DataPack *pack);
/* 1: this pack's car is drawn with a model of its own; and that model's pictures for the skins (Port_SkinsTexture), named
 * "0", "1", ... as they come in the file. */
int Port_CarModelHas(const struct DataPack *pack);
void Port_CarModelSkins(struct DataPack *pack, unsigned number);
/* 1: the car this CarAInfo is of has a model of its own. */
int Port_CarModelIs(const void *info);
/* Where that model has its lamps in front (back 1: behind), by its objects' names or its setup, as Port_LightsCars.inc has a
 * car's: x from the middle, y, z; in the space its bones are in. How many of a side, 1 or 2 (then at[1] is at[0] again);
 * 0: it says nothing of them, -1: it has none. */
int Port_CarModelLamps(const void *info, int back, float at[2][3]);

/* How large the flame, sparks or ribbon is that one of the car's triggers sets off, by its setup; 0: it isn't one of those. */
struct SlaveTrigger;
float Port_CarModelSize(const struct SlaveTrigger *trigger);

/* ---- while one is worked on (HWVX Editor's Mods page: src/port/viewer_car.c) */

enum { PORT_CAR_EXHAUSTS = 8, PORT_CAR_TRAILS = 4 };

/* 1: from now on a model is kept as it was read, so that Port_CarModelPackLoaded with another "setup" and the pack as it was
 * before makes it anew at once. */
void Port_CarModelWorkshop(int on);
/* Why that one can't be used, or NULL. */
const char *Port_CarModelWhy(const char *path);
/* A skin's pictures (0.png, 1.png, ... in dir) on it; NULL: its own. */
void Port_CarModelDress(const struct DataPack *pack, const char *dir);
/* Where everything on it is now, in the model's space, what its materials are, and the way from that space to the car's
 * ("shift"), into the object being written. bones: its bones at rest. topper: where Port_CarRoof has one, in the car's space, or NULL. 0: no model. */
struct JsonWriter;
struct CarAInfo;
int Port_CarModelReport(const struct CarAInfo *ci, const Matrix4 *bones, const float *topper, struct JsonWriter *w);

/* ---- a wheel alone (Port_Rims.c) */

struct CarModel;
struct Geometry;
struct CarAInfo;

/* The .glb of something else than a car: every object in it, a rim, a topper. *why: what is wrong with it, or NULL. */
struct CarModel *Port_PropModelOpen(const char *path, const char **why);
/* Its pictures, as GX has them (RGBA8). */
int Port_PropModelPictures(const struct CarModel *c);
const void *Port_PropModelPicture(const struct CarModel *c, int i, int *w, int *h);
void Port_PropModelBounds(const struct CarModel *c, float *lo, float *hi);
/* 1: some of it turns, the objects whose names start with "Spin"; about where the first of them is. */
int Port_PropModelSpins(const struct CarModel *c, float *at);
/* It through a matrix (four rows of four: three axes, then the place), or NULL; textures: what each picture is drawn from;
 * spin: 1 only what turns, 0 only the rest, -1 all. LetGo: nothing draws it any more. Corners: where its first array is
 * (GX_MeshInvalidate). */
struct Geometry *Port_PropModelShape(struct CarModel *c, const float *m, const unsigned short *textures, int spin);
/* An eighth of it, 0 to 7, about its own middle, which is at `at` in the whole; NULL: there is nothing there. */
struct Geometry *Port_PropModelChunk(struct CarModel *c, const float *m, const unsigned short *textures, int chunk, float *at);
/* The corners of a shape's triangles, three each, up to max triangles into out; how many. out NULL: only how many. */
int Port_PropModelTriangles(const struct Geometry *g, float (*out)[3], int max);
void Port_PropModelLetGo(struct Geometry *g);
const void *Port_PropModelCorners(const struct Geometry *g, u32 *size);
/* A wheel, its axle along x and its outside at +x (in Blender: a left wheel's, of a car that faces -Y), of any size: at a
 * car's wheel's, from x0 to x1 along the axle. */
struct Geometry *Port_WheelModelFit(struct CarModel *c, float x0, float x1, float radius, int left, const unsigned short *textures);

/* The wheels of a car as its model has them: the first of its model's rigid parts that is on wheel's bone (all on it are
 * the wheel), the tyre's size about the bone, and which side it is on. How many. */
typedef struct PortCarWheel {
    int first, bone, left;
    float x[2], radius;
} PortCarWheel;
int Port_CarWheels(const struct CarAInfo *ci, PortCarWheel *out, int max);

/* The top of a car, in the space of its body's bone: where a topper sits (an own car's object "Topper", else the middle of
 * the roof), how far the roof goes level to the front and the back, how it leans there (forward, radians), and how wide the car
 * is. gadget: where a gadget sits, or NULL; aside, asideTilt: where a topper can be next to one. where: how far along the
 * car it sits, when that is known, or NULL. 0: it has no shape. */
typedef struct PortCarRoof {
    int bone;
    float at[3], front, back, tilt, wide;
    float aside[3], asideTilt;
} PortCarRoof;
int Port_CarRoof(const struct CarAInfo *ci, const float *gadget, const float *where, PortCarRoof *out);

#endif
