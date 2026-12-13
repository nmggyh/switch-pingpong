/*
 * Ping Pong Scoreboard - Nintendo Switch homebrew (libnx)
 *
 * A clean, single-screen table-tennis scoreboard:
 *   - 11-point games, win by 2
 *   - best of 3 / 5 / 7 (selectable before the match starts)
 *   - automatic serve rotation (2 serves each, 1 each at deuce)
 *   - game point / match point indicator
 *   - undo, reset current game, reset match
 *
 * Build with devkitPro (devkitA64 + libnx). See README.md.
 */

#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "font5x7.h"

/* ------------------------------------------------------------------ */
/*  Display                                                            */
/* ------------------------------------------------------------------ */

#define W 1280
#define H 720

/* PIXEL_FORMAT_RGBA_8888 -> bytes in memory are R,G,B,A */
#define RGB(r, g, b) ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | 0xFF000000u)

#define C_BG       RGB(10, 13, 18)
#define C_PANEL    RGB(20, 25, 33)
#define C_PANEL2   RGB(30, 37, 48)
#define C_TEXT     RGB(230, 237, 243)
#define C_MUTED    RGB(120, 134, 150)
#define C_P1       RGB(255, 77, 77)
#define C_P1_DIM   RGB(64, 26, 28)
#define C_P1_OFF   RGB(20, 25, 33)
#define C_P2       RGB(52, 211, 255)
#define C_P2_DIM   RGB(20, 48, 60)
#define C_P2_OFF   RGB(20, 25, 33)
#define C_SERVE    RGB(255, 214, 64)
#define C_GREEN    RGB(80, 220, 120)
#define C_BLACK    RGB(0, 0, 0)

static u32 *g_fb = NULL;
static u32 g_stride = 0;      /* in pixels */
static int g_frame = 0;

static inline void put_px(int x, int y, u32 c)
{
    if (x < 0 || y < 0 || x >= W || y >= H) return;
    g_fb[y * g_stride + x] = c;
}

static void fill_rect(int x, int y, int w, int h, u32 c)
{
    if (w <= 0 || h <= 0) return;
    int x0 = x, y0 = y, x1 = x + w, y1 = y + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W) x1 = W;
    if (y1 > H) y1 = H;
    for (int yy = y0; yy < y1; yy++) {
        u32 *row = g_fb + yy * g_stride;
        for (int xx = x0; xx < x1; xx++) row[xx] = c;
    }
}

static void outline_rect(int x, int y, int w, int h, int t, u32 c)
{
    fill_rect(x, y, w, t, c);
    fill_rect(x, y + h - t, w, t, c);
    fill_rect(x, y, t, h, c);
    fill_rect(x + w - t, y, t, h, c);
}

static u32 blend_px(u32 dst, u32 src, int a)
{
    int dr = dst & 0xFF, dg = (dst >> 8) & 0xFF, db = (dst >> 16) & 0xFF;
    int sr = src & 0xFF, sg = (src >> 8) & 0xFF, sb = (src >> 16) & 0xFF;
    int r = dr + (sr - dr) * a / 255;
    int g = dg + (sg - dg) * a / 255;
    int b = db + (sb - db) * a / 255;
    return (u32)r | ((u32)g << 8) | ((u32)b << 16) | 0xFF000000u;
}

static void blend_rect(int x, int y, int w, int h, u32 c, int a)
{
    if (w <= 0 || h <= 0) return;
    int x0 = x, y0 = y, x1 = x + w, y1 = y + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W) x1 = W;
    if (y1 > H) y1 = H;
    for (int yy = y0; yy < y1; yy++) {
        u32 *row = g_fb + yy * g_stride;
        for (int xx = x0; xx < x1; xx++) row[xx] = blend_px(row[xx], c, a);
    }
}

static void fill_circle(int cx, int cy, int r, u32 c)
{
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++)
            if (x * x + y * y <= r * r) put_px(cx + x, cy + y, c);
}

static void ring_circle(int cx, int cy, int r, int th, u32 c)
{
    int rin = r - th;
    if (rin < 0) rin = 0;
    for (int y = -r; y <= r; y++)
        for (int x = -r; x <= r; x++) {
            int d = x * x + y * y;
            if (d <= r * r && d >= rin * rin) put_px(cx + x, cy + y, c);
        }
}

/* ------------------------------------------------------------------ */
/*  Text (5x7 bitmap font, nearest-neighbour scaled)                   */
/* ------------------------------------------------------------------ */

static int text_width(int scale, const char *s)
{
    int n = 0;
    for (; *s; s++) n++;
    if (n == 0) return 0;
    return n * 6 * scale - scale;
}

