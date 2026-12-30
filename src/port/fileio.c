/* Writing files that must survive a crash or power loss (the save store,
 * game/Port_Saves.c): the data reaches the disk before the call returns, and
 * a file is replaced by renaming over it, so it is wholly old or wholly new. */
#include "port_internal.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

static WCHAR *Wide(const char *utf8) {
    return (WCHAR *)SDL_iconv_string("UTF-16LE", "UTF-8", utf8, SDL_strlen(utf8) + 1);
}

int Port_WriteFileSynced(const char *path, const void *data, size_t size) {
    WCHAR *w = Wide(path);
    HANDLE h;
    DWORD done = 0;
    int ok;

    if (w == NULL) {
        return 0;
    }
    h = CreateFileW(w, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    SDL_free(w);
    if (h == INVALID_HANDLE_VALUE) {
        return SDL_SetError("can't create %s (%lu)", path, (unsigned long)GetLastError());
    }
    ok = WriteFile(h, data, (DWORD)size, &done, NULL) && done == (DWORD)size && FlushFileBuffers(h);
    if (!ok) {
        SDL_SetError("can't write %s (%lu)", path, (unsigned long)GetLastError());
    }
    if (!CloseHandle(h)) {
        ok = 0;
    }
    return ok;
}

int Port_SyncIO(SDL_IOStream *io) {
    SDL_PropertiesID props = SDL_GetIOProperties(io);
    HANDLE h = (HANDLE)SDL_GetPointerProperty(props, SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, NULL);

    if (!SDL_FlushIO(io)) {
        return 0;
    }
    if (h != NULL && !FlushFileBuffers(h)) {
        return SDL_SetError("can't sync (%lu)", (unsigned long)GetLastError());
    }
    return 1;
}

int Port_ReplaceFile(const char *from, const char *to) {
    WCHAR *wf = Wide(from), *wt = Wide(to);
    int ok = wf != NULL && wt != NULL &&
             MoveFileExW(wf, wt, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);

    if (!ok) {
        SDL_SetError("can't rename %s to %s (%lu)", from, to, (unsigned long)GetLastError());
    }
    SDL_free(wf);
    SDL_free(wt);
    return ok;
}

/* ---- shared opens (Port_OpenShared) ----
 * SDL's own file streams on Windows open a file read-only so that nobody may write it, and
 * for writing so that nobody else may open it at all. The .xdl cache keeps a pack file open
 * for reading and opens it again to add a pack (xdl.c): the second open failed ("being used by
 * another process", which Windows also says of this process's own handle) and the pack was
 * converted again on every load. These streams share everything; writers keep each other out
 * with a lock on one byte far past the end, which no read or write ever touches. */
typedef struct SharedFile {
    HANDLE h;
} SharedFile;

static Sint64 SDLCALL Shared_Size(void *u) {
    LARGE_INTEGER n;

    return GetFileSizeEx(((SharedFile *)u)->h, &n) ? (Sint64)n.QuadPart : -1;
}

static Sint64 SDLCALL Shared_Seek(void *u, Sint64 offset, SDL_IOWhence whence) {
    LARGE_INTEGER to, at;
    DWORD how = whence == SDL_IO_SEEK_SET ? FILE_BEGIN : whence == SDL_IO_SEEK_CUR ? FILE_CURRENT : FILE_END;

    to.QuadPart = offset;
    if (!SetFilePointerEx(((SharedFile *)u)->h, to, &at, how)) {
        SDL_SetError("can't seek (%lu)", (unsigned long)GetLastError());
        return -1;
    }
    return (Sint64)at.QuadPart;
}

static size_t SDLCALL Shared_Read(void *u, void *ptr, size_t size, SDL_IOStatus *status) {
    size_t total = 0;

    while (total < size) {
        DWORD want = size - total > 0x40000000u ? 0x40000000u : (DWORD)(size - total), got = 0;

        if (!ReadFile(((SharedFile *)u)->h, (char *)ptr + total, want, &got, NULL)) {
            SDL_SetError("can't read (%lu)", (unsigned long)GetLastError());
            *status = SDL_IO_STATUS_ERROR;
            break;
        }
        if (got == 0) {
            *status = SDL_IO_STATUS_EOF;
            break;
        }
        total += got;
    }
    return total;
}

static size_t SDLCALL Shared_Write(void *u, const void *ptr, size_t size, SDL_IOStatus *status) {
    size_t total = 0;

    while (total < size) {
        DWORD want = size - total > 0x40000000u ? 0x40000000u : (DWORD)(size - total), put = 0;

        if (!WriteFile(((SharedFile *)u)->h, (const char *)ptr + total, want, &put, NULL) || put == 0) {
            SDL_SetError("can't write (%lu)", (unsigned long)GetLastError());
            *status = SDL_IO_STATUS_ERROR;
            break;
        }
        total += put;
    }
    return total;
}

static bool SDLCALL Shared_Close(void *u) {
    bool ok = CloseHandle(((SharedFile *)u)->h) != 0;   /* (and with it the writer's lock) */

    SDL_free(u);
    return ok;
}

SDL_IOStream *Port_OpenShared(const char *path, int write, int *busy) {
    SDL_IOStreamInterface iface;
    SDL_IOStream *io;
    SharedFile *sf;
    WCHAR *w = Wide(path);
    HANDLE h;

    if (busy != NULL) {
        *busy = 0;
    }
    if (w == NULL) {
        return NULL;
    }
    h = CreateFileW(w, write ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ,
                    FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, write ? OPEN_ALWAYS : OPEN_EXISTING,
                    FILE_ATTRIBUTE_NORMAL, NULL);
    SDL_free(w);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();

        if (busy != NULL && (e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION)) {
            *busy = 1;
        }
        SDL_SetError("can't open %s (%lu)", path, (unsigned long)e);
        return NULL;
    }
    if (write) {
        OVERLAPPED ov;

        SDL_zero(ov);
        ov.Offset = 0xFFFFFF00u;
        ov.OffsetHigh = 0x7FFFFFFFu;
        if (!LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov)) {
            if (busy != NULL) {
                *busy = 1;
            }
            CloseHandle(h);
            SDL_SetError("%s is being written by another copy of the game", path);
            return NULL;
        }
    }
    sf = SDL_calloc(1, sizeof(*sf));
    if (sf == NULL) {
        CloseHandle(h);
        return NULL;
    }
    sf->h = h;
    SDL_INIT_INTERFACE(&iface);
    iface.size = Shared_Size;
    iface.seek = Shared_Seek;
    iface.read = Shared_Read;
    iface.write = Shared_Write;
    iface.close = Shared_Close;
    io = SDL_OpenIO(&iface, sf);
    if (io == NULL) {
        CloseHandle(h);
        SDL_free(sf);
        return NULL;
    }
    /* what Port_SyncIO looks for */
    SDL_SetPointerProperty(SDL_GetIOProperties(io), SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, h);
    return io;
}

