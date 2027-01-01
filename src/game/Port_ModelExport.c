/* The cars as model files: hwvx --export-models (the launcher's Mods page).
 * Each car of the game being played, the prototype's among them, is loaded as
 * a race loads it and written as a binary glTF file (.glb), which Blender and
 * most other 3D programs open as it is: its parts where the bones have them at
 * rest, its normals, and its textures inside as PNG pictures. A car with skins
 * (Port_Skins.h) is written once more in each.
 *
 * What the game draws and glTF has no word for:
 *  - groups drawn as the reflection picture alone (chrome, glass: flag 2) are
 *    metal in the group's colour, and groups that get it on top of their
 *    texture (paint: 0x10) a clear coat;
 *  - the damaged versions of the parts that break off are left out;
 *  - only the nearest level of detail is written.
 * A model from here, changed in Blender, can be a car of a mod's (Port_CarModel.c reads the same names).
 *
 * The game's axes are glTF's (y up, z the way the car faces) and so is its
 * unit; pictures are written top row first, so v is turned over.
 *
 * Beside the models: a README, cars.json (each file, and where the game looks
 * for that car's menu picture) and "Make Icons.py", a script for Blender that
 * lines a car up as the vehicle select's pictures have it and saves the
 * picture there (assets/blender/make_icons.py, with this folder's path put
 * in). Port-only. */
#include <SDL3/SDL.h>
#include <stdarg.h>

#include "common.h"
#include "CarA.h"
#include "Gfx.h"
#include "Motion.h"
#include "Port_Content.h"
#include "Port_ModelExport.h"
#include "Port_Proto.h"
#include "Port_Skins.h"
#include "Port_TexPack.h"
#include "World.h"
#include "gx_render.h"
#include "gx_skin.h"
#include "gx_texrep.h"
#include "make_icons_py.h"      /* generated: assets/blender/make_icons.py */

extern StreamingPack *g_StreamingDataPacks[11];
extern u32 g_MaxStreamingDataPacks[11];
extern GXTexObj m_gxTexObjArray[];

enum { ALPHA_NONE, ALPHA_BLEND, ALPHA_ADD };
enum { MAX_BONES = 64, MAX_MATERIALS = 64, MAX_SIDE = 4096 };
enum { GROUP_ALPHA = 0x81, GROUP_ENV_ONLY = 2, GROUP_LIT = 4, GROUP_ENV_OVER = 0x10, GROUP_NOT_DRAWN = 0x4000 };

/* ---- text and bytes that grow --------------------------------------------------- */

typedef struct Buf {
    u8 *p;
    size_t n, cap;
    int failed;
} Buf;

static void *Room(Buf *b, size_t n) {
    void *at;

    if (b->n + n > b->cap) {
        size_t cap = SDL_max(b->cap * 2, b->n + n + 4096);
        u8 *p = SDL_realloc(b->p, cap);

        if (p == NULL) {
            b->failed = 1;
            return NULL;
        }
        b->p = p;
        b->cap = cap;
    }
    at = b->p + b->n;
    b->n += n;
    return at;
}

static void Put(Buf *b, const void *p, size_t n) {
    void *at = Room(b, n);

    if (at != NULL && n > 0) {
        SDL_memcpy(at, p, n);
    }
}

static void Pad(Buf *b, u8 with) {
    while (b->n & 3) {
        Put(b, &with, 1);
        if (b->failed) {
            return;
        }
    }
}

static void Text(Buf *b, const char *fmt, ...) SDL_PRINTF_VARARG_FUNC(2);
static void Text(Buf *b, const char *fmt, ...) {
    char *s = NULL;
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = SDL_vasprintf(&s, fmt, ap);
    va_end(ap);
    if (n < 0) {
        b->failed = 1;
        return;
    }
    Put(b, s, (size_t)n);
    SDL_free(s);
}

/* s in quotes, as JSON (and Python) reads it. */
static void Quoted(Buf *b, const char *s) {
    Put(b, "\"", 1);
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') {
            Put(b, "\\", 1);
        }
        if ((u8)*s < 0x20) {
            Text(b, "\\u%04x", (u8)*s);
        } else {
            Put(b, s, 1);
        }
    }
    Put(b, "\"", 1);
}

static void Drop(Buf *b) {
    SDL_free(b->p);
    SDL_zerop(b);
}

/* ---- a file being made ---------------------------------------------------------- */

typedef struct Material {
    u16 tex;                    /* its texture slot, 0xFFFF: none */
    u32 kind;                   /* the group flags that matter */
    GXColor color;
    int alpha;                  /* ALPHA_* */
} Material;

typedef struct Glb {
    Buf bin, views, accessors, meshes, nodes, materials, images, textures, samplers;
    int numViews, numAccessors, numMeshes, numNodes, numMaterials, numImages;
    Material material[MAX_MATERIALS];
    u16 imageTex[MAX_MATERIALS];
    int imageAlpha[MAX_MATERIALS];
    u32 triangles;
    u32 skin;                   /* GX_SkinFind's number, 0: as the car comes */
    const DataPack *pack;
    const char *archive;
    u32 id;
} Glb;

static int View(Glb *g, const void *data, size_t n, int target) {
    size_t at;

    Pad(&g->bin, 0);
    at = g->bin.n;
    Put(&g->bin, data, n);
    Text(&g->views, "%s{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u", g->numViews ? "," : "", (unsigned)at, (unsigned)n);
    if (target != 0) {
        Text(&g->views, ",\"target\":%d", target);
    }
    Text(&g->views, "}");
    return g->numViews++;
}

