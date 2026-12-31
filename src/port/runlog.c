/* A record of every run, and of how a run ended when it ended badly. Port-only file.
 *
 *   <pref>hwvx.log            this run: what a terminal would show, each line with its time
 *   <pref>hwvx-previous.log   the run before
 *   <pref>hwvx-crashes.log    one entry per run that ended badly, newest last: when, which
 *                             version, what failed and where (module+offset, the stack)
 *
 * A Windows build has no console: a run nobody captured the output of left nothing behind,
 * and a crash in it nothing at all (the editor's 3D view "stopped with no error line").
 * Port_RunLogOpen keeps the log, installs the crash handlers and notes the machine (the
 * graphics card, its memory); Port_RunLogFrame adds a line a minute with the memory in use,
 * the game's own and the graphics card's, so a leak shows as numbers that climb, and one
 * every 20 s with the frame rate.
 *
 * The graphics device taken away under the game (Windows restarting a driver that stopped
 * answering, a driver update, another program's fault) ends here too: Port_DeviceLost says
 * so in plain words and ends the run with PORT_EXIT_DEVICE_LOST, which the editor tells
 * apart from a crash; the game on its own starts itself again, once.
 *
 * HWVX_NO_RUNLOG=1: no files, no handlers. HWVX_TEST_CRASH=N: a null pointer written at frame N,
 * for testing what a crash leaves. */
#include "port_internal.h"
#include "viewer.h"

#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <dxgi1_6.h>
typedef HANDLE LogFile;
#define NO_FILE INVALID_HANDLE_VALUE
#define EOL "\r\n"
#else
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#if __has_include(<execinfo.h>) && !defined(__ANDROID__)
#include <execinfo.h>
#define HAVE_BACKTRACE 1
#endif
typedef int LogFile;
#define NO_FILE (-1)
#define EOL "\n"
#endif

#define LOG_CAP (16u << 20)     /* bytes: a run that logs every frame doesn't fill the disk */
#define HEALTH_FIRST 15000u     /* ms: the first memory line, then one every HEALTH_EVERY */
#define HEALTH_EVERY 60000u
#define RELAUNCH_QUIET 300000u  /* ms: a run started after a lost device starts another only after this long */

static struct {
    LogFile log;
    char *crashPath;
#ifdef _WIN32
    WCHAR *crashPathW;
#endif
    SDL_Mutex *lock;
    SDL_LogOutputFunction next;
    void *nextData;
    u64 start;                  /* SDL_GetTicksNS at open */
    u64 written;
    int capped;
    char version[48];
    const char *role;           /* "game", "3D view", "test drive" */
    int argc;
    char **argv;
    u32 frames, healthAt;
    u64 videoUsed, videoBudget; /* at the last health line (a crash handler asks the driver nothing) */
    int warnedFull, relaunched, fatal;
    s32 testCrash;
} r = { NO_FILE };

/* ---- the files ---------------------------------------------------------------------------- */

