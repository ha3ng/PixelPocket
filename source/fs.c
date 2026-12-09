#include "fs.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

Config cfg = { .scale = 1, .filter = 2, .palette = 0, .colorFix = 1, .ghosting = 0,
               .autoResume = 1, .slot = 1, .lastTab = 0, .lang = -1,
               .btn = { ACT_NONE, ACT_NONE, ACT_MENU, ACT_FF_HOLD } };
PathList recents, favorites;

const PaletteDef PALETTES[] = {
    { "자동 (GBC 색상)", "Auto (GBC colors)", "auto",     "GB - DMG" },
    { "클래식 녹색", "Classic Green",     "internal", "GB - DMG" },
    { "포켓 흑백", "Pocket Gray",       "internal", "GB - Pocket" },
    { "라이트 청록", "Light Teal",     "internal", "GB - Light" },
    { "회색조", "Grayscale",          "internal", "GBC - Grayscale" },
    { "갈색", "Brown",            "internal", "GBC - Brown" },
    { "파랑", "Blue",            "internal", "GBC - Blue" },
    { "초록", "Green",            "internal", "GBC - Green" },
    { "반전", "Inverted",            "internal", "GBC - Inverted" },
    { "SGB 1A", "SGB 1A",          "internal", "SGB - 1A" },
};
const int PALETTE_COUNT = sizeof(PALETTES) / sizeof(PALETTES[0]);

static const char *ROM_DIRS[] = {
    "sdmc:/roms/gb", "sdmc:/roms/gbc", "sdmc:/roms/GB", "sdmc:/roms/GBC",
    "sdmc:/gb", "sdmc:/gbc", APP_DIR "/roms",
};

bool file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

void fs_init(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(APP_DIR, 0777);
    mkdir(SAVE_DIR, 0777);
    mkdir(STATE_DIR, 0777);
    mkdir(SYS_DIR, 0777);
    mkdir(APP_DIR "/roms", 0777);
}

static bool has_rom_ext(const char *n)
{
    const char *e = strrchr(n, '.');
    return e && (!strcasecmp(e, ".gb") || !strcasecmp(e, ".gbc") || !strcasecmp(e, ".dmg"));
}

static void read_header(Game *g)
{
    FILE *f = fopen(g->path, "rb");
    unsigned char h[16 + 1];
    g->title[0] = 0;
    g->color = false;
    if (!f) return;
    if (fseek(f, 0x134, SEEK_SET) == 0 && fread(h, 1, 16, f) == 16) {
        int i;
        g->color = (h[0x143 - 0x134] & 0x80) != 0;
        for (i = 0; i < 16; i++) {
            unsigned char c = h[i];
            if (i >= 11 && g->color) break; /* CGB titles are 11-15 chars */
            if (c == 0) break;
            g->title[i] = (c >= 0x20 && c < 0x7F) ? c : ' ';
        }
        g->title[i] = 0;
    }
    if (!g->color) {
        const char *e = strrchr(g->path, '.');
        if (e && !strcasecmp(e, ".gbc")) g->color = true;
    }
    fclose(f);
}

static int cmp_game(const void *a, const void *b)
{
    return strcasecmp(((const Game *)a)->name, ((const Game *)b)->name);
}

int fs_scan(Game **out)
{
    int cap = 64, n = 0;
    Game *list = malloc(sizeof(Game) * cap);
    for (unsigned d = 0; d < sizeof(ROM_DIRS) / sizeof(ROM_DIRS[0]); d++) {
        DIR *dir = opendir(ROM_DIRS[d]);
        struct dirent *ent;
        if (!dir) continue;
        while ((ent = readdir(dir)) && n < MAX_GAMES) {
            if (ent->d_name[0] == '.' || !has_rom_ext(ent->d_name)) continue;
            char full[256];
            snprintf(full, sizeof(full), "%s/%s", ROM_DIRS[d], ent->d_name);
            bool dup = false;
            for (int i = 0; i < n && !dup; i++)
                dup = !strcasecmp(list[i].path, full);
            if (dup) continue; /* case-insensitive FAT: roms/gb == roms/GB */
            if (n == cap) {
                cap *= 2;
                list = realloc(list, sizeof(Game) * cap);
            }
            Game *g = &list[n++];
            memset(g, 0, sizeof(*g));
            snprintf(g->path, sizeof(g->path), "%s", full);
            snprintf(g->name, sizeof(g->name), "%s", ent->d_name);
            char *e = strrchr(g->name, '.');
            if (e) *e = 0;
            read_header(g);
        }
        closedir(dir);
    }
    qsort(list, n, sizeof(Game), cmp_game);
    *out = list;
    return n;
}

/* ---------- config ---------- */

#define CFG_FILE APP_DIR "/config.ini"

