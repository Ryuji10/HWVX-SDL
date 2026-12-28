/* The right stick looks around the car (Port_OrbitCam.h). Port-only file.
 *
 * The driving cameras (camera mode 30) work out their view from scratch every
 * frame; this turns that finished view, so everything the game does to get
 * there (the spring behind the car, tilting with the ground, the views of
 * Change Camera) stays as it is, and with the stick at rest and the camera
 * back behind the car nothing is touched at all.
 *
 * - The chase views turn the camera's place about the car and its direction
 *   with it, before the game's own test for walls and ground in the way
 *   (GetTrimmedCameraPos2), which then pulls it in as it does behind the car.
 * - The views from the car (bumper, bonnet, driver) turn the direction only.
 *
 * The stick is a speed: it turns the camera while it is pushed, and the camera
 * stays there when it is let go. Driving on, it swings back behind the car
 * after a moment; standing still, it stays. Changing the view starts it
 * from behind the car again. Drawing only: no part of the simulation, and
 * nothing sent online. */
#include <SDL3/SDL.h>
#include "common.h"
#include "CarA.h"
#include "Input.h"
#include "Port_Online.h"
#include "Port_OrbitCam.h"

#define YAW_SPEED 3.4f          /* radians a second with the stick all the way */
#define PITCH_SPEED 1.7f
#define STICK_FULL 99.0f        /* Input_NGC.c's right stick at the gate */
#define TURN_EASE 14.0f         /* how fast the turning starts and stops, 1/s */
#define RETURN_AFTER 1.2f       /* seconds of no stick before it swings back */
#define RETURN_EASE 3.0f
#define RETURN_MOVING 80.0f     /* the square of the car's speed past which it does:
                                 * Camera_UpdatePosition_Default's "is it moving" */
#define LOOK_DOWN_MAX 1.25f     /* the view's angle below and above the horizon */
#define LOOK_UP_MAX 0.45f
#define REST 0.002f             /* closer than this to straight behind is there */

typedef struct OrbitCam {
    f32 yaw, pitch;             /* added to the game's view; yaw > 0 looks right, pitch > 0 down */
    f32 yawVel, pitchVel;
    f32 idle;                   /* seconds since the stick was last pushed */
    u8 cameraIndex;             /* Player.cameraIndex these are for */
} OrbitCam;
static OrbitCam s_orbit[4];     /* per CameraManager camera */

s32 Port_InterfaceTakingInput(void);

/* The player's controller layout leaves the right stick to the camera (5:
 * Change Camera) or unused (0). A layout that steers, brakes or picks weapons
 * with it keeps it for that. */
int Port_OrbitStick(const Player *player) {
    return Port_OrbitCamOn() && (player->substickMode == 5 || player->substickMode == 0);
}

static f32 StickCurve(s16 v) {
    f32 f = SDL_clamp((f32)v / STICK_FULL, -1.0f, 1.0f);

    return f * SDL_fabsf(f);    /* gentle near the middle */
}

/* v turned by `angle` about the unit vector k. */
static void Turn(Vector4 *v, const Vector4 *k, f32 angle) {
    f32 c = SDL_cosf(angle), s = SDL_sinf(angle);
    f32 d = (k->x * v->x + k->y * v->y + k->z * v->z) * (1.0f - c);
    Vector4 r = *v;

    r.x = v->x * c + (k->y * v->z - k->z * v->y) * s + k->x * d;
    r.y = v->y * c + (k->z * v->x - k->x * v->z) * s + k->y * d;
    r.z = v->z * c + (k->x * v->y - k->y * v->x) * s + k->z * d;
    *v = r;
}

static int Unit(Vector4 *v) {
    f32 m = v->x * v->x + v->y * v->y + v->z * v->z;

    if (!(m > 1e-8f)) {
        return 0;
    }
    m = 1.0f / SDL_sqrtf(m);
    v->x *= m;
    v->y *= m;
    v->z *= m;
    return 1;
}

/* This frame's angles for camera `cam`: the stick read, or on the way back.
 * NULL: the game's own view as it is. */
