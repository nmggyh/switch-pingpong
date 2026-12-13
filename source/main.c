/*
 * 乒乓球计分板 — Nintendo Switch homebrew (libnx)
 *
 * 中文/英文 · 矢量字形 · 7 段数码管比分 · 代码合成音效 · 中文语音播报 · HD 震动
 *
 * 规则：11 / 21 分制，净胜 2 分；每 2 分换发（平分后每 1 分换发）
 *       单打 / 双打（A→X→B→Y 轮转）；每局换边，决胜局 5 分换边
 *
 * 换边后的按键：分数永远记在「选手身份」上，换边只改显示映射；
 *   A 加给「当前显示在左边」的一方 —— 屏幕与球台对齐，所见即所按。
 *   设置里可改成「跟选手」（A 永远加给开赛时的左方）。
 *
 * 手柄：padConfigureInput(8, ...) + padInitializeAny()，拔出手柄、
 *   单只 Joy-Con、Pro 手柄都能直接接管，不用重启程序。
 */

#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "gfx.h"
#include "game.h"
#include "audio.h"
#include "i18n.h"
#include "data.h"

#define W 1280
#define H 720

/* ------------------------------------------------------------------ */
/*  设置                                                               */
/* ------------------------------------------------------------------ */

typedef struct {
    int mode, bestOf, target;
    int handi[2];
    int nameIdx[4];
    int theme, palette, lang;
    int voiceMode;      /* 0 每分  1 关键分  2 关 */
    int confirm;        /* 0 关  1 双击确认 */
    int swapFollow;     /* 0 跟屏幕  1 跟选手 */
    int burnin;
} Settings;

typedef struct { u32 bg, panel, panel2, text, muted, p1, p2, serve, shadow; } Theme;

static const char *ROSTER[] = {
    "左方", "右方", "张三", "李四", "王五", "赵六", "陈七", "周八", "吴九", "郑十"
};
#define ROSTER_N ((int)(sizeof(ROSTER) / sizeof(ROSTER[0])))

static Settings S;
static Theme TH;
static Game G;

enum { SCR_SETUP = 0, SCR_PLAY, SCR_STATS };

static int g_screen = SCR_SETUP;
static int g_frame = 0;

/* 计时 / 提示 */
static u64 g_swap_at = 0;
static u64 g_break_at = 0;
static int g_tick_sec = 99;
static u64 g_last_point = 0;
static int g_pend_team = -1;
static u64 g_pend_at = 0;
static int g_msg_id = -1;
static int g_saved = 0;

/* 设置页 */
static int g_row = 0, g_row_top = 0;

/* 手柄 */
static PadState g_pad;
static int g_was_conn = 1;

static int g_fb_w = 1280, g_fb_h = 720;

static u64 now_ms(void) { return svcGetSystemTick() / 19200ULL; }

static void settings_defaults(void)
{
    S.mode = MODE_SINGLE;
    S.bestOf = 5;
    S.target = 11;
    S.handi[0] = S.handi[1] = 0;
    S.nameIdx[0] = 0; S.nameIdx[1] = 1; S.nameIdx[2] = 2; S.nameIdx[3] = 3;
    S.theme = 0;
    S.palette = 0;
    S.lang = 0;
    S.voiceMode = 1;
    S.confirm = 0;
    S.swapFollow = 0;
    S.burnin = 1;
}

static void theme_apply(void)
{
    if (S.theme == 0) {
        TH.bg = GFX_RGB(10, 13, 18);
        TH.panel = GFX_RGB(20, 25, 33);
        TH.panel2 = GFX_RGB(36, 44, 57);
        TH.text = GFX_RGB(232, 238, 244);
        TH.muted = GFX_RGB(122, 136, 152);
        TH.shadow = GFX_RGB(0, 0, 0);
    } else {
        TH.bg = GFX_RGB(240, 243, 248);
        TH.panel = GFX_RGB(255, 255, 255);
        TH.panel2 = GFX_RGB(210, 219, 230);
        TH.text = GFX_RGB(22, 28, 38);
        TH.muted = GFX_RGB(110, 122, 138);
        TH.shadow = GFX_RGB(150, 162, 176);
    }

    switch (S.palette) {
    case 1:
        TH.p1 = GFX_RGB(255, 150, 60);
        TH.p2 = GFX_RGB(48, 205, 140);
        break;
    case 2:
        TH.p1 = GFX_RGB(186, 120, 255);
        TH.p2 = GFX_RGB(255, 205, 70);
        break;
    default:
        TH.p1 = GFX_RGB(255, 77, 77);
        TH.p2 = GFX_RGB(52, 211, 255);
        break;
    }
    TH.serve = (S.theme == 0) ? GFX_RGB(255, 214, 64) : GFX_RGB(214, 146, 0);
}

/* ------------------------------------------------------------------ */
/*  震动                                                               */
/* ------------------------------------------------------------------ */

static HidVibrationDeviceHandle g_vib[2];
static HidVibrationValue g_vib_val[2];
static int g_vib_n = 0;
static u64 g_vib_until = 0;

static void vib_init(void)
{
    static const struct { HidNpadIdType id; HidNpadStyleTag style; int n; } cand[] = {
        { HidNpadIdType_Handheld, HidNpadStyleTag_NpadHandheld, 2 },
        { HidNpadIdType_No1,      HidNpadStyleTag_NpadJoyDual,  2 },
        { HidNpadIdType_No1,      HidNpadStyleTag_NpadFullKey,  1 },
        { HidNpadIdType_No2,      HidNpadStyleTag_NpadJoyDual,  2 },
    };

    g_vib_n = 0;
    for (unsigned i = 0; i < sizeof(cand) / sizeof(cand[0]); i++) {
        if (R_SUCCEEDED(hidInitializeVibrationDevices(g_vib, cand[i].n, cand[i].id, cand[i].style))) {
            g_vib_n = cand[i].n;
            return;
        }
    }
}

static void vib_send(float amp)
{
    if (g_vib_n <= 0) return;
    for (int i = 0; i < g_vib_n; i++) {
        g_vib_val[i].amp_low = amp;
        g_vib_val[i].freq_low = 160.0f;
        g_vib_val[i].amp_high = amp * 0.45f;
        g_vib_val[i].freq_high = 320.0f;
    }
    hidSendVibrationValues(g_vib, g_vib_val, g_vib_n);
}

static void vib_pulse(float amp, u64 ms)
{
    if (g_vib_n <= 0) return;
    vib_send(amp);
    g_vib_until = now_ms() + ms;
}

static void vib_tick(void)
{
    if (g_vib_until && now_ms() >= g_vib_until) {
        g_vib_until = 0;
        vib_send(0.0f);
    }
}