static int Accessor(Glb *g, int view, int component, u32 count, const char *type, const f32 *lo, const f32 *hi) {
    Text(&g->accessors, "%s{\"bufferView\":%d,\"componentType\":%d,\"count\":%u,\"type\":\"%s\"", g->numAccessors ? "," : "",
         view, component, (unsigned)count, type);
    if (lo != NULL) {
        Text(&g->accessors, ",\"min\":[%.9g,%.9g,%.9g],\"max\":[%.9g,%.9g,%.9g]", lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
    }
    Text(&g->accessors, "}");
    return g->numAccessors++;
}

/* ---- pictures ------------------------------------------------------------------- */

/* What texture slot `tex` is drawn as while the skin is worn: RGBA, top row first, SDL_free it. */
static u8 *Picture(const Glb *g, u16 tex, int *w, int *h) {
    const GXTexObj *obj = &m_gxTexObjArray[tex];
    const GXTexMod *mod = NULL;
    GXPortTexInfo info;
    int file = -1, y, i, n;
    u8 *own, *px = NULL;

    if (!GX_PortTexObjInfo(obj, &info) || info.w <= 0 || info.h <= 0 || info.w > MAX_SIDE || info.h > MAX_SIDE ||
        (own = SDL_malloc((size_t)info.w * info.h * 4)) == NULL) {
        return NULL;
    }
    if (!GX_PortDecodeTexObj(obj, 0, own)) {
        SDL_free(own);
        return NULL;
    }
    for (y = 0; y < info.h / 2; y++) {
        for (i = 0; i < info.w * 4; i++) {
            u8 *a = &own[y * info.w * 4 + i], *b = &own[(info.h - 1 - y) * info.w * 4 + i], t = *a;

            *a = *b;
            *b = t;
        }
    }
    if (g->skin == 0 || !GX_SkinFind(g->skin, obj->dummy[0], &file, &mod) || file < 0) {
        file = GX_TexRepFind(obj->dummy[0]) - 1;        /* the texture pack's */
    }
    if (file >= 0) {
        px = Port_PictureRead(GX_TexRepPath(file), GX_TEXREP_MAX_SIDE, w, h);
    }
    if (px != NULL) {
        int opaque = 1;

        for (i = 0, n = *w * *h; i < n && opaque; i++) {
            opaque = px[i * 4 + 3] == 255;
        }
        for (i = 0; opaque && i < n; i++) {     /* no alpha of its own: the texture's, as the game draws it */
            px[i * 4 + 3] = own[(((i / *w) * info.h / *h) * info.w + (i % *w) * info.w / *w) * 4 + 3];
        }
        SDL_free(own);
    } else {
        px = own;
        *w = info.w;
        *h = info.h;
    }
    if (mod != NULL) {
        GX_TexModApply(mod, px, *w, *h, 0);
    }
    return px;
}

/* The picture as a PNG file's bytes; without its alpha when the car's paint doesn't use it (the
 * game doesn't either, and a program may take it for see-through). */
static int Png(Buf *out, const u8 *px, int w, int h, int alpha) {
#if SDL_VERSION_ATLEAST(3, 4, 0)
    SDL_Surface *surf = SDL_CreateSurface(w, h, alpha ? SDL_PIXELFORMAT_RGBA32 : SDL_PIXELFORMAT_RGB24);
    SDL_IOStream *io = SDL_IOFromDynamicMem();
    int x, y, bpp = alpha ? 4 : 3, ok = 0;
    Sint64 size;

    if (surf != NULL && io != NULL) {
        for (y = 0; y < h; y++) {
            const u8 *s = px + (size_t)y * w * 4;
            u8 *d = (u8 *)surf->pixels + (size_t)y * surf->pitch;

            for (x = 0; x < w; x++, s += 4, d += bpp) {
                SDL_memcpy(d, s, (size_t)bpp);
            }
        }
        if (SDL_SavePNG_IO(surf, io, false) && (size = SDL_TellIO(io)) > 0) {
            void *at = Room(out, (size_t)size);

            ok = at != NULL && SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) == 0 && SDL_ReadIO(io, at, (size_t)size) == (size_t)size;
        }
    }
    SDL_DestroySurface(surf);
    if (io != NULL) {
        SDL_CloseIO(io);
    }
    return ok;
#else
    SDL_SetError("this build's SDL writes no PNG");
    return 0;
#endif
}

/* The slot's name in the texture export ("HW_Cars/car_3/0"): its own pack's, or a shared one's. */
static void TextureName(const Glb *g, u16 tex, char *out, size_t size) {
    u32 t, k, i;

    for (i = 0; i < g->pack->numTextures; i++) {
        if (GETP(g->pack->textureIDs)[i] == tex) {
            Port_TexPackTextureName(g->pack, g->archive, 0, g->id, i, out, size);
            return;
        }
    }
    for (t = 0; t < 11; t++) {
        for (k = 0; g_StreamingDataPacks[t] != NULL && k < g_MaxStreamingDataPacks[t]; k++) {
            const StreamingPack *p = &g_StreamingDataPacks[t][k];

            for (i = 0; p->used && GETP(p->pack.textureIDs) != NULL && i < p->pack.numTextures; i++) {
                if (GETP(p->pack.textureIDs)[i] == tex) {
                    Port_TexPackTextureName(&p->pack, GETP(p->name), t, p->id, i, out, size);
                    return;
                }
            }
        }
    }
    SDL_snprintf(out, size, "texture_%u", tex);
}

/* The GameCube's wrap mode as glTF has it: clamp, repeat, mirror. */
static int Wrap(int mode) {
    return mode == 0 ? 33071 : mode == 2 ? 33648 : 10497;
}

/* The image (and texture) of a slot, -1 if it can't be read. */
static int ImageOf(Glb *g, u16 tex, int alpha) {
    GXPortTexInfo info = { 0 };
    char name[128];
    Buf png = { 0 };
    int w = 0, h = 0, i, ok;
    u8 *px;

    for (i = 0; i < g->numImages; i++) {
        if (g->imageTex[i] == tex && g->imageAlpha[i] == alpha) {
            return i;
        }
    }
    if (g->numImages == MAX_MATERIALS || (px = Picture(g, tex, &w, &h)) == NULL) {
        return -1;
    }
    for (i = 0; alpha == ALPHA_ADD && i < w * h; i++) {      /* light added to what is behind: as see-through as it is dark */
        u8 *p = &px[i * 4];
        int k, most = SDL_max(SDL_max(p[0], p[1]), p[2]);

        for (k = 0; k < 3; k++) {
            p[k] = (u8)(most > 0 ? p[k] * 255 / most : 0);
        }
        p[3] = (u8)most;
    }
    ok = Png(&png, px, w, h, alpha);
    SDL_free(px);
    if (!ok) {
        Drop(&png);
        return -1;
    }
    GX_PortTexObjInfo(&m_gxTexObjArray[tex], &info);
    TextureName(g, tex, name, sizeof(name));
    i = View(g, png.p, png.n, 0);
    Drop(&png);
    Text(&g->images, "%s{\"mimeType\":\"image/png\",\"bufferView\":%d,\"name\":", g->numImages ? "," : "", i);
    Quoted(&g->images, name);
    Text(&g->images, "}");
    Text(&g->textures, "%s{\"sampler\":%d,\"source\":%d}", g->numImages ? "," : "", g->numImages, g->numImages);
    Text(&g->samplers, "%s{\"magFilter\":9729,\"minFilter\":9987,\"wrapS\":%d,\"wrapT\":%d}", g->numImages ? "," : "",
         Wrap(info.wrapS), Wrap(info.wrapT));
    g->imageTex[g->numImages] = tex;
    g->imageAlpha[g->numImages] = alpha;
    return g->numImages++;
}

