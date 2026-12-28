/* The player's Discord status ("Rich Presence"), through the Discord app
 * running on this computer (discord.c). Port-only. */
#ifndef PORT_DISCORD_H
#define PORT_DISCORD_H

/* Discord's limits are 2 to 128 characters a line. */
#define PORT_DISCORD_TEXT 128

/* The two lines under the game's name, UTF-8, the second may be "". Only what
 * changed is sent; the time shown counts from the first call. Nothing happens
 * unless the setting is on and there's an application ID. */
void Port_DiscordStatus(const char *details, const char *state);
/* As the game ends. */
void Port_DiscordStop(void);

/* The setting (graphics.cfg "discord=on|off", default off, the launcher's
 * Settings; HWVX_DISCORD=1 or 0 overrides), and the application ID: the
 * build's (CMake HWVX_DISCORD_APP_ID), HWVX_DISCORD_APP_ID overrides; "" none. */
int Port_DiscordOn(void);
const char *Port_DiscordAppId(void);

#endif
