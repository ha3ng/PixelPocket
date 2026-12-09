/* Pixel Pocket — a clean Game Boy / Game Boy Color player for 3DS. */
#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include "emu.h"
#include "fs.h"
#include "ui.h"

typedef enum { ST_BROWSER, ST_GAME, ST_MENU, ST_SETTINGS } State;

static State state = ST_BROWSER;
static C3D_RenderTarget *top, *bot;
static bool quit;

static u32 kDown, kHeld, kRep;
static touchPosition touch;
static int lastTapX; /* x of the last touch, kept after release */

/* ------------------------------------------------------------- toast */

static char toastMsg[96];
static int toastTimer;

static void toast(const char *msg)
{
    snprintf(toastMsg, sizeof(toastMsg), "%s", msg);
    toastTimer = 120;
}

/* Notice pill centred on cx. The pill stays opaque (overlapping rounded
 * parts would darken unevenly if translucent); only the text fades out. */
static void draw_toast(float cx, float y)
{
    if (toastTimer <= 0) return;
    toastTimer--;
    int a = toastTimer > 20 ? 255 : toastTimer * 12;
    float w = ui_text_width(toastMsg, 0.5f) + 32;
    ui_rrect(cx - w / 2, y, w, 28, 14, RGB(0x0B, 0x0C, 0x10));
    ui_text(cx, y + 6, 0.5f, RGBA(0xEE, 0xF0, 0xF4, a), AL_CENTER, toastMsg);
}

/* --------------------------------------------------------- list view */

typedef struct {
    int n, sel;
    float scroll, target;
    float y, h;
    int rowH;
    bool touching, dragged;
    float ty0, scroll0, lastTy;
} ListView;

static float lv_max(ListView *lv)
{
    float m = lv->n * lv->rowH - lv->h;
    return m > 0 ? m : 0;
}

static void lv_reveal(ListView *lv)
{
    float top = lv->sel * lv->rowH, bottom = top + lv->rowH;
    if (top < lv->target) lv->target = top;
    if (bottom > lv->target + lv->h) lv->target = bottom - lv->h;
    if (lv->target < 0) lv->target = 0;
    if (lv->target > lv_max(lv)) lv->target = lv_max(lv);
}

/* Returns the index that was tapped, or -1. */
static int lv_input(ListView *lv)
{
    int tapped = -1;
    if (lv->n == 0) return -1;
    if (kRep & KEY_UP)    { lv->sel = lv->sel > 0 ? lv->sel - 1 : lv->n - 1; lv_reveal(lv); }
    if (kRep & KEY_DOWN)  { lv->sel = lv->sel < lv->n - 1 ? lv->sel + 1 : 0; lv_reveal(lv); }

    if ((kDown & KEY_TOUCH) && touch.py >= lv->y && touch.py < lv->y + lv->h) {
        lv->touching = true;
        lv->dragged = false;
        lv->ty0 = lv->lastTy = touch.py;
        lv->scroll0 = lv->scroll;
    }
    if (lv->touching) {
        if (kHeld & KEY_TOUCH) {
            lv->lastTy = touch.py;
            float dy = touch.py - lv->ty0;
            if (dy > 6 || dy < -6) lv->dragged = true;
            if (lv->dragged) {
                lv->scroll = lv->scroll0 - dy;
                if (lv->scroll < 0) lv->scroll = 0;
                if (lv->scroll > lv_max(lv)) lv->scroll = lv_max(lv);
                lv->target = lv->scroll;
            }
        } else {
            lv->touching = false;
            if (!lv->dragged) {
                int idx = (int)((lv->lastTy - lv->y + lv->scroll) / lv->rowH);
                if (idx >= 0 && idx < lv->n) tapped = idx;
            }
        }
    }
    if (!lv->touching) lv->scroll += (lv->target - lv->scroll) * 0.35f;
    return tapped;
}

static float lv_row_y(ListView *lv, int i) { return lv->y + i * lv->rowH - lv->scroll; }

static void lv_scrollbar(ListView *lv, float x)
{
    float total = lv->n * lv->rowH;
    if (total <= lv->h) return;
    float bh = lv->h * lv->h / total;
    if (bh < 16) bh = 16;
    float by = lv->y + (lv->h - bh) * (lv->scroll / lv_max(lv));
    ui_rrect(x, by, 3, bh, 1.5f, C_DIM);
}

/* ----------------------------------------------------------- browser */

static Game *games;
static int nGames;
static int tab;
static int view[MAX_GAMES];
static ListView blv = { .y = 44, .h = 164, .rowH = 41 };
static const char *TAB_NAMES[2][3] = { { "전체", "최근", "즐겨찾기" }, { "All", "Recent", "Favorites" } };

typedef struct {
    int idx;          /* games[] index the info belongs to */
    int wait;
    bool hasResume, hasSave, slot[4], thumb;
    char fitName[128];
} SelInfo;
static SelInfo info = { .idx = -1 };

static int find_game(const char *path)
{
    for (int i = 0; i < nGames; i++)
        if (!strcmp(games[i].path, path)) return i;
    return -1;
}

static Game *sel_game(void)
{
    if (blv.n == 0) return NULL;
    return &games[view[blv.sel]];
}

static void rebuild_view(const char *keepPath)
{
    int n = 0;
    if (tab == 0) {
        for (int i = 0; i < nGames; i++) view[n++] = i;
    } else if (tab == 1) {
        for (int i = 0; i < recents.n; i++) {
            int g = find_game(recents.p[i]);
            if (g >= 0) view[n++] = g;
        }
    } else {
        for (int i = 0; i < nGames; i++)
            if (list_has(&favorites, games[i].path)) view[n++] = i;
    }
    blv.n = n;
    blv.sel = 0;
    if (keepPath)
        for (int i = 0; i < n; i++)
            if (!strcmp(games[view[i]].path, keepPath)) { blv.sel = i; break; }
    blv.scroll = blv.target = 0;
    lv_reveal(&blv);
    blv.scroll = blv.target;
    info.idx = -1;
}

static void refresh_info(void)
{
    Game *g = sel_game();
    char p[300];
    if (!g) { info.idx = -1; return; }
    int idx = view[blv.sel];
    if (info.idx != idx) {
        info.idx = idx;
        info.wait = 6; /* load after the selection settles */
        info.thumb = false;
        ui_fit(g->name, info.fitName, sizeof(info.fitName), 0.62f, 172);
        emu_preview_load(NULL);
        return;
    }
    if (info.wait > 0 && --info.wait == 0) {
        path_state(g, 0, p, sizeof(p)); info.hasResume = file_exists(p);
        for (int s = 1; s <= 3; s++) { path_state(g, s, p, sizeof(p)); info.slot[s] = file_exists(p); }
        path_save(g, "srm", p, sizeof(p)); info.hasSave = file_exists(p);
        int ts = info.hasResume ? 0 : (info.slot[cfg.slot] ? cfg.slot : -1);
        if (ts >= 0) { path_thumb(g, ts, p, sizeof(p)); info.thumb = emu_preview_load(p); }
    }
}

