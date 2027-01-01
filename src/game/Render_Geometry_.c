#include "Port_Sky.h"
#include "Port_Daylight.h"
#include "common.h"
#include "Gfx.h"
#include "Port_Reflect.h"
#include "gx_skin.h"


extern GXColor white;
extern GXColor black;

typedef union {
    u8 u8;
    u16 u16;
    u32 u32;
    s32 s32;
    f32 f32;
} PPCWGPipe;


static inline void GXPosition3f32(f32 x, f32 y, f32 z) {
    GXWGFifo_f32(x);
    GXWGFifo_f32(y);
    GXWGFifo_f32(z);
}

static inline void GXColor4u8(const u8 r, const u8 g, const u8 b, const u8 a) {
    GXWGFifo_u8(r);
    GXWGFifo_u8(g);
    GXWGFifo_u8(b);
    GXWGFifo_u8(a);
}

extern s32 m_triCount;


typedef struct UVScroll {
    f32 u;
    f32 v;
    GXColor color;
    u32 flags;
} UVScroll;


typedef struct Texture {
    u8 name[0x24];              /* 0x00 texture file name, set on load */
    PTR32(void) data;
    u32 unused28;               /* 0x28 copied from pack header, never read */
    f32 unused2C;               /* 0x2C set to 0.25f, never read */
    u16 texWidth;               /* 0x30 GXInitTexObj width (BTF stores height) */
    u16 width;
    u16 height;
    s16 refCount;
    u16 format;                 /* 0x38 4: CMPR, 1: RGBA8, 0/2: RGB565 */
    u16 fromPack;               /* 0x3A 1: pack texture, data not freed */
    u16 view;
    u16 wrapMode;
} Texture;

extern Texture *m_texture;
extern s32 m_curTexture;
extern u32 g_onebitflag;
extern u32 g_currentWindow;

typedef struct GDLAlphaGroup {
    f32 matrix[4][4];
    PTR32(struct Geometry) geometry;
    s32 group;
    u8 skin;                  /* 0x48 port: GX_SkinSlot */
    u8 pad49[0x4C - 0x49];
    GXColor color;
    u8 useBaseColor;
    u8 window;
    u16 next;
} GDLAlphaGroup;

extern s32 g_debugTriCount;


typedef struct GDLSphere {
    f32 x;
    f32 y;
    f32 z;
    u8 padC[0x14 - 0xC];
    f32 radius;
    u8 pad18[0x20 - 0x18];
} GDLSphere;

typedef struct GDLDrawEntry {
    PTR32(void) geometry;
    GXColor color;
    u32 matrix;
    s32 lightState;
    u8 useBaseColor;
    u8 skin;                  /* port: GX_SkinSlot (0x11, unused) */
    u8 envmapState;
    u8 pad13;
} GDLDrawEntry;

typedef struct GDLLODEntry {
    PTR32(void) geometry;
    u32 matrix;
} GDLLODEntry;

typedef struct GDLEnvmapState {
    f32 x;                    /* 0x00 Gfx_SetEnvmap position, dedup compare only */
    f32 y;
    u16 texA;                 /* 0x08 texture pair, Render_SetTextureHandle */
    u16 texB;
} GDLEnvmapState;

typedef struct GDLBox {
    Vector4 min;
    Vector4 max;
    u8 pad20[0x30 - 0x20];
    u8 r;
    u8 g;
    u8 b;
    u8 a;
    u8 pad34[0x50 - 0x34];
} GDLBox;

typedef struct GDLLightState {
    Vector4 pointLights[3];
    Vector4 lightDir;
    u32 numPointLights;
    GXColor pointColors[3];
    GXColor lightColor;
    GXColor ambientColor;
    u8 pad58[0x60 - 0x58];
} GDLLightState;

static inline GXColor Render_MakeColor(u8 r, u8 g, u8 b) {
    GXColor c;

    c.r = r;
    c.g = g;
    c.b = b;
    c.a = 0xFF;
    return c;
}

extern u8 m_totalLights;

static inline void Render_InitDirLight(void *lt_obj, Vector4 *dir, Vector4 *lightDir, GXColor *rgb) {
    GXColor color;

    color.r = rgb->r;
    color.g = rgb->g;
    color.b = rgb->b;
    color.a = 0xFF;
    memset(lt_obj, 0, 0x40);
    InverseXformVecOrientation(GetRenderWindow(), lightDir, dir);
    GXInitLightPos(lt_obj, -10000.0f * dir->x, 10000.0f * dir->y, -10000.0f * dir->z);
    GXInitLightColor(lt_obj, color);
    GXLoadLightObjImm(lt_obj, 1);
}

static inline void Render_InitPointLight(void *lt_obj, Vector4 *pos, GXColor *rgb) {
    GXColor color = Render_MakeColor(rgb->r, rgb->g, rgb->b);

    memset(lt_obj, 0, 0x40);
    GXInitLightPos(lt_obj, pos->x, pos->y, pos->z);
    GXInitLightColor(lt_obj, color);
    GXInitLightDistAttn(lt_obj, pos->w, 0.99999f, 1);
    GXInitLightAttnK(lt_obj, 0.0f, 0.0f, 0.01f);
    GXLoadLightObjImm(lt_obj, 1 << m_totalLights);
}

typedef struct GDL {
    u8 pad0[0x2C];
    u32 numSpheres;
    u32 numBoxes;
    u8 pad34[0x54 - 0x34];
    u32 numDrawEntries;
    u32 numLODEntries;
    u8 pad5C[0x69A00 - 0x5C];
    GDLAlphaGroup alphaGroups[0x400];
    u8 pad7EA00[0xBC800 - 0x7EA00];
    GDLSphere spheres[200];
    u8 padBE100[0xBE110 - 0xBE100];
    GDLBox boxes[100];
    u8 padC0050[0xC6EC0 - 0xC0050];
    GDLLightState lightStates[0x80];
    u8 padC9EC0[0xDFCC0 - 0xC9EC0];
    GDLDrawEntry drawEntries[0x800];
    GDLLODEntry lodEntries[0x400];
    u8 padEBCC0[0xF3A80 - 0xEBCC0];
    GDLEnvmapState envmapStates[0x20];
} GDL;