/* sRGB as the game has colours, linear as glTF does. */
static f32 Linear(u8 c) {
    f32 v = (f32)c / 255.0f;

    return v <= 0.04045f ? v / 12.92f : SDL_powf((v + 0.055f) / 1.055f, 2.4f);
}

static int MaterialOf(Glb *g, const GeometryGroup *grp) {
    Material m;
    int i, image = -1;
    f32 rgb[3] = { 1.0f, 1.0f, 1.0f };

    SDL_zero(m);
    m.kind = grp->flags & (GROUP_ENV_ONLY | GROUP_ENV_OVER | GROUP_LIT);
    m.alpha = !(grp->flags & GROUP_ALPHA) ? ALPHA_NONE : grp->blendMode == 2 ? ALPHA_ADD : ALPHA_BLEND;
    if (m.alpha) {
        m.kind &= ~(u32)GROUP_ENV_ONLY;         /* RenderGroup's order */
    }
    m.tex = m.kind & GROUP_ENV_ONLY ? 0xFFFF : grp->texture;
    if (m.kind & (GROUP_ENV_ONLY | GROUP_ENV_OVER)) {
        m.color = grp->color;
    }
    for (i = 0; i < g->numMaterials; i++) {
        if (SDL_memcmp(&g->material[i], &m, sizeof(m)) == 0) {
            return i;
        }
    }
    if (g->numMaterials == MAX_MATERIALS) {
        return -1;
    }
    if (m.tex < PORT_MAX_TEXTURES) {
        image = ImageOf(g, m.tex, m.alpha);
    }
    if (m.kind & GROUP_ENV_ONLY) {
        rgb[0] = Linear(m.color.r);
        rgb[1] = Linear(m.color.g);
        rgb[2] = Linear(m.color.b);
    }
    Text(&g->materials, "%s{\"name\":\"%s %d\",\"doubleSided\":true,\"pbrMetallicRoughness\":{\"metallicFactor\":%d,"
         "\"roughnessFactor\":%s,\"baseColorFactor\":[%.5f,%.5f,%.5f,1]", g->numMaterials ? "," : "",
         m.kind & GROUP_ENV_ONLY ? "Chrome" : m.alpha ? "Glass" : m.kind & GROUP_ENV_OVER ? "Paint" : "Plain", g->numMaterials,
         (m.kind & GROUP_ENV_ONLY) != 0, m.kind & GROUP_ENV_ONLY ? "0.12" : m.kind & GROUP_ENV_OVER ? "0.45" : "0.7",
         rgb[0], rgb[1], rgb[2]);
    if (image >= 0) {
        Text(&g->materials, ",\"baseColorTexture\":{\"index\":%d}", image);
    }
    Text(&g->materials, "}");
    if (m.kind & GROUP_ENV_OVER) {      /* its reflection's colour and how much of it, as a mod's car reads them (Port_CarModel.c) */
        Text(&g->materials, ",\"extras\":{\"shine\":\"%02X%02X%02X%02X\"}", grp->color.r, grp->color.g, grp->color.b, grp->color.a);
    }
    Text(&g->materials, "%s%s}", m.alpha ? ",\"alphaMode\":\"BLEND\"" : "",
         m.kind & GROUP_ENV_OVER ? ",\"extensions\":{\"KHR_materials_clearcoat\":{\"clearcoatFactor\":1,"
                                   "\"clearcoatRoughnessFactor\":0.05}}" : "");
    g->material[g->numMaterials] = m;
    return g->numMaterials++;
}

/* ---- geometry ------------------------------------------------------------------- */

/* v by the row vector matrix m (its rows the axes, row 3 the place); normals without that. */
static void Turned(const f32 *m, const f32 *v, int place, f32 *out) {
    int i;

    for (i = 0; i < 3; i++) {
        out[i] = v[0] * m[i] + v[1] * m[4 + i] + v[2] * m[8 + i] + (place ? m[12 + i] : 0.0f);
    }
}

