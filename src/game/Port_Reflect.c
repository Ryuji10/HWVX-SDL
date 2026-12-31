/* Live car reflections (Port_Reflect.h). Port-only file.
 *
 * How the game does it: a car's painted parts are drawn once with their
 * texture, then again, added on top, with one of the track's two shine
 * pictures (EnvMap, Render_Geometry_.c); chrome parts are drawn with the other
 * one alone. Both are looked up by which way the surface faces on screen: the
 * picture is a mirror ball seen from the front, and a surface facing up-left
 * shows the ball's upper left. The pictures never change, so the reflection
 * is the same in a tunnel and under the open sky.
 *
 * What this does instead, for the car the camera follows: at the start of the
 * frame it draws the track from the car's place in each of the six directions
 * (a cube around the car, each 512 pixels a side at most) into the screen, which nothing
 * is on yet, copies each to a texture of its own, and draws the mirror ball
 * from those: a round grid whose every point works out the direction a mirror
 * there would show, and which of the six pictures has it. The car's own drawing
 * stays as it is, it only gets these two balls in place of the track's two
 * pictures. No shaders of its own, so every renderer draws it the same.
 *
 * Paint isn't a mirror: seen straight on it reflects little, at a glancing
 * angle a lot (Fresnel). The paint's ball is darkened towards its middle by
 * that, and some of the track's own picture is mixed in, which keeps the gloss
 * the cars had in dark places. */
#include "Port_Daylight.h"
#include <SDL3/SDL.h>
#include "common.h"
#include "Gfx.h"
#include "World.h"
#include "CarA.h"
#include "ThingManager.h"
#include "Destructible.h"
#include "Port_Reflect.h"
#include "Port_Rims.h"
#include "Port_Toppers.h"
#include "Port_Skins.h"

/* Render_.c */
void Port_RenderWorldAlpha(void);

extern f32 g_identity[4][4];
extern GXTexObj m_gxTexObjArray[];
extern u8 g_CurrentViews;
extern s32 m_curLightState, m_curEnvmapState;
extern u32 g_DLBufferOn;

enum { NUM_FACES = 6, BALL_MIRROR = NUM_FACES, BALL_PAINT, BALL_CHROME, NUM_LIVE };
#define TEX(n) ((u16)(PORT_MAX_TEXTURES + PORT_PROMPT_TEXTURES + PORT_MOD_IMAGE_TEXTURES + (n)))

#define SIZE_LARGEST 512        /* pixels a side, of a face and of a ball */
#define SIZE_LEAST 128
#define FACE_TAN 1.25f          /* half a face's width at distance 1: 1 would be the cube's exactly;
                                 * the rest is for the grid cells that reach over an edge */
#define RINGS 24                /* the ball's grid: 90 degrees of surface, 180 of reflection */
#define SECTORS 48
/* How bright the reflection is on paint (straight on, PAINT_BASE of that; all
 * of it at a glancing angle) and on chrome, and how much of the track's own
 * picture is added: it keeps some of the gloss, and chrome silver, where the
 * surroundings are dark or all one colour. Judged by eye. */
#define PAINT_GAIN 1.7f
#define PAINT_BASE 0.2f
#define PAINT_FIXED 0.1f
#define CHROME_GAIN 1.6f
#define CHROME_FIXED 0.3f
#define NEAR 0.3f
#define CAR_REACH 80.0f         /* how far other cars and objects show */
#define OBJECT_REACH 50.0f
#define EYE_UP 0.6f             /* the cube's middle over the car's origin */

typedef struct Face {
    Vector4 dir, up, left;      /* as Gfx_SetCameraMatrix takes them */
} Face;

/* World directions, not the car's: a face drawn some frames ago still fits
 * its neighbours when the car has turned since. */
static const Face s_faces[NUM_FACES] = {
    { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, -1, 0 } },
    { { -1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 } },
    { { 0, 0, 1, 0 }, { 0, 1, 0, 0 }, { 1, 0, 0, 0 } },
    { { 0, 0, -1, 0 }, { 0, 1, 0, 0 }, { -1, 0, 0, 0 } },
    { { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { -1, 0, 0, 0 } },
    { { 0, -1, 0, 0 }, { 0, 0, 1, 0 }, { 1, 0, 0, 0 } },
};

