/* A mod's car on the viewer's stage (HWVX Editor's Mods page): the .glb in place of the car it is made from, as the game
 * has it, with what its "setup" says (src/game/Port_CarModel.c), and what the game hangs on a car: its lamps, the nitro's
 * flames and ribbons, a topper, a gadget. The commands, docs/viewer-protocol.md:
 *
 *   workshop          base, model, setup, skin: shows it, or changes the one on show at once; replies where everything is
 *   workshop_hit      x, y: where the car is under a pixel, in its own space (the reply's "shift" is between that and the
 *                     model's)
 *   workshop_show     lights, brake, flames, trails, topper, gadget, and their looks: what is on it
 *   workshop_things   the toppers, gadgets, flames and trails there are
 *
 * The pack of the car it is made from is loaded once; before each change its blob is put back as it was loaded, so that
 * the model is fitted to it anew. */
#include "port_internal.h"
#include "gx_render.h"
#include "viewer_internal.h"
#include "CarA.h"
#include "Motion.h"
#include "Port_CarModel.h"
#include "Port_Content.h"
#include "Port_Gadgets.h"
#include "Port_Skins.h"
#include "Port_Sky.h"
#include "Port_Stage.h"
#include "Port_Toppers.h"
#include "Port_Wear.h"

static struct {
    VPack *vp;                  /* the car's pack, NULL: none is on show */
    const DataPack *pack;
    u8 *blob;                   /* as it was loaded */
    u32 size;
    char *model, *skin;
    SDL_Time time;              /* the model's file's */
    int number;
    CarAInfo *info;
    f32 gadget[3];
    /* on it */
    int lights, flames, trails;
    f32 brake;
    char topper[128], flame[128], trail[128], hangs[64];
} s_shop;

static CarAInfo *InfoOf(const DataPack *pack) {
    u8 *base = GETP(pack->base);
    const u32 *table = base != NULL ? PTR(*(u32 *)(base + 4)) : NULL;

    return table != NULL && table[0] != 0 ? PTR(table[0]) : NULL;
}

void ViewerCar_PackGoing(VPack *vp) {
    if (s_shop.vp == vp) {
        SDL_free(s_shop.blob);
        SDL_free(s_shop.model);
        SDL_free(s_shop.skin);
        s_shop.blob = NULL;
        s_shop.model = s_shop.skin = NULL;
        s_shop.vp = NULL;
        s_shop.pack = NULL;
        s_shop.info = NULL;
        Port_LightsForget();
    }
}

CarAInfo *ViewerCar_Shown(const VPack *vp) {
    return vp != NULL && s_shop.vp == vp && s_shop.pack == vp->pack ? s_shop.info : NULL;
}

static const char *Said(const JsonNode *req, const char *key) {
    const char *v = Json_GetString(req, key, NULL);

    return v != NULL && v[0] != '\0' ? v : NULL;
}

static int SameText(const char *a, const char *b) {
    return a == b || (a != NULL && b != NULL && SDL_strcmp(a, b) == 0);
}

