/* The port's own engine sounds.
 *
 * The game has one short loop per car, played faster as the car speeds up. Here
 * a car has loops of its motor held at seven speeds from idle to the red line,
 * each with the throttle open and shut, made with tools/engines (a simulation
 * of the motor: cylinders, firing order, valves, pipes). Between two speeds the
 * nearer ones are blended, so none is played far from its own pitch.
 *
 * All loops hold whole engine cycles and are read by one crank angle, so what is
 * blended is always the same cylinder firing and never beats. Each second or so
 * the reading moves to another cycle of the loop: they don't repeat audibly.
 *
 * The revs are the game's (CarA.rpm by the car's limit), through a flywheel: they
 * take a moment to rise and fall, a gear change lets off the throttle, and a car
 * pulling away slips its clutch. A turbo's whistle and its valve, and pops in
 * the exhaust when the driver lifts, are made here as they happen.
 *
 * A jet car has loops of its turbine too, over its motor's. The turbine has a speed
 * of its own: it takes its time to spool up with the pedal and longer to run down,
 * through the gear changes, and the turbo is its afterburner.
 *
 * The recordings are in the program (assets/engines, one .ogg per car). A
 * folder with a car's name in engines/ of the preferences folder, or of extras/
 * where the program is, replaces them: files named "idle 900.wav",
 * "on 3000.wav", "off 3000.wav" (.wav or .ogg; the number is the engine speed
 * the recording was made at), each a loop; and "jet 9000.wav" for a turbine. A car
 * of a mod's has its own from the mod ("engine", Port_Mods.c).
 *
 * Where a sound is heard from, how loud and how high by its motion is the
 * game's: the mixer (ax.c) asks for an engine's samples in place of those of
 * the car's engine voice (game/AudioManager.c). */
#include "port_internal.h"
#include "enginesnd.h"
#include "engine_data.h"            /* generated: s_engineFiles (CMakeLists.txt) */
#include "../game/include/Port_Collect.h"   /* Port_ExtrasDir */
#define STB_VORBIS_HEADER_ONLY
#include "../third_party/stb_vorbis.c"
#undef STB_VORBIS_HEADER_ONLY

/* The recordings peak at about 0.6; the game's two loops for a car were 0.2 to 0.35 of full scale together. */
#define LEVEL 1.35f
enum { RATE = 48000, MAX_LOOPS = 24, MAX_BANKS = 80, MAX_ENGINES = 48 };

enum { OFF, ON, JET };              /* throttle shut, open; a turbine's */

typedef struct Loop {
    float rpm, cycles;              /* recorded at; engine cycles in it */
    int len, rate, kind;
    const Sint16 *pcm;
} Loop;

typedef struct Bank {
    char car[64];
    char *own;                      /* a mod's: its folder or .ogg */
    char *file;                     /* that .ogg, to be read into data */
    const unsigned char *data;      /* in the program; NULL: a folder's */
    size_t size;
    char *folder;
    SDL_AtomicInt ready;            /* 1 loaded, -1 can't be */
    Loop loops[MAX_LOOPS];
    int n;
    int on[MAX_LOOPS], off[MAX_LOOPS], numOn, numOff;   /* by speed; the idle is in both */
    int jet[MAX_LOOPS], numJet;
    float idle, red, pops;
    int turbo;
} Bank;

typedef struct Reading {            /* of loops of one shaft: the motor's or the turbine's */
    double phase;                   /* engine cycles */
    int jump, jumpTo;               /* cycles ahead: now, and where the reading moves to */
    float jumpAt, jumpFade;
} Reading;