int Port_TruncateIO(SDL_IOStream *io) {
    HANDLE h = (HANDLE)SDL_GetPointerProperty(SDL_GetIOProperties(io), SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, NULL);

    if (h == NULL || SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) != 0 || !SetEndOfFile(h)) {
        return SDL_SetError("can't empty the file (%lu)", (unsigned long)GetLastError());
    }
    return 1;
}

static int IsRealFolder(const char *path) {
    WCHAR *w = Wide(path);
    DWORD attr = w != NULL ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;

    SDL_free(w);
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

#else
#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

/* To the disk itself: on macOS fsync only reaches the drive's cache;
 * F_FULLFSYNC flushes that too (not every file system has it: then fsync). */
static int SyncFd(int fd) {
#if defined(__APPLE__) && defined(F_FULLFSYNC)
    if (fcntl(fd, F_FULLFSYNC) == 0) {
        return 0;
    }
#endif
    return fsync(fd);
}

int Port_WriteFileSynced(const char *path, const void *data, size_t size) {
    const char *p = data;
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int ok = 1;

    if (fd < 0) {
        return SDL_SetError("can't create %s: %s", path, strerror(errno));
    }
    while (size > 0) {
        ssize_t n = write(fd, p, size);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            ok = SDL_SetError("can't write %s: %s", path, strerror(errno));
            break;
        }
        p += n;
        size -= (size_t)n;
    }
    if (ok && SyncFd(fd) != 0) {
        ok = SDL_SetError("can't sync %s: %s", path, strerror(errno));
    }
    if (close(fd) != 0 && ok) {
        ok = SDL_SetError("can't close %s: %s", path, strerror(errno));
    }
    return ok;
}

