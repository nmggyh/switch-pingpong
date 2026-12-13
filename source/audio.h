/*
 * audio.h — 音频输出（audout）+ 音效合成 + 中文语音播报队列
 */
#pragma once

#include <switch.h>
#include "voice_ids.h"

enum {
    SFX_NONE = -1,
    SFX_L = 0,      /* 左方得分 */
    SFX_R = 1,      /* 右方得分 */
    SFX_GP = 2,     /* 局点 */
    SFX_MP = 3,     /* 赛点 */
    SFX_GAME = 4,   /* 一局结束 */
    SFX_MATCH = 5,  /* 全场结束 */
    SFX_TICK = 6,   /* 局间倒计时滴答 */
    SFX_SWAP = 7,   /* 交换场地 */
    SFX_NAV = 8,    /* 菜单移动 */
    SFX_SET = 9,    /* 菜单确认 */
    SFX_SERVE = 10  /* 换发球 */
};

void audio_start(void);
void audio_shutdown(void);

int  audio_stage(void);     /* 0 未启动 1 就绪 2 init 失败 3 start 失败 4 送数据被拒 5 线程没起来 */
unsigned audio_err(void);
int  audio_played(void);
int  audio_rate(void);

void audio_sfx(int id);
void audio_set_volume(int level);           /* 0 静音  1 低  2 中  3 高 */
int  audio_busy(void);                      /* 队列里还有语音没播完 */
void audio_speak(int clip);                 /* 单段语音入队 */
void audio_speak_number(int n);             /* 0..21 用数字片段拼 */
void audio_speak_score(int a, int b);       /* 「九比七」/「十平」 */
void audio_clear(void);                     /* 清空队列（换场/重开时用） */
