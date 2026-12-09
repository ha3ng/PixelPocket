/* Glue between the Gambatte libretro core and the 3DS: video (GPU-scaled
 * textures), audio (NDSP), input, SRAM and save states. */
#include <citro2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libretro.h"
#include "emu.h"
#include "ui.h"

#define GB_W 160
#define GB_H 144

/* ---------------------------------------------------------------- video */

static C3D_Tex tex1, tex2, texThumb;         /* 1x, 2x prescaled, preview */
static Tex3DS_SubTexture sub1, sub2, subThumb;
static C2D_Image img1, img2, imgThumb;
static u32 yb1[GB_H], xo1[GB_W];             /* swizzle tables, 256-wide tex */
static u32 yb2[GB_H * 2], xo2[GB_W * 2];     /* 512-wide tex */
static u16 frame[GB_W * GB_H];               /* last picture, linear */
static const u16 *vidPtr;
static size_t vidPitch;
static bool frameNew;

static void make_tables(u32 *yb, int h, u32 *xo, int w, int texw)
{
    for (int y = 0; y < h; y++)
        yb[y] = (((u32)(y >> 3) * (texw >> 3)) << 6) | ((y & 1) << 1) | ((y & 2) << 2) | ((y & 4) << 3);
    for (int x = 0; x < w; x++)
        xo[x] = ((u32)(x >> 3) << 6) | (x & 1) | ((x & 2) << 1) | ((x & 4) << 2);
}

static void init_image(C3D_Tex *t, Tex3DS_SubTexture *s, C2D_Image *img, int texw, int w, int h, bool vram)
{
    if (vram) C3D_TexInitVRAM(t, texw, texw, GPU_RGB565);
    else { C3D_TexInit(t, texw, texw, GPU_RGB565); memset(t->data, 0, t->size); }
    C3D_TexSetWrap(t, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    s->width  = w;
    s->height = h;
    s->left   = 0.0f;
    s->top    = 1.0f;
    s->right  = (float)w / texw;
    s->bottom = 1.0f - (float)h / texw;
    img->tex = t;
    img->subtex = s;
}

/* Game picture -> texture, done by hardware instead of the CPU:
 *  1. GX DisplayTransfer converts the core's linear 256-pixel-pitch RGB565
 *     buffer (already in linear memory) into the tiled layout the GPU
 *     samples, straight into tex1.
 *  2. For "sharp bilinear", the GPU draws tex1 at exactly 2x (nearest) into
 *     tex2, which the top screen then samples with linear filtering
 *     (gpu_prescale, called at the start of each frame). */
static C3D_RenderTarget *tgt2;
static bool tex1Fresh;     /* tex1 changed since the last 2x prescale */

static void upload_textures(void)
{
    if (!vidPtr) return;
    GSPGPU_FlushDataCache(vidPtr, 256 * GB_H * 2);
    C3D_SyncDisplayTransfer((u32 *)vidPtr, GX_BUFFER_DIM(256, GB_H),
                            (u32 *)tex1.data, GX_BUFFER_DIM(256, GB_H),
                            GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(1) |
                            GX_TRANSFER_RAW_COPY(0) |
                            GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB565) |
                            GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB565) |
                            GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO));
    tex1Fresh = true;
}

void emu_gpu_prescale(void)
{
    if (cfg.filter != 2 || !tex1Fresh || !tgt2) return;
    tex1Fresh = false;
    C3D_TexSetFilter(&tex1, GPU_NEAREST, GPU_NEAREST);
    C2D_TargetClear(tgt2, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(tgt2);
    C2D_DrawImageAt(img1, 0, 0, 0.5f, NULL, 2.0f, 2.0f);
}

/* Copy the current picture into frame[] (used for save-state thumbnails). */
static void grab_frame(void)
{
    if (!vidPtr) return;
    for (int y = 0; y < GB_H; y++)
        memcpy(&frame[y * GB_W], (const u8 *)vidPtr + y * vidPitch, GB_W * 2);
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch)
{
    (void)w; (void)h;
    if (!data) return; /* duplicate frame */
    vidPtr = data;
    vidPitch = pitch;
    frameNew = true;
}

/* ---------------------------------------------------------------- audio */

#define AUD_NBUF 8
#define AUD_MAXF 2048   /* cc resampler: ~1100 frames per video frame */
static ndspWaveBuf wb[AUD_NBUF];
static s16 *audMem;
static bool audOK, audMute;

static void audio_init(void)
{
    if (R_FAILED(ndspInit())) return; /* needs sdmc:/3ds/dspfirm.cdc */
    audOK = true;
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, 65536.0f); /* updated from the core after a game loads */
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    float mix[12] = { 0 };
    mix[0] = mix[1] = 1.0f;
    ndspChnSetMix(0, mix);
    audMem = linearAlloc(AUD_NBUF * AUD_MAXF * 4);
    memset(audMem, 0, AUD_NBUF * AUD_MAXF * 4);
    memset(wb, 0, sizeof(wb));
    for (int i = 0; i < AUD_NBUF; i++) {
        wb[i].data_pcm16 = audMem + i * AUD_MAXF * 2;
        wb[i].status = NDSP_WBUF_DONE;
    }
}