typedef struct GDLMatrix {
    f32 m[16];
} __attribute__((aligned(16))) GDLMatrix;

typedef struct DLSkinGroup {
    PTR32(void) lod;
    s32 lightState;
    PTR32(f32) matrices;
    u32 count;
    u16 matrix;
    u8 group;
    u8 window;
} DLSkinGroup;

typedef struct DLGroup {
    PTR32(void) geometry;
    s32 lightState;
    u16 matrix;
    u16 next;                 /* 0x0A next group in the texture bucket */
    u8 group;
    u8 lod;                   /* 0x0D clipped, by Gfx_GetCullLODGX; port: | GX_SkinSlot << 1 */
    u8 blendMode;             /* 0x0E see Render_StateBlendMode */
    u8 window;
} DLGroup;

typedef struct DisplayList {
    u16 numOpaqueGroups;
    u16 numLitGroups;
    u16 numShadowGroups;
    u16 numAlphaGroups;
    u8 pad8[0x10 - 0x8];
    u16 numSkinGroups;
    u8 pad12[0x14 - 0x12];
    u16 numDecalGroups;
    u16 numOverlayGroups;
    u8 pad18[0x20 - 0x18];
    DLGroup opaqueGroups[0x9C4];
    DLGroup litGroups[0x258];
    DLGroup shadowGroups[0x100];
    DLGroup alphaGroups[0x100];
    DLGroup decalGroups[0x200];
    DLGroup overlayGroups[0x80];
    DLSkinGroup skinGroups[0x100];
    u16 opaqueTexHeads[PORT_MAX_TEXTURES];  /* 0x11DE0 opaqueGroups chain heads (port: 0x1FF) */
    u16 litTexHeads[PORT_MAX_TEXTURES];     /* 0x121DE litGroups chain heads (port: 0x1FF) */
} DisplayList;

extern DisplayList *g_pDL;
extern u8 g_CurrentViews;

extern GDL *g_pGDL;
extern s32 m_cullMode;

extern f32 g_identity[4][4];
extern u32 m_fillMode;
void RenderGroup(Geometry *geometry, u32 group, f32 (*matrix)[4]);

extern u32 m_VtxDescFlag;
extern u32 *m_vertexBuffer;
extern u32 m_pointLightMask;

extern s32 m_curLightState;
extern s32 m_curEnvmapState;
void Port_RenderGroupFog(s32 backdrop);   /* port: Render_.c */
void Port_RenderBlendFog(s32 on);
void Render_DrawOpaqueGroup(Geometry *geometry, u32 group, void *matrix);
void EnvMap(Geometry *geometry, u32 group, void *matrix, s32 mode);
void Gfx_DrawGeometryLOD_Immediate(Geometry *geometry, f32 (*matrix)[4]);
void Render_Geometry(Geometry *geom, f32 *m);

static void MetalOver(Geometry *geometry, GeometryGroup *grp);

static inline void RenderOpaqueGroup(Geometry *geometry, u32 group, void *matrix) {
    Render_DrawOpaqueGroup(geometry, group, matrix);
    if (memcmp(GETP(geometry->groups)[group].pad08, PORT_METAL, 4) == 0) {      /* port: a car's metal with a picture (Port_CarModel.c) */
        MetalOver(geometry, &GETP(geometry->groups)[group]);
        return;
    }
    if ((GETP(geometry->groups)[group].flags & 0x10) && g_CurrentViews == 1) {
        EnvMap(geometry, group, matrix, 2);
    }
}

void Render_GeometryListSplitScreen(void) {
    u8 view;
    u32 i;

    for (view = 1; view < 5; view++) {
        if (g_CurrentViews & (1 << view)) {
            Gfx_SetRenderWindow(view);
            Render_StateSetScissor();
            Port_DaylightSky();     /* port: a time of day's (Port_Daylight.c) */
            for (i = 0; i < g_pDL->numOpaqueGroups; i++) {
                Geometry *geometry = GETP(g_pDL->opaqueGroups[i].geometry);
                void *matrix = Gfx_GetWorldMatrixState(g_pDL->opaqueGroups[i].matrix);
                if (g_pDL->opaqueGroups[i].window == view) {
                    if (matrix == g_identity) {
                        Gfx_SetWorldMatrix(NULL);
                    } else {
                        Gfx_SetWorldMatrix(matrix);
                    }
                    GX_SkinUse(g_pDL->opaqueGroups[i].lod >> 1);
                    RenderGroup(geometry, g_pDL->opaqueGroups[i].group, matrix);
                    GX_SkinUse(0);
                }
            }
            Port_SkySnow();         /* port: snow on what is solid (Port_Daylight.c) */
            for (i = 0; i < g_pDL->numLitGroups; i++) {
                Geometry *geometry = GETP(g_pDL->litGroups[i].geometry);
                void *matrix = Gfx_GetWorldMatrixState(g_pDL->litGroups[i].matrix);
                m_curLightState = g_pDL->litGroups[i].lightState;
                if (g_pDL->litGroups[i].window == view) {
                    if (matrix == g_identity) {
                        Gfx_SetWorldMatrix(NULL);
                    } else {
                        Gfx_SetWorldMatrix(matrix);
                    }
                    GX_SkinUse(g_pDL->litGroups[i].lod >> 1);
                    RenderGroup(geometry, g_pDL->litGroups[i].group, matrix);
                    GX_SkinUse(0);
                }
            }
            Port_LightsCast();      /* and the light of the cars' lamps (Port_Lights.c) */
            for (i = 0; i < g_pDL->numAlphaGroups; i++) {
                Geometry *geometry = GETP(g_pDL->alphaGroups[i].geometry);
                void *matrix = Gfx_GetWorldMatrixState(g_pDL->alphaGroups[i].matrix);
                if (g_pDL->alphaGroups[i].window == view) {
                    if (matrix == g_identity) {
                        Gfx_SetWorldMatrix(NULL);
                    } else {
                        Gfx_SetWorldMatrix(matrix);
                    }
                    GX_SkinUse(g_pDL->alphaGroups[i].lod >> 1);
                    RenderGroup(geometry, g_pDL->alphaGroups[i].group, matrix);
                    GX_SkinUse(0);
                }
            }
        }
    }
}

