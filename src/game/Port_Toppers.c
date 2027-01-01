/* Toppers (Port_Toppers.h). Port-only file.
 *
 * Where a car has its hat spot comes from its shape: the middle of its roof (Port_CarRoof), unless s_spots says better or a
 * car of the player's own has an object "Topper". A topper is drawn with the car's body, wherever the car is drawn: in the
 * race, on the turntable, in reflections and in shadows. It is as large on every car as the car is wide: it is modelled for
 * one 2 m wide. The files, their pictures and what is picked are Port_Wear.c's. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "Gfx.h"
#include "Motion.h"
#include "Port_CarModel.h"
#include "Port_Skins.h"
#include "Port_Stage.h"
#include "Port_Toppers.h"
#include "Port_Wear.h"
#include "WildCard.h"

enum { MAX_FITS = 48, MAX_ROOFS = 24, MAX_RIDERS = 8, OLD = 900, TRIGGER_GADGET = 4 };

void GX_MeshInvalidate(const void *p, u32 size);

const char g_toppersHelp[] =
    "TOPPERS OF YOUR OWN\r\n"
    "\r\n"
    "Every .glb file here is a topper you can pick after your car, a hat for its roof. In Blender, model it\r\n"
    "standing on the origin, for a car 2 m wide that faces -Y with Z up: half a meter is a quarter of the\r\n"
    "car's width. Then File > Export > glTF 2.0, and save it here. The file's name is the topper's name.\r\n"
    "\r\n"
    "- An object whose name starts with Spin turns about its own upright axis, faster as the car does:\r\n"
    "  a propeller, a siren.\r\n"
    "- What a material is, its name says: Chrome is all reflection, in the material's color. Paint is its\r\n"
    "  picture with a shine over it. Anything else is matte.\r\n"
    "- A picture for the menu: a .png of the same name, 384 x 256 with a clear background is best.\r\n"
    "- A few hundred triangles are plenty.\r\n"
    "\r\n"
    "The game looks here again whenever you open the vehicle select.\r\n";

/* ---- the shapes --------------------------------------------------------------------------------- */

/* A topper at the size of a car. */
typedef struct Fit {
    int topper;                 /* from 1; 0: free */
    f32 size;
    Geometry *shape[2];         /* what stands still, what turns; NULL: it has none */
    f32 pivot[3];
    u32 used;
} Fit;
static Fit s_fit[MAX_FITS];

static void DropFit(Fit *f) {
    int i;

    for (i = 0; i < 2; i++) {
        if (f->shape[i] != NULL) {
            u32 size;
            const void *corners = Port_PropModelCorners(f->shape[i], &size);

            GX_MeshInvalidate(corners, size);
            Port_PropModelLetGo(f->shape[i]);
        }
    }
    SDL_zerop(f);
}

void Port_ToppersForget(void) {
    int i;

    for (i = 0; i < MAX_FITS; i++) {
        DropFit(&s_fit[i]);
    }
}

static const Fit *FitOf(int topper, f32 size) {
    const PortWearModel *m;
    f32 grow[16] = { 0 };
    Fit *f = NULL;
    u32 clock = Port_WearClock();
    int i;

    for (i = 0; i < MAX_FITS; i++) {
        if (s_fit[i].topper == topper && s_fit[i].size == size) {
            s_fit[i].used = clock;
            return &s_fit[i];
        }
        if (f == NULL || (f->topper != 0 && (s_fit[i].topper == 0 || s_fit[i].used < f->used))) {
            f = &s_fit[i];
        }
    }
    if (f->topper != 0 && clock - f->used < OLD) {
        return NULL;            /* (all in use) */
    }
    DropFit(f);
    f->topper = topper;
    f->size = size;
    f->used = clock;
    m = Port_WearModelOf(Port_WearWare(PORT_WEAR_TOPPER, topper));
    if (m != NULL) {
        grow[0] = grow[5] = grow[10] = size;
        grow[15] = 1.0f;
        f->shape[0] = Port_PropModelShape(m->model, grow, m->surface, 0);
        if (Port_PropModelSpins(m->model, f->pivot)) {
            for (i = 0; i < 3; i++) {
                f->pivot[i] *= size;
            }
            f->shape[1] = Port_PropModelShape(m->model, grow, m->surface, 1);
        }
    }
    return f;
}

