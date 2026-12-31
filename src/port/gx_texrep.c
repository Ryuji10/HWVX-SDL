/* Pictures drawn instead of the game's textures (gx_texrep.h). */
#include <SDL3/SDL.h>
#include "gx_texrep.h"

#define THREADS 2
#define MAX_READY (384u << 20)  /* bytes read and not yet drawn, at most */

enum { FILE_IDLE, FILE_QUEUED, FILE_READY, FILE_BAD };

typedef struct RepFile {
    char *path;
    const u8 *data;             /* or the file itself, `size` bytes */
    size_t size;
    int state;                  /* FILE_*; s.lock */
    GXTexRepImage img;
} RepFile;

typedef struct Job {
    struct Job *next;
    char *path;
    const u8 *data;
    size_t size;
    int file;
    u32 generation;
    u8 *alpha;
    int aw, ah, look;           /* GX_TEXREP_* */
} Job;

/* image handle -> file, open addressing; image 0: free */
typedef struct RepSlot {
    u32 image;
    int file;
    void *owner;
} RepSlot;

static struct {
    SDL_Mutex *lock;
    SDL_Condition *wake;
    int started;
    RepFile *files;
    int count;
    u32 generation;
    Job *first, *last;
    u32 readyBytes;
    RepFile own;                /* GX_TEXREP_OWN */
    u32 ownImage;               /* its texture, 0: none */
    u32 ownGeneration;
    u8 rows[64][3];             /* its colours, top to bottom; rowsOk: read */
    int rowsOk;
} s;

static RepSlot *s_slots;
static u32 s_numSlots;          /* a power of two */
u32 g_gxTexReps;

/* ---- addresses ------------------------------------------------------------- */

static RepFile *FileOf(int file) {
    return file == GX_TEXREP_OWN && s.ownImage != 0 ? &s.own : file >= 0 && file < s.count ? &s.files[file] : NULL;
}

static u32 GenerationOf(int file) {
    return file == GX_TEXREP_OWN ? s.ownGeneration : s.generation;
}

static u32 SlotOf(u32 image) {
    return (image * 0x9E3779B1u >> 7) & (s_numSlots - 1);
}

static void Put(u32 image, int file, void *owner) {
    u32 i = SlotOf(image);

    while (s_slots[i].image != 0 && s_slots[i].image != image) {
        i = (i + 1) & (s_numSlots - 1);
    }
    if (s_slots[i].image == 0) {
        g_gxTexReps++;
    }
    s_slots[i].image = image;
    s_slots[i].file = file;
    s_slots[i].owner = owner;
}

/* The table again without `owner`'s entries, at `size` slots. */
static int Rebuild(u32 size, const void *owner) {
    RepSlot *old = s_slots, *slots = SDL_calloc(size, sizeof(*slots));
    u32 n = s_numSlots, i;

    if (slots == NULL) {
        return 0;
    }
    s_slots = slots;
    s_numSlots = size;
    g_gxTexReps = s.ownImage != 0;
    for (i = 0; i < n; i++) {
        if (old[i].image != 0 && (owner == NULL || old[i].owner != owner)) {
            Put(old[i].image, old[i].file, old[i].owner);
        }
    }
    SDL_free(old);
    return 1;
}

void GX_TexRepSet(void *image, int file, void *owner) {
    if (image == NULL || file < 0 || file >= s.count) {
        return;
    }
    if ((g_gxTexReps + 1) * 2 > s_numSlots && !Rebuild(s_numSlots ? s_numSlots * 2 : 1024, NULL)) {
        return;
    }
    Put(HND(image), file, owner);
}

void GX_TexRepClear(void *owner) {
    u32 i;

    for (i = 0; g_gxTexReps != 0 && i < s_numSlots; i++) {
        if (s_slots[i].image != 0 && s_slots[i].owner == owner) {
            Rebuild(s_numSlots, owner);
            return;
        }
    }
}

int GX_TexRepFind(u32 image) {
    u32 i;

    if (g_gxTexReps == 0 || image == 0) {
        return 0;
    }
    if (image == s.ownImage) {
        return GX_TEXREP_OWN + 1;
    }
    if (s_slots == NULL) {
        return 0;
    }
    for (i = SlotOf(image); s_slots[i].image != 0; i = (i + 1) & (s_numSlots - 1)) {
        if (s_slots[i].image == image) {
            return s_slots[i].file + 1;
        }
    }
    return 0;
}