void Render_GeometryList(void) {
    u32 i;
    void *geometry;
    void *matrix;
    GXColor color;

    Port_DaylightSky();     /* port: a time of day's (Port_Daylight.c) */
    for (i = 0; i < g_pGDL->numDrawEntries; i++) {
        geometry = GETP(g_pGDL->drawEntries[i].geometry);
        matrix = Gfx_GetWorldMatrixState(g_pGDL->drawEntries[i].matrix);
        if (g_pGDL->drawEntries[i].useBaseColor) {
            Gfx_EnableState(0x10);
            color = g_pGDL->drawEntries[i].color;
            Gfx_SetBaseColor(&color);
        }
        m_curLightState = g_pGDL->drawEntries[i].lightState;
        m_curEnvmapState = g_pGDL->drawEntries[i].envmapState;
        GX_SkinUse(g_pGDL->drawEntries[i].skin);
        Render_Geometry(geometry, matrix);
        GX_SkinUse(0);
        if (g_pGDL->drawEntries[i].useBaseColor) {
            Gfx_DisableState(0x10);
        }
    }
    for (i = 0; i < g_pGDL->numLODEntries; i++) {
        Geometry *lod = GETP(g_pGDL->lodEntries[i].geometry);
        void *lodMatrix = Gfx_GetWorldMatrixState(g_pGDL->lodEntries[i].matrix);
        Gfx_DrawGeometryLOD_Immediate(lod, lodMatrix);
    }
    Port_SkySnow();         /* port: snow on what is solid (Port_Daylight.c) */
    Port_LightsCast();      /* and the light of the cars' lamps (Port_Lights.c) */
}

void Render_Geometry(Geometry *geom, f32 *m) {
    Vector4 *bmin = (Vector4 *)geom->bboxMin;
    Vector4 *bmax = (Vector4 *)geom->bboxMax;
    Vector4 min __attribute__((aligned(16)));
    Vector4 max __attribute__((aligned(16)));
    Vector4 center __attribute__((aligned(16)));
    Vector4 scale __attribute__((aligned(16)));
    Vector4 out __attribute__((aligned(16)));
    f32 radius;
    u16 i;

    if (geom->skipDraw == 0) {
        PSVECAdd((Vector4 *)&m[12], bmin, &min);
        PSVECAdd((Vector4 *)&m[12], bmax, &max);
        PSVECAdd(&min, &max, &center);
        PSVECScale(&center, &center, 0.5f);
        scale.x = geom->bboxMin[3];
        scale.y = geom->bboxMin[3];
        scale.z = geom->bboxMin[3];
        scale.w = 0.0f;
        XformVecOrientation(m, &scale, &out);
        radius = _fabs(out.x);
        out.y = _fabs(out.y);
        out.z = _fabs(out.z);
        if (out.y > radius) {
            radius = out.y;
        }
        if (out.z > radius) {
            radius = out.z;
        }
        switch (Gfx_FrustrumCullSphereTest(&center, radius)) {
        case 1:
            Gfx_EnableState(0x20000);
            break;
        case 2:
            Gfx_DisableState(0x20000);
            break;
        default:
            return;
        }
        PSVECSubtract(&center, &GetRenderWindow()->cameraPos, &min);
        radius = PSVECDotProduct(&min, &GetRenderWindow()->cameraRight);
        radius *= GetRenderWindow()->sinHalfFov;
        for (i = 0; i < geom->numGroups; i++) {
            if (radius < GETP(geom->lodDistances)[i]) {
                break;
            }
        }
        if (geom->numGroups == 1 && 0.0f == GETP(geom->lodDistances)[0]) {
            i = 0;
        }
        if (i < geom->numGroups) {
            Gfx_DrawGeometryLOD_Immediate((Geometry *)((u8 *)GETP(geom->groups) + i * 0x18), (f32 (*)[4])m);
        }
        Gfx_EnableState(0x20000);
    }
}

extern GXTexObj m_gxTexObjArray[];

/* port: the vertex setups a group is drawn with (SetTri*VtxDesc*). */
enum { GROUP_VTX_TRI, GROUP_VTX_ALPHA, GROUP_VTX_NORM, GROUP_VTX_ENV };
static void Render_DrawGroupPrims(Geometry *lod, GeometryGroup *grp, int vtx);
s32 Port_DrawDistFog(f32 *start, f32 *end);     /* Port_DrawDist.c */

/* port: a lamp's beam on a level (Port_Lights.c): its texture times the beam's pictures, over what is there. */
static const LitBeam *s_litBeam;

static void LitMatrix(const f32 t[3][4], const f32 (*m)[4], int rows, u32 id) {
    f32 out[3][4];
    int r, c;

    for (r = 0; r < 3; r++) {
        for (c = 0; c < 4; c++) {
            out[r][c] = t[r][0] * m[c][0] + t[r][1] * m[c][1] + t[r][2] * m[c][2] + (c == 3 ? t[r][3] : 0.0f);
        }
    }
    GXLoadTexMtxImm(out, id, rows == 3 ? 0 : 1);
}

