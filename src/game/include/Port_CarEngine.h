/* A car's engine sound from the port's own recordings (Port_CarEngine.c over port/enginesnd.c). Port-only. */
#ifndef PORT_CARENGINE_H
#define PORT_CARENGINE_H

struct CarA;

/* CarA_Init and the car's release: the source of its engine sound gets one of the port's engines. */
void Port_CarEngineInit(struct CarA *car);
void Port_CarEngineRelease(struct CarA *car);
/* Each frame: 1 if the car has one, and the game's two loops (engine and idle) stay silent. */
int Port_CarEngineUpdate(struct CarA *car);
int Port_CarEngineHas(const struct CarA *car);
/* SoundSource_Set's neighbour (AudioManager.c): a source plays an engine instead of its sample; -1: its sample. */
void SoundSource_PortEngine(s32 index, s32 engine);

#endif