typedef struct Engine {
    SDL_AtomicInt used;
    int bank;
    volatile float revs, pedal;     /* the game's */
    volatile int gear;
    volatile unsigned flags;
    /* the mixer's */
    float rpm, load, gain;
    float level[MAX_LOOPS];         /* of each loop, at the end of the last piece mixed */
    int lastGear;
    float cut, blip;                /* seconds left of a gear change */
    float hunt;
    Reading motor, turbine;
    float spool, burner;            /* the turbine's speed and its afterburner, 0..1 */
    float boost, valve, valveFreq, flutter;
    float popLoad, popTime[6], pop, popFreq;
    int numPops;
    float bp[2], bq[2], lp;         /* the noise filters */
    float whistle, thump;
    Uint32 rng;
} Engine;

static Bank s_banks[MAX_BANKS];
static int s_numBanks;
static Engine s_engines[MAX_ENGINES];

/* ---- the recordings --------------------------------------------------------------- */

static int BySpeed(const void *a, const void *b) {
    const Loop *x = a, *y = b;

    return x->rpm < y->rpm ? -1 : x->rpm > y->rpm;
}

static void Index(Bank *b) {
    int i;

    SDL_qsort(b->loops, (size_t)b->n, sizeof(Loop), BySpeed);
    b->numOn = b->numOff = b->numJet = 0;
    for (i = 0; i < b->n; i++) {
        if (b->loops[i].kind == ON) {
            b->on[b->numOn++] = i;
        } else if (b->loops[i].kind == OFF) {
            b->off[b->numOff++] = i;
        } else {
            b->jet[b->numJet++] = i;
        }
    }
    if (b->numOn + b->numOff == 0) {
        return;
    }
    if (b->numOff == 0 && b->numOn > 0) {
        b->numOff = b->numOn;
        SDL_memcpy(b->off, b->on, sizeof(b->on));
    }
    if (b->numOn == 0 || b->loops[b->off[0]].rpm < b->loops[b->on[0]].rpm) {    /* the idle, under both */
        SDL_memmove(b->on + 1, b->on, sizeof(b->on[0]) * (size_t)b->numOn);
        b->on[0] = b->off[0];
        b->numOn++;
    }
}

static int KindOf(const char *name) {
    return SDL_strcasecmp(name, "on") == 0 ? ON : SDL_strcasecmp(name, "jet") == 0 ? JET : OFF;
}

/* One of the program's: a stream of all loops, and a list of them in its comments. */
static int LoadPacked(Bank *b) {
    int err = 0, i, n;
    stb_vorbis *v = stb_vorbis_open_memory(b->data, (int)b->size, &err, NULL);
    stb_vorbis_info info;
    stb_vorbis_comment tags;
    Sint16 *pcm;
    const int own = b->n;           /* a turbine from the folder */

    if (v == NULL) {
        return 0;
    }
    info = stb_vorbis_get_info(v);
    tags = stb_vorbis_get_comment(v);
    n = (int)stb_vorbis_stream_length_in_samples(v);
    pcm = SDL_malloc((size_t)(n + 1) * sizeof(Sint16));
    if (pcm != NULL) {
        n = stb_vorbis_get_samples_short_interleaved(v, 1, pcm, n);
    }
    for (i = 0; i < tags.comment_list_length && pcm != NULL; i++) {
        const char *c = tags.comment_list[i], *p;
        char kind[8];
        int rpm, cycles, at, len, used;

        if (SDL_strncasecmp(c, "engine=", 7) == 0) {
            if ((p = SDL_strstr(c, "idle:")) != NULL) b->idle = (float)SDL_atoi(p + 5);
            if ((p = SDL_strstr(c, "red:")) != NULL) b->red = (float)SDL_atoi(p + 4);
            if ((p = SDL_strstr(c, "turbo:")) != NULL) b->turbo = SDL_atoi(p + 6);
            if ((p = SDL_strstr(c, "pops:")) != NULL) b->pops = (float)SDL_atof(p + 5);
        } else if (SDL_strncasecmp(c, "loops=", 6) == 0) {
            for (p = c + 6; b->n < MAX_LOOPS && SDL_sscanf(p, " %7[a-z]:%d:%d:%d:%d%n", kind, &rpm, &cycles, &at, &len, &used) == 5; p += used) {
                if ((own == 0 || KindOf(kind) != JET) && at >= 0 && len > 64 && len <= n && at <= n - len && rpm > 0 && cycles > 0) {
                    Loop l = { (float)rpm, (float)cycles, len, (int)info.sample_rate, KindOf(kind), pcm + at };

                    b->loops[b->n++] = l;
                }
            }
        }
    }
    stb_vorbis_close(v);
    return b->n > 0;
}