/* ------------------------------------------------------------------ */
/*  输入                                                               */
/* ------------------------------------------------------------------ */

/* configure 8 个 player，并把 No1..No8 + Handheld 全挂到同一个 PadState。
   拔出手柄（变成两个单只 Joy-Con）、插回、接 Pro 手柄都能继续读。
   样式集多带上 SystemExt / GC：第三方手柄和某些固件会走这两条。 */
#define PAD_STYLES (HidNpadStyleSet_NpadStandard | \
                    HidNpadStyleTag_NpadSystemExt | \
                    HidNpadStyleTag_NpadGc)

static void input_init(void)
{
    padConfigureInput(8, PAD_STYLES);
    padInitializeAny(&g_pad);
}

/* 上下：-1 上，1 下（首按 320ms 后每 90ms 重复） */
static int nav_dir(PadState *pad)
{
    static u64 next_ms = 0;
    u64 now = now_ms();
    u64 held = padGetButtons(pad);
    HidAnalogStickState st = padGetStickPos(pad, 0);
    int dir = 0;

    if ((held & HidNpadButton_Up) || st.y > 14000) dir = -1;
    else if ((held & HidNpadButton_Down) || st.y < -14000) dir = 1;

    if (!dir) { next_ms = 0; return 0; }
    if (next_ms == 0 || now >= next_ms) {
        next_ms = now + (next_ms ? 90 : 320);
        return dir;
    }
    return 0;
}

static int adj_dir(PadState *pad)
{
    static u64 next_ms = 0;
    u64 now = now_ms();
    u64 held = padGetButtons(pad);
    HidAnalogStickState st = padGetStickPos(pad, 0);
    int dir = 0;

    if ((held & HidNpadButton_Left) || st.x < -14000) dir = -1;
    else if ((held & HidNpadButton_Right) || st.x > 14000) dir = 1;

    if (!dir) { next_ms = 0; return 0; }
    if (next_ms == 0 || now >= next_ms) {
        next_ms = now + (next_ms ? 90 : 320);
        return dir;
    }
    return 0;
}

static void input_recover(void)
{
    static u64 next_try = 0;
    int conn = padIsConnected(&g_pad) ? 1 : 0;

    if (conn != g_was_conn) {
        g_was_conn = conn;
        if (conn) {
            input_init();
            vib_init();
        } else {
            next_try = 0;
        }
    }

    /* 一直没连接：每 2 秒重新登记一次支持的样式和 ID。
       手柄拔出、重新配对、换 Pro 手柄都会在这个循环里自愈，不用重启程序。 */
    if (!conn) {
        u64 now = now_ms();
        if (now >= next_try) {
            next_try = now + 2000;
            input_init();
        }
    }
}

/* ------------------------------------------------------------------ */
/*  小工具                                                             */
/* ------------------------------------------------------------------ */

static const char *disp_name(const Game *g, int team)
{
    if (g->mode == MODE_DOUBLE) return g->name[team * 2];
    return g->name[team];
}

static int team_left(const Game *g)
{
    if (S.swapFollow) return 0;          /* 跟选手：A 永远是身份 0 */
    return game_left_team(g);
}

static int team_right(const Game *g) { return 1 - team_left(g); }

/* 本场实际打出的球数（不含让分、不把「每局开局」算成一球） */
static int total_points(const Game *g)
{
    int t = 0;
    int cur = (g->phase == PH_PLAY || g->phase == PH_SWAP) ? 1 : 0;

    for (int i = 0; i < g->gsCount; i++) t += g->gs[i][0] + g->gs[i][1];
    if (cur) t += g->s[0] + g->s[1];
    t -= (g->gsCount + cur) * (g->handicap[0] + g->handicap[1]);
    return t > 0 ? t : 0;
}

/* ------------------------------------------------------------------ */
/*  绘制：通用件                                                        */
/* ------------------------------------------------------------------ */

static void chip(int x, int y, const char *s, int size, u32 fg, u32 bg)
{
    int padx = 18, pady = 8;
    int w = gfx_text_w(size, s) + padx * 2;
    int h = size + pady * 2;
    gfx_round(x, y, w, h, h / 2, bg);
    gfx_text(x + padx, y + pady - size / 8, size, s, fg);
}

/* 三角形：dir<0 尖端朝左，dir>0 尖端朝右（用竖条拼，缩放后依然锐利） */
static void tri(int x, int y, int w, int h, int dir, u32 c)
{
    for (int i = 0; i < w; i++) {
        int sh = (dir < 0) ? (h * (i + 1)) / w : (h * (w - i)) / w;
        if (sh < 1) sh = 1;
        gfx_rect(x + i, y + (h - sh) / 2, 1, sh, c);
    }
}

static void status_badges(void)
{
    char b[96];
    int x = 40;

    if (audio_stage() != 1) {
        snprintf(b, sizeof(b), "audio 0x%08X st %d", audio_err(), audio_stage());
        gfx_text(x, 690, 16, b, TH.serve);
        x += 300;
    }
    if (!data_sd_ok()) {
        snprintf(b, sizeof(b), T(STR_SD_ERR), data_err());
        gfx_text(x, 690, 16, b, TH.serve);
    }
    if (!padIsConnected(&g_pad)) {
        gfx_text_r(W - 40, 688, 17, T(STR_NO_PAD), TH.serve);
    }
}

static void draw_topbar(const Game *g)
{
    char b[96], g1[48];

    gfx_rect(0, 0, W, 92, TH.panel);
    gfx_rect(0, 92, W, 2, TH.panel2);

    gfx_text(40, 12, 34, T(STR_TITLE), TH.text);
    gfx_rect(40, 74, 116, 5, TH.p1);
    gfx_rect(160, 74, 58, 5, TH.p2);

    snprintf(g1, sizeof(g1), T(STR_GAME_FMT), g->gameNo);
    snprintf(b, sizeof(b), "%s · BO%d", g1, g->bestOf);
    gfx_text_r(W - 40, 14, 22, b, TH.muted);

    snprintf(b, sizeof(b), T(STR_POINTS_FMT), g->target);
    gfx_text_r(W - 40, 48, 22, b, TH.text);
}

/* ------------------------------------------------------------------ */
/*  绘制：比分面板                                                      */
/* ------------------------------------------------------------------ */

static void panel_names(const Game *g, int team, int x, int y, int size)
{
    int srv = game_serving_player(g);
    int srv_team = game_team_of_player(srv);
    int cnt = (g->mode == MODE_DOUBLE) ? 2 : 1;
    int cx = x;

    for (int k = 0; k < cnt; k++) {
        int idx = (g->mode == MODE_DOUBLE) ? team * 2 + k : team;
        int is_srv = (srv_team == team) &&
                     ((g->mode == MODE_DOUBLE) ? (srv % 2 == k) : 1);
        u32 col = is_srv ? TH.serve : ((team == 0) ? TH.p1 : TH.p2);

        const char *nm = g->name[idx];
        gfx_text(cx, y, size, nm, col);
        cx += gfx_text_w(size, nm);

        if (k + 1 < cnt) {
            gfx_text(cx, y, size, " / ", TH.muted);
            cx += gfx_text_w(size, " / ");
        }
    }
}

