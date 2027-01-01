/* The sounds of the port's gadgets (Port_GadgetSounds.h). Port-only file.
 *
 * None of the game's sounds come with the port, but every player has them. A gadget's file says how to make a sound
 * from the samples of the game's own twelve gadgets:
 *
 *   {"clip": "fire", "at": 0, "volume": 0.9, "file": "fx/launch.wav", "mix": [
 *       {"item": 8, "sound": 1, "speed": 0.55},                  the Jet Boosters' second sample, as slow as they play it
 *       {"item": 11, "sound": 3, "speed": 0.47, "volume": 0.6, "at": 0.02, "length": 0.4, "fade": 0.2}]}
 *
 *   "item"      which gadget: 0 Ripper Wheels (which has none), 1 Armor Repair, 2 Oil Drum, 3 Laser Cannon, 4 Sonic Boom, 5 Atom Blaster,
 *               6 Freon Bomb, 7 Energy Shield, 8 Jet Boosters, 9 Super Zapper, 10 Magnet Mine, 11 Doom Disks
 *   "sound"     which of its samples, from 0
 *   "speed"     1: as it was recorded (the game plays most at about half)
 *   "volume", "at"      how loud, and seconds into the sound
 *   "start", "length", "fade"      seconds of what is heard: skipped, played, and faded out at its end
 *   "low", "high"       nothing above, nothing below (Hz)
 *   "back"      true: backwards
 *
 * What the program's own files (assets/gadgets) are made of is in fx/mixes.jsonc, so a gadget that only names one of
 * them has it too; a "mix" beside a "file" comes first. The packs those samples are in are read once, before the first
 * of these gadgets loads. Where one is missing, the file is played instead. */
#include <SDL3/SDL.h>

#include "common.h"
#include "Voice.h"
#include "Port_GadgetSounds.h"
#include "jsonc.h"

enum { ITEMS = 12, SOUNDS = 16, RATE = 22050, LONGEST = RATE * 4 };

extern s8 g_bSoundLoadingEnabled;

typedef struct Sample {
    s16 *pcm;
    u32 num, rate;
    int wanted;
} Sample;
static Sample s_sample[ITEMS][SOUNDS];
static int s_fetched;

static f32 Of(const JsonNode *x, const char *key, f64 otherwise, f64 lo, f64 hi) {
    return (f32)SDL_clamp(Json_GetNumber(x, key, otherwise), lo, hi);
}

int Port_GadgetMixRead(const JsonNode *list, PortSoundMix *out) {
    const JsonNode *x;

    SDL_zerop(out);
    for (x = list != NULL ? list->child : NULL; x != NULL && out->num < PORT_MIX_PARTS; x = x->next) {
        PortMixPart *p = &out->part[out->num];

        p->item = (int)Json_GetInt(x, "item", -1);
        p->sound = (int)Json_GetInt(x, "sound", -1);
        if (p->item < 0 || p->item >= ITEMS || p->sound < 0 || p->sound >= SOUNDS) {
            out->num = 0;
            return 0;
        }
        p->speed = Of(x, "speed", 1.0, 0.1, 4.0);
        p->volume = Of(x, "volume", 1.0, 0.0, 4.0);
        p->at = Of(x, "at", 0.0, 0.0, 3.0);
        p->start = Of(x, "start", 0.0, 0.0, 3.0);
        p->length = Of(x, "length", 9.0, 0.01, 9.0);
        p->fade = Of(x, "fade", 0.02, 0.0, 3.0);
        p->low = Of(x, "low", 0.0, 0.0, 20000.0);
        p->high = Of(x, "high", 0.0, 0.0, 20000.0);
        p->back = Json_GetInt(x, "back", 0) != 0 || Json_GetNumber(x, "back", 0.0) != 0.0;
        if (s_sample[p->item][p->sound].pcm == NULL) {
            s_sample[p->item][p->sound].wanted = 1;
            s_fetched = 0;
        }
        out->num++;
    }
    return out->num;
}

void Port_GadgetMixSeen(u32 type, u32 id, const void *sfx, u32 count) {
    const SFX *q = sfx;
    u32 i;

    if (type != 2 || id >= ITEMS) {
        return;
    }
    for (i = 0; i < count && i < SOUNDS; i++, q = (const SFX *)(const void *)((const u8 *)q + sizeof(SFX))) {
        Sample *s = &s_sample[id][i];

        if (s->pcm != NULL || !s->wanted || q->bits != 16 || q->length < 64 || q->length > 0x200000 || q->rate < 4000 || q->data == 0) {
            continue;
        }
        if ((s->pcm = SDL_malloc(q->length)) != NULL) {
            SDL_memcpy(s->pcm, PTR(q->data), q->length);
            s->num = q->length / 2;
            s->rate = q->rate;
        }
    }
}

