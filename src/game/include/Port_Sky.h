/* What the time of day, the weather and the lights share (Port_Daylight.c, Port_Weather.c, Port_CarLights.c).
 * Port-only. */
#ifndef PORT_SKY_H
#define PORT_SKY_H

#include "common.h"

/* An hour's light. Colours 0..1, as a vertex's: the texture times this is what shows. */
typedef struct Look {
    const char *name;
    f32 azimuth, height;        /* where the sun (at night: the moon) is, degrees */
    f32 sun[3];
    f32 sky[3];                 /* light from all of the sky, on what sees all of it */
    f32 ground[3];              /* and what comes back up from the ground */
    f32 lamps;                  /* how much of the world's own lamps shows */
    f32 inside[3];              /* the tint of a place that sees no sky */
    f32 fog[3];                 /* without a picture's */
    f32 fogNear, fogFar;        /* of the world's own */
    f32 shine;
    f32 dark;                   /* how much the lamps' own glow shows, 0..1 */
} Look;

/* What the weather makes of it. */
typedef struct Weather {
    const char *name;
    f32 cover;                  /* how much of the sky is one cloud */
    f32 sun, dim;               /* how much of the sun and of the sky's light comes through */
    f32 tint[3];                /* the colour of its air, over the time's grey */
    f32 fogNear, fogFar;        /* units, at strength 1 */
    f32 overhead;               /* how much of the sky straight up its air hides (at the horizon: all) */
    f32 snow;                   /* how thick it lies (snow, sand), */
    f32 lying[3];               /* and its colour */
    f32 wet;
    /* what falls or blows */
    int drops;
    f32 fall, wind, reach;      /* units a second; how far round the camera */
    f32 size, streak, alpha, sway;
    int puffs;                  /* clouds of dust or smoke, near the camera */
    f32 puffSize, puffAlpha;
} Weather;

const Weather *Port_WeatherNamed(const char *name);
/* The level's: NULL for none. strength about 1; from: where the wind comes from, degrees. */
void Port_WeatherSet(const Weather *w, f32 strength, f32 from);
/* It is on, in this world: its kind, strength (0 when none). */
const Weather *Port_WeatherNow(f32 *strength);
/* In the current window's view, after the world and before what is flat on the screen. */
void Port_WeatherDraw(void);
/* The mixer's: n stereo samples at 48000 added. */
void Port_WeatherMix(float *out, int n);

/* The world as read (Port_Daylight.c): only while a time of day, a mood or a weather is on. */
int Port_SkyRead(void);
f32 Port_SkyNearest(const f32 *o, const f32 *d, f32 far);
/* The height of the highest thing over a place: what falls stops there. */
f32 Port_SkyRoof(f32 x, f32 z);
/* The grey of the hour, 0..1, and the fog's colour now. */
f32 Port_SkyGrey(void);
const f32 *Port_SkyAir(void);
int Port_SkyHas(void);          /* the world has one */
/* Snow lying on the world, in the current window's view: after what is solid, before what is see-through. */
void Port_SkySnow(void);

/* A lamp: one of the world's light volumes that cars are lit by, or one of the level's own. */
typedef struct SkyLamp {
    f32 pos[3], reach;          /* how far it shines on the world */
    f32 rgb[3];                 /* 0..255 */
    u8 own;                     /* the level's own: 1, 2 with a glow */
} SkyLamp;
const SkyLamp *Port_SkyLamps(u32 *num);
const SkyLamp *Port_SkyMine(u32 *num);     /* the level's own (own 2: with a glow of its own) */

/* How dark it is at a place, 0..1: whether a car there has its lamps on. */
f32 Port_SkyDark(const f32 *pos);
/* How much the world's lamps glow in this hour, 0..1. */
f32 Port_SkyGlow(void);
/* The snow in a lamp's beam: Port_SkySnow's, with what Port_Lights.c has set up. lo, hi: the beam's box. */
void Port_SkySnowLit(const f32 *lo, const f32 *hi);
int Port_LightsSetting(void);

/* Cars' lamps (Port_Lights.c), in the current window's view: their light on what is solid, and the glows. */
void Port_LightsCast(void);
void Port_LightsGlow(void);
void Port_LightsForget(void);   /* the world and its cars are gone */

/* Render_Geometry_.c: while a beam is set, Render_Geometry adds its light to what is drawn there already, instead of
 * drawing it. across, along: texture coordinates of the beam's two pictures from a place in the world. */
typedef struct LitBeam {
    f32 across[3][4], along[3][4];
    GXColor color, sheen;       /* on white, and on black */
} LitBeam;
void Port_RenderLit(const LitBeam *beam);
void Port_RenderLitSnow(const f32 *colour);

/* Small pictures of the port's own (RGBA, top row first; made once): texture handles. */
enum { PORT_PIC_DOT, PORT_PIC_PUFF, PORT_PIC_SNOW, PORT_PIC_BEAM, PORT_PIC_RAMP, PORT_PIC_RING, PORT_PIC_HALO, PORT_PIC_COUNT };
u16 Port_SkyPicture(int pic);

#endif
