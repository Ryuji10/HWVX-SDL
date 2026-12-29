/* Colour recipes on textures (mods, docs/xdl-format §8): a texture whose
 * pixels start at a registered address is decoded and drawn through a 3x4
 * colour matrix, the source pixels untouched. game/Port_Mods.c registers
 * them as a pack's textures are set up; gx_tex.c applies them. */
#ifndef GX_TEXMOD_H
#define GX_TEXMOD_H

#include "port.h"

/* A colour for another (skins): what is near `from` in hue, or grey if that is,
 * becomes `to`, its shading kept; the rest stays. Both 0..1, as the GameCube
 * draws them, which is how the exported pictures are (the PC's and PS2's
 * textures are stored brighter). */
typedef struct GXTexPaint {
    f32 from[3], to[3];
    f32 range;      /* degrees of hue */
} GXTexPaint;

typedef struct GXTexMod {
    u32 image;      /* handle of the texture's first level */
    u32 key;        /* of the matrix: part of the texture caches' keys */
    f32 m[12];      /* rows r, g, b; columns r, g, b and an offset (1.0 = full scale) */
    void *owner;
    const GXTexPaint *paint;    /* after the matrix, in order; NULL: none */
    int numPaint;
} GXTexMod;

extern u32 g_gxTexMods;     /* how many are registered: 0 costs a draw nothing */

/* The texture at `image` is drawn through m from now on (replaces one set before). */
void GX_TexModSet(void *image, const f32 m[12], void *owner);
/* Every recipe of an owner (its pack is released). */
void GX_TexModClear(void *owner);
const GXTexMod *GX_TexModFind(u32 image);
/* RGBA8 pixels through the matrix and the paints, alpha kept. bright: they are the
 * PC's or PS2's, as stored. */
void GX_TexModApply(const GXTexMod *mod, u8 *rgba, int w, int h, int bright);
/* mod's key, from its matrix and paints. */
u32 GX_TexModKey(const GXTexMod *mod);

static inline const GXTexMod *GX_TexModFor(u32 image) {
    return g_gxTexMods != 0 ? GX_TexModFind(image) : NULL;
}

#endif