static int audio_free_buf(int *queued)
{
    int idx = -1;
    *queued = 0;
    for (int i = 0; i < AUD_NBUF; i++) {
        if (wb[i].status == NDSP_WBUF_QUEUED || wb[i].status == NDSP_WBUF_PLAYING) (*queued)++;
        else if (idx < 0) idx = i;
    }
    return idx;
}

static void audio_queue(int idx, const s16 *data, size_t frames)
{
    if (data) memcpy(wb[idx].data_pcm16, data, frames * 4);
    else memset(wb[idx].data_pcm16, 0, frames * 4);
    wb[idx].nsamples = frames;
    DSP_FlushDataCache(wb[idx].data_pcm16, frames * 4);
    ndspChnWaveBufAdd(0, &wb[idx]);
}

static size_t audio_batch_cb(const int16_t *data, size_t frames)
{
    int queued, idx;
    size_t n = frames > AUD_MAXF ? AUD_MAXF : frames;
    if (!audOK || audMute) return frames;
    idx = audio_free_buf(&queued);
    if (idx < 0 || queued >= 6) return frames;   /* too far ahead: drop */
    if (queued == 0) {                           /* (re)start: prime with silence */
        audio_queue(idx, NULL, 1024);   /* ~16 ms of silence as a cushion */
        idx = audio_free_buf(&queued);
        if (idx < 0) return frames;
    }
    /* 3DS refreshes at ~59.83 Hz vs GB 59.73 Hz: trim a few frames
     * when the queue grows so latency stays flat. */
    if (queued >= 3 && n > 16) n -= 2;
    audio_queue(idx, data, n);
    return frames;
}

static void audio_sample_cb(int16_t l, int16_t r) { (void)l; (void)r; }

/* Drop everything queued and mark every buffer reusable. Clearing the
 * channel does not update the buffers' status fields, so without this the
 * buffers would look "queued" forever and sound would stop. */
void emu_audio_reset(void)
{
    if (!audOK) return;
    ndspChnWaveBufClear(0);
    for (int i = 0; i < AUD_NBUF; i++) wb[i].status = NDSP_WBUF_DONE;
}

/* ---------------------------------------------------------------- input */

static u32 heldKeys;

static void input_poll_cb(void) {}

static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)index;
    if (port != 0 || device != RETRO_DEVICE_JOYPAD) return 0;
    switch (id) {
    case RETRO_DEVICE_ID_JOYPAD_A:      return !!(heldKeys & KEY_A);
    case RETRO_DEVICE_ID_JOYPAD_B:      return !!(heldKeys & KEY_B);
    case RETRO_DEVICE_ID_JOYPAD_START:  return !!(heldKeys & KEY_START);
    case RETRO_DEVICE_ID_JOYPAD_SELECT: return !!(heldKeys & KEY_SELECT);
    case RETRO_DEVICE_ID_JOYPAD_UP:     return !!(heldKeys & KEY_UP);
    case RETRO_DEVICE_ID_JOYPAD_DOWN:   return !!(heldKeys & KEY_DOWN);
    case RETRO_DEVICE_ID_JOYPAD_LEFT:   return !!(heldKeys & KEY_LEFT);
    case RETRO_DEVICE_ID_JOYPAD_RIGHT:  return !!(heldKeys & KEY_RIGHT);
    }
    return 0;
}

/* ---------------------------------------------------------- environment */

static bool varsDirty;

