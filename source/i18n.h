/*
 * i18n.h — 中英双语文案
 */
#pragma once

enum {
    STR_TITLE = 0,
    STR_LEFT, STR_RIGHT,
    STR_SERVE_FMT,            /* "%s 发球" */
    STR_GAME_PT, STR_MATCH_PT,
    STR_GAME_END,             /* "第 %d 局结束" */
    STR_TAKES_GAME,
    STR_MATCH_END,
    STR_WINS,
    STR_GAMES_FMT,            /* "局数 %d - %d" */
    STR_PRESS_A,
    STR_SWAP, STR_BREAK, STR_SEC_FMT, STR_BREAK_OVER,
    STR_CONFIRM_HINT,
    STR_SETUP,
    STR_MODE, STR_SINGLE, STR_DOUBLE,
    STR_BESTOF, STR_TARGET, STR_HANDICAP,
    STR_NAME_L, STR_NAME_R, STR_NAME_L2, STR_NAME_R2,
    STR_THEME, STR_DARK, STR_LIGHT,
    STR_PALETTE, STR_PA_RB, STR_PA_OG, STR_PA_PY,
    STR_LANG, STR_LANG_CN, STR_LANG_EN,
    STR_VOICE, STR_V_ALL, STR_V_KEY, STR_V_OFF,
    STR_CONFIRM, STR_ON, STR_OFF,
    STR_SWAPKEY, STR_FOLLOW_SCREEN, STR_FOLLOW_PLAYER,
    STR_BURNIN,
    STR_START, STR_QUIT, STR_BACK, STR_STATS,
    STR_EXPORT, STR_SAVED, STR_NOSD,
    STR_REPLAY,
    STR_HINT_SETUP, STR_HINT_PLAY, STR_HINT_MATCH, STR_HINT_STATS,
    STR_SCORES, STR_TOTAL_FMT,
    STR_HANDI_FMT,            /* "+%d" */
    STR_SWAPPED,
    STR_GAME_FMT,             /* "第 %d 局" */
    STR_POINTS_FMT,           /* "%d 分制" */
    STR_NO_PAD,
    STR_SERVE_TAG,            /* "发球" */
    STR_SD_ERR,               /* "SD 错误 0x%08X" */
    STR_CNT
};

void i18n_set(int lang);
int  i18n_get(void);
const char *T(int id);