const char *GX_TexRepPath(int file) {
    const RepFile *f = FileOf(file);

    return f != NULL ? f->path : NULL;
}

u32 GX_TexRepKey(int file) {
    return ((u32)file * 0x9E3779B1u ^ GenerationOf(file) * 0x85EBCA6Bu) | 1;
}

/* ---- reading a file --------------------------------------------------------- */

/* The level below: each texel the average of four. */
static void Halve(const u8 *src, int w, int h, u8 *dst) {
    int dw = w > 1 ? w / 2 : 1, dh = h > 1 ? h / 2 : 1, x, y, c;

    for (y = 0; y < dh; y++) {
        const u8 *a = src + (size_t)(y * 2) * w * 4, *b = h > 1 ? a + (size_t)w * 4 : a;

        for (x = 0; x < dw; x++, dst += 4) {
            const u8 *p = a + x * 8, *q = b + x * 8;
            int r = w > 1 ? 4 : 0;

            for (c = 0; c < 4; c++) {
                dst[c] = (u8)((p[c] + p[r + c] + q[c] + q[r + c] + 2) >> 2);
            }
        }
    }
}

/* alpha (aw x ah) stretched over the w x h texels at px. */
static void StretchAlpha(u8 *px, int w, int h, const u8 *alpha, int aw, int ah) {
    int x, y;

    for (y = 0; y < h; y++) {
        f32 v = (y + 0.5f) * ah / h - 0.5f;
        int y0 = v > 0.0f ? (int)v : 0, y1 = y0 + 1 < ah ? y0 + 1 : ah - 1;
        f32 fy = v > 0.0f ? v - y0 : 0.0f;

        for (x = 0; x < w; x++, px += 4) {
            f32 u = (x + 0.5f) * aw / w - 0.5f;
            int x0 = u > 0.0f ? (int)u : 0, x1 = x0 + 1 < aw ? x0 + 1 : aw - 1;
            f32 fx = u > 0.0f ? u - x0 : 0.0f;
            f32 a = alpha[y0 * aw + x0] * (1.0f - fx) + alpha[y0 * aw + x1] * fx;
            f32 b = alpha[y1 * aw + x0] * (1.0f - fx) + alpha[y1 * aw + x1] * fx;

            px[3] = (u8)(a * (1.0f - fy) + b * fy + 0.5f);
        }
    }
}

/* Whether any of it is see-through: a picture saved without an alpha channel, or with all of it opaque, takes its
 * texture's own (a car's is how much its paint shines). */
static int HasAlpha(const u8 *px, int n) {
    int i;

    for (i = 0; i < n; i++) {
        if (px[i * 4 + 3] != 255) {
            return 1;
        }
    }
    return 0;
}

static void Recolour(u8 *px, size_t n, const u8 lut[256]) {
    for (; n > 0; n--, px += 4) {
        px[0] = lut[px[0]];
        px[1] = lut[px[1]];
        px[2] = lut[px[2]];
    }
}

/* The own picture as a surface: a JPEG too, and one larger than GX_TEXREP_MAX_SIDE halved until it fits. */
static SDL_Surface *ReadOwn(const Job *job) {
    int w = 0, h = 0;
    u8 *px = Port_PictureDecode(job->path, job->data, job->size, &w, &h);
    SDL_Surface *surf;

    while (px != NULL && (w > GX_TEXREP_MAX_SIDE || h > GX_TEXREP_MAX_SIDE)) {
        u8 *half = SDL_malloc((size_t)SDL_max(w / 2, 1) * SDL_max(h / 2, 1) * 4);

        if (half != NULL) {
            Halve(px, w, h, half);
        }
        SDL_free(px);
        px = half;
        w = SDL_max(w / 2, 1);
        h = SDL_max(h / 2, 1);
    }
    if (px == NULL) {
        return NULL;
    }
    surf = SDL_CreateSurface(w, h, SDL_PIXELFORMAT_RGBA32);
    if (surf != NULL) {
        int y;

        for (y = 0; y < h; y++) {
            SDL_memcpy((u8 *)surf->pixels + (size_t)y * surf->pitch, px + (size_t)y * w * 4, (size_t)w * 4);
        }
    }
    SDL_free(px);
    return surf;
}

