/* The records event sequences (EventSequence.c) are made of: a script's entries, how each places what it
 * makes, and the kinds of object only sequences use. Offsets are the GameCube layout; the asserts keep them
 * that way. */
#ifndef EVENTSEQUENCE_H
#define EVENTSEQUENCE_H

#include <stddef.h>
#include "Thing.h"

/* EventSeqEntry.type, the ones the port's own effects use (EventSeq_Move has them all) */
enum {
    EVENTSEQ_PARTICLES = 1,     /* ParticleInfo */
    EVENTSEQ_PROJECTILES = 2,   /* ProjectileInfo */
    EVENTSEQ_BLAST = 5,         /* BlastInfo */
    EVENTSEQ_SOUND = 10,        /* EventSeqSound */
    EVENTSEQ_WAIT = 15,         /* a: ms, a value */
    EVENTSEQ_PIECES = 29,       /* DebrisPartList */
};

/* A script entry: the kind, its object (a) and how to place it (b). */
typedef struct EventSeqEntry {
    u32 type;                   /* 0x00 EventSeq_Move */
    PTR32(void) a;              /* 0x04 the description spawned, or a value (repeat count, ms) */
    PTR32(struct EventSeqEmit) b; /* 0x08 */
} EventSeqEntry;

typedef struct EventSeqScript {
    u32 count;
    PTR32(EventSeqEntry) entries;
} EventSeqScript;

/* How many things an entry spawns and where: random count, speed and spin;
 * an offset (offsetType: 1 a box, 2 advanced) and a direction (dirType).
 * "Point" entries (lights, sounds, blasts...) read 0x18-0x1C differently. */
typedef struct EventSeqEmit {
    s32 countBase;              /* 0x00 */
    s32 countRange;             /* 0x04 */
    f32 speedBase;              /* 0x08 */
    f32 speedRange;             /* 0x0C */
    f32 spinBase;               /* 0x10 */
    f32 spinRange;              /* 0x14 */
    union {
        struct {
            f32 extraBase;      /* 0x18 per entry kind: gravity, life... */
            f32 extraRange;     /* 0x1C */
        };
        struct {
            u8 worldSpace;      /* 0x18 point entries: offset not rotated */
            u8 randomOffset;    /* 0x19 add a random offset from offsetRange */
            u8 pad1A[2];        /* 0x1A */
            PTR32(f32) offsetRange; /* 0x1C min/max x, y, z */
        };
    };
    u8 inheritVel;              /* 0x20 add the sequence's velocity... */
    u8 offsetType;              /* 0x21 */
    u8 dirType;                 /* 0x22 */
    u8 pad23;                   /* 0x23 */
    f32 inheritScale;           /* 0x24 ...times this */
    PTR32(void) offsetData;     /* 0x28 */
    PTR32(void) dirData;        /* 0x2C */
} EventSeqEmit;

_Static_assert(offsetof(EventSeqEmit, worldSpace) == 0x18, "EventSeqEmit.worldSpace");
_Static_assert(offsetof(EventSeqEmit, offsetRange) == 0x1C, "EventSeqEmit.offsetRange");
_Static_assert(offsetof(EventSeqEmit, inheritScale) == 0x24, "EventSeqEmit.inheritScale");
_Static_assert(offsetof(EventSeqEmit, dirData) == 0x2C, "EventSeqEmit.dirData");

/* What a blast does to the things it reaches (BlastInfo.damage). */
typedef struct BlastDamage {
    u8 targets;                 /* 0x00 & 1: cars, 2: statics, 4: dynamics (also ray-collided things) */
    u8 occluded;                /* 0x01 the terrain shields */
    u8 pad02;                   /* 0x02 */
    u8 effect;                  /* 0x03 on cars: 2-6 stop a slave weapon (5 also repairs) */
    u8 pad04[8];                /* 0x04 */
    s32 damageType;             /* 0x0C */
    f32 force;                  /* 0x10 */
    u8 pad14[4];                /* 0x14 */
    u32 hitDebris;              /* 0x18 event sequence at each thing hit, 0: none */
} BlastDamage;

/* A "point" script entry's object for kind 5: a blast, flash and rumble. */
typedef struct BlastInfo {
    u8 blast;                   /* 0x00 Blast_Action */
    u8 flash;                   /* 0x01 FlashHolder_Add on things in range */
    u8 rumble[3];               /* 0x02 any: ForceFeedback_Play */
    u8 team;                    /* 0x05 0: spare the owner's things, 2: only them */
    u8 pad06[0x16];             /* 0x06 */
    PTR32(BlastDamage) damage;  /* 0x1C */
    u8 pad20[0x10];             /* 0x20 */
    PTR32(f32) radius;          /* 0x30 inner, outer: full effect inside inner */
} BlastInfo;

_Static_assert(offsetof(BlastDamage, hitDebris) == 0x18, "BlastDamage.hitDebris");
_Static_assert(offsetof(BlastInfo, damage) == 0x1C, "BlastInfo.damage");
_Static_assert(offsetof(BlastInfo, radius) == 0x30, "BlastInfo.radius");

/* Script entry kind 10: a sound. */
typedef struct EventSeqSound {
    u8 type;                    /* 0x00 0: positional with a range, 1: plain sample, else positional */
    u8 pad01[7];                /* 0x01 */
    f32 volume;                 /* 0x08 0-1 */
    f32 pitchMin;               /* 0x0C */
    f32 pitchMax;               /* 0x10 */
    u32 sample;                 /* 0x14 */
    PTR32(f32) range;           /* 0x18 near, far */
} EventSeqSound;

/* EventSeqEmit offset/direction data selecting one axis (0x10: 0/1 +-z,
 * 2/3 +-y, 4/5 +-x), with a scale. */
typedef struct EventSeqDir {
    Vector4 scale;              /* 0x00 */
    u8 axis;                    /* 0x10 */
} EventSeqDir;

/* Script entry kind 29: debris parts flying off from the sequence. */
typedef struct DebrisPartDesc {
    Vector4 dir;                /* 0x00 local launch direction and offset */
    f32 mass;                   /* 0x10 */
    f32 spinMin;                /* 0x14 degrees/s */
    f32 spinMax;                /* 0x18 */
    u32 geometry;               /* 0x1C 0: skipped */
    PTR32(void) slave;          /* 0x20 emitter description attached to it, or NULL */
    u8 pad24[0xC];              /* 0x24 */
} DebrisPartDesc;

typedef struct DebrisPartList {
    s32 lifeBase;               /* 0x00 ms */
    s32 lifeRange;              /* 0x04 */
    u32 count;                  /* 0x08 */
    PTR32(DebrisPartDesc) parts; /* 0x0C */
} DebrisPartList;

_Static_assert(sizeof(DebrisPartDesc) == 0x30, "DebrisPartDesc size");

#endif
