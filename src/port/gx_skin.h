/* Skins (game/Port_Skins.c): textures drawn another way while the car that
 * wears them is drawn. A data pack's textures are the same for every car made
 * from it, so what is drawn instead goes by the skin worn as well as by the
 * texture; gx_tex.c asks as it resolves a draw's textures. */
#ifndef GX_SKIN_H
#define GX_SKIN_H

#include "port.h"
#include "gx_texmod.h"

#define GX_MAX_SKINS 2048

/* The skin what is drawn now wears, 1 on; 0 none, which costs a draw nothing. */
extern u32 g_gxSkin;

/* g_gxSkin in a byte, for the draws that are listed now and drawn later (0..127), and
 * back. A slot is another skin's again once 127 more have been worn. */
u8 GX_SkinSlot(void);
void GX_SkinUse(u8 slot);

/* While skin `skin` is worn, the texture at `image` is drawn from file `file`
 * (gx_texrep.h; -1: as it is, or a texture pack's picture) through mod (NULL:
 * unchanged; not copied). owner's all go with GX_SkinClear (its data pack is
 * released); NULL: everyone's. */
void GX_SkinSet(u32 skin, void *image, int file, const GXTexMod *mod, void *owner);
void GX_SkinClear(void *owner);
/* 1 if `skin` has something for the texture at `image`. */
int GX_SkinFind(u32 skin, u32 image, int *file, const GXTexMod **mod);

#endif
