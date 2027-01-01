/* The game's engine player on its own: drive "CAR" OUT.f32 < DRIVE, a drive being lines of "revs pedal gear
 * flags" at 60 Hz (trace.py); 48 kHz mono float samples come out. With build/ the game's build folder:
 *   cc -O2 -o drive tools/engines/drive.c src/port/enginesnd.c build/gen/engine_data.S src/audiodec/stb_vorbis_impl.c \
 *      -Isrc/port -Ibuild/gen -Isrc/game/include $(pkg-config --cflags --libs sdl3) -lm -lpthread */
#define SDL_MAIN_HANDLED
#include "port_internal.h"
#include "enginesnd.h"
#include <stdio.h>
void Port_Log(const char *f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
char *Port_PrefPath(void) { return SDL_strdup(getenv("PREF") ? getenv("PREF") : "/nonexistent/"); }
char *Port_ExtrasDir(void) { return NULL; }
int main(int c, char **v) {
    int b = Port_EngineFind(v[1], SDL_strchr(v[1], '/') != NULL ? v[1] : NULL), id = Port_EngineStart(b), g, i, k; float r, p, buf[160]; unsigned fl; FILE *o = fopen(v[2], "wb"); double t = 0, s = 0; Uint64 n0, tot = 0; long blocks = 0;
    if (b < 0) { fprintf(stderr, "no recordings for %s\n", v[1]); return 1; }
    n0 = SDL_GetTicksNS(); SDL_Delay(400);
    while (scanf("%f %f %d %u", &r, &p, &g, &fl) == 4) {
        Port_EngineDrive(id, r, p, g, fl);
        for (t += 1 / 60.0; s < t; s += 160 / 48000.0) { n0 = SDL_GetTicksNS(); Port_EngineMix(id, 1.0f, buf, 160); tot += SDL_GetTicksNS() - n0; blocks++; fwrite(buf, 4, 160, o); }
    }
    fclose(o); fprintf(stderr, "%s: %.1f s, %.2f%% of a core\n", v[1], s, 100.0 * tot / 1e9 / s); return 0;
}
