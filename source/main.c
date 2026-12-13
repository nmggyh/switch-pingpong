/*
 * 乒乓球计分板 — Nintendo Switch homebrew (libnx)
 *
 * 中文界面 · 矢量字形（Noto Sans SC 烘焙图集）· 7 段数码管比分
 * 代码合成音效 · HD 震动反馈
 *
 * 规则：11 分制净胜 2 分；每 2 分换发，10 平后每 1 分换发；三/五/七局
 *
 * Build with devkitPro (devkitA64 + libnx). See README.md.
 */

#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <malloc.h>

#include "font_atlas.h"
#include "voice_data.h"

/* ------------------------------------------------------------------ */
/*  显示                                                               */
/* ------------------------------------------------------------------ */

#define W 1280
#define H 720

/* PIXEL_FORMAT_RGBA_8888 -> 内存字节序为 R,G,B,A */
#define RGB(r, g, b) ((u32)(r) | ((u32)(g) << 8) | ((u32)(b) << 16) | 0xFF000000u)

#define C_BG       RGB(10, 13, 18)
#define C_PANEL    RGB(20, 25, 33)
#define C_PANEL2   RGB(30, 37, 48)
#define C_TEXT     RGB(230, 237, 243)
#define C_MUTED    RGB(120, 134, 150)
#define C_P1       RGB(255, 77, 77)
#define C_P2       RGB(52, 211, 255)
#define C_SERVE    RGB(255, 214, 64)
#define C_BLACK    RGB(0, 0, 0)

static u32 *g_fb = NULL;
static u32 g_stride = 0;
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

static inline u32 blend_px(u32 dst, u32 src, int a)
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

/* ------------------------------------------------------------------ */
/*  字形渲染（图集 + 双线性缩放 + 按字号缓存）                          */
/* ------------------------------------------------------------------ */

#define CACHE_MAX 1600

typedef struct {
    unsigned int cp;
    int size;
    int w, h;
    int ox, oy;
    unsigned char *px;
} CXGlyph;

static CXGlyph g_cache[CACHE_MAX];
static int g_cache_n = 0;

static const Glyph *atlas_find(unsigned int cp)
{
    int n = (int)(sizeof(g_glyphs) / sizeof(g_glyphs[0]));
    for (int i = 0; i < n; i++)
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

/* UTF-8 解一个码位 */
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
                       | ((*p)[2] & 0x3F);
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
        unsigned char *px = (unsigned char *)malloc((size_t)nw * (size_t)nh);
        if (!px) { g_cache_n++; return d; }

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
                px[dy * nw + dx] = (unsigned char)(t + 0.5f);
            }
        }
        d->w = nw; d->h = nh; d->px = px;
    }

    g_cache_n++;
    return d;
}

static void blit_alpha(int px, int py, const unsigned char *a, int w, int h, u32 c)
{
    int sr = c & 0xFF, sg = (c >> 8) & 0xFF, sb = (c >> 16) & 0xFF;
    u32 solid = (u32)sr | ((u32)sg << 8) | ((u32)sb << 16) | 0xFF000000u;
    for (int yy = 0; yy < h; yy++) {
        int dy = py + yy;
        if (dy < 0 || dy >= H) continue;
        u32 *row = g_fb + dy * g_stride;
        const unsigned char *arow = a + yy * w;
        for (int xx = 0; xx < w; xx++) {
            int dx = px + xx;
            if (dx < 0 || dx >= W) continue;
            int al = arow[xx];
            if (al == 0) continue;
            row[dx] = (al == 255) ? solid : blend_px(row[dx], solid, al);
        }
    }
}

/* y 为行框顶端；字号 size 对应 em 高度 */
static void draw_text(int x, int y, int size, const char *s, u32 c)
{
    float sc = (float)size / (float)ATLAS_EM;
    float cx = (float)x;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned int cp = utf8_next(&p);
        const Glyph *g = atlas_find(cp);
        if (!g) { cx += (float)size * 0.5f; continue; }
        CXGlyph *cg = cached_glyph(cp, size);
        if (cg && cg->px)
            blit_alpha((int)(cx + 0.5f) + cg->ox, y + cg->oy, cg->px, cg->w, cg->h, c);
        cx += (float)g->adv * sc;
    }
}

static float text_width_f(int size, const char *s)
{
    float sc = (float)size / (float)ATLAS_EM;
    float w = 0.0f;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned int cp = utf8_next(&p);
        const Glyph *g = atlas_find(cp);
        w += g ? (float)g->adv * sc : (float)size * 0.5f;
    }
    return w;
}

