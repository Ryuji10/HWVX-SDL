/* Skins' textures (gx_skin.h): a short list for each skin, a car has few. */
#include <SDL3/SDL.h>
#include "gx_skin.h"

typedef struct SkinTex {
    u32 image;
    int file;
    const GXTexMod *mod;
    void *owner;
} SkinTex;

typedef struct SkinTexs {
    SkinTex *t;
    int count, cap;
} SkinTexs;

static SkinTexs s_skins[GX_MAX_SKINS + 1];
static const GXTexMod *s_all[GX_NITRO_SKINS + 1];      /* of the skins past those */
u32 g_gxSkin;

static u32 s_slots[128];

u8 GX_SkinSlot(void) {
    static u8 next;
    u8 i;

    if (g_gxSkin == 0) {
        return 0;
    }
    for (i = 1; i < 128; i++) {
        if (s_slots[i] == g_gxSkin) {
            return i;
        }
    }
    next = (u8)(next % 127 + 1);
    s_slots[next] = g_gxSkin;
    return next;
}

void GX_SkinUse(u8 slot) {
    g_gxSkin = s_slots[slot & 127];
}

void GX_SkinSet(u32 skin, void *image, int file, const GXTexMod *mod, void *owner) {
    SkinTexs *s;
    u32 h = HND(image);
    int i;

    if (skin == 0 || skin > GX_MAX_SKINS || image == NULL) {
        return;
    }
    s = &s_skins[skin];
    for (i = 0; i < s->count && s->t[i].image != h; i++) {
    }
    if (i == s->cap) {
        SkinTex *t = SDL_realloc(s->t, (size_t)(s->cap + 8) * sizeof(*t));

        if (t == NULL) {
            return;
        }
        s->t = t;
        s->cap += 8;
    }
    s->t[i].image = h;
    s->t[i].file = file;
    s->t[i].mod = mod;
    s->t[i].owner = owner;
    if (i == s->count) {
        s->count++;
    }
}

void GX_SkinClear(void *owner) {
    int k, i;

    for (k = 1; k <= GX_MAX_SKINS; k++) {
        SkinTexs *s = &s_skins[k];

        for (i = 0; i < s->count;) {
            if (owner == NULL || s->t[i].owner == owner) {
                s->t[i] = s->t[--s->count];
            } else {
                i++;
            }
        }
    }
}

void GX_SkinAll(u32 skin, const GXTexMod *mod) {
    if (skin > GX_MAX_SKINS && skin <= GX_MAX_SKINS + GX_NITRO_SKINS) {
        s_all[skin - GX_MAX_SKINS] = mod;
    }
}

void GX_TexObjSetSkin(GXTexObj *obj, u32 skin) {
    obj->dummy[3] = (obj->dummy[3] & 0xFFFF) | skin << 16;
}

int GX_SkinFind(u32 skin, u32 image, int *file, const GXTexMod **mod) {
    const SkinTexs *s;
    int i;

    if (skin > GX_MAX_SKINS) {
        *file = -1;
        *mod = skin <= GX_MAX_SKINS + GX_NITRO_SKINS ? s_all[skin - GX_MAX_SKINS] : NULL;
        return *mod != NULL;
    }
    s = &s_skins[skin];
    for (i = 0; i < s->count; i++) {
        if (s->t[i].image == image) {
            *file = s->t[i].file;
            *mod = s->t[i].mod;
            return 1;
        }
    }
    return 0;
}
