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
 * The look is held: the stick to the left or right swings the camera quickly
 * round that side to nearly the front of the car (LOOK_SIDE, 5/6 of the way),
 * and letting go swings it back behind as quickly. From one side straight to
 * the other it takes the short way, across the front. A view from the car
 * looks out to that side instead (LOOK_SIDE_IN_CAR). Up and down tilt the view
 * a little, held the same way, when the stick isn't to a side. Changing the
 * view starts it from behind the car again. Drawing only: no part of the
 * simulation, and nothing sent online. */
#include <SDL3/SDL.h>
#include "common.h"
#include "CarA.h"
#include "Input.h"
#include "Port_Online.h"
#include "Port_OrbitCam.h"

#define LOOK_SIDE (150.0f * SDL_PI_F / 180.0f)      /* the chase views: 180 would be the front */
#define LOOK_SIDE_IN_CAR (90.0f * SDL_PI_F / 180.0f)
#define LOOK_TILT 0.6f          /* radians with the stick all the way up or down */
#define SWING 14.0f             /* how quick: there, or back, in about a third of a second
                                 * (a critically damped spring's rate, 1/s) */
#define STICK_FULL 99.0f        /* Input_NGC.c's right stick at the gate */
#define STICK_SIDE_ON 40        /* to a side from here (a full diagonal is 52); let go below STICK_SIDE_OFF */
#define STICK_SIDE_OFF 25
#define LOOK_DOWN_MAX 1.25f     /* the view's angle below and above the horizon */
#define LOOK_UP_MAX 0.45f
#define REST 0.002f             /* closer than this to straight behind is there */

typedef struct OrbitCam {
    f32 yaw, pitch;             /* added to the game's view; yaw > 0 looks right, pitch > 0 down */
    f32 yawVel, pitchVel;
    s8 side;                    /* the side the stick is held to: -1 left, 1 right, 0 */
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

/* An angle in -pi .. pi. */
static f32 Wrap(f32 a) {
    return a > SDL_PI_F ? a - 2.0f * SDL_PI_F : a < -SDL_PI_F ? a + 2.0f * SDL_PI_F : a;
}

/* `off`, how far from where it should be, and its speed, dt later: a critically
 * damped spring worked out exactly, the same swing at any frame rate. */
static void Swing(f32 *off, f32 *vel, f32 dt) {
    f32 e = SDL_expf(-SWING * dt), k = (*vel + SWING * *off) * dt;

    *vel = (*vel - SWING * k) * e;
    *off = (*off + k) * e;
}

/* This frame's angles for camera `cam`, `lookSide` the look to a side: the
 * stick held, or on the way back. NULL: the game's own view as it is. */
static OrbitCam *Update(Camera *cam, f32 lookSide) {
    extern f32 g_fDeltaTimeSec;
    extern u32 g_playbackStatus;
    s32 index = (s32)(cam - CAMERA_MANAGER->cameras);
    Player *player = GETP(cam->player);
    OrbitCam *o;
    s16 x = 0, y = 0;
    f32 dt = SDL_min(g_fDeltaTimeSec, 0.1f), wantYaw, wantPitch, off;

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
    if (x >= STICK_SIDE_ON || x <= -STICK_SIDE_ON) {
        o->side = x > 0 ? 1 : -1;
    } else if (x < STICK_SIDE_OFF && x > -STICK_SIDE_OFF) {
        o->side = 0;
    }
    wantYaw = (f32)o->side * lookSide;
    wantPitch = o->side != 0 ? 0.0f : -StickCurve(y) * LOOK_TILT;   /* up looks up */
    off = Wrap(o->yaw - wantYaw);   /* the short way round */
    Swing(&off, &o->yawVel, dt);
    o->yaw = Wrap(wantYaw + off);
    off = o->pitch - wantPitch;
    Swing(&off, &o->pitchVel, dt);
    o->pitch = wantPitch + off;
    if (wantYaw == 0.0f && wantPitch == 0.0f && SDL_fabsf(o->yaw) < REST && SDL_fabsf(o->pitch) < REST &&
        SDL_fabsf(o->yawVel) < REST && SDL_fabsf(o->pitchVel) < REST) {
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
    OrbitCam *o = Update(cam, LOOK_SIDE);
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
    OrbitCam *o = Update(cam, LOOK_SIDE_IN_CAR);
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