/* One group as a mesh's primitive; what was written, 0 for nothing. */
static int Primitive(Glb *g, Geometry *lod, const GeometryGroup *grp, const f32 *bones, u32 numBones, int first) {
    const u32 *arrays = (const u32 *)GETP(lod->lodDistances);
    const u16 *list = GETP(grp->displayList);
    const f32 (*pos)[4], (*nrm)[4], (*uv)[2];
    const u32 *counts = NULL;
    static u16 map[0x10000];
    u32 i, k, n = 0, tris = grp->dlSize, verts = 0;
    u32 *idx, *from;
    f32 *out, lo[3], hi[3];
    int material, a[4] = { -1, -1, -1, -1 };

    if (arrays == NULL || list == NULL || tris == 0 || tris > 0x20000 || arrays[0] == 0 || (grp->flags & GROUP_NOT_DRAWN)) {
        return 0;
    }
    if (list[0] & 0x8000) {     /* strips: {count, indices} up to 0xFFFF */
        const u16 *p = list;

        for (tris = 0; *p != 0xFFFF; p += 1 + (*p & 0x7FFF)) {
            tris += (*p & 0x7FFF) > 2 ? (*p & 0x7FFFu) - 2 : 0;
        }
    }
    if ((material = MaterialOf(g, grp)) < 0) {
        return 0;
    }
    idx = SDL_malloc((size_t)tris * 3 * sizeof(*idx));
    from = SDL_malloc((size_t)tris * 3 * sizeof(*from));
    out = SDL_malloc((size_t)tris * 3 * 3 * sizeof(*out));
    if (idx == NULL || from == NULL || out == NULL) {
        SDL_free(idx);
        SDL_free(from);
        SDL_free(out);
        return 0;
    }
    pos = PTR(arrays[0]);
    uv = arrays[2] != 0 ? PTR(arrays[2]) : NULL;
    nrm = arrays[3] != 0 ? PTR(arrays[3]) : NULL;
    if (list[0] & 0x8000) {
        const u16 *p = list;

        for (; *p != 0xFFFF; p += 1 + (*p & 0x7FFF)) {
            for (i = 0; i + 2 < (u32)(*p & 0x7FFF); i++) {
                idx[n++] = p[1 + i];
                idx[n++] = p[1 + i + 1 + (i & 1)];
                idx[n++] = p[1 + i + 2 - (i & 1)];
            }
        }
    } else {
        for (n = 0; n < tris * 3; n++) {
            idx[n] = list[n];
        }
    }
    for (i = k = 0; i + 2 < n; i += 3) {        /* no slivers, and wound the way the normals face */
        u32 *t = &idx[i], s;

        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) {
            continue;
        }
        if (nrm != NULL) {
            const f32 *p = pos[t[0]], *q = pos[t[1]], *r = pos[t[2]];
            f32 e[3] = { q[0] - p[0], q[1] - p[1], q[2] - p[2] }, f[3] = { r[0] - p[0], r[1] - p[1], r[2] - p[2] };
            f32 c[3] = { e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0] }, d = 0.0f;

            for (s = 0; s < 3; s++) {
                d += c[s] * (nrm[t[0]][s] + nrm[t[1]][s] + nrm[t[2]][s]);
            }
            if (d < 0.0f) {
                s = t[1];
                t[1] = t[2];
                t[2] = s;
            }
        }
        SDL_memmove(&idx[k], t, 3 * sizeof(*t));
        k += 3;
    }
    n = k;
    SDL_memset(map, 0xFF, sizeof(map));
    for (i = 0; i < n; i++) {
        u32 v = idx[i];

        if (map[v] == 0xFFFF) {
            map[v] = (u16)verts;
            from[verts++] = v;
        }
        idx[i] = map[v];
    }
    if (n == 0) {
        SDL_free(idx);
        SDL_free(from);
        SDL_free(out);
        return 0;
    }
    if (bones != NULL) {        /* a skinned level: its vertices by bone, each in its bone's space */
        counts = SLOT_LOAD(const u32 *, &lod->bboxMin[0]);
    }
    for (k = 0; k < 2; k++) {           /* positions, normals */
        const f32 (*src)[4] = k ? nrm : pos;

        for (i = 0; src != NULL && i < verts; i++) {
            const f32 *v = src[from[i]];

            if (counts != NULL) {
                u32 b = 0, end = counts[0];

                while (from[i] >= end && b + 1 < numBones && b + 1 < 8) {
                    end += counts[++b];
                }
                Turned(bones + b * 16, v, k == 0, &out[i * 3]);
            } else {
                SDL_memcpy(&out[i * 3], v, 3 * sizeof(f32));
            }
        }
        for (i = 0; k == 0 && i < verts; i++) {
            int c;

            for (c = 0; c < 3; c++) {
                lo[c] = i == 0 ? out[c] : SDL_min(lo[c], out[i * 3 + c]);
                hi[c] = i == 0 ? out[c] : SDL_max(hi[c], out[i * 3 + c]);
            }
        }
        for (i = 0; k == 1 && src != NULL && i < verts; i++) {      /* (glTF wants them of length 1) */
            f32 *v = &out[i * 3], len = SDL_sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            int c;

            for (c = 0; c < 3; c++) {
                v[c] = len > 1e-6f ? v[c] / len : c == 1 ? 1.0f : 0.0f;
            }
        }
        if (src != NULL) {
            a[k] = Accessor(g, View(g, out, (size_t)verts * 12, 34962), 5126, verts, "VEC3", k == 0 ? lo : NULL, hi);
        }
    }
    if (uv != NULL && !(grp->flags & GROUP_ENV_ONLY)) {
        for (i = 0; i < verts; i++) {
            out[i * 2] = uv[from[i]][0];
            out[i * 2 + 1] = 1.0f - uv[from[i]][1];
        }
        a[2] = Accessor(g, View(g, out, (size_t)verts * 8, 34962), 5126, verts, "VEC2", NULL, NULL);
    }
    for (i = 0; i < n; i++) {
        ((u16 *)idx)[i] = (u16)idx[i];
    }
    a[3] = Accessor(g, View(g, idx, (size_t)n * 2, 34963), 5123, n, "SCALAR", NULL, NULL);
    Text(&g->meshes, "%s{\"attributes\":{\"POSITION\":%d", first ? "" : ",", a[0]);
    if (a[1] >= 0) {
        Text(&g->meshes, ",\"NORMAL\":%d", a[1]);
    }
    if (a[2] >= 0) {
        Text(&g->meshes, ",\"TEXCOORD_0\":%d", a[2]);
    }
    Text(&g->meshes, "},\"indices\":%d,\"material\":%d}", a[3], material);
    g->triangles += n / 3;
    SDL_free(idx);
    SDL_free(from);
    SDL_free(out);
    return 1;
}

/* A geometry's nearest level as a node of its own. at: its bone's matrix; NULL: a skinned one, by
 * bones. */