static OrbitCam *Update(Camera *cam) {
    extern f32 g_fDeltaTimeSec;
    extern u32 g_playbackStatus;
    s32 index = (s32)(cam - CAMERA_MANAGER->cameras);
    Player *player = GETP(cam->player);
    CarA *car = GETP(player->vehicle);
    OrbitCam *o;
    s16 x = 0, y = 0;
    f32 dt = SDL_min(g_fDeltaTimeSec, 0.1f), wantYaw, wantPitch, ease;

    if (index < 0 || index >= 4) {
        return NULL;
    }
    o = &s_orbit[index];
    if (!Port_OrbitStick(player) || !Player_IsHuman(player) || Port_OnlineIsRemote(player) || player->device < 0 ||
        player->device >= 4 || GameSettings_GetCodeVariable(0x198, 0) != 0 /* the attract demo */ || g_playbackStatus == 2 ||
        o->cameraIndex != player->cameraIndex) {
        SDL_zerop(o);
        o->cameraIndex = player->cameraIndex;
        return NULL;
    }
    if (!Port_InterfaceTakingInput() && !Port_OnlineMenuOpen()) {
        Input_GetAnalog(player->device, NULL, NULL, &x, &y);
    }
    wantYaw = StickCurve(x) * YAW_SPEED;
    wantPitch = -StickCurve(y) * PITCH_SPEED;   /* up looks up */
    ease = 1.0f - SDL_expf(-TURN_EASE * dt);
    o->yawVel += (wantYaw - o->yawVel) * ease;
    o->pitchVel += (wantPitch - o->pitchVel) * ease;
    if (x != 0 || y != 0) {
        o->idle = 0.0f;
    } else {
        o->idle += dt;
    }
    o->yaw += o->yawVel * dt;
    o->pitch += o->pitchVel * dt;
    if (o->yaw > SDL_PI_F) {
        o->yaw -= 2.0f * SDL_PI_F;
    } else if (o->yaw < -SDL_PI_F) {
        o->yaw += 2.0f * SDL_PI_F;
    }
    if (o->idle > RETURN_AFTER && PSVECSquareMag(&car->base.vel) > RETURN_MOVING) {
        ease = SDL_expf(-RETURN_EASE * dt);
        o->yaw *= ease;
        o->pitch *= ease;
    }
    if (o->idle > 0.0f && SDL_fabsf(o->yaw) < REST && SDL_fabsf(o->pitch) < REST && SDL_fabsf(o->yawVel) < REST &&
        SDL_fabsf(o->pitchVel) < REST) {
        o->yaw = o->pitch = o->yawVel = o->pitchVel = 0.0f;
        return NULL;
    }
    return o;
}

/* The pitch kept where the view neither goes over the top nor far under the
 * ground: `dir` is the game's view, `up` its up, both unit vectors. */
static void LimitPitch(OrbitCam *o, const Vector4 *dir, const Vector4 *up) {
    f32 down = -SDL_asinf(SDL_clamp(dir->x * up->x + dir->y * up->y + dir->z * up->z, -1.0f, 1.0f));

    if (down + o->pitch > LOOK_DOWN_MAX) {
        o->pitch = SDL_max(LOOK_DOWN_MAX - down, 0.0f);
        o->pitchVel = 0.0f;
    } else if (down + o->pitch < -LOOK_UP_MAX) {
        o->pitch = SDL_min(-LOOK_UP_MAX - down, 0.0f);
        o->pitchVel = 0.0f;
    }
}

void Port_OrbitChase(Camera *cam, const Vector4 *target) {
    OrbitCam *o = Update(cam);
    Vector4 up, right, off;

    if (o == NULL) {
        return;
    }
    up = cam->tiltUp;
    if (!Unit(&up)) {
        return;
    }
    PSVECCrossProduct(&up, &cam->dir, &right);
    if (!Unit(&right)) {
        return;
    }
    LimitPitch(o, &cam->dir, &up);
    PSVECSubtract(&cam->pos, target, &off);
    Turn(&off, &right, o->pitch);
    Turn(&cam->dir, &right, o->pitch);
    Turn(&off, &up, o->yaw);
    Turn(&cam->dir, &up, o->yaw);
    cam->pos.x = target->x + off.x;
    cam->pos.y = target->y + off.y;
    cam->pos.z = target->z + off.z;
}

void Port_OrbitLook(Camera *cam) {
    OrbitCam *o = Update(cam);
    Vector4 up, right;

    if (o == NULL) {
        return;
    }
    up = cam->up;
    right = cam->right;
    if (!Unit(&up) || !Unit(&right)) {
        return;
    }
    LimitPitch(o, &cam->dir, &up);
    Turn(&cam->dir, &right, o->pitch);
    Turn(&cam->up, &right, o->pitch);
    Turn(&cam->dir, &up, o->yaw);
    Turn(&cam->up, &up, o->yaw);
    Turn(&cam->right, &up, o->yaw);
}