/* Its colours by row, for GX_TexRepOwnRow. */
static void Rows(const SDL_Surface *surf, u8 rows[64][3]) {
    int r, x, y, c;

    for (r = 0; r < 64; r++) {
        int y0 = r * surf->h / 64, y1 = SDL_max((r + 1) * surf->h / 64, y0 + 1);
        u64 sum[3] = { 0, 0, 0 }, n = 0;

        for (y = y0; y < y1; y += SDL_max((y1 - y0) / 4, 1)) {
            const u8 *p = (const u8 *)surf->pixels + (size_t)y * surf->pitch;

            for (x = 0; x < surf->w; x += 4, n++) {
                for (c = 0; c < 3; c++) {
                    sum[c] += p[x * 4 + c];
                }
            }
        }
        for (c = 0; c < 3; c++) {
            rows[r][c] = (u8)(sum[c] / SDL_max(n, 1));
        }
    }
}

static int Read(const Job *job, GXTexRepImage *out) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
    SDL_Surface *surf = job->file == GX_TEXREP_OWN ? ReadOwn(job) : SDL_LoadPNG(job->path), *rgba;
    int w, h, y;
    size_t texels = 0;
    u8 *p, *base, root[256], square[256];

    SDL_zerop(out);
    if (surf == NULL) {
        Port_Log("%s: %s: %s", job->file == GX_TEXREP_OWN ? "sky" : "texture pack", job->path != NULL ? job->path : "(built in)",
                 job->file == GX_TEXREP_OWN ? "not a PNG or JPEG picture" : SDL_GetError());
        return 0;
    }
    if (surf->w < 1 || surf->h < 1 || surf->w > GX_TEXREP_MAX_SIDE || surf->h > GX_TEXREP_MAX_SIDE) {
        Port_Log("texture pack: %s: %d x %d is too big (%d a side at most)", job->path, surf->w, surf->h, GX_TEXREP_MAX_SIDE);
        SDL_DestroySurface(surf);
        return 0;
    }
    rgba = SDL_ConvertSurface(surf, SDL_PIXELFORMAT_RGBA32);
    SDL_DestroySurface(surf);
    if (rgba == NULL) {
        return 0;
    }
    if (job->file == GX_TEXREP_OWN) {
        u8 rows[64][3];

        Rows(rgba, rows);
        SDL_LockMutex(s.lock);
        if (job->generation == s.ownGeneration) {
            SDL_memcpy(s.rows, rows, sizeof(s.rows));
            s.rowsOk = 1;
        }
        SDL_UnlockMutex(s.lock);
    }
    out->w = rgba->w;
    out->h = rgba->h;
    for (w = out->w, h = out->h;; w = w > 1 ? w / 2 : 1, h = h > 1 ? h / 2 : 1) {
        texels += (size_t)w * h;
        out->levels++;
        if ((w == 1 && h == 1) || out->levels == PORT_MAX_TEX_LEVELS) {
            break;
        }
    }
    out->texels = (u32)texels;
    out->px = SDL_malloc(texels * 4);
    if (out->px == NULL) {
        SDL_DestroySurface(rgba);
        return 0;
    }
    for (y = 0; y < out->h; y++) {      /* the game's textures are stored bottom row first */
        SDL_memcpy(out->px + (size_t)(out->h - 1 - y) * out->w * 4, (const u8 *)rgba->pixels + (size_t)y * rgba->pitch,
                   (size_t)out->w * 4);
    }
    SDL_DestroySurface(rgba);
    if (job->alpha != NULL && !HasAlpha(out->px, out->w * out->h)) {
        StretchAlpha(out->px, out->w, out->h, job->alpha, job->aw, job->ah);
    }
    base = out->px;
    if (job->look != GX_TEXREP_PLAIN) {
        for (y = 0; y < 256; y++) {
            root[y] = (u8)(SDL_sqrtf(255.0f * y) + 0.5f);
            square[y] = (u8)((y * y + 127) / 255);
        }
        if (job->look == GX_TEXREP_SQUARED && (base = SDL_malloc((size_t)out->w * out->h * 4)) != NULL) {
            SDL_memcpy(base, out->px, (size_t)out->w * out->h * 4);     /* the levels come from it; the file's stay */
        } else {
            base = out->px;
        }
        Recolour(base, (size_t)out->w * out->h, root);
    }
    p = base;
    w = out->w;
    h = out->h;
    for (y = 1; y < out->levels; y++) {
        u8 *next = p == base ? out->px + (size_t)w * h * 4 : p + (size_t)w * h * 4;

        Halve(p, w, h, next);
        p = next;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
    }
    if (base != out->px) {
        SDL_free(base);
        Recolour(out->px + (size_t)out->w * out->h * 4, texels - (size_t)out->w * out->h, square);
    }
    return 1;