void Port_GadgetMixFetch(void) {
    s8 was = g_bSoundLoadingEnabled;
    int i, k;

    if (s_fetched) {
        return;
    }
    s_fetched = 1;
    for (i = 0; i < ITEMS; i++) {
        int missing = 0;
        s32 slot;

        for (k = 0; k < SOUNDS; k++) {
            missing |= s_sample[i][k].wanted && s_sample[i][k].pcm == NULL;
        }
        if (!missing) {
            continue;
        }
        DataPack_EnableLoadingSounds(0);        /* (they are only copied: Port_GadgetMixSeen) */
        slot = FileStreaming_LoadDataPack("HW_Items", 2, (u32)i, 0);
        if (slot >= 0) {
            FileStreaming_InitializeDataPack((u32)slot, 2, 1);
            FileStreaming_ReleaseDataPack((u32)slot, 2);
        }
        DataPack_EnableLoadingSounds(was);
    }
    for (i = 0; i < ITEMS; i++) {
        for (k = 0; k < SOUNDS; k++) {
            if (s_sample[i][k].wanted && s_sample[i][k].pcm == NULL) {
                Port_Log("gadgets: sound %d of the game's gadget %d isn't there: what is mixed from it is played from a file", k, i);
            }
        }
    }
}

/* One pole each way: enough to take the edge or the weight off a layer. */
static void Filter(f32 *x, int n, f32 low, f32 high) {
    f32 a = low > 0.0f ? 1.0f - SDL_expf(-6.2831853f * low / RATE) : 1.0f, b = high > 0.0f ? 1.0f - SDL_expf(-6.2831853f * high / RATE) : 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
    int i;

    for (i = 0; i < n; i++) {
        y += (x[i] - y) * a;
        w += (y - w) * a;
        z += (w - z) * b;
        x[i] = w - z;
    }
}

s16 *Port_GadgetMix(const PortSoundMix *m, u32 *samples, u32 *rate) {
    f32 *sum = SDL_calloc(LONGEST, sizeof(f32)), *one = SDL_calloc(LONGEST, sizeof(f32)), peak = 0.0f;
    int k, i, total = 0;
    s16 *out = NULL;

    for (k = 0; k < m->num && sum != NULL && one != NULL; k++) {
        const PortMixPart *p = &m->part[k];
        const Sample *s = &s_sample[p->item][p->sound];
        f64 step = (f64)s->rate * p->speed / RATE, from = (f64)p->start * s->rate;
        int n, at = (int)(p->at * RATE), fade = (int)(p->fade * RATE);

        if (s->pcm == NULL) {
            goto done;
        }
        n = (int)(((f64)s->num - 1.0 - from) / step);
        n = SDL_min(n, (int)(p->length * RATE));
        n = SDL_min(n, LONGEST - at);
        if (n < 8) {
            continue;
        }
        for (i = 0; i < n; i++) {
            f64 t = from + (f64)(p->back ? n - 1 - i : i) * step;
            u32 q = (u32)t;
            f32 f = (f32)(t - q);

            one[i] = ((f32)s->pcm[q] * (1.0f - f) + (f32)s->pcm[SDL_min(q + 1, s->num - 1)] * f) / 32768.0f;
        }
        Filter(one, n, p->low, p->high);
        fade = SDL_clamp(fade, 1, n);
        for (i = 0; i < n; i++) {
            f32 g = p->volume * SDL_min(1.0f, (f32)(i + 1) / 24.0f);

            if (i >= n - fade) {
                f32 t = (f32)(n - i) / (f32)fade;

                g *= t * t * (3.0f - 2.0f * t);
            }
            sum[at + i] += one[i] * g;
        }
        total = SDL_max(total, at + n);
    }
    for (i = 0; i < total; i++) {               /* loud parts give way softly, then all of it as loud as it goes */
        f32 v = sum[i], a = SDL_fabsf(v);

        sum[i] = a > 0.7f ? (v < 0.0f ? -1.0f : 1.0f) * (0.7f + 0.5f * (1.0f - SDL_expf(-(a - 0.7f) / 0.5f))) : v;
        peak = SDL_max(peak, SDL_fabsf(sum[i]));
    }
    if (total >= 64 && peak > 1e-3f && (out = SDL_malloc((size_t)total * 2)) != NULL) {
        for (i = 0; i < total; i++) {
            out[i] = (s16)(sum[i] / peak * 31000.0f);
        }
        *samples = (u32)total;
        *rate = RATE;
    }
done:
    SDL_free(sum);
    SDL_free(one);
    return out;
}
