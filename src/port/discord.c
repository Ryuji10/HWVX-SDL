/* The player's Discord status (discord.h).
 *
 * Discord's desktop app listens on this computer for games: a named pipe on
 * Windows, a socket in the user's runtime folder elsewhere, discord-ipc-0 to
 * -9 (docs.discord.com/developers/topics/rpc, "RPC over IPC"). A message is a
 * little-endian operation and length, 4 bytes each, and that much JSON. The
 * game says which application it is (an ID from Discord's Developer Portal,
 * public: it only names the game), Discord answers READY, and SET_ACTIVITY
 * then sets the status until the connection closes. Nothing goes over the
 * network from here, there is no account and no key, and what Discord sends
 * back (the user's name among it) is not looked at.
 *
 * All of it is on a thread of its own: without Discord it looks for one every
 * RETRY ms, and a Discord that is started, or started again, later gets the
 * status then. */
#include "port_internal.h"
#include "discord.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif !defined(SDL_PLATFORM_ANDROID)
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

#ifndef HWVX_DISCORD_APP_ID
#define HWVX_DISCORD_APP_ID ""
#endif

enum { OP_HANDSHAKE, OP_FRAME, OP_CLOSE, OP_PING, OP_PONG };

#define RETRY 15000             /* ms between looks for Discord */
#define READY_WAIT 10000        /* ... for it to answer */
#define SEND_GAP 5000           /* ... between two updates: Discord takes 5 in 20 seconds */
#define TICK 250
#define MAX_MESSAGE 65536       /* a longer one is not Discord */

int Port_DiscordOn(void) {
    static int env = -2;

    if (env == -2) {
        const char *e = SDL_getenv("HWVX_DISCORD");

        env = e == NULL || *e == '\0' ? -1 : *e == '1';
    }
    return env >= 0 ? env : g_port.discord;
}

const char *Port_DiscordAppId(void) {
    const char *e = SDL_getenv("HWVX_DISCORD_APP_ID");
    const char *id = e != NULL && *e != '\0' ? e : HWVX_DISCORD_APP_ID;
    int i;

    for (i = 0; id[i] >= '0' && id[i] <= '9'; i++) {
    }
    return id[i] == '\0' && i <= 24 ? id : "";
}

/* ---- the connection ------------------------------------------------------ */

#if defined(_WIN32)

typedef HANDLE Conn;
#define NO_CONN INVALID_HANDLE_VALUE

static Conn Open(void) {
    char path[64];
    int i;

    for (i = 0; i < 10; i++) {
        Conn c;

        SDL_snprintf(path, sizeof(path), "\\\\.\\pipe\\discord-ipc-%d", i);
        c = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
        if (c != INVALID_HANDLE_VALUE) {
            return c;
        }
    }
    return NO_CONN;
}

static void Close(Conn c) {
    CloseHandle(c);
}

/* Up to n bytes there now: how many, 0 none, -1 closed. */
static int Read(Conn c, u8 *buf, int n) {
    DWORD there = 0, got = 0;

    if (!PeekNamedPipe(c, NULL, 0, NULL, &there, NULL)) {
        return -1;
    }
    if (there == 0) {
        return 0;
    }
    if ((int)there > n) {
        there = (DWORD)n;
    }
    return ReadFile(c, buf, there, &got, NULL) ? (int)got : -1;
}

static int Write(Conn c, const u8 *buf, int n) {
    DWORD put = 0;

    return WriteFile(c, buf, (DWORD)n, &put, NULL) && (int)put == n;
}

static int ProcessId(void) {
    return (int)GetCurrentProcessId();
}

#elif !defined(SDL_PLATFORM_ANDROID)

typedef int Conn;
#define NO_CONN (-1)