/* ---- the spots --------------------------------------------------------------------------------------- */

/* Where the shape alone doesn't say it well: by the car's number, how far along the car (forward from its middle), and how much
 * higher than the shape there, in car widths. */
static const struct {
    int car;
    f32 z, up;
} s_spots[] = {
    { 20, 0.4f, 0.075f },           /* Splittin' Image: between its two canopies */
    { 22, -1.2f, 0.0f },            /* Hyperliner: the roof, not the wing over it */
    { 29, 0.2f, 0.0f },             /* Shadow Jet: the canopy, not the deck behind it */
};

/* By the car's record: measured once for each time it is loaded. */
typedef struct Spot {
    const void *info, *model;
    int car, ok;                    /* car: its number */
    u32 used;
    PortCarRoof roof;
} Spot;
static Spot s_roof[MAX_ROOFS];

static const Spot *SpotOf(const CarAInfo *ci, const void *model, int car) {
    const f32 *gadget = NULL;
    Spot *s = &s_roof[0];
    u32 i, j;

    for (i = 0; i < MAX_ROOFS; i++) {
        if (s_roof[i].info == ci && s_roof[i].model == model && s_roof[i].car == car) {
            s_roof[i].used = Port_WearClock();
            return &s_roof[i];
        }
        s = s_roof[i].used < s->used ? &s_roof[i] : s;
    }
    SDL_zerop(s);
    s->info = ci;
    s->model = model;
    s->car = car;
    s->used = Port_WearClock();
    for (j = 0; ci->numSlaves > 0 && j < GETP(ci->slaves)[0].count && GETP(GETP(ci->slaves)[0].list.triggers) != NULL; j++) {
        const SlaveTrigger *t = &GETP(GETP(ci->slaves)[0].list.triggers)[j];

        gadget = t->type == TRIGGER_GADGET && t->id == 0 ? &t->pos.x : gadget;
    }
    for (i = 0; i < SDL_arraysize(s_spots) && s_spots[i].car != car; i++) {
    }
    s->ok = Port_CarRoof(ci, gadget, i < SDL_arraysize(s_spots) ? &s_spots[i].z : NULL, &s->roof);
    s->roof.at[1] += i < SDL_arraysize(s_spots) ? s_spots[i].up * s->roof.wide : 0.0f;
    if (SDL_getenv("HWVX_RIMLOG") != NULL) {
        Port_Log("toppers: car %d: bone %d, at %.2f %.2f %.2f, roof %.2f to %.2f, tilt %.2f, width %.2f", car, s->roof.bone, (double)s->roof.at[0],
                 (double)s->roof.at[1], (double)s->roof.at[2], (double)s->roof.back, (double)s->roof.front, (double)s->roof.tilt, (double)s->roof.wide);
        Port_Log("toppers:   gadget at %.2f, aside %.2f %.2f, tilt %.2f", gadget != NULL ? (double)gadget[2] : 0.0, (double)s->roof.aside[1],
                 (double)s->roof.aside[2], (double)s->roof.asideTilt);
    }
    return s;
}

int Port_TopperPlace(const CarA *car, const Matrix4 *bones, f32 *at) {
    const CarAInfo *ci = GETP(car->vehicleIface);
    const Spot *s;
    Vector4 in __attribute__((aligned(16))) = { 0.0f, 0.0f, 0.0f, 1.0f }, out __attribute__((aligned(16)));
    int i;

    for (i = 0; i < MAX_ROOFS; i++) {           /* (measured again: it may be another by now) */
        if (s_roof[i].info == ci) {
            SDL_zero(s_roof[i]);
        }
    }
    s = SpotOf(ci, GETP(((MotionAnim *)GETP(car->motionState.model))->rigid), Port_SkinsCarNumber(ci));
    if (!s->ok || bones == NULL) {
        return 0;
    }
    SDL_memcpy(&in.x, s->roof.at, sizeof(s->roof.at));
    XformVec((Matrix4 *)&bones[s->roof.bone], &in, &out);
    SDL_memcpy(at, &out.x, 3 * sizeof(f32));
    return 1;
}