static Sint16 *ReadSound(const char *path, int *len, int *rate) {
    size_t size = 0, k = SDL_strlen(path);
    void *file;
    Sint16 *pcm = NULL;

    if (k > 4 && SDL_strcasecmp(path + k - 4, ".wav") == 0) {
        SDL_AudioSpec spec, want;
        Uint8 *buf = NULL, *out = NULL;
        Uint32 bytes = 0;
        int n = 0;

        if (SDL_LoadWAV(path, &spec, &buf, &bytes)) {
            want.format = SDL_AUDIO_S16;
            want.channels = 1;
            want.freq = spec.freq;
            if (SDL_ConvertAudioSamples(&spec, buf, (int)bytes, &want, &out, &n)) {
                pcm = (Sint16 *)out;
                *len = n / 2;
                *rate = spec.freq;
            }
            SDL_free(buf);
        }
    } else if ((file = SDL_LoadFile(path, &size)) != NULL) {
        int ch = 0, n;
        short *all = NULL;

        n = stb_vorbis_decode_memory(file, (int)size, &ch, rate, &all);
        if (n > 0 && ch > 0 && (pcm = SDL_malloc((size_t)n * sizeof(Sint16))) != NULL) {
            int i, c;

            for (i = 0; i < n; i++) {
                int sum = 0;

                for (c = 0; c < ch; c++) {
                    sum += all[i * ch + c];
                }
                pcm[i] = (Sint16)(sum / ch);
            }
            *len = n;
        }
        free(all);
        SDL_free(file);
    }
    return pcm;
}

static SDL_EnumerationResult SDLCALL AddFile(void *userdata, const char *dir, const char *name) {
    Bank *b = userdata;
    char *path = NULL;
    char kind[8];
    int rpm = 0, len = 0, rate = 0;
    Sint16 *pcm;

    if (b->n == MAX_LOOPS || SDL_sscanf(name, "%7[A-Za-z]%*[ _-]%d", kind, &rpm) != 2 || rpm < 100 || rpm > 30000 ||
        (SDL_strcasecmp(kind, "idle") != 0 && SDL_strcasecmp(kind, "on") != 0 && SDL_strcasecmp(kind, "off") != 0 &&
         SDL_strcasecmp(kind, "jet") != 0)) {
        return SDL_ENUM_CONTINUE;
    }
    if (SDL_asprintf(&path, "%s%s", dir, name) >= 0) {
        if ((pcm = ReadSound(path, &len, &rate)) != NULL && len > 64) {
            Loop l = { (float)rpm, (float)len / (float)rate * (float)rpm / 120.0f, len, rate, KindOf(kind), pcm };
            float whole = SDL_roundf(l.cycles);

            if (whole >= 1.0f && SDL_fabsf(whole - l.cycles) < 0.1f) {
                l.cycles = whole;       /* cut to whole cycles, as it should be */
            }
            b->loops[b->n++] = l;
        } else {
            Port_Log("engines: %s can't be read", path);
        }
        SDL_free(path);
    }
    return SDL_ENUM_CONTINUE;
}

