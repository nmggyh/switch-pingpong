/*
 * gfx.h — framebuffer 绘制层
 *
 * 所有坐标都在「设计空间」1280×720 里给，内部按实际 framebuffer
 * 尺寸自动缩放（docked 1080p 时 g_sc=1500‰），文字按缩放后的字号重新
 * 光栅化，所以 1080p 下字是清晰的，不是把 720p 放大。
 */
#pragma once

#include <switch.h>

void gfx_set_target(u32 *fb, int stride, int w, int h);
void gfx_set_shift(int dx, int dy);
int  gfx_scale(void);              /* 1000 = 1.0x */
int  gfx_width(void);
int  gfx_height(void);

void gfx_clear(u32 c);
void gfx_rect(int x, int y, int w, int h, u32 c);
void gfx_rect_a(int x, int y, int w, int h, u32 c, int a);
void gfx_outline(int x, int y, int w, int h, int t, u32 c);
void gfx_round(int x, int y, int w, int h, int r, u32 c);
void gfx_round_a(int x, int y, int w, int h, int r, u32 c, int a);
void gfx_line(int x0, int y0, int x1, int y1, int t, u32 c);
void gfx_dot(int cx, int cy, int r, u32 c);

void gfx_text(int x, int y, int size, const char *s, u32 c);
int  gfx_text_w(int size, const char *s);
void gfx_text_c(int cx, int y, int size, const char *s, u32 c);
void gfx_text_r(int rx, int y, int size, const char *s, u32 c);

void gfx_7seg(int x, int y, int w, int h, int digit, u32 on, u32 off);

/* 颜色（内存字节序 R,G,B,A） */
#define GFX_RGB(r, g, b) ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | 0xFF000000u)