static Conn OpenAt(const char *dir, const char *sub, int i) {
    struct sockaddr_un a;
    int c, len;

    SDL_zero(a);
    a.sun_family = AF_UNIX;
    len = SDL_snprintf(a.sun_path, sizeof(a.sun_path), "%s/%sdiscord-ipc-%d", dir, sub, i);
    if (len < 0 || (size_t)len >= sizeof(a.sun_path) || (c = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) {
        return NO_CONN;
    }
    if (connect(c, (struct sockaddr *)&a, sizeof(a)) != 0) {
        close(c);
        return NO_CONN;
    }
    fcntl(c, F_SETFD, FD_CLOEXEC);
#ifdef SO_NOSIGPIPE
    {
        int on = 1;

        setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
    }
#endif
    return c;
}

static Conn Open(void) {
    static const char *const vars[] = { "XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP" };
    /* its Flatpak and Snap packages keep it in a folder of theirs */
    static const char *const subs[] = { "", "app/com.discordapp.Discord/", "snap.discord/" };
    const char *dir = NULL;
    size_t k;
    int i;

    for (k = 0; k < SDL_arraysize(vars) && (dir == NULL || *dir == '\0'); k++) {
        dir = SDL_getenv(vars[k]);
    }
    if (dir == NULL || *dir == '\0') {
        dir = "/tmp";
    }
    for (k = 0; k < SDL_arraysize(subs); k++) {
        for (i = 0; i < 10; i++) {
            Conn c = OpenAt(dir, subs[k], i);

            if (c != NO_CONN) {
                return c;
            }
        }
    }
    return NO_CONN;
}

static void Close(Conn c) {
    close(c);
}

static int Read(Conn c, u8 *buf, int n) {
    ssize_t got = recv(c, buf, (size_t)n, MSG_DONTWAIT);

    if (got > 0) {
        return (int)got;
    }
    return got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 0 : -1;
}

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static int Write(Conn c, const u8 *buf, int n) {
    int at = 0;

    while (at < n) {
        ssize_t put = send(c, buf + at, (size_t)(n - at), MSG_NOSIGNAL);

        if (put <= 0) {
            if (put < 0 && errno == EINTR) {
                continue;
            }
            return 0;
        }
        at += (int)put;
    }
    return 1;
}

static int ProcessId(void) {
    return (int)getpid();
}

#endif

#if !defined(SDL_PLATFORM_ANDROID)

/* ---- messages ------------------------------------------------------------ */

static void Put32(u8 *p, u32 v) {
    p[0] = (u8)v;
    p[1] = (u8)(v >> 8);
    p[2] = (u8)(v >> 16);
    p[3] = (u8)(v >> 24);
}

static u32 Get32(const u8 *p) {
    return p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

static int Send(Conn c, u32 op, const void *body, u32 len) {
    u8 buf[8 + 2048];

    if (len > sizeof(buf) - 8) {
        return 0;
    }
    Put32(buf, op);
    Put32(buf + 4, len);
    SDL_memcpy(buf + 8, body, len);
    return Write(c, buf, (int)len + 8);     /* in one piece: Discord reads it as one */
}

/* text as a JSON string, quotes included. */
static void Quote(char *out, size_t size, const char *text) {
    size_t n = 0;

    out[n++] = '"';
    for (; *text != '\0' && n + 8 < size; text++) {
        u8 ch = (u8)*text;

        if (ch == '"' || ch == '\\') {
            out[n++] = '\\';
            out[n++] = (char)ch;
        } else if (ch < 0x20) {
            n += (size_t)SDL_snprintf(out + n, size - n, "\\u%04x", ch);
        } else {
            out[n++] = (char)ch;
        }
    }
    out[n++] = '"';
    out[n] = '\0';
}

static int SendHello(Conn c) {
    char body[96];
    int len = SDL_snprintf(body, sizeof(body), "{\"v\":1,\"client_id\":\"%s\"}", Port_DiscordAppId());

    return Send(c, OP_HANDSHAKE, body, (u32)len);
}

static int SendStatus(Conn c, const char *details, const char *state, s64 since) {
    static u32 nonce;
    char d[2 * PORT_DISCORD_TEXT + 16], s[2 * PORT_DISCORD_TEXT + 16], line[2 * PORT_DISCORD_TEXT + 32], body[1024];
    int len;

    Quote(d, sizeof(d), details);
    Quote(s, sizeof(s), state);
    SDL_snprintf(line, sizeof(line), "\"state\":%s,", s);
    len = SDL_snprintf(body, sizeof(body),
                       "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":%d,\"activity\":{\"details\":%s,%s"
                       "\"timestamps\":{\"start\":%lld},\"instance\":false}},\"nonce\":\"%u\"}",
                       ProcessId(), d, *state != '\0' ? line : "", (long long)since, (unsigned)++nonce);
    return len > 0 && (size_t)len < sizeof(body) && Send(c, OP_FRAME, body, (u32)len);
}

/* ---- the thread ---------------------------------------------------------- */

static struct {
    SDL_Mutex *lock;
    SDL_Condition *wake;
    SDL_Thread *thread;
    int quit, done;
    /* what to show, and its number: 1 on, one more at each change */
    char details[PORT_DISCORD_TEXT + 1], state[PORT_DISCORD_TEXT + 1];
    u32 number;
    s64 since;                  /* seconds since 1970 */
} s;

/* A connection's reading side: a message may come in parts. */
typedef struct Reader {
    u8 head[8];
    int have;                   /* of the head, then of the body */
    u32 op, len;
    char body[512];             /* its start, for what is looked for in it */
} Reader;

enum { GOT_NOTHING, GOT_MESSAGE, GOT_END };

static int Receive(Conn c, Reader *r) {
    u8 rest[512];
    int n, at;

    while (r->have < 8) {
        if ((n = Read(c, r->head + r->have, 8 - r->have)) <= 0) {
            return n == 0 ? GOT_NOTHING : GOT_END;
        }
        if ((r->have += n) == 8) {
            r->op = Get32(r->head);
            r->len = Get32(r->head + 4);
            r->body[0] = '\0';
            if (r->len > MAX_MESSAGE) {
                return GOT_END;
            }
        }
    }
    while ((u32)(at = r->have - 8) < r->len) {
        int want = r->len - (u32)at < sizeof(rest) ? (int)(r->len - (u32)at) : (int)sizeof(rest);

        if ((n = Read(c, rest, want)) <= 0) {
            return n == 0 ? GOT_NOTHING : GOT_END;
        }
        if (at < (int)sizeof(r->body) - 1) {
            int keep = SDL_min(n, (int)sizeof(r->body) - 1 - at);

            SDL_memcpy(r->body + at, rest, (size_t)keep);
            r->body[at + keep] = '\0';
        }
        r->have += n;
    }
    r->have = 0;
    return GOT_MESSAGE;
}

static int SDLCALL Run(void *unused) {
    Conn c = NO_CONN;
    Reader r;
    u64 next = 0, readyBy = 0, sendAt = 0;
    u32 sent = 0;
    int ready = 0, given = 0, said = 0;

    (void)unused;
    SDL_LockMutex(s.lock);
    while (!s.quit) {
        char details[sizeof(s.details)], state[sizeof(s.state)];
        u32 number = s.number;
        s64 since = s.since;
        u64 now;
        int end = 0, got;

        SDL_memcpy(details, s.details, sizeof(details));
        SDL_memcpy(state, s.state, sizeof(state));
        SDL_UnlockMutex(s.lock);

        now = SDL_GetTicks();
        if (c == NO_CONN && !given && now >= next) {
            next = now + RETRY;
            if ((c = Open()) != NO_CONN) {
                SDL_zero(r);
                ready = 0;
                sent = 0;
                readyBy = now + READY_WAIT;
                end = !SendHello(c);
            } else if (!said) {
                said = 1;
                Port_Log("discord: not running; looking for it every %d s", RETRY / 1000);
            }
        }
        while (c != NO_CONN && !end && (got = Receive(c, &r)) != GOT_NOTHING) {
            if (got == GOT_END) {
                end = 1;
            } else if (r.op == OP_CLOSE) {
                /* 4000: no such application. Asking again wouldn't help */
                given = SDL_strstr(r.body, "4000") != NULL;
                Port_Log("discord: %s", given ? "it doesn't know this application ID" : "it closed the connection");
                end = 1;
            } else if (r.op == OP_PING) {
                end = !Send(c, OP_PONG, r.body, (u32)SDL_strlen(r.body));
            } else if (r.op == OP_FRAME && !ready) {
                ready = 1;      /* READY is the first it sends */
                Port_Log("discord: connected");
            } else if (r.op == OP_FRAME && SDL_strstr(r.body, "\"evt\":\"ERROR\"") != NULL) {
                Port_Log("discord: it refused the status");
            }
        }
        if (c != NO_CONN && !end && !ready && now >= readyBy) {
            end = 1;
        }
        if (c != NO_CONN && !end && ready && number != sent && now >= sendAt) {
            end = !SendStatus(c, details, state, since);
            sent = number;
            sendAt = now + SEND_GAP;
        }
        if (end) {
            Close(c);
            c = NO_CONN;
            next = now + RETRY;
        }
        SDL_LockMutex(s.lock);
        if (!s.quit) {
            SDL_WaitConditionTimeout(s.wake, s.lock, c != NO_CONN ? TICK : 1000);
        }
    }
    SDL_UnlockMutex(s.lock);
    if (c != NO_CONN) {
        Close(c);               /* the status goes with it */
    }
    SDL_LockMutex(s.lock);
    s.done = 1;
    SDL_SignalCondition(s.wake);
    SDL_UnlockMutex(s.lock);
    return 0;
}

/* At most PORT_DISCORD_TEXT bytes of text, not cutting a character in two. */
static void Fit(char *out, const char *text) {
    size_t n = SDL_strlcpy(out, text, PORT_DISCORD_TEXT + 1);

    if (n > PORT_DISCORD_TEXT) {
        for (n = PORT_DISCORD_TEXT; n > 0 && ((u8)text[n] & 0xC0) == 0x80; n--) {
        }
        out[n] = '\0';
    }
}

void Port_DiscordStatus(const char *details, const char *state) {
    char d[sizeof(s.details)], t[sizeof(s.state)];

    if (!Port_DiscordOn() || *Port_DiscordAppId() == '\0' || s.quit) {
        return;
    }
    if (s.lock == NULL) {
        SDL_Time now;

        s.lock = SDL_CreateMutex();
        s.wake = SDL_CreateCondition();
        if (s.lock == NULL || s.wake == NULL || !SDL_GetCurrentTime(&now)) {
            s.quit = 1;
            return;
        }
        s.since = now / SDL_NS_PER_SECOND;
    }
    Fit(d, details);
    Fit(t, state);
    SDL_LockMutex(s.lock);
    if (s.number == 0 || SDL_strcmp(d, s.details) != 0 || SDL_strcmp(t, s.state) != 0) {
        SDL_memcpy(s.details, d, sizeof(d));
        SDL_memcpy(s.state, t, sizeof(t));
        s.number++;
        Port_Log("discord: status \"%s\", \"%s\"", d, t);
        SDL_SignalCondition(s.wake);
    }
    SDL_UnlockMutex(s.lock);
    if (s.thread == NULL && (s.thread = SDL_CreateThread(Run, "discord", NULL)) == NULL) {
        s.quit = 1;
    }
}

void Port_DiscordStop(void) {
    int done;

    if (s.thread == NULL) {
        return;
    }
    SDL_LockMutex(s.lock);
    s.quit = 1;
    SDL_SignalCondition(s.wake);
    if (!s.done) {
        SDL_WaitConditionTimeout(s.wake, s.lock, 500);
    }
    done = s.done;
    SDL_UnlockMutex(s.lock);
    if (done) {
        SDL_WaitThread(s.thread, NULL);
    } else {
        SDL_DetachThread(s.thread);     /* stuck in Discord's pipe: the process's end closes it */
    }
    s.thread = NULL;
}

#else

void Port_DiscordStatus(const char *details, const char *state) {
    (void)details;
    (void)state;
}

void Port_DiscordStop(void) {
}

#endif