static struct {
    void *car;                  /* the car the pictures are of */
    World *world;
    int ready;                  /* all six faces have been drawn for them */
    u32 turn;                   /* counts the frames, for whose turn it is */
    int face, ball;             /* their sizes */
    s32 state;                  /* the frame's envmap state with them; 0: no pictures, -1: the car
                                 * hasn't been drawn yet */
    s32 oldState;
    int inCar;
} s;

/* ---- the six directions -------------------------------------------------- */

static void Projection(void) {
    f32 m[4][4];
    f32 farZ = 20000.0f;

    memset(m, 0, sizeof(m));
    m[0][0] = 1.0f / FACE_TAN;
    m[1][1] = 1.0f / FACE_TAN;
    m[2][2] = -NEAR / (farZ - NEAR);
    m[2][3] = -(farZ * NEAR) / (farZ - NEAR);
    m[3][2] = -1.0f;
    GXSetProjection(m, 0);
}

/* The four sides and the back of a face's view (Gfx_FrustrumCullSphereTest:
 * outside where the distance is positive). */
static void ClipPlanes(const Face *f, const Vector4 *eye) {
    GfxWindow *w = GetRenderWindow();
    f32 len = Sqrt(1.0f + FACE_TAN * FACE_TAN), c = 1.0f / len, sn = FACE_TAN / len;
    Vector4 n;
    int i;

    for (i = 0; i < 5; i++) {
        const Vector4 *side = i < 2 ? &f->up : &f->left;
        f32 a = i == 4 ? 0.0f : (i & 1) ? -c : c, b = i == 4 ? -1.0f : -sn;

        n.x = a * side->x + b * f->dir.x;
        n.y = a * side->y + b * f->dir.y;
        n.z = a * side->z + b * f->dir.z;
        n.w = -(n.x * eye->x + n.y * eye->y + n.z * eye->z);
        w->clipPlanes[i] = n;
    }
}

/* Whether a piece of the track (its points are in the world's space) is out of
 * the view, by its box: the game's own test takes the ball around that, and a
 * long stretch of road then counts as seen from everywhere along it. */
static int BoxOut(const Geometry *g) {
    const Vector4 *plane = GetRenderWindow()->clipPlanes;
    int i;

    for (i = 0; i < 5; i++) {
        f32 x = plane[i].x > 0.0f ? g->bboxMin[0] : g->bboxMax[0];
        f32 y = plane[i].y > 0.0f ? g->bboxMin[1] : g->bboxMax[1];
        f32 z = plane[i].z > 0.0f ? g->bboxMin[2] : g->bboxMax[2];

        if (x * plane[i].x + y * plane[i].y + z * plane[i].z + plane[i].w > 0.0f) {
            return 1;
        }
    }
    return 0;
}

/* The quadrants the game showed last frame, and the one that is always there
 * (World_Render), with their fixed objects. */
static void DrawWorld(World *world, const Vector4 *eye) {
    Matrix4 mtx __attribute__((aligned(16)));
    u32 i, j;

    m_curLightState = Gfx_GetLightState();
    m_curEnvmapState = 0;
    for (i = 0; i < world->numQuads; i++) {
        WorldQuad *quad = &GETP(world->quads)[i];
        QuadContents *c = GETP(quad->contents);

        if (!quad->loaded || GETP(quad->geoms) == NULL || (!quad->visible && GETP(quad->bsp) != NULL)) {
            continue;
        }
        for (j = 0; j < quad->numGeoms; j++) {
            Geometry *geom = GETP(GETP(quad->geoms)[j].geom);

            if (!Port_DaylightHides(geom) && !BoxOut(geom)) {
                Render_Geometry(geom, &g_identity[0][0]);
            }
        }
        for (j = 0; c != NULL && j < c->numInstances; j++) {
            QuadInstance *inst = &GETP(c->instances)[j];
            ThingRecord *model = GETP(inst->record);
            f32 dx = inst->pos.x - eye->x, dy = inst->pos.y - eye->y, dz = inst->pos.z - eye->z;
            f32 dist = inst->hasDrawDist ? inst->drawDist : model->hasDrawDist ? model->drawDist : 0.0f;

            if (!THINGRECORD_IS_STATIC(model) || model->noDraw != 0 || GETP(model->geometry) == NULL ||
                (dist > 0.0f && dx * dx + dy * dy + dz * dz > dist * dist) ||
                !Gfx_FrustrumCullSphereTest(&inst->pos, inst->radius)) {
                continue;
            }
            QuaternionToSubMatrix(&inst->quat, &mtx);
            mtx.v[0].w = mtx.v[1].w = mtx.v[2].w = 0.0f;
            mtx.v[3] = inst->pos;
            mtx.v[3].w = 1.0f;
            Render_Geometry(GETP(model->geometry), (f32 *)&mtx);
        }
    }
}

