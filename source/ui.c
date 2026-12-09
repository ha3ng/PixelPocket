#include "ui.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static C2D_TextBuf s_buf;     /* per-frame glyphs */
static C2D_TextBuf s_scratch; /* measuring */
static C2D_Font    s_font;

void ui_init(void)
{
    s_buf     = C2D_TextBufNew(6144);
    s_scratch = C2D_TextBufNew(512);
    /* The Korean system font is present on every console's NAND. */
    s_font = C2D_FontLoadSystem(CFG_REGION_KOR);
}

void ui_exit(void)
{
    if (s_font) C2D_FontFree(s_font);
    C2D_TextBufDelete(s_buf);
    C2D_TextBufDelete(s_scratch);
}

void ui_begin_frame(void) { C2D_TextBufClear(s_buf); }

void ui_rect(float x, float y, float w, float h, u32 c)
{
    C2D_DrawRectSolid(x, y, 0.5f, w, h, c);
}

void ui_vgrad(float x, float y, float w, float h, u32 top, u32 bottom)
{
    C2D_DrawRectangle(x, y, 0.5f, w, h, top, top, bottom, bottom);
}

void ui_circle(float x, float y, float r, u32 c)
{
    C2D_DrawCircleSolid(x, y, 0.5f, r, c);
}

void ui_rrect(float x, float y, float w, float h, float r, u32 c)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    C2D_DrawRectSolid(x + r, y, 0.5f, w - 2 * r, h, c);
    C2D_DrawRectSolid(x, y + r, 0.5f, r, h - 2 * r, c);
    C2D_DrawRectSolid(x + w - r, y + r, 0.5f, r, h - 2 * r, c);
    C2D_DrawCircleSolid(x + r, y + r, 0.5f, r, c);
    C2D_DrawCircleSolid(x + w - r, y + r, 0.5f, r, c);
    C2D_DrawCircleSolid(x + r, y + h - r, 0.5f, r, c);
    C2D_DrawCircleSolid(x + w - r, y + h - r, 0.5f, r, c);
}

void ui_text(float x, float y, float size, u32 c, int align, const char *s)
{
    C2D_Text t;
    if (!s || !*s) return;
    if (!C2D_TextFontParse(&t, s_font, s_buf, s)) return;
    C2D_TextOptimize(&t);
    u32 flags = C2D_WithColor;
    if (align == AL_CENTER) flags |= C2D_AlignCenter;
    else if (align == AL_RIGHT) flags |= C2D_AlignRight;
    C2D_DrawText(&t, flags, x, y, 0.5f, size, size, c);
}

void ui_textf(float x, float y, float size, u32 c, int align, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    ui_text(x, y, size, c, align, buf);
}

float ui_text_width(const char *s, float size)
{
    C2D_Text t;
    float w = 0, h = 0;
    C2D_TextBufClear(s_scratch);
    if (!C2D_TextFontParse(&t, s_font, s_scratch, s)) return 0;
    C2D_TextGetDimensions(&t, size, size, &w, &h);
    return w;
}

void ui_fit(const char *s, char *out, size_t outsz, float size, float maxw)
{
    snprintf(out, outsz, "%s", s);
    if (ui_text_width(out, size) <= maxw) return;
    size_t len = strlen(out);
    char tmp[256];
    while (len > 0) {
        /* step back one UTF-8 code point */
        do { len--; } while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80);
        snprintf(tmp, sizeof(tmp), "%.*s…", (int)len, out);
        if (ui_text_width(tmp, size) <= maxw) break;
    }
    snprintf(out, outsz, "%s", tmp);
}

void ui_badge(float x, float y, bool color)
{
    float w = color ? 34 : 26;
    ui_rrect(x, y, w, 15, 7, color ? C_GBC : C_GB);
    ui_text(x + w / 2, y + 1, 0.42f, RGB(0x10, 0x10, 0x14), AL_CENTER, color ? "GBC" : "GB");
}
