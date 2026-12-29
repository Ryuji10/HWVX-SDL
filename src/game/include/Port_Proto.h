/* The PS2 prototype's content in the game being played: its import modes
 * (docs/xdl-format/README.md §9.1). Port-only. Port_Proto.c says what each
 * mode brings and how; proto.c (port.h) where the prototype is and which
 * mode the player picked. */
#ifndef PORT_PROTO_H
#define PORT_PROTO_H

#include "port.h"

struct DataPackRef;
struct DataPack;
struct CarA;
struct CarAInfo;
struct InterfaceHudInfo;

/* Port_ContentData.c LoadIdsLock: the prototype's entries in ids.lock as the
 * mode wants them (added, kept "active": false when the mode leaves them
 * out, so their numbers and saves wait). */
void Port_ProtoSyncLock(const char *path);
/* After the registry is set up: the pictures the prototype's entries show
 * (its car select's thumbnails, a pack kept loaded for the run). */
void Port_ProtoInit(void);
/* A prototype pack's references (HW_share, its HW_Cars shared pack) are the
 * prototype's packs too: their names get the prefix. */
void Port_ProtoRefs(struct DataPackRef *refs);
/* Port_ContentPackSource: the pack of a retail pack's number the prototype
 * replaces in mode "replace" (its TOC id, *source its archive), else id
 * with *source = archive unchanged. */
u32 Port_ProtoReplacement(const char *archive, u32 type, u32 id, const char **source);
/* An entry's proto://<archive>/<type>_<id> data link: the id, *source the
 * prototype's archive name ("~HW_Cars"). id itself if the link isn't one. */
u32 Port_ProtoLink(const char *link, u32 type, u32 id, const char **source);
/* A texture of a prototype pack the registry keeps (archive "~HW_IPack",
 * rest "interface_3/texture/19"): its texture id, -1 if none. */
s32 Port_ProtoTexture(const char *archive, const char *rest);
/* Port_TexPack.c: that pack's pictures, if it is loaded, are to be registered (Port_TexPackLoaded);
 * and every prototype pack the game loads in this mode, one after the other, through
 * Port_TexPackExport (Begin before the release's). */
void Port_ProtoThumbsLoaded(void);
/* Gfx_TextureManager_Init: every texture slot was emptied (the title, and each change between the
 * menus and a level), those of that pack too. */
void Port_ProtoTexturesLost(void);
void Port_ProtoExportBegin(void);
void Port_ProtoExport(void);
/* The prototype's car n as the vehicle select names it, without the "*"; *inGame: in this mode, as a
 * car of its own. NULL past its last. */
const char *Port_ProtoCarName(u32 n, int *inGame);
/* FileStreaming_InitializeDataPack: a prototype pack, once fixed up (its
 * cars' camera modes the release has). */
void Port_ProtoPackLoaded(struct DataPack *pack, const char *name, u32 type, u32 id);
/* Port_ProtoCars.c. Loading (LoadDataPack, maybe on the loading thread): a
 * prototype car pack is in, load the release's car the three prototype-only
 * cars are finished with beside it. Shadow, Finish: for a car of a pack fixed
 * up. */
void Port_ProtoCarLoading(struct DataPack *pack, const char *name, u32 type, u32 id);
void Port_ProtoCarShadow(struct DataPack *pack, struct CarAInfo *ci);
void Port_ProtoCarFinish(struct DataPack *pack, struct CarAInfo *ci, const char *name, u32 id);
/* The prototype's debug readouts are on (proto_debughud). */
int Port_ProtoDebugHud(void);
/* LoadWorldProcess, the world pack just loaded (not yet refreshed): a
 * prototype world's records in the release's layout. */
void Port_ProtoWorldLoaded(struct DataPack *pack);
/* CarA_GetInterfaceInfo: a prototype car's x/y/z readout (role 19), when
 * the prototype's debug HUD is on. */
void Port_ProtoHudInfo(struct CarA *car, struct InterfaceHudInfo *info);

#endif
