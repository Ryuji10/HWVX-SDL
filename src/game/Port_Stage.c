/* A car on its own, for what the game hangs on cars (Port_Stage.h). Port-only file. */
#include <SDL3/SDL.h>
#include "common.h"
#include "CarA.h"
#include "Motion.h"
#include "ThingManager.h"
#include "Port_Stage.h"

static CarA s_car __attribute__((aligned(16)));

CarA *Port_StageCar(const CarAInfo *ci, Matrix4 *bones) {
    MotionAnim *model = ci != NULL && GETP(ci->modelRef) != NULL ? GETP(GETP(ci->modelRef)->data) : NULL;
    int i;

    if (model == NULL) {
        return NULL;
    }
    SDL_zero(s_car);
    for (i = 0; i < 3; i++) {
        (&s_car.base.axis[i].x)[i] = 1.0f;
    }
    s_car.base.type = THING_TYPE_CAR;
    s_car.base.health = 1;
    SETP(s_car.vehicleIface, (void *)ci);
    SETP(s_car.motionState.model, model);
    SETP(s_car.motionState.animMatrices, bones);
    return &s_car;
}

int Port_StageIs(const CarA *car) {
    return car == &s_car;
}