static void draw_text_center(int cx, int y, int size, const char *s, u32 c)
{
    int w = (int)(text_width_f(size, s) + 0.5f);
    draw_text(cx - w / 2, y, size, s, c);
}

/* ------------------------------------------------------------------ */
/*  7 段数码管                                                          */
/* ------------------------------------------------------------------ */

/* bit0..6 = 段 a,b,c,d,e,f,g */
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
#define SEGON(n) ((m >> (n)) & 1)
    fill_rect(hx, y, hw, t, SEGON(0) ? on : off);
    fill_rect(xR, tv0, t, tv1 - tv0, SEGON(1) ? on : off);
    fill_rect(xR, bv0, t, bv1 - bv0, SEGON(2) ? on : off);
    fill_rect(hx, y + h - t, hw, t, SEGON(3) ? on : off);
    fill_rect(xL, bv0, t, bv1 - bv0, SEGON(4) ? on : off);
    fill_rect(xL, tv0, t, tv1 - tv0, SEGON(5) ? on : off);
    fill_rect(hx, ym, hw, t, SEGON(6) ? on : off);
#undef SEGON
}

/* ------------------------------------------------------------------ */
/*  音效（48kHz 立体声，运行时合成，无音频素材）                        */
/* ------------------------------------------------------------------ */

#define ARATE         48000
#define ABUF_SAMPLES  65536          /* 1.36s @48k，容得下最长的一句播报 */
#define ABUF_BYTES    (ABUF_SAMPLES * 4)

enum { SFX_NONE = -1, SFX_P1 = 0, SFX_P2 = 1, SFX_GP = 2, SFX_GAME = 3, SFX_MATCH = 4 };

/* 语音队列：主线程入队，音频线程出队（单生产者/单消费者） */
static volatile int g_vq[16];
static volatile int g_vq_head = 0, g_vq_tail = 0;

static void voice_enqueue(int id)
{
    int nxt = (g_vq_head + 1) & 15;
    if (nxt == g_vq_tail) return;      /* 队列满就丢，不阻塞 UI */
    g_vq[g_vq_head] = id;
    g_vq_head = nxt;
}

static s16 g_abuf[ABUF_SAMPLES * 2] __attribute__((aligned(0x1000)));
static AudioOutBuffer g_aob;
static volatile int g_sfx_req = SFX_NONE;
static volatile int g_audio_ok = 0;
static volatile int g_audio_run = 1;

/* 音频自检：0=未启动 1=已就绪 2=audoutInitialize 失败 3=StartAudioOut 失败
   4=缓冲被拒 5=线程没起来 */
static volatile int g_audio_stage = 0;
static volatile unsigned g_audio_err = 0;
static volatile int g_audio_played = 0;
static volatile u32 g_rate = 48000;   /* 由设备回读的实际采样率 */

static Thread g_ath;
static u8 *g_astack = NULL;
static int g_ath_started = 0;

static void add_tone(int *pos, float freq, float dur, float vol)
{
    int rate = (int)g_rate;
    int n = (int)(dur * (float)rate);
    int start = *pos;
    int atk = (int)(0.006f * (float)rate);
    if (atk < 1) atk = 1;

    for (int i = 0; i < n; i++) {
        int idx = start + i;
        if (idx >= ABUF_SAMPLES) break;
        float env;
        if (i < atk) {
            env = (float)i / (float)atk;
        } else {
            int tail = n - atk;
            float u = (tail > 0) ? (float)(i - atk) / (float)tail : 1.0f;
            env = (1.0f - u);
            env *= env;
        }
        float t = (float)i / (float)rate;
        float v = sinf(2.0f * 3.14159265f * freq * t) * env * vol;
        s16 s = (s16)(v * 32767.0f);
        g_abuf[idx * 2 + 0] = s;
        g_abuf[idx * 2 + 1] = s;
    }

    *pos = start + n;
    if (*pos > ABUF_SAMPLES) *pos = ABUF_SAMPLES;
}