static void launch(Game *g)
{
    char p[300];
    if (!emu_load(g)) { toast(TR("롬을 불러올 수 없습니다", "Couldn't load the ROM")); return; }
    list_push_front(&recents, g->path);
    list_save(&recents, RECENT_FILE);
    snprintf(cfg.lastPath, sizeof(cfg.lastPath), "%s", g->path);
    cfg_save();
    state = ST_GAME;
    path_state(g, 0, p, sizeof(p));
    if (cfg.autoResume && file_exists(p) && emu_load_state(0)) toast(TR("이어서 플레이합니다", "Resuming where you left off"));
}

static void open_settings(void);

static void browser_update(void)
{
    if (kDown & KEY_START) { quit = true; return; }
    int oldTab = tab;
    if (kDown & KEY_L) tab = (tab + 2) % 3;
    if (kDown & KEY_R) tab = (tab + 1) % 3;
    if ((kDown & KEY_TOUCH) && touch.py < 38) {
        if (touch.px >= 270) { open_settings(); return; }  /* settings button */
        int t = (touch.px - 10) / 84;
        if (t >= 0 && t < 3) tab = t;
    }
    if (tab != oldTab) {
        Game *g = sel_game();
        rebuild_view(g ? g->path : NULL);
        cfg.lastTab = tab;
    }
    if (kDown & KEY_X) { open_settings(); return; }

    if (blv.n && (kRep & (KEY_LEFT | KEY_RIGHT))) {
        int page = (int)(blv.h / blv.rowH);
        blv.sel += (kRep & KEY_LEFT) ? -page : page;
        if (blv.sel < 0) blv.sel = 0;
        if (blv.sel >= blv.n) blv.sel = blv.n - 1;
        lv_reveal(&blv);
    }
    int prevSel = blv.sel;
    int tapped = lv_input(&blv);
    Game *g = sel_game();
    if (tapped >= 0) {
        if (tapped == prevSel) launch(g);
        else blv.sel = tapped;
        return;
    }
    if (!g) return;
    if (kDown & KEY_A) { launch(g); return; }
    if (kDown & KEY_Y) {
        if (list_has(&favorites, g->path)) { list_remove(&favorites, g->path); toast(TR("즐겨찾기에서 뺐습니다", "Removed from favorites")); }
        else { list_push_front(&favorites, g->path); toast(TR("즐겨찾기에 추가했습니다", "Added to favorites")); }
        list_save(&favorites, FAV_FILE);
        if (tab == 2) rebuild_view(g->path);
    }
}

static void draw_status_bar(void)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    u8 batt = 5, charging = 0;
    PTMU_GetBatteryLevel(&batt);
    PTMU_GetBatteryChargeState(&charging);
    ui_textf(TOP_W - 52, 12, 0.5f, C_SUB, AL_RIGHT, "%02d:%02d", tm->tm_hour, tm->tm_min);
    /* battery */
    float bx = TOP_W - 44, by = 15;
    ui_rrect(bx, by, 26, 13, 3, C_DIM);
    ui_rect(bx + 26, by + 4, 2, 5, C_DIM);
    ui_rrect(bx + 2, by + 2, 22, 9, 2, C_BG);
    int lvl = batt > 5 ? 5 : batt;
    u32 bc = charging ? C_GOOD : (lvl <= 1 ? RGB(0xF0, 0x60, 0x60) : C_TEXT);
    if (lvl > 0) ui_rect(bx + 3, by + 3, 20.0f * lvl / 5, 7, bc);
}

static void draw_cart_placeholder(float x, float y, float w, float h, bool color)
{
    u32 body = color ? RGB(0x4A, 0x37, 0x6E) : RGB(0x3E, 0x4A, 0x22);
    u32 label = color ? C_GBC : C_GB;
    ui_rrect(x, y, w, h, 10, body);
    ui_rrect(x + 22, y + 22, w - 44, h - 58, 6, label);
    ui_text(x + w / 2, y + 22 + (h - 58) / 2 - 18, 1.1f, RGBA(0, 0, 0, 120), AL_CENTER, color ? "GBC" : "GB");
    for (int i = 0; i < 5; i++) ui_rect(x + 30 + i * 22, y + h - 22, 12, 10, RGBA(0, 0, 0, 60));
}

