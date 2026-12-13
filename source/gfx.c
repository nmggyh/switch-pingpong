/*
 * gfx.c — framebuffer 绘制层实现
 */
#include "gfx.h"
#include "font_atlas.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static u32 *g_fb = NULL;
static int g_stride = 0;
static int g_w = 1280, g_h = 720;
static int g_sc = 1000;      /* 缩放千分比：1080p → 1500 */
static int g_ox = 0, g_oy = 0;

#define SX(v) ((int)(((v) * g_sc) / 1000) + g_ox)
#define SY(v) ((int)(((v) * g_sc) / 1000) + g_oy)
#define SW(v) ((int)(((v) * g_sc) / 1000))
#define SZ(v) ((int)(((v) * g_sc) / 1000))

void gfx_set_target(u32 *fb, int stride, int w, int h)
{
    g_fb = fb;
    g_stride = stride;
    g_w = w > 0 ? w : 1280;
    g_h = h > 0 ? h : 720;
    g_sc = (g_w * 1000) / 1280;
    if (g_sc < 500) g_sc = 500;
    if (g_sc > 2000) g_sc = 2000;
}

void gfx_set_shift(int dx, int dy) { g_ox = dx; g_oy = dy; }
int  gfx_scale(void) { return g_sc; }
int  gfx_width(void) { return g_w; }
int  gfx_height(void) { return g_h; }

static inline void px(int x, int y, u32 c)
{
    if (!g_fb || x < 0 || y < 0 || x >= g_w || y >= g_h) return;
    g_fb[y * g_stride + x] = c;
}

static inline u32 blend(u32 dst, u32 src, int a)
{
    int dr = dst & 0xFF, dg = (dst >> 8) & 0xFF, db = (dst >> 16) & 0xFF;
    int sr = src & 0xFF, sg = (src >> 8) & 0xFF, sb = (src >> 16) & 0xFF;
    int r = dr + (sr - dr) * a / 255;
    int g = dg + (sg - dg) * a / 255;
    int b = db + (sb - db) * a / 255;
    return (u32)r | ((u32)g << 8) | ((u32)b << 16) | 0xFF000000u;
}

void gfx_clear(u32 c)
{
    if (!g_fb) return;
    for (int y = 0; y < g_h; y++) {
        u32 *row = g_fb + y * g_stride;
        for (int x = 0; x < g_w; x++) row[x] = c;
    }
}

void gfx_rect(int x, int y, int w, int h, u32 c)
{
    if (w <= 0 || h <= 0) return;
    int x0 = SX(x), y0 = SY(y);
    int x1 = x0 + SW(w), y1 = y0 + SW(h);
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;
    for (int yy = y0; yy < y1; yy++) {
        u32 *row = g_fb + yy * g_stride;
        for (int xx = x0; xx < x1; xx++) row[xx] = c;
    }
}

void gfx_rect_a(int x, int y, int w, int h, u32 c, int a)
{
    if (w <= 0 || h <= 0 || a <= 0) return;
    if (a > 255) a = 255;
    int x0 = SX(x), y0 = SY(y);
    int x1 = x0 + SW(w), y1 = y0 + SW(h);
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;
    for (int yy = y0; yy < y1; yy++) {
        u32 *row = g_fb + yy * g_stride;
        for (int xx = x0; xx < x1; xx++) row[xx] = blend(row[xx], c, a);
    }
}

void gfx_outline(int x, int y, int w, int h, int t, u32 c)
{
    if (t < 1) t = 1;
    gfx_rect(x, y, w, t, c);
    gfx_rect(x, y + h - t, w, t, c);
    gfx_rect(x, y, t, h, c);
    gfx_rect(x + w - t, y, t, h, c);
}

void gfx_round(int x, int y, int w, int h, int r, u32 c)
{
    if (w <= 0 || h <= 0) return;
    if (r <= 0) { gfx_rect(x, y, w, h, c); return; }
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;

    gfx_rect(x + r, y, w - 2 * r, h, c);
    gfx_rect(x, y + r, r, h - 2 * r, c);
    gfx_rect(x + w - r, y + r, r, h - 2 * r, c);

    for (int j = 0; j < r; j++) {
        double dy = (double)r - (double)j - 0.5;
        double inner = (double)r * (double)r - dy * dy;
        if (inner < 0) inner = 0;
        int dx = r - (int)(sqrt(inner) + 0.5);
        gfx_rect(x + dx, y + j, w - 2 * dx, 1, c);
        gfx_rect(x + dx, y + h - 1 - j, w - 2 * dx, 1, c);
    }
}