static void Part(Glb *g, Geometry *geom, const char *name, const f32 *at, const f32 *offset, const f32 *bones, u32 numBones) {
    Geometry *lod = geom != NULL && geom->numGroups != 0 ? (Geometry *)GETP(geom->groups) : NULL;
    size_t was;
    u32 i, n = 0;

    if (lod == NULL || (lod->portLayout != PORT_LAYOUT_INDEXED && lod->portLayout != PORT_LAYOUT_INDEXED_NOCULL)) {
        return;
    }
    was = g->meshes.n;
    Text(&g->meshes, "%s{\"name\":", g->numMeshes ? "," : "");
    Quoted(&g->meshes, name);
    Text(&g->meshes, ",\"primitives\":[");
    for (i = 0; i < lod->numGroups; i++) {
        n += (u32)Primitive(g, lod, &GETP(lod->groups)[i], at == NULL ? bones : NULL, numBones, n == 0);
    }
    if (n == 0) {
        g->meshes.n = was;
        return;
    }
    Text(&g->meshes, "]}");
    Text(&g->nodes, ",{\"name\":");
    Quoted(&g->nodes, name);
    Text(&g->nodes, ",\"mesh\":%d", g->numMeshes++);
    if (at != NULL) {
        f32 p[3] = { at[12], at[13], at[14] };

        if (offset != NULL) {
            Turned(at, offset, 1, p);
        }
        Text(&g->nodes, ",\"matrix\":[%.7g,%.7g,%.7g,0,%.7g,%.7g,%.7g,0,%.7g,%.7g,%.7g,0,%.7g,%.7g,%.7g,1]", at[0], at[1],
             at[2], at[4], at[5], at[6], at[8], at[9], at[10], p[0], p[1], p[2]);
    }
    Text(&g->nodes, "}");
    g->numNodes++;
}

static u32 Triangles(const Geometry *geom) {
    const Geometry *lod = geom != NULL && geom->numGroups != 0 ? (const Geometry *)GETP(geom->groups) : NULL;
    u32 i, n = 0;

    for (i = 0; lod != NULL && i < lod->numGroups; i++) {
        n += GETP(lod->groups)[i].dlSize;
    }
    return n;
}

/* A wheel's place, or NULL for a bone that has none. */
static const char *WheelName(const CarAInfo *ci, u32 bone, const f32 *at, char *out, size_t size) {
    u32 i;

    for (i = 0; i < ci->numWheels; i++) {
        if (GETP(ci->wheels)[i].bone == bone) {
            /* (z the way it faces, y up: its left is +x) */
            SDL_snprintf(out, size, "Wheel %s %s", at[14] >= 0.0f ? "front" : "rear", at[12] >= 0.0f ? "left" : "right");
            return out;
        }
    }
    return NULL;
}

static int WriteGlb(Glb *g, const char *path, const char *title, const char *extras) {
    Buf json = { 0 };
    SDL_IOStream *io;
    u32 head[5];
    int i, ok = 0;

    Pad(&g->bin, 0);
    Text(&json, "{\"asset\":{\"version\":\"2.0\",\"generator\":\"HWVX-SDL\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
         "\"extensionsUsed\":[\"KHR_materials_clearcoat\"],\"nodes\":[{\"name\":");
    Quoted(&json, title);
    Text(&json, ",\"extras\":%s,\"children\":[", extras);
    for (i = 0; i < g->numNodes; i++) {
        Text(&json, "%s%d", i ? "," : "", i + 1);
    }
    Text(&json, "]}");
    Put(&json, g->nodes.p, g->nodes.n);
    Text(&json, "],\"meshes\":[");
    Put(&json, g->meshes.p, g->meshes.n);
    Text(&json, "],\"materials\":[");
    Put(&json, g->materials.p, g->materials.n);
    if (g->numImages > 0) {
        Text(&json, "],\"samplers\":[");
        Put(&json, g->samplers.p, g->samplers.n);
        Text(&json, "],\"textures\":[");
        Put(&json, g->textures.p, g->textures.n);
        Text(&json, "],\"images\":[");
        Put(&json, g->images.p, g->images.n);
    }
    Text(&json, "],\"accessors\":[");
    Put(&json, g->accessors.p, g->accessors.n);
    Text(&json, "],\"bufferViews\":[");
    Put(&json, g->views.p, g->views.n);
    Text(&json, "],\"buffers\":[{\"byteLength\":%u}]}", (unsigned)g->bin.n);
    Pad(&json, ' ');
    if (json.failed || g->bin.failed || g->views.failed || g->accessors.failed || g->meshes.failed || g->nodes.failed ||
        g->materials.failed || g->images.failed || g->textures.failed || g->samplers.failed) {
        SDL_SetError("out of memory");
    } else if ((io = SDL_IOFromFile(path, "wb")) != NULL) {
        head[0] = SDL_Swap32LE(0x46546C67);     /* "glTF" */
        head[1] = SDL_Swap32LE(2);
        head[2] = SDL_Swap32LE((u32)(12 + 8 + json.n + 8 + g->bin.n));
        head[3] = SDL_Swap32LE((u32)json.n);
        head[4] = SDL_Swap32LE(0x4E4F534A);     /* "JSON" */
        ok = SDL_WriteIO(io, head, sizeof(head)) == sizeof(head) && SDL_WriteIO(io, json.p, json.n) == json.n;
        head[0] = SDL_Swap32LE((u32)g->bin.n);
        head[1] = SDL_Swap32LE(0x004E4942);     /* "BIN" */
        ok = ok && SDL_WriteIO(io, head, 8) == 8 && SDL_WriteIO(io, g->bin.p, g->bin.n) == g->bin.n;
        ok = SDL_CloseIO(io) && ok;
    }
    Drop(&json);
    return ok;
}

/* ---- the cars ------------------------------------------------------------------- */

typedef struct Car {
    u32 number;                 /* the game's */
    char name[64];              /* as the vehicle select has it */
    char icon[64];              /* its menu picture in a texture pack, without ".png"; "": not one */
    const char *group;          /* cars.json's: "car", "beta" */
} Car;

/* A file name of a car's or skin's name: what Windows won't have in one goes. */
static void FileName(char *out, size_t size, const char *name) {
    size_t n = 0;

    for (; *name && n + 1 < size; name++) {
        out[n++] = SDL_strchr("<>:\"/\\|?*", *name) != NULL || (u8)*name < 0x20 ? '_' : *name;
    }
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '.')) {
        n--;
    }
    out[n] = 0;
}