static void DrawLit(Geometry *geometry, f32 (*matrix)[4]) {
    GXColor color = s_litBeam->color;
    u16 i;

    if (geometry->portLayout != PORT_LAYOUT_INDEXED && geometry->portLayout != PORT_LAYOUT_INDEXED_NOCULL) {
        return;
    }
    LitMatrix(s_litBeam->across, (const f32 (*)[4])matrix, 3, 33);
    LitMatrix(s_litBeam->along, (const f32 (*)[4])matrix, 2, 36);
    Render_SetConstColor(&color);
    for (i = 0; i < geometry->numGroups; i++) {
        GeometryGroup *grp = &GETP(geometry->groups)[i];

        const UVScroll *scroll = GETP(grp->uvScroll);       /* (every group of the PS2 release has one, most stand still) */

        /* not what is see-through (0x81), only shines (2), isn't drawn (0x4000), or is of the sky (0x8000) */
        if (grp->blendMode > 1 || (grp->flags & (0x81 | 2 | 0x4000 | 0x8000))) {
            continue;
        }
        Render_SetTextureHandle(grp->textureOverride != 0 ? grp->textureOverride : grp->texture);
        GXSetNumTexGens(3);
        GXSetTevColorIn(0, 12, 15, 8, 15);      /* (a new texture sets the first stage as usual: Render_SetTextureHandle) */
        if (scroll != NULL && (scroll->u != 0.0f || scroll->v != 0.0f)) {
            f32 slide[3][4] = { { 1.0f, 0.0f, 0.0f, scroll->u }, { 0.0f, 1.0f, 0.0f, scroll->v } };

            GXLoadTexMtxImm(slide, 30, 1);
            GXSetTexCoordGen2(0, 1, 4, 30, 0, 125);
        } else {
            scroll = NULL;
        }
        Render_DrawGroupPrims(geometry, grp, (grp->flags & 4) ? GROUP_VTX_NORM : GROUP_VTX_TRI);
        if (scroll != NULL) {
            GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
        }
    }
    Render_SetConstColor(NULL);
}

/* The snow or sand that lies, in the beam that is set (Port_SkySnowLit): bright in it, in its colour, as thick as it lies. */
void Port_RenderLitSnow(const f32 *colour) {
    static const f32 id[4][4] = { { 1, 0, 0, 0 }, { 0, 1, 0, 0 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 } };
    GXColor light = s_litBeam->color;
    int i;

    light.r = (u8)(colour[0] * light.r);
    light.g = (u8)(colour[1] * light.g);
    light.b = (u8)(colour[2] * light.b);
    Gfx_SetWorldMatrix(NULL);
    LitMatrix(s_litBeam->across, id, 3, 33);
    LitMatrix(s_litBeam->along, id, 2, 36);
    Render_SetTextureHandle(Port_SkyPicture(PORT_PIC_SNOW));
    GXSetNumTexGens(3);
    GXSetTevColor(1, light);
    GXSetTevColorIn(0, 15, 15, 15, 2);      /* (after the texture, as there) */
    for (i = 1; i < 4; i++) {
        GXSetTevColorIn(i, 15, 15, 15, 0);
    }
    /* a last stage takes how thick it lies into the light itself: blended by it instead (as it was), thin snow and
     * sand came out darker in the beam than beside it */
    GXSetNumTevStages(7);
    GXSetTevOrder(6, 255, 255, 4);
    GXSetTevColorIn(6, 15, 0, 1, 15);
    GXSetTevColorOp(6, 0, 0, 0, 1, 0);
    GXSetTevAlphaIn(6, 7, 7, 7, 0);
    GXSetTevAlphaOp(6, 0, 0, 0, 1, 0);
}

void Port_RenderLit(const LitBeam *beam) {
    if (beam != NULL && s_litBeam == NULL) {
        extern u8 m_fogType;
        extern f32 m_fogRange1, m_fogRange2;
        GXColor none = { 0, 0, 0, 255 };
        f32 start = m_fogRange1, end = m_fogRange2;
        int i;

        Render_StateAlphaBlendEnable(1);
        GXSetBlendMode(1, 1, 3, 5);             /* added, the less the brighter it is there: many lamps on one wall don't burn it out */
        Render_StateZWriteEnable(0);
        if (Port_DrawDistFog(&start, &end)) {
            GXSetFog(m_fogType, start, end, 1.0f, 15000.0f, none);  /* the light is lost in the fog, not the fog lit twice */
        }
        GXSetTexCoordGen2(1, 0, 0, 33, 0, 125);
        GXSetTexCoordGen2(2, 1, 0, 36, 0, 125);
        /* The light on a texture, t: light (1 - (1 - t)^3), so a dark wall is lit well and pale ones and the snow don't
         * burn out; and a little on what is black (sheen (1 - t)^3): asphalt shines too. Then the beam's two pictures. */
        GXSetNumTevStages(6);
        GXSetTevColor(1, beam->sheen);
        for (i = 1; i < 6; i++) {
            GXSetTevOp(i, 0);
            GXSetTevOrder(i, i == 4 ? 1 : i == 5 ? 2 : 0, i == 4 ? 1 : i == 5 ? 2 : 0, 4);
        }
        GXSetTevColorIn(1, 0, 15, 8, 15);
        GXSetTevColorIn(2, 0, 15, 8, 15);
        GXSetTevColorIn(3, 10, 2, 0, 15);
        for (i = 1; i < 4; i++) {
            GXSetTevAlphaIn(i, 7, 7, 7, 0);
        }
        GXSetTevColorOp(5, 0, 0, 1, 1, 0);
        GXLoadTexObj(&m_gxTexObjArray[Port_SkyPicture(PORT_PIC_BEAM)], 1);
        GXLoadTexObj(&m_gxTexObjArray[Port_SkyPicture(PORT_PIC_RAMP)], 2);
    } else if (beam == NULL && s_litBeam != NULL) {
        int i;

        GXSetNumTevStages(1);
        for (i = 0; i < 7; i++) {
            GXSetTevOp(i, 0);
        }
        Render_SetTextureHandle(0xFFFF);        /* (so the next one sets all of its own again) */
        Render_StateZWriteEnable(1);
        Render_StateAlphaBlendEnable(0);
    }
    s_litBeam = beam;
}

void Gfx_DrawGeometryLOD_Immediate(Geometry *geometry, f32 (*matrix)[4]) {
    u16 i;

    if (geometry != NULL && s_litBeam != NULL) {    /* port */
        Gfx_SetWorldMatrix(matrix == g_identity ? NULL : matrix);
        DrawLit(geometry, matrix);
        return;
    }
    if (geometry != NULL) {
        if (matrix == g_identity) {
            Gfx_SetWorldMatrix(NULL);
        } else {
            Gfx_SetWorldMatrix(matrix);
        }
        for (i = 0; i < geometry->numGroups; i++) {
            GETP(geometry->groups)[i].flags |= m_fillMode;
            RenderGroup(geometry, i, matrix);
            GETP(geometry->groups)[i].flags &= ~m_fillMode;
        }
    }
}