/* Appending, shared with anything else that has the file open (a second copy of the game). */
static LogFile OpenAppend(const char *path) {
#ifdef _WIN32
    WCHAR *w = (WCHAR *)SDL_iconv_string("UTF-16LE", "UTF-8", path, SDL_strlen(path) + 1);
    HANDLE h = INVALID_HANDLE_VALUE;

    if (w != NULL) {
        h = CreateFileW(w, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        SDL_free(w);
    }
    return h;
#else
    return open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
#endif
}

static void CloseLog(LogFile f) {
#ifdef _WIN32
    if (f != NO_FILE) {
        CloseHandle(f);
    }
#else
    if (f >= 0) {
        close(f);
    }
#endif
}

/* Straight to the system: nothing buffered here, so what was written survives the process. */
static void Put(LogFile f, const char *text) {
    size_t n = SDL_strlen(text);

#ifdef _WIN32
    DWORD done;

    if (f != NO_FILE) {
        WriteFile(f, text, (DWORD)n, &done, NULL);
    }
#else
    while (f >= 0 && n > 0) {
        ssize_t k = write(f, text, n);

        if (k < 0 && errno == EINTR) {
            continue;
        }
        if (k <= 0) {
            break;
        }
        text += k;
        n -= (size_t)k;
    }
#endif
}

static void Stamp(char *out, size_t size) {
#ifdef _WIN32
    SYSTEMTIME t;

    GetSystemTime(&t);
    SDL_snprintf(out, size, "%04d-%02d-%02d %02d:%02d:%02d UTC", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
#else
    time_t now = time(NULL);
    struct tm t;

    gmtime_r(&now, &t);
    SDL_snprintf(out, size, "%04d-%02d-%02d %02d:%02d:%02d UTC", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour,
                 t.tm_min, t.tm_sec);
#endif
}

static double Seconds(void) {
    return (double)(SDL_GetTicksNS() - r.start) / 1e9;
}

static void FileLine(const char *message) {
    char head[24];

    if (r.log == NO_FILE || r.capped) {
        return;
    }
    SDL_snprintf(head, sizeof(head), "[%9.3f] ", Seconds());
    SDL_LockMutex(r.lock);
    Put(r.log, head);
    Put(r.log, message);
    Put(r.log, EOL);
    r.written += SDL_strlen(message) + 14;
    if (r.written > LOG_CAP) {
        r.capped = 1;
        Put(r.log, "(the log is full: nothing more of this run is kept, except how it ends)" EOL);
    }
    SDL_UnlockMutex(r.lock);
}

static void SDLCALL LogOut(void *data, int category, SDL_LogPriority priority, const char *message) {
    (void)data;
    if (r.next != NULL) {
        r.next(r.nextData, category, priority, message);
    }
    FileLine(message);
}

/* ---- an entry in hwvx-crashes.log ------------------------------------------------------------
 * Written with no heap and no lock: it may run in a program that has just crashed. Each line
 * goes to the entry and to this run's log. */
typedef struct Entry {
    LogFile file;
} Entry;

static void EntryLine(Entry *e, const char *text) {
    Put(e->file, text);
    Put(e->file, EOL);
    if (r.log != NO_FILE) {
        char head[24];

        SDL_snprintf(head, sizeof(head), "[%9.3f] ", Seconds());
        Put(r.log, head);
        Put(r.log, text);
        Put(r.log, EOL);
    }
}

static void EntryBegin(Entry *e) {
    char when[40], line[256];

    e->file = NO_FILE;
#ifdef _WIN32
    if (r.crashPathW != NULL) {
        e->file = CreateFileW(r.crashPathW, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
#else
    if (r.crashPath != NULL) {
        e->file = open(r.crashPath, O_WRONLY | O_CREAT | O_APPEND, 0644);
    }
#endif
    Stamp(when, sizeof(when));
    Put(e->file, EOL);
    SDL_snprintf(line, sizeof(line), "==== %s: Hot Wheels: Velocity X %s (%s), %.0f s into the run, frame %u ====", when,
                 r.version, r.role != NULL ? r.role : "game", Seconds(), r.frames);
    EntryLine(e, line);
}

static void EntryEnd(Entry *e) {
    CloseLog(e->file);
    e->file = NO_FILE;
}

void Port_RunLogNote(const char *fmt, ...) {
    Entry e;
    char buf[1024];
    va_list ap;

    va_start(ap, fmt);
    SDL_vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (r.crashPath == NULL) {
        return;     /* not opened (a tool, a test): the caller logs it itself */
    }
    EntryBegin(&e);
    EntryLine(&e, buf);
    EntryEnd(&e);
}

static void EntryStack(Entry *e);

/* Port_Fatal's: the message and the stack that got there. */
void Port_RunLogFatal(const char *message) {
    Entry e;
    char line[1100];

    r.fatal = 1;
    if (r.crashPath == NULL) {
        return;
    }
    EntryBegin(&e);
    SDL_snprintf(line, sizeof(line), "fatal: %s", message);
    EntryLine(&e, line);
    EntryStack(&e);
    EntryEnd(&e);
}

/* ---- the graphics card's memory -------------------------------------------------------------- */

#ifdef _WIN32
typedef HRESULT(WINAPI *CreateFactory1Fn)(REFIID, void **);

/* The card Direct3D would pick (the high-performance one), or the first. */
static IDXGIAdapter3 *Adapter(char *name, size_t nameSize) {
    static IDXGIAdapter3 *ad;
    static int tried;
    static char desc[160];

    if (!tried) {
        HMODULE dll = LoadLibraryA("dxgi.dll");
        CreateFactory1Fn create = dll != NULL ? (CreateFactory1Fn)(void *)GetProcAddress(dll, "CreateDXGIFactory1") : NULL;
        IDXGIFactory1 *f1 = NULL;
        IDXGIFactory6 *f6 = NULL;
        IDXGIAdapter1 *a1 = NULL;

        tried = 1;
        if (create != NULL && SUCCEEDED(create(&IID_IDXGIFactory1, (void **)&f1)) && f1 != NULL) {
            if (SUCCEEDED(IDXGIFactory1_QueryInterface(f1, &IID_IDXGIFactory6, (void **)&f6)) && f6 != NULL) {
                if (FAILED(IDXGIFactory6_EnumAdapterByGpuPreference(f6, 0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE,
                                                                    &IID_IDXGIAdapter1, (void **)&a1))) {
                    a1 = NULL;
                }
                IDXGIFactory6_Release(f6);
            }
            if (a1 == NULL && FAILED(IDXGIFactory1_EnumAdapters1(f1, 0, &a1))) {
                a1 = NULL;
            }
            if (a1 != NULL) {
                DXGI_ADAPTER_DESC1 d;

                if (SUCCEEDED(IDXGIAdapter1_GetDesc1(a1, &d))) {
                    char card[128];

                    card[0] = '\0';
                    WideCharToMultiByte(CP_UTF8, 0, d.Description, -1, card, sizeof(card), NULL, NULL);
                    SDL_snprintf(desc, sizeof(desc), "%s, %u MB of its own memory", card,
                                 (unsigned)(d.DedicatedVideoMemory >> 20));
                }
                if (FAILED(IDXGIAdapter1_QueryInterface(a1, &IID_IDXGIAdapter3, (void **)&ad))) {
                    ad = NULL;
                }
                IDXGIAdapter1_Release(a1);
            }
            IDXGIFactory1_Release(f1);
        }
    }
    if (name != NULL) {
        SDL_strlcpy(name, desc, nameSize);
    }
    return ad;
}
#endif

int Port_VideoMemory(u64 *used, u64 *budget) {
    *used = *budget = 0;
#ifdef _WIN32
    {
        IDXGIAdapter3 *ad = Adapter(NULL, 0);
        DXGI_QUERY_VIDEO_MEMORY_INFO info;

        if (ad != NULL && SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(ad, 0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
            *used = info.CurrentUsage;
            *budget = info.Budget;
            return 1;
        }
    }
#endif
    return 0;
}

/* "412 MB of memory, 830 of 7210 MB of graphics memory" */
static void MemoryText(char *out, size_t size) {
    u64 committed, resident, used, budget;

    Port_ProcessMemory(&committed, &resident);
    if (Port_VideoMemory(&used, &budget)) {
        SDL_snprintf(out, size, "%u MB of memory, %u of %u MB of graphics memory", (unsigned)(committed >> 20),
                     (unsigned)(used >> 20), (unsigned)(budget >> 20));
    } else {
        SDL_snprintf(out, size, "%u MB of memory", (unsigned)(committed >> 20));
    }
}

/* The same without asking the graphics driver anything (it may be what crashed): its numbers
 * from the last health line. */
static void SafeMemoryText(char *out, size_t size) {
    u64 committed, resident;

    Port_ProcessMemory(&committed, &resident);
    if (r.videoBudget != 0) {
        SDL_snprintf(out, size, "%u MB of memory; %u of %u MB of graphics memory at the last check",
                     (unsigned)(committed >> 20), (unsigned)(r.videoUsed >> 20), (unsigned)(r.videoBudget >> 20));
    } else {
        SDL_snprintf(out, size, "%u MB of memory", (unsigned)(committed >> 20));
    }
}

/* ---- crashes ---------------------------------------------------------------------------------- */

#ifdef _WIN32
static const char *ExceptionName(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return "access violation";
    case EXCEPTION_STACK_OVERFLOW: return "stack overflow";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return "illegal instruction";
    case EXCEPTION_PRIV_INSTRUCTION: return "privileged instruction";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return "division by zero";
    case EXCEPTION_IN_PAGE_ERROR: return "a page of the program or a file couldn't be read";
    case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "array bounds";
    case EXCEPTION_FLT_DIVIDE_BY_ZERO: return "floating-point division by zero";
    case EXCEPTION_FLT_INVALID_OPERATION: return "floating-point invalid operation";
    case EXCEPTION_BREAKPOINT: return "breakpoint";
    case 0xC0000374u: return "heap corruption";
    case 0xC0000409u: return "stack buffer overrun";
    case 0xE06D7363u: return "C++ exception";
    default: return "exception";
    }
}

/* "hwvx.exe+0x1a2b3c": what addr2line resolves against the build kept for that version. */
static void Where(char *out, size_t size, DWORD64 addr) {
    HMODULE m = NULL;
    char path[MAX_PATH];

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)(uintptr_t)addr, &m) &&
        m != NULL && addr >= (DWORD64)(uintptr_t)m && GetModuleFileNameA(m, path, sizeof(path)) != 0) {
        const char *base = SDL_strrchr(path, '\\');

        SDL_snprintf(out, size, "%s+0x%llx", base != NULL ? base + 1 : path,
                     (unsigned long long)(addr - (DWORD64)(uintptr_t)m));
    } else {
        SDL_snprintf(out, size, "0x%llx", (unsigned long long)addr);
    }
}

static LONG WINAPI OnCrash(EXCEPTION_POINTERS *ep) {
    static LONG entered;
    const EXCEPTION_RECORD *er = ep->ExceptionRecord;
    Entry e;
    char line[512], where[300], memory[120];
    int i;

    if (InterlockedExchange(&entered, 1) != 0) {
        return EXCEPTION_CONTINUE_SEARCH;   /* a crash while recording one: left to the system */
    }
    EntryBegin(&e);
    Where(where, sizeof(where), (DWORD64)(uintptr_t)er->ExceptionAddress);
    if ((er->ExceptionCode == EXCEPTION_ACCESS_VIOLATION || er->ExceptionCode == EXCEPTION_IN_PAGE_ERROR) &&
        er->NumberParameters >= 2) {
        SDL_snprintf(line, sizeof(line), "crash: %s (0x%08lX) at %s, %s address 0x%llx", ExceptionName(er->ExceptionCode),
                     (unsigned long)er->ExceptionCode, where,
                     er->ExceptionInformation[0] == 0 ? "reading" : er->ExceptionInformation[0] == 1 ? "writing" : "running",
                     (unsigned long long)er->ExceptionInformation[1]);
    } else {
        SDL_snprintf(line, sizeof(line), "crash: %s (0x%08lX) at %s", ExceptionName(er->ExceptionCode),
                     (unsigned long)er->ExceptionCode, where);
    }
    EntryLine(&e, line);
    SafeMemoryText(memory, sizeof(memory));
    SDL_snprintf(line, sizeof(line), "  %s", memory);
    EntryLine(&e, line);
#if defined(_M_X64) || defined(__x86_64__)
    {
        /* the stack that crashed, unwound from the registers the exception kept */
        CONTEXT c = *ep->ContextRecord;

        for (i = 0; i < 48 && c.Rip != 0; i++) {
            DWORD64 base = 0, before = c.Rsp;
            PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(c.Rip, &base, NULL);

            Where(where, sizeof(where), c.Rip);
            SDL_snprintf(line, sizeof(line), "  at %s", where);
            EntryLine(&e, line);
            if (fn == NULL) {
                /* a leaf: its return address is at the top of the stack */
                DWORD64 ret = 0;
                SIZE_T got = 0;

                if (!ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)c.Rsp, &ret, sizeof(ret), &got) ||
                    got != sizeof(ret)) {
                    break;
                }
                c.Rip = ret;
                c.Rsp += 8;
            } else {
                void *handlerData = NULL;
                DWORD64 frame = 0;

                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, fn, &c, &handlerData, &frame, NULL);
            }
            if (c.Rsp <= before && fn != NULL) {
                break;      /* not unwinding: a damaged stack */
            }
        }
    }