static void browser_draw_top(void)
{
    ui_vgrad(0, 0, TOP_W, SCR_H, C_BG2, C_BG);
    ui_text(20, 10, 0.62f, C_TEXT, AL_LEFT, "Pixel Pocket");
    ui_textf(20 + ui_text_width("Pixel Pocket", 0.62f) + 10, 14, 0.45f, C_DIM, AL_LEFT, TR("v%s  ·  %d개의 게임", "v%s  ·  %d games"), APP_VERSION, nGames);
    draw_status_bar();

    Game *g = sel_game();
    if (!g) {
        ui_text(TOP_W / 2, 92, 0.7f, C_TEXT, AL_CENTER, nGames ? TR("게임을 골라주세요", "Pick a game") : TR("게임이 없습니다", "No games found"));
        if (!nGames) {
            ui_text(TOP_W / 2, 124, 0.48f, C_SUB, AL_CENTER, TR("SD 카드의 /roms/gb 폴더에", "Put .gb / .gbc files in"));
            ui_text(TOP_W / 2, 144, 0.48f, C_SUB, AL_CENTER, TR(".gb / .gbc 파일을 넣어주세요", "/roms/gb on your SD card"));
        }
        return;
    }

    /* preview card */
    float cx = 18, cy = 44;
    ui_rrect(cx, cy, 176, 160, 10, C_CARD);
    if (info.idx == view[blv.sel] && info.thumb) {
        ui_rect(cx + 8, cy + 8, 160, 144, RGB(0, 0, 0));
        emu_preview_draw(cx + 8, cy + 8, 1.0f);
    } else {
        draw_cart_placeholder(cx + 8, cy + 8, 160, 144, g->color);
    }

    /* details */
    float dx = 210, dy = 50;
    ui_text(dx, dy, 0.62f, C_TEXT, AL_LEFT, info.idx == view[blv.sel] ? info.fitName : g->name);
    ui_badge(dx, dy + 28, g->color);
    if (g->title[0]) ui_text(dx + (g->color ? 42 : 34), dy + 27, 0.42f, C_DIM, AL_LEFT, g->title);
    if (list_has(&favorites, g->path)) ui_text(TOP_W - 22, dy + 26, 0.5f, C_STAR, AL_RIGHT, "★");

    float ly = dy + 56;
    bool ready = info.idx == view[blv.sel] && info.wait == 0;
    ui_rect(dx, ly - 6, 172, 1, C_LINE);
    if (ready) {
        ui_circle(dx + 5, ly + 8, 4, info.hasResume ? C_GOOD : C_DIM);
        ui_text(dx + 16, ly, 0.46f, info.hasResume ? C_TEXT : C_DIM, AL_LEFT,
                info.hasResume ? TR("이어하기 가능", "Resume available") : TR("처음부터 시작", "Starts from the beginning"));
        ui_circle(dx + 5, ly + 30, 4, info.hasSave ? C_GOOD : C_DIM);
        ui_text(dx + 16, ly + 22, 0.46f, info.hasSave ? C_TEXT : C_DIM, AL_LEFT,
                info.hasSave ? TR("게임 세이브 있음", "Has save data") : TR("게임 세이브 없음", "No save data"));
        ui_text(dx, ly + 48, 0.46f, C_SUB, AL_LEFT, TR("상태 저장", "States"));
        for (int s = 1; s <= 3; s++) {
            float sx = dx + 72 + (s - 1) * 30;
            ui_rrect(sx, ly + 47, 24, 18, 5, info.slot[s] ? C_ACCENT_DK : C_BG2);
            ui_textf(sx + 12, ly + 48, 0.45f, info.slot[s] ? C_TEXT : C_DIM, AL_CENTER, "%d", s);
        }
    }

    /* play pill */
    ui_rrect(dx, 176, 172, 30, 15, C_ACCENT);
    ui_text(dx + 86, 182, 0.52f, RGB(0x10, 0x12, 0x20), AL_CENTER, TR(G_A " 플레이", G_A " Play"));

    if (!emu_audio_ok())
        ui_text(TOP_W / 2, 220, 0.4f, RGB(0xF0, 0xA0, 0x60), AL_CENTER,
                TR("소리 꺼짐: sdmc:/3ds/dspfirm.cdc 가 필요합니다 (DSP1 실행)", "Sound off: needs sdmc:/3ds/dspfirm.cdc (run DSP1)"));
}

static void browser_draw_bottom(void)
{
    ui_rect(0, 0, BOT_W, SCR_H, C_BG);

    /* rows */
    for (int i = 0; i < blv.n; i++) {
        float y = lv_row_y(&blv, i);
        if (y + blv.rowH < blv.y || y > blv.y + blv.h) continue;
        Game *g = &games[view[i]];
        if (!g->fitDone) {
            ui_fit(g->name, g->fit, sizeof(g->fit), 0.52f, 214);
            g->fitDone = true;
        }
        bool s = i == blv.sel;
        if (s) ui_rrect(8, y + 2, BOT_W - 16, blv.rowH - 4, 9, C_CARD_HI);
        if (s) ui_rrect(8, y + 10, 4, blv.rowH - 20, 2, C_ACCENT);
        ui_text(20, y + 5, 0.52f, s ? C_TEXT : RGB(0xC9, 0xCE, 0xD8), AL_LEFT, g->fit);
        ui_text(20, y + 22, 0.38f, C_DIM, AL_LEFT, g->title[0] ? g->title : " ");
        ui_badge(BOT_W - 18 - (g->color ? 34 : 26), y + 13, g->color);
        if (list_has(&favorites, g->path))
            ui_text(BOT_W - 62, y + 11, 0.45f, C_STAR, AL_RIGHT, "★");
    }
    if (blv.n == 0) {
        const char *m = tab == 1 ? TR("최근 플레이한 게임이 없습니다", "No recently played games")
                      : tab == 2 ? TR(G_Y " 버튼으로 즐겨찾기를 추가하세요", "Press " G_Y " to add favorites")
                                 : TR("SD 카드의 /roms/gb 에 롬을 넣어주세요", "Put ROMs in /roms/gb on your SD card");
        ui_text(BOT_W / 2, 116, 0.48f, C_SUB, AL_CENTER, m);
    }
    lv_scrollbar(&blv, BOT_W - 5);

    /* header (drawn over the list so rows clip cleanly) */
    ui_rect(0, 0, BOT_W, blv.y, C_BG);
    ui_rrect(10, 8, 252, 28, 14, C_CARD);
    ui_rrect(10 + tab * 84, 8, 84, 28, 14, C_ACCENT);
    /* settings button: three bars, no font glyph needed */
    ui_circle(292, 22, 14, (kHeld & KEY_TOUCH) && touch.px >= 270 && touch.py < 38 ? C_CARD_HI : C_CARD);
    for (int i = 0; i < 3; i++) ui_rrect(284, 16 + i * 5, 16, 2, 1, C_SUB);
    for (int t = 0; t < 3; t++)
        ui_text(52 + t * 84, 13, 0.5f, t == tab ? RGB(0x10, 0x12, 0x20) : C_SUB, AL_CENTER, TAB_NAMES[cfg.lang == 1][t]);

    /* footer */
    ui_rect(0, blv.y + blv.h, BOT_W, SCR_H - blv.y - blv.h, C_BG);
    ui_rect(0, blv.y + blv.h, BOT_W, 1, C_LINE);
    ui_text(BOT_W / 2, 216, 0.42f, C_DIM, AL_CENTER,
            TR(G_A " 플레이   " G_Y " 즐겨찾기   " G_X " 설정   " G_L G_R " 탭   START 종료",
               G_A " Play  " G_Y " Fav  " G_X " Settings  " G_L G_R " Tabs  START Exit"));
    draw_toast(BOT_W / 2, 168);
}

/* -------------------------------------------------------- menu model */

enum {
    M_RESUME, M_SAVE, M_LOAD, M_SLOT, M_SCALE, M_FILTER, M_PALETTE, M_COLORFIX,
    M_GHOST, M_AUTORESUME, M_BTN_X, M_BTN_Y, M_BTN_L, M_BTN_R, M_PERF, M_LANG, M_RESET, M_QUIT, M_RESCAN, M_BACK, M_COUNT
};