/* Another car as it stands: its body and the parts still on it, as
 * CarA_DrawScript draws them. */
static void DrawCar(CarA *car) {
    Matrix4 *bones = GETP(car->motionState.animMatrices);
    MotionAnim *model = GETP(car->motionState.model);
    CarPartList *list;
    Geometry *topper;
    Matrix4 mtx __attribute__((aligned(16)));
    u32 i;

    if (bones == NULL || model == NULL) {
        return;
    }
    for (i = 0; i < model->numRigid; i++) {
        MotionPart *e = &GETP(model->rigid)[i];
        Geometry *drawn = Port_RimPart(i, GETP(e->geom));

        if (drawn != NULL) {
            Render_Geometry(drawn, (f32 *)&bones[e->mtxIndex]);
        }
    }
    for (i = 0; Port_TopperPiece((int)i, bones, &topper, &mtx); i++) {
        Render_Geometry(topper, (f32 *)&mtx);
    }
    list = GETP(GETP(GETP(GETP(car->vehicleIface)->modelRef)->data)->parts);
    for (i = 0; list != NULL && i < list->count; i++) {
        CarPart *part = &GETP(list->parts)[i];

        if (((car->partVisMask & (1u << i)) != 0) != ((part->flags & 1) != 0)) {
            continue;
        }
        mtx = bones[part->mtxIndex];
        if (part->xform) {
            XformVec(&mtx, GETP(part->offset), &mtx.v[3]);
        }
        Render_Geometry(GETP(part->geom), (f32 *)&mtx);
    }
}

/* The other cars, and what stands around to be hit, near enough to show. */
static void DrawThings(const Vector4 *eye) {
    Matrix4 mtx __attribute__((aligned(16)));
    Thing *thing;

    for (thing = GETP(g_thingManager_DARYL.activeList); thing != NULL; thing = GETP(thing->next)) {
        f32 dx = thing->pos.x - eye->x, dy = thing->pos.y - eye->y, dz = thing->pos.z - eye->z;
        f32 reach = thing->type == THING_TYPE_CAR ? CAR_REACH : OBJECT_REACH;

        if ((thing->type != THING_TYPE_CAR && thing->type != THING_TYPE_DESTRUCTIBLE &&
             thing->type != THING_TYPE_PHYSICAL_OBJECT) || (void *)thing == s.car ||
            (thing->flags & (THING_FLAG_RELEASED | THING_FLAG_HIDDEN)) ||
            dx * dx + dy * dy + dz * dz > reach * reach || !Gfx_FrustrumCullSphereTest(&thing->pos, thing->radius)) {
            continue;
        }
        if (thing->type == THING_TYPE_CAR) {
            Port_SkinCarBegin((CarA *)thing);
            DrawCar((CarA *)thing);
            Port_SkinCarEnd();
        } else {
            ThingRecord *record = GETP(((Destructible *)thing)->record);

            if (record == NULL || record->noDraw != 0 || GETP(record->geometry) == NULL) {
                continue;
            }
            QuaternionToSubMatrix(&thing->quat, &mtx);
            mtx.v[0].w = mtx.v[1].w = mtx.v[2].w = 0.0f;
            mtx.v[3] = thing->pos;
            mtx.v[3].w = 1.0f;
            Render_Geometry(GETP(record->geometry), (f32 *)&mtx);
        }
    }
}