static int synth_sfx(int id)
{
    int pos = 0;
    switch (id) {
    case SFX_P1:
        add_tone(&pos, 1244.5f, 0.15f, 0.20f);
        break;
    case SFX_P2:
        add_tone(&pos, 830.6f, 0.15f, 0.20f);
        break;
    case SFX_GP:
        add_tone(&pos, 987.8f, 0.11f, 0.22f);
        pos += (int)g_rate / 100;
        add_tone(&pos, 1318.5f, 0.20f, 0.22f);
        break;
    case SFX_GAME:
        add_tone(&pos, 784.0f, 0.11f, 0.22f);
        pos += (int)g_rate / 100;
        add_tone(&pos, 987.8f, 0.11f, 0.22f);
        pos += (int)g_rate / 100;
        add_tone(&pos, 1318.5f, 0.26f, 0.22f);
        break;
    case SFX_MATCH:
        add_tone(&pos, 659.3f, 0.11f, 0.20f);
        pos += (int)g_rate / 100;
        add_tone(&pos, 784.0f, 0.11f, 0.20f);
        pos += (int)g_rate / 100;
        add_tone(&pos, 987.8f, 0.11f, 0.20f);
        pos += (int)g_rate / 100;
        add_tone(&pos, 1318.5f, 0.38f, 0.24f);
        break;
    default:
        return 0;
    }
    return pos;
}

/* 16kHz 语音片段 → 设备采样率（48kHz），线性插值，写进 g_abuf */
static int voice_to_buf(int id)
{
    if (id < 0 || id >= VOICE_COUNT) return 0;
    const short *src = g_voice[id];
    int n = g_voice_len[id];
    if (n < 2) return 0;

    const double step = 16000.0 / (double)g_rate;   /* 每个输出样本跨过的源样本数 */
    int outn = 0;

    for (double sp = 0.0; outn < ABUF_SAMPLES; sp += step) {
        int i = (int)sp;
        if (i >= n - 1) break;
        double fr = sp - (double)i;
        int v = (int)((double)src[i] * (1.0 - fr) + (double)src[i + 1] * fr);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        s16 sv = (s16)v;
        g_abuf[outn * 2 + 0] = sv;
        g_abuf[outn * 2 + 1] = sv;
        outn++;
    }
    return outn;
}

/* 把已经填好的 g_abuf 前 samples 个立体声样本送进音频设备并等播完 */
static void audio_send(int samples)
{
    if (samples <= 0) return;

    memset(&g_aob, 0, sizeof(g_aob));
    g_aob.next = NULL;
    g_aob.buffer = g_abuf;
    g_aob.buffer_size = ABUF_BYTES;
    g_aob.data_size = (u64)samples * 4;
    g_aob.data_offset = 0;

    Result rc = audoutAppendAudioOutBuffer(&g_aob);
    if (R_FAILED(rc)) {
        if (g_audio_stage == 1) { g_audio_stage = 4; g_audio_err = (unsigned)rc; }
        return;
    }

    AudioOutBuffer *rel = NULL;
    u32 cnt = 0;
    audoutWaitPlayFinish(&rel, &cnt, 2000000000ULL);
    g_audio_played++;
}

static void audio_thread(void *arg)
{
    (void)arg;

    /* 注意：audoutInitialize() 内部已经打开了默认输出设备
       （DeviceOut / 48kHz / 立体声 / s16）。**不能**再调
       audoutOpenAudioOut(NULL, NULL, ...) ——它的两个设备名参数是 0x100 字节
       缓冲区，传 NULL 会让内核返回 0xD401（invalid current memory）。 */
    Result rc = audoutInitialize();
    if (R_FAILED(rc)) {
        g_audio_err = (unsigned)rc;
        g_audio_stage = 2;
        return;
    }

    g_rate = audoutGetSampleRate();
    if (g_rate < 8000) g_rate = ARATE;

    rc = audoutStartAudioOut();
    if (R_FAILED(rc)) {
        g_audio_err = (unsigned)rc;
        g_audio_stage = 3;
        audoutExit();
        return;
    }

    g_audio_ok = 1;
    g_audio_stage = 1;

    while (g_audio_run) {
        int did = 0;

        /* 语音优先：一句一句放，句间留 20ms 自然停顿 */
        while (g_vq_tail != g_vq_head) {
            int id = g_vq[g_vq_tail];
            g_vq_tail = (g_vq_tail + 1) & 15;

            memset(g_abuf, 0, (size_t)ABUF_SAMPLES * 4);
            int n = voice_to_buf(id);
            if (n > 0) {
                audio_send(n);
                did = 1;
            }
        }

        if (did) { svcSleepThread(20000000ULL); continue; }

        int id = g_sfx_req;
        if (id != SFX_NONE) {
            g_sfx_req = SFX_NONE;
            memset(g_abuf, 0, (size_t)ABUF_SAMPLES * 4);
            int n = synth_sfx(id);
            if (n > 0) audio_send(n);
        }
        svcSleepThread(1000000ULL);
    }

    audoutStopAudioOut();
    audoutExit();
    g_audio_ok = 0;
}