static void draw_text(int x, int y, int scale, const char *s, u32 c)
{
    int cx = x;
    for (; *s; s++) {
        int ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        int idx = ch - FONT5X7_FIRST;
        if (idx < 0 || idx >= FONT5X7_COUNT) idx = ' ' - FONT5X7_FIRST;
        const uint8_t *g = font5x7[idx];
        for (int row = 0; row < 7; row++) {
            uint8_t bits = g[row];
            if (!bits) continue;
            for (int col = 0; col < 5; col++) {
                if ((bits >> col) & 1)
                    fill_rect(cx + col * scale, y + row * scale, scale, scale, c);
            }
        }
        cx += 6 * scale;
    }
}

static void draw_text_center(int cx, int y, int scale, const char *s, u32 c)
{
    draw_text(cx - text_width(scale, s) / 2, y, scale, s, c);
}

/* ------------------------------------------------------------------ */
/*  7-segment digits                                                   */
/* ------------------------------------------------------------------ */

/* bit0..6 = segments a,b,c,d,e,f,g */
static void draw_7seg(int x, int y, int w, int h, int digit, u32 on, u32 off)
{
    static const uint8_t SEG[10] = {
        0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
    };
    int t = w / 6;
    if (t < 6) t = 6;

    int ym = y + (h - t) / 2;
    int xL = x, xR = x + w - t;
    int hx = x + t, hw = w - 2 * t;
    int tv0 = y + t + t / 2, tv1 = ym - t / 2;
    int bv0 = ym + t + t / 2, bv1 = y + h - t - t / 2;

    uint8_t m = SEG[digit % 10];
#define ON(n) ((m >> (n)) & 1)
    fill_rect(hx, y, hw, t, ON(0) ? on : off);            /* a */
    fill_rect(xR, tv0, t, tv1 - tv0, ON(1) ? on : off);   /* b */
    fill_rect(xR, bv0, t, bv1 - bv0, ON(2) ? on : off);   /* c */
    fill_rect(hx, y + h - t, hw, t, ON(3) ? on : off);    /* d */
    fill_rect(xL, bv0, t, bv1 - bv0, ON(4) ? on : off);   /* e */
    fill_rect(xL, tv0, t, tv1 - tv0, ON(5) ? on : off);   /* f */
    fill_rect(hx, ym, hw, t, ON(6) ? on : off);           /* g */
#undef ON
}

/* ------------------------------------------------------------------ */
/*  Game state                                                         */
/* ------------------------------------------------------------------ */

enum { PH_PLAY = 0, PH_GAME = 1, PH_MATCH = 2 };

#define MAX_HIST 512

typedef struct {
    int s0, s1;
    int g0, g1;
    int phase;
} Snapshot;

typedef struct {
    int s[2];        /* points this game   */
    int games[2];    /* games won          */
    int target;      /* points per game    */
    int bestOf;      /* 3 / 5 / 7          */
    int gameNo;      /* 1-based            */
    int startServer; /* who served first in this game */
    int phase;
    int winner;      /* last game / match winner, 0/1 */
    int histLen;
    Snapshot hist[MAX_HIST];
} Game;

static const char *NAME[2] = { "PLAYER 1", "PLAYER 2" };

static int games_needed(const Game *g) { return (g->bestOf + 1) / 2; }

static void reset_match(Game *g)
{
    g->s[0] = g->s[1] = 0;
    g->games[0] = g->games[1] = 0;
    g->target = 11;
    g->gameNo = 1;
    g->startServer = 0;
    g->phase = PH_PLAY;
    g->winner = -1;
    g->histLen = 0;
}

static int current_server(const Game *g)
{
    int total = g->s[0] + g->s[1];
    int base;
    if (total < 20) base = total / 2;         /* 2 serves each         */
    else            base = 10 + (total - 20); /* 1 serve each at deuce */
    return (g->startServer + base) & 1;
}

static void push_hist(Game *g)
{
    if (g->histLen >= MAX_HIST) return;
    Snapshot *sn = &g->hist[g->histLen++];
    sn->s0 = g->s[0];
    sn->s1 = g->s[1];
    sn->g0 = g->games[0];
    sn->g1 = g->games[1];
    sn->phase = g->phase;
}

static void undo(Game *g)
{
    if (g->histLen <= 0) return;
    Snapshot *sn = &g->hist[--g->histLen];
    g->s[0] = sn->s0;
    g->s[1] = sn->s1;
    g->games[0] = sn->g0;
    g->games[1] = sn->g1;
    g->phase = sn->phase;
    g->winner = -1;
}