static void draw_panel(const Game *g, int team, int x, int y, int w, int h, int serving)
{
    u32 accent = (team == 0) ? TH.p1 : TH.p2;
    int in = serving ? 3 : 0;          /* 发球方：整块描一圈高亮边 */

    gfx_round_a(x + 4, y + 6, w, h, 20, TH.shadow, S.theme ? 40 : 90);
    if (serving) gfx_round(x, y, w, h, 23, TH.serve);
    gfx_round(x + in, y + in, w - in * 2, h - in * 2, 20 - in, TH.panel);
    gfx_round(x + in, y + in, w - in * 2, 8, 4, accent);

    panel_names(g, team, x + 28, y + 24, 26);

    /* 发球方右上角挂一个「发球」牌子，扫一眼就知道谁发 */
    if (serving) {
        const char *tag = T(STR_SERVE_TAG);
        int tw = gfx_text_w(18, tag) + 30;
        gfx_round(x + w - tw - 24, y + 18, tw, 34, 17, TH.serve);
        gfx_text(x + w - tw - 24 + 15, y + 24, 18, tag, TH.bg);
    }

    int dw = 116, dh = 192, gap = 24;
    int total = 2 * dw + gap;
    int sx = x + (w - total) / 2;
    int sy = y + 72;

    gfx_7seg(sx, sy, dw, dh, g->s[team] / 10, accent, TH.panel2);
    gfx_7seg(sx + dw + gap, sy, dw, dh, g->s[team] % 10, accent, TH.panel2);

    /* 局点 / 赛点：呼吸脉冲 */
    if (g->phase == PH_PLAY) {
        const char *tag = NULL;
        u32 col = TH.serve;
        if (game_is_match_point(g, team)) tag = T(STR_MATCH_PT);
        else if (game_is_game_point(g, team)) { tag = T(STR_GAME_PT); col = TH.text; }

        if (tag) {
            float ph = (float)(now_ms() % 900) / 900.0f;
            float k = 0.5f + 0.5f * sinf(ph * 6.2831853f);
            int a = 30 + (int)(48.0f * k);
            int cw = gfx_text_w(26, tag) + 40;
            int cx2 = x + w / 2 - cw / 2;
            gfx_round_a(cx2, y + 276, cw, 44, 22, col, a);
            gfx_text_c(x + w / 2, y + 284, 26, tag, col);
        }
    }

    /* 局数圆点 */
    int need = game_games_needed(g);
    for (int k = 0; k < need; k++) {
        int cx3 = x + 30 + k * 24;
        int cy = y + h - 34;
        gfx_round(cx3, cy, 14, 14, 7, (k < g->games[team]) ? accent : TH.panel2);
    }
}

/* 发球条：谁发、发哪边、本轮还剩几个发球，一眼看全 */
static void draw_serve_bar(const Game *g)
{
    int srv, team, pw, px, left, n, i;
    int bar_y = 486, bh = 64, cy;
    char b[128];

    if (g->phase != PH_PLAY) return;

    srv = game_serving_player(g);
    team = game_serving_team(g);
    left = (team == game_left_team(g));
    snprintf(b, sizeof(b), T(STR_SERVE_FMT), g->name[srv]);

    pw = gfx_text_w(26, b) + 220;
    if (pw > 760) pw = 760;
    px = (W - pw) / 2;
    cy = bar_y + bh / 2;

    gfx_round_a(px + 4, bar_y + 8, pw, bh, 32, TH.shadow, 70);
    gfx_round(px, bar_y, pw, bh, 32, TH.serve);
    gfx_round(px + 3, bar_y + 3, pw - 6, bh - 6, 29, TH.panel);

    gfx_text_c(W / 2, bar_y + 18, 26, b, TH.serve);

    /* 箭头指向发球的那一侧 */
    if (left) tri(px + 34, cy - 11, 18, 22, -1, TH.serve);
    else      tri(px + pw - 52, cy - 11, 18, 22, 1, TH.serve);

    /* 本轮还剩几个发球：● 表示还没用掉 */
    n = game_serve_block(g);
    if (n > 2) n = 2;
    if (n < 1) n = 1;
    {
        int left_used = game_serve_left(g);
        int dx = left ? (px + pw - 40 - n * 20) : (px + 40);
        for (i = 0; i < n; i++) {
            u32 c = (i < left_used) ? TH.serve : TH.panel2;
            gfx_round(dx + i * 20, cy - 7, 14, 14, 7, c);
        }
    }
}

/* ------------------------------------------------------------------ */
/*  绘制：结束/换边                                                     */
/* ------------------------------------------------------------------ */

static void draw_game_over(const Game *g)
{
    char b[128];
    int cw = 880, ch = 372;
    int cx = (W - cw) / 2, cy = 168;
    u32 col = (g->gameWinner == 0) ? TH.p1 : TH.p2;
    int remain, bw, fill;

    gfx_rect_a(0, 0, W, H, TH.shadow, S.theme ? 70 : 150);
    gfx_round(cx, cy, cw, ch, 24, TH.panel);
    gfx_round(cx, cy, cw, 8, 4, col);

    snprintf(b, sizeof(b), T(STR_GAME_END), g->gameNo);
    gfx_text_c(W / 2, cy + 38, 50, b, TH.text);

    snprintf(b, sizeof(b), "%s %s", disp_name(g, g->gameWinner), T(STR_TAKES_GAME));
    gfx_text_c(W / 2, cy + 126, 30, b, col);

    snprintf(b, sizeof(b), "%d - %d", g->s[0], g->s[1]);
    gfx_text_c(W / 2, cy + 176, 26, b, TH.muted);

    remain = 60 - (int)((now_ms() - g_break_at) / 1000);
    if (remain < 0) remain = 0;
    if (remain > 60) remain = 60;

    gfx_text_c(W / 2 - 40, cy + 232, 24, T(STR_BREAK), TH.muted);
    snprintf(b, sizeof(b), T(STR_SEC_FMT), remain);
    gfx_text(W / 2 + 60, cy + 232, 24, b, remain <= 10 ? TH.serve : TH.text);

    bw = 480;
    gfx_round(cx + (cw - bw) / 2, cy + 274, bw, 8, 4, TH.panel2);
    fill = bw * (60 - remain) / 60;
    if (fill > 4) gfx_round(cx + (cw - bw) / 2, cy + 274, fill, 8, 4, col);

    if (((g_frame / 30) & 1) == 0)
        gfx_text_c(W / 2, cy + 312, 22, T(STR_PRESS_A), TH.text);
}