#else
    {
        void *frames[48];
        USHORT n = CaptureStackBackTrace(0, 48, frames, NULL);

        for (i = 0; i < n; i++) {
            Where(where, sizeof(where), (DWORD64)(uintptr_t)frames[i]);
            SDL_snprintf(line, sizeof(line), "  at %s", where);
            EntryLine(&e, line);
        }
    }
#endif
    EntryEnd(&e);
    if (SDL_getenv("HWVX_NO_DIALOG") == NULL && r.crashPathW != NULL) {
        static WCHAR text[1024];

        _snwprintf(text, 1023,
                   L"Hot Wheels: Velocity X ran into a problem and has to close.\n\nA record of what happened was saved in:\n%ls",
                   r.crashPathW);
        MessageBoxW(NULL, text, L"Hot Wheels: Velocity X", MB_OK | MB_ICONERROR | MB_SETFOREGROUND | MB_TOPMOST);
    }
    return EXCEPTION_EXECUTE_HANDLER;   /* ends the process with the exception's code */
}
#else
static const char *SignalName(int sig) {
    switch (sig) {
    case SIGSEGV: return "SIGSEGV, a bad pointer";
    case SIGBUS: return "SIGBUS";
    case SIGILL: return "SIGILL, an illegal instruction";
    case SIGFPE: return "SIGFPE, a division by zero";
    case SIGABRT: return "SIGABRT, the program stopped itself";
    default: return "signal";
    }
}