static const char *M_LABEL[2][M_COUNT] = { {
    "계속하기", "상태 저장", "상태 불러오기", "저장 슬롯", "화면 크기", "화면 필터",
    "GB 팔레트", "GBC 색 보정", "LCD 잔상 효과", "자동 이어하기", G_X " 버튼", G_Y " 버튼", G_L " 버튼", G_R " 버튼", "FPS 표시", "언어 / Language", "게임 재시작", "게임 종료",
    "게임 목록 새로고침", "돌아가기",
}, {
    "Resume", "Save State", "Load State", "Save Slot", "Screen Size", "Screen Filter",
    "GB Palette", "GBC Color Fix", "LCD Ghosting", "Auto Resume", G_X " Button", G_Y " Button", G_L " Button", G_R " Button", "Show FPS", "Language / 언어", "Restart Game", "Quit Game",
    "Rescan Games", "Back",
} };
static const char *SCALE_NAMES[2][3]  = { { "원본 (1배)", "화면 맞춤", "전체 화면" }, { "Original (1x)", "Fit", "Full Screen" } };
static const char *FILTER_NAMES[2][3] = { { "선명하게", "부드럽게", "샤프 바이리니어" }, { "Sharp", "Smooth", "Sharp Bilinear" } };

static const int GAME_MENU[] = { M_RESUME, M_SAVE, M_LOAD, M_SLOT, M_SCALE, M_FILTER, M_PALETTE,
                                 M_COLORFIX, M_GHOST, M_AUTORESUME, M_BTN_X, M_BTN_Y, M_BTN_L, M_BTN_R,
                                 M_PERF, M_RESET, M_QUIT };
static const int SETTINGS_MENU[] = { M_SCALE, M_FILTER, M_PALETTE, M_COLORFIX, M_GHOST,
                                     M_AUTORESUME, M_BTN_X, M_BTN_Y, M_BTN_L, M_BTN_R,
                                     M_PERF, M_LANG, M_RESCAN, M_BACK };
static const int *menuItems;
static ListView mlv = { .y = 44, .h = 164, .rowH = 33 };
static bool menuConfirmReset;

static const char *ACT_NAMES[2][ACT_COUNT] = {
    { "없음", "빠른 저장", "불러오기", "빨리 감기 (누르는 동안)", "빨리 감기 켜기/끄기", "메뉴",
      "화면 크기 바꾸기", "필터 바꾸기", "팔레트 / 색 보정" },
    { "None", "Quick Save", "Load State", "Fast Forward (hold)", "Fast Forward (toggle)", "Menu",
      "Cycle Screen Size", "Cycle Filter", "Palette / Color Fix" },
};
static const char *ACT_SHORT[2][ACT_COUNT] = {
    { "", "저장", "불러오기", "빨리 감기", "빨리 감기", "메뉴", "화면 크기", "필터", "색" },
    { "", "Save", "Load", "Fast fwd", "Fast fwd", "Menu", "Size", "Filter", "Color" },
};
static const u32  BTN_KEYS[4]   = { KEY_X, KEY_Y, KEY_L, KEY_R };
static const char *BTN_GLYPH[4] = { G_X, G_Y, G_L, G_R };

/* Physical keys currently assigned to an action */
static u32 keys_for(int act)
{
    u32 k = 0;
    for (int i = 0; i < 4; i++)
        if (cfg.btn[i] == act) k |= BTN_KEYS[i];
    return k;
}
static u32 menu_keys(void) { return keys_for(ACT_MENU); }
static bool ff_held(void) { return (kHeld & keys_for(ACT_FF_HOLD)) != 0; }

/* Glyphs of the buttons bound to act, e.g. "Ⓡ" (empty if none). */
static const char *glyphs_for(int act, char *buf, size_t n)
{
    buf[0] = 0;
    for (int i = 0; i < 4; i++)
        if (cfg.btn[i] == act) strncat(buf, BTN_GLYPH[i], n - strlen(buf) - 1);
    return buf;
}

static bool is_option(int id) { return id >= M_SLOT && id <= M_LANG; }

static const char *option_value(int id, char *buf, size_t n)
{
    switch (id) {
    case M_SLOT:       snprintf(buf, n, "%d", cfg.slot); break;
    case M_SCALE:      return SCALE_NAMES[cfg.lang == 1][cfg.scale];
    case M_FILTER:     return FILTER_NAMES[cfg.lang == 1][cfg.filter];
    case M_PALETTE:    return TR(PALETTES[cfg.palette].label, PALETTES[cfg.palette].labelEn);
    case M_COLORFIX:   return cfg.colorFix ? TR("켬", "On") : TR("끔", "Off");
    case M_GHOST:      return cfg.ghosting ? TR("켬", "On") : TR("끔", "Off");
    case M_AUTORESUME: return cfg.autoResume ? TR("켬", "On") : TR("끔", "Off");
    case M_PERF:       return cfg.showPerf == 2 ? TR("FPS + 상세", "FPS + details")
                            : cfg.showPerf == 1 ? "FPS" : TR("끔", "Off");
    case M_LANG:       return cfg.lang == 1 ? "English" : "한국어";
    case M_BTN_X: case M_BTN_Y: case M_BTN_L: case M_BTN_R:
        return ACT_NAMES[cfg.lang == 1][cfg.btn[id - M_BTN_X]];
    default: buf[0] = 0;
    }
    return buf;
}

static int wrap(int v, int n) { return (v % n + n) % n; }

static void option_change(int id, int d)
{
    switch (id) {
    case M_SLOT:       cfg.slot = wrap(cfg.slot - 1 + d, 3) + 1; break;
    case M_SCALE:      cfg.scale = wrap(cfg.scale + d, 3); break;
    case M_FILTER:     cfg.filter = wrap(cfg.filter + d, 3); break;
    case M_PALETTE:    cfg.palette = wrap(cfg.palette + d, PALETTE_COUNT); break;
    case M_COLORFIX:   cfg.colorFix = !cfg.colorFix; break;
    case M_GHOST:      cfg.ghosting = !cfg.ghosting; break;
    case M_AUTORESUME: cfg.autoResume = !cfg.autoResume; break;
    case M_PERF:       cfg.showPerf = wrap(cfg.showPerf + d, 3); break;
    case M_LANG:       cfg.lang = cfg.lang == 1 ? 0 : 1; break;
    case M_BTN_X: case M_BTN_Y: case M_BTN_L: case M_BTN_R:
        cfg.btn[id - M_BTN_X] = wrap(cfg.btn[id - M_BTN_X] + d, ACT_COUNT); break;
    }
    emu_apply_options();
    cfg_save();
}

static void open_menu(void)
{
    state = ST_MENU;
    menuItems = GAME_MENU;
    mlv.n = sizeof(GAME_MENU) / sizeof(int);
    mlv.sel = 0;
    mlv.scroll = mlv.target = 0;
    menuConfirmReset = false;
    emu_flush_sram();
}

