/* Vehicle skins (Port_Skins.c): other paint for a car, picked on the vehicle
 * select and kept for each car. A skin is a file in the skins folder that says
 * which colours become which (skin.json's format, README.txt there), or a
 * folder of pictures drawn instead of the car's own. Port-only. */
#ifndef PORT_SKINS_H
#define PORT_SKINS_H

#include <stddef.h>

struct CarA;

/* The skins folder, with its trailing slash (HWVX_SKINS_DIR, else skins/ in the
 * preferences folder), made with its README and the ready-made skins if it isn't there yet;
 * SDL_free it. NULL without one. game: 0 in the launcher, where the game's settings (which beta cars
 * it has) aren't final. */
char *Port_SkinsDir(int game);

/* The game starts: the folder is read. Refresh reads it again if anything in it changed (the
 * vehicle select opens). */
void Port_SkinsInit(void);
void Port_SkinsRefresh(void);

/* Texture packs' side (Port_TexPack.c), which has the list of picture files and
 * goes through a data pack's textures: the skins' pictures, which come after the pack's
 * own from number `first` on; whether car `car` has skins; and one of its pack's
 * textures, by its name in the export ("1"). */
int Port_SkinsFiles(const char ***paths, int first);
int Port_SkinsHas(int car);
void Port_SkinsTexture(int car, const char *tex, void *image, void *dataPack);

/* Player `player`'s (from 1; 0 as 1) skin for a car: its name, NULL as the car comes; how many the car
 * has; the next one, round to none. */
const char *Port_SkinName(int player, int car);
const char *Port_SkinError(int player, int car);   /* what is wrong with it, or NULL */
/* The name is a locked skin's (Port_Collect.h), come to but not worn: how it is opened; else NULL.
 * Leave: the player is at this car now. */
const char *Port_SkinHint(int player, int car);
void Port_SkinLeave(int player, int car);
/* The folder name of the car a CarAInfo is ("MS-T Suzuka"), or NULL (a mod's). */
const char *Port_CarFolderName(const void *info);
/* The number of the pack a car (its CarAInfo) is in: 0 to 32 the game's, then the betas' and mods'; -1 none. */
int Port_CarPackOf(const void *info);
int Port_SkinCount(int car);
/* Skin `at` of a car, from 1 (Port_ModelExport.c). */
typedef struct PortSkinFile {
    u32 number;                 /* what its textures are looked up by (gx_skin.h GX_SkinFind) */
    const char *name;
    const char *error;
    char icon[512];             /* where its picture for the vehicle select goes, in the skins folder */
} PortSkinFile;
int Port_SkinFile(int car, int at, PortSkinFile *out);
int Port_SkinAt(int player, int car);       /* 0 as the car comes, else from 1 */
void Port_SkinNext(int player, int car);

/* The vehicle select's picture of a car, texture `tex`, in the skin player picked: another texture, or
 * tex. */
u16 Port_SkinPicture(int player, int car, u16 tex);

/* What a player's choice for a car is kept by, for others that keep one (Port_Rims.c): whose car it is that is drawn (a
 * player here from 0, -1: nobody's), the number of the car a CarAInfo is, and that car's name in a settings file
 * ("car_3", "beta_1", "own 40 Somethin"; 0: it has none). */
int Port_SkinsWhoseCar(const struct CarA *car);
int Port_SkinsCarNumber(const void *info);
int Port_SkinsCarKey(int car, char *out, size_t size);

/* What is drawn between these is car's, in the skin and on the rims (Port_RimPart) its player picked. */
void Port_SkinCarBegin(struct CarA *car);
void Port_SkinCarEnd(void);

#endif