#else
    SDL_zerop(out);
    return 0;                           /* this build's SDL reads no PNG */
#endif
}

/* A job's end, under the lock: kept if the pack is still the same. */
static void Finish(Job *job, GXTexRepImage *img, int ok) {
    RepFile *f = FileOf(job->file);

    if (job->generation == GenerationOf(job->file) && f != NULL) {
        f->img = *img;
        f->state = ok ? FILE_READY : FILE_BAD;
        s.readyBytes += img->texels * 4;
    } else {
        SDL_free(img->px);
    }
    SDL_free(job->alpha);
    SDL_free(job->path);
    SDL_free(job);
}

static int SDLCALL Worker(void *unused) {
    (void)unused;
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW);
    for (;;) {
        GXTexRepImage img;
        Job *job;
        int ok;

        SDL_LockMutex(s.lock);
        while ((job = s.first) == NULL) {
            SDL_WaitCondition(s.wake, s.lock);
        }
        s.first = job->next;
        if (s.first == NULL) {
            s.last = NULL;
        }
        SDL_UnlockMutex(s.lock);
        ok = Read(job, &img);
        SDL_LockMutex(s.lock);
        Finish(job, &img, ok);
        SDL_UnlockMutex(s.lock);
    }
    return 0;
}

static int Start(void) {
    int i;

    if (s.started) {
        return 1;
    }
    s.lock = SDL_CreateMutex();
    s.wake = SDL_CreateCondition();
    if (s.lock == NULL || s.wake == NULL) {
        return 0;
    }
    for (i = 0; i < THREADS; i++) {
        SDL_Thread *t = SDL_CreateThread(Worker, "texture pack", NULL);

        if (t != NULL) {
            SDL_DetachThread(t);
            s.started = 1;
        }
    }
    return s.started;
}

/* HWVX_TEXPACK_SYNC=1 (tests): read where it is first drawn, waiting for it. */
static int Sync(void) {
    static int sync = -1;

    if (sync < 0) {
        const char *e = SDL_getenv("HWVX_TEXPACK_SYNC");

        sync = e != NULL && *e == '1';
    }
    return sync;
}

/* ---- the files --------------------------------------------------------------- */

void GX_TexRepFiles(const char *const *paths, int count) {
    Job *own = NULL;
    int i;

    if (!Start()) {
        return;
    }
    SDL_LockMutex(s.lock);
    while (s.first != NULL) {
        Job *job = s.first;

        s.first = job->next;
        if (job->file == GX_TEXREP_OWN) {       /* no pack's: it stays */
            job->next = own;
            own = job;
            continue;
        }
        SDL_free(job->alpha);
        SDL_free(job->path);
        SDL_free(job);
    }
    s.first = own;
    for (s.last = own; s.last != NULL && s.last->next != NULL; s.last = s.last->next) {
    }
    for (i = 0; i < s.count; i++) {
        SDL_free(s.files[i].path);
        SDL_free(s.files[i].img.px);
    }
    SDL_free(s.files);
    s.files = count > 0 ? SDL_calloc((size_t)count, sizeof(*s.files)) : NULL;
    s.count = s.files != NULL ? count : 0;
    s.generation++;
    s.readyBytes = s.own.state == FILE_READY ? s.own.img.texels * 4 : 0;
    for (i = 0; i < s.count; i++) {
        s.files[i].path = SDL_strdup(paths[i]);
    }
    SDL_UnlockMutex(s.lock);
    if (s_slots != NULL) {
        SDL_memset(s_slots, 0, s_numSlots * sizeof(*s_slots));
    }
    g_gxTexReps = s.ownImage != 0;
}