static void DrawFace(World *world, int n, const Vector4 *eye, const int target[4]) {
    Face f = s_faces[n];
    Vector4 pos = *eye;

    GX_PortSetTarget(target);
    Projection();
    Gfx_SetCameraMatrix(&pos, &f.dir, &f.up, &f.left);
    ClipPlanes(&f, &pos);
    Gfx_SetWorldMatrix(NULL);
    Port_DaylightSky();
    DrawWorld(world, &pos);
    DrawThings(&pos);
    Port_RenderWorldAlpha();
}

/* ---- the mirror ball ----------------------------------------------------- */

typedef struct BallPoint {
    f32 x, y;                   /* on the ball's picture, 0..1 */
    f32 dir[3];                 /* what a mirror there shows, a world direction */
    f32 cosine;                 /* how squarely it faces the eye, 0..1 */
} BallPoint;

static BallPoint s_ball[RINGS + 2][SECTORS + 1];
static const u8 s_corner[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };   /* of a grid cell: ring, sector */

/* view: from the eye to the car, in the eye's space (GX: x right, y up, z
 * towards the eye). */
static void BallPoints(const GfxWindow *w, const f32 view[3]) {
    int r, c, k;

    for (r = 0; r <= RINGS + 1; r++) {
        f32 a = (f32)(r > RINGS ? RINGS : r) * (1.5707963f / RINGS), sa = sin(a), nz = cos(a);
        f32 out = r > RINGS ? 1.08f : 1.0f;     /* past the rim, for the filter at it */

        for (c = 0; c <= SECTORS; c++) {
            BallPoint *p = &s_ball[r][c];
            f32 b = (f32)(c % SECTORS) * (6.2831853f / SECTORS);
            f32 n[3], d, m[3];

            n[0] = sa * (f32)cos(b);
            n[1] = sa * (f32)sin(b);
            n[2] = nz;
            p->x = 0.5f + 0.5f * n[0] * out;
            p->y = 0.5f + 0.5f * n[1] * out;
            d = n[0] * view[0] + n[1] * view[1] + n[2] * view[2];
            if (d > 0.0f) {
                d = 0.0f;       /* faces away: can't be seen */
            }
            p->cosine = -d;
            for (k = 0; k < 3; k++) {
                m[k] = view[k] - 2.0f * d * n[k];
            }
            p->dir[0] = -w->cameraAt.x * m[0] + w->cameraUp.x * m[1] - w->cameraRight.x * m[2];
            p->dir[1] = -w->cameraAt.y * m[0] + w->cameraUp.y * m[1] - w->cameraRight.y * m[2];
            p->dir[2] = -w->cameraAt.z * m[0] + w->cameraUp.z * m[1] - w->cameraRight.z * m[2];
        }
    }
}

/* The face a direction is on. */
static int FaceOf(const f32 d[3]) {
    int k = _fabs(d[0]) >= _fabs(d[1]) ? (_fabs(d[0]) >= _fabs(d[2]) ? 0 : 2) : (_fabs(d[1]) >= _fabs(d[2]) ? 1 : 2);
    static const u8 face[3][2] = { { 0, 1 }, { 4, 5 }, { 2, 3 } };

    return face[k][d[k] < 0.0f];
}

static void FaceUV(const Face *f, const f32 d[3], f32 *u, f32 *v) {
    f32 z = d[0] * f->dir.x + d[1] * f->dir.y + d[2] * f->dir.z;
    f32 x = -(d[0] * f->left.x + d[1] * f->left.y + d[2] * f->left.z);
    f32 y = d[0] * f->up.x + d[1] * f->up.y + d[2] * f->up.z;

    if (z < 0.05f) {
        z = 0.05f;
    }
    *u = 0.5f + 0.5f * x / (z * FACE_TAN);
    *v = 0.5f - 0.5f * y / (z * FACE_TAN);
}

/* The quads' corners, in the order they are drawn. */
static GXPortCorner s_corners[(RINGS + 1) * SECTORS * 4];
static u32 s_numCorners;

static void Corner(const BallPoint *p, f32 u, f32 v, u8 level) {
    GXPortCorner *c = &s_corners[s_numCorners++];

    c->x = p->x;
    c->y = p->y;
    c->u = u;
    c->v = v;
    c->level = level;
}

