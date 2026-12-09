#pragma once
#include "fs.h"

void emu_init(void);
void emu_exit(void);
bool emu_audio_ok(void);

bool emu_load(const Game *g);
void emu_unload(bool keepResume);   /* writes SRAM (+ resume state) */
bool emu_loaded(void);
void emu_reset(void);

/* Run one host frame (several emulated frames when fast-forwarding). */
/* Run `count` emulated frames (x4 when fast-forwarding) and upload the last
 * picture. count may be 0 (nothing to do this display frame). */
void emu_frame(u32 held, int count, bool fastForward);
/* CPU ticks spent since the last call: emulation core, texture upload */
void emu_take_ticks(u64 *core, u64 *tex);
/* GPU pass for the sharp-bilinear filter; call after C3D_FrameBegin and
 * before drawing the top screen. */
void emu_gpu_prescale(void);
void emu_draw_top(void);            /* game picture on the top screen */
void emu_apply_options(void);       /* call after cfg changed */
void emu_flush_sram(void);
void emu_audio_reset(void);         /* after sleep / state load */

bool emu_save_state(int slot);      /* slot 0 = auto resume */
bool emu_load_state(int slot);

/* Browser preview (thumbnail of a save state) */
bool emu_preview_load(const char *thumbPath);
void emu_preview_draw(float x, float y, float scale);