void Render_DrawOpaqueGroup(Geometry *geometry, u32 group, void *matrix);
void EnvMap(Geometry *geometry, u32 group, void *matrix, s32 mode);
void RenderGroup(Geometry *geometry, u32 group, f32 (*matrix)[4]) {
    if (GETP(geometry->groups)[group].flags & 0x4000) {
        return;
    }
    if (GETP(geometry->groups)[group].flags & 0x80) {
        GXColor color = g_state.baseColor;
        DisplayList_AddAlphaGroup((s32)HND(geometry), group, 0, (g_state.flags >> 4) & 1, &color);
    } else if (GETP(geometry->groups)[group].flags & 1) {
        GXColor color = g_state.baseColor;
        DisplayList_AddAlphaGroup((s32)HND(geometry), group, 0, (g_state.flags >> 4) & 1, &color);
    } else if (GETP(geometry->groups)[group].flags & 2) {
        EnvMap(geometry, group, matrix, 1);
    } else if (GETP(geometry->groups)[group].flags & 0x100) {
        DrawGroupWireframe(geometry, group, matrix);
    } else {
        RenderOpaqueGroup(geometry, group, matrix);
    }
}

extern u32 g_IsAnim;

/* port: the vertex buffer of a PORT_LAYOUT_INDEXED level (LOD 0xC), the PC
 * release's: pointers to its arrays (strides 16, 4, 8, 16; positions and
 * normals x,y,z and a pad word), 16 zero bytes, then the arrays. Colours or
 * normals are NULL when the level has none. */
typedef struct PortPCVertexBuffer {
    PTR32(u8) pos;
    PTR32(u8) clr;
    PTR32(u8) uv;
    PTR32(u8) nrm;
} PortPCVertexBuffer;

/* port: the attributes each vertex setup reads (SetTri*VtxDesc*): positions
 * always; RGB colour and UVs; RGBA colour and UVs; normals and UVs; normals
 * and RGBA colour (the texture coordinates are generated from the normal). */
static const u32 s_groupUse[] = {
    [GROUP_VTX_TRI] = GX_PORT_USE_CLR | GX_PORT_USE_UV,
    [GROUP_VTX_ALPHA] = GX_PORT_USE_CLR | GX_PORT_CLR_ALPHA | GX_PORT_USE_UV,
    [GROUP_VTX_NORM] = GX_PORT_USE_NRM | GX_PORT_USE_UV,
    [GROUP_VTX_ENV] = GX_PORT_USE_NRM | GX_PORT_USE_CLR | GX_PORT_CLR_ALPHA,
};

/* port: group `group` of a PORT_LAYOUT_INDEXED level, for GX_PortDrawGroup:
 * u16 indices into the level's arrays, a triangle list of 3 * grp->dlSize,
 * or, when the first index has bit 15 set, strip records {u16 count (bit 15
 * on the first), count indices} up to 0xFFFF (the PC release's two draw
 * modes). */
static const u16 *GroupIndices(const void *level, u32 group, u32 *count) {
    GeometryGroup *grp = &GETP(((const Geometry *)level)->groups)[group];

    *count = grp->dlSize * 3;
    return (const u16 *)GETP(grp->displayList);
}

/* port: a PORT_LAYOUT_INDEXED group. A skinned level's vertices are sorted
 * by bone, with the bones' counts at LOD 0x10 (bone k: matrix slot k). The
 * GX layer keeps the level's vertices and indices on the GPU (gx_mesh.c). */
static int s_constColor;        /* port: Render_SetConstColor's instead of the vertices' */

static void Render_DrawGroupIndexed(Geometry *lod, GeometryGroup *grp, int vtx) {
    PortPCVertexBuffer *vb = (PortPCVertexBuffer *)GETP(lod->lodDistances);
    GXPortMesh mesh;
    u32 use = s_groupUse[vtx], gain;

    if (vb == NULL || GETP(grp->displayList) == NULL) {
        return;
    }
    mesh.pos = GETP(vb->pos);
    mesh.clr = GETP(vb->clr);
    mesh.uv = GETP(vb->uv);
    mesh.nrm = GETP(vb->nrm);
    mesh.posStride = 16;
    mesh.clrStride = 4;
    mesh.uvStride = 8;
    mesh.nrmStride = 16;
    mesh.boneCounts = NULL;
    mesh.numBones = 0;
    mesh.level = lod;
    mesh.numGroups = lod->numGroups;
    mesh.groupIdx = GroupIndices;
    if (lod->portLayout == PORT_LAYOUT_INDEXED_NOCULL) {
        use |= GX_PORT_NOCULL;
    }
    gain = lod->unused6 - PORT_LIT;
    if (gain >= 1 && gain <= 2 && (use & GX_PORT_USE_CLR) && (use & GX_PORT_USE_UV) && !s_constColor) {
        GXSetTevColorOp(0, 0, 0, (int)gain, 1, 0);
    } else {
        gain = 0;
    }
    if (g_IsAnim && (vtx == GROUP_VTX_NORM || vtx == GROUP_VTX_ENV)) {
        /* the PC's table: four counts, then zero words; a converted GameCube
         * level's (Port_Geometry.c): eight counts */
        mesh.boneCounts = SLOT_LOAD(const u32 *, &lod->bboxMin[0]);
        mesh.numBones = mesh.boneCounts != NULL ? 8 : 0;
        use |= GX_PORT_SKIN;
    }
    GX_PortDrawGroup(&mesh, (u32)(grp - GETP(lod->groups)), use);
    if (gain != 0) {
        GXSetTevColorOp(0, 0, 0, 0, 1, 0);
    }
}