int Port_TopperFits(int car) {
    int i;

    for (i = 0; i < MAX_ROOFS; i++) {
        if (s_roof[i].info != NULL && s_roof[i].car == car && !s_roof[i].ok) {
            return 0;
        }
    }
    return 1;
}

/* ---- the spring ----------------------------------------------------------------------------------------- */

typedef struct Rider {              /* of a car in the race */
    const CarA *car;
    f32 vel[3];                     /* the car's, the last time */
    f32 lean[3], speed[3];          /* to the side, forward (radians), and how much it is pressed down */
    f32 turned;                     /* what spins */
    f32 aside;                      /* 1: a gadget is out, and it has made room */
    int known;
} Rider;
static Rider s_rider[MAX_RIDERS];

static Rider *RiderOf(const CarA *car) {
    int who = Port_SkinsWhoseCar(car);

    return who >= 0 && who < MAX_RIDERS ? &s_rider[who] : NULL;
}

void Port_ToppersMoved(const CarA *car) {
    extern f32 g_fDeltaTimeSec;
    const Vector4 *axis = car->base.axis;
    f32 dt = SDL_min(g_fDeltaTimeSec, 0.05f), push[3], a[3], v;
    Rider *r;
    int i, k;

    if (Port_WearCount(PORT_WEAR_TOPPER) == 0 || dt <= 0.0f || (r = RiderOf(car)) == NULL) {
        return;
    }
    if (r->car != car) {
        SDL_zerop(r);
        r->car = car;
    }
    a[0] = car->base.vel.x - r->vel[0];
    a[1] = car->base.vel.y - r->vel[1];
    a[2] = car->base.vel.z - r->vel[2];
    r->vel[0] = car->base.vel.x;
    r->vel[1] = car->base.vel.y;
    r->vel[2] = car->base.vel.z;
    v = SDL_sqrtf(r->vel[0] * r->vel[0] + r->vel[1] * r->vel[1] + r->vel[2] * r->vel[2]);
    r->turned = SDL_fmodf(r->turned + dt * (2.0f + SDL_min(v * 0.12f, 24.0f)), 2.0f * SDL_PI_F);
    {
        const WildCardRack *rack = (const WildCardRack *)ThingManagerList_GetByType(&((CarA *)car)->motionState.slaves, THING_TYPE_WILDCARD_RACK);
        int out = rack != NULL && GETP(rack->slots[rack->cur].motion.model) != NULL;

        r->aside = SDL_clamp(r->aside + (out ? dt : -dt) * 3.5f, 0.0f, 1.0f);
    }
    if (!r->known || a[0] * a[0] + a[1] * a[1] + a[2] * a[2] > 200.0f * 200.0f) {
        r->known = 1;               /* (put somewhere else) */
        return;
    }
    /* what the car's push does to it, against the car */
    push[0] = (a[0] * axis[0].x + a[1] * axis[0].y + a[2] * axis[0].z) / dt;
    push[1] = (a[0] * axis[2].x + a[1] * axis[2].y + a[2] * axis[2].z) / dt;
    push[2] = (a[0] * axis[1].x + a[1] * axis[1].y + a[2] * axis[1].z) / dt;
    for (i = 0; i < 3; i++) {
        f32 force = SDL_clamp(push[i], -400.0f, 400.0f) * (i == 2 ? 0.16f : 0.13f);

        for (k = 0; k < 4; k++) {   /* a spring, in steps short enough */
            r->speed[i] += (force - r->lean[i] * 260.0f - r->speed[i] * 9.0f) * dt / 4.0f;
            r->lean[i] += r->speed[i] * dt / 4.0f;
        }
        r->lean[i] = SDL_clamp(r->lean[i], -0.3f, 0.3f);
    }
}

/* ---- drawing it ---------------------------------------------------------------------------------------------- */

static struct {
    const Fit *fit;
    const Spot *spot;
    Matrix4 at __attribute__((aligned(16)));        /* in the bone's space */
    f32 turned;
} s_now;