void gfx_round_a(int x, int y, int w, int h, int r, u32 c, int a)
{
    /* 简化：分段用矩形叠加实现半透明圆角（足够用） */
    if (r <= 0) { gfx_rect_a(x, y, w, h, c, a); return; }
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    gfx_rect_a(x + r, y, w - 2 * r, h, c, a);
    gfx_rect_a(x, y + r, r, h - 2 * r, c, a);
    gfx_rect_a(x + w - r, y + r, r, h - 2 * r, c, a);
    for (int j = 0; j < r; j++) {
        double dy = (double)r - (double)j - 0.5;
        double inner = (double)r * (double)r - dy * dy;
        if (inner < 0) inner = 0;
        int dx = r - (int)(sqrt(inner) + 0.5);
        gfx_rect_a(x + dx, y + j, w - 2 * dx, 1, c, a);
        gfx_rect_a(x + dx, y + h - 1 - j, w - 2 * dx, 1, c, a);
    }
}

void gfx_line(int x0, int y0, int x1, int y1, int t, u32 c)
{
    if (t < 1) t = 1;
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int guard = 0;
    for (;;) {
        gfx_rect(x0 - t / 2, y0 - t / 2, t, t, c);
        if (x0 == x1 && y0 == y1) break;
        if (++guard > 8000) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_dot(int cx, int cy, int r, u32 c)
{
    if (r <= 0) { gfx_rect(cx, cy, 1, 1, c); return; }
    for (int j = -r; j <= r; j++) {
        int span = (int)(sqrt((double)(r * r - j * j)) + 0.5);
        gfx_rect(cx - span, cy + j, span * 2 + 1, 1, c);
    }
}

/* ------------------------------------------------------------------ */
/*  字形（图集 + 双线性缩放 + 按字号缓存）                              */
/* ------------------------------------------------------------------ */

#define CACHE_MAX 2000

typedef struct {
    unsigned int cp;
    int size;
    int w, h, ox, oy;
    unsigned char *px;
} CXGlyph;

static CXGlyph g_cache[CACHE_MAX];
static int g_cache_n = 0;

static const Glyph *atlas_find(unsigned int cp)
{
    for (int i = 0; i < GLYPH_COUNT; i++)
        if (g_glyphs[i].cp == cp) return &g_glyphs[i];
    return NULL;
}

static inline int atlas_at(int x, int y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= ATLAS_W) x = ATLAS_W - 1;
    if (y >= ATLAS_H) y = ATLAS_H - 1;
    return g_atlas[y * ATLAS_W + x];
}

static unsigned int utf8_next(const unsigned char **p)
{
    unsigned char c = **p;
    if (c < 0x80) { (*p)++; return c; }
    if ((c & 0xE0) == 0xC0 && (*p)[1]) {
        unsigned int v = ((unsigned int)(c & 0x1F) << 6) | ((*p)[1] & 0x3F);
        *p += 2; return v;
    }
    if ((c & 0xF0) == 0xE0 && (*p)[1] && (*p)[2]) {
        unsigned int v = ((unsigned int)(c & 0x0F) << 12)
                       | ((unsigned int)((*p)[1] & 0x3F) << 6)
                       | ((unsigned int)((*p)[2] & 0x3F));
        *p += 3; return v;
    }
    if ((c & 0xF8) == 0xF0) { *p += 4; return 0xFFFD; }
    (*p)++; return c;
}

static CXGlyph *cached_glyph(unsigned int cp, int size)
{
    for (int i = 0; i < g_cache_n; i++)
        if (g_cache[i].cp == cp && g_cache[i].size == size)
            return &g_cache[i];

    const Glyph *g = atlas_find(cp);
    if (!g || g_cache_n >= CACHE_MAX) return NULL;

    CXGlyph *d = &g_cache[g_cache_n];
    d->cp = cp;
    d->size = size;
    d->px = NULL;
    d->w = d->h = 0;

    float s = (float)size / (float)ATLAS_EM;
    d->ox = (int)(g->left * s + 0.5f);
    d->oy = (int)(g->top * s + 0.5f);

    if (g->w > 0 && g->h > 0) {
        int nw = (int)(g->w * s + 0.5f); if (nw < 1) nw = 1;
        int nh = (int)(g->h * s + 0.5f); if (nh < 1) nh = 1;
        unsigned char *buf = (unsigned char *)malloc((size_t)nw * (size_t)nh);
        if (!buf) { g_cache_n++; return d; }

        for (int dy = 0; dy < nh; dy++) {
            float sy = ((float)dy + 0.5f) / s - 0.5f;
            int y0 = (int)floorf(sy);
            float fy = sy - (float)y0;
            for (int dx = 0; dx < nw; dx++) {
                float sx = ((float)dx + 0.5f) / s - 0.5f;
                int x0 = (int)floorf(sx);
                float fx = sx - (float)x0;

                float v00 = (float)atlas_at(g->x + x0,     g->y + y0);
                float v10 = (float)atlas_at(g->x + x0 + 1, g->y + y0);
                float v01 = (float)atlas_at(g->x + x0,     g->y + y0 + 1);
                float v11 = (float)atlas_at(g->x + x0 + 1, g->y + y0 + 1);

                float t = (v00 * (1.0f - fx) + v10 * fx) * (1.0f - fy)
                        + (v01 * (1.0f - fx) + v11 * fx) * fy;
                buf[dy * nw + dx] = (unsigned char)(t + 0.5f);
            }
        }
        d->w = nw;
        d->h = nh;
        d->px = buf;
    }

    g_cache_n++;
    return d;
}

static void blit_alpha(int dx0, int dy0, const unsigned char *a, int w, int h, u32 c)
{
    int sr = c & 0xFF, sg = (c >> 8) & 0xFF, sb = (c >> 16) & 0xFF;
    u32 solid = (u32)sr | ((u32)sg << 8) | ((u32)sb << 16) | 0xFF000000u;
    for (int yy = 0; yy < h; yy++) {
        int dy = dy0 + yy;
        if (dy < 0 || dy >= g_h) continue;
        u32 *row = g_fb + dy * g_stride;
        const unsigned char *arow = a + yy * w;
        for (int xx = 0; xx < w; xx++) {
            int dx = dx0 + xx;
            if (dx < 0 || dx >= g_w) continue;
            int al = arow[xx];
            if (al == 0) continue;
            row[dx] = (al == 255) ? solid : blend(row[dx], solid, al);
        }
    }
}

void gfx_text(int x, int y, int size, const char *s, u32 c)
{
    int sz = SZ(size);
    if (sz < 5) sz = 5;
    float sc = (float)sz / (float)ATLAS_EM;
    float cx = (float)SX(x);
    int ty = SY(y);
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned int cp = utf8_next(&p);
        const Glyph *g = atlas_find(cp);
        if (!g) { cx += (float)sz * 0.5f; continue; }
        CXGlyph *cg = cached_glyph(cp, sz);
        if (cg && cg->px)
            blit_alpha((int)(cx + 0.5f) + cg->ox, ty + cg->oy, cg->px, cg->w, cg->h, c);
        cx += (float)g->adv * sc;
    }
}