/* ------------------------------------------------------------------ */
/*  震动                                                                */
/* ------------------------------------------------------------------ */

static HidVibrationDeviceHandle g_vib[2];
static HidVibrationValue g_vibval[2];
static int g_vib_n = 0;
static int g_vib_until = -1;

static void vib_init(void)
{
    if (R_SUCCEEDED(hidInitializeVibrationDevices(g_vib, 2, HidNpadIdType_No1,
                                                  HidNpadStyleTag_NpadJoyDual)))
        g_vib_n = 2;
    else if (R_SUCCEEDED(hidInitializeVibrationDevices(g_vib, 1, HidNpadIdType_Handheld,
                                                       HidNpadStyleTag_NpadHandheld)))
        g_vib_n = 1;
    else
        g_vib_n = 0;
}

static void vib_send(float amp)
{
    if (g_vib_n <= 0) return;
    for (int i = 0; i < g_vib_n; i++) {
        g_vibval[i].amp_low = amp;
        g_vibval[i].freq_low = 160.0f;
        g_vibval[i].amp_high = amp * 0.45f;
        g_vibval[i].freq_high = 320.0f;
    }
    hidSendVibrationValues(g_vib, g_vibval, g_vib_n);
}

static void vib_pulse(void)
{
    if (g_vib_n <= 0) return;
    vib_send(0.55f);
    g_vib_until = g_frame + 8;
}

static void vib_tick(void)
{
    if (g_vib_until > 0 && g_frame >= g_vib_until) {
        g_vib_until = -1;
        vib_send(0.0f);
    }
}

/* ------------------------------------------------------------------ */
/*  比赛状态                                                            */
/* ------------------------------------------------------------------ */

enum { PH_PLAY = 0, PH_GAME = 1, PH_MATCH = 2 };

#define MAX_HIST 512

typedef struct {
    int s0, s1;
    int g0, g1;
    int phase;
} Snapshot;

typedef struct {
    int s[2];
    int games[2];
    int target;
    int bestOf;
    int gameNo;
    int startServer;
    int phase;
    int winner;
    int histLen;
    Snapshot hist[MAX_HIST];
} Game;

static const char *NAME[2] = { "左方", "右方" };

static int games_needed(const Game *g) { return (g->bestOf + 1) / 2; }