static void add_point(Game *g, int p)
{
    if (g->phase != PH_PLAY) return;
    push_hist(g);
    g->s[p]++;
    int a = g->s[p], b = g->s[1 - p];
    if (a >= g->target && (a - b) >= 2) {
        g->games[p]++;
        g->winner = p;
        if (g->games[p] >= games_needed(g)) g->phase = PH_MATCH;
        else                                g->phase = PH_GAME;
    }
}

static void next_game(Game *g)
{
    if (g->phase != PH_GAME) return;
    g->s[0] = g->s[1] = 0;
    g->gameNo++;
    g->startServer ^= 1;
    g->phase = PH_PLAY;
    g->winner = -1;
    g->histLen = 0;
}

static void reset_points(Game *g)
{
    if (g->phase != PH_PLAY) return;
    g->s[0] = g->s[1] = 0;
    g->histLen = 0;
}

static void cycle_best_of(Game *g, int dir)
{
    if (!(g->games[0] == 0 && g->games[1] == 0 &&
          g->s[0] == 0 && g->s[1] == 0 && g->phase == PH_PLAY))
        return;
    static const int opts[3] = { 3, 5, 7 };
    int idx = (g->bestOf == 3) ? 0 : (g->bestOf == 5 ? 1 : 2);
    idx += dir;
    if (idx < 0) idx = 0;
    if (idx > 2) idx = 2;
    g->bestOf = opts[idx];
}

/* Is player p one point away from winning the game? */
static int is_game_point(const Game *g, int p)
{
    if (g->phase != PH_PLAY) return 0;
    int a = g->s[p] + 1;       /* hypothetical next point */
    int b = g->s[1 - p];
    return (a >= g->target && (a - b) >= 2);
}

static int is_match_point(const Game *g, int p)
{
    return is_game_point(g, p) && (g->games[p] + 1 >= games_needed(g));
}

/* ------------------------------------------------------------------ */
/*  Drawing                                                            */
/* ------------------------------------------------------------------ */

static void draw_panel(const Game *g, int i, int x, int y, int w, int h, int serving)
{
    u32 accent = (i == 0) ? C_P1 : C_P2;
    u32 dim    = (i == 0) ? C_P1_DIM : C_P2_DIM;
    u32 off    = (i == 0) ? C_P1_OFF : C_P2_OFF;

    fill_rect(x, y, w, h, C_PANEL);
    outline_rect(x, y, w, h, 2, C_PANEL2);
    fill_rect(x, y, w, 6, accent);
    if (serving) fill_rect(x, y + h - 8, w, 8, C_SERVE);

    /* name */
    draw_text(x + 28, y + 26, 2, NAME[i], accent);

    if (serving) {
        int tw = text_width(2, "SERVE");
        draw_text(x + w - 28 - tw, y + 26, 2, "SERVE", C_SERVE);
    }

    /* big digits */
    int dw = 116, dh = 196, gap = 26;
    int total = 2 * dw + gap;
    int sx = x + (w - total) / 2;
    int sy = y + 64;
    int tens = g->s[i] / 10;
    int ones = g->s[i] % 10;
    draw_7seg(sx, sy, dw, dh, tens, accent, off);
    draw_7seg(sx + dw + gap, sy, dw, dh, ones, accent, off);

    /* game point / match point */
    if (is_match_point(g, i)) {
        if (((g_frame / 30) & 1) == 0)
            draw_text_center(x + w / 2, y + 276, 2, "MATCH POINT", C_SERVE);
    } else if (is_game_point(g, i)) {
        if (((g_frame / 30) & 1) == 0)
            draw_text_center(x + w / 2, y + 276, 2, "GAME POINT", C_TEXT);
    }

    /* games-won dots */
    int need = games_needed(g);
    int r = 12, sp = 44;
    int dots_w = need * (2 * r) + (need - 1) * (sp - 2 * r);
    int dx = x + (w - dots_w) / 2;
    int cy = y + h - 56;
    for (int k = 0; k < need; k++) {
        int cx = dx + r + k * sp;
        if (k < g->games[i]) fill_circle(cx, cy, r, accent);
        else                 ring_circle(cx, cy, r, 3, dim);
    }
}

