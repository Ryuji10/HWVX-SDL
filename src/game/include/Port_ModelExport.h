/* The cars as model files (Port_ModelExport.c): hwvx --export-models. Port-only. */
#ifndef PORT_MODELEXPORT_H
#define PORT_MODELEXPORT_H

/* The models folder, with its trailing slash (HWVX_MODELS_DIR, else models/ in the preferences
 * folder); SDL_free it. NULL without one. */
char *Port_ModelsDir(void);

/* Every car of the game being played, and each again in its skins, one .glb each, with the README,
 * the list of them (cars.json) and the Blender script that makes menu pictures of them. How many were
 * written, or -1 (its line "@error ..." is on stdout). */
int Port_ModelExportAll(void);

#endif