static void draw_match_over(const Game *g)
{
    char b[128];
    int cw = 880, ch = 360;
    int cx = (W - cw) / 2, cy = 168;
    u32 col = (g->winner == 0) ? TH.p1 : TH.p2;

    gfx_rect_a(0, 0, W, H, TH.shadow, S.theme ? 70 : 150);
    gfx_round(cx, cy, cw, ch, 24, TH.panel);
    gfx_round(cx, cy, cw, 8, 4, col);

    gfx_text_c(W / 2, cy + 38, 50, T(STR_MATCH_END), TH.text);

    snprintf(b, sizeof(b), "%s %s", disp_name(g, g->winner), T(STR_WINS));
    gfx_text_c(W / 2, cy + 128, 34, b, col);

    snprintf(b, sizeof(b), T(STR_GAMES_FMT), g->games[0], g->games[1]);
    gfx_text_c(W / 2, cy + 190, 24, b, TH.muted);

    if (g_msg_id >= 0)
        gfx_text_c(W / 2, cy + 234, 20, T(g_msg_id),
                   g_msg_id == STR_SAVED ? TH.muted : TH.serve);

    gfx_text_c(W / 2, cy + 294, 22, T(STR_HINT_MATCH), TH.text);
}

static void draw_swap(void)
{
    int cw = 720, ch = 236;
    int cx = (W - cw) / 2, cy = 226;

    gfx_rect_a(0, 0, W, H, TH.shadow, S.theme ? 60 : 130);
    gfx_round(cx, cy, cw, ch, 26, TH.panel);
    gfx_round(cx, cy, cw, 8, 4, TH.serve);

    gfx_text_c(W / 2, cy + 44, 54, T(STR_SWAP), TH.serve);
    gfx_text(W / 2 - 160, cy + 136, 26, T(STR_LEFT), TH.p1);
    gfx_text(W / 2 + 90, cy + 136, 26, T(STR_RIGHT), TH.p2);
    gfx_text_c(W / 2, cy + 136, 30, "< >", TH.muted);
    gfx_text_c(W / 2, cy + 186, 18, "A / B", TH.muted);
}

/* ------------------------------------------------------------------ */
/*  绘制：比赛画面                                                      */
/* ------------------------------------------------------------------ */

static void draw_play(const Game *g)
{
    int srv = game_serving_team(g);
    int playing = (g->phase == PH_PLAY);
    int left = game_left_team(g);

    gfx_clear(TH.bg);
    draw_topbar(g);

    draw_panel(g, left,     40, 106, 580, 370, playing && srv == left);
    draw_panel(g, 1 - left, 660, 106, 580, 370, playing && srv != left);

    draw_serve_bar(g);

    if (g->flip) chip(40, 500, T(STR_SWAPPED), 16, TH.bg, TH.serve);

    gfx_rect(40, 574, W - 80, 2, TH.panel2);
    gfx_text_c(W / 2, 594, 18, T(STR_HINT_PLAY), TH.muted);

    if (S.confirm && g_pend_team >= 0 && now_ms() - g_pend_at < 1500) {
        int lft = team_left(g);
        int x = (g_pend_team == lft) ? 40 : 660;
        chip(x + 300, 110, T(STR_CONFIRM_HINT), 16, TH.bg, TH.serve);
    }

    status_badges();

    if (g->phase == PH_GAME) draw_game_over(g);
    else if (g->phase == PH_MATCH) draw_match_over(g);
    else if (g->phase == PH_SWAP) draw_swap();
}

/* ------------------------------------------------------------------ */
/*  绘制：设置页                                                        */
/* ------------------------------------------------------------------ */

enum {
    R_MODE, R_BESTOF, R_TARGET, R_HANDI_L, R_HANDI_R,
    R_NAME_L, R_NAME_R, R_NAME_L2, R_NAME_R2,
    R_THEME, R_PALETTE, R_LANG, R_VOICE, R_CONFIRM, R_SWAPKEY, R_BURNIN,
    R_START
};

static int rows_build(int *out)
{
    int n = 0;
    out[n++] = R_MODE;
    out[n++] = R_BESTOF;
    out[n++] = R_TARGET;
    out[n++] = R_HANDI_L;
    out[n++] = R_HANDI_R;
    out[n++] = R_NAME_L;
    if (S.mode == MODE_DOUBLE) out[n++] = R_NAME_L2;
    out[n++] = R_NAME_R;
    if (S.mode == MODE_DOUBLE) out[n++] = R_NAME_R2;
    out[n++] = R_THEME;
    out[n++] = R_PALETTE;
    out[n++] = R_LANG;
    out[n++] = R_VOICE;
    out[n++] = R_CONFIRM;
    out[n++] = R_SWAPKEY;
    out[n++] = R_BURNIN;
    out[n++] = R_START;
    return n;
}

static void row_adjust(int row, int dir)
{
    static const int bo[3] = { 3, 5, 7 };
    int *np = NULL;

    switch (row) {
    case R_MODE:
        S.mode = (S.mode == MODE_DOUBLE) ? MODE_SINGLE : MODE_DOUBLE;
        break;
    case R_BESTOF: {
        int i = (S.bestOf == 3) ? 0 : (S.bestOf == 5 ? 1 : 2);
        i = (i + dir + 3) % 3;
        S.bestOf = bo[i];
        break;
    }
    case R_TARGET:
        S.target = (S.target == 11) ? 21 : 11;
        break;
    case R_HANDI_L:
        S.handi[0] = (S.handi[0] + dir + 10) % 10;
        break;
    case R_HANDI_R:
        S.handi[1] = (S.handi[1] + dir + 10) % 10;
        break;
    case R_NAME_L:  np = &S.nameIdx[0]; break;
    case R_NAME_L2: np = &S.nameIdx[1]; break;
    case R_NAME_R:  np = &S.nameIdx[S.mode == MODE_DOUBLE ? 2 : 1]; break;
    case R_NAME_R2: np = &S.nameIdx[3]; break;
    case R_THEME:
        S.theme = S.theme ? 0 : 1;
        break;
    case R_PALETTE:
        S.palette = (S.palette + dir + 3) % 3;
        break;
    case R_LANG:
        S.lang = S.lang ? 0 : 1;
        i18n_set(S.lang);
        break;
    case R_VOICE:
        S.voiceMode = (S.voiceMode + dir + 3) % 3;
        break;
    case R_CONFIRM:
        S.confirm = S.confirm ? 0 : 1;
        break;
    case R_SWAPKEY:
        S.swapFollow = S.swapFollow ? 0 : 1;
        break;
    case R_BURNIN:
        S.burnin = S.burnin ? 0 : 1;
        break;
    default:
        break;
    }

    if (np) {
        *np = (*np + dir + ROSTER_N) % ROSTER_N;
    }
    theme_apply();
}