static void draw_overlay(const Game *g)
{
    blend_rect(0, 0, W, H, C_BLACK, 140);

    u32 col = (g->winner == 0) ? C_P1 : C_P2;
    int cw = 900, ch = 360;
    int cx = (W - cw) / 2, cy = 158;

    fill_rect(cx, cy, cw, ch, C_PANEL);
    fill_rect(cx, cy, cw, 6, col);
    outline_rect(cx, cy, cw, ch, 2, C_PANEL2);

    char buf[96];

    if (g->phase == PH_GAME) {
        draw_text_center(W / 2, cy + 42, 8, "GAME", C_TEXT);
        snprintf(buf, sizeof(buf), "%s TAKES THE GAME", NAME[g->winner]);
        draw_text_center(W / 2, cy + 150, 3, buf, col);
        if (((g_frame / 30) & 1) == 0)
            draw_text_center(W / 2, cy + 250, 2, "PRESS A TO CONTINUE", C_TEXT);
    } else {
        draw_text_center(W / 2, cy + 42, 8, "MATCH", C_TEXT);
        snprintf(buf, sizeof(buf), "%s WINS", NAME[g->winner]);
        draw_text_center(W / 2, cy + 150, 3, buf, col);
        snprintf(buf, sizeof(buf), "GAMES  %d - %d", g->games[0], g->games[1]);
        draw_text_center(W / 2, cy + 205, 2, buf, C_MUTED);
        draw_text_center(W / 2, cy + 262, 2, "MINUS: NEW MATCH    PLUS: EXIT", C_TEXT);
    }
}

static void draw(const Game *g)
{
    g_frame++;

    fill_rect(0, 0, W, H, C_BG);

    /* top bar */
    fill_rect(0, 0, W, 92, C_PANEL);
    fill_rect(0, 92, W, 2, C_PANEL2);

    draw_text(40, 30, 3, "PING PONG", C_TEXT);
    fill_rect(40, 78, 120, 4, C_P1);
    fill_rect(164, 78, 60, 4, C_P2);

    char buf[96];
    snprintf(buf, sizeof(buf), "BEST OF %d", g->bestOf);
    draw_text(W - 40 - text_width(2, buf), 22, 2, buf, C_MUTED);
    snprintf(buf, sizeof(buf), "GAME %d  TO %d", g->gameNo, g->target);
    draw_text(W - 40 - text_width(2, buf), 50, 2, buf, C_TEXT);

    /* panels */
    int srv = current_server(g);
    int playing = (g->phase == PH_PLAY);
    draw_panel(g, 0, 40, 110, 580, 384, playing && srv == 0);
    draw_panel(g, 1, 660, 110, 580, 384, playing && srv == 1);

    /* serve pill (only while the game is live) */
    if (playing) {
        const char *stxt = (srv == 0) ? "LEFT SERVING" : "RIGHT SERVING";
        int pw = text_width(2, stxt) + 96;
        if (pw < 260) pw = 260;
        int px = W / 2 - pw / 2;
        fill_rect(px, 528, pw, 56, C_PANEL);
        outline_rect(px, 528, pw, 56, 2, C_PANEL2);
        fill_circle(px + 26, 556, 7, C_SERVE);
        draw_text(px + 48, 549, 2, stxt, C_SERVE);
    }

    /* controls */
    fill_rect(40, 612, W - 80, 2, C_PANEL2);
    draw_text_center(W / 2, 640, 2,
        "A LEFT+1   B RIGHT+1   X UNDO   Y RESET   L/R BEST OF   - NEW MATCH   + EXIT",
        C_MUTED);

    /* overlay */
    if (g->phase != PH_PLAY) draw_overlay(g);
}

/* ------------------------------------------------------------------ */
/*  Main                                                               */
/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    (void)argc; (void)argv;

    NWindow *win = nwindowGetDefault();
    Framebuffer fb;
    if (R_FAILED(framebufferCreate(&fb, win, W, H, PIXEL_FORMAT_RGBA_8888, 2)))
        return 1;
    framebufferMakeLinear(&fb);

    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    Game g;
    reset_match(&g);
    g.bestOf = 5;

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);

        if (k & HidNpadButton_Plus) break;      /* exit */

        int phase0 = g.phase;

        if (phase0 == PH_PLAY) {
            if (k & HidNpadButton_A)      add_point(&g, 0);
            else if (k & HidNpadButton_B) add_point(&g, 1);
        } else if (phase0 == PH_GAME) {
            if (k & (HidNpadButton_A | HidNpadButton_B)) next_game(&g);
        }

        if (k & HidNpadButton_X) undo(&g);
        if (k & HidNpadButton_Y) reset_points(&g);
        if (k & HidNpadButton_L) cycle_best_of(&g, -1);
        if (k & HidNpadButton_R) cycle_best_of(&g, +1);
        if (k & HidNpadButton_Minus) reset_match(&g);

        u32 stride_bytes = 0;
        u32 *fbuf = (u32 *)framebufferBegin(&fb, &stride_bytes);
        g_fb = fbuf;
        g_stride = stride_bytes / sizeof(u32);
        draw(&g);
        framebufferEnd(&fb);
    }

    framebufferClose(&fb);
    return 0;
}
