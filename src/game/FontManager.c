#include "common.h"
#include "Gfx.h"
#include "gx_render.h"
#include <SDL3/SDL.h>

typedef struct FontChar {
    f32 s0;                     /* 0x00 glyph texrect: s0,t0 top-left */
    f32 t0;                     /* 0x04 s1/t1 bottom-right */
    f32 s1;
    f32 t1;
    s8 spacingX;
    s8 spacingY;
    u8 pad12[0x14 - 0x12];
} FontChar;

typedef struct Font {
    f32 height;
    f32 width;
    PTR32(char) letters;
    u16 texture;
    u8 caseMode;
    u8 numLetters;              /* 0x0F strlen(letters), set in Gfx_LoadFont */
    s8 inUse;
    u8 unused11;                /* 0x11 never referenced */
    u16 refCount;
    FontChar chars[128];
} Font;

typedef struct FontManager {
    u32 numFonts;
    Font fonts[16];
} FontManager;


/* The letters a font texture holds, in order, per language (E/F/G) and case mode. */
char g_lettersE[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?abcdefghijklmnopqrstuvwxyz;:+-*/=%\"()&#'";
char g_lettersNoLowerCaseE[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?;:+-*/=%\"()&#'";
char g_lettersNoNumE[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?abcdefghijklmnopqrstuvwxyz;:+-*/=%\"()&#'";
char g_lettersNoLowerCaseNoNumsE[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?:-'/%\";+=()&#";
char g_lettersF[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?abcdefghijklmnopqrstuvwxyz;:+-*/=%\"()&#'      \xC9\xE9\xC8\xE8\xCA\xEA\xD4\xF4\xB0";
char g_lettersNoLowerCaseF[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.'!?;:+-*/=%\xC9\xC8,\"()&#'";
char g_lettersNoNumF[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?abcdefghijklmnopqrstuvwxyz;:+-*/=%\"()&#'";
char g_lettersNoLowerCaseNoNumsF[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?:-'/%\"\xC9\xCA\xC7\xC8\xD4\xC2\xC0;+=()&#";
char g_lettersG[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?abcdefghijklmnopqrstuvwxyz;:+-*/=%\"()&#'      \xC4\xE4\xD6\xF6\xDC\xFC\xDF";
char g_lettersNoLowerCaseG[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ.'!?;:+-*/=%\xC4\xD6\xDC\xDF,\"()&#'";
char g_lettersNoNumG[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?abcdefghijklmnopqrstuvwxyz;:+-*/=%\"()&#'";
char g_lettersNoLowerCaseNoNumsG[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ.,!?:-'/%\"\xC4\xD6\xDC\xDF;+=()&#";
u8 g_letterWidth[100] = {
    0x12, 0x0D, 0x12, 0x11, 0x12, 0x12, 0x11, 0x11, 0x11, 0x11, 0x13, 0x12, 0x14, 0x13, 0x10, 0x11,
    0x13, 0x14, 0x08, 0x10, 0x13, 0x0F, 0x18, 0x14, 0x13, 0x13, 0x13, 0x13, 0x11, 0x12, 0x13, 0x12,
    0x17, 0x13, 0x13, 0x13, 0x06, 0x08, 0x08, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0C, 0x0F, 0x10,
    0x08, 0x0A, 0x0F, 0x08, 0x16, 0x0F, 0x10, 0x10, 0x0F, 0x0D, 0x0E, 0x0D, 0x0F, 0x0F, 0x14, 0x0E,
    0x0F, 0x0F, 0x08, 0x08, 0x10, 0x0F, 0x0F, 0x14, 0x12, 0x18, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10,
    0x10, 0x10, 0x10, 0x10,
};

FontManager g_fontManager;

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


/* The decomp has an m2c placeholder here; the original calls Gfx_FontManager_Init (asm). */
void FontManager_Create(void) {
    Gfx_FontManager_Init();
}

void FontManager_Destroy(void) {
}

void Gfx_FontManager_Init(void) {
    u32 i;

    g_state.debugFont = 0;
    g_fontManager.numFonts = 0;
    for (i = 0; i < 16; i++) {
        g_fontManager.fonts[i].inUse = 0;
    }
}

void Gfx_SetDebugFont(s16 font) {
    g_state.debugFont = font;
}

s32 Gfx_FontManager_ReleaseFont(s32 id) {
    Font *font = &g_fontManager.fonts[id];
    s32 ret = 0;

    if (!font->inUse) {
        return 1;
    }
    if (--font->refCount == 0) {
        font->inUse = 0;
        g_fontManager.numFonts--;
        ret = 1;
    }
    return ret;
}

u32 Gfx_FontManager_AddFont(u16 texture, u32 caseMode, f32 width, f32 height, f32 spacing) {
    extern Texture *m_texture;
    extern s32 g_gameLanguage;
    u32 slot = -1;
    u32 isNew = 1;
    Font *font;
    u32 i;
    f32 texSize;
    f32 dv;
    f32 u;
    f32 v;
    f32 du;

    for (i = 0; i < 16; i++) {
        if (g_fontManager.fonts[i].inUse && g_fontManager.fonts[i].texture == texture) {
            if (g_fontManager.fonts[i].height == height && g_fontManager.fonts[i].width == width &&
                g_fontManager.fonts[i].caseMode == caseMode) {
                g_fontManager.fonts[i].refCount++;
                return i;
            }
            slot = i;
            isNew = 0;
            g_fontManager.fonts[i].refCount++;
        } else if (isNew && !g_fontManager.fonts[i].inUse && slot == -1) {
            slot = i;
        }
    }
    texSize = m_texture[texture].width;
    font = &g_fontManager.fonts[slot];
    font->texture = texture;
    font->height = height;
    font->width = width;
    font->caseMode = caseMode;
    font->inUse = 1;
    if (isNew) {
        font->refCount = 1;
    }
    switch (font->caseMode) {
    case 1:
        switch (g_gameLanguage) {
        default:
        case 0:
        case 2:
            SETP(font->letters, g_lettersNoLowerCaseE);
            break;
        case 1:
            SETP(font->letters, g_lettersNoLowerCaseF);
            break;
        case 3:
            SETP(font->letters, g_lettersNoLowerCaseG);
            break;
        }
        break;
    case 2:
        switch (g_gameLanguage) {
        default:
        case 0:
        case 2:
            SETP(font->letters, g_lettersNoNumE);
            break;
        case 1:
            SETP(font->letters, g_lettersNoNumF);
            break;
        case 3:
            SETP(font->letters, g_lettersNoNumG);
            break;
        }
        break;
    case 3:
        switch (g_gameLanguage) {
        default:
        case 0:
        case 2:
            SETP(font->letters, g_lettersNoLowerCaseNoNumsE);
            break;
        case 1:
            SETP(font->letters, g_lettersNoLowerCaseNoNumsF);
            break;
        case 3:
            SETP(font->letters, g_lettersNoLowerCaseNoNumsG);
            break;
        }
        break;
    default:
        switch (g_gameLanguage) {
        default:
        case 0:
        case 2:
            SETP(font->letters, g_lettersE);
            break;
        case 1:
            SETP(font->letters, g_lettersF);
            break;
        case 3:
            SETP(font->letters, g_lettersG);
            break;
        }
        break;
    }
    font->numLetters = strlen(GETP(font->letters));
    for (i = 0; i < 128; i++) {
        font->chars[i].spacingX = 0;
    }
    du = width / texSize;
    v = 1.0f;
    u = 0.0f;
    dv = height / texSize;
    font->chars[' '].spacingX = spacing;
    for (i = 0; i < font->numLetters; i++) {
        font->chars[(u8)GETP(font->letters)[i]].spacingX = spacing;
        font->chars[(u8)GETP(font->letters)[i]].s0 = u;
        font->chars[(u8)GETP(font->letters)[i]].t0 = v;
        font->chars[(u8)GETP(font->letters)[i]].s1 = u + spacing / texSize;
        font->chars[(u8)GETP(font->letters)[i]].t1 = v - dv;
        u += du;
        if (u + du > 1.0f) {
            u = 0.0f;
            v -= dv;
        }
    }
    if (isNew) {
        g_fontManager.numFonts++;
    }
    return slot;
}

/* port: ---- a line of text of the port's own ----
 * The game's fonts have every letter as wide as the next, for its counters; read as a sentence that is hard work. So
 * each letter's own width is taken from the font's picture, and they are set side by side. */
extern GXTexObj m_gxTexObjArray[];
int GX_PortDecodeTexObj(const GXTexObj *obj, int level, u8 *rgba);      /* gx_tex.c */

static struct {
    u32 image;
    s32 id;
    u8 from[128], to[128];                  /* the columns of its cell a letter has ink in; to 0: none */
} s_ink;

static s32 LettersOf(const Font *f, u8 c) {
    return (f->caseMode == 1 || f->caseMode == 3) && c >= 'a' && c <= 'z' ? c - 0x20 : c;
}

static void MeasureInk(s32 id) {
    const Font *f = &g_fontManager.fonts[id];
    const GXTexObj *obj = &m_gxTexObjArray[f->texture];
    GXPortTexInfo t;
    u8 *px;
    s32 i;

    if (s_ink.id == id && s_ink.image == obj->dummy[0] && s_ink.image != 0) {
        return;
    }
    SDL_zero(s_ink);
    s_ink.id = id;
    if (obj->dummy[0] == 0 || !GX_PortTexObjInfo(obj, &t) || t.w <= 0 || t.h <= 0 || t.w > 2048 || t.h > 2048 ||
        (px = SDL_malloc((size_t)t.w * t.h * 4)) == NULL) {
        return;
    }
    if (GX_PortDecodeTexObj(obj, 0, px)) {
        s_ink.image = obj->dummy[0];
        for (i = 0; i < f->numLetters; i++) {
            u8 c = (u8)GETP(f->letters)[i];
            const FontChar *l = &f->chars[c & 127];
            s32 x0 = (s32)(l->s0 * t.w + 0.5f), y0 = (s32)(l->t1 * t.h + 0.5f), y1 = (s32)(l->t0 * t.h + 0.5f), wide = (s32)f->width, x, y;

            for (x = 0; x < wide && x < 255 && c < 128; x++) {
                for (y = SDL_max(y0, 0); y < y1 && y < t.h && x0 + x < t.w; y++) {
                    const u8 *p = &px[(y * t.w + x0 + x) * 4];

                    if (p[3] * SDL_max(p[0], SDL_max(p[1], p[2])) > 90 * 255) {
                        s_ink.from[c] = s_ink.to[c] == 0 ? (u8)x : s_ink.from[c];
                        s_ink.to[c] = (u8)(x + 1);
                        break;
                    }
                }
            }
        }
    }
    SDL_free(px);
}

s32 Port_FontForText(void) {
    s32 i, best = -1, points = 0;

    for (i = 0; i < 16; i++) {
        const Font *f = &g_fontManager.fonts[i];
        /* capitals and small letters, then capitals only; of those the largest, and of those the last: the bold one */
        s32 p = !f->inUse || f->caseMode > 1 ? 0 : (f->caseMode == 0 ? 1000 : 1) + (s32)f->height;

        if (p > 0 && p >= points) {
            points = p;
            best = i;
        }
    }
    return best;
}

/* Prints it `tall` high from x on, or only says how wide it is. */
f32 Port_FontText(s32 id, const char *text, size_t len, f32 tall, f32 x, f32 y, int print) {
    const Font *f = &g_fontManager.fonts[id];
    f32 k = tall / SDL_max(f->height, 1.0f), scale[4] = { k, k, 1.0f, 1.0f }, at = x;
    size_t i;

    MeasureInk(id);
    for (i = 0; i < len; i++) {
        s32 c = LettersOf(f, (u8)text[i]);
        char one[2] = { (char)c, 0 };
        int known = c < 128 && s_ink.to[c] > 0;
        f32 from = known ? s_ink.from[c] : 0.0f, wide = known ? s_ink.to[c] - s_ink.from[c] : f->width * 0.4f;

        if (print && known) {
            Gfx_FontManager_PrintScale(one, id, scale, 5, at - from * k, y, 0.0f);
        }
        at += (wide + f->height * 0.07f) * k;
    }
    return at - x;
}

void Gfx_FontManager_SetCharacterSpacing(s32 id, u8 c, f32 x, f32 y) {
    Font *font = &g_fontManager.fonts[id];
    f32 width = m_texture[font->texture].width;

    font->chars[c].spacingX = x;
    font->chars[c].spacingY = y;
    x /= width;
    font->chars[c].s1 = font->chars[c].s0 + x;
}

u32 Gfx_FontManager_Print(char *str, u32 id, u8 blendMode, f32 x, f32 y, f32 spacing) {
    extern GXColor g_textcolor;
    u32 i;
    Font *font = &g_fontManager.fonts[id];
    GXColor color = g_textcolor;
    u8 c;
    GDLRect *rect;

    if (id == 0 && g_fontManager.numFonts == 0) {
        return 0;
    }
    for (i = 0; i < strlen(str); i++) {
        c = str[i];
        if (font->caseMode == 1 || font->caseMode == 3) {
            if (c >= 'a' && c <= 'z') {
                c -= 0x20;
            }
        }
        if (c != ' ') {
            f32 x1 = x + (u8)font->chars[c].spacingX;
            f32 y1 = y + font->height;
            rect = Gfx_Add2DRectangle();
            rect->blendMode = blendMode;
            rect->tex = font->texture;
            rect->v[0].color = color;
            rect->v[1].color = color;
            rect->v[2].color = color;
            rect->v[3].color = color;
            rect->v[0].s = font->chars[c].s0;
            rect->v[0].t = font->chars[c].t0;
            rect->v[1].s = font->chars[c].s0;
            rect->v[1].t = font->chars[c].t1;
            rect->v[2].s = font->chars[c].s1;
            rect->v[2].t = font->chars[c].t1;
            rect->v[3].s = font->chars[c].s1;
            rect->v[3].t = font->chars[c].t0;
            rect->v[0].x = x;
            rect->v[0].y = y;
            rect->v[1].x = x;
            rect->v[1].y = y1;
            rect->v[2].x = x1;
            rect->v[2].y = y1;
            rect->v[3].x = x1;
            rect->v[3].y = y;
        }
        x += (u8)font->chars[c].spacingX + spacing;
    }
    return g_fontManager.fonts[id].height;
}

void Gfx_FontManager_PrintParagraph(char *str, u32 maxChars, s32 id, u8 blendMode, s32 align, f32 *scale, f32 x, f32 y, f32 spacing, f32 width, f32 height, f32 lineSpacing)
{
  extern FontManager g_fontManager;
  Font *font = &g_fontManager.fonts[id];
  f32 center;
  f32 right;
  f32 lineY = 0.0f;
  u32 pos = 0;
  s8 more = 1;
  u32 len = strlen(str);
  f32 sx = (scale) ? (scale[0]) : (1.0f);
  f32 sy = (scale) ? (scale[1]) : (1.0f);
  char buf[256];
  if (maxChars)
  {
    right = x + width;
    center = x + (0.5f * width);
    while (more)
    {
      f32 lastW = 0.0f;
      f32 lineW = lastW;
      u32 lastSpace = -1;
      u32 n = 0;
      s8 c;
      while ((str[pos] == ' ') && (pos < len))
      {
        pos++;
      }

      for (;;)
      {
        c = str[pos + n];
        if ((font->caseMode == 1) || (font->caseMode == 3))
        {
          if ((c >= 'a') && (c <= 'z'))
          {
            c -= 0x20;
          }
        }
        if (c == '|')
        {
          pos++;
          break;
        }
        if (c == ' ')
        {
          lastSpace = n;
          lastW = lineW;
        }
        if (lineW > width)
        {
          if (lastSpace < ((u32) (-1)))
          {
            lineW = lastW;
            n = lastSpace;
          }
          break;
        }
        if ((pos + n) >= len)
        {
          break;
        }
        buf[n++] = c;
        lineW += sx * (((u8) font->chars[c].spacingX) + spacing);
      }

      while ((n != 0) && (buf[n - 1] == ' '))
      {
        n--;
        lineW -= sx * (((u8) font->chars[buf[n]].spacingX) + spacing);
      }

      if ((pos + n) > maxChars)
      {
        more = 0;
        while (((pos + n) > maxChars) && (n != 0))
        {
          n--;
          c = buf[n];
          buf[n] = 0;
          lineW -= sx * (((u8) font->chars[c].spacingX) + spacing);
        }

      }
      lineW -= (-spacing) * sx;
      buf[n] = 0;
      pos += n;
      switch (align)
      {
        case 1:
          x = center - (0.5f * lineW);
          break;

        case 2:
          x = right - lineW;
          break;

      }

      if (scale)
      {
        Gfx_FontManager_PrintScale(buf, id, scale, blendMode, x, y, spacing);
      }
      else
      {
        Gfx_FontManager_Print(buf, id, blendMode, x, y, spacing);
      }
      lineY += sy * (font->height + lineSpacing);
      y += sy * (font->height + lineSpacing);
      if (((lineY + font->height) + lineSpacing) > height)
      {
        more = 0;
      }
    }

  }
}

void Gfx_FontManager_PrintScale(char *str, s32 id, f32 *scale, u8 blendMode, f32 x, f32 y, f32 spacing) {
    extern GXColor g_textcolor;
    u32 i;
    Font *font = &g_fontManager.fonts[id];
    GXColor color = g_textcolor;
    u8 c;
    GDLRect *rect;

    for (i = 0; i < strlen(str); i++) {
        c = str[i];
        if (font->caseMode == 1 || font->caseMode == 3) {
            if (c >= 'a' && c <= 'z') {
                c -= 0x20;
            }
        }
        if (c != ' ') {
            f32 x1 = (u8)font->chars[c].spacingX * scale[0] + x;
            f32 y1 = font->height * scale[1] + y;
            rect = Gfx_Add2DRectangle();
            rect->blendMode = blendMode;
            rect->tex = font->texture;
            rect->v[0].color = color;
            rect->v[1].color = color;
            rect->v[2].color = color;
            rect->v[3].color = color;
            rect->v[0].s = font->chars[c].s0;
            rect->v[0].t = font->chars[c].t0;
            rect->v[1].s = font->chars[c].s0;
            rect->v[1].t = font->chars[c].t1;
            rect->v[2].s = font->chars[c].s1;
            rect->v[2].t = font->chars[c].t1;
            rect->v[3].s = font->chars[c].s1;
            rect->v[3].t = font->chars[c].t0;
            rect->v[0].x = x;
            rect->v[0].y = y;
            rect->v[1].x = x;
            rect->v[1].y = y1;
            rect->v[2].x = x1;
            rect->v[2].y = y1;
            rect->v[3].x = x1;
            rect->v[3].y = y;
            rect->v[0].z = 0.0f;
            rect->v[1].z = 0.0f;
            rect->v[2].z = 0.0f;
            rect->v[3].z = 0.0f;
        }
        x += scale[0] * ((u8)font->chars[c].spacingX + spacing);
    }
}

void Gfx_FontManager_GetPrintRect(char *str, s32 id, f32 *width, f32 *height, f32 spacing) {
    Font *font = &g_fontManager.fonts[id];
    u32 w = 0;
    u32 i = 0;
    u32 len = strlen(str);
    u8 c;

    while (i < len) {
        c = str[i++];
        if (font->caseMode == 1 || font->caseMode == 3) {
            if (c >= 'a' && c <= 'z') {
                c -= 0x20;
            }
        }
        w += (u8)font->chars[c].spacingX + spacing;
    }
    /* port: an empty string with spacing is negative; a negative float to u32
     * is undefined in C (huge on x86); the GameCube's conversion gave 0 */
    *width = w - spacing > 0.0f ? (u32)(w - spacing) : 0;
    *height = font->height;
}