static void row_label(int row, char *buf, int n)
{
    switch (row) {
    case R_MODE:    snprintf(buf, (size_t)n, "%s", T(STR_MODE)); break;
    case R_BESTOF:  snprintf(buf, (size_t)n, "%s", T(STR_BESTOF)); break;
    case R_TARGET:  snprintf(buf, (size_t)n, "%s", T(STR_TARGET)); break;
    case R_HANDI_L: snprintf(buf, (size_t)n, "%s · %s", T(STR_HANDICAP),
                             ROSTER[S.nameIdx[0]]); break;
    case R_HANDI_R: snprintf(buf, (size_t)n, "%s · %s", T(STR_HANDICAP),
                             ROSTER[S.nameIdx[S.mode == MODE_DOUBLE ? 2 : 1]]); break;
    case R_NAME_L:  snprintf(buf, (size_t)n, "%s", T(STR_NAME_L)); break;
    case R_NAME_R:  snprintf(buf, (size_t)n, "%s", T(STR_NAME_R)); break;
    case R_NAME_L2: snprintf(buf, (size_t)n, "%s", T(STR_NAME_L2)); break;
    case R_NAME_R2: snprintf(buf, (size_t)n, "%s", T(STR_NAME_R2)); break;
    case R_THEME:   snprintf(buf, (size_t)n, "%s", T(STR_THEME)); break;
    case R_PALETTE: snprintf(buf, (size_t)n, "%s", T(STR_PALETTE)); break;
    case R_LANG:    snprintf(buf, (size_t)n, "%s", T(STR_LANG)); break;
    case R_VOICE:   snprintf(buf, (size_t)n, "%s", T(STR_VOICE)); break;
    case R_CONFIRM: snprintf(buf, (size_t)n, "%s", T(STR_CONFIRM)); break;
    case R_SWAPKEY: snprintf(buf, (size_t)n, "%s", T(STR_SWAPKEY)); break;
    case R_BURNIN:  snprintf(buf, (size_t)n, "%s", T(STR_BURNIN)); break;
    default:        snprintf(buf, (size_t)n, "%s", T(STR_START)); break;
    }
}

static void row_value(int row, char *buf, int n)
{
    switch (row) {
    case R_MODE:
        snprintf(buf, (size_t)n, "%s", S.mode == MODE_DOUBLE ? T(STR_DOUBLE) : T(STR_SINGLE));
        break;
    case R_BESTOF: snprintf(buf, (size_t)n, "%d", S.bestOf); break;
    case R_TARGET: snprintf(buf, (size_t)n, "%d", S.target); break;
    case R_HANDI_L: snprintf(buf, (size_t)n, T(STR_HANDI_FMT), S.handi[0]); break;
    case R_HANDI_R: snprintf(buf, (size_t)n, T(STR_HANDI_FMT), S.handi[1]); break;
    case R_NAME_L:  snprintf(buf, (size_t)n, "%s", ROSTER[S.nameIdx[0]]); break;
    case R_NAME_L2: snprintf(buf, (size_t)n, "%s", ROSTER[S.nameIdx[1]]); break;
    case R_NAME_R:  snprintf(buf, (size_t)n, "%s",
                             ROSTER[S.nameIdx[S.mode == MODE_DOUBLE ? 2 : 1]]); break;
    case R_NAME_R2: snprintf(buf, (size_t)n, "%s", ROSTER[S.nameIdx[3]]); break;
    case R_THEME:
        snprintf(buf, (size_t)n, "%s", S.theme ? T(STR_LIGHT) : T(STR_DARK));
        break;
    case R_PALETTE:
        snprintf(buf, (size_t)n, "%s", S.palette == 1 ? T(STR_PA_OG)
                                    : S.palette == 2 ? T(STR_PA_PY) : T(STR_PA_RB));
        break;
    case R_LANG:
        snprintf(buf, (size_t)n, "%s", S.lang ? T(STR_LANG_EN) : T(STR_LANG_CN));
        break;
    case R_VOICE:
        snprintf(buf, (size_t)n, "%s", S.voiceMode == 0 ? T(STR_V_ALL)
                                    : S.voiceMode == 1 ? T(STR_V_KEY) : T(STR_V_OFF));
        break;
    case R_CONFIRM:
        snprintf(buf, (size_t)n, "%s", S.confirm ? T(STR_ON) : T(STR_OFF));
        break;
    case R_SWAPKEY:
        snprintf(buf, (size_t)n, "%s", S.swapFollow ? T(STR_FOLLOW_PLAYER)
                                                    : T(STR_FOLLOW_SCREEN));
        break;
    case R_BURNIN:
        snprintf(buf, (size_t)n, "%s", S.burnin ? T(STR_ON) : T(STR_OFF));
        break;
    default:
        buf[0] = 0;
        break;
    }
}

static void draw_setup(void)
{
    int rows[24];
    int n = rows_build(rows);
    int vis = 8;
    char lb[96], vb[64];

    gfx_clear(TH.bg);
    gfx_rect(0, 0, W, 92, TH.panel);
    gfx_rect(0, 92, W, 2, TH.panel2);
    gfx_text(40, 12, 34, T(STR_SETUP), TH.text);
    gfx_rect(40, 74, 116, 5, TH.p1);
    gfx_rect(160, 74, 58, 5, TH.p2);

    for (int i = g_row_top; i < n && i < g_row_top + vis; i++) {
        int y = 118 + (i - g_row_top) * 58;
        int row = rows[i];
        int sel = (i == g_row);

        if (row == R_START) {
            gfx_round(60, y, W - 120, 50, 25, sel ? TH.p1 : TH.panel);
            gfx_text_c(W / 2, y + 11, 26, T(STR_START), sel ? TH.bg : TH.text);
            continue;
        }

        if (sel) {
            gfx_round(60, y, W - 120, 50, 16, TH.panel);
            gfx_round(60, y + 10, 6, 30, 3, TH.p1);
        }

        row_label(row, lb, sizeof(lb));
        row_value(row, vb, sizeof(vb));

        gfx_text(90, y + 10, 24, lb, sel ? TH.text : TH.muted);
        gfx_text_r(W - 90, y + 10, 24, vb, sel ? TH.p1 : TH.muted);
    }

    gfx_rect(40, 600, W - 80, 2, TH.panel2);
    gfx_text_c(W / 2, 620, 18, T(STR_HINT_SETUP), TH.muted);

    status_badges();
}

/* ------------------------------------------------------------------ */
/*  绘制：赛后统计                                                      */
/* ------------------------------------------------------------------ */

