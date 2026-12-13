/*
 * audio.c — 音频输出
 *
 * 两条线：
 *   1) 音效：正弦+包络运行时合成，零素材（得分、局点、赛点、滴答…）
 *   2) 语音：TTS 预生成 16k 单声道 PCM 嵌进 NRO，按队列顺序拼接播放
 *
 * 注意：audoutInitialize() 内部已经打开了默认输出设备（DeviceOut/48k/立体声/s16），
 * 绝对不能再调 audoutOpenAudioOut(NULL, NULL, ...) —— 传 NULL 会被内核判
 * 0xD401 invalid current memory。
 */
#include "audio.h"
#include "voice_data.h"

#include <math.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#define ARATE         48000
#define ABUF_SAMPLES  65536          /* 1.36s @48k，容得下最长的一句 */
#define ABUF_BYTES    (ABUF_SAMPLES * 4)

#define QSIZE 64                     /* 必须是 2 的幂 */
#define SQSIZE 8                     /* 音效队列，得分叮 + 换发球提示可能连着来 */

static s16 g_abuf[ABUF_SAMPLES * 2] __attribute__((aligned(0x1000)));
static AudioOutBuffer g_aob;

static volatile int g_sfxq[SQSIZE];
static volatile int g_sfx_head = 0, g_sfx_tail = 0;
static volatile int g_audio_ok = 0;
static volatile int g_audio_run = 1;
static volatile int g_audio_stage = 0;
static volatile unsigned g_audio_err = 0;
static volatile int g_audio_played = 0;
static volatile u32 g_rate = ARATE;
static volatile float g_vol_mul = 1.0f;

static volatile int g_vq[QSIZE];
static volatile int g_vq_head = 0, g_vq_tail = 0;

static Thread g_ath;
static u8 *g_astack = NULL;
static int g_ath_started = 0;

int audio_stage(void) { return g_audio_stage; }
unsigned audio_err(void) { return g_audio_err; }
int audio_played(void) { return g_audio_played; }
int audio_rate(void) { return (int)g_rate; }

void audio_set_volume(int level)
{
    static const float mul[4] = { 0.0f, 0.45f, 0.72f, 1.0f };
    if (level < 0) level = 0;
    if (level > 3) level = 3;
    g_vol_mul = mul[level];
    if (g_vol_mul <= 0.0f) audio_clear();
}

void audio_speak(int clip)
{
    if (clip < 0 || clip >= VOICE_COUNT) return;
    int nxt = (g_vq_head + 1) & (QSIZE - 1);
    if (nxt == g_vq_tail) return;    /* 满了就丢，绝不阻塞 UI */
    g_vq[g_vq_head] = clip;
    g_vq_head = nxt;
}

void audio_clear(void)
{
    g_vq_tail = g_vq_head;
    g_sfx_tail = g_sfx_head;
}

int audio_busy(void) { return g_vq_tail != g_vq_head; }

/* 0..21 用「十」和个位拼，避免为每个数字单独录音 */
void audio_speak_number(int n)
{
    if (n < 0) n = 0;
    if (n > 21) n = 21;

    if (n < 10) { audio_speak(VC_D0 + n); return; }
    if (n == 10) { audio_speak(VC_D10); return; }
    if (n < 20) {
        audio_speak(VC_D10);
        audio_speak(VC_D0 + (n - 10));
        return;
    }
    audio_speak(VC_D2);
    audio_speak(VC_D10);
    if (n % 10) audio_speak(VC_D0 + (n % 10));
}

void audio_speak_score(int a, int b)
{
    if (a == b) {
        audio_speak_number(a);
        audio_speak(VC_PING);
        return;
    }
    audio_speak_number(a);
    audio_speak(VC_BI);
    audio_speak_number(b);
}

/* ------------------------------------------------------------------ */
/*  合成                                                               */
/* ------------------------------------------------------------------ */