/* fsync, not F_FULLFSYNC (SyncFd): for the .xdl cache (xdl.c), which writes
 * many packs; a file a power loss leaves inconsistent is rejected and rebuilt. */
int Port_SyncIO(SDL_IOStream *io) {
    SDL_PropertiesID props = SDL_GetIOProperties(io);
    FILE *f = SDL_GetPointerProperty(props, SDL_PROP_IOSTREAM_STDIO_FILE_POINTER, NULL);
    int fd = (int)SDL_GetNumberProperty(props, SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1);

    if (!SDL_FlushIO(io)) {
        return 0;
    }
    if (f != NULL) {
        fd = fileno(f);
    }
    if (fd >= 0 && fsync(fd) != 0) {
        return SDL_SetError("can't sync: %s", strerror(errno));
    }
    return 1;
}

/* rename(2) replaces `to` atomically; syncing the folder makes the new name
 * itself survive a power loss. */
int Port_ReplaceFile(const char *from, const char *to) {
    const char *slash = SDL_strrchr(to, '/');
    char *dir;
    int fd;

    if (rename(from, to) != 0) {
        return SDL_SetError("can't rename %s to %s: %s", from, to, strerror(errno));
    }
    dir = slash != NULL ? SDL_strndup(to, (size_t)(slash - to) + 1) : SDL_strdup(".");
    if (dir != NULL && (fd = open(dir, O_RDONLY)) >= 0) {
        SyncFd(fd);
        close(fd);
    }
    SDL_free(dir);
    return 1;
}

/* Port_OpenShared (the Windows half above says why): here every open already shares the file,
 * so only the writers' lock is added (flock: gone with the stream, or the process). */
static int StreamFd(SDL_IOStream *io) {
    SDL_PropertiesID props = SDL_GetIOProperties(io);
    FILE *f = SDL_GetPointerProperty(props, SDL_PROP_IOSTREAM_STDIO_FILE_POINTER, NULL);

    return f != NULL ? fileno(f) : (int)SDL_GetNumberProperty(props, SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1);
}

SDL_IOStream *Port_OpenShared(const char *path, int write, int *busy) {
    SDL_IOStream *io;
    int fd;

    if (busy != NULL) {
        *busy = 0;
    }
    if (!write) {
        return SDL_IOFromFile(path, "rb");
    }
    fd = open(path, O_RDWR | O_CREAT, 0644);   /* made if it isn't there, never emptied by the open */
    if (fd < 0) {
        SDL_SetError("can't open %s: %s", path, strerror(errno));
        return NULL;
    }
    close(fd);
    io = SDL_IOFromFile(path, "r+b");
    if (io != NULL && (fd = StreamFd(io)) >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0) {
        if (busy != NULL) {
            *busy = 1;
        }
        SDL_CloseIO(io);
        SDL_SetError("%s is being written by another copy of the game", path);
        return NULL;
    }
    return io;
}

int Port_TruncateIO(SDL_IOStream *io) {
    int fd = StreamFd(io);

    if (!SDL_FlushIO(io) || fd < 0 || ftruncate(fd, 0) != 0 || SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) != 0) {
        return SDL_SetError("can't empty the file: %s", strerror(errno));
    }
    return 1;
}

static int IsRealFolder(const char *path) {
    struct stat st;

    return lstat(path, &st) == 0 && S_ISDIR(st.st_mode);
}
#endif

/* SDL_GetPathInfo follows links; IsRealFolder doesn't, so a symlink or
 * junction inside the tree (or the tree itself) is removed as a link and
 * its target left alone. */
static SDL_EnumerationResult SDLCALL RemoveEntry(void *userdata, const char *dir, const char *name) {
    char *path = NULL;

    (void)userdata;
    if (SDL_asprintf(&path, "%s%s", dir, name) >= 0) {
        Port_RemoveTree(path);
        SDL_free(path);
    }
    return SDL_ENUM_CONTINUE;
}

void Port_RemoveTree(const char *path) {
    if (IsRealFolder(path)) {
        SDL_EnumerateDirectory(path, RemoveEntry, NULL);
    }
    SDL_RemovePath(path);
}