void Port_TopperCarBegin(CarA *car) {
    const CarAInfo *ci;
    const Rider *r;
    f32 side, ahead, tall, ss, cs, sa, ca, aside, way;
    int topper, number, i;

    s_now.fit = NULL;
    if (car == NULL || Port_WearCount(PORT_WEAR_TOPPER) == 0 || Port_SkinsWhoseCar(car) < 0 || GETP(car->motionState.model) == NULL ||
        (number = Port_SkinsCarNumber(ci = GETP(car->vehicleIface))) < 0) {
        return;
    }
    s_now.spot = SpotOf(ci, GETP(((MotionAnim *)GETP(car->motionState.model))->rigid), number);     /* (measured whatever it wears) */
    topper = Port_WearOn(PORT_WEAR_TOPPER, car);
    if (topper == 0 || !s_now.spot->ok) {
        return;
    }
    r = RiderOf(car);
    r = r != NULL && r->car == car ? r : NULL;
    aside = SDL_getenv("HWVX_TOPPER_ASIDE") != NULL ? 1.0f : r != NULL ? r->aside : 0.0f;
    way = aside * aside * (3.0f - 2.0f * aside);
    s_now.fit = FitOf(topper, s_now.spot->roof.wide / 2.0f * (aside > 0.5f ? 0.75f : 1.0f));
    s_now.turned = r != NULL ? r->turned : (f32)(SDL_GetTicks() % 3000) / 3000.0f * 2.0f * SDL_PI_F;
    side = r != NULL ? r->lean[0] : 0.0f;                       /* pushed to the left (+x) it leans to the right */
    ahead = (r != NULL ? -r->lean[1] : 0.0f) + s_now.spot->roof.tilt + (s_now.spot->roof.asideTilt - s_now.spot->roof.tilt) * way;
    tall = 1.0f - (r != NULL ? r->lean[2] : 0.0f);
    ss = SDL_sinf(side);
    cs = SDL_cosf(side);
    sa = SDL_sinf(ahead);
    ca = SDL_cosf(ahead);
    /* its axes: about z by side, then about x by ahead */
    s_now.at.v[0].x = cs;
    s_now.at.v[0].y = ss * ca;
    s_now.at.v[0].z = ss * sa;
    s_now.at.v[1].x = -ss * tall;
    s_now.at.v[1].y = cs * ca * tall;
    s_now.at.v[1].z = cs * sa * tall;
    s_now.at.v[2].x = 0.0f;
    s_now.at.v[2].y = -sa;
    s_now.at.v[2].z = ca;
    s_now.at.v[0].w = s_now.at.v[1].w = s_now.at.v[2].w = 0.0f;
    for (i = 0; i < 3; i++) {
        (&s_now.at.v[3].x)[i] = s_now.spot->roof.at[i] + (s_now.spot->roof.aside[i] - s_now.spot->roof.at[i]) * way;
    }
    s_now.at.v[3].y += s_now.spot->roof.wide * 0.22f * SDL_sinf(aside * SDL_PI_F);         /* (a hop) */
    s_now.at.v[3].w = 1.0f;
}

int Port_TopperPiece(int k, const Matrix4 *bones, struct Geometry **shape, Matrix4 *mtx) {
    Matrix4 local __attribute__((aligned(16)));
    const Fit *f = s_now.fit;

    if (f == NULL || bones == NULL) {
        return 0;
    }
    k += k == 0 && f->shape[0] == NULL;             /* (all of it turns) */
    if (k > 1 || f->shape[k] == NULL) {
        return 0;
    }
    local = s_now.at;
    if (k == 1) {
        Matrix4 turn __attribute__((aligned(16)));
        f32 s = SDL_sinf(s_now.turned), c = SDL_cosf(s_now.turned);

        SDL_zero(turn);
        turn.v[0].x = turn.v[2].z = c;
        turn.v[0].z = -s;
        turn.v[2].x = s;
        turn.v[1].y = turn.v[3].w = 1.0f;
        turn.v[3].x = f->pivot[0] - (f->pivot[0] * c + f->pivot[2] * s);
        turn.v[3].z = f->pivot[2] - (f->pivot[2] * c - f->pivot[0] * s);
        MultiplyMatrix(&turn, &s_now.at, &local);
    }
    MultiplyMatrix(&local, (Matrix4 *)&bones[s_now.spot->roof.bone], mtx);
    *shape = f->shape[k];
    return 1;
}

void Port_TopperCarEnd(void) {
    s_now.fit = NULL;
}