static void add_tone(int *pos, float freq, float dur, float vol)
{
    int rate = (int)g_rate;
    int n = (int)(dur * (float)rate);
    int start = *pos;
    int atk = (int)(0.006f * (float)rate);
    if (atk < 1) atk = 1;
    if (start >= ABUF_SAMPLES) return;

    for (int i = 0; i < n; i++) {
        int idx = start + i;
        if (idx >= ABUF_SAMPLES) break;
        float env;
        if (i < atk) {
            env = (float)i / (float)atk;
        } else {
            int tail = n - atk;
            float u = (tail > 0) ? (float)(i - atk) / (float)tail : 1.0f;
            env = 1.0f - u;
            env *= env;
        }
        float t = (float)i / (float)rate;
        float v = sinf(2.0f * 3.14159265f * freq * t) * env * vol * g_vol_mul;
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
    int gap = (int)g_rate / 100;      /* 10ms */

    switch (id) {
    case SFX_L:
        add_tone(&pos, 1244.5f, 0.13f, 0.20f);
        add_tone(&pos, 1864.7f, 0.06f, 0.08f);
        break;
    case SFX_R:
        add_tone(&pos, 830.6f, 0.13f, 0.20f);
        add_tone(&pos, 1244.5f, 0.06f, 0.08f);
        break;
    case SFX_GP:
        add_tone(&pos, 987.8f, 0.10f, 0.22f);
        pos += gap;
        add_tone(&pos, 1318.5f, 0.18f, 0.22f);
        break;
    case SFX_MP:
        add_tone(&pos, 987.8f, 0.09f, 0.22f);
        pos += gap;
        add_tone(&pos, 1318.5f, 0.09f, 0.22f);
        pos += gap;
        add_tone(&pos, 1760.0f, 0.22f, 0.24f);
        break;
    case SFX_GAME:
        add_tone(&pos, 784.0f, 0.10f, 0.22f);
        pos += gap;
        add_tone(&pos, 987.8f, 0.10f, 0.22f);
        pos += gap;
        add_tone(&pos, 1318.5f, 0.24f, 0.22f);
        break;
    case SFX_MATCH:
        add_tone(&pos, 659.3f, 0.10f, 0.20f);
        pos += gap;
        add_tone(&pos, 784.0f, 0.10f, 0.20f);
        pos += gap;
        add_tone(&pos, 987.8f, 0.10f, 0.20f);
        pos += gap;
        add_tone(&pos, 1318.5f, 0.14f, 0.22f);
        pos += gap;
        add_tone(&pos, 1760.0f, 0.34f, 0.24f);
        break;
    case SFX_TICK:
        add_tone(&pos, 1500.0f, 0.028f, 0.10f);
        break;
    case SFX_SWAP:
        add_tone(&pos, 740.0f, 0.09f, 0.18f);
        add_tone(&pos, 494.0f, 0.13f, 0.18f);
        break;
    case SFX_NAV:
        add_tone(&pos, 1100.0f, 0.025f, 0.10f);
        break;
    case SFX_SET:
        add_tone(&pos, 1400.0f, 0.05f, 0.14f);
        break;
    case SFX_SERVE:
        /* 换发球：两声轻快的「叩·叩」，和得分的音高区分开 */
        add_tone(&pos, 660.0f, 0.045f, 0.13f);
        pos += gap;
        add_tone(&pos, 880.0f, 0.055f, 0.13f);
        break;
    default:
        return 0;
    }
    return pos;
}

/* 16kHz 语音 → 设备采样率，线性插值 */
static int voice_to_buf(int id)
{
    if (id < 0 || id >= VOICE_COUNT) return 0;
    const short *src = g_voice[id];
    int n = g_voice_len[id];
    if (n < 2) return 0;

    const float step = (float)VOICE_RATE / (float)g_rate;
    float sp = 0.0f;
    int outn = 0;

    while (outn < ABUF_SAMPLES) {
        int i = (int)sp;
        if (i >= n - 1) break;
        float fr = sp - (float)i;
        int v = (int)(((float)src[i] * (1.0f - fr) + (float)src[i + 1] * fr) * g_vol_mul);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        s16 sv = (s16)v;
        g_abuf[outn * 2 + 0] = sv;
        g_abuf[outn * 2 + 1] = sv;
        outn++;
        sp += step;
    }
    return outn;
}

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
        /* 音效优先：得分/换发球要立刻响，不能等语音念完 */
        if (g_sfx_tail != g_sfx_head) {
            int id = g_sfxq[g_sfx_tail];
            g_sfx_tail = (g_sfx_tail + 1) & (SQSIZE - 1);

            memset(g_abuf, 0, (size_t)ABUF_SAMPLES * 4);
            int n = synth_sfx(id);
            if (n > 0) audio_send(n);
            continue;
        }

        if (g_vq_tail != g_vq_head) {
            int id = g_vq[g_vq_tail];
            g_vq_tail = (g_vq_tail + 1) & (QSIZE - 1);

            memset(g_abuf, 0, (size_t)ABUF_SAMPLES * 4);
            int n = voice_to_buf(id);
            if (n > 0) audio_send(n);
            continue;
        }

        svcSleepThread(1000000ULL);
    }

    audoutStopAudioOut();
    audoutExit();
    g_audio_ok = 0;
}

void audio_sfx(int id)
{
    if (id < 0) return;
    int nxt = (g_sfx_head + 1) & (SQSIZE - 1);
    if (nxt == g_sfx_tail) return;
    g_sfxq[g_sfx_head] = id;
    g_sfx_head = nxt;
}

void audio_start(void)
{
    /* 页对齐的独立栈：threadCreate 对栈有对齐要求 */
    g_astack = (u8 *)memalign(0x1000, 0x10000);
    if (g_astack &&
        R_SUCCEEDED(threadCreate(&g_ath, audio_thread, NULL, g_astack, 0x10000, 0x2C, -2)) &&
        R_SUCCEEDED(threadStart(&g_ath))) {
        g_ath_started = 1;
    } else {
        g_audio_stage = 5;
    }
}

void audio_shutdown(void)
{
    g_audio_run = 0;
    if (g_ath_started) {
        threadWaitForExit(&g_ath);
        threadClose(&g_ath);
        g_ath_started = 0;
    }
    if (g_astack) { free(g_astack); g_astack = NULL; }
}