static int CarAt(u32 number, Car *c) {
    const char *source, *name = NULL, *suffix = NULL, *thumb = NULL;
    u32 data = Port_ContentPackSource("HW_Cars", 0, number, &source);
    int look = Port_ContentLook(PORT_CONTENT_CAR, number, &name, &suffix, &thumb), inGame;

    SDL_zerop(c);
    c->number = number;
    c->group = "car";
    if (look == 2) {
        return 0;               /* a number kept for a car that isn't there */
    }
    if (look == 0) {
        SDL_strlcpy(c->name, Port_TexPackCarName((int)number) != NULL ? Port_TexPackCarName((int)number) : "Car", sizeof(c->name));
        Port_TexPackIconName(0, number, c->icon, sizeof(c->icon));
        return 1;
    }
    if (source[0] == PORT_PROTO_PREFIX) {
        SDL_strlcpy(c->name, Port_ProtoCarName(data, &inGame) != NULL ? Port_ProtoCarName(data, &inGame) : "Beta car", sizeof(c->name));
        Port_TexPackIconName(1, data, c->icon, sizeof(c->icon));
        c->group = "beta";
        return 1;
    }
    if (name == NULL) {         /* a mod's, named after the car it is made from */
        s32 of = Port_ContentDataOf(PORT_CONTENT_CAR, number);

        name = Port_TexPackCarName(of);
    }
    SDL_snprintf(c->name, sizeof(c->name), "%s%s", name != NULL ? name : "Car", suffix != NULL ? suffix : "");
    return 1;
}

static int WriteCar(DataPack *pack, const char *path, const Car *c, const char *title, u32 skin) {
    static f32 bones[MAX_BONES * 16] __attribute__((aligned(16)));
    static AnimNode pose[MAX_BONES] __attribute__((aligned(16)));
    u8 *base = GETP(pack->base);
    const u32 *table = base != NULL ? PTR(*(u32 *)(base + 4)) : NULL;
    const CarAInfo *ci = table != NULL && table[0] != 0 ? PTR(table[0]) : NULL;
    MotionAnim *model = ci != NULL && GETP(ci->modelRef) != NULL ? GETP(GETP(ci->modelRef)->data) : NULL;
    CreatureSkeleton *skel = model != NULL ? GETP(model->skeleton) : NULL;
    CarPartList *parts;
    char name[64];
    Buf extras = { 0 };
    Glb *g;
    u32 i, body = 0, most = 0;
    int ok;

    if (skel == NULL || skel->numBones == 0 || skel->numBones > MAX_BONES || (g = SDL_calloc(1, sizeof(*g))) == NULL) {
        SDL_SetError("no model in its pack");
        return 0;
    }
    g->pack = pack;
    g->archive = "HW_Cars";
    g->id = c->number;
    g->skin = skin;
    /* as it stands: the skeleton's own pose, then the first key frame over it, as
     * MotionState_ExtractBlendedKeyFrame has it (a few cars' skeletons are of another size: the
     * At-A-Tude's wheels would be inside its body) */
    SDL_memcpy(pose, GETP(skel->nodes), skel->numBones * sizeof(*pose));
    if (GETP(model->keys) != NULL) {
        Gfx_AnimExtractKeyFrame(GETP(model->keys), 0.0f, pose, (s32)skel->numBones);
    }
    Gfx_AnimTraverseHeirarchyToMatrices(pose, skel->numBones, bones);
    for (i = 0; i < model->numGeoms; i++) {
        Part(g, GETP(GETP(model->geoms)[i]), "Body", NULL, NULL, bones, skel->numBones);
    }
    for (i = 0; i < model->numRigid; i++) {      /* the body: the largest of those that are no wheels */
        const MotionPart *p = &GETP(model->rigid)[i];
        u32 n = Triangles(GETP(p->geom));

        if (n > most && p->mtxIndex < skel->numBones && WheelName(ci, p->mtxIndex, &bones[p->mtxIndex * 16], name, sizeof(name)) == NULL) {
            most = n;
            body = i;
        }
    }
    for (i = 0; i < model->numRigid; i++) {
        const MotionPart *p = &GETP(model->rigid)[i];

        if (p->mtxIndex < skel->numBones) {
            if (WheelName(ci, p->mtxIndex, &bones[p->mtxIndex * 16], name, sizeof(name)) == NULL) {
                SDL_strlcpy(name, i == body ? "Body" : "Moving part", sizeof(name));
            }
            Part(g, GETP(p->geom), name, &bones[p->mtxIndex * 16], NULL, NULL, 0);
        }
    }
    parts = GETP(model->parts);
    for (i = 0; parts != NULL && i < parts->count; i++) {
        const CarPart *p = &GETP(parts->parts)[i];

        if (!(p->flags & 1) && p->mtxIndex < skel->numBones) {      /* (1: what shows once it's off) */
            if (WheelName(ci, p->mtxIndex, &bones[p->mtxIndex * 16], name, sizeof(name)) == NULL) {
                SDL_strlcpy(name, "Loose part", sizeof(name));
            }
            Part(g, GETP(p->geom), name, &bones[p->mtxIndex * 16], p->xform && GETP(p->offset) != NULL ? &GETP(p->offset)->x : NULL,
                 NULL, 0);
        }
    }
    Text(&extras, "{\"car\":");
    Quoted(&extras, c->name);
    if (c->icon[0]) {
        Text(&extras, ",\"icon\":");
        Quoted(&extras, c->icon);
    }
    Text(&extras, "}%c", 0);
    ok = !extras.failed && g->numMeshes > 0 && WriteGlb(g, path, title, (const char *)extras.p);
    if (g->numMeshes == 0) {
        SDL_SetError("nothing to draw in its pack");
    }
    Port_Log("models: %s: %d parts, %u triangles, %d materials, %d pictures", title, g->numMeshes, (unsigned)g->triangles,
             g->numMaterials, g->numImages);
    Drop(&extras);
    Drop(&g->bin);
    Drop(&g->views);
    Drop(&g->accessors);
    Drop(&g->meshes);
    Drop(&g->nodes);
    Drop(&g->materials);
    Drop(&g->images);
    Drop(&g->textures);
    Drop(&g->samplers);
    SDL_free(g);
    return ok;
}