static void DrawCorners(void) {
    SetTriVtxDesc();
    GX_PortDrawQuads(s_corners, s_numCorners);
    s_numCorners = 0;
}

static u8 Level(f32 f) {
    return f <= 0.0f ? 0 : f >= 1.0f ? 255 : (u8)(f * 255.0f + 0.5f);
}

/* The ball as a mirror, from the six faces. */
static void DrawMirror(void) {
    static u8 face[RINGS + 1][SECTORS];
    int count[NUM_FACES] = { 0 };
    int r, c, f, k;

    for (r = 0; r <= RINGS; r++) {
        for (c = 0; c < SECTORS; c++) {
            const f32 *a = s_ball[r][c].dir, *b = s_ball[r + 1][c + 1].dir;
            const f32 *g = s_ball[r + 1][c].dir, *e = s_ball[r][c + 1].dir;
            f32 mid[3] = { a[0] + b[0] + g[0] + e[0], a[1] + b[1] + g[1] + e[1], a[2] + b[2] + g[2] + e[2] };

            face[r][c] = (u8)FaceOf(mid);
            count[face[r][c]]++;
        }
    }
    for (f = 0; f < NUM_FACES; f++) {
        if (count[f] == 0) {
            continue;
        }
        Render_SetTextureHandle(TEX(f));
        for (r = 0; r <= RINGS; r++) {
            for (c = 0; c < SECTORS; c++) {
                if (face[r][c] != f) {
                    continue;
                }
                for (k = 0; k < 4; k++) {
                    const BallPoint *p = &s_ball[r + s_corner[k][0]][c + s_corner[k][1]];
                    f32 u, v;

                    FaceUV(&s_faces[f], p->dir, &u, &v);
                    Corner(p, u, v, 255);
                }
            }
        }
        DrawCorners();
    }
}

/* The mirror again, each point's brightness gain * (base + (1 - base) * (1 -
 * cosine) ^ power), at most 2. Then once more over itself: x becomes x + x *
 * (1 - x), which brightens what is dim and leaves what is bright (most tracks
 * are at night, and the fixed pictures aren't). */
static void DrawLevels(f32 gain, f32 base, f32 power) {
    static u8 level[RINGS + 2][SECTORS + 1];
    int r, c, k, pass, step = 2;

    for (r = 0; r <= RINGS; r += step) {
        for (c = 0; c <= SECTORS; c += step) {
            level[r][c] = Level(0.5f * gain * (base + (1.0f - base) * (f32)pow(1.0f - s_ball[r][c].cosine, power)));
        }
    }
    memcpy(level[RINGS + 1], level[RINGS], sizeof(level[0]));
    Render_SetTextureHandle(TEX(BALL_MIRROR));
    GXSetTevColorOp(0, 0, 0, 1, 1, 0);          /* the picture times the level, doubled */
    for (pass = 0; pass < 2; pass++) {
        if (pass == 1) {
            Render_StateAlphaBlendEnable(1);
            GXSetBlendMode(1, 1, 3, 5);
        }
        for (r = 0; r <= RINGS; r += step) {
            for (c = 0; c < SECTORS; c += step) {
                for (k = 0; k < 4; k++) {
                    int rr = s_corner[k][0] ? (r == RINGS ? RINGS + 1 : r + step) : r, cc = c + s_corner[k][1] * step;
                    const BallPoint *p = &s_ball[rr][cc];

                    Corner(p, p->x, p->y, level[rr][cc]);
                }
            }
        }
        DrawCorners();
    }
    Render_StateAlphaBlendEnable(0);
    GXSetTevOp(0, 0);
}

/* The track's own picture over it, added. */
static void AddFixed(u16 tex, f32 amount) {
    u8 level = Level(amount);
    BallPoint p[4] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
    int i;

    if (level == 0) {
        return;
    }
    Render_StateAlphaBlendEnable(1);
    Render_StateBlendMode(2);
    Render_SetTextureHandle(tex);
    for (i = 0; i < 4; i++) {
        Corner(&p[i], p[i].x, p[i].y, level);
    }
    DrawCorners();
    Render_StateAlphaBlendEnable(0);
}