int GX_TexRepWants(int file) {
    int wants;

    if (FileOf(file) == NULL) {
        return 0;
    }
    SDL_LockMutex(s.lock);
    wants = FileOf(file)->state == FILE_IDLE && s.readyBytes < MAX_READY;
    SDL_UnlockMutex(s.lock);
    return wants;
}

const GXTexRepImage *GX_TexRepTake(int file, u8 *alpha, int aw, int ah, int look) {
    RepFile *f;
    const GXTexRepImage *img = NULL;
    Job *job = NULL;

    if (FileOf(file) == NULL) {
        SDL_free(alpha);
        return NULL;
    }
    SDL_LockMutex(s.lock);
    f = FileOf(file);
    if (f->state == FILE_IDLE && s.readyBytes < MAX_READY && (job = SDL_calloc(1, sizeof(*job))) != NULL) {
        job->path = f->path != NULL ? SDL_strdup(f->path) : NULL;
        job->data = f->data;
        job->size = f->size;
        job->file = file;
        job->generation = GenerationOf(file);
        job->alpha = alpha;
        job->aw = aw;
        job->ah = ah;
        job->look = look;
        alpha = NULL;
        f->state = FILE_QUEUED;
        if (Sync()) {
            GXTexRepImage got;
            int ok = Read(job, &got);

            Finish(job, &got, ok);
        } else {
            if (s.last != NULL) {
                s.last->next = job;
            } else {
                s.first = job;
            }
            s.last = job;
            SDL_SignalCondition(s.wake);
        }
    }
    if (f->state == FILE_READY) {
        img = &f->img;
    }
    SDL_UnlockMutex(s.lock);
    SDL_free(alpha);
    return img;
}

void GX_TexRepDone(int file) {
    RepFile *f;

    if (FileOf(file) == NULL) {
        return;
    }
    SDL_LockMutex(s.lock);
    f = FileOf(file);
    if (f->state == FILE_READY) {
        s.readyBytes -= f->img.texels * 4;
        SDL_free(f->img.px);
        SDL_zero(f->img);
        f->state = FILE_IDLE;
    }
    SDL_UnlockMutex(s.lock);
}

/* ---- the one of our own ------------------------------------------------------- */

void GX_TexRepOwn(void *image, const char *path, const u8 *data, size_t size) {
    if (!Start()) {
        return;
    }
    SDL_LockMutex(s.lock);
    if (s.own.state == FILE_READY) {
        s.readyBytes -= s.own.img.texels * 4;
    }
    SDL_free(s.own.img.px);
    SDL_free(s.own.path);
    SDL_zero(s.own);
    s.ownGeneration++;
    s.rowsOk = 0;
    g_gxTexReps -= s.ownImage != 0;
    s.ownImage = image != NULL ? HND(image) : 0;
    g_gxTexReps += s.ownImage != 0;
    if (image != NULL) {
        s.own.path = path != NULL ? SDL_strdup(path) : NULL;
        s.own.data = data;
        s.own.size = size;
    }
    SDL_UnlockMutex(s.lock);
}

int GX_TexRepOwnRow(f32 y0, f32 y1, u8 rgb[3]) {
    int a = SDL_clamp((int)(y0 * 64.0f), 0, 63), b = SDL_clamp((int)(y1 * 64.0f), a, 63), r, c, ok;

    if (!s.started) {
        return 0;
    }
    SDL_LockMutex(s.lock);
    ok = s.rowsOk;
    for (c = 0; ok && c < 3; c++) {
        u32 sum = 0;

        for (r = a; r <= b; r++) {
            sum += s.rows[r][c];
        }
        rgb[c] = (u8)(sum / (u32)(b - a + 1));
    }
    SDL_UnlockMutex(s.lock);
    return ok;
}
