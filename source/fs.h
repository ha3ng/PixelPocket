#pragma once
#include <3ds.h>
#include <stdbool.h>

#define APP_DIR    "sdmc:/3ds/PixelPocket"
#define SAVE_DIR   APP_DIR "/saves"
#define STATE_DIR  APP_DIR "/states"
#define SYS_DIR    APP_DIR "/system"
#define ROMS_HINT  "sdmc:/roms/gb"

#define MAX_GAMES  2000
#define MAX_LIST   32

typedef struct {
    char path[256];
    char name[128];   /* file name without extension */
    char title[17];   /* cartridge header title */
    bool color;       /* GBC-enhanced or GBC-only */
    bool fitDone;
    char fit[128];    /* name shortened for the list row */
} Game;

typedef struct {
    int scale;        /* 0 = 1x, 1 = fit height, 2 = full screen */
    int filter;       /* 0 = sharp(nearest), 1 = smooth, 2 = sharp bilinear */
    int palette;      /* index in PALETTES */
    int colorFix;     /* GBC colour correction */
    int ghosting;     /* LCD ghosting */
    int autoResume;   /* save/restore on exit */
    int slot;         /* 1..3 */
    int lastTab;
    int lang;         /* 0 = 한국어, 1 = English, -1 = follow system */
    int btn[4];       /* action for X, Y, L, R during play (ACT_*) */
    int bench;        /* hidden: run N frames of lastPath unthrottled, write bench.txt, exit */
    int showPerf;     /* in-game readout: 0 = off, 1 = FPS, 2 = FPS + emu time */
    char lastPath[256];
} Config;

/* Actions a spare physical button can trigger in game. */
enum { ACT_NONE, ACT_SAVE, ACT_LOAD, ACT_FF_HOLD, ACT_FF_TOGGLE, ACT_MENU,
       ACT_SCALE, ACT_FILTER, ACT_COLOR, ACT_COUNT };

typedef struct { const char *label, *labelEn, *colorization, *internal; } PaletteDef;
extern const PaletteDef PALETTES[];
extern const int PALETTE_COUNT;

extern Config cfg;

/* Pick the UI string for the current language. */
#define TR(ko, en) (cfg.lang == 1 ? (en) : (ko))

void fs_init(void);
int  fs_scan(Game **out);           /* returns count, *out malloc'd */
void cfg_load(void);
void cfg_save(void);

/* Path lists (recent, favourites) */
typedef struct { int n; char p[MAX_LIST][256]; } PathList;
extern PathList recents, favorites;
void list_load(PathList *l, const char *file);
void list_save(PathList *l, const char *file);
void list_push_front(PathList *l, const char *path);
bool list_has(PathList *l, const char *path);
void list_remove(PathList *l, const char *path);
#define RECENT_FILE APP_DIR "/recent.txt"
#define FAV_FILE    APP_DIR "/favorites.txt"

void path_state(const Game *g, int slot, char *out, size_t n);  /* slot 0 = auto */
void path_thumb(const Game *g, int slot, char *out, size_t n);
void path_save(const Game *g, const char *ext, char *out, size_t n);
bool file_exists(const char *p);