static int CmdWorkshop(JsonWriter *w, const JsonNode *req, char *err, size_t errSize) {
    const char *model = Said(req, "model"), *skin = Said(req, "skin"), *why;
    long long base = Json_GetInt(req, "base", -1);
    SDL_PathInfo file;
    f32 at[3];
    CarA *car;
    int fresh = 0, fits;
    u32 i;

    if (base < 0 || base >= (long long)Port_ContentRetailCount(PORT_CONTENT_CAR)) {
        SDL_snprintf(err, errSize, "workshop takes base (the number of the car it is made from), model (a .glb), setup, skin (a folder)");
        return 0;
    }
    if (model != NULL && !SDL_GetPathInfo(model, &file)) {
        SDL_snprintf(err, errSize, "there is no file %s", model);
        return 0;
    }
    if (s_shop.vp == NULL || s_shop.number != (int)base || Viewer_ShownPack() != s_shop.vp || !SameText(model, s_shop.model) ||
        (model != NULL && file.modify_time != s_shop.time)) {
        VPack *vp;

        fresh = s_shop.vp == NULL || s_shop.number != (int)base || Viewer_ShownPack() != s_shop.vp || !SameText(model, s_shop.model);
        if ((vp = Viewer_LoadPack("HW_Cars", 0, (u32)base, err, errSize)) == NULL) {
            return 0;
        }
        if (InfoOf(vp->pack) == NULL || (s_shop.blob = SDL_malloc(vp->size)) == NULL) {
            SDL_snprintf(err, errSize, "car %lld can't be shown", base);
            return 0;
        }
        SDL_memcpy(s_shop.blob, GETP(vp->pack->base), vp->size);
        s_shop.vp = vp;
        s_shop.pack = vp->pack;
        s_shop.size = vp->size;
        s_shop.number = (int)base;
        s_shop.model = model != NULL ? SDL_strdup(model) : NULL;
        s_shop.time = model != NULL ? file.modify_time : 0;
        s_shop.info = InfoOf(vp->pack);
        if (!fresh) {
            Viewer_KeepCamera();
        }
    } else {
        SDL_memcpy(GETP(s_shop.pack->base), s_shop.blob, s_shop.size);
    }
    Port_LightsForget();
    if (model != NULL) {
        Port_CarModelWorkshop(1);
        Port_CarModelPackLoaded((DataPack *)s_shop.pack, (unsigned)base, model, req);
        Port_CarModelWorkshop(0);
        if (!Port_CarModelHas(s_shop.pack) || (why = Port_CarModelWhy(model)) != NULL) {
            why = Port_CarModelWhy(model);
            SDL_snprintf(err, errSize, "%s", why != NULL ? why : "the model can't be used");
            return 0;
        }
        if (s_shop.skin == NULL || !SameText(skin, s_shop.skin)) {
            Port_CarModelDress(s_shop.pack, skin);
            SDL_free(s_shop.skin);
            s_shop.skin = SDL_strdup(skin != NULL ? skin : "");
        }
    }
    SDL_zeroa(s_shop.gadget);
    for (i = 0; s_shop.info->numSlaves > 0 && i < GETP(s_shop.info->slaves)[0].count; i++) {
        const SlaveTrigger *t = &GETP(GETP(s_shop.info->slaves)[0].list.triggers)[i];

        if (t->type == 4 && t->id == 0) {
            SDL_memcpy(s_shop.gadget, &t->pos.x, sizeof(s_shop.gadget));
        }
    }
    {
        u32 mark, num = 0;
        Matrix4 *bones = Viewer_Pose(s_shop.info, &num, &mark);

        car = Port_StageCar(s_shop.info, bones);
        fits = car != NULL && bones != NULL && Port_TopperPlace(car, bones, at);
        Jw_Int(w, "base", base);
        Jw_Bool(w, "fresh", fresh);
        Port_CarModelReport(s_shop.info, bones, fits ? at : NULL, w);
        Viewer_PoseDone(mark);
    }
    return 1;
}