static const char *get_var(const char *key)
{
    const PaletteDef *p = &PALETTES[cfg.palette];
    if (!strcmp(key, "gambatte_gb_colorization"))          return p->colorization;
    if (!strcmp(key, "gambatte_gb_internal_palette"))      return p->internal;
    if (!strcmp(key, "gambatte_gbc_color_correction"))     return cfg.colorFix ? "GBC only" : "disabled";
    if (!strcmp(key, "gambatte_gbc_color_correction_mode"))return "accurate";
    if (!strcmp(key, "gambatte_gbc_frontlight_position"))  return "central";
    if (!strcmp(key, "gambatte_dark_filter_level"))        return "0";
    if (!strcmp(key, "gambatte_mix_frames"))               return cfg.ghosting ? "lcd_ghosting_fast" : "disabled";
    /* "cc" (cosine) costs the same whether music plays or not; "sinc"
     * (blipper) gets ~3x more expensive with busy music and drops frames
     * on Old 3DS. */
    if (!strcmp(key, "gambatte_audio_resampler"))          return "cc";
    if (!strcmp(key, "gambatte_gb_hwmode"))                return "Auto";
    if (!strcmp(key, "gambatte_gb_bootloader"))            return "disabled";
    if (!strcmp(key, "gambatte_up_down_allowed"))          return "disabled";
    if (!strcmp(key, "gambatte_rumble_level"))             return "0";
    if (!strcmp(key, "gambatte_turbo_period"))             return "4";
    if (!strcmp(key, "gambatte_gb_link_mode"))             return "Not Connected";
    if (!strcmp(key, "gambatte_show_gb_link_settings"))    return "disabled";
    return NULL;
}

static bool env_cb(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = SYS_DIR;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        v->value = v->key ? get_var(v->key) : NULL;
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = varsDirty;
        varsDirty = false;
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES:
    case RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS:
        return true;
    default:
        return false;
    }
}

/* ------------------------------------------------------------ lifecycle */

static void writer_start(void);
static void writer_stop(void);

static bool loaded;
static Game cur;
static u8 *romData;
static u32 sramHash;
static int sramTimer;

void emu_init(void)
{
    make_tables(yb1, GB_H, xo1, GB_W, 256);
    make_tables(yb2, GB_H * 2, xo2, GB_W * 2, 512);
    init_image(&tex1, &sub1, &img1, 256, GB_W, GB_H, true);
    init_image(&tex2, &sub2, &img2, 512, GB_W * 2, GB_H * 2, true);
    tgt2 = C3D_RenderTargetCreateFromTex(&tex2, GPU_TEXFACE_2D, 0, -1);
    /* tex2 is sampled with linear filtering: keep half a texel inside the
     * 320x288 picture so the edges don't blend with the unused area */
    sub2.left   = 0.5f / 512;
    sub2.right  = (GB_W * 2 - 0.5f) / 512;
    sub2.top    = 1.0f - 0.5f / 512;
    sub2.bottom = 1.0f - (GB_H * 2 - 0.5f) / 512;
    init_image(&texThumb, &subThumb, &imgThumb, 256, GB_W, GB_H, false);
    C3D_TexSetFilter(&tex2, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetFilter(&texThumb, GPU_LINEAR, GPU_LINEAR);
    emu_apply_options();
    audio_init();
    writer_start();

    retro_set_environment(env_cb);
    retro_set_video_refresh(video_cb);
    retro_set_audio_sample(audio_sample_cb);
    retro_set_audio_sample_batch(audio_batch_cb);
    retro_set_input_poll(input_poll_cb);
    retro_set_input_state(input_state_cb);
    retro_init();
}

void emu_exit(void)
{
    if (loaded) emu_unload(cfg.autoResume);
    writer_stop();
    retro_deinit();
    if (audOK) {
        emu_audio_reset();
        ndspExit();
        linearFree(audMem);
    }
    if (tgt2) C3D_RenderTargetDelete(tgt2);
    C3D_TexDelete(&tex1);
    C3D_TexDelete(&tex2);
    C3D_TexDelete(&texThumb);
}

bool emu_audio_ok(void) { return audOK; }
bool emu_loaded(void) { return loaded; }

void emu_apply_options(void)
{
    GPU_TEXTURE_FILTER_PARAM f = cfg.filter == 1 ? GPU_LINEAR : GPU_NEAREST;
    C3D_TexSetFilter(&tex1, f, f);
    varsDirty = true;
    upload_textures(); /* refresh the paused picture in the new mode */
}

static bool read_file(const char *path, u8 **out, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0) { fclose(f); return false; }
    u8 *buf = malloc(n);
    if (!buf || fread(buf, 1, n, f) != (size_t)n) { free(buf); fclose(f); return false; }
    fclose(f);
    *out = buf;
    *size = n;
    return true;
}

static bool write_file(const char *path, const void *data, size_t size)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(data, 1, size, f) == size;
    fclose(f);
    return ok;
}

