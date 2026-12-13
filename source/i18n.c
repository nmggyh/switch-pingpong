/*
 * i18n.c — 中英双语文案表（顺序必须与 i18n.h 的枚举一致）
 */
#include "i18n.h"

#include <stddef.h>

typedef struct { const char *cn; const char *en; } Str;

static const Str g_str[STR_CNT] = {
    /* 0  STR_TITLE        */ { "乒乓球计分板", "PING PONG" },
    /* 1  STR_LEFT         */ { "左方", "LEFT" },
    /* 2  STR_RIGHT        */ { "右方", "RIGHT" },
    /* 3  STR_SERVE_FMT    */ { "%s 发球", "%s serves" },
    /* 4  STR_GAME_PT      */ { "局点", "GAME POINT" },
    /* 5  STR_MATCH_PT     */ { "赛点", "MATCH POINT" },
    /* 6  STR_GAME_END     */ { "第 %d 局结束", "GAME %d OVER" },
    /* 7  STR_TAKES_GAME   */ { "拿下本局", "takes this game" },
    /* 8  STR_MATCH_END    */ { "比赛结束", "MATCH OVER" },
    /* 9  STR_WINS         */ { "获胜", "wins" },
    /* 10 STR_GAMES_FMT    */ { "局数 %d - %d", "Games %d - %d" },
    /* 11 STR_PRESS_A      */ { "按 A 继续", "Press A" },
    /* 12 STR_SWAP         */ { "交换场地", "CHANGE ENDS" },
    /* 13 STR_BREAK        */ { "局间休息", "BREAK" },
    /* 14 STR_SEC_FMT      */ { "%d 秒", "%d s" },
    /* 15 STR_BREAK_OVER   */ { "休息结束", "Break over" },
    /* 16 STR_CONFIRM_HINT */ { "再按一次确认", "Tap again" },
    /* 17 STR_SETUP        */ { "比赛设置", "MATCH SETUP" },
    /* 18 STR_MODE         */ { "模式", "Mode" },
    /* 19 STR_SINGLE       */ { "单打", "Singles" },
    /* 20 STR_DOUBLE       */ { "双打", "Doubles" },
    /* 21 STR_BESTOF       */ { "局数", "Best of" },
    /* 22 STR_TARGET       */ { "分制", "Points" },
    /* 23 STR_HANDICAP     */ { "让分", "Handicap" },
    /* 24 STR_NAME_L       */ { "左方名字", "Left name" },
    /* 25 STR_NAME_R       */ { "右方名字", "Right name" },
    /* 26 STR_NAME_L2      */ { "左方搭档", "Left partner" },
    /* 27 STR_NAME_R2      */ { "右方搭档", "Right partner" },
    /* 28 STR_THEME        */ { "主题", "Theme" },
    /* 29 STR_DARK         */ { "深色", "Dark" },
    /* 30 STR_LIGHT        */ { "浅色", "Light" },
    /* 31 STR_PALETTE      */ { "配色", "Colors" },
    /* 32 STR_PA_RB        */ { "红蓝", "Red-Blue" },
    /* 33 STR_PA_OG        */ { "橙绿", "Orange-Green" },
    /* 34 STR_PA_PY        */ { "紫黄", "Purple-Yellow" },
    /* 35 STR_LANG         */ { "语言", "Language" },
    /* 36 STR_LANG_CN      */ { "中文", "中文" },
    /* 37 STR_LANG_EN      */ { "English", "English" },
    /* 38 STR_VOICE        */ { "播报", "Voice" },
    /* 39 STR_V_ALL        */ { "每分", "Every point" },
    /* 40 STR_V_KEY        */ { "换发球时报分", "Each serve change" },
    /* 41 STR_V_OFF        */ { "关", "Off" },
    /* 42 STR_CONFIRM      */ { "防误触", "Tap-twice" },
    /* 43 STR_ON           */ { "开", "On" },
    /* 44 STR_OFF          */ { "关", "Off" },
    /* 45 STR_SWAPKEY      */ { "换边按键", "Swap keys" },
    /* 46 STR_FOLLOW_SCREEN*/ { "跟屏幕", "Follow screen" },
    /* 47 STR_FOLLOW_PLAYER*/ { "跟选手", "Follow player" },
    /* 48 STR_BURNIN       */ { "防烧屏", "Anti burn-in" },
    /* 49 STR_START        */ { "开始比赛", "START MATCH" },
    /* 50 STR_QUIT         */ { "退出", "Quit" },
    /* 51 STR_BACK         */ { "返回", "Back" },
    /* 52 STR_STATS        */ { "赛后统计", "MATCH STATS" },
    /* 53 STR_EXPORT       */ { "X 导出 CSV", "X  export CSV" },
    /* 54 STR_SAVED        */ { "已保存到 SD 卡", "Saved to SD card" },
    /* 55 STR_NOSD         */ { "SD 卡不可用", "SD card unavailable" },
    /* 56 STR_REPLAY       */ { "再来一场", "New match" },
    /* 57 STR_HINT_SETUP   */ { "↑↓ 选择   ←→ 调整   A 开始   + 退出",
                               "UP/DOWN select  LEFT/RIGHT change  A start  + quit" },
    /* 58 STR_HINT_PLAY    */ { "A / B 加分   X 撤销   Y 本局   − 重开   + 退出",
                               "A / B point  X undo  Y reset  − restart  + quit" },
    /* 59 STR_HINT_MATCH   */ { "Y 统计    − 重开    + 退出",
                               "Y stats    − restart    + quit" },
    /* 60 STR_HINT_STATS   */ { "X 导出   B 返回   A 再来一场",
                               "X export   B back   A new match" },
    /* 61 STR_SCORES       */ { "各局比分", "Game scores" },
    /* 62 STR_TOTAL_FMT    */ { "共 %d 分", "%d points" },
    /* 63 STR_HANDI_FMT    */ { "+%d", "+%d" },
    /* 64 STR_SWAPPED      */ { "已换边", "Swapped" },
    /* 65 STR_GAME_FMT     */ { "第 %d 局", "GAME %d" },
    /* 66 STR_POINTS_FMT   */ { "%d 分制", "%d POINTS" },
    /* 67 STR_NO_PAD       */ { "手柄未连接 · 可用触屏", "NO CONTROLLER · touch works" },
    /* 68 STR_SERVE_TAG    */ { "发球", "SERVE" },
    /* 69 STR_SD_ERR       */ { "SD 错误 0x%08X", "SD error 0x%08X" }
};

static int g_lang = 0;

void i18n_set(int lang) { g_lang = (lang == 1) ? 1 : 0; }
int  i18n_get(void) { return g_lang; }

const char *T(int id)
{
    if (id < 0 || id >= STR_CNT) return "";
    return g_lang ? g_str[id].en : g_str[id].cn;
}