static void open_settings(void)
{
    state = ST_SETTINGS;
    menuItems = SETTINGS_MENU;
    mlv.n = sizeof(SETTINGS_MENU) / sizeof(int);
    mlv.sel = 0;
    mlv.scroll = mlv.target = 0;
}

static void quit_game(void)
{
    Game *g;
    emu_unload(cfg.autoResume);
    state = ST_BROWSER;
    g = sel_game();
    if (tab == 1) rebuild_view(cfg.lastPath);
    else if (!g || strcmp(g->path, cfg.lastPath)) rebuild_view(cfg.lastPath);
    info.idx = -1;
}

static void rescan(void)
{
    Game *g = sel_game();
    char keep[256] = "";
    if (g) snprintf(keep, sizeof(keep), "%s", g->path);
    free(games);
    nGames = fs_scan(&games);
    rebuild_view(keep);
    char m[64];
    snprintf(m, sizeof(m), TR("게임 %d개를 찾았습니다", "Found %d games"), nGames);
    toast(m);
}

static void menu_activate(int id)
{
    char m[64];
    switch (id) {
    case M_RESUME: state = ST_GAME; break;
    case M_SAVE:
        snprintf(m, sizeof(m), emu_save_state(cfg.slot) ? TR("슬롯 %d에 저장했습니다", "Saved to slot %d") : TR("저장 실패 (슬롯 %d)", "Save failed (slot %d)"), cfg.slot);
        toast(m);
        state = ST_GAME;
        break;
    case M_LOAD:
        snprintf(m, sizeof(m), emu_load_state(cfg.slot) ? TR("슬롯 %d을 불러왔습니다", "Loaded slot %d") : TR("슬롯 %d이 비어 있습니다", "Slot %d is empty"), cfg.slot);
        toast(m);
        state = ST_GAME;
        break;
    case M_RESET:
        if (!menuConfirmReset) { menuConfirmReset = true; toast(TR("한 번 더 누르면 재시작합니다", "Press again to restart")); break; }
        emu_reset();
        toast(TR("게임을 재시작했습니다", "Game restarted"));
        state = ST_GAME;
        break;
    case M_QUIT: quit_game(); break;
    case M_RESCAN: rescan(); break;
    case M_BACK: state = ST_BROWSER; break;
    default:
        if (is_option(id)) option_change(id, +1);
    }
}

static void menu_update(void)
{
    if (kDown & KEY_B) {
        state = state == ST_MENU ? ST_GAME : ST_BROWSER;
        return;
    }
    if (state == ST_MENU && (kDown & (menu_keys() | KEY_ZL))) { state = ST_GAME; return; }
    int prev = mlv.sel;
    int tapped = lv_input(&mlv);
    if (mlv.sel != prev) menuConfirmReset = false;
    int id = menuItems[mlv.sel];
    if (tapped >= 0) {
        mlv.sel = tapped;
        id = menuItems[tapped];
        if (is_option(id)) {
            /* tapping the ◀ arrow goes backwards, anywhere else forwards */
            char buf[32];
            float vw = ui_text_width(option_value(id, buf, sizeof(buf)), 0.48f);
            float ax = BOT_W - 44 - vw;
            option_change(id, (lastTapX > ax - 30 && lastTapX < ax + 6) ? -1 : +1);
        } else {
            menu_activate(id);
        }
        return;
    }
    if (is_option(id)) {
        if (kRep & KEY_LEFT) option_change(id, -1);
        if (kRep & KEY_RIGHT) option_change(id, +1);
    }
    if (kDown & KEY_A) menu_activate(id);
}

static void menu_draw_bottom(void)
{
    char vb[32];
    ui_rect(0, 0, BOT_W, SCR_H, C_BG);
    for (int i = 0; i < mlv.n; i++) {
        float y = lv_row_y(&mlv, i);
        if (y + mlv.rowH < mlv.y || y > mlv.y + mlv.h) continue;
        int id = menuItems[i];
        bool s = i == mlv.sel;
        if (s) ui_rrect(8, y + 2, BOT_W - 16, mlv.rowH - 4, 8, C_CARD_HI);
        if (s) ui_rrect(8, y + 9, 4, mlv.rowH - 18, 2, C_ACCENT);
        u32 lc = (id == M_QUIT) ? RGB(0xF0, 0x80, 0x80) : (s ? C_TEXT : RGB(0xC9, 0xCE, 0xD8));
        const char *label = M_LABEL[cfg.lang == 1][id];
        if (id == M_SAVE || id == M_LOAD) {
            snprintf(vb, sizeof(vb), TR("%s  ·  슬롯 %d", "%s  ·  Slot %d"), label, cfg.slot);
            label = vb;
        }
        if (id == M_RESET && menuConfirmReset) label = TR("재시작할까요? 한 번 더 누르세요", "Restart? Press again to confirm");
        ui_text(22, y + 8, 0.5f, lc, AL_LEFT, label);
        if (is_option(id)) {
            char buf[32];
            const char *v = option_value(id, buf, sizeof(buf));
            ui_text(BOT_W - 36, y + 8, 0.48f, s ? C_ACCENT : C_SUB, AL_RIGHT, v);
            if (s) {
                float vw = ui_text_width(v, 0.48f);
                ui_text(BOT_W - 44 - vw, y + 8, 0.45f, C_DIM, AL_RIGHT, "◀");
                ui_text(BOT_W - 22, y + 8, 0.45f, C_DIM, AL_RIGHT, "▶");
            }
        }
    }
    lv_scrollbar(&mlv, BOT_W - 5);

    ui_rect(0, 0, BOT_W, mlv.y, C_BG);
    ui_text(20, 12, 0.6f, C_TEXT, AL_LEFT, state == ST_MENU ? TR("일시정지", "Paused") : TR("설정", "Settings"));
    if (state == ST_MENU) ui_text(BOT_W - 18, 16, 0.42f, C_DIM, AL_RIGHT, TR(G_B " 게임으로", G_B " Back to game"));
    else ui_text(BOT_W - 18, 16, 0.42f, C_DIM, AL_RIGHT, TR(G_B " 돌아가기", G_B " Back"));
    ui_rect(0, mlv.y + mlv.h, BOT_W, SCR_H - mlv.y - mlv.h, C_BG);
    ui_rect(0, mlv.y + mlv.h, BOT_W, 1, C_LINE);
    ui_text(BOT_W / 2, 216, 0.42f, C_DIM, AL_CENTER, TR(G_DPAD " 선택   " G_A " 실행 / 변경   ◀▶ 값 바꾸기", G_DPAD " Select   " G_A " OK / Change   ◀▶ Adjust"));
    draw_toast(BOT_W / 2, 168);
}

/* -------------------------------------------------------------- game */