static void OnSignal(int sig, siginfo_t *si, void *context) {
    static volatile sig_atomic_t entered;
    Entry e;
    char line[256];

    (void)context;
    if (!entered && !(sig == SIGABRT && r.fatal)) {     /* (Port_Fatal's abort: recorded already) */
        entered = 1;
        EntryBegin(&e);
        SDL_snprintf(line, sizeof(line), "crash: signal %d (%s) at address %p", sig, SignalName(sig),
                     si != NULL ? si->si_addr : NULL);
        EntryLine(&e, line);
#ifdef HAVE_BACKTRACE
        {
            /* resolve with: addr2line -f -s -i -e build/hwvx <addresses> */
            void *frames[48];
            int n = backtrace(frames, 48);

            backtrace_symbols_fd(frames, n, e.file);
            if (r.log != NO_FILE) {
                backtrace_symbols_fd(frames, n, r.log);
            }
        }
#endif
        EntryEnd(&e);
    }
    signal(sig, SIG_DFL);   /* and as it would have ended: a core, the shell's message */
    raise(sig);
}
#endif

/* The stack of whoever calls (a fatal error's, not a crash's). */
static void EntryStack(Entry *e) {
#ifdef _WIN32
    void *frames[32];
    USHORT n = CaptureStackBackTrace(2, 32, frames, NULL), i;

    for (i = 0; i < n && frames[i] != NULL; i++) {
        char where[300], line[340];

        Where(where, sizeof(where), (DWORD64)(uintptr_t)frames[i]);
        SDL_snprintf(line, sizeof(line), "  at %s", where);
        EntryLine(e, line);
    }
#elif defined(HAVE_BACKTRACE)
    void *frames[32];
    int n = backtrace(frames, 32);

    backtrace_symbols_fd(frames, n, e->file);
#else
    (void)e;
#endif
}