/* The nearest place of a shape, standing at m, on a ray: how far along it, or reach. normal: across the surface there. */
static f32 Struck(const Geometry *g, const Matrix4 *m, const f32 *offset, const f32 *from, const f32 *way, f32 reach, f32 *normal) {
    static f32 (*tri)[3];
    static int most;
    int n = g != NULL ? Port_PropModelTriangles(g, NULL, 0) : 0, i, k, c;

    if (n > most) {
        f32 (*more)[3] = SDL_realloc(tri, (size_t)n * 3 * sizeof(*tri));

        if (more == NULL) {
            return reach;
        }
        tri = more;
        most = n;
    }
    n = n > 0 ? Port_PropModelTriangles(g, tri, most) : 0;
    for (i = 0; i < n; i++) {
        f32 p[3][3], a[3], b[3], h[3], s[3], q[3], det, u, v, t;

        for (c = 0; c < 3; c++) {
            f32 x[3];

            for (k = 0; k < 3; k++) {
                x[k] = tri[i * 3 + c][k] + (offset != NULL ? offset[k] : 0.0f);
            }
            for (k = 0; k < 3; k++) {
                p[c][k] = x[0] * (&m->v[0].x)[k] + x[1] * (&m->v[1].x)[k] + x[2] * (&m->v[2].x)[k] + (&m->v[3].x)[k];
            }
        }
        for (k = 0; k < 3; k++) {
            a[k] = p[1][k] - p[0][k];
            b[k] = p[2][k] - p[0][k];
            s[k] = from[k] - p[0][k];
        }
        h[0] = way[1] * b[2] - way[2] * b[1];
        h[1] = way[2] * b[0] - way[0] * b[2];
        h[2] = way[0] * b[1] - way[1] * b[0];
        det = a[0] * h[0] + a[1] * h[1] + a[2] * h[2];
        if (SDL_fabsf(det) < 1e-7f) {
            continue;
        }
        u = (s[0] * h[0] + s[1] * h[1] + s[2] * h[2]) / det;
        q[0] = s[1] * a[2] - s[2] * a[1];
        q[1] = s[2] * a[0] - s[0] * a[2];
        q[2] = s[0] * a[1] - s[1] * a[0];
        v = (way[0] * q[0] + way[1] * q[1] + way[2] * q[2]) / det;
        t = (b[0] * q[0] + b[1] * q[1] + b[2] * q[2]) / det;
        if (u >= 0.0f && v >= 0.0f && u + v <= 1.0f && t > 0.01f && t < reach) {
            f32 len;

            reach = t;
            normal[0] = a[1] * b[2] - a[2] * b[1];
            normal[1] = a[2] * b[0] - a[0] * b[2];
            normal[2] = a[0] * b[1] - a[1] * b[0];
            len = SDL_sqrtf(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
            len *= normal[0] * way[0] + normal[1] * way[1] + normal[2] * way[2] > 0.0f ? -1.0f : 1.0f;
            for (k = 0; k < 3; k++) {
                normal[k] /= len != 0.0f ? len : 1.0f;
            }
        }
    }
    return reach;
}

static int CmdHit(JsonWriter *w, const JsonNode *req, char *err, size_t errSize) {
    const CarAInfo *info = ViewerCar_Shown(Viewer_ShownPack());
    const MotionAnim *model = info != NULL ? GETP(GETP(info->modelRef)->data) : NULL;
    const CarPartList *parts = model != NULL ? GETP(model->parts) : NULL;
    f32 from[3], way[3], normal[3] = { 0.0f, 1.0f, 0.0f }, reach = 1e6f;
    u32 mark, num = 0, i;
    Matrix4 *bones;
    int k;

    if (model == NULL) {
        SDL_snprintf(err, errSize, "no car is worked on");
        return 0;
    }
    Viewer_Ray((f32)Json_GetNumber(req, "x", 0.0), (f32)Json_GetNumber(req, "y", 0.0), from, way);
    bones = Viewer_Pose((CarAInfo *)info, &num, &mark);
    for (i = 0; bones != NULL && i < model->numRigid; i++) {
        const MotionPart *p = &GETP(model->rigid)[i];

        if (p->mtxIndex < num) {
            reach = Struck(GETP(p->geom), &bones[p->mtxIndex], NULL, from, way, reach, normal);
        }
    }
    for (i = 0; bones != NULL && parts != NULL && i < parts->count; i++) {
        const CarPart *p = &GETP(parts->parts)[i];

        if (!(p->flags & 1) && p->mtxIndex < num) {
            reach = Struck(GETP(p->geom), &bones[p->mtxIndex], p->xform && GETP(p->offset) != NULL ? &GETP(p->offset)->x : NULL, from, way, reach, normal);
        }
    }
    Viewer_PoseDone(mark);
    if (reach < 1e5f) {
        Jw_BeginArray(w, "at", 1);
        for (k = 0; k < 3; k++) {
            Jw_Float(w, NULL, from[k] + way[k] * reach);
        }
        Jw_EndArray(w);
        Jw_BeginArray(w, "normal", 1);
        for (k = 0; k < 3; k++) {
            Jw_Float(w, NULL, normal[k]);
        }
        Jw_EndArray(w);
    }
    return 1;
}

static void Take(const JsonNode *req, const char *key, char *out, size_t size) {
    const JsonNode *x = Json_Get(req, key);

    if (x != NULL) {
        SDL_strlcpy(out, x->type == JSON_STRING ? x->string : "", size);
    }
}

static int CmdShow(const JsonNode *req) {
    s_shop.lights = Json_GetBool(req, "lights", s_shop.lights);
    s_shop.flames = Json_GetBool(req, "flames", s_shop.flames);
    s_shop.trails = Json_GetBool(req, "trails", s_shop.trails);
    s_shop.brake = (f32)Json_GetNumber(req, "brake", (double)s_shop.brake);
    Take(req, "topper", s_shop.topper, sizeof(s_shop.topper));
    Take(req, "flame", s_shop.flame, sizeof(s_shop.flame));
    Take(req, "trail", s_shop.trail, sizeof(s_shop.trail));
    Take(req, "gadget", s_shop.hangs, sizeof(s_shop.hangs));
    return 1;
}

static void Names(JsonWriter *w, const char *key, int wear) {
    int i;

    Jw_BeginArray(w, key, 0);
    for (i = 1; i <= Port_WearCount(wear); i++) {
        if (Port_WearError(wear, i) == NULL) {
            Jw_String(w, NULL, Port_WearName(wear, i));
        }
    }
    Jw_EndArray(w);
}

static int CmdThings(JsonWriter *w, const JsonNode *req) {
    static const struct { const char *key, *env; } dirs[] = { { "toppers", "HWVX_TOPPERS_DIR" }, { "nitro", "HWVX_NITRO_DIR" } };
    int i;

    for (i = 0; i < (int)SDL_arraysize(dirs); i++) {
        const char *dir = Said(req, dirs[i].key);

        if (dir != NULL) {
            SDL_setenv_unsafe(dirs[i].env, dir, 1);
        }
    }
    Port_WearRefresh();
    Names(w, "toppers", PORT_WEAR_TOPPER);
    Names(w, "flames", PORT_WEAR_FLAME);
    Names(w, "trails", PORT_WEAR_TRAIL);
    Jw_BeginArray(w, "gadgets", 0);
    for (i = 0; i < Port_GadgetCount(); i++) {
        Jw_BeginObject(w, NULL, 1);
        Jw_String(w, "key", Port_GadgetKey(i));
        Jw_String(w, "name", Port_GadgetName(i));
        Jw_EndObject(w);
    }
    Jw_EndArray(w);
    return 1;
}

int ViewerCar_Dispatch(const char *cmd, const JsonNode *req, JsonWriter *w, int *ok, char *err, size_t errSize) {
    if (SDL_strcmp(cmd, "workshop") == 0) {
        *ok = CmdWorkshop(w, req, err, errSize);
    } else if (SDL_strcmp(cmd, "workshop_hit") == 0) {
        *ok = CmdHit(w, req, err, errSize);
    } else if (SDL_strcmp(cmd, "workshop_show") == 0) {
        *ok = CmdShow(req);
    } else if (SDL_strcmp(cmd, "workshop_things") == 0) {
        *ok = CmdThings(w, req);
    } else {
        return 0;
    }
    return 1;
}

void ViewerCar_Draw(Matrix4 *bones) {
    static Matrix4 pieces[4] __attribute__((aligned(16))), hook __attribute__((aligned(16)));
    CarA *car = Port_StageCar(s_shop.info, bones);
    Geometry *shape;
    int i;

    if (car == NULL) {
        return;
    }
    if (s_shop.lights) {
        Port_LightsStage(car, s_shop.brake);
    }
    Port_WearDrawn();
    Port_WearTry(1, PORT_WEAR_TOPPER, s_shop.number, s_shop.topper[0] != '\0' ? Port_WearNamed(PORT_WEAR_TOPPER, s_shop.topper) : 0);
    Port_WearTry(1, PORT_WEAR_FLAME, s_shop.number, s_shop.flame[0] != '\0' ? Port_WearNamed(PORT_WEAR_FLAME, s_shop.flame) : 0);
    Port_WearTry(1, PORT_WEAR_TRAIL, s_shop.number, s_shop.trail[0] != '\0' ? Port_WearNamed(PORT_WEAR_TRAIL, s_shop.trail) : 0);
    Port_TopperCarBegin(car);
    for (i = 0; i < (int)SDL_arraysize(pieces) && Port_TopperPiece(i, bones, &shape, &pieces[i]); i++) {
        Gfx_DrawGeometry_MatrixNotCached((s32)HND(shape), (s32)HND(&pieces[i]));
    }
    Port_TopperCarEnd();
    if (s_shop.hangs[0] != '\0') {
        extern Matrix4 g_identity;

        hook = g_identity;
        SDL_memcpy(&hook.v[3].x, s_shop.gadget, sizeof(s_shop.gadget));
        Port_GadgetStage(s_shop.hangs, &hook);
    }
    if (s_shop.flames) {
        Port_NitroStage(car, 0);
    }
    if (s_shop.trails) {
        Port_NitroStage(car, 1);
    }
}

int ViewerCar_Moving(void) {
    return ViewerCar_Shown(Viewer_ShownPack()) != NULL && (s_shop.flames || s_shop.trails || s_shop.topper[0] != '\0');
}