/* port: a group's primitives, the one place pack geometry is drawn. Every
 * level is in the indexed layout by now: the PC release's as it comes, the
 * GameCube's converted as its pack loaded (Port_Geometry.c; every level of
 * the game converts). This replaced the GameCube's GX path here (vertex
 * setup, SetVertexBuffer, GXCallDisplayList of the group's list), which drew
 * the same frames byte for byte. Each caller sets the texture, lighting and
 * blending around it. */
static void Render_DrawGroupPrims(Geometry *lod, GeometryGroup *grp, int vtx) {
    static int warned;

    if (lod->portLayout == PORT_LAYOUT_INDEXED || lod->portLayout == PORT_LAYOUT_INDEXED_NOCULL) {
        Render_DrawGroupIndexed(lod, grp, vtx);
    } else if (!warned) {
        warned = 1;
        Port_Log("geometry: a level in no known layout (not converted?) is not drawn");
    }
}

void EnvMap(Geometry *geometry, u32 group, void *matrix, s32 mode) {
    u32 opaque;
    GeometryGroup *grp;
    GXColor color;
    f32 mtx[3][4];
    s32 blend;

    opaque = mode & 1;
    grp = &GETP(geometry->groups)[group];
    color.r = grp->color.r;
    color.g = grp->color.g;
    color.b = grp->color.b;
    color.a = grp->color.a;
    if (!opaque) {
        Render_SetTextureHandle(g_pGDL->envmapStates[m_curEnvmapState].texA);
        blend = 5;
        if (mode & 2) {
            blend = 2;
        }
        Render_StateAlphaBlendEnable(1);
        Render_StateBlendMode(blend);
        MatrixToMtxTranspose(mtx, GetRenderWindow()->worldView);
        if (!Port_ReflectLive(m_curEnvmapState)) {   /* port: the live picture has its own levels (Port_Reflect.c) */
            f32 shine = 0.25f * Port_DaylightShine();   /* port: less by night */

            color.r = grp->color.r * shine;
            color.g = grp->color.g * shine;
            color.b = grp->color.b * shine;
        }
    } else {
        Render_SetTextureHandle(g_pGDL->envmapStates[m_curEnvmapState].texB);
        MatrixToMtxTranspose(mtx, GetRenderWindow()->worldView);
        if (!Port_ReflectLive(m_curEnvmapState) && Port_DaylightOn()) {
            f32 shine = 0.3f + 0.7f * Port_DaylightShine();

            color.r = color.r * shine;
            color.g = color.g * shine;
            color.b = color.b * shine;
        }
    }
    mtx[0][0] *= 0.5f;
    mtx[0][1] *= 0.5f;
    mtx[0][2] *= 0.5f;
    mtx[0][3] = 0.5f;
    mtx[1][0] *= 0.5f;
    mtx[1][1] *= 0.5f;
    mtx[1][2] *= 0.5f;
    mtx[1][3] = 0.5f;
    GXLoadTexMtxImm(mtx, 30, 1);
    GXSetTexCoordGen2(0, 1, 1, 30, 0, 125);
    Render_SetConstColor(&color);
    Render_DrawGroupPrims(geometry, grp, GROUP_VTX_ENV);
    Render_SetConstColor(NULL);
    GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
    if (!opaque) {
        Render_StateAlphaBlendEnable(0);
    }
}

/* port: metal that has a picture. What was just drawn, lit, times what chrome shows there, from the group's alpha
 * (where the surroundings are dark) to its colour (where they are bright), times two. */
static void MetalOver(Geometry *geometry, GeometryGroup *grp) {
    GXColor bright = grp->color, dark;
    f32 mtx[3][4], shine = 1.0f;
    int r;

    if (g_state.flags & (0x10 | 0x40000)) {
        return;
    }
    if (!Port_ReflectLive(m_curEnvmapState) && Port_DaylightOn()) {
        shine = 0.5f + 0.5f * Port_DaylightShine();
    }
    dark.r = (u8)(bright.r * bright.a / 255 * shine);
    dark.g = (u8)(bright.g * bright.a / 255 * shine);
    dark.b = (u8)(bright.b * bright.a / 255 * shine);
    dark.a = 0xFF;
    bright.r = (u8)(bright.r * shine);
    bright.g = (u8)(bright.g * shine);
    bright.b = (u8)(bright.b * shine);
    bright.a = 0xFF;
    Render_SetTextureHandle(g_pGDL->envmapStates[m_curEnvmapState].texB);
    GXSetTevColor(1, dark);
    GXSetTevColorIn(0, 2, 10, 8, 15);           /* from the one to the other, as bright as the reflection is */
    Render_StateAlphaBlendEnable(1);
    GXSetBlendMode(1, 2, 2, 5);                 /* two times what is there times this */
    MatrixToMtxTranspose(mtx, GetRenderWindow()->worldView);
    for (r = 0; r < 2; r++) {
        mtx[r][0] *= 0.5f;
        mtx[r][1] *= 0.5f;
        mtx[r][2] *= 0.5f;
        mtx[r][3] = 0.5f;
    }
    GXLoadTexMtxImm(mtx, 30, 1);
    GXSetTexCoordGen2(0, 1, 1, 30, 0, 125);
    Render_SetConstColor(&bright);
    Render_DrawGroupPrims(geometry, grp, GROUP_VTX_ENV);
    Render_SetConstColor(NULL);
    GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
    GXSetTevOp(0, 0);
    Render_SetTextureHandle(0xFFFF);            /* (so the next one sets all of its own again) */
    Render_StateAlphaBlendEnable(0);
}