static void InstallHandlers(void) {
#ifdef _WIN32
    SetUnhandledExceptionFilter(OnCrash);
#elif !defined(__SANITIZE_ADDRESS__)
    static const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    struct sigaction sa;
    size_t i;

    SDL_zero(sa);
    sa.sa_sigaction = OnSignal;
    sa.sa_flags = SA_SIGINFO | SA_NODEFER;
    sigemptyset(&sa.sa_mask);
    for (i = 0; i < SDL_arraysize(sigs); i++) {
        sigaction(sigs[i], &sa, NULL);
    }
#endif
}

/* ---- opening ---------------------------------------------------------------------------------- */

void Port_RunLogOpen(const char *version, int argc, char **argv) {
    char *pref, *logPath = NULL, *prevPath = NULL;
    char when[40], line[512];
    const char *e;

    r.start = SDL_GetTicksNS();
    r.argc = argc;
    r.argv = argv;
    r.healthAt = HEALTH_FIRST;
    SDL_strlcpy(r.version, version != NULL ? version : "dev", sizeof(r.version));
    r.role = Port_ViewerOn() ? "3D view" : SDL_getenv("HWVX_TESTDRIVE") != NULL ? "test drive" : "game";
    e = SDL_getenv("HWVX_RELAUNCHED");
    r.relaunched = e != NULL && *e != '\0';
    e = SDL_getenv("HWVX_TEST_CRASH");
    r.testCrash = e != NULL && *e != '\0' ? SDL_atoi(e) : -1;
    if (SDL_getenv("HWVX_NO_RUNLOG") != NULL) {
        return;
    }
    pref = Port_PrefPath();
    if (pref == NULL) {
        return;
    }
    r.lock = SDL_CreateMutex();
    SDL_asprintf(&logPath, "%shwvx.log", pref);
    SDL_asprintf(&prevPath, "%shwvx-previous.log", pref);
    SDL_asprintf(&r.crashPath, "%shwvx-crashes.log", pref);
    SDL_free(pref);
    if (logPath == NULL || prevPath == NULL || r.crashPath == NULL) {
        return;
    }
#ifdef _WIN32
    r.crashPathW = (WCHAR *)SDL_iconv_string("UTF-16LE", "UTF-8", r.crashPath, SDL_strlen(r.crashPath) + 1);
#endif
    /* the run before, kept; one that can't be moved (another copy of the game has it open) is
     * added to instead */
    Port_ReplaceFile(logPath, prevPath);
    r.log = OpenAppend(logPath);
    SDL_free(logPath);
    SDL_free(prevPath);
    SDL_GetLogOutputFunction(&r.next, &r.nextData);
    SDL_SetLogOutputFunction(LogOut, NULL);
    InstallHandlers();
    Stamp(when, sizeof(when));
    SDL_snprintf(line, sizeof(line), "%s: Hot Wheels: Velocity X %s (%s) on %s, %d processors, %d MB of memory", when,
                 r.version, r.role, SDL_GetPlatform(), SDL_GetNumLogicalCPUCores(), SDL_GetSystemRAM());
    FileLine(line);
#ifdef _WIN32
    {
        char card[160];

        Adapter(card, sizeof(card));
        if (card[0] != '\0') {
            SDL_snprintf(line, sizeof(line), "graphics card: %s", card);
            FileLine(line);
        }
    }
#endif
    if (r.relaunched) {
        Port_Log("started again after the graphics driver was reset");
        SDL_Delay(1500);    /* the driver is still coming back */
    }
}