static void draw_curve(const Game *g, int x, int y, int w, int h)
{
    int maxS = g->target;
    int px = x + 58, py = y + 56, pw = w - 96, ph = h - 104;
    int lx0 = 0, ly0 = 0, lx1 = 0, ly1 = 0;

    gfx_round(x, y, w, h, 18, TH.panel);
    gfx_text(x + 24, y + 16, 22, T(STR_SCORES), TH.muted);

    for (int i = 0; i < g->curveLen; i++) {
        if (g->curve[i].s0 > maxS) maxS = g->curve[i].s0;
        if (g->curve[i].s1 > maxS) maxS = g->curve[i].s1;
    }
    maxS = ((maxS + 4) / 5) * 5;
    if (maxS < 5) maxS = 5;

    for (int k = 0; k <= 4; k++) {
        int yy = py + ph - ph * k / 4;
        char b[8];
        gfx_rect(px, yy, pw, 1, TH.panel2);
        snprintf(b, sizeof(b), "%d", maxS * k / 4);
        gfx_text(px - 12 - gfx_text_w(16, b), yy - 9, 16, b, TH.muted);
    }

    for (int i = 1; i < g->curveLen; i++) {
        if (g->curve[i].game != g->curve[i - 1].game) {
            int xx = px + i * pw / (g->curveLen > 1 ? g->curveLen - 1 : 1);
            for (int yy = py; yy < py + ph; yy += 9) gfx_rect(xx, yy, 1, 4, TH.panel2);
        }
    }

    for (int i = 0; i < g->curveLen; i++) {
        int xx = px + (g->curveLen > 1 ? i * pw / (g->curveLen - 1) : 0);
        int y0 = py + ph - g->curve[i].s0 * ph / maxS;
        int y1 = py + ph - g->curve[i].s1 * ph / maxS;
        if (i) {
            gfx_line(lx0, ly0, xx, y0, 3, TH.p1);
            gfx_line(lx1, ly1, xx, y1, 3, TH.p2);
        }
        lx0 = xx; ly0 = y0; lx1 = xx; ly1 = y1;
    }

    {
        int L = game_left_team(g);
        gfx_rect(x + w - 262, y + 22, 14, 3, TH.p1);
        gfx_text(x + w - 240, y + 14, 16, disp_name(g, L), TH.muted);
        gfx_rect(x + w - 128, y + 22, 14, 3, TH.p2);
        gfx_text(x + w - 106, y + 14, 16, disp_name(g, 1 - L), TH.muted);
    }
}

static void draw_stats(const Game *g)
{
    char b[128];

    gfx_clear(TH.bg);
    gfx_rect(0, 0, W, 92, TH.panel);
    gfx_rect(0, 92, W, 2, TH.panel2);
    gfx_text(40, 12, 34, T(STR_STATS), TH.text);
    gfx_rect(40, 74, 116, 5, TH.p1);
    gfx_rect(160, 74, 58, 5, TH.p2);

    gfx_round(40, 118, 470, 176, 18, TH.panel);
    snprintf(b, sizeof(b), "%d - %d", g->games[0], g->games[1]);
    gfx_text_c(275, 140, 62, b, TH.text);
    if (g->winner >= 0) {
        snprintf(b, sizeof(b), "%s %s", disp_name(g, g->winner), T(STR_WINS));
        gfx_text_c(275, 226, 24, b, g->winner == 0 ? TH.p1 : TH.p2);
    }
    snprintf(b, sizeof(b), T(STR_TOTAL_FMT), total_points(g));
    gfx_text_c(275, 260, 18, b, TH.muted);

    gfx_round(40, 312, 470, 254, 18, TH.panel);
    gfx_text(64, 328, 20, T(STR_SCORES), TH.muted);
    for (int i = 0; i < g->gsCount && i < 7; i++) {
        snprintf(b, sizeof(b), "%d", i + 1);
        gfx_text(64, 372 + i * 26, 18, b, TH.muted);
        snprintf(b, sizeof(b), "%d - %d", g->gs[i][0], g->gs[i][1]);
        gfx_text(104, 372 + i * 26, 18, b, g->gs[i][0] > g->gs[i][1] ? TH.p1 : TH.p2);
    }

    draw_curve(g, 540, 118, 700, 448);

    gfx_rect(40, 600, W - 80, 2, TH.panel2);
    if (g_msg_id >= 0)
        gfx_text_c(W / 2, 610, 18, T(g_msg_id), g_msg_id == STR_SAVED ? TH.muted : TH.serve);
    gfx_text_c(W / 2, 650, 20, T(STR_HINT_STATS), TH.text);

    status_badges();
}

/* ------------------------------------------------------------------ */
/*  逻辑：开赛 / 记分 / 播报                                            */
/* ------------------------------------------------------------------ */

static void save_match(void)
{
    char ts[40], games[192], row[560];
    int n = 0;

    games[0] = 0;
    for (int i = 0; i < G.gsCount; i++) {
        int k = snprintf(games + n, sizeof(games) - (size_t)n, "%s%d-%d",
                         i ? " " : "", G.gs[i][0], G.gs[i][1]);
        if (k > 0) n += k;
        if (n >= (int)sizeof(games) - 16) break;
    }

    data_timestamp(ts, sizeof(ts));
    snprintf(row, sizeof(row), "%s,%s,%d,%d,%d,%d,%s,%s,\"%s\",%d-%d,%s,%d",
             ts,
             G.mode == MODE_DOUBLE ? T(STR_DOUBLE) : T(STR_SINGLE),
             G.bestOf, G.target, G.handicap[0], G.handicap[1],
             disp_name(&G, 0), disp_name(&G, 1),
             games,
             G.games[0], G.games[1],
             G.winner >= 0 ? disp_name(&G, G.winner) : "-",
             total_points(&G));

    g_saved = data_append("时间,模式,局数,分制,让分左,让分右,左方,右方,各局比分,局分,胜者,总得分", row);
    g_msg_id = g_saved ? STR_SAVED : STR_NOSD;
}

static void start_match(void)
{
    memset(&G, 0, sizeof(G));
    G.mode = S.mode;
    G.bestOf = S.bestOf;
    G.target = S.target;
    G.handicap[0] = S.handi[0];
    G.handicap[1] = S.handi[1];
    G.name[0] = ROSTER[S.nameIdx[0] % ROSTER_N];
    G.name[1] = ROSTER[S.nameIdx[1] % ROSTER_N];
    G.name[2] = ROSTER[S.nameIdx[2] % ROSTER_N];
    G.name[3] = ROSTER[S.nameIdx[3] % ROSTER_N];

    game_reset(&G);

    g_screen = SCR_PLAY;
    g_pend_team = -1;
    g_msg_id = -1;
    g_saved = 0;
    g_last_point = 0;
    g_break_at = now_ms();
    g_tick_sec = 99;

    audio_clear();
    audio_speak(VC_START);
}