/* ---- what goes with them ---------------------------------------------------------- */

static const char s_help[] =
    "THE CARS AS 3D MODELS\r\n"
    "\r\n"
    "Every car of the game is a .glb file here, its textures inside: those of the texture pack in use,\r\n"
    "where it has them. A car with skins has one more file for each (\"MS-T Suzuka - Ice.glb\"). Export\r\n"
    "again after changing a texture, a skin or the game's settings; the files here are written over.\r\n"
    "\r\n"
    "\r\n"
    "NEW MENU ICONS WITH BLENDER (3.6 or newer, free at blender.org)\r\n"
    "\r\n"
    "1. Open Blender, and the Scripting tab at its top.\r\n"
    "2. Press Open above the large empty text area, and pick \"Make Icons.py\" from this folder. To get\r\n"
    "   here, paste this into the bar at the top of the window that opens:\r\n"
    "       @FOLDER@\r\n"
    "3. Press the play button above the text (Run Script). Blender goes to its Layout tab, with a car\r\n"
    "   lined up as in the game's own icons, and lights.\r\n"
    "4. Click the \"HWVX\" tab at the right edge of the 3D view (N shows and hides those tabs).\r\n"
    "5. Pick a car and press \"Load this car\". Move, turn, light or change anything you like: it is an\r\n"
    "   ordinary Blender scene.\r\n"
    "6. Press \"Render this icon\". The picture goes where the game looks for it.\r\n"
    "7. In the game's launcher, on the Mods page, press the Textures button until it says the texture\r\n"
    "   pack's name (\"New Icons\" unless you had one chosen). A skin's icon needs no texture pack.\r\n"
    "\r\n"
    "\"Render every car in the list\" does them all with the same camera and lights; Blender doesn't\r\n"
    "answer until it is done. A picture that was already there is kept in \"Old icons\" here.\r\n"
    "\r\n"
    "\r\n"
    "BY HAND\r\n"
    "\r\n"
    "In any 3D program: open or import the .glb (Blender: File > Import > glTF 2.0). Save a PNG 3 wide\r\n"
    "by 2 high (768 x 512) with a see-through background. cars.json says where each car's goes, inside\r\n"
    "a texture pack's folder.\r\n"
    "\r\n"
    "\r\n"
    "A CAR OF YOUR OWN\r\n"
    "\r\n"
    "Drop a .glb on the HWVX Editor and it is a new car, which drives like the one you pick. Start from\r\n"
    "one of these or from a model you made: facing -Y, Z up, any size (Blender: File > Export > glTF 2.0,\r\n"
    "Include > Custom Properties on). The game's cars have 2,400 to 4,800 triangles, wheels and all.\r\n"
    "\r\n"
    "What an object is, its name says:\r\n"
    "- Wheel front left, Wheel front right, Wheel rear left, Wheel rear right. A model without wheels gets\r\n"
    "  the other car's. One called Wheel front left stand-in only shows where a wheel goes and how large:\r\n"
    "  the other car's own is put there, at that size.\r\n"
    "- Front left, Front left damaged (and right, and rear): a corner, whole and as it looks once it is\r\n"
    "  broken.\r\n"
    "- Headlight, Taillight, Exhaust, Gadget: empties where the lamps shine, the nitro's flames come out\r\n"
    "  and a gadget sits.\r\n"
    "- Anything else is the body.\r\n"
    "\r\n"
    "What a material is, its name says too: Paint (its picture, with the shine over it), Glass (darker and\r\n"
    "more of a mirror), Chrome (all shine, in the material's color), Metal (a mirror with a picture, in the\r\n"
    "picture's colors). Anything else is its picture alone.\r\n"
    "Paint and Glass can have a custom property named shine, such as 59595928: the shine's color and how\r\n"
    "much of it.\r\n";

static int Save(const char *dir, const char *name, const void *data, size_t size) {
    char *path = NULL;
    int ok = SDL_asprintf(&path, "%s%s", dir, name) >= 0 && SDL_SaveFile(path, data, size);

    SDL_free(path);
    return ok;
}

/* The path with forward slashes, and from the root of the disk. */
static void Folder(Buf *b, char *dir) {
    char *cwd = NULL, *p;
    size_t n = dir != NULL ? SDL_strlen(dir) : 0;

    for (p = dir; n > 0 && *p; p++) {
        *p = *p == '\\' ? '/' : *p;
    }
    if (n > 0 && dir[0] != '/' && !(n > 1 && dir[1] == ':') && (cwd = SDL_GetCurrentDirectory()) != NULL) {
        SDL_asprintf(&p, "%s%s", cwd, dir);
        for (dir = p; p != NULL && *p; p++) {
            *p = *p == '\\' ? '/' : *p;
        }
        Quoted(b, dir != NULL ? dir : "");
        SDL_free(dir);
    } else {
        Quoted(b, n > 0 ? dir : "");
    }
    SDL_free(cwd);
}

/* The README, with this folder's path. */
static int SaveHelp(const char *dir) {
    static const char mark[] = "@FOLDER@";
    const char *at = SDL_strstr(s_help, mark);
    Buf b = { 0 };
    size_t i;
    int ok;

    Put(&b, s_help, (size_t)(at - s_help));
    for (i = 0; dir[i] != 0; i++) {
#ifdef SDL_PLATFORM_WIN32
        Put(&b, dir[i] == '/' ? "\\" : &dir[i], 1);
#else
        Put(&b, &dir[i], 1);
#endif
    }
    Put(&b, at + sizeof(mark) - 1, SDL_strlen(at + sizeof(mark) - 1));
    ok = !b.failed && Save(dir, "README.txt", b.p, b.n);
    Drop(&b);
    return ok;
}