void Port_RunLogClose(void) {
    if (r.log != NO_FILE) {
        FileLine("the run ended normally");
    }
}

/* "speed": how fast it ran since the last such line, its longest frame, what of a frame the
 * program worked and what it waited for the graphics card, and how large a picture that drew. */
#define SPEED_EVERY 20000u
static struct {
    Uint64 last, from, waited, spare, longest;
    u32 frames;
} s_speed;

void Port_RunLogWaited(uint64_t ns) {
    s_speed.waited += ns;
}

void Port_RunLogSpare(uint64_t ns) {
    s_speed.spare += ns;
}

static void Speed(void) {
    extern void GX_PortEfbSize(int *w, int *h);
    Uint64 now = SDL_GetTicksNS(), took = now - s_speed.last;

    if (s_speed.last != 0 && took > s_speed.longest) {
        s_speed.longest = took;
    }
    s_speed.last = now;
    if (s_speed.from == 0) {
        s_speed.from = now;
        s_speed.waited = s_speed.spare = 0;
    } else {
        s_speed.frames++;
    }
    if (now - s_speed.from >= SPEED_EVERY * 1000000ull && s_speed.frames != 0) {
        f64 each = (f64)(now - s_speed.from) / s_speed.frames / 1e6;
        f64 waited, spare;
        int w, h;

        GX_PortEfbSize(&w, &h);
        waited = (f64)s_speed.waited / s_speed.frames / 1e6;
        spare = (f64)s_speed.spare / s_speed.frames / 1e6;
        Port_Log("speed: %.0f fps, longest frame %.0f ms; a frame's %.1f ms: %.1f working, %.1f waiting for the graphics card, "
                 "%.1f to spare; picture %d x %d", 1000.0 / each, (f64)s_speed.longest / 1e6, each, each - waited - spare, waited,
                 spare, w, h);
        s_speed.from = now;
        s_speed.waited = s_speed.spare = s_speed.longest = 0;
        s_speed.frames = 0;
    }
}