static void reset_match(Game *g)
{
    g->s[0] = g->s[1] = 0;
    g->games[0] = g->games[1] = 0;
    if (g->bestOf != 3 && g->bestOf != 5 && g->bestOf != 7) g->bestOf = 5;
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
    if (total < 20) base = total / 2;
    else            base = 10 + (total - 20);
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

static int is_game_point(const Game *g, int p)
{
    if (g->phase != PH_PLAY) return 0;
    int a = g->s[p] + 1;
    int b = g->s[1 - p];
    return (a >= g->target && (a - b) >= 2);
}

static int is_match_point(const Game *g, int p)
{
    return is_game_point(g, p) && (g->games[p] + 1 >= games_needed(g));
}

static void add_point(Game *g, int p)
{
    if (g->phase != PH_PLAY) return;

    int gp0 = is_game_point(g, 0);
    int gp1 = is_game_point(g, 1);

    push_hist(g);
    g->s[p]++;

    int a = g->s[p], b = g->s[1 - p];
    if (a >= g->target && (a - b) >= 2) {
        g->games[p]++;
        g->winner = p;
        if (g->games[p] >= games_needed(g)) {
            g->phase = PH_MATCH;
            voice_enqueue(VC_MATCH);
            voice_enqueue(p == 0 ? VC_L_WIN : VC_R_WIN);
        } else {
            g->phase = PH_GAME;
            int gi = g->gameNo;
            if (gi < 1) gi = 1;
            if (gi > 7) gi = 7;
            voice_enqueue(VC_G1 + (gi - 1));   /* 「第 N 局结束」 */
        }
        vib_send(0.75f);
        g_vib_until = g_frame + 22;
        return;
    }

    int ngp0 = is_game_point(g, 0);
    int ngp1 = is_game_point(g, 1);
    if (ngp0 && !gp0) {
        voice_enqueue(is_match_point(g, 0) ? VC_L_MP : VC_L_GP);
    } else if (ngp1 && !gp1) {
        voice_enqueue(is_match_point(g, 1) ? VC_R_MP : VC_R_GP);
    } else {
        g_sfx_req = (p == 0) ? SFX_P1 : SFX_P2;
    }

    vib_pulse();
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

/* ------------------------------------------------------------------ */
/*  绘制                                                                */
/* ------------------------------------------------------------------ */

static void draw_panel(const Game *g, int i, int x, int y, int w, int h, int serving)
{
    u32 accent = (i == 0) ? C_P1 : C_P2;
    u32 off    = C_PANEL;

    fill_rect(x, y, w, h, C_PANEL);
    outline_rect(x, y, w, h, 2, C_PANEL2);
    fill_rect(x, y, w, 6, accent);
    if (serving) fill_rect(x, y + h - 8, w, 8, C_SERVE);

    draw_text(x + 30, y + 20, 30, NAME[i], accent);

    int dw = 116, dh = 196, gap = 26;
    int total = 2 * dw + gap;
    int sx = x + (w - total) / 2;
    int sy = y + 64;
    draw_7seg(sx, sy, dw, dh, g->s[i] / 10, accent, off);
    draw_7seg(sx + dw + gap, sy, dw, dh, g->s[i] % 10, accent, off);

    if (is_match_point(g, i)) {
        if (((g_frame / 30) & 1) == 0)
            draw_text_center(x + w / 2, y + 282, 26, "赛点", C_SERVE);
    } else if (is_game_point(g, i)) {
        if (((g_frame / 30) & 1) == 0)
            draw_text_center(x + w / 2, y + 282, 26, "局点", C_TEXT);
    }

    int need = games_needed(g);
    for (int k = 0; k < need; k++) {
        int cx = x + 34 + k * 26;
        int cy = y + h - 30;
        fill_rect(cx, cy, 16, 16, (k < g->games[i]) ? accent : C_PANEL2);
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

    char buf[128];

    if (g->phase == PH_GAME) {
        snprintf(buf, sizeof(buf), "第 %d 局结束", g->gameNo);
        draw_text_center(W / 2, cy + 44, 52, buf, C_TEXT);
        snprintf(buf, sizeof(buf), "%s 拿下本局", NAME[g->winner]);
        draw_text_center(W / 2, cy + 140, 32, buf, col);
        if (((g_frame / 30) & 1) == 0)
            draw_text_center(W / 2, cy + 268, 22, "按 A 继续", C_TEXT);
    } else {
        draw_text_center(W / 2, cy + 44, 52, "比赛结束", C_TEXT);
        snprintf(buf, sizeof(buf), "%s 获胜", NAME[g->winner]);
        draw_text_center(W / 2, cy + 140, 32, buf, col);
        snprintf(buf, sizeof(buf), "局数 %d - %d", g->games[0], g->games[1]);
        draw_text_center(W / 2, cy + 200, 22, buf, C_MUTED);
        draw_text_center(W / 2, cy + 268, 22, "− 重开    + 退出", C_TEXT);
    }
}

/* 音频自检条：把音频子系统的真实状态直接画在屏幕上，
   这样"有没有声音"不用靠猜——能看到卡在哪一步 */
static void draw_audio_status(void)
{
    char b[112];
    int st = g_audio_stage;

    if (st == 1 && g_audio_err == 0) {
        snprintf(b, sizeof(b), "音频 %u kHz · 已播 %d 次",
                 (unsigned)((g_rate + 500) / 1000), (int)g_audio_played);
        draw_text(40, 676, 18, b, C_MUTED);
    } else if (st == 1) {
        snprintf(b, sizeof(b), "音频已开 但送数据被拒 0x%08X", g_audio_err);
        draw_text(40, 676, 18, b, C_SERVE);
    } else if (st == 0) {
        draw_text(40, 676, 18, "音频 启动中", C_MUTED);
    } else if (st == 5) {
        draw_text(40, 676, 18, "音频线程没启动", C_SERVE);
    } else {
        snprintf(b, sizeof(b), "音频不可用 0x%08X 阶段 %d", g_audio_err, st);
        draw_text(40, 676, 18, b, C_SERVE);
        const char *h = "长按 R 从已装游戏进入";
        draw_text(W - 40 - (int)(text_width_f(18, h) + 0.5f), 676, 18, h, C_MUTED);
    }
}

static void draw(const Game *g)
{
    g_frame++;

    fill_rect(0, 0, W, H, C_BG);

    /* 顶栏 */
    fill_rect(0, 0, W, 92, C_PANEL);
    fill_rect(0, 92, W, 2, C_PANEL2);

    draw_text(40, 18, 34, "乒乓球计分板", C_TEXT);
    fill_rect(40, 78, 120, 4, C_P1);
    fill_rect(164, 78, 60, 4, C_P2);

    char buf[128];
    const char *bo = (g->bestOf == 3) ? "三局两胜"
                   : (g->bestOf == 7) ? "七局四胜" : "五局三胜";
    snprintf(buf, sizeof(buf), "第 %d 局 · %s", g->gameNo, bo);
    draw_text(W - 40 - (int)(text_width_f(22, buf) + 0.5f), 18, 22, buf, C_MUTED);

    snprintf(buf, sizeof(buf), "%d 分制", g->target);
    draw_text(W - 40 - (int)(text_width_f(22, buf) + 0.5f), 50, 22, buf, C_TEXT);

    /* 两块计分面板 */
    int srv = current_server(g);
    int playing = (g->phase == PH_PLAY);
    draw_panel(g, 0, 40, 110, 580, 384, playing && srv == 0);
    draw_panel(g, 1, 660, 110, 580, 384, playing && srv == 1);

    /* 发球提示 */
    if (playing) {
        const char *stxt = (srv == 0) ? "左方发球" : "右方发球";
        int pw = (int)(text_width_f(26, stxt) + 0.5f) + 136;
        int px = (W - pw) / 2;
        fill_rect(px, 528, pw, 56, C_PANEL);
        outline_rect(px, 528, pw, 56, 2, C_PANEL2);
        fill_rect(px + 34, 549, 14, 14, C_SERVE);
        draw_text(px + 68, 542, 26, stxt, C_SERVE);
    }

    /* 底部操作条 */
    fill_rect(40, 612, W - 80, 2, C_PANEL2);
    draw_text_center(W / 2, 632, 18,
        "A / B 加分    X 撤销    Y 本局    − 重开    + 退出    ZL 试听音效", C_MUTED);

    draw_audio_status();

    if (g->phase != PH_PLAY) draw_overlay(g);

    vib_tick();
}

/* ------------------------------------------------------------------ */
/*  入口                                                                */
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

    vib_init();

    /* 页对齐的独立栈：threadCreate 对栈有对齐要求，用 malloc 的 16 字节对齐
       在部分环境下会让线程创建失败（那就会一声不响地没有音频） */
    g_astack = (u8 *)memalign(0x1000, 0x10000);
    if (g_astack &&
        R_SUCCEEDED(threadCreate(&g_ath, audio_thread, NULL, g_astack, 0x10000, 0x2C, -2)) &&
        R_SUCCEEDED(threadStart(&g_ath))) {
        g_ath_started = 1;
    } else {
        g_audio_stage = 5;
    }

    Game g;
    memset(&g, 0, sizeof(g));
    g.bestOf = 5;
    reset_match(&g);
    voice_enqueue(VC_START);

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 k = padGetButtonsDown(&pad);

        if (k & HidNpadButton_Plus) break;

        int phase0 = g.phase;

        if (phase0 == PH_PLAY) {
            if (k & HidNpadButton_A)      add_point(&g, 0);
            else if (k & HidNpadButton_B) add_point(&g, 1);
        } else if (phase0 == PH_GAME) {
            if (k & (HidNpadButton_A | HidNpadButton_B)) next_game(&g);
        }

        if (k & HidNpadButton_X) undo(&g);
        if (k & HidNpadButton_Y) reset_points(&g);
        if (k & HidNpadButton_ZL) g_sfx_req = SFX_GP;        /* 试听音效 */
        if (k & HidNpadButton_ZR) voice_enqueue(VC_START);   /* 试听语音 */
        if (k & HidNpadButton_L) cycle_best_of(&g, -1);
        if (k & HidNpadButton_R) cycle_best_of(&g, +1);
        if (k & HidNpadButton_Minus) {
            int bo = g.bestOf;
            reset_match(&g);
            g.bestOf = bo;
            voice_enqueue(VC_START);
        }

        u32 stride_bytes = 0;
        u32 *fbuf = (u32 *)framebufferBegin(&fb, &stride_bytes);
        g_fb = fbuf;
        g_stride = stride_bytes / sizeof(u32);
        draw(&g);
        framebufferEnd(&fb);
    }

    g_audio_run = 0;
    if (g_ath_started) {
        threadWaitForExit(&g_ath);
        threadClose(&g_ath);
    }
    if (g_astack) free(g_astack);

    framebufferClose(&fb);
    return 0;
}