static bool ffToggle;
static int pressedBtn = -1;

typedef struct { float x, y, w, h; } Rect;
enum { B_SAVE, B_LOAD, B_FF, B_MENU, B_SCALE, B_FILTER, B_COLOR, B_COUNT };
static const Rect GBTN[B_COUNT] = {
    { 12, 36, 144, 46 }, { 164, 36, 144, 46 },          /* save, load   */
    { 12, 88, 144, 46 }, { 164, 88, 144, 46 },          /* ff, menu     */
    { 12, 158, 92, 48 }, { 114, 158, 92, 48 }, { 216, 158, 92, 48 }, /* display chips */
};
static const char *SCALE_SHORT[2][3]  = { { "원본 1배", "화면 맞춤", "전체 화면" }, { "1x", "Fit", "Full" } };
static const char *FILTER_SHORT[2][3] = { { "선명", "부드럽게", "샤프 바이리니어" }, { "Sharp", "Smooth", "Sharp Bilinear" } };

static bool in_rect(const Rect *r, int x, int y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

static Game *cur_game(void)
{
    int i = find_game(cfg.lastPath);
    return i >= 0 ? &games[i] : NULL;
}

static void game_action(int act)
{
    char m[64];
    Game *g = cur_game();
    switch (act) {
    case ACT_SAVE:
        snprintf(m, sizeof(m), emu_save_state(cfg.slot) ? TR("슬롯 %d에 저장했습니다", "Saved to slot %d") : TR("저장 실패 (슬롯 %d)", "Save failed (slot %d)"), cfg.slot);
        toast(m);
        break;
    case ACT_LOAD:
        snprintf(m, sizeof(m), emu_load_state(cfg.slot) ? TR("슬롯 %d을 불러왔습니다", "Loaded slot %d") : TR("슬롯 %d이 비어 있습니다", "Slot %d is empty"), cfg.slot);
        toast(m);
        break;
    case ACT_FF_TOGGLE: ffToggle = !ffToggle; break;
    case ACT_MENU:      open_menu(); break;
    case ACT_SCALE:     option_change(M_SCALE, +1); break;
    case ACT_FILTER:    option_change(M_FILTER, +1); break;
    case ACT_COLOR:     option_change(g && g->color ? M_COLORFIX : M_PALETTE, +1); break;
    }
}

static void game_update(void)
{
    if (kDown & KEY_ZL) { open_menu(); return; }
    for (int i = 0; i < 4; i++)
        if ((kDown & BTN_KEYS[i]) && cfg.btn[i] != ACT_FF_HOLD) {
            game_action(cfg.btn[i]);
            if (state != ST_GAME) return;
        }
    if (kDown & KEY_TOUCH) {
        pressedBtn = -1;
        for (int i = 0; i < B_COUNT; i++)
            if (in_rect(&GBTN[i], touch.px, touch.py)) pressedBtn = i;
    }
    if (!(kHeld & KEY_TOUCH) && pressedBtn >= 0) {
        static const int BTN_ACT[B_COUNT] = { ACT_SAVE, ACT_LOAD, ACT_FF_TOGGLE, ACT_MENU,
                                              ACT_SCALE, ACT_FILTER, ACT_COLOR };
        int b = pressedBtn;
        pressedBtn = -1;
        game_action(BTN_ACT[b]);
    }
}

static void game_button(int i, const char *title, const char *sub, bool active)
{
    const Rect *r = &GBTN[i];
    u32 bg = active ? C_ACCENT : (pressedBtn == i ? C_CARD_HI : C_CARD);
    ui_rrect(r->x, r->y, r->w, r->h, 12, bg);
    ui_text(r->x + r->w / 2, r->y + 6, 0.55f, active ? RGB(0x10, 0x12, 0x20) : C_TEXT, AL_CENTER, title);
    ui_text(r->x + r->w / 2, r->y + 26, 0.42f, active ? RGB(0x20, 0x24, 0x40) : C_DIM, AL_CENTER, sub);
}

/* Small display chip: caption on top, current value (accent) below. */
static void game_chip(int i, const char *caption, const char *value)
{
    const Rect *r = &GBTN[i];
    char fit[64];
    ui_rrect(r->x, r->y, r->w, r->h, 12, pressedBtn == i ? C_CARD_HI : C_CARD);
    ui_text(r->x + r->w / 2, r->y + 7, 0.4f, C_DIM, AL_CENTER, caption);
    ui_fit(value, fit, sizeof(fit), 0.46f, r->w - 10);
    ui_text(r->x + r->w / 2, r->y + 26, 0.46f, C_ACCENT, AL_CENTER, fit);
}

static void game_draw_bottom(bool ff)
{
    char s[32];
    ui_rect(0, 0, BOT_W, SCR_H, C_BG);
    Game *g = cur_game();
    if (g) {
        if (!g->fitDone) { ui_fit(g->name, g->fit, sizeof(g->fit), 0.52f, 214); g->fitDone = true; }
        ui_text(16, 10, 0.52f, C_TEXT, AL_LEFT, g->fit);
        ui_badge(BOT_W - 16 - (g->color ? 34 : 26), 12, g->color);
    }
    char gl[32], sub[64];
    snprintf(s, sizeof(s), TR("슬롯 %d", "Slot %d"), cfg.slot);
    snprintf(sub, sizeof(sub), "%s  %s", s, glyphs_for(ACT_SAVE, gl, sizeof(gl)));
    game_button(B_SAVE, TR("빠른 저장", "Quick Save"), sub, false);
    snprintf(sub, sizeof(sub), "%s  %s", s, glyphs_for(ACT_LOAD, gl, sizeof(gl)));
    game_button(B_LOAD, TR("불러오기", "Load"), sub, false);
    if (ff) snprintf(sub, sizeof(sub), "%s", TR("켜짐", "On"));
    else if (glyphs_for(ACT_FF_HOLD, gl, sizeof(gl))[0])
        snprintf(sub, sizeof(sub), TR("%s 누르는 동안", "Hold %s"), gl);
    else snprintf(sub, sizeof(sub), "%s", TR("탭해서 켜기", "Tap to turn on"));
    game_button(B_FF, TR("빨리 감기", "Fast Forward"), sub, ff);
    game_button(B_MENU, TR("메뉴", "Menu"), glyphs_for(ACT_MENU, gl, sizeof(gl))[0] ? gl : "ZL", false);

    ui_text(14, 141, 0.38f, C_DIM, AL_LEFT, TR("화면 · 탭하면 바로 바뀝니다", "Display · tap to change"));
    game_chip(B_SCALE, TR("화면 크기", "Screen Size"), SCALE_SHORT[cfg.lang == 1][cfg.scale]);
    game_chip(B_FILTER, TR("필터", "Filter"), FILTER_SHORT[cfg.lang == 1][cfg.filter]);
    if (g && g->color) game_chip(B_COLOR, TR("GBC 색 보정", "GBC Color Fix"), cfg.colorFix ? TR("켬", "On") : TR("끔", "Off"));
    else game_chip(B_COLOR, TR("팔레트", "Palette"), TR(PALETTES[cfg.palette].label, PALETTES[cfg.palette].labelEn));

    /* footer: current physical-button assignments */
    char foot[160] = "";
    for (int i = 0; i < 4; i++) {
        if (cfg.btn[i] == ACT_NONE) continue;
        size_t l = strlen(foot);
        snprintf(foot + l, sizeof(foot) - l, "%s%s %s", l ? "   " : "", BTN_GLYPH[i], ACT_SHORT[cfg.lang == 1][cfg.btn[i]]);
    }
    if (!foot[0]) snprintf(foot, sizeof(foot), "%s", TR("버튼 할당은 메뉴에서", "Assign buttons in the menu"));
    ui_text(BOT_W / 2, 216, 0.4f, C_DIM, AL_CENTER, foot);
}

/* ------------------------------------------------------------- pacing */

/* Game time follows the real clock, not the display. If a display frame
 * runs long (emulation + drawing > 16.7 ms) the next one emulates two game
 * frames to catch up, so game and music speed stay at 100% while only the
 * picture skips a frame. */
#define GB_FPS (4194304.0 / 70224.0)   /* 59.7275 */
static State prevState = ST_BROWSER;
static bool paceReset = true;          /* also set after HOME / sleep */
static u64 paceLast;
static double paceCredit;

static int pace_frames(bool reset)
{
    u64 now = svcGetSystemTick();
    if (reset) {
        paceLast = now;
        paceCredit = 1.5;   /* the .5 keeps vsync jitter from flipping 0/2 */
    }
    paceCredit += (double)(now - paceLast) * GB_FPS / SYSCLOCK_ARM11;
    paceLast = now;
    if (paceCredit > 4.5) paceCredit = 1.5;   /* long stall: don't fast-run to catch up */
    int n = (int)paceCredit;
    if (n > 3) n = 3;                         /* at most 3 game frames per display frame */
    paceCredit -= n;
    return n;
}

/* -------------------------------------------------------- performance */

static u32 lastBotSig;
static int perfFrames, perfFps, perfGameFrames, perfSpeed;
static u64 perfEmuTicks, perfEmuAvg, perfLastMs;
static u64 perfCore, perfTex, perfBusy, perfCoreAvg, perfTexAvg, perfUiAvg;

static void perf_add_emu(u64 ticks, int games) { perfEmuTicks += ticks; perfGameFrames += games; }

static void perf_tick(void)
{
    u64 now = osGetTime();
    perfFrames++;
    if (now - perfLastMs >= 1000) {
        perfFps = perfFrames;
        perfSpeed = (int)(perfGameFrames * 100 / GB_FPS + 0.5);
        perfGameFrames = 0;
        perfEmuAvg = perfFrames ? perfEmuTicks / perfFrames : 0;
        perfCoreAvg = perfFrames ? perfCore / perfFrames : 0;
        perfTexAvg = perfFrames ? perfTex / perfFrames : 0;
        perfUiAvg = perfFrames && perfBusy > perfCore + perfTex ? (perfBusy - perfCore - perfTex) / perfFrames : 0;
        perfCore = perfTex = perfBusy = 0;
        perfFrames = 0;
        perfEmuTicks = 0;
        perfLastMs = now;
    }
}

static void perf_draw(void)
{
    char s[64];
    /* emulation time per frame; 16.7 ms is the whole budget at 60 fps */
    /* fps = screen updates; % = game speed (100% = real Game Boy speed) */
#define MS(t) ((double)(t) * 1000.0 / SYSCLOCK_ARM11)
    if (cfg.showPerf == 2)   /* per display frame: core / texture / everything else */
        snprintf(s, sizeof(s), "%d fps  ·  %d%%  ·  core %.1f  tex %.1f  ui %.1f ms",
                 perfFps, perfSpeed, MS(perfCoreAvg), MS(perfTexAvg), MS(perfUiAvg));
#undef MS
    else
        snprintf(s, sizeof(s), "%d fps  ·  %d%%", perfFps, perfSpeed);
    float w = ui_text_width(s, 0.42f) + 16;
    ui_rect(6, 6, w, 20, RGBA(0, 0, 0, 160)); /* plain rect: overlapping rounded parts would darken unevenly */
    ui_text(14, 8, 0.42f, perfSpeed >= 98 ? C_TEXT : RGB(0xF0, 0xA0, 0x60), AL_LEFT, s);
}

/* Everything the in-game bottom screen depends on. */
static u32 bottom_signature(bool ff)
{
    u32 h = 2166136261u;
#define MIX(v) h = (h ^ (u32)(v)) * 16777619u
    MIX(state); MIX(pressedBtn + 1); MIX(ff); MIX(cfg.slot); MIX(cfg.scale);
    MIX(cfg.filter); MIX(cfg.palette); MIX(cfg.colorFix); MIX(cfg.lang);
    for (int i = 0; i < 4; i++) MIX(cfg.btn[i]);
#undef MIX
    return h | 1; /* never 0, which means "force redraw" */
}

/* -------------------------------------------------------------- main */

static aptHookCookie hookCookie;

static void apt_hook(APT_HookType hook, void *param)
{
    (void)param;
    switch (hook) {
    case APTHOOK_ONSUSPEND: /* HOME menu */
    case APTHOOK_ONSLEEP:   /* lid closed */
        emu_flush_sram();
        /* keep a resume point in case the battery runs out while asleep */
        if (emu_loaded() && cfg.autoResume) emu_save_state(0);
        break;
    case APTHOOK_ONRESTORE:
    case APTHOOK_ONWAKEUP:
        emu_audio_reset();  /* start sound cleanly instead of stale buffers */
        paceReset = true;   /* don't try to catch up on the time spent away */
        break;
    default:
        break;
    }
}


/* Startup trace: each step is appended and flushed, so if the app ever
 * hangs on boot, sdmc:/3ds/PixelPocket/boot.log shows the last step reached. */
static FILE *bootLog;
static void boot_step(const char *step)
{
    if (!bootLog) return;
    fprintf(bootLog, "%s\n", step);
    fflush(bootLog);
}

int main(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(APP_DIR, 0777);
    bootLog = fopen(APP_DIR "/boot.log", "w");
    boot_step("start v" APP_VERSION);
    osSetSpeedupEnable(true);
    boot_step("speedup");
    gfxInitDefault();
    boot_step("gfx");
    cfguInit();
    ptmuInit();
    boot_step("cfgu+ptmu");
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(8192);
    C2D_Prepare();
    top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    boot_step("citro2d");

    ui_init();
    boot_step("font");
    fs_init();
    cfg_load();
    boot_step("config");
    if (cfg.lang < 0) {
        u8 sys = CFG_LANGUAGE_EN;
        CFGU_GetSystemLanguage(&sys);
        cfg.lang = sys == CFG_LANGUAGE_KO ? 0 : 1;
    }
    list_load(&recents, RECENT_FILE);
    list_load(&favorites, FAV_FILE);
    emu_init();
    boot_step("emu");
    nGames = fs_scan(&games);
    boot_step("scan");
    tab = cfg.lastTab;
    rebuild_view(cfg.lastPath[0] ? cfg.lastPath : NULL);
    if (blv.n == 0 && tab != 0) { tab = 0; rebuild_view(NULL); }
    hidSetRepeatParameters(16, 4);
    aptHook(&hookCookie, apt_hook, NULL);
    boot_step("loop");

    /* Hidden benchmark mode (config key "bench=N", not written back by the
     * app): emulate N frames of the last game as fast as possible and write
     * the average CPU time per frame to bench.txt. Used to compare core
     * optimisations on ARM. */
    if (cfg.bench > 0) {
        int gi = find_game(cfg.lastPath);
        FILE *bf = fopen(APP_DIR "/bench.txt", "w");
        if (gi >= 0 && bf && emu_load(&games[gi])) {
            u64 core, tex, total = 0;
            for (int i = 0; i < 120; i++) emu_frame(0, 1, false);     /* warm-up */
            emu_take_ticks(&core, &tex);
            u64 t0 = svcGetSystemTick();
            for (int i = 0; i < cfg.bench; i++) emu_frame(0, 1, false);
            total = svcGetSystemTick() - t0;
            emu_take_ticks(&core, &tex);
            fprintf(bf, "frames=%d core_ms=%.4f tex_ms=%.4f total_ms=%.4f\n", cfg.bench,
                    (double)core * 1000.0 / SYSCLOCK_ARM11 / cfg.bench,
                    (double)tex * 1000.0 / SYSCLOCK_ARM11 / cfg.bench,
                    (double)total * 1000.0 / SYSCLOCK_ARM11 / cfg.bench);
            emu_unload(false);
        } else if (bf) {
            fprintf(bf, "failed to load %s\n", cfg.lastPath);
        }
        if (bf) fclose(bf);
        quit = true;
    }

    while (!quit && aptMainLoop()) {
        hidScanInput();
        kDown = hidKeysDown();
        kHeld = hidKeysHeld();
        kRep  = hidKeysDownRepeat();
        hidTouchRead(&touch);
        if (kHeld & KEY_TOUCH) lastTapX = touch.px;

        switch (state) {
        case ST_BROWSER:  browser_update(); break;
        case ST_GAME:     game_update(); break;
        case ST_MENU:
        case ST_SETTINGS: menu_update(); break;
        }
        if (state == ST_BROWSER) refresh_info();

        bool ff = state == ST_GAME && (ffToggle || ff_held());

        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        u64 busyStart = svcGetSystemTick();   /* after the vsync wait */
        ui_begin_frame();
        if (state == ST_GAME) {
            int n = pace_frames(prevState != ST_GAME || paceReset);
            paceReset = false;
            u64 t0 = svcGetSystemTick();
            emu_frame(kHeld, n, ff);
            perf_add_emu(svcGetSystemTick() - t0, ff ? n * 4 : n);
#ifdef PP_SLOW_TEST
            svcSleepThread(12000000);   /* test only: pretend drawing is slow */
#endif
        }
        prevState = state;
        perf_tick();

        if (state == ST_GAME || state == ST_MENU) emu_gpu_prescale();
        C2D_TargetClear(top, C_BG);
        C2D_SceneBegin(top);
        if (state == ST_GAME || state == ST_MENU) {
            C2D_TargetClear(top, RGB(0, 0, 0));
            emu_draw_top();
            if (state == ST_MENU) {
                ui_rect(0, 0, TOP_W, SCR_H, RGBA(0, 0, 0, 150));
                ui_rrect(TOP_W / 2 - 70, SCR_H / 2 - 20, 140, 40, 20, RGBA(0x23, 0x27, 0x30, 235));
                ui_text(TOP_W / 2, SCR_H / 2 - 11, 0.6f, C_TEXT, AL_CENTER, TR("일시정지", "Paused"));
            } else if (ff) {
                ui_rrect(TOP_W - 52, 8, 44, 20, 10, RGBA(0, 0, 0, 140));
                ui_text(TOP_W - 30, 10, 0.45f, C_TEXT, AL_CENTER, "▶▶");
            }
            if (state == ST_GAME && cfg.showPerf) perf_draw();
            /* in-game notices go on the top screen, which is redrawn every
             * frame anyway, so they don't force a bottom-screen redraw */
            if (state == ST_GAME) draw_toast(TOP_W / 2, SCR_H - 36);
        } else {
            browser_draw_top();
        }

        /* During play the bottom screen only changes on input, notices or
         * setting changes; skipping unchanged redraws leaves the CPU to the
         * emulator (matters on Old 3DS). The previous image stays on screen. */
        bool drawBot = true;
        if (state == ST_GAME) {
            u32 sig = bottom_signature(ff);
            drawBot = sig != lastBotSig || (kHeld & KEY_TOUCH);
            lastBotSig = sig;
        } else {
            lastBotSig = 0;
        }
        if (drawBot) {
        C2D_TargetClear(bot, C_BG);
        C2D_SceneBegin(bot);
        switch (state) {
        case ST_BROWSER:  browser_draw_bottom(); break;
        case ST_GAME:     game_draw_bottom(ff); break;
        case ST_MENU:
        case ST_SETTINGS: menu_draw_bottom(); break;
        }
        }
        C3D_FrameEnd(0);
        if (state == ST_GAME) {
            u64 c, t;
            emu_take_ticks(&c, &t);
            perfCore += c; perfTex += t;
            perfBusy += svcGetSystemTick() - busyStart;
        }
        if (bootLog) { boot_step("first frame"); fclose(bootLog); bootLog = NULL; }
    }

    aptUnhook(&hookCookie);
    cfg_save();
    emu_exit();
    free(games);
    ui_exit();
    C2D_Fini();
    C3D_Fini();
    ptmuExit();
    cfguExit();
    gfxExit();
    return 0;
}
