/* Texture packs (Port_TexPack.c): a folder of PNG files drawn instead of the
 * game's textures, and the export of every texture to start one from.
 * Port-only. */
#ifndef PORT_TEXPACK_H
#define PORT_TEXPACK_H

/* The texture packs folder, with its trailing slash (HWVX_TEXTUREPACKS_DIR, else
 * texturepacks/ in the preferences folder); SDL_free it. NULL without one. */
char *Port_TexPacksDir(void);
#define PORT_TEXPACK_EXPORT "_exported"         /* in it: the game's own, as exported; never a pack */
#define PORT_TEXPACK_STARTER "My Pack"           /* in it: an empty pack the export makes */

/* The packs there (every folder whose name doesn't start with '_' or '.'), by name;
 * 0 is none ("Original"). Scan reads the folder again. Choose takes effect at once and sets
 * graphics.cfg's texturepack= (HWVX_TEXTUREPACK=NAME overrides it for one run). */
int Port_TexPacksScan(void);
int Port_TexPacksCount(void);
const char *Port_TexPacksName(int i);
int Port_TexPacksChosen(void);
void Port_TexPacksChoose(int i);

/* The game starts: the chosen pack's files are listed. */
void Port_TexPackInit(void);
/* A data pack's textures are set up / let go (as Port_ModsPackLoaded, Port_ModsPackReleased);
 * its archive, type and id. */
void Port_TexPackLoaded(void *dataPack, const char *name, unsigned type, unsigned id);
void Port_TexPackReleased(void *dataPack);
/* The world's packs are set up: they go their own way, not through FileStreaming_InitializeDataPack's. */
void Port_TexPackWorldLoaded(void);

/* The export (hwvx --export-textures; Port_Convert.c and Port_Mix.c walk the packs): Begin, a
 * call for each data pack, and End, which returns how many files were written, or -1 (its line
 * "@error ..." is on stdout). */
int Port_TexPackExportBegin(void);
int Port_TexPackExporting(void);
void Port_TexPackExport(void *dataPack, const char *name, unsigned type, unsigned id);
int Port_TexPackExportEnd(void);

/* The release's car `car` as the vehicle select names it, or NULL. */
const char *Port_TexPackCarName(int car);

#endif
