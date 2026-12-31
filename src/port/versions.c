/* The game and the editor, do they belong together? (versions.h) */
#include <SDL3/SDL.h>

#include "port.h"
#include "jsonc.h"
#include "versions.h"

#ifndef HWVX_VERSION_STRING
#define HWVX_VERSION_STRING "dev"
#endif

const char *Port_VersionName(void) {
    return HWVX_VERSION_STRING;
}

static char *File(const char *name) {
    char *pref = Port_PrefPath(), *path = NULL;

    if (pref != NULL) {
        SDL_asprintf(&path, "%s%s", pref, name);
        SDL_free(pref);
    }
    return path;
}

static JsonNode *Read(const char *name) {
    char *path = File(name), *text, err[160];
    size_t size = 0;
    JsonNode *doc;

    text = path != NULL ? SDL_LoadFile(path, &size) : NULL;
    doc = text != NULL ? Json_Parse(text, size, err, sizeof(err)) : NULL;
    SDL_free(text);
    SDL_free(path);
    return doc;
}

const char *Port_VersionNotice(void) {
    static char said[360];
    static int looked;
    JsonNode *doc;

    if (!looked) {
        looked = 1;
        if ((doc = Read("edited-with.json")) != NULL && Json_GetInt(doc, "edition", 0) > PORT_EDITION) {
            SDL_snprintf(said, sizeof(said), "You used a newer editor (%s) than this game (%s) knows. Some of what you made may be missing: get the newest download.",
                         Json_GetString(doc, "editor", "?"), HWVX_VERSION_STRING);
        }
        Json_Free(doc);
    }
    return said[0] ? said : NULL;
}

void Port_VersionPlayed(int ask) {
    JsonNode *was = Read("played-with.json"), *with = Read("edited-with.json");
    JsonWriter w;
    const char *notice = Port_VersionNotice(), *editor = Json_GetString(with, "editor", ""), *base = SDL_GetBasePath();
    char *path = File("played-with.json");

    if (notice != NULL) {
        Port_Log("versions: %s", notice);
    }
    if (path != NULL) {
        Jw_Init(&w);
        Jw_BeginObject(&w, NULL, 0);
        Jw_String(&w, "game", HWVX_VERSION_STRING);
        Jw_Int(&w, "edition", PORT_EDITION);
        Jw_String(&w, "program", base != NULL ? base : "");
        if (notice != NULL) {
            Jw_String(&w, "told", editor);
        }
        Jw_EndObject(&w);
        if (!w.failed) {
            SDL_SaveFile(path, w.buf, w.len);
        }
        Jw_Free(&w);
    }
    if (ask && notice != NULL && SDL_getenv("HWVX_NO_DIALOG") == NULL && SDL_strcmp(Json_GetString(was, "told", ""), editor) != 0) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, "Hot Wheels: Velocity X", notice, NULL);
    }
    Json_Free(was);
    Json_Free(with);
    SDL_free(path);
}

int Port_VersionReads(long long needs, const char *what) {
    static char told[12][64];
    int i;

    if (needs <= PORT_EDITION) {
        return 1;
    }
    for (i = 0; i < (int)SDL_arraysize(told) && told[i][0]; i++) {
        if (SDL_strncmp(told[i], what, sizeof(told[i]) - 1) == 0) {
            return 0;
        }
    }
    if (i < (int)SDL_arraysize(told)) {
        SDL_strlcpy(told[i], what, sizeof(told[i]));
    }
    Port_Log("versions: %s was made for a newer game (edition %lld; this one, %s, is %d): get the newest download", what, needs, HWVX_VERSION_STRING, PORT_EDITION);
    return 0;
}