void cfg_load(void)
{
    FILE *f = fopen(CFG_FILE, "r");
    char line[300];
    if (!f) return;
    while (fgets(line, sizeof(line), f)) {
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *v = eq + 1;
        v[strcspn(v, "\r\n")] = 0;
        int iv = atoi(v);
        if (!strcmp(line, "scale")) cfg.scale = iv % 3;
        else if (!strcmp(line, "filter")) cfg.filter = iv % 3;
        else if (!strcmp(line, "palette")) cfg.palette = (iv >= 0 && iv < PALETTE_COUNT) ? iv : 0;
        else if (!strcmp(line, "colorFix")) cfg.colorFix = !!iv;
        else if (!strcmp(line, "ghosting")) cfg.ghosting = !!iv;
        else if (!strcmp(line, "autoResume")) cfg.autoResume = !!iv;
        else if (!strcmp(line, "slot")) cfg.slot = (iv >= 1 && iv <= 3) ? iv : 1;
        else if (!strcmp(line, "lastTab")) cfg.lastTab = iv % 3;
        else if (!strcmp(line, "lang")) cfg.lang = iv == 1 ? 1 : 0;
        else if (!strcmp(line, "bench")) cfg.bench = iv > 0 ? iv : 0;
        else if (!strcmp(line, "showPerf")) cfg.showPerf = (iv >= 0 && iv <= 2) ? iv : 0;
        else if (!strncmp(line, "btn", 3) && line[3] >= '0' && line[3] <= '3' && !line[4])
            cfg.btn[line[3] - '0'] = (iv >= 0 && iv < ACT_COUNT) ? iv : ACT_NONE;
        else if (!strcmp(line, "lastPath")) snprintf(cfg.lastPath, sizeof(cfg.lastPath), "%s", v);
    }
    fclose(f);
}

void cfg_save(void)
{
    FILE *f = fopen(CFG_FILE, "w");
    if (!f) return;
    fprintf(f, "scale=%d\nfilter=%d\npalette=%d\ncolorFix=%d\nghosting=%d\nautoResume=%d\nslot=%d\nlastTab=%d\nlang=%d\nshowPerf=%d\nbtn0=%d\nbtn1=%d\nbtn2=%d\nbtn3=%d\nlastPath=%s\n",
            cfg.scale, cfg.filter, cfg.palette, cfg.colorFix, cfg.ghosting, cfg.autoResume,
            cfg.slot, cfg.lastTab, cfg.lang, cfg.showPerf,
            cfg.btn[0], cfg.btn[1], cfg.btn[2], cfg.btn[3], cfg.lastPath);
    fclose(f);
}

/* ---------- path lists ---------- */

void list_load(PathList *l, const char *file)
{
    FILE *f = fopen(file, "r");
    l->n = 0;
    if (!f) return;
    while (l->n < MAX_LIST && fgets(l->p[l->n], 256, f)) {
        l->p[l->n][strcspn(l->p[l->n], "\r\n")] = 0;
        if (l->p[l->n][0]) l->n++;
    }
    fclose(f);
}

void list_save(PathList *l, const char *file)
{
    FILE *f = fopen(file, "w");
    if (!f) return;
    for (int i = 0; i < l->n; i++) fprintf(f, "%s\n", l->p[i]);
    fclose(f);
}

bool list_has(PathList *l, const char *path)
{
    for (int i = 0; i < l->n; i++)
        if (!strcmp(l->p[i], path)) return true;
    return false;
}

void list_remove(PathList *l, const char *path)
{
    for (int i = 0; i < l->n; i++) {
        if (strcmp(l->p[i], path)) continue;
        memmove(l->p[i], l->p[i + 1], (size_t)(l->n - i - 1) * 256);
        l->n--;
        return;
    }
}

void list_push_front(PathList *l, const char *path)
{
    list_remove(l, path);
    if (l->n == MAX_LIST) l->n--;
    memmove(l->p[1], l->p[0], (size_t)l->n * 256);
    snprintf(l->p[0], 256, "%s", path);
    l->n++;
}

/* ---------- per-game paths ---------- */

void path_state(const Game *g, int slot, char *out, size_t n)
{
    if (slot == 0) snprintf(out, n, STATE_DIR "/%s.auto", g->name);
    else snprintf(out, n, STATE_DIR "/%s.st%d", g->name, slot);
}

void path_thumb(const Game *g, int slot, char *out, size_t n)
{
    if (slot == 0) snprintf(out, n, STATE_DIR "/%s.auto.thm", g->name);
    else snprintf(out, n, STATE_DIR "/%s.st%d.thm", g->name, slot);
}

void path_save(const Game *g, const char *ext, char *out, size_t n)
{
    snprintf(out, n, SAVE_DIR "/%s.%s", g->name, ext);
}