void Render_DrawOpaqueGroup(Geometry *geometry, u32 group, void *matrix) {
    GeometryGroup *grp;
    UVScroll *scroll;
    f32 mtx[3][4];

    grp = &GETP(geometry->groups)[group];
    Port_RenderGroupFog((GETP(geometry->groups)[0].flags & 0x8000) != 0);   /* port: the sky keeps its fog (Render_.c) */
    if (grp->textureOverride == 0) {
        Render_SetTextureHandle(grp->texture);
    } else {
        Render_SetTextureHandle(grp->textureOverride);
    }
    g_debugTriCount += grp->dlSize;
    if ((g_state.flags & 0x10) || (g_state.flags & 0x40000)) {
        g_state.baseColor.a = 0xFF;
        Render_SetConstColor(&g_state.baseColor);
        Render_DrawGroupPrims(geometry, grp, GROUP_VTX_TRI);
        Render_SetConstColor(NULL);
    } else if (grp->flags & 4) {
        Render_UpdateLightState(m_curLightState);
        Render_UseLighting(1);
        if (GETP(grp->uvScroll) != NULL) {
            mtx[0][0] = 1.0f;
            mtx[0][1] = 0.0f;
            mtx[0][2] = 0.0f;
            mtx[0][3] = GETP(grp->uvScroll)->u;
            mtx[1][0] = 0.0f;
            mtx[1][1] = 1.0f;
            mtx[1][2] = 0.0f;
            mtx[1][3] = GETP(grp->uvScroll)->v;
            GXLoadTexMtxImm(mtx, 30, 1);
            GXSetTexCoordGen2(0, 1, 4, 30, 0, 125);
        }
        Render_DrawGroupPrims(geometry, grp, GROUP_VTX_NORM);
        if (GETP(grp->uvScroll) != NULL) {
            GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
        }
        Render_UseLighting(0);
    } else {
        scroll = GETP(grp->uvScroll);
        if (scroll != NULL) {
            f32 mtx2[3][4];
            mtx2[0][0] = 1.0f;
            mtx2[0][1] = 0.0f;
            mtx2[0][2] = 0.0f;
            mtx2[0][3] = scroll->u;
            mtx2[1][0] = 0.0f;
            mtx2[1][1] = 1.0f;
            mtx2[1][2] = 0.0f;
            mtx2[1][3] = scroll->v;
            GXLoadTexMtxImm(mtx2, 30, 1);
            GXSetTexCoordGen2(0, 1, 4, 30, 0, 125);
            if (scroll->flags & 2) {
                Render_SetConstColor(&scroll->color);
            }
            Render_DrawGroupPrims(geometry, grp, GROUP_VTX_TRI);
            if (scroll->flags & 2) {
                Render_SetConstColor(NULL);
            }
            GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
        } else {
            Render_DrawGroupPrims(geometry, grp, GROUP_VTX_TRI);
        }
    }
}


static void DrawAlphaGroup(u16 index) {
    GeometryGroup *grp;
    GDLAlphaGroup *ag;
    UVScroll *scroll;
    f32 mtx[3][4];
    f32 tmtx[3][4];

    if (g_pGDL->alphaGroups[index].window != g_currentWindow) {
        return;
    }
    ag = &g_pGDL->alphaGroups[index];
    grp = &GETP(GETP(ag->geometry)->groups)[g_pGDL->alphaGroups[index].group];
    Port_RenderGroupFog((GETP(GETP(ag->geometry)->groups)[0].flags & 0x8000) != 0);   /* port: the sky keeps its fog (Render_.c) */
    if (grp->textureOverride == 0) {
        Render_SetTextureHandle(grp->texture);
    } else {
        Render_SetTextureHandle(grp->textureOverride);
    }
    if (!g_onebitflag && m_texture[m_curTexture].format == 4 && grp->blendMode == 5) {
        Gfx_SetWorldMatrix(NULL);
        return;
    }
    if (g_onebitflag) {
        if (m_texture[m_curTexture].format != 4 || grp->blendMode != 5) {
            Gfx_SetWorldMatrix(NULL);
            return;
        }
    } else if (m_texture[m_curTexture].format == 4 && grp->blendMode == 5) {
        Gfx_SetWorldMatrix(NULL);
        return;
    }
    if (m_texture[m_curTexture].format == 4 && grp->blendMode == 5) {
        GXSetAlphaCompare(6, 0x80, 0, 6, 0);
        GXSetZCompLoc(0);
        Render_StateZWriteEnable(1);
    }
    Render_StateBlendMode(grp->blendMode);
    if (Port_DaylightHour() && !g_onebitflag) {
        Port_RenderBlendFog(grp->blendMode >= 5 && grp->blendMode <= 7);    /* port */
    }
    MatrixToMtxTranspose(mtx, ag->matrix);
    GXLoadPosMtxImm(mtx, 0);
    GXSetCurrentMtx(0);
    g_state.worldIsIdentity = 0;
    scroll = GETP(grp->uvScroll);
    if (scroll != NULL) {
        tmtx[0][0] = 1.0f;
        tmtx[0][1] = 0.0f;
        tmtx[0][2] = 0.0f;
        tmtx[0][3] = scroll->u;
        tmtx[1][0] = 0.0f;
        tmtx[1][1] = 1.0f;
        tmtx[1][2] = 0.0f;
        tmtx[1][3] = scroll->v;
        GXLoadTexMtxImm(tmtx, 30, 1);
        GXSetTexCoordGen2(0, 1, 4, 30, 0, 125);
        if (scroll->flags & 2) {
            Render_SetConstColor(&scroll->color);
        } else if (ag->useBaseColor) {
            Render_SetConstColor(&ag->color);
        }
        Render_DrawGroupPrims(GETP(ag->geometry), grp, GROUP_VTX_ALPHA);
        if ((scroll->flags & 2) || ag->useBaseColor) {
            Render_SetConstColor(NULL);
        }
        GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
    } else if (ag->useBaseColor) {
        Render_SetConstColor(&ag->color);
        Render_DrawGroupPrims(GETP(ag->geometry), grp, GROUP_VTX_ALPHA);
        Render_SetConstColor(NULL);
    } else {
        Render_DrawGroupPrims(GETP(ag->geometry), grp, GROUP_VTX_ALPHA);
    }
    if (m_texture[m_curTexture].format == 4 && grp->blendMode == 5) {
        GXSetAlphaCompare(7, 0, 1, 7, 0);
        GXSetZCompLoc(1);
        Render_StateZWriteEnable(0);
    }
    Gfx_SetWorldMatrix(NULL);
}