static void MakeBalls(const GfxWindow *w, const Vector4 *eye) {
    WorldGameData *gd = World_GetGameData();
    int left[4] = { 0, 0, s.ball, s.ball }, right[4] = { s.ball, 0, s.ball * 2, s.ball };
    int mirror[4] = { 0, 0, s.ball * 2, s.ball * 2 };
    f32 d[3], v[3], len, ortho[4][4], mtx[3][4];
    int k;

    d[0] = eye->x - w->cameraPos.x;
    d[1] = eye->y - w->cameraPos.y;
    d[2] = eye->z - w->cameraPos.z;
    v[0] = -(d[0] * w->cameraAt.x + d[1] * w->cameraAt.y + d[2] * w->cameraAt.z);
    v[1] = d[0] * w->cameraUp.x + d[1] * w->cameraUp.y + d[2] * w->cameraUp.z;
    v[2] = -(d[0] * w->cameraRight.x + d[1] * w->cameraRight.y + d[2] * w->cameraRight.z);
    len = Sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len < 0.01f || v[2] > -0.2f * len) {
        v[0] = v[1] = 0.0f;     /* the car isn't in front of the camera */
        v[2] = -1.0f;
        len = 1.0f;
    }
    for (k = 0; k < 3; k++) {
        v[k] /= len;
    }
    BallPoints(w, v);

    Render_StateFogEnable(0);
    Render_StateCullMode(0);
    Render_StateZEnable(0);
    Render_StateZWriteEnable(0);
    C_MTXOrtho(ortho, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, -1.0f);
    GXSetProjection(ortho, 1);
    PSMTXIdentity(mtx);
    GXLoadPosMtxImm(mtx, 0);
    GXSetCurrentMtx(0);

    /* twice the size, and drawn at half of it for the two: each pixel the
     * average of four, or a wall of windows near the rim turns into stripes */
    GX_PortSetTarget(mirror);
    DrawMirror();
    GX_PortCopyLive(BALL_MIRROR, mirror);
    GX_PortSetTarget(left);
    DrawLevels(PAINT_GAIN, PAINT_BASE, 2.0f);
    if (gd != NULL) {
        AddFixed((u16)gd->envmapA, PAINT_FIXED);
    }
    GX_PortSetTarget(right);
    DrawLevels(CHROME_GAIN, 1.0f, 1.0f);
    if (gd != NULL) {
        AddFixed((u16)gd->envmapB, CHROME_FIXED);
    }
    GX_PortCopyLive(BALL_PAINT, left);
    GX_PortCopyLive(BALL_CHROME, right);
}

/* ---- the frame ----------------------------------------------------------- */

static CarA *FollowedCar(void) {
    Camera *cam = CameraManager_GetCameraByIndex(0);
    Player *player = cam != NULL ? GETP(cam->player) : NULL;
    Thing *thing = player != NULL ? GETP(player->vehicle) : NULL;

    return thing != NULL && thing->type == THING_TYPE_CAR ? (CarA *)thing : NULL;
}

static void Sizes(void) {
    int w, h, i, face, ball, most;

    GX_PortEfbSize(&w, &h);
    /* as sharp as the car is large on the screen, no more: smaller than drawn
     * it would sparkle, there are no mip levels */
    ball = h / 5;
    ball = ball > SIZE_LARGEST ? SIZE_LARGEST : ball < SIZE_LEAST ? SIZE_LEAST : ball;
    most = (w < h ? w : h) / 2;     /* drawn at twice the size, and two side by side */
    ball = (ball > most ? most : ball) & ~31;
    most = w / 3 < h / 2 ? w / 3 : h / 2;
    face = (ball > most ? most : ball) & ~31;
    if (face != s.face || ball != s.ball) {
        s.face = face;
        s.ball = ball;
        s.ready = 0;
        for (i = 0; i < NUM_LIVE; i++) {
            GX_PortLiveTexObj(&m_gxTexObjArray[TEX(i)], i, i < NUM_FACES ? face : i == BALL_MIRROR ? ball * 2 : ball);
        }
    }
}

