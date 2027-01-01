/* A car's engine sound from the port's own recordings (port/enginesnd.c).
 *
 * The game gives a car two loops: soundIds[1], its engine, higher and quieter
 * with the revs, and soundIds[0], its idle, played from half to three and a half
 * times its pitch. With the port's engine sounds on, the first one's source plays
 * the port's engine for that car, at one volume and with no pitch of its own (the
 * game still places it: distance, side, the shift in pitch of a car going past),
 * and the second is silent. A mod's car has what its "engine" names (Port_Mods.c),
 * and the game's loops without one. */
#include <SDL3/SDL.h>

#include "common.h"
#include "CarA.h"
#include "Port_BattleAI.h"
#include "Port_CarEngine.h"
#include "Port_Mods.h"
#include "Port_Skins.h"
#include "../port/enginesnd.h"

static struct {
    int engine;                 /* its id + 1 */
    f32 pedal;
} s_of[PORT_SOUND_SOURCES];

static int Slot(const CarA *car) {
    return (u32)car->soundIds[1] < PORT_SOUND_SOURCES ? (int)car->soundIds[1] : -1;
}

void Port_CarEngineInit(CarA *car) {
    int slot = Slot(car), bank, engine;
    const void *info = GETP(car->vehicleIface);
    const char *as;
    char *own = NULL;

    if (slot < 0) {
        return;
    }
    s_of[slot].engine = 0;
    if (!Port_EngineSounds()) {
        return;
    }
    as = Port_ModsCarEngine(Port_CarPackOf(info), &own);
    bank = Port_EngineFind(as != NULL ? as : Port_CarFolderName(info), own);
    SDL_free(own);
    if (bank < 0 || (engine = Port_EngineStart(bank)) < 0) {
        return;
    }
    s_of[slot].engine = engine + 1;
    s_of[slot].pedal = 0.0f;
    SoundSource_PortEngine(slot, engine);
}

int Port_CarEngineHas(const CarA *car) {
    int slot = Slot(car);

    return slot >= 0 && s_of[slot].engine > 0;
}

void Port_CarEngineRelease(CarA *car) {
    int slot = Slot(car);

    if (slot >= 0 && s_of[slot].engine > 0) {
        SoundSource_PortEngine(slot, -1);
        Port_EngineStop(s_of[slot].engine - 1);
        s_of[slot].engine = 0;
    }
}

int Port_CarEngineUpdate(CarA *car) {
    static int log = -1;
    int slot = Slot(car);
    const Player *player = CARA_PLAYER(car);
    f32 maxRpm = GETP(car->vehicleIface)->maxRpm, pitch = 1.0f, volume = 1.0f, silent = 0.0f, revs, pedal = 0.0f;
    unsigned flags = 0;

    if (slot < 0 || s_of[slot].engine == 0) {
        return 0;
    }
    if (Port_EngineFailed(s_of[slot].engine - 1)) {     /* the game's own then: its voice ends here, and starts anew */
        Port_CarEngineRelease(car);
        SoundSource_Set(slot, 0, &silent);
        return 1;
    }
    if (car->transmissionFlags & 0x1000) {      /* turbo: the wheels turn faster for the same engine speed */
        flags |= PORT_ENGINE_BOOST;
        if (GETP(car->vehicleIface)->turboRpmScale > 1.0f) {
            maxRpm *= GETP(car->vehicleIface)->turboRpmScale;
        }
    }
    revs = maxRpm > 0.0f ? _fabs(car->rpm) / maxRpm : 0.0f;
    if (player != NULL) {       /* backwards, the brake is the throttle */
        pedal = (f32)(car->rpm < -1.0f ? player->brake : player->throttle) * (1.0f / 255.0f);
    }
    if (_fabs(car->gradeOrReverse) < 40.0f) {
        flags |= PORT_ENGINE_CREEP;
    }
    Port_EngineDrive(s_of[slot].engine - 1, revs, pedal, (int)car->curveTableIdx, flags);
    if (log < 0) {
        log = SDL_getenv("HWVX_ENGINELOG") != NULL;
    }
    if (log && player != NULL && Player_IsHuman((void *)player)) {     /* for the test player, tools/engines */
        Port_Log("engine: %.4f %.2f %d %u", revs, pedal, (int)car->curveTableIdx, flags);
    }
    SoundSource_Set(slot, 5, &car->base.pos);
    SoundSource_Set(slot, 6, &car->base.vel);
    SoundSource_Set(slot, 1, &pitch);
    SoundSource_Set(slot, 0, &volume);
    if ((u32)car->soundIds[0] != 0xFFFFFFFF) {
        SoundSource_Set(car->soundIds[0], 0, &silent);
    }
    return 1;
}