static int SDLCALL LoadThread(void *arg) {
    Bank *b = arg;
    int i, motor = 0;

    if (b->folder != NULL) {
        SDL_EnumerateDirectory(b->folder, AddFile, b);
        for (i = 0; i < b->n; i++) {
            if (b->loops[i].kind != JET) {
                b->idle = motor > 0 ? SDL_min(b->idle, b->loops[i].rpm) : b->loops[i].rpm;
                b->red = SDL_max(b->red, b->loops[i].rpm);
                motor++;
            }
        }
        if (motor > 0) {
            Port_Log("engines: %s: %d recordings, %.0f to %.0f rpm", b->folder, b->n, b->idle, b->red);
            if (b->red < b->idle * 2.5f) {      /* one, or near one speed: stretched below and above */
                b->idle *= 0.35f;
                b->red *= 1.5f;
            }
        } else {
            Port_Log(b->n > 0 ? "engines: %s: a turbine for the car's own motor" : "engines: %s has no recordings to use", b->folder);
        }
    }
    if (motor == 0 && b->file != NULL) {
        if ((b->data = SDL_LoadFile(b->file, &b->size)) == NULL || !LoadPacked(b)) {
            Port_Log("engines: %s has no recordings to use", b->file);
        }
        SDL_free((void *)b->data);
        b->data = NULL;
    } else if (motor == 0 && b->data != NULL) {
        LoadPacked(b);
    }
    if (b->n > 0) {
        Index(b);
    }
    SDL_SetAtomicInt(&b->ready, b->numOn > 0 && b->idle > 0.0f && b->red > b->idle ? 1 : -1);
    return 0;
}

static char *FolderIn(char *root, const char *car) {
    char *path = NULL;
    SDL_PathInfo info;

    if (root != NULL && SDL_asprintf(&path, "%sengines/%s/", root, car) >= 0 &&
        !(SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY)) {
        SDL_free(path);
        path = NULL;
    }
    SDL_free(root);
    return path;
}

int Port_EngineFind(const char *car, const char *own) {
    Bank *b;
    SDL_Thread *t;
    SDL_PathInfo info;
    int i;

    if (car == NULL) {
        return -1;
    }
    for (i = 0; i < s_numBanks; i++) {
        if (SDL_strcasecmp(s_banks[i].car, car) == 0 && SDL_strcmp(s_banks[i].own != NULL ? s_banks[i].own : "", own != NULL ? own : "") == 0) {
            return SDL_GetAtomicInt(&s_banks[i].ready) >= 0 ? i : -1;
        }
    }
    if (s_numBanks == MAX_BANKS) {
        return -1;
    }
    b = &s_banks[s_numBanks];
    SDL_strlcpy(b->car, car, sizeof(b->car));
    b->own = own != NULL ? SDL_strdup(own) : NULL;
    for (i = 0; own == NULL && i < (int)SDL_arraysize(s_engineFiles); i++) {
        if (SDL_strcasecmp(s_engineFiles[i].car, car) == 0) {
            b->data = s_engineFiles[i].data;
            b->size = (size_t)(s_engineFiles[i].end - s_engineFiles[i].data);
        }
    }
    b->folder = FolderIn(Port_PrefPath(), car);
    if (b->folder == NULL) {
        b->folder = FolderIn(Port_ExtrasDir(), car);
    }
    if (own != NULL && SDL_GetPathInfo(own, &info)) {
        if (info.type != SDL_PATHTYPE_DIRECTORY) {
            b->file = SDL_strdup(own);
        } else if (b->folder == NULL && SDL_asprintf(&b->folder, "%s/", own) < 0) {
            b->folder = NULL;
        }
    }
    if (b->folder == NULL && b->data == NULL && b->file == NULL) {
        SDL_SetAtomicInt(&b->ready, -1);
    } else if ((t = SDL_CreateThread(LoadThread, "engine", b)) != NULL) {
        SDL_DetachThread(t);
    } else {
        LoadThread(b);
    }
    s_numBanks++;
    return b->folder != NULL || b->data != NULL || b->file != NULL ? s_numBanks - 1 : -1;
}

/* ---- running ------------------------------------------------------------------------ */

