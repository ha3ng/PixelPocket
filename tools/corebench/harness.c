/* Native test harness for the Gambatte core used by Pixel Pocket.
 *
 *   harness hash  <rom> <frames>   one line per frame: hash of the full
 *                                  serialized state + picture + audio
 *   harness bench <rom> <frames>   time per frame (after a warm-up)
 *   harness shot  <rom> <frames> <out.raw>  last frame as raw RGB565 160x144
 *
 * Inputs are scripted (deterministic) so games actually do something.
 * Used to prove that core optimizations change nothing: the hash lines of
 * an optimized build must equal those of the original core exactly. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "libretro.h"

/* Deterministic clock: the core stamps RTC/HuC3 state with time(NULL). */
time_t time(time_t *t) { if (t) *t = 1700000000; return 1700000000; }

/* Hash the serialized state, skipping fields that hold uninitialized or
 * address-like bytes (they differ between builds without meaning anything). */
static void mix(const void *p, size_t n);
static void mix_state(const uint8_t *st, size_t n)
{
    static const char *skip[] = { "dmgpal", "rombank", "schnomk", "schnlct", "huc3ram", NULL };
    size_t p = 0;
    /* find the first label "cc\0" (a header precedes it) */
    while (p + 3 < n && memcmp(st + p, "cc\0", 3)) p++;
    mix(st, p);
    while (p < n) {
        const uint8_t *e = memchr(st + p, 0, n - p);
        if (!e || e - (st + p) > 16) { mix(st + p, n - p); return; }
        size_t lab = (size_t)(e - st), sz = (size_t)e[1] << 16 | (size_t)e[2] << 8 | e[3];
        int noisy = 0;
        for (int i = 0; skip[i]; i++) if (!strcmp((const char *)st + p, skip[i])) noisy = 1;
        mix(st + p, lab + 4 - p);                 /* label + size always */
        if (!noisy) mix(e + 4, sz);
        p = lab + 4 + sz;
    }
}

static uint64_t hv;                       /* running hash for this frame */
static uint64_t hparts[3]; static int part;   /* 0 video, 1 audio, 2 state */
static int hashing = 1;                   /* off in bench mode */
static unsigned frameNo;
static void mix(const void *p, size_t n)
{
    if (!hashing) return;
    const uint8_t *b = p;
    for (size_t i = 0; i < n; i++) {
        hv = (hv ^ b[i]) * 1099511628211ull;
        hparts[part] = (hparts[part] ^ b[i]) * 1099511628211ull;
    }
}
static bool env(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)data = true; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        v->value = !strcmp(v->key, "gambatte_audio_resampler") ? "cc"
                 : !strcmp(v->key, "gambatte_gb_colorization") ? "auto"
                 : !strcmp(v->key, "gambatte_gbc_color_correction") ? "GBC only" : NULL;
        return v->value != NULL; }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)data = false; return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)data = "."; return true;
    default: return false;
    }
}
static const char *shotPath;          /* "shot" mode: dump the last frame */
static void video(const void *d, unsigned w, unsigned h, size_t pitch)
{
    if (!d) { mix("dupe", 4); return; }
    if (shotPath) {
        FILE *o = fopen(shotPath, "wb");
        for (unsigned y = 0; y < h; y++) fwrite((const uint8_t *)d + y * pitch, 1, w * 2, o);
        fclose(o);
    }
    part = 0;
    for (unsigned y = 0; y < h; y++) mix((const uint8_t *)d + y * pitch, w * 2);
}
static void sample(int16_t l, int16_t r) { (void)l; (void)r; }
static size_t batch(const int16_t *d, size_t f) { part = 1; mix(d, f * 4); return f; }
static void poll(void) {}
static int16_t input(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
    if (port || dev != RETRO_DEVICE_JOYPAD) return 0;
    /* deterministic button script: cycle through all buttons in bursts */
    unsigned phase = frameNo / 20;
    return (phase % 8) == id % 8 && (frameNo % 20) < 10;
}
int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: %s hash|bench rom frames\n", argv[0]); return 2; }
    int bench = !strcmp(argv[1], "bench");
    if (bench) hashing = 0;
    if (!strcmp(argv[1], "shot")) shotPath = argc > 4 ? argv[4] : "shot.raw";
    unsigned frames = (unsigned)atoi(argv[3]);
    FILE *f = fopen(argv[2], "rb");
    if (!f) { perror(argv[2]); return 1; }
    static unsigned char rom[8 << 20];
    size_t n = fread(rom, 1, sizeof rom, f);
    fclose(f);
    retro_set_environment(env); retro_set_video_refresh(video);
    retro_set_audio_sample(sample); retro_set_audio_sample_batch(batch);
    retro_set_input_poll(poll); retro_set_input_state(input);
    retro_init();
    struct retro_game_info gi = { argv[2], rom, n, NULL };
    if (!retro_load_game(&gi)) { fprintf(stderr, "load failed\n"); return 1; }
    size_t ssz = retro_serialize_size();
    void *st = malloc(ssz + 4096);
    if (bench) {
        for (frameNo = 0; frameNo < 120; frameNo++) retro_run();
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        for (unsigned i = 0; i < frames; i++, frameNo++) retro_run();
        clock_gettime(CLOCK_MONOTONIC, &b);
        double ms = (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
        printf("%.4f ms/frame  (%u frames, %.1f ms)\n", ms / frames, frames, ms);
    } else {
        for (frameNo = 0; frameNo < frames; frameNo++) {
            hv = 1469598103934665603ull;
            hparts[0] = hparts[1] = hparts[2] = 1469598103934665603ull;
            retro_run();
            size_t s = retro_serialize_size();
            part = 2;
            if (retro_serialize(st, s)) mix_state(st, s);
            if (getenv("STATE_DUMP") && frameNo == (unsigned)atoi(getenv("STATE_DUMP_FRAME") ? getenv("STATE_DUMP_FRAME") : "0")) {
                FILE *o = fopen(getenv("STATE_DUMP"), "wb"); fwrite(st, 1, s, o); fclose(o);
            }
            if (getenv("HASH_PARTS"))
                printf("%u v%016llx a%016llx s%016llx\n", frameNo, (unsigned long long)hparts[0],
                       (unsigned long long)hparts[1], (unsigned long long)hparts[2]);
            else
                printf("%u %016llx\n", frameNo, (unsigned long long)hv);
        }
    }
    return 0;
}
