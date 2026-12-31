/* Do the game and the editor that make up a set belong together (versions.c)?
 *
 * EDITION counts what the game understands of what the editor writes: it goes up by one or more with each version of the
 * game that can do something new with it, and tools/browser/src/versions.rs has the same number (a test there reads this
 * file). Each side leaves a note in the preferences folder for the other to find:
 *
 *   edited-with.json   the editor: {"editor": "0.4.0", "edition": 28}
 *   played-with.json   the game:   {"game": "0.5-tix28", "edition": 28, "program": "C:\\...\\hwvx.exe", "told": "0.5.0"}
 *
 * A level, a gadget or a mod can say as well which edition it needs ("needs"). */
#ifndef PORT_VERSIONS_H
#define PORT_VERSIONS_H

#define PORT_EDITION 28

const char *Port_VersionName(void);
/* What is the matter, in a line or two for the player; NULL: nothing. */
const char *Port_VersionNotice(void);
/* The game starts to be played: its own note is written. ask: a window may say what is the matter, once for each editor. */
void Port_VersionPlayed(int ask);
/* 1: this game can read what needs that edition. Else it is logged, once for each what. */
int Port_VersionReads(long long needs, const char *what);

#endif
