#pragma once
#include <3ds.h>
#include <citro2d.h>

#define TOP_W 400
#define BOT_W 320
#define SCR_H 240

#define RGB(r, g, b)     C2D_Color32(r, g, b, 255)
#define RGBA(r, g, b, a) C2D_Color32(r, g, b, a)

/* Palette */
#define C_BG        RGB(0x14, 0x16, 0x1B)
#define C_BG2       RGB(0x1B, 0x1E, 0x25)
#define C_CARD      RGB(0x23, 0x27, 0x30)
#define C_CARD_HI   RGB(0x2E, 0x34, 0x40)
#define C_LINE      RGB(0x2C, 0x31, 0x3B)
#define C_TEXT      RGB(0xEE, 0xF0, 0xF4)
#define C_SUB       RGB(0x9A, 0xA3, 0xB2)
#define C_DIM       RGB(0x63, 0x6B, 0x78)
#define C_ACCENT    RGB(0x7C, 0x8C, 0xFF)
#define C_ACCENT_DK RGB(0x3A, 0x42, 0x7A)
#define C_GB        RGB(0x8B, 0xAC, 0x0F)
#define C_GBC       RGB(0xB0, 0x7C, 0xF7)
#define C_STAR      RGB(0xFF, 0xC8, 0x4A)
#define C_GOOD      RGB(0x5C, 0xD6, 0x8E)

/* System font button glyphs */
#define G_A   "\xEE\x80\x80"
#define G_B   "\xEE\x80\x81"
#define G_X   "\xEE\x80\x82"
#define G_Y   "\xEE\x80\x83"
#define G_L   "\xEE\x80\x84"
#define G_R   "\xEE\x80\x85"
#define G_DPAD "\xEE\x80\x86"
#define G_START  "START"
#define G_SELECT "SELECT"

enum { AL_LEFT = 0, AL_CENTER = 1, AL_RIGHT = 2 };

void  ui_init(void);
void  ui_exit(void);
void  ui_begin_frame(void);
void  ui_rect(float x, float y, float w, float h, u32 c);
void  ui_rrect(float x, float y, float w, float h, float r, u32 c);
void  ui_vgrad(float x, float y, float w, float h, u32 top, u32 bottom);
void  ui_circle(float x, float y, float r, u32 c);
void  ui_text(float x, float y, float size, u32 c, int align, const char *s);
void  ui_textf(float x, float y, float size, u32 c, int align, const char *fmt, ...);
float ui_text_width(const char *s, float size);
/* Shorten s to fit maxw (adds "…"). */
void  ui_fit(const char *s, char *out, size_t outsz, float size, float maxw);
void  ui_badge(float x, float y, bool color);
