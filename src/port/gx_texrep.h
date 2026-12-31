/* Pictures drawn instead of the game's textures (texture packs,
 * game/Port_TexPack.c): a texture whose pixels start at a registered address
 * is drawn from a PNG file, at the file's own size. The files are read and
 * scaled on threads of their own; until one is ready its texture draws as the
 * game has it. gx_tex.c draws them. */
#ifndef GX_TEXREP_H
#define GX_TEXREP_H

#include "port.h"

#define GX_TEXREP_MAX_SIDE 4096

/* A file read: RGBA8 levels one after the other, each half the one before, in
 * the game's row order (bottom row first). */
typedef struct GXTexRepImage {
    u8 *px;
    int w, h, levels;
    u32 texels;                 /* of all levels */
} GXTexRepImage;

extern u32 g_gxTexReps;         /* how many addresses are registered: 0 costs a draw nothing */

/* The pack's files, by number from 0 (the paths are copied); every address
 * registered before goes. count 0: no pack. */
void GX_TexRepFiles(const char *const *paths, int count);
/* The texture at `image` is drawn from file `file` from now on; owner's all go
 * with GX_TexRepClear (its data pack is released). */
void GX_TexRepSet(void *image, int file, void *owner);
void GX_TexRepClear(void *owner);
/* The file number + 1 for an address, or 0. */
int GX_TexRepFind(u32 image);
/* A file's path. */
const char *GX_TexRepPath(int file);
/* What a file's textures are cached by. */
u32 GX_TexRepKey(int file);
/* The file, if it has been read; else it is asked for, with the alpha of the
 * texture it stands for (aw x ah, malloc'd, NULL: opaque; taken over) for a
 * file that has none of its own, and how the texture is drawn: the files are in the GameCube's
 * colours, the PC's and PS2's textures brighter (gx_tex.c SquareColours). NULL: not yet, or it
 * can't be read. */
enum {
    GX_TEXREP_PLAIN,            /* as stored */
    GX_TEXREP_SQUARED,          /* squared: the file's colours, its smaller levels averaged before that, as there */
    GX_TEXREP_BRIGHT            /* in the PC's own colours: the file's brightened to them */
};
const GXTexRepImage *GX_TexRepTake(int file, u8 *alpha, int aw, int ah, int look);
/* Whether Take would ask for it now (so the alpha is only worked out then). */
int GX_TexRepWants(int file);
/* One picture that is no texture pack's (the sky of a level's time of day, game/Port_Daylight.c): the
 * texture at `image` is drawn from the file at `path`, or from the PNG or JPEG file at `data` (which
 * stays where it is). image NULL: none. Its number is GX_TEXREP_OWN. */
#define GX_TEXREP_OWN 0x4000
void GX_TexRepOwn(void *image, const char *path, const u8 *data, size_t size);
/* Once it has been read: the average colour of its rows y0 .. y1 (0 top, 1 bottom). */
int GX_TexRepOwnRow(f32 y0, f32 y1, u8 rgb[3]);
/* It is on the GPU: the pixels go. They are read again if it comes back. */
void GX_TexRepDone(int file);

#endif