/* ITTF 4.1.1.1：报分时先报「下一回合即将发球一方」的得分，再报对方 */
static void speak_score(void)
{
    int st = game_serving_team(&G);
    audio_speak_score(G.s[st], G.s[1 - st]);
}

/* ITTF 4.1.1.2：交换发球员时，报完比分后报出下一回合发球员 */
static void speak_serve_side(void)
{
    audio_speak(game_serving_team(&G) == 0 ? VC_L_SERVE : VC_R_SERVE);
}

static void announce(GameEvent ev, int team, int serve_changed)
{
    int quiet = (S.voiceMode == 2);

    switch (ev) {
    case EV_POINT:
        audio_sfx(team == 0 ? SFX_L : SFX_R);
        vib_pulse(0.45f, 130);
        if (serve_changed) audio_sfx(SFX_SERVE);
        /* 每分模式：逐分报；换发球模式：只在这两分交接时报（等价于每 2 分一次） */
        if (!quiet && (S.voiceMode == 0 || serve_changed)) {
            speak_score();
            if (serve_changed) speak_serve_side();
        }
        break;

    case EV_GAME_POINT:
        audio_sfx(SFX_GP);
        vib_pulse(0.55f, 200);
        if (serve_changed) audio_sfx(SFX_SERVE);
        if (!quiet) {
            speak_score();
            audio_speak(team == 0 ? VC_L_GP : VC_R_GP);
            if (serve_changed) speak_serve_side();
        }
        break;

    case EV_MATCH_POINT:
        audio_sfx(SFX_MP);
        vib_pulse(0.6f, 260);
        if (serve_changed) audio_sfx(SFX_SERVE);
        if (!quiet) {
            speak_score();
            audio_speak(team == 0 ? VC_L_MP : VC_R_MP);
            if (serve_changed) speak_serve_side();
        }
        break;

    case EV_GAME_END: {
        int gi;
        audio_sfx(SFX_GAME);
        vib_pulse(0.7f, 420);
        if (!quiet) {
            gi = G.gameNo - 1;
            if (gi < 0) gi = 0;
            if (gi > 6) gi = 6;
            audio_clear();
            audio_speak(VC_G1 + gi);
            /* 规则 4.1.1.3：局末先报胜方，再报胜方得分、负方得分 */
            if (G.gameWinner >= 0) {
                audio_speak(G.gameWinner == 0 ? VC_L_WIN : VC_R_WIN);
                audio_speak_score(G.s[G.gameWinner], G.s[1 - G.gameWinner]);
            }
        }
        break;
    }

    case EV_MATCH_END:
        audio_sfx(SFX_MATCH);
        vib_pulse(0.9f, 700);
        audio_clear();
        audio_speak(VC_MATCH);
        audio_speak(G.winner == 0 ? VC_L_WIN : VC_R_WIN);
        save_match();
        break;

    case EV_SWAP_5:
        audio_sfx(SFX_SWAP);
        vib_pulse(0.5f, 200);
        audio_clear();
        audio_speak(VC_SWAP);
        g_swap_at = now_ms();
        break;

    default:
        break;
    }
}

static void commit_point(int team)
{
    GameEvent ev;
    int before;

    g_last_point = now_ms();
    g_pend_team = -1;

    before = game_serving_team(&G);
    ev = game_add_point(&G, team);
    announce(ev, team, before != game_serving_team(&G));

    if (G.phase == PH_GAME) {
        g_break_at = now_ms();
        g_tick_sec = 60;
    }
}

static void try_point(int team)
{
    if (G.phase != PH_PLAY) return;

    if (S.confirm) {
        if (g_pend_team == team && now_ms() - g_pend_at < 1500) {
            commit_point(team);
        } else {
            g_pend_team = team;
            g_pend_at = now_ms();
            audio_sfx(SFX_NAV);
        }
        return;
    }
    commit_point(team);
}

static void do_undo(void)
{
    if (G.phase == PH_MATCH) return;
    game_undo(&G);
    g_pend_team = -1;
    audio_sfx(SFX_NAV);
}

static void do_next_game(void)
{
    game_next_game(&G);
    g_swap_at = now_ms();
    audio_sfx(SFX_SWAP);
    if (S.voiceMode != 2) {
        audio_clear();
        audio_speak(VC_SWAP);
    }
}

/* ------------------------------------------------------------------ */
/*  逻辑：界面输入                                                      */
/* ------------------------------------------------------------------ */

static void setup_update(u64 k, PadState *pad)
{
    int rows[24];
    int n = rows_build(rows);
    int vis = 8;
    int d = nav_dir(pad);
    int a = adj_dir(pad);

    if (d) {
        g_row += d;
        if (g_row < 0) g_row = n - 1;
        if (g_row >= n) g_row = 0;
        audio_sfx(SFX_NAV);
    }

    if (g_row >= n) g_row = n - 1;
    if (g_row < 0) g_row = 0;

    if (a && rows[g_row] != R_START) {
        row_adjust(rows[g_row], a);
        audio_sfx(SFX_SET);
    }

    if (k & HidNpadButton_A) {
        if (rows[g_row] == R_START) {
            audio_sfx(SFX_SET);
            start_match();
        } else {
            row_adjust(rows[g_row], +1);
            audio_sfx(SFX_SET);
        }
    }
    if (k & HidNpadButton_B) {
        if (rows[g_row] != R_START) {
            row_adjust(rows[g_row], -1);
            audio_sfx(SFX_NAV);
        }
    }

    if (g_row < g_row_top) g_row_top = g_row;
    if (g_row >= g_row_top + vis) g_row_top = g_row - vis + 1;
    if (g_row_top > n - vis) g_row_top = n - vis;
    if (g_row_top < 0) g_row_top = 0;
}