int gfx_text_w(int size, const char *s)
{
    float sc = (float)size / (float)ATLAS_EM;
    float w = 0.0f;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned int cp = utf8_next(&p);
        const Glyph *g = atlas_find(cp);
        w += g ? (float)g->adv * sc : (float)size * 0.5f;
    }
    return (int)(w + 0.5f);
}

void gfx_text_c(int cx, int y, int size, const char *s, u32 c)
{
    gfx_text(cx - gfx_text_w(size, s) / 2, y, size, s, c);
}

void gfx_text_r(int rx, int y, int size, const char *s, u32 c)
{
    gfx_text(rx - gfx_text_w(size, s), y, size, s, c);
}

/* 7 段数码管：bit0..6 = 段 a,b,c,d,e,f,g */
void gfx_7seg(int x, int y, int w, int h, int digit, u32 on, u32 off)
{
    static const unsigned char SEG[10] = {
        0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F
    };
    int t = w / 6;
    if (t < 8) t = 8;

    int ym = y + (h - t) / 2;
    int xL = x, xR = x + w - t;
    int hx = x + t, hw = w - 2 * t;
    int tv0 = y + t + t / 2, tv1 = ym - t / 2;
    int bv0 = ym + t + t / 2, bv1 = y + h - t - t / 2;

    unsigned char m = SEG[digit % 10];
#define SEGON(n) (((m >> (n)) & 1) ? on : off)
    gfx_rect(hx, y, hw, t, SEGON(0));
    gfx_rect(xR, tv0, t, tv1 - tv0, SEGON(1));
    gfx_rect(xR, bv0, t, bv1 - bv0, SEGON(2));
    gfx_rect(hx, y + h - t, hw, t, SEGON(3));
    gfx_rect(xL, bv0, t, bv1 - bv0, SEGON(4));
    gfx_rect(xL, tv0, t, tv1 - tv0, SEGON(5));
    gfx_rect(hx, ym, hw, t, SEGON(6));
#undef SEGON
}
