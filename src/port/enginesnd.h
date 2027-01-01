/* The port's own engine sounds (enginesnd.c): each car's motor as loops recorded at several speeds, on and
 * off the throttle, blended by the revs and the pedal. */
#ifndef PORT_ENGINESND_H
#define PORT_ENGINESND_H

enum { PORT_ENGINE_BOOST = 1, PORT_ENGINE_CREEP = 2 };  /* the car's turbo is on; at a standstill or pulling away */

/* The recordings of a car, by its folder name ("MS-T Suzuka"); -1 without any. own: a mod's for it, the path of
 * a folder of recordings or of one .ogg as in assets/engines, or NULL; the player's folder comes first. Read on
 * a thread: an engine started before that is done is silent until then. */
int Port_EngineFind(const char *car, const char *own);
/* An engine running on them: its id, or -1. Stop: it falls silent and the id is given back. */
int Port_EngineStart(int bank);
void Port_EngineStop(int id);
/* 1: its recordings turned out to be no use. */
int Port_EngineFailed(int id);
/* Every frame: the revs (0 at a standstill, 1 at the car's limit), the pedal 0..1, the gear. */
void Port_EngineDrive(int id, float revs, float pedal, int gear, unsigned flags);
/* The mixer: the next n samples at 48 kHz, played `doppler` times as fast. */
void Port_EngineMix(int id, float doppler, float *out, int n);

#endif