int Port_EngineStart(int bank) {
    int i;

    if (bank < 0 || bank >= s_numBanks) {
        return -1;
    }
    for (i = 0; i < MAX_ENGINES; i++) {
        Engine *e = &s_engines[i];

        if (SDL_GetAtomicInt(&e->used) == 0) {
            SDL_zerop(e);
            e->bank = bank;
            e->rng = 0x9E3779B9u * (Uint32)(i + 1) ^ (Uint32)bank * 2654435761u;
            e->motor.phase = (double)(e->rng % 1000) / 7.0;
            e->motor.jumpAt = 0.7f;
            SDL_SetAtomicInt(&e->used, 1);
            return i;
        }
    }
    return -1;
}

void Port_EngineStop(int id) {
    if (id >= 0 && id < MAX_ENGINES) {
        SDL_SetAtomicInt(&s_engines[id].used, 0);
    }
}

void Port_EngineDrive(int id, float revs, float pedal, int gear, unsigned flags) {
    if (id >= 0 && id < MAX_ENGINES) {
        Engine *e = &s_engines[id];

        e->revs = SDL_clamp(revs, 0.0f, 1.1f);
        e->pedal = SDL_clamp(pedal, 0.0f, 1.0f);
        e->gear = gear;
        e->flags = flags;
    }
}

int Port_EngineFailed(int id) {
    return id >= 0 && id < MAX_ENGINES && SDL_GetAtomicInt(&s_banks[s_engines[id].bank].ready) < 0;
}

static float Rand(Engine *e) {      /* 0..1 */
    e->rng = e->rng * 1664525u + 1013904223u;
    return (float)(e->rng >> 8) * (1.0f / 16777216.0f);
}

/* A loop from a crank angle on, added to out. gain ramps from g0 to g1. */
static void Read(const Loop *l, double phase, double step, float g0, float g1, float *out, int n) {
    double cyc = l->cycles, at = SDL_fmod(phase, cyc) / cyc * l->len, by = step / cyc * l->len;
    float dg = (g1 - g0) / (float)n;
    const Sint16 *p = l->pcm;
    int i, len = l->len;

    if (at < 0.0) {
        at += len;
    }
    for (i = 0; i < n; i++) {
        int k = (int)at;
        float t = (float)(at - k), a, b, c, d;

        if (k >= len) {
            k -= len;
            at -= len;
        }
        a = p[k > 0 ? k - 1 : len - 1];
        b = p[k];
        c = p[k + 1 < len ? k + 1 : k + 1 - len];
        d = p[k + 2 < len ? k + 2 : k + 2 - len];
        out[i] += (b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)))) * g0;
        g0 += dg;
        at += by;
    }
}