/* The script, its FOLDER line with this folder's path. */
static int SaveScript(const char *dir) {
    static const char mark[] = "FOLDER = \"\"";
    Buf b = { 0 };
    char *text = SDL_strndup((const char *)g_makeIconsPy, sizeof(g_makeIconsPy)), *at = text != NULL ? SDL_strstr(text, mark) : NULL;
    char *folder = SDL_strdup(dir);
    int ok = 0;

    if (at != NULL && folder != NULL) {
        Put(&b, text, (size_t)(at - text));
        Text(&b, "FOLDER = ");
        Folder(&b, folder);
        Put(&b, at + sizeof(mark) - 1, SDL_strlen(at + sizeof(mark) - 1));
        ok = !b.failed && Save(dir, "Make Icons.py", b.p, b.n);
    }
    Drop(&b);
    SDL_free(folder);
    SDL_free(text);
    return ok;
}

char *Port_ModelsDir(void) {
    const char *env = SDL_getenv("HWVX_MODELS_DIR");
    char *pref, *dir = NULL;

    if (env != NULL && *env != 0) {
        size_t n = SDL_strlen(env);

        SDL_asprintf(&dir, "%s%s", env, env[n - 1] == '/' || env[n - 1] == '\\' ? "" : "/");
        return dir;
    }
    if ((pref = Port_PrefPath()) != NULL) {
        SDL_asprintf(&dir, "%smodels/", pref);
        SDL_free(pref);
    }
    return dir;
}

/* One file's line in cars.json. */
static void Entry(Buf *list, const char *name, const char *file, const char *group, const char *car, const char *icon) {
    Text(list, "%s\n    {\"name\": ", list->n > 0 ? "," : "");
    Quoted(list, name);
    Text(list, ", \"file\": ");
    Quoted(list, file);
    Text(list, ", \"group\": \"%s\", \"car\": ", group);
    Quoted(list, car);
    Text(list, ", \"icon\": ");
    Quoted(list, icon);
    Text(list, "}");
}

/* The shared packs the cars' packs refer to, loaded to stay. Left to the first car that needs one, its
 * slot would keep the name in that car's pack, which is let go before the next. */
static void LoadShared(void) {
    static const struct {
        char *archive;
        u32 id;
    } shared[] = { { "HW_share", 1 }, { "HW_Cars", 2 } };
    u32 i;

    DataPack_EnableLoadingSounds(0);
    Port_ProtoExportBegin();
    for (i = 0; i < SDL_arraysize(shared); i++) {
        s32 slot = FileStreaming_LoadDataPack(shared[i].archive, 8, shared[i].id, 0);

        if (slot >= 0) {
            FileStreaming_InitializeDataPack((u32)slot, 8, 1);
        }
    }
}

int Port_ModelExportAll(void) {
    char *dir = Port_ModelsDir(), *path = NULL, *packs = Port_TexPacksDir(), *skins;
    char error[200] = "";
    u32 i, count = Port_ContentCount(PORT_CONTENT_CAR);
    int written = 0, s;
    Buf list = { 0 }, json = { 0 };

    if (dir == NULL || !SDL_CreateDirectory(dir) || !SaveHelp(dir) || !SaveScript(dir)) {
        printf("@error %s\n", SDL_GetError());
        fflush(stdout);
        SDL_free(dir);
        SDL_free(packs);
        return -1;
    }
    LoadShared();
    for (i = 0; i < count; i++) {
        Car c;
        char file[160];
        DataPack *pack = NULL;
        s32 slot;

        if (!CarAt(i, &c)) {
            continue;
        }
        printf("@convert %u %u %s\n", (unsigned)i, (unsigned)count, c.name);
        fflush(stdout);
        slot = FileStreaming_LoadDataPack("HW_Cars", 0, i, 0);
        if (slot >= 0) {
            pack = FileStreaming_InitializeDataPack((u32)slot, 0, 1);
        }
        if (pack == NULL) {
            Port_Log("models: %s: its pack did not load", c.name);
            SDL_snprintf(error, sizeof(error), "%s did not load", c.name);
            continue;
        }
        for (s = 0; s <= Port_SkinCount((int)i); s++) {
            PortSkinFile skin = { 0 };
            char title[160], icon[600];
            int ok;

            if (s > 0 && (!Port_SkinFile((int)i, s, &skin) || skin.error != NULL)) {
                continue;
            }
            SDL_snprintf(title, sizeof(title), s > 0 ? "%s - %s" : "%s", c.name, skin.name);
            FileName(file, sizeof(file) - 4, title);
            SDL_strlcat(file, ".glb", sizeof(file));
            SDL_free(path);
            path = NULL;
            ok = SDL_asprintf(&path, "%s%s", dir, file) >= 0 && WriteCar(pack, path, &c, title, skin.number);
            if (ok) {
                written++;
                SDL_snprintf(icon, sizeof(icon), "%s%s", s > 0 ? skin.icon : c.icon, s > 0 || c.icon[0] == 0 ? "" : ".png");
                Entry(&list, title, file, s > 0 ? "skin" : c.group, c.name, icon);
            } else {
                Port_Log("models: %s: %s", title, SDL_GetError());
                SDL_snprintf(error, sizeof(error), "%s: %s", title, SDL_GetError());
            }
        }
        FileStreaming_ReleaseDataPack((u32)slot, 0);
        FileStreaming_HeartBeat();
        FileStreaming_HeartBeat();
    }
    skins = Port_SkinsDir(1);
    Text(&json, "{\n  \"texturepacks\": ");
    Folder(&json, packs);
    Text(&json, ",\n  \"skins\": ");
    Folder(&json, skins);
    Text(&json, ",\n  \"pack\": ");
    Quoted(&json, Port_TexPacksChosen() > 0 ? Port_TexPacksName(Port_TexPacksChosen()) : "New Icons");
    Text(&json, ",\n  \"cars\": [");
    Put(&json, list.p, list.n);
    Text(&json, "\n  ]\n}\n");
    if (json.failed || list.failed || !Save(dir, "cars.json", json.p, json.n)) {
        SDL_snprintf(error, sizeof(error), "cars.json: %s", SDL_GetError());
        written = 0;
    }
    if (written == 0) {
        printf("@error %s\n", error[0] ? error : "there are no cars");
        fflush(stdout);
    }
    Drop(&json);
    Drop(&list);
    SDL_free(path);
    SDL_free(dir);
    SDL_free(packs);
    SDL_free(skins);
    return written > 0 ? written : -1;
}