static u32 hash_mem(u32 h, const u8 *p, size_t n)
{
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

/* ---- SRAM saving ------------------------------------------------------
 * Games keep their save data in cartridge RAM. We write it to the SD card
 *  - right away (synchronously) on exit, HOME, sleep and menu open, and
 *  - in the background while playing, once the data changed and then stayed
 *    the same for a couple of seconds.
 * The background write runs on its own thread so a slow SD write never
 * stalls the game; some games touch SRAM constantly, and the RTC (clock)
 * changes every second, which used to cause a hitch every 2 seconds. */

#define SRAM_MAX (128 * 1024)
static Thread    wThread;
static LightLock wLock;
static LightEvent wEvent;
static volatile bool wQuit, wBusy, wPending;
static u8   wBuf[SRAM_MAX];
static size_t wSize;
static char wPath[300];

static void writer_main(void *arg)
{
    (void)arg;
    for (;;) {
        LightEvent_Wait(&wEvent);
        if (wQuit) break;
        LightLock_Lock(&wLock);
        if (!wPending) { LightLock_Unlock(&wLock); continue; }
        wBusy = true;
        wPending = false;
        static u8 local[SRAM_MAX];
        size_t n = wSize;
        char path[300];
        memcpy(local, wBuf, n);
        snprintf(path, sizeof(path), "%s", wPath);
        LightLock_Unlock(&wLock);
        write_file(path, local, n);
        wBusy = false;
    }
}

static void writer_start(void)
{
    s32 prio = 0x30;
    LightLock_Init(&wLock);
    LightEvent_Init(&wEvent, RESET_ONESHOT);
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    /* lower priority than the main thread: it only runs while the game waits */
    wThread = threadCreate(writer_main, NULL, 16 * 1024, prio + 1, -2, false);
}

static void writer_stop(void)
{
    if (!wThread) return;
    wQuit = true;
    LightEvent_Signal(&wEvent);
    threadJoin(wThread, U64_MAX);
    threadFree(wThread);
    wThread = NULL;
}

/* Wait for any background write to finish (before a synchronous write). */
static void writer_idle(void)
{
    while (wThread && (wPending || wBusy)) svcSleepThread(1000000);
}

static void writer_queue(const char *path, const void *data, size_t n)
{
    if (!wThread || n > SRAM_MAX) { write_file(path, data, n); return; }
    LightLock_Lock(&wLock);
    memcpy(wBuf, data, n);
    wSize = n;
    snprintf(wPath, sizeof(wPath), "%s", path);
    wPending = true;
    LightLock_Unlock(&wLock);
    LightEvent_Signal(&wEvent);
}

static u32 sram_hash(void)   /* save RAM only; the RTC ticks on its own */
{
    return hash_mem(2166136261u, retro_get_memory_data(RETRO_MEMORY_SAVE_RAM),
                    retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
}

static void sram_io(bool save)
{
    static const struct { unsigned id; const char *ext; } kinds[] = {
        { RETRO_MEMORY_SAVE_RAM, "srm" }, { RETRO_MEMORY_RTC, "rtc" } };
    if (save) writer_idle();
    for (int i = 0; i < 2; i++) {
        size_t sz = retro_get_memory_size(kinds[i].id);
        u8 *mem = retro_get_memory_data(kinds[i].id);
        char path[300];
        if (!sz || !mem) continue;
        path_save(&cur, kinds[i].ext, path, sizeof(path));
        if (save) {
            write_file(path, mem, sz);
        } else {
            FILE *f = fopen(path, "rb");
            if (!f) continue;
            fread(mem, 1, sz, f);
            fclose(f);
        }
    }
}

static u32 sramSeen;     /* hash seen at the last check */
static int sramStable;   /* consecutive checks without change */
static int sramDirtyFor; /* checks since the data first differed from the card */

/* Synchronous: SRAM + RTC to the card now (exit, HOME, sleep, menu). */
void emu_flush_sram(void)
{
    if (!loaded) return;
    sram_io(true);
    sramHash = sramSeen = sram_hash();
    sramStable = sramDirtyFor = 0;
}

/* Called about once a second while playing. */
static void sram_autosave(void)
{
    u32 h = sram_hash();
    if (h == sramHash) { sramStable = 0; sramDirtyFor = 0; return; }   /* nothing new */
    sramDirtyFor++;
    if (h != sramSeen) { sramSeen = h; sramStable = 0; }               /* still changing */
    else sramStable++;
    /* write once it settles (2 s), or every 30 s for games that never stop
     * touching their save RAM */
    if (sramStable < 2 && sramDirtyFor < 30) return;
    sramDirtyFor = 0;
    char path[300];
    path_save(&cur, "srm", path, sizeof(path));
    writer_queue(path, retro_get_memory_data(RETRO_MEMORY_SAVE_RAM),
                 retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
    sramHash = h;
    sramStable = 0;
}

bool emu_load(const Game *g)
{
    size_t size;
    if (loaded) emu_unload(cfg.autoResume);
    if (!read_file(g->path, &romData, &size)) return false;
    cur = *g;
    struct retro_game_info info = { g->path, romData, size, NULL };
    varsDirty = false;
    if (!retro_load_game(&info)) {
        free(romData);
        romData = NULL;
        return false;
    }
    loaded = true;
    if (audOK) {
        struct retro_system_av_info av;
        retro_get_system_av_info(&av);
        ndspChnSetRate(0, (float)av.timing.sample_rate);
    }
    sram_io(false);
    sramHash = sramSeen = sram_hash();
    sramStable = 0;
    sramTimer = 0;
    memset(frame, 0, sizeof(frame));
    upload_textures();
    return true;
}

void emu_unload(bool keepResume)
{
    if (!loaded) return;
    if (keepResume) emu_save_state(0);
    sram_io(true);
    retro_unload_game();
    free(romData);
    romData = NULL;
    loaded = false;
    emu_audio_reset();
}

void emu_reset(void)
{
    if (loaded) retro_reset();
}

static u64 ticksCore, ticksTex;

void emu_take_ticks(u64 *core, u64 *tex)
{
    *core = ticksCore; *tex = ticksTex;
    ticksCore = ticksTex = 0;
}

void emu_frame(u32 held, int count, bool ff)
{
    if (!loaded) return;
    heldKeys = held;
    audMute = ff;
    int runs = ff ? count * 4 : count;
    /* catch-up frames only emulate; the picture is uploaded once below */
    u64 t0 = svcGetSystemTick();
    for (int i = 0; i < runs; i++) retro_run();
    u64 t1 = svcGetSystemTick();
    ticksCore += t1 - t0;
    if (frameNew && vidPtr) {
        upload_textures();
        frameNew = false;
        ticksTex += svcGetSystemTick() - t1;
    }
    if ((sramTimer += count) >= 60) {   /* about once a second */
        sramTimer = 0;
        sram_autosave();
    }
}

void emu_draw_top(void)
{
    float w, h;
    switch (cfg.scale) {
    case 0:  w = GB_W; h = GB_H; break;
    case 2:  w = TOP_W; h = SCR_H; break;
    default: h = SCR_H; w = GB_W * SCR_H / (float)GB_H; break; /* 266.67 */
    }
    float x = (int)((TOP_W - w) / 2), y = (int)((SCR_H - h) / 2);
    if (cfg.filter == 2)
        C2D_DrawImageAt(img2, x, y, 0.5f, NULL, w / (GB_W * 2), h / (GB_H * 2));
    else
        C2D_DrawImageAt(img1, x, y, 0.5f, NULL, w / GB_W, h / GB_H);
}

/* ---------------------------------------------------------- save states */

bool emu_save_state(int slot)
{
    char path[300];
    if (!loaded) return false;
    size_t sz = retro_serialize_size();
    if (!sz) return false;
    void *buf = malloc(sz);
    bool ok = buf && retro_serialize(buf, sz);
    if (ok) {
        path_state(&cur, slot, path, sizeof(path));
        ok = write_file(path, buf, sz);
        path_thumb(&cur, slot, path, sizeof(path));
        grab_frame();
        if (ok) write_file(path, frame, sizeof(frame));
    }
    free(buf);
    return ok;
}

bool emu_load_state(int slot)
{
    char path[300];
    u8 *buf;
    size_t sz;
    if (!loaded) return false;
    path_state(&cur, slot, path, sizeof(path));
    if (!read_file(path, &buf, &sz)) return false;
    bool ok = retro_unserialize(buf, sz);
    free(buf);
    if (ok) emu_audio_reset();
    return ok;
}

/* -------------------------------------------------------------- preview */

static bool thumbValid;

bool emu_preview_load(const char *path)
{
    static u16 tmp[GB_W * GB_H];
    FILE *f = path ? fopen(path, "rb") : NULL;
    thumbValid = false;
    if (!f) return false;
    if (fread(tmp, 1, sizeof(tmp), f) == sizeof(tmp)) {
        u16 *d = (u16 *)texThumb.data;
        for (int y = 0; y < GB_H; y++)
            for (int x = 0; x < GB_W; x++) d[yb1[y] + xo1[x]] = tmp[y * GB_W + x];
        C3D_TexFlush(&texThumb);
        thumbValid = true;
    }
    fclose(f);
    return thumbValid;
}

void emu_preview_draw(float x, float y, float scale)
{
    if (thumbValid) C2D_DrawImageAt(imgThumb, x, y, 0.5f, NULL, scale, scale);
}