static void play_update(u64 k, PadState *pad)
{
    (void)pad;

    if (G.phase == PH_SWAP) {
        if (now_ms() - g_swap_at >= 1300) {
            game_finish_swap(&G);
            if (S.voiceMode != 2)
                audio_speak(game_serving_team(&G) == 0 ? VC_L_SERVE : VC_R_SERVE);
        }
        if (k & HidNpadButton_X) do_undo();
        return;
    }

    if (G.phase == PH_PLAY) {
        if (now_ms() - g_last_point > 90) {
            if (k & HidNpadButton_A) try_point(team_left(&G));
            else if (k & HidNpadButton_B) try_point(team_right(&G));
        }
    } else if (G.phase == PH_GAME) {
        int remain;
        if (k & (HidNpadButton_A | HidNpadButton_B)) {
            do_next_game();
            return;
        }
        remain = 60 - (int)((now_ms() - g_break_at) / 1000);
        if (remain < 0) remain = 0;
        if (remain != g_tick_sec) {
            g_tick_sec = remain;
            if (remain > 0 && remain <= 10) audio_sfx(SFX_TICK);
            else if (remain == 0) audio_sfx(SFX_GP);
        }
    } else if (G.phase == PH_MATCH) {
        if (k & HidNpadButton_Y) {
            g_screen = SCR_STATS;
            audio_sfx(SFX_NAV);
            return;
        }
    }

    if (k & HidNpadButton_X) do_undo();
    if ((k & HidNpadButton_Y) && G.phase == PH_PLAY) {
        game_reset_points(&G);
        audio_sfx(SFX_NAV);
    }
    if (k & HidNpadButton_Minus) start_match();
    if (k & HidNpadButton_ZL) audio_sfx(SFX_GP);
    if (k & HidNpadButton_ZR) audio_speak(VC_START);
}

static void stats_update(u64 k)
{
    if (k & HidNpadButton_B) {
        g_screen = SCR_SETUP;
        audio_sfx(SFX_NAV);
    }
    if (k & HidNpadButton_A) start_match();
    if (k & HidNpadButton_X) {
        if (!g_saved) save_match();
        else g_msg_id = STR_SAVED;
        audio_sfx(SFX_SET);
    }
}

/* ------------------------------------------------------------------ */
/*  触屏                                                               */
/* ------------------------------------------------------------------ */

static void touch_tap(int x, int y)
{
    (void)y;

    if (g_screen == SCR_PLAY) {
        if (G.phase == PH_GAME) { do_next_game(); return; }
        if (G.phase != PH_PLAY) return;
        if (x < W / 2) try_point(team_left(&G));
        else           try_point(team_right(&G));
    } else if (g_screen == SCR_STATS) {
        g_screen = SCR_SETUP;
        audio_sfx(SFX_NAV);
    }
}

static void touch_poll(void)
{
    static int prev = 0, sx = 0, sy = 0, moved = 0;
    HidTouchScreenState st;

    memset(&st, 0, sizeof(st));
    if (hidGetTouchScreenStates(&st, 1) < 1) return;

    if (st.count > 0) {
        int x = (int)st.touches[0].x, y = (int)st.touches[0].y;
        if (!prev) { sx = x; sy = y; moved = 0; }
        else if (abs(x - sx) > 40 || abs(y - sy) > 40) moved = 1;
        prev = st.count;
    } else if (prev) {
        prev = 0;
        if (!moved) {
            int dx = sx, dy = sy;
            int sc = gfx_scale();
            if (sc != 1000) { dx = sx * 1000 / sc; dy = sy * 1000 / sc; }
            touch_tap(dx, dy);
        }
    }
}

/* ------------------------------------------------------------------ */
/*  防烧屏 / 显示模式                                                    */
/* ------------------------------------------------------------------ */

static void apply_burnin(void)
{
    static const int ox[4] = { 0, 2, -2, 1 };
    static const int oy[4] = { 0, 1, -1, -2 };
    int ph;

    if (!S.burnin) { gfx_set_shift(0, 0); return; }
    ph = (int)((now_ms() / 45000ULL) % 4);
    gfx_set_shift(ox[ph], oy[ph]);
}

static void check_mode(NWindow *win, Framebuffer *fb)
{
    int docked = (appletGetOperationMode() == AppletOperationMode_Console);
    int want_w = docked ? 1920 : 1280;
    int want_h = docked ? 1080 : 720;

    if (want_w == g_fb_w) return;

    framebufferClose(fb);
    nwindowSetDimensions(win, (u32)want_w, (u32)want_h);
    if (R_SUCCEEDED(framebufferCreate(fb, win, want_w, want_h, PIXEL_FORMAT_RGBA_8888, 2))) {
        g_fb_w = want_w;
        g_fb_h = want_h;
    } else {
        nwindowSetDimensions(win, 1280, 720);
        if (R_FAILED(framebufferCreate(fb, win, 1280, 720, PIXEL_FORMAT_RGBA_8888, 2)))
            return;
        g_fb_w = 1280;
        g_fb_h = 720;
    }
    framebufferMakeLinear(fb);
}

/* ------------------------------------------------------------------ */
/*  入口                                                               */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    NWindow *win;
    Framebuffer fb;

    (void)argc; (void)argv;

    settings_defaults();
    i18n_set(S.lang);
    theme_apply();

    win = nwindowGetDefault();
    g_fb_w = (appletGetOperationMode() == AppletOperationMode_Console) ? 1920 : 1280;
    g_fb_h = (g_fb_w == 1920) ? 1080 : 720;

    nwindowSetDimensions(win, (u32)g_fb_w, (u32)g_fb_h);
    if (R_FAILED(framebufferCreate(&fb, win, g_fb_w, g_fb_h, PIXEL_FORMAT_RGBA_8888, 2))) {
        g_fb_w = 1280;
        g_fb_h = 720;
        nwindowSetDimensions(win, 1280, 720);
        if (R_FAILED(framebufferCreate(&fb, win, 1280, 720, PIXEL_FORMAT_RGBA_8888, 2)))
            return 1;
    }
    framebufferMakeLinear(&fb);

    appletSetFocusHandlingMode(AppletFocusHandlingMode_NoSuspend);

    input_init();
    g_was_conn = padIsConnected(&g_pad) ? 1 : 0;
    vib_init();
    hidInitializeTouchScreen();
    audio_start();
    data_mount();          /* 早挂 sdmc：比赛结束时再挂有时候来不及 */

    while (appletMainLoop()) {
        u32 stride = 0;
        u32 *buf;
        u64 k;

        padUpdate(&g_pad);
        k = padGetButtonsDown(&g_pad);

        if (k & HidNpadButton_Plus) break;

        if ((g_frame & 31) == 0) {
            check_mode(win, &fb);
            input_recover();
        }

        if (g_screen == SCR_SETUP)      setup_update(k, &g_pad);
        else if (g_screen == SCR_PLAY)  play_update(k, &g_pad);
        else                            stats_update(k);

        touch_poll();
        apply_burnin();
        vib_tick();

        buf = (u32 *)framebufferBegin(&fb, &stride);
        gfx_set_target(buf, (int)stride / 4, g_fb_w, g_fb_h);

        switch (g_screen) {
        case SCR_SETUP: draw_setup(); break;
        case SCR_PLAY:  draw_play(&G); break;
        default:        draw_stats(&G); break;
        }

        framebufferEnd(&fb);
        g_frame++;
    }

    audio_shutdown();
    data_unmount();
    framebufferClose(&fb);
    return 0;
}