void Render_DrawAlphaGroup(u16 index) {
    GX_SkinUse(g_pGDL->alphaGroups[index].skin);     /* port: in the skin it was listed in (Port_Skins.c) */
    DrawAlphaGroup(index);
    if (Port_DaylightHour() && !g_onebitflag) {
        Port_RenderBlendFog(0);     /* port */
    }
    GX_SkinUse(0);
}


void Render_UseLighting(u8 enable) {
    if (enable) {
        GXSetChanCtrl(4, 1, 0, 0, m_pointLightMask | 1, 2, 2);
    } else {
        GXSetChanCtrl(4, 0, 1, 1, 0, 0, 2);
    }
}

void Render_UpdateLightState(s32 index) {
    u8 lightObj[0x40];
    u8 pointObj[0x40];
    Vector4 dir;
    GXColor ambient;
    u8 i;
    GDLLightState *ls;

    if (index == 0xFFFFFFFF) {
        index = 0;
    }
    ls = &g_pGDL->lightStates[index];
    Render_InitDirLight(lightObj, &dir, &ls->lightDir, &ls->lightColor);
    ambient.r = ls->ambientColor.r;
    ambient.g = ls->ambientColor.g;
    ambient.b = ls->ambientColor.b;
    ambient.a = 0xFF;
    GXSetChanAmbColor(4, ambient);
    m_pointLightMask = 0;
    m_totalLights = 0;
    for (i = 0; i < ls->numPointLights; i++) {
        if (m_totalLights <= 4) {
            m_totalLights++;
            Render_InitPointLight(pointObj, &ls->pointLights[i], &ls->pointColors[i]);
            m_pointLightMask |= 1 << m_totalLights;
        }
    }
}

void Render_DrawSpheres(void) {
    u32 i;
    s32 cullMode;
    GDLMatrix mtx;

    cullMode = m_cullMode;
    Render_SetTextureHandle(0xFFFF);
    Render_StateCullMode(2);
    mtx = *(GDLMatrix *)g_identity;
    for (i = 0; i < g_pGDL->numSpheres; i++) {
        mtx.m[12] = g_pGDL->spheres[i].x;
        mtx.m[13] = g_pGDL->spheres[i].y;
        mtx.m[14] = g_pGDL->spheres[i].z;
        mtx.m[0] = mtx.m[5] = mtx.m[10] = g_pGDL->spheres[i].radius;
        Gfx_SetWorldMatrix((f32 (*)[4])mtx.m);
        GXDrawSphere(8, 16);
    }
    Render_StateCullMode(cullMode);
}


void Render_DrawBoundingBoxes(void) {
    u32 i;
    s32 cullMode;
    Vector4 v[8] __attribute__((aligned(16)));

    cullMode = m_cullMode;
    Render_StateCullMode(0);
    for (i = 0; i < g_pGDL->numBoxes; i++) {
        v[0] = v[1] = v[2] = v[3] = g_pGDL->boxes[i].min;
        v[1].x = g_pGDL->boxes[i].max.x;
        v[2].x = g_pGDL->boxes[i].max.x;
        v[2].z = g_pGDL->boxes[i].max.z;
        v[3].z = g_pGDL->boxes[i].max.z;
        v[4] = v[5] = v[6] = v[7] = g_pGDL->boxes[i].max;
        v[5].x = g_pGDL->boxes[i].min.x;
        v[6].x = g_pGDL->boxes[i].min.x;
        v[6].z = g_pGDL->boxes[i].min.z;
        v[7].z = g_pGDL->boxes[i].min.z;
        SetTriFlatVtxDesc();
        GXBegin(0x80, 0, 24);
        GXPosition3f32(v[0].x, v[0].y, v[0].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[1].x, v[1].y, v[1].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[2].x, v[2].y, v[2].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[3].x, v[3].y, v[3].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);

        GXPosition3f32(v[4].x, v[4].y, v[4].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[5].x, v[5].y, v[5].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[6].x, v[6].y, v[6].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[7].x, v[7].y, v[7].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);

        GXPosition3f32(v[0].x, v[0].y, v[0].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[6].x, v[6].y, v[6].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[7].x, v[7].y, v[7].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[1].x, v[1].y, v[1].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);

        GXPosition3f32(v[3].x, v[3].y, v[3].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[5].x, v[5].y, v[5].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[4].x, v[4].y, v[4].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[2].x, v[2].y, v[2].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);

        GXPosition3f32(v[0].x, v[0].y, v[0].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[6].x, v[6].y, v[6].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[5].x, v[5].y, v[5].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[3].x, v[3].y, v[3].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);

        GXPosition3f32(v[2].x, v[2].y, v[2].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[4].x, v[4].y, v[4].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[7].x, v[7].y, v[7].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
        GXPosition3f32(v[1].x, v[1].y, v[1].z);
        GXColor4u8(g_pGDL->boxes[i].r, g_pGDL->boxes[i].g, g_pGDL->boxes[i].b, g_pGDL->boxes[i].a);
    }
    Render_StateCullMode(cullMode);
    m_triCount += 12;
}

void SetTriVtxDesc(void) {
    if (m_VtxDescFlag != 8) {
        m_VtxDescFlag = 8;
        GXClearVtxDesc();
        GXSetVtxDesc(9, 1);
        GXSetVtxDesc(0xB, 1);
        GXSetVtxDesc(0xD, 1);
        GXSetVtxAttrFmt(0, 9, 1, 4, 0);
        GXSetVtxAttrFmt(0, 0xB, 1, 5, 0);
        GXSetVtxAttrFmt(0, 0xD, 1, 4, 0);
    }
}

void Render_SetConstColor(GXColor *color) {
    s_constColor = color != NULL;   /* port */
    if (color != NULL) {
        GXSetChanMatColor(4, *color);
        GXSetChanAmbColor(4, white);
        GXSetChanCtrl(4, 1, 0, 0, 1, 2, 2);
    } else {
        GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2);
        GXSetChanAmbColor(4, black);
        GXSetChanMatColor(4, white);
    }
}