void Port_RunLogFrame(void) {
    u32 now;

    r.frames++;
    Speed();
    if (r.testCrash >= 0 && r.frames >= (u32)r.testCrash) {
        volatile int *bad = NULL;

        Port_Log("HWVX_TEST_CRASH: writing through a null pointer");
        *bad = 1;
    }
    now = (u32)SDL_GetTicks();
    if (now >= r.healthAt) {
        char memory[120];
        u64 used, budget;

        r.healthAt = now + HEALTH_EVERY;
        MemoryText(memory, sizeof(memory));
        Port_Log("health: %u min in, frame %u, %s", now / 60000u, r.frames, memory);
        if (Port_VideoMemory(&used, &budget)) {
            r.videoUsed = used;
            r.videoBudget = budget;
            if (!r.warnedFull && budget != 0 && used > budget - budget / 10) {
                r.warnedFull = 1;
                Port_Log("health: the graphics memory Windows allows this program is nearly used up");
            }
        }
    }
}

/* ---- the graphics device gone ------------------------------------------------------------------ */

int Port_DeviceLostError(const char *error) {
    static const char *const marks[] = {
        "0x887A0005", "0x887a0005",     /* DXGI_ERROR_DEVICE_REMOVED */
        "0x887A0006", "0x887a0006",     /* DXGI_ERROR_DEVICE_HUNG */
        "0x887A0007", "0x887a0007",     /* DXGI_ERROR_DEVICE_RESET */
        "0x887A0020", "0x887a0020",     /* DXGI_ERROR_DRIVER_INTERNAL_ERROR */
        "VK_ERROR_DEVICE_LOST",
    };
    size_t i;

    for (i = 0; error != NULL && i < SDL_arraysize(marks); i++) {
        if (SDL_strstr(error, marks[i]) != NULL) {
            return 1;
        }
    }
    return 0;
}

void Port_DeviceLost(const char *what, const char *error) {
    static int once;
    char memory[120];
    int alone = !Port_ViewerOn() && SDL_getenv("HWVX_TESTDRIVE") == NULL && SDL_getenv("HWVX_NO_DIALOG") == NULL;

    if (once++) {
        _Exit(PORT_EXIT_DEVICE_LOST);
    }
    MemoryText(memory, sizeof(memory));
    Port_Log("graphics: the graphics driver was reset or stopped answering, and the game can't draw any more (%s: %s)",
             what, error != NULL ? error : "");
    Port_RunLogNote("the graphics driver was reset or stopped answering (%s: %s); %s", what, error != NULL ? error : "",
                    memory);
    if (alone && r.argv != NULL && r.argc > 0 && (!r.relaunched || SDL_GetTicks() > RELAUNCH_QUIET)) {
        /* on its own: started again, once (a second loss soon after says so and stops) */
        const char **args = SDL_calloc((size_t)r.argc + 1, sizeof(*args));
        SDL_Process *p = NULL;
        int i;

        if (args != NULL) {
            for (i = 0; i < r.argc; i++) {
                args[i] = r.argv[i];
            }
            SDL_setenv_unsafe("HWVX_RELAUNCHED", "1", 1);
            p = SDL_CreateProcess(args, false);
        }
        if (p != NULL) {
            Port_Log("graphics: the game is starting again");
            _Exit(PORT_EXIT_DEVICE_LOST);
        }
        Port_Log("graphics: could not start the game again: %s", SDL_GetError());
    }
    if (alone) {
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Hot Wheels: Velocity X",
                                 "The graphics driver was reset or stopped answering, so the game has to close.\n\n"
                                 "This comes from the driver or from another program using the graphics card,\n"
                                 "not from your save. Start the game again. If it keeps happening, lower\n"
                                 "Resolution Scale or Reflections in the Graphics menu, or update the graphics driver.",
                                 NULL);
    }
    _Exit(PORT_EXIT_DEVICE_LOST);
}