/* The two loops either side of a speed, and how much of the upper one. */
static float Between(const Bank *b, const int *list, int num, float rpm, int *lo, int *hi) {
    int i = 0;
    float t;

    while (i < num - 2 && rpm >= b->loops[list[i + 1]].rpm) {
        i++;
    }
    *lo = list[i];
    *hi = list[i + 1 < num ? i + 1 : i];
    if (*lo == *hi || rpm <= b->loops[*lo].rpm) {
        return 0.0f;
    }
    t = SDL_logf(rpm / b->loops[*lo].rpm) / SDL_logf(b->loops[*hi].rpm / b->loops[*lo].rpm);
    t = SDL_clamp((t - 0.15f) / 0.7f, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/* How loud each of a list's loops is at a speed, added to `gain`. */
static void Weigh(const Bank *b, const int *list, int num, float rpm, float level, float *gain) {
    int lo, hi;
    float t = Between(b, list, num, rpm, &lo, &hi);
    /* (partly alike, so between a sum of levels and one of powers) */
    float k = level / SDL_sqrtf((1.0f - t) * (1.0f - t) + t * t + 0.9f * t * (1.0f - t));

    gain[lo] += (1.0f - t) * k;
    if (hi != lo) {
        gain[hi] += t * k;
    }
}

/* The turbo's whistle and valve, and the pops: noise and tones as they come. */
static void Extras(const Bank *b, Engine *e, float lift, float dt, float *out, int n) {
    float u = SDL_clamp((e->rpm - b->idle) / (b->red - b->idle), 0.0f, 1.0f);
    int i, k;

    if (b->turbo) {
        float want = e->load * SDL_clamp((u - 0.12f) / 0.4f, 0.0f, 1.0f);

        if (lift > 0.0f && e->boost > 0.35f && e->valve < 0.05f) {      /* the pressure has to go somewhere */
            e->valve = e->boost;
            e->valveFreq = 3400.0f + 900.0f * Rand(e);
            e->flutter = 0.0f;
        }
        e->boost += (want - e->boost) * dt / (want > e->boost ? 0.45f : 0.16f);
    }
    if (lift > 0.0f && b->pops > 0.0f && u > 0.5f && e->numPops == 0) {
        e->numPops = (int)((1.0f + 5.0f * Rand(e)) * b->pops * u + 0.3f);
        e->numPops = SDL_min(e->numPops, 6);
        for (i = 0; i < e->numPops; i++) {
            e->popTime[i] = 0.05f + 0.55f * Rand(e) * Rand(e) + 0.05f * (float)i;
        }
    }
    for (i = 0; i < e->numPops; i++) {
        if ((e->popTime[i] -= dt) <= 0.0f) {
            if (e->load < 0.4f) {
                e->pop = (0.35f + 0.65f * Rand(e)) * (0.5f + 0.5f * b->pops);
                e->popFreq = 70.0f + 60.0f * Rand(e);
                e->thump = 0.0f;
            }
            e->popTime[i] = e->popTime[--e->numPops];
            i--;
        }
    }
    if (e->boost < 0.02f && e->valve < 0.002f && e->pop < 0.002f) {
        return;
    }
    for (k = 0; k < n; k++) {
        float w = Rand(e) * 2.0f - 1.0f, s = 0.0f, f, g;

        if (e->boost >= 0.02f) {    /* a narrow band of noise around a tone, both rising with the pressure */
            f = 2600.0f + 5200.0f * e->boost;
            g = 2.0f * SDL_sinf(3.14159265f * f / RATE);
            e->bp[0] += g * e->bp[1];
            e->bp[1] += g * (w - e->bp[0] - 0.05f * e->bp[1]);
            e->whistle += f / RATE;
            e->whistle -= e->whistle >= 1.0f ? 1.0f : 0.0f;
            s += (e->bp[1] * 0.10f + SDL_sinf(6.2831853f * e->whistle) * 0.22f) * e->boost * e->boost * 0.075f;
        }
        if (e->valve >= 0.002f) {   /* pshh, with a flutter in it */
            f = 900.0f + e->valveFreq * e->valve;
            g = 2.0f * SDL_sinf(3.14159265f * f / RATE);
            e->bq[0] += g * e->bq[1];
            e->bq[1] += g * (w - e->bq[0] - 0.9f * e->bq[1]);
            e->flutter += (17.0f + 14.0f * e->valve) / RATE;
            s += e->bq[1] * e->valve * (0.62f + 0.38f * SDL_sinf(6.2831853f * e->flutter)) * 0.20f;
            e->valve -= e->valve * (1.0f / (0.085f * RATE));
        }
        if (e->pop >= 0.002f) {     /* a crack and a thud */
            e->lp += (w - e->lp) * 0.28f;
            e->thump += e->popFreq / RATE;
            s += (e->lp * 0.85f * e->pop * e->pop + SDL_sinf(6.2831853f * e->thump) * 0.42f * e->pop) * 0.55f;
            e->pop -= e->pop * (1.0f / (0.016f * RATE));
        }
        out[k] += s;
    }
}

/* The loops of one shaft, each at its level. A turbine's (jet) or the motor's. */
static void Play(const Bank *b, Engine *e, Reading *r, const float *level, int jet, double step, float dt, float *out, int n) {
    int i, head;

    /* the reading moves to another part of the loops every second or so */
    r->jumpAt -= dt;
    if (r->jumpFade <= 0.0f && r->jumpAt <= 0.0f) {
        r->jumpTo = r->jump + 3 + (int)(Rand(e) * 23.0f);
        r->jumpFade = 1.0f;
        r->jumpAt = 0.5f + 0.9f * Rand(e);
    }
    for (head = 0; head < 2; head++) {
        static float part[2048];
        float h0 = 1.0f, h1 = 1.0f;
        double at = r->phase + r->jump;

        if (head == 1 && r->jumpFade <= 0.0f) {
            break;
        }
        if (r->jumpFade > 0.0f) {
            float f1 = r->jumpFade - dt / 0.06f;

            f1 = SDL_max(f1, 0.0f);
            h0 = head == 0 ? SDL_sinf(1.5707963f * r->jumpFade) : SDL_cosf(1.5707963f * r->jumpFade);
            h1 = head == 0 ? SDL_sinf(1.5707963f * f1) : SDL_cosf(1.5707963f * f1);
            at = r->phase + (head == 0 ? r->jump : r->jumpTo);
        }
        SDL_memset(part, 0, sizeof(float) * (size_t)n);
        for (i = 0; i < b->n; i++) {    /* each from as loud as it was: whatever the revs did, nothing jumps */
            if ((b->loops[i].kind == JET) == jet && (e->level[i] > 0.0002f || level[i] > 0.0002f)) {
                Read(&b->loops[i], at, step, e->level[i], level[i], part, n);
            }
        }
        for (i = 0; i < n; i++) {
            out[i] += part[i] * (1.0f / 32768.0f) * (h0 + (h1 - h0) * (float)i / (float)n);
        }
    }
    if (r->jumpFade > 0.0f && (r->jumpFade -= dt / 0.06f) <= 0.0f) {
        r->jumpFade = 0.0f;
        r->jump = r->jumpTo;
    }
    for (i = 0; i < b->n; i++) {
        if ((b->loops[i].kind == JET) == jet) {
            e->level[i] = level[i];
        }
    }
    r->phase += step * n;
}

/* A jet car's turbine: slow to run up, slower to run down, and the turbo lights its afterburner. */
static void Turbine(const Bank *b, Engine *e, float revs, float pedal, int burner, float doppler, float dt, float *out, int n) {
    const float lo = b->loops[b->jet[0]].rpm, hi = b->loops[b->jet[b->numJet - 1]].rpm;
    float want = burner ? 1.0f : 0.08f + pedal * (0.22f + 0.45f * revs) + 0.10f * revs, was = e->spool, level[MAX_LOOPS] = { 0 }, rpm;

    e->spool += (want - e->spool) * SDL_min(dt / (burner ? 0.22f : want > e->spool ? 0.55f : 0.9f), 1.0f);
    e->burner += ((burner ? 1.0f : 0.0f) - e->burner) * SDL_min(dt / (burner ? 0.10f : 0.30f), 1.0f);
    rpm = lo * SDL_powf(hi / lo, 0.5f * (was + e->spool));
    Weigh(b, b->jet, b->numJet, rpm, (0.10f + 0.60f * e->spool + 0.22f * e->burner) * e->gain, level);
    Play(b, e, &e->turbine, level, 1, (double)rpm / 120.0 / RATE * doppler, dt, out, n);
}

void Port_EngineMix(int id, float doppler, float *out, int n) {
    Engine *e = id >= 0 && id < MAX_ENGINES ? &s_engines[id] : NULL;
    Bank *b;
    float dt = (float)n / RATE, revs, pedal, want, load, rpm0, lift, k, level[MAX_LOOPS] = { 0 };
    int i, gear;
    unsigned flags;

    SDL_memset(out, 0, sizeof(float) * (size_t)n);
    if (e == NULL || SDL_GetAtomicInt(&e->used) == 0) {
        return;
    }
    b = &s_banks[e->bank];
    if (SDL_GetAtomicInt(&b->ready) != 1) {
        return;
    }
    revs = e->revs;
    pedal = e->pedal;
    gear = e->gear;
    flags = e->flags;
    if (e->rpm == 0.0f) {           /* just started: where it is */
        e->rpm = b->idle + (b->red - b->idle) * 0.95f * SDL_powf(revs, 1.35f);
        e->load = pedal;
        e->lastGear = gear;
    }
    /* a gear change: up, the throttle shuts for a moment; down, it blips */
    if (gear != e->lastGear) {
        if (gear > e->lastGear && pedal > 0.3f) {
            e->cut = 0.13f;
        } else if (gear < e->lastGear && pedal < 0.3f) {
            e->blip = 0.14f;
        }
        e->lastGear = gear;
    }
    load = (flags & PORT_ENGINE_BOOST) ? 1.0f : pedal;
    if (e->cut > 0.0f) {
        e->cut -= dt;
        load = 0.0f;
    } else if (e->blip > 0.0f) {
        e->blip -= dt;
        load = SDL_max(load, 0.7f);
    }
    if (flags & PORT_ENGINE_CREEP) {    /* the clutch slips: it revs before the car moves; held at the start, more */
        revs = SDL_max(revs, (revs < 0.01f ? 0.62f : 0.42f) * pedal);
    }
    /* the game's revs through a flywheel. They are high most of the time, and at the limit all the way down
     * a straight: bent, so that a gear change is a bigger step, and the red line is left to the turbo */
    revs = SDL_powf(revs, 1.35f) * ((flags & PORT_ENGINE_BOOST) ? 1.02f : 0.95f);
    want = b->idle + (b->red - b->idle) * revs;
    rpm0 = e->rpm;
    k = dt / (want > e->rpm ? 0.055f : e->cut > 0.0f ? 0.05f : 0.085f);
    k = (want - e->rpm) * SDL_min(k, 1.0f);
    e->rpm += SDL_clamp(k, -4.0f * b->red * dt, 3.2f * b->red * dt);
    /* never quite steady: it hunts at idle, and the road is felt at speed */
    e->hunt += (Rand(e) - 0.5f) * SDL_sqrtf(dt) * (e->rpm < b->idle * 1.15f ? 0.16f : 0.07f) - e->hunt * dt / 0.35f;
    e->rpm += e->rpm * e->hunt * dt * 6.0f;
    e->load += (load - e->load) * SDL_min(dt / (load > e->load ? 0.045f : 0.06f), 1.0f);
    lift = 0.0f;                    /* off the throttle after a hard pull: the turbo's valve, the pops */
    if (load > 0.6f) {
        e->popLoad += (1.0f - e->popLoad) * SDL_min(dt / 0.35f, 1.0f);
    } else if (load < 0.2f) {
        lift = e->popLoad > 0.6f ? 1.0f : 0.0f;
        e->popLoad = 0.0f;
    }
    e->gain += (1.0f - e->gain) * SDL_min(dt / 0.15f, 1.0f);

    /* by power: the shut one's loops are quieter by themselves */
    Weigh(b, b->on, b->numOn, e->rpm, SDL_sinf(1.5707963f * e->load) * e->gain, level);
    Weigh(b, b->off, b->numOff, e->rpm, SDL_cosf(1.5707963f * e->load) * e->gain, level);
    n = SDL_min(n, 2048);
    Play(b, e, &e->motor, level, 0, (double)(0.5f * (rpm0 + e->rpm)) / 120.0 / RATE * doppler, dt, out, n);
    if (b->numJet > 0) {
        Turbine(b, e, revs, pedal, (flags & PORT_ENGINE_BOOST) != 0, doppler, dt, out, n);
    }
    Extras(b, e, lift, dt, out, n);
    for (i = 0; i < n; i++) {
        out[i] *= LEVEL;
        if (b->numJet > 0 && SDL_fabsf(out[i]) > 0.8f) {     /* two loud things at once: the peaks bend */
            out[i] = SDL_copysignf(1.2f - 0.16f / (SDL_fabsf(out[i]) - 0.4f), out[i]);
        }
    }
}