/* The faces to draw this frame. High: all but the one straight down, which is
 * the road under the car and takes its turn every fourth frame. Low: two, so
 * each comes round every third frame. */
static int FacesNow(int faces[NUM_FACES]) {
    static const u8 pairs[3][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 } };
    int n = 0, i;

    s.turn++;
    if (s.ready && Port_ReflectSetting() == PORT_REFLECT_LOW) {
        faces[n++] = pairs[s.turn % 3][0];
        faces[n++] = pairs[s.turn % 3][1];
        return n;
    }
    for (i = 0; i < NUM_FACES; i++) {
        if (i != 5 || !s.ready || s.turn % 4 == 0) {
            faces[n++] = i;
        }
    }
    return n;
}

/* Where the i'th of them is drawn. */
static void FaceRect(int i, int r[4]) {
    r[0] = (i % 3) * s.face;
    r[1] = (i / 3) * s.face;
    r[2] = r[0] + s.face;
    r[3] = r[1] + s.face;
}

int Port_ReflectFrame(void) {
    extern s8 g_bRenderWorld;
    static u64 ticks;
    static u32 frames;
    World *world = WORLD();
    GfxWindow saved;
    Vector4 eye;
    CarA *car;
    u32 buffer = g_DLBufferOn;
    int faces[NUM_FACES], r[4];
    int i, count;
    u64 t0;

    s.state = 0;
    if (Port_ReflectSetting() == PORT_REFLECT_OFF || g_CurrentViews != 1 || !g_bRenderWorld || world == NULL ||
        (car = FollowedCar()) == NULL) {
        s.ready = 0;
        return 0;
    }
    t0 = SDL_GetTicksNS();
    if (car != s.car || world != s.world) {
        s.car = car;
        s.world = world;
        s.ready = 0;
    }
    Sizes();
    if (s.face < 32 || s.ball < 32) {
        return 0;
    }
    memcpy(&saved, GetRenderWindow(), sizeof(saved));
    eye = car->base.pos;
    eye.x += car->base.axis[1].x * EYE_UP;
    eye.y += car->base.axis[1].y * EYE_UP;
    eye.z += car->base.axis[1].z * EYE_UP;
    eye.w = 1.0f;

    count = FacesNow(faces);
    for (i = 0; i < count; i++) {
        FaceRect(i, r);
        DrawFace(world, faces[i], &eye, r);
    }
    for (i = 0; i < count; i++) {
        FaceRect(i, r);
        GX_PortCopyLive(faces[i], r);
    }
    s.ready = 1;
    MakeBalls(&saved, &eye);

    GX_PortSetTarget(NULL);
    GX_PortClear();
    memcpy(GetRenderWindow(), &saved, sizeof(saved));
    g_DLBufferOn = !buffer;     /* as before the scene that is begun again */
    s.state = -1;
    ticks += SDL_GetTicksNS() - t0;
    if (++frames == 120) {      /* HWVX_REFLECT_STATS=1: what they cost before the renderer's own work */
        const char *e = SDL_getenv("HWVX_REFLECT_STATS");

        if (e != NULL && *e == '1') {
            Port_Log("reflections: %dx%d a direction, %.3f ms a frame", s.face, s.face, (double)ticks / 120.0 / 1e6);
        }
        ticks = frames = 0;
    }
    return 1;
}

void Port_ReflectFrameDone(void) {
    s.state = 0;
}

void Port_ReflectCarBegin(void *car) {
    s.inCar = 0;
    if (s.state != -1 || car != s.car) {
        return;
    }
    s.inCar = 1;
    s.oldState = m_curEnvmapState;
    Gfx_SetEnvmap(TEX(BALL_PAINT), TEX(BALL_CHROME), 0, -12345.0f, -12345.0f);
    s.state = Gfx_GetEnvmapState();
    m_curEnvmapState = s.state;     /* the parts drawn at once (Gfx_DrawAnimGeometryAux) */
}

void Port_ReflectCarEnd(void) {
    if (s.inCar) {
        s.inCar = 0;
        m_curEnvmapState = s.oldState;
        g_state.envmapEnable = 1;
    }
}

int Port_ReflectLive(s32 state) {
    return s.state > 0 && state == s.state;
}
