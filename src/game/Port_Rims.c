/* Rims (Port_Rims.h). Port-only file.
 *
 * A car's wheels are rigid parts of its model, each on a bone of its own (Port_CarWheels). A rim picked for the car is
 * drawn in their place: the file's shape, made once for each size of wheel it goes on, a mirror image for the right
 * side. The parts themselves stay as they are, so another car of the same kind in the race keeps its own.
 *
 * The files, their pictures and what is picked are Port_Wear.c's. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "Gfx.h"
#include "Motion.h"
#include "Port_CarModel.h"
#include "Port_Rims.h"
#include "Port_Skins.h"
#include "Port_Wear.h"

enum { MAX_FITS = 256, MAX_WHEELS = 8, MAX_SETS = 24, OLD = 900 };

void GX_MeshInvalidate(const void *p, u32 size);

const char g_rimsHelp[] =
    "RIMS OF YOUR OWN\r\n"
    "\r\n"
    "Every .glb file here is a rim you can pick after your car, on the rim select. In Blender, model\r\n"
    "one whole wheel, tire and all: a left wheel of a car that faces -Y with Z up, so its axle lies along X\r\n"
    "and its outside faces +X. Any size will do: the game makes it as large as the car's own wheels.\r\n"
    "Then File > Export > glTF 2.0, and save it here. The file's name is the rim's name.\r\n"
    "\r\n"
    "- What a material is, its name says: Chrome is all reflection, in the material's color. Paint is\r\n"
    "  its picture with a shine over it. Anything else is its picture, or its color, alone.\r\n"
    "- The game's own wheels have 220 to 390 triangles, tire and all.\r\n"
    "- For its picture in the menu, save a PNG with the same name beside it, 3 wide by 2 high\r\n"
    "  (384 x 256) with a see-through background.\r\n"
    "\r\n"
    "The game looks here again whenever you open the vehicle select.\r\n";

/* ---- the wheels ------------------------------------------------------------------------------------ */

/* A rim at the size of a wheel. */
typedef struct Fit {
    int rim, left;              /* rim: from 1; 0 free */
    f32 x[2], radius;
    Geometry *shape;            /* NULL: it can't be made */
    u32 used;
} Fit;
static Fit s_fit[MAX_FITS];

static void DropFit(Fit *f) {
    if (f->shape != NULL) {
        u32 size;
        const void *corners = Port_PropModelCorners(f->shape, &size);

        GX_MeshInvalidate(corners, size);
        Port_PropModelLetGo(f->shape);
    }
    SDL_zerop(f);
}

static Geometry *FitOf(int rim, const PortCarWheel *w) {
    const PortWearModel *m;
    Fit *f, *free_ = NULL;
    u32 clock = Port_WearClock();
    int i;

    for (i = 0; i < MAX_FITS; i++) {
        f = &s_fit[i];
        if (f->rim == rim && f->left == w->left && f->x[0] == w->x[0] && f->x[1] == w->x[1] && f->radius == w->radius) {
            f->used = clock;
            return f->shape;
        }
        if (free_ == NULL || (free_->rim != 0 && (f->rim == 0 || f->used < free_->used))) {
            free_ = f;
        }
    }
    f = free_;
    if (f->rim != 0 && clock - f->used < OLD) {
        return NULL;            /* (all in use: the car's own wheels, then) */
    }
    DropFit(f);
    f->rim = rim;
    f->left = w->left;
    f->x[0] = w->x[0];
    f->x[1] = w->x[1];
    f->radius = w->radius;
    f->used = clock;
    m = Port_WearModelOf(Port_WearWare(PORT_WEAR_RIM, rim));
    if (m != NULL) {
        f->shape = Port_WheelModelFit(m->model, w->x[0], w->x[1], w->radius, w->left, m->surface);
    }
    return f->shape;
}

/* What a frame still being drawn has of them was dropped a while ago: this is between two screens. */
void Port_RimsForget(void) {
    int i;

    for (i = 0; i < MAX_FITS; i++) {
        DropFit(&s_fit[i]);
    }
}

/* A car's wheels, by its record: measured once for each time it is loaded. */
typedef struct Set {
    const void *info, *rigid;
    int car;                        /* its number; -1 not known */
    u32 count, used;
    int num;
    PortCarWheel wheel[MAX_WHEELS];
} Set;
static Set s_set[MAX_SETS];

static const Set *SetOf(const CarAInfo *ci, const MotionAnim *model) {
    int car = Port_SkinsCarNumber(ci), i;
    Set *s = NULL;

    for (i = 0; i < MAX_SETS; i++) {
        if (s_set[i].info == ci && s_set[i].rigid == GETP(model->rigid) && s_set[i].count == model->numRigid && s_set[i].car == car) {
            s_set[i].used = Port_WearClock();
            return &s_set[i];
        }
        if (s == NULL || s_set[i].used < s->used) {
            s = &s_set[i];
        }
    }
    SDL_zerop(s);
    s->info = ci;
    s->rigid = GETP(model->rigid);
    s->count = model->numRigid;
    s->car = car;
    s->used = Port_WearClock();
    s->num = Port_CarWheels(ci, s->wheel, MAX_WHEELS);
    if (SDL_getenv("HWVX_RIMLOG") != NULL) {
        Port_Log("rims: car %d has %d wheels to change", car, s->num);
        for (i = 0; i < s->num; i++) {
            Port_Log("rims:   part %d, bone %d, %s, %.2f to %.2f, radius %.2f", s->wheel[i].first, s->wheel[i].bone, s->wheel[i].left ? "left" : "right",
                     (double)s->wheel[i].x[0], (double)s->wheel[i].x[1], (double)s->wheel[i].radius);
        }
    }
    return s;
}

/* ---- whose, and drawing them --------------------------------------------------------------------------- */

int Port_RimFits(int car) {
    int i;

    for (i = 0; i < MAX_SETS; i++) {
        if (s_set[i].info != NULL && s_set[i].car == car && s_set[i].num == 0) {
            return 0;
        }
    }
    return 1;
}

static struct {
    const Set *set;
    const MotionPart *part;
    int rim;
} s_now;

void Port_RimCarBegin(CarA *car) {
    const MotionAnim *model;
    const CarAInfo *ci;

    s_now.rim = 0;
    Port_WearDrawn();
    if (car == NULL || Port_WearCount(PORT_WEAR_RIM) == 0 || Port_SkinsWhoseCar(car) < 0) {
        return;
    }
    ci = GETP(car->vehicleIface);
    model = (const MotionAnim *)GETP(car->motionState.model);
    if (model == NULL || Port_SkinsCarNumber(ci) < 0) {
        return;
    }
    s_now.set = SetOf(ci, model);       /* (measured whatever it wears: Port_RimFits) */
    s_now.part = GETP(model->rigid);
    s_now.rim = Port_WearOn(PORT_WEAR_RIM, car);
}

struct Geometry *Port_RimPart(u32 i, struct Geometry *own) {
    int w;

    for (w = 0; s_now.rim > 0 && w < s_now.set->num; w++) {
        const PortCarWheel *o = &s_now.set->wheel[w];

        if (s_now.part[i].mtxIndex == (u32)o->bone) {
            Geometry *g = FitOf(s_now.rim, o);

            return g == NULL ? own : i == (u32)o->first ? g : NULL;
        }
    }
    return own;
}

void Port_RimCarEnd(void) {
    s_now.rim = 0;
}
