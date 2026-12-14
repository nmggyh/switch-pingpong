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
#include "pinyin_data.h"

#define W 1280
#define H 720

/* ------------------------------------------------------------------ */
/*  设置                                                               */
/* ------------------------------------------------------------------ */

#define NAME_MAX 24

typedef struct {
    int mode, bestOf, target;
    int handi[2];
    int nameIdx[4];
    char names[4][NAME_MAX];   /* 自定义姓名（拼音录入），空则用预设名册 */
    int theme, palette, lang;
    int voiceMode;      /* 0 每分  1 关键分  2 关 */
    int confirm;        /* 0 关  1 双击确认 */
    int swapFollow;     /* 0 跟屏幕  1 跟选手 */
    int burnin;
    int volume;         /* 0 关  1 低  2 中  3 高 */
    int vibrate;        /* 0 关  1 低  2 中  3 高 */
    int contrast;       /* 0 普通  1 高对比 */
    int colorSel[2];    /* 队色在色板中的下标，-1 = 跟随主题配色 */
    int prematch;       /* 1 = 开赛前走选色/猜先流程 */
    int scoreStyle;     /* 比分样式 0 数码管 1 大数字 2 翻页牌 3 卡片局分 4 极简 */
} Settings;

typedef struct { u32 bg, panel, panel2, text, muted, p1, p2, serve, shadow; } Theme;

static const char *ROSTER[] = {
    "左方", "右方", "张三", "李四", "王五", "赵六", "陈七", "周八", "吴九", "郑十"
};
#define ROSTER_N ((int)(sizeof(ROSTER) / sizeof(ROSTER[0])))

static Settings S;
static Theme TH;
static Game G;

enum { SCR_SETUP = 0, SCR_PLAY, SCR_STATS, SCR_NAME, SCR_PREMATCH };

static int g_screen = SCR_SETUP;
static int g_frame = 0;
static int g_muted = 0;             /* L+R 快捷静音，不写入配置 */

/* 计时 / 提示 */
static u64 g_swap_at = 0;
static u64 g_break_at = 0;
static int g_tick_sec = 99;
static u64 g_last_point = 0;
static int g_last_pt_team = -1;       /* 最近得分方：翻页牌动效用 */
static u64 g_serve_flash_until = 0;   /* 换发球高亮截止 */
static int g_pend_team = -1;
static u64 g_pend_at = 0;
static int g_msg_id = -1;
static int g_saved = 0;

/* 逐分明细查看：0 关  1 比赛中覆盖层  2 赛后清单视图 */
static int g_detail = 0;
static int g_detail_page = 0;
static int g_detail_sel = 0;        /* 回退选中行（页内） */

/* 暂停（白牌）：场级状态 */
static int g_pause_active = 0;
static int g_pause_by = -1;
static u64 g_pause_start = 0;
static int g_pause_tick = 99;

/* 赛前流程：选队色 → 猜先 → 选择权 */
enum { PM_COLOR = 0, PM_TOSS, PM_TOSS_ANIM, PM_CHOICE, PM_SIDE, PM_SERVE, PM_DBL };

static int g_pm_step = PM_COLOR;
static int g_pm_color_slot = 0;    /* 0 左队  1 右队 */
static int g_pm_guess_team = 0;    /* 谁猜先 */
static int g_pm_guess_face = 0;    /* 猜 0 正 / 1 反 */
static int g_pm_face = 0;          /* 抛球结果 */
static int g_pm_winner = 0;        /* 猜先胜者 */
static int g_pm_choice = 0;        /* 胜者选择：0 发球 1 接发球 2 选边 */
static int g_pm_side_sel = 0;      /* 0 左边 1 右边 */
static int g_pm_side_chooser = 0;  /* 谁在选边 */
static int g_pm_serve_sel = 0;     /* 0 先发球 1 先接发球 */
static int g_pm_serve_chooser = 0; /* 谁在选发球 */
static int g_pm_need_serve = 0;    /* 胜者选了边，接着由对方选发球 */
static int g_pm_dbl_sel = 0;       /* 双打：队内第几位先发 */
static int g_pm_left_team = 0;     /* 开局显示在左边的一方 */
static int g_pm_first_server = 0;  /* 开局先发球的一方 */
static u64 g_pm_anim_at = 0;

/* 设置页选中的模板槽 0..2 */
static int g_preset_sel = 0;
static int g_msg_timer = 0;         /* 临时消息剩余帧 */

/* 拼音姓名编辑 */
static int g_edit_slot = 0;      /* 正在编辑 names[] 的哪个槽 */
static char g_edit_name[NAME_MAX];
static char g_py[16];            /* 当前拼音缓冲（小写字母） */
static int g_py_len = 0;
static int g_py_row = 0, g_py_col = 0;  /* QWERTY 键盘光标 */
static int g_cand_page = 0;
static int g_cand_sel = 0;
static int g_edit_mode = 0;      /* 0 输拼音  1 选汉字 */

/* 设置页 */
static int g_row = 0, g_row_top = 0;

/* 手柄 */
static PadState g_pad;
static int g_was_conn = 1;

static int g_fb_w = 1280, g_fb_h = 720;

static u64 now_ms(void) { return svcGetSystemTick() / 19200ULL; }

static void settings_save(void);
static const char *player_name(int slot);
static void match_begin(void);
static void match_prepare(void);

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
    S.volume = 3;
    S.vibrate = 2;
    S.contrast = 0;
    S.colorSel[0] = S.colorSel[1] = -1;   /* 跟随主题配色 */
    S.prematch = 1;
    S.scoreStyle = 0;
}

/* 队色板：6 个主色 + 白（白球比赛选白会给出提示） */
#define COLOR_N 7

static u32 color_pick(int i)
{
    static const u32 dark[COLOR_N] = {
        GFX_RGB(255, 77, 77),   /* 红 */
        GFX_RGB(52, 211, 255),  /* 蓝 */
        GFX_RGB(255, 150, 60),  /* 橙 */
        GFX_RGB(48, 205, 140),  /* 绿 */
        GFX_RGB(186, 120, 255), /* 紫 */
        GFX_RGB(255, 214, 64),  /* 黄 */
        GFX_RGB(245, 245, 245)  /* 白 */
    };
    static const u32 light[COLOR_N] = {
        GFX_RGB(206, 40, 40),
        GFX_RGB(0, 124, 168),
        GFX_RGB(198, 100, 0),
        GFX_RGB(0, 132, 84),
        GFX_RGB(124, 60, 196),
        GFX_RGB(166, 124, 0),
        GFX_RGB(150, 150, 150)
    };
    if (i < 0 || i >= COLOR_N) return TH.text;
    return S.theme ? light[i] : dark[i];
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

    if (S.contrast) {
        if (S.theme == 0) {
            TH.bg = GFX_RGB(0, 0, 0);
            TH.panel = GFX_RGB(12, 12, 12);
            TH.panel2 = GFX_RGB(64, 64, 64);
            TH.text = GFX_RGB(255, 255, 255);
            TH.muted = GFX_RGB(200, 200, 200);
        } else {
            TH.bg = GFX_RGB(255, 255, 255);
            TH.panel = GFX_RGB(255, 255, 255);
            TH.panel2 = GFX_RGB(176, 176, 176);
            TH.text = GFX_RGB(0, 0, 0);
            TH.muted = GFX_RGB(48, 48, 48);
        }
        TH.p1 = GFX_RGB(255, 64, 64);
        TH.p2 = GFX_RGB(0, 190, 255);
        TH.serve = GFX_RGB(255, 236, 0);
    }

    /* 队色优先：赛前选定的颜色覆盖主题配色（-1 时继续跟随主题） */
    if (S.colorSel[0] >= 0 && S.colorSel[0] < COLOR_N) TH.p1 = color_pick(S.colorSel[0]);
    if (S.colorSel[1] >= 0 && S.colorSel[1] < COLOR_N) TH.p2 = color_pick(S.colorSel[1]);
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

/* 只负责把幅度发给手柄，允许 amp=0 —— 停止必须真正发出去，否则马达一直转 */
static void vib_send(float amp)
{
    if (g_vib_n <= 0) return;
    if (amp < 0.0f) amp = 0.0f;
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
    static const float lvl[4] = { 0.0f, 0.40f, 0.70f, 1.0f };
    if (g_vib_n <= 0) return;
    amp *= lvl[S.vibrate & 3];   /* 档位关时发 0，同样会安排一次停止 */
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

/* 赛后摘要指标：直接从逐分明细算，不改明细结构、不加时间戳 */
typedef struct {
    int run[2], runCur[2], runTeam, lastGame;
    int keyWon[2], keyTotal;
    int srvWon[2], srvTotal[2];
    int deuceWon[2], deuceTotal;
} MatchStats;

static void stats_compute(const Game *g, MatchStats *st)
{
    memset(st, 0, sizeof(*st));
    st->runTeam = -1;
    st->lastGame = -1;
    int keyAt = g->target - 1;

    for (int i = 0; i < g->logLen; i++) {
        const PointLog *p = &g->log[i];
        int team = p->team;
        int srv = p->server;
        int before0 = (int)p->s0 - (team == 0 ? 1 : 0);
        int before1 = (int)p->s1 - (team == 1 ? 1 : 0);

        if (p->game != st->lastGame) {
            st->run[0] = st->run[1] = 0;
            st->runCur[0] = st->runCur[1] = 0;
            st->runTeam = -1;
            st->lastGame = p->game;
        }
        if (st->runTeam == team) st->runCur[team]++;
        else { st->runCur[team] = 1; st->runTeam = team; }
        if (st->runCur[team] > st->run[team]) st->run[team] = st->runCur[team];

        if (srv >= 0 && srv <= 1) {
            st->srvTotal[srv]++;
            if (srv == team) st->srvWon[srv]++;
        }

        int deuce = (before0 >= keyAt && before1 >= keyAt);
        if (deuce) {
            st->deuceWon[team]++;
            st->deuceTotal++;
        } else if ((before0 >= keyAt || before1 >= keyAt) &&
                   abs(before0 - before1) <= 1) {
            st->keyWon[team]++;
            st->keyTotal++;
        }
    }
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

/* 顶部临时提示（模板已保存、暂停次数用完等），由 g_msg_timer 控制显示时长 */
static void draw_toast(void)
{
    int tw, x;
    if (g_msg_timer <= 0 || g_msg_id < 0) return;
    tw = gfx_text_w(20, T(g_msg_id));
    x = W / 2 - (tw + 36) / 2;
    chip(x, 30, T(g_msg_id), 20, TH.bg, TH.serve);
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
    if (g_muted) chip(240, 12, T(STR_MUTED), 18, TH.bg, TH.serve);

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

/* 比分数字：按 S.scoreStyle 分支。sx/sy 为区域左上，dw/dh 为单个数字格，gap 为间距。
   accent 为本队色；flip_team>=0 且刚得分时翻页牌播放翻页动效。 */
static void draw_score_digits(int score, int sx, int sy, int dw, int dh, int gap,
                              u32 accent, int flip)
{
    int d0 = score / 10, d1 = score % 10;
    int st = S.scoreStyle;

    if (st == 1 || st == 3 || st == 4) {
        /* 矢量大数字 / 卡片局分：用粗体字形，字号按格高给 */
        int sz = dh * 72 / 100;
        if (sz > 150) sz = 150;
        char b[8];
        int cy = sy + (dh - sz) / 2 - 4;
        if (st == 3) {   /* 卡片：先垫一层深色卡 */
            gfx_round(sx - 8, sy + 4, dw * 2 + gap + 16, dh - 8, 16, TH.panel2);
        }
        snprintf(b, sizeof(b), "%d", d0);
        gfx_text_c(sx + dw / 2, cy, sz, b, accent);
        snprintf(b, sizeof(b), "%d", d1);
        gfx_text_c(sx + dw + gap + dw / 2, cy, sz, b, accent);
    } else if (st == 2) {
        /* 翻页记分牌：每格画翻页卡，中间一条翻页缝，得分翻动 */
        int i, x[2], dig[2];
        dig[0] = d0; dig[1] = d1; x[0] = sx; x[1] = sx + dw + gap;
        for (i = 0; i < 2; i++) {
            int deg = flip ? (int)(38 * (float)(now_ms() % 260) / 260.0f) : 0;
            int hh = dh - deg;
            int yy = sy + (dh - hh) / 2;
            char b[8];
            gfx_round(x[i] + 2, yy + 3, dw - 4, hh, 12, TH.shadow);
            gfx_round(x[i], yy, dw - 4, hh, 12, TH.panel2);
            gfx_outline(x[i], yy, dw - 4, hh, 2, accent);
            gfx_rect(x[i] + 4, yy + hh / 2 - 2, dw - 12, 4, TH.bg);  /* 翻页缝 */
            snprintf(b, sizeof(b), "%d", dig[i]);
            gfx_text_c(x[i] + (dw - 4) / 2, yy + (hh - dh * 62 / 100) / 2,
                       dh * 62 / 100, b, accent);
        }
    } else {
        /* 数码管（默认） */
        gfx_7seg(sx, sy, dw, dh, d0, accent, TH.panel2);
        gfx_7seg(sx + dw + gap, sy, dw, dh, d1, accent, TH.panel2);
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

    {
        int flip = (S.scoreStyle == 2 && g_last_pt_team == team &&
                    now_ms() - g_last_point < 260) ? 1 : 0;
        draw_score_digits(g->s[team], sx, sy, dw, dh, gap, accent, flip);
    }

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

/* 发球条：谁发、谁接、发哪边、本轮还剩几个发球，一眼看全 */
static void draw_serve_bar(const Game *g)
{
    int srv, rcv, team, pw, px, left, n, i;
    int bar_y = 476, bh = 78, cy;
    int flash;
    char b[128];

    if (g->phase != PH_PLAY) return;

    srv = game_serving_player(g);
    rcv = game_receiving_player(g);
    team = game_serving_team(g);
    left = (team == game_left_team(g));
    flash = (now_ms() < g_serve_flash_until);

    snprintf(b, sizeof(b), T(STR_SERVE_FMT), g->name[srv]);
    if (g->mode == MODE_DOUBLE) {
        char tmp[128];
        strcat(b, "  ·  ");
        snprintf(tmp, sizeof(tmp), T(STR_RECEIVE_FMT), g->name[rcv]);
        strcat(b, tmp);
    }

    pw = gfx_text_w(24, b) + 250;
    if (pw > 940) pw = 940;
    if (pw < 560) pw = 560;
    px = (W - pw) / 2;
    cy = bar_y + bh / 2;

    gfx_round_a(px + 4, bar_y + 8, pw, bh, 34, TH.shadow, 70);
    gfx_round(px, bar_y, pw, bh, 34, TH.serve);
    gfx_round(px + 3, bar_y + 3, pw - 6, bh - 6, 31, TH.panel);
    if (flash) gfx_outline(px, bar_y, pw, bh, 3, TH.serve);

    gfx_text_c(W / 2, bar_y + 14, 24, b, TH.serve);

    /* 第二行：本轮剩余发球数 */
    n = game_serve_block(g);
    if (n > 2) n = 2;
    if (n < 1) n = 1;
    {
        int used = game_serve_left(g);
        int used_now = n - used;
        if (used_now < 0) used_now = 0;
        char left_s[48];
        int tw, total, sx;
        snprintf(left_s, sizeof(left_s), T(STR_SERVE_LEFT_FMT), used);
        tw = gfx_text_w(18, left_s);                       /* 文字实际宽度 */
        total = tw + 12 + (n - 1) * 22 + 14;               /* 文字 + 间距 + 圆点组 */
        sx = W / 2 - total / 2;                            /* 整组一起居中，杜绝重叠 */
        gfx_text(sx, bar_y + 46, 18, left_s, TH.muted);
        for (i = 0; i < n; i++) {
            u32 c = (i >= used_now) ? TH.serve : TH.panel2;
            gfx_round(sx + tw + 12 + i * 22, bar_y + 48, 14, 14, 7, c);
        }
    }

    /* 箭头指向发球的那一侧 */
    if (left) tri(px + 34, cy - 11, 18, 22, -1, TH.serve);
    else      tri(px + pw - 52, cy - 11, 18, 22, 1, TH.serve);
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

/* 面板角上的白牌小标：亮白 = 暂停可用，灰 = 已用 */
static void draw_pause_badge(const Game *g, int team, int x, int y)
{
    int used = g->pauseUsed[team] ? 1 : 0;
    u32 card = used ? TH.panel2 : GFX_RGB(245, 245, 245);
    u32 txt  = used ? TH.muted  : GFX_RGB(30, 30, 30);
    gfx_round(x, y, 30, 38, 6, card);
    gfx_text_c(x + 15, y + 8, 18, "白", txt);
}

/* 暂停覆盖层：白牌 + 请求方 + 60 秒倒计时 */
static void draw_pause(const Game *g)
{
    int remain = 60 - (int)((now_ms() - g_pause_start) / 1000);
    int cw = 660, ch = 400, cx, cy;
    char b[96];
    int team = g_pause_by;
    const char *who = (team >= 0)
        ? g->name[g->mode == MODE_DOUBLE ? team * 2 : team] : "";

    if (remain < 0) remain = 0;
    cx = (W - cw) / 2;
    cy = (H - ch) / 2;

    gfx_rect_a(0, 0, W, H, TH.bg, 205);
    gfx_round(cx, cy, cw, ch, 26, TH.panel);
    gfx_round(cx, cy, cw, 8, 4, TH.serve);

    /* 白牌 */
    {
        int cardw = 130, cardh = 168, cardx = cx + 56, cardy = cy + 92;
        gfx_round(cardx, cardy, cardw, cardh, 14, GFX_RGB(245, 245, 245));
        gfx_text_c(cardx + cardw / 2, cardy + 52, 44, T(STR_WHITE_CARD), GFX_RGB(28, 28, 28));
    }

    /* 请求方 */
    snprintf(b, sizeof(b), T(STR_PAUSE_BY), who);
    gfx_text(cx + 232, cy + 96, 34, b, team == 0 ? TH.p1 : TH.p2);

    /* 倒计时大数字 */
    snprintf(b, sizeof(b), "%d", remain);
    gfx_text(cx + 232, cy + 168, 96, b, remain <= 10 ? TH.serve : TH.text);
    gfx_text(cx + 232 + gfx_text_w(96, b) + 16, cy + 236, 24, "s", TH.muted);

    gfx_text_c(cx + cw / 2, cy + ch - 40, 18, T(STR_PAUSE_HINT), TH.muted);
}

/* 极简比分样式：整屏一个横条，左大比分 : 右大比分，远距离一眼可读 */
static void draw_minimal_score(const Game *g, int srv, int playing, int left)
{
    int bw = W - 80, bx = 40, by = 118, bh = 358;
    int lteam = left, rteam = 1 - left;
    u32 lc = (lteam == 0) ? TH.p1 : TH.p2;
    u32 rc = (rteam == 0) ? TH.p1 : TH.p2;
    char b[32];
    int cy, dsz = 150;

    gfx_round_a(bx + 4, by + 8, bw, bh, 24, TH.shadow, S.theme ? 40 : 90);
    gfx_round(bx, by, bw, bh, 26, TH.panel);
    if (playing) {
        gfx_outline(bx, by, bw, bh, 3, TH.serve);   /* 底边中性，具体谁发用下方色条 */
    }

    /* 谁发球：横条下方一条队伍色高亮 */
    if (playing) {
        int srv_left = (srv == lteam);
        gfx_round(srv_left ? bx + 20 : W / 2 + 20, by + bh - 24,
                  bw / 2 - 40, 8, 4, (srv == 0) ? TH.p1 : TH.p2);
    }

    /* 队名（顶部两侧） */
    panel_names(g, lteam, bx + 40, by + 26, 26);
    {
        char rn[128];
        int srvp = game_serving_player(g);
        int srvt = game_team_of_player(srvp);
        int cnt = (g->mode == MODE_DOUBLE) ? 2 : 1;
        int cx = W / 2 + 40;
        rn[0] = 0;
        for (int k = 0; k < cnt; k++) {
            int idx = rteam * 2 + k;
            if (g->mode == MODE_SINGLE) idx = rteam;
            strcat(rn, g->name[idx]);
            if (k + 1 < cnt) strcat(rn, " / ");
        }
        gfx_text_r(W - 40, by + 26, 26, rn, (srvt == rteam) ? TH.serve : rc);
    }

    /* 大比分：左 / 右 两位，各占一块 */
    cy = by + 92;
    snprintf(b, sizeof(b), "%02d", g->s[lteam]);
    gfx_text_c(bx + bw / 4, cy, dsz, b, lc);
    snprintf(b, sizeof(b), "%02d", g->s[rteam]);
    gfx_text_c(bx + bw * 3 / 4, cy, dsz, b, rc);
    gfx_text_c(W / 2, cy + dsz / 2 - 20, 90, ":", TH.muted);

    /* 局点 / 赛点：呼吸脉冲，挂在对应半区 */
    if (g->phase == PH_PLAY) {
        int teams[2] = { lteam, rteam };
        for (int i = 0; i < 2; i++) {
            int t = teams[i];
            const char *tag = NULL;
            u32 col = TH.serve;
            if (game_is_match_point(g, t)) tag = T(STR_MATCH_PT);
            else if (game_is_game_point(g, t)) { tag = T(STR_GAME_PT); col = TH.text; }
            if (tag) {
                float ph = (float)(now_ms() % 900) / 900.0f;
                float k = 0.5f + 0.5f * sinf(ph * 6.2831853f);
                int a = 30 + (int)(48.0f * k);
                int cw2 = gfx_text_w(24, tag) + 36;
                int ccx = i == 0 ? bx + bw / 4 : bx + bw * 3 / 4;
                gfx_round_a(ccx - cw2 / 2, cy + dsz + 6, cw2, 40, 20, col, a);
                gfx_text_c(ccx, cy + dsz + 12, 24, tag, col);
            }
        }
    }

    /* 局数圆点 */
    {
        int need = game_games_needed(g);
        int x0 = bx + bw / 4 - need * 12;
        for (int k = 0; k < need; k++)
            gfx_round(x0 + k * 24, by + bh - 56, 14, 14, 7,
                      (k < g->games[lteam]) ? lc : TH.panel2);
        x0 = bx + bw * 3 / 4 - need * 12;
        for (int k = 0; k < need; k++)
            gfx_round(x0 + k * 24, by + bh - 56, 14, 14, 7,
                      (k < g->games[rteam]) ? rc : TH.panel2);
    }

    draw_pause_badge(g, lteam, bx + bw / 2 - 74, by + bh - 56);
    draw_pause_badge(g, rteam, bx + bw / 2 + 40, by + bh - 56);
}

static void draw_play(const Game *g)
{
    int srv = game_serving_team(g);
    int playing = (g->phase == PH_PLAY);
    int left = game_left_team(g);

    gfx_clear(TH.bg);
    draw_topbar(g);

    if (S.scoreStyle == 4) {
        draw_minimal_score(g, srv, playing, left);
    } else {
        draw_panel(g, left,     40, 106, 580, 370, playing && srv == left);
        draw_panel(g, 1 - left, 660, 106, 580, 370, playing && srv != left);
        draw_pause_badge(g, left,     40 + 580 - 52, 106 + 370 - 56);
        draw_pause_badge(g, 1 - left, 660 + 580 - 52, 106 + 370 - 56);
    }

    draw_serve_bar(g);

    /* 只有相对开局朝向真的换过边，才提示「已交换场地」 */
    if (g->flip != (g->startFlip ? 1 : 0))
        chip(40, 500, T(STR_SWAPPED), 16, TH.bg, TH.serve);

    gfx_rect(40, 574, W - 80, 2, TH.panel2);
    gfx_text_c(W / 2, 594, 18, T(STR_HINT_PLAY), TH.muted);

    if (S.confirm && g_pend_team >= 0 && now_ms() - g_pend_at < 1500) {
        int lft = team_left(g);
        int x = (g_pend_team == lft) ? 40 : 660;
        chip(x + 300, 110, T(STR_CONFIRM_HINT), 16, TH.bg, TH.serve);
    }

    draw_toast();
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
    R_THEME, R_PALETTE, R_LANG, R_VOICE, R_VOLUME, R_VIBRATE,
    R_CONFIRM, R_SWAPKEY, R_BURNIN, R_CONTRAST,
    R_SCORE_STYLE, R_PREMATCH,
    R_PRESET,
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
    out[n++] = R_VOLUME;
    out[n++] = R_VIBRATE;
    out[n++] = R_CONFIRM;
    out[n++] = R_SWAPKEY;
    out[n++] = R_BURNIN;
    out[n++] = R_CONTRAST;
    out[n++] = R_SCORE_STYLE;
    out[n++] = R_PREMATCH;
    out[n++] = R_PRESET;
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
    case R_VOLUME:
        S.volume = (S.volume + dir + 4) % 4;
        audio_set_volume(g_muted ? 0 : S.volume);
        break;
    case R_VIBRATE:
        S.vibrate = (S.vibrate + dir + 4) % 4;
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
    case R_CONTRAST:
        S.contrast = S.contrast ? 0 : 1;
        break;
    case R_SCORE_STYLE:
        S.scoreStyle = (S.scoreStyle + dir + 5) % 5;
        break;
    case R_PREMATCH:
        S.prematch = S.prematch ? 0 : 1;
        break;
    case R_PRESET:
        g_preset_sel = (g_preset_sel + dir + 3) % 3;
        break;
    default:
        break;
    }

    if (np) {
        *np = (*np + dir + ROSTER_N) % ROSTER_N;
    }
    theme_apply();
    settings_save();
}

static void row_label(int row, char *buf, int n)
{
    switch (row) {
    case R_MODE:    snprintf(buf, (size_t)n, "%s", T(STR_MODE)); break;
    case R_BESTOF:  snprintf(buf, (size_t)n, "%s", T(STR_BESTOF)); break;
    case R_TARGET:  snprintf(buf, (size_t)n, "%s", T(STR_TARGET)); break;
    case R_HANDI_L: snprintf(buf, (size_t)n, "%s · %s", T(STR_HANDICAP),
                             player_name(0)); break;
    case R_HANDI_R: snprintf(buf, (size_t)n, "%s · %s", T(STR_HANDICAP),
                             player_name(S.mode == MODE_DOUBLE ? 2 : 1)); break;
    case R_NAME_L:  snprintf(buf, (size_t)n, "%s", T(STR_NAME_L)); break;
    case R_NAME_R:  snprintf(buf, (size_t)n, "%s", T(STR_NAME_R)); break;
    case R_NAME_L2: snprintf(buf, (size_t)n, "%s", T(STR_NAME_L2)); break;
    case R_NAME_R2: snprintf(buf, (size_t)n, "%s", T(STR_NAME_R2)); break;
    case R_THEME:   snprintf(buf, (size_t)n, "%s", T(STR_THEME)); break;
    case R_PALETTE: snprintf(buf, (size_t)n, "%s", T(STR_PALETTE)); break;
    case R_LANG:    snprintf(buf, (size_t)n, "%s", T(STR_LANG)); break;
    case R_VOICE:   snprintf(buf, (size_t)n, "%s", T(STR_VOICE)); break;
    case R_VOLUME:  snprintf(buf, (size_t)n, "%s", T(STR_VOLUME)); break;
    case R_VIBRATE: snprintf(buf, (size_t)n, "%s", T(STR_VIBRATE)); break;
    case R_CONFIRM: snprintf(buf, (size_t)n, "%s", T(STR_CONFIRM)); break;
    case R_SWAPKEY: snprintf(buf, (size_t)n, "%s", T(STR_SWAPKEY)); break;
    case R_BURNIN:  snprintf(buf, (size_t)n, "%s", T(STR_BURNIN)); break;
    case R_CONTRAST: snprintf(buf, (size_t)n, "%s", T(STR_CONTRAST)); break;
    case R_SCORE_STYLE: snprintf(buf, (size_t)n, "%s", T(STR_SCORE_STYLE)); break;
    case R_PREMATCH: snprintf(buf, (size_t)n, "%s", T(STR_PREMATCH)); break;
    case R_PRESET:  snprintf(buf, (size_t)n, "%s", T(STR_PRESET)); break;
    default:        snprintf(buf, (size_t)n, "%s", T(STR_START)); break;
    }
}

/* 取某槽位的显示名：自定义名字优先，否则回退到预设名册 */
static const char *player_name(int slot)
{
    if (S.names[slot][0]) return S.names[slot];
    return ROSTER[S.nameIdx[slot] % ROSTER_N];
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
    case R_NAME_L:  snprintf(buf, (size_t)n, "%s", player_name(0)); break;
    case R_NAME_L2: snprintf(buf, (size_t)n, "%s", player_name(1)); break;
    case R_NAME_R:  snprintf(buf, (size_t)n, "%s",
                             player_name(S.mode == MODE_DOUBLE ? 2 : 1)); break;
    case R_NAME_R2: snprintf(buf, (size_t)n, "%s", player_name(3)); break;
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
    case R_VOLUME:
    case R_VIBRATE: {
        int lv = (row == R_VOLUME) ? S.volume : S.vibrate;
        snprintf(buf, (size_t)n, "%s", lv == 0 ? T(STR_OFF)
                                    : lv == 1 ? T(STR_L_LOW)
                                    : lv == 2 ? T(STR_L_MID) : T(STR_L_HIGH));
        break;
    }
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
    case R_CONTRAST:
        snprintf(buf, (size_t)n, "%s", S.contrast ? T(STR_ON) : T(STR_OFF));
        break;
    case R_SCORE_STYLE:
        snprintf(buf, (size_t)n, "%s",
                 S.scoreStyle == 0 ? T(STR_SS_7SEG)
                 : S.scoreStyle == 1 ? T(STR_SS_VEC)
                 : S.scoreStyle == 2 ? T(STR_SS_FLIP)
                 : S.scoreStyle == 3 ? T(STR_SS_CARD) : T(STR_SS_MIN));
        break;
    case R_PREMATCH:
        snprintf(buf, (size_t)n, "%s", S.prematch ? T(STR_ON) : T(STR_OFF));
        break;
    case R_PRESET:
        snprintf(buf, (size_t)n, T(STR_PRESET_N), g_preset_sel + 1);
        break;
    default:
        buf[0] = 0;
        break;
    }
}

/* ------------------------------------------------------------------ */
/*  拼音姓名编辑器                                                      */
/* ------------------------------------------------------------------ */

#define CAND_PER_PAGE 8

/* QWERTY 键盘：三行 + 功能键，坐标均为 1280×720 设计空间 */
static const char *PY_ROWS[3] = { "qwertyuiop", "asdfghjkl", "zxcvbnm" };
#define PY_KEY_W      104
#define PY_KEY_H      62
#define PY_KEY_GAP    12
#define PY_ROW_Y0     378
#define PY_ROW_STEP   70
#define PY_CAND_X0    140
#define PY_CAND_Y0    306
#define PY_CAND_W     120
#define PY_CAND_H     48
#define PY_CAND_GAP   12
#define PY_CAND_STEP  (PY_CAND_W + PY_CAND_GAP)
#define PY_FUNC_Y0    594
#define PY_FUNC_H     56
static const int PY_FUNC_X[5] = { 191, 403, 565, 727, 889 };
static const int PY_FUNC_W[5] = { 200, 150, 150, 150, 200 };
static const char *PY_FUNC_LABEL[5] = { "← 退格", "清空", "候选", "删字", "完成" };

static const char *py_lookup(const char *syl)
{
    for (int i = 0; i < PINYIN_SYLS_N; i++)
        if (strcmp(PINYIN_SYLS[i].syl, syl) == 0)
            return PINYIN_SYLS[i].chars;
    return NULL;
}

/* 从候选字串里取第 idx 个汉字（UTF-8 3 字节）到 out */
static void cand_at(const char *chars, int idx, char out[4])
{
    out[0] = out[1] = out[2] = out[3] = 0;
    if (!chars) return;
    int bytes = (int)strlen(chars);
    int off = idx * 3;
    if (off + 2 < bytes) {
        out[0] = chars[off]; out[1] = chars[off + 1]; out[2] = chars[off + 2];
    }
}

static int utf8_len(const char *s) { return (int)strlen(s) / 3; }

static int py_row_len(int row) { return (int)strlen(PY_ROWS[row]); }
static int py_row_x(int row)
{
    int len = py_row_len(row);
    return (W - (len * PY_KEY_W + (len - 1) * PY_KEY_GAP)) / 2;
}

static int cand_pages(int ncand)
{
    int p = (ncand + CAND_PER_PAGE - 1) / CAND_PER_PAGE;
    return p < 1 ? 1 : p;
}

static void cand_clamp(int ncand)
{
    int pages = cand_pages(ncand);
    if (g_cand_page < 0) g_cand_page = 0;
    if (g_cand_page >= pages) g_cand_page = pages - 1;
    int onpage = ncand - g_cand_page * CAND_PER_PAGE;
    if (onpage < 1) onpage = 1;
    if (g_cand_sel < 0) g_cand_sel = 0;
    if (g_cand_sel >= onpage) g_cand_sel = onpage - 1;
}

static void name_py_changed(void)
{
    if (g_py_len <= 0) {
        g_edit_mode = 0;
    } else {
        const char *c = py_lookup(g_py);
        int n = c ? (int)strlen(c) / 3 : 0;
        if (n <= 0 && g_edit_mode) g_edit_mode = 0;
        cand_clamp(n);
    }
    g_cand_page = 0; g_cand_sel = 0;
}

static void name_py_backspace(void)
{
    if (g_py_len > 0) g_py[--g_py_len] = 0;
    name_py_changed();
    audio_sfx(SFX_NAV);
}

static void name_py_clear(void)
{
    g_py_len = 0; g_py[0] = 0;
    name_py_changed();
    audio_sfx(SFX_NAV);
}

static void name_del_char(void)
{
    int n = utf8_len(g_edit_name);
    if (n > 0) g_edit_name[(n - 1) * 3] = 0;
    audio_sfx(SFX_NAV);
}

static void name_cand_toggle(void)
{
    const char *c = g_py_len ? py_lookup(g_py) : NULL;
    int n = c ? (int)strlen(c) / 3 : 0;
    if (n <= 0) {
        g_edit_mode = 0;
        audio_sfx(SFX_GP);
        return;
    }
    if (g_edit_mode == 0) {
        g_edit_mode = 1; g_cand_page = 0; g_cand_sel = 0;
    } else {
        g_edit_mode = 0;
    }
    audio_sfx(SFX_NAV);
}

static void name_cand_page(int dir)
{
    const char *c = g_py_len ? py_lookup(g_py) : NULL;
    int n = c ? (int)strlen(c) / 3 : 0;
    int pages = cand_pages(n);
    if (n <= 0) { audio_sfx(SFX_GP); return; }
    g_cand_page += dir;
    if (g_cand_page < 0) g_cand_page = pages - 1;
    if (g_cand_page >= pages) g_cand_page = 0;
    g_cand_sel = 0;
    audio_sfx(SFX_NAV);
}

static void name_pick_candidate(void)
{
    const char *c = g_py_len ? py_lookup(g_py) : NULL;
    int n = c ? (int)strlen(c) / 3 : 0;
    cand_clamp(n);
    int ci = g_cand_page * CAND_PER_PAGE + g_cand_sel;
    if (ci >= n || utf8_len(g_edit_name) >= NAME_MAX / 3 - 1) {
        audio_sfx(SFX_GP);
        return;
    }
    char one[4]; cand_at(c, ci, one);
    strcat(g_edit_name, one);
    g_py_len = 0; g_py[0] = 0;      /* 选完清空拼音，继续下一个字 */
    g_edit_mode = 0;
    g_py_row = 0; g_py_col = 0;
    g_cand_page = 0; g_cand_sel = 0;
    audio_sfx(SFX_SET);
}

static void name_editor_open(int slot)
{
    g_edit_slot = slot;
    strncpy(g_edit_name, S.names[slot], NAME_MAX - 1);
    g_edit_name[NAME_MAX - 1] = 0;
    g_py_len = 0; g_py[0] = 0;
    g_py_row = 0; g_py_col = 0;
    g_cand_page = 0; g_cand_sel = 0;
    g_edit_mode = 0;
    g_screen = SCR_NAME;
    audio_sfx(SFX_NAV);
}

static void name_editor_done(void)
{
    strncpy(S.names[g_edit_slot], g_edit_name, NAME_MAX - 1);
    S.names[g_edit_slot][NAME_MAX - 1] = 0;
    settings_save();
    g_screen = SCR_SETUP;
    audio_sfx(SFX_SET);
}

static void draw_name_editor(void)
{
    const char *cands = g_py_len ? py_lookup(g_py) : NULL;
    char b[64];
    int ncand = cands ? (int)strlen(cands) / 3 : 0;
    cand_clamp(ncand);

    gfx_clear(TH.bg);
    gfx_rect(0, 0, W, 92, TH.panel);
    gfx_rect(0, 92, W, 2, TH.panel2);
    gfx_text(40, 12, 34, T(STR_NAME_INPUT), TH.text);

    /* 当前名字（大字） */
    gfx_round(40, 118, W - 80, 96, 18, TH.panel);
    gfx_text(64, 128, 20, T(STR_NAME_L), TH.muted);
    gfx_text(64, 156, 44, g_edit_name[0] ? g_edit_name : "_", TH.text);

    /* 拼音缓冲行 */
    gfx_round(40, 218, W - 80, 58, 14, TH.panel2);
    gfx_text(64, 228, 20, T(STR_PINYIN), TH.muted);
    snprintf(b, sizeof(b), "%s|", g_py);
    gfx_text(220, 226, 30, b, TH.serve);
    gfx_text(64, 282, 18, T(STR_PY_HINT), TH.muted);

    /* 候选字条：常驻 */
    gfx_round(40, 300, W - 80, 60, 12, TH.panel2);
    gfx_text(56, 322, 18, "候选", TH.muted);
    if (ncand <= 0) {
        gfx_text_c(700, 322, 22, T(STR_NO_CAND), TH.serve);
    } else {
        for (int k = 0; k < CAND_PER_PAGE; k++) {
            int ci = g_cand_page * CAND_PER_PAGE + k;
            if (ci >= ncand) break;
            int cx = PY_CAND_X0 + k * PY_CAND_STEP;
            int sel = (g_edit_mode == 1 && k == g_cand_sel);
            gfx_round(cx, PY_CAND_Y0, PY_CAND_W, PY_CAND_H, 10, sel ? TH.serve : TH.panel);
            char one[4]; cand_at(cands, ci, one);
            gfx_text_c(cx + PY_CAND_W / 2, PY_CAND_Y0 + 10, 28, one, sel ? TH.bg : TH.text);
        }
    }
    snprintf(b, sizeof(b), "%d/%d", g_cand_page + 1, cand_pages(ncand));
    gfx_text_r(1240, 322, 18, b, TH.muted);

    /* QWERTY 键盘：三行，选字模式下不显示字母高亮 */
    for (int r = 0; r < 3; r++) {
        int len = py_row_len(r);
        int rx = py_row_x(r);
        int ry = PY_ROW_Y0 + r * PY_ROW_STEP;
        for (int c = 0; c < len; c++) {
            int kx = rx + c * (PY_KEY_W + PY_KEY_GAP);
            int sel = (g_edit_mode == 0 && r == g_py_row && c == g_py_col);
            char one[2] = { PY_ROWS[r][c], 0 };
            gfx_round(kx, ry, PY_KEY_W, PY_KEY_H, 12, TH.panel2);
            gfx_round(kx + 2, ry + 2, PY_KEY_W - 4, PY_KEY_H - 6, 10, sel ? TH.p1 : TH.panel);
            gfx_text_c(kx + PY_KEY_W / 2, ry + 12, 28, one, sel ? TH.bg : TH.text);
        }
    }

    /* 功能键：触屏也可直接点 */
    for (int i = 0; i < 5; i++) {
        int sel = (i == 2 && g_edit_mode == 1);
        gfx_round(PY_FUNC_X[i], PY_FUNC_Y0, PY_FUNC_W[i], PY_FUNC_H, 12, TH.panel2);
        gfx_round(PY_FUNC_X[i] + 2, PY_FUNC_Y0 + 2, PY_FUNC_W[i] - 4, PY_FUNC_H - 6, 10,
                  sel ? TH.p1 : TH.panel);
        gfx_text_c(PY_FUNC_X[i] + PY_FUNC_W[i] / 2, PY_FUNC_Y0 + 16, 24,
                   PY_FUNC_LABEL[i], sel ? TH.bg : TH.text);
    }

    gfx_rect(40, 668, W - 80, 2, TH.panel2);
    gfx_text_c(W / 2, 680, 16,
               g_edit_mode == 0 ? T(STR_HINT_PY) : T(STR_HINT_CAND), TH.muted);
    gfx_text_c(W / 2, 702, 16, T(STR_HINT_PY_DONE), TH.muted);
}

static void name_editor_update(u64 k, PadState *pad)
{
    const char *cands = g_py_len ? py_lookup(g_py) : NULL;
    int ncand = cands ? (int)strlen(cands) / 3 : 0;
    int d = nav_dir(pad);
    int a = adj_dir(pad);

    if (g_edit_mode == 0) {
        if (d) {
            int nr = g_py_row + (d < 0 ? -1 : 1);
            if (nr < 0) nr = 0;
            if (nr > 2) nr = 2;
            g_py_row = nr;
            if (g_py_col >= py_row_len(nr)) g_py_col = py_row_len(nr) - 1;
            audio_sfx(SFX_NAV);
        }
        if (a) {
            int len = py_row_len(g_py_row);
            g_py_col += a;
            if (g_py_col < 0) g_py_col = 0;
            if (g_py_col >= len) g_py_col = len - 1;
            audio_sfx(SFX_NAV);
        }
        if (k & HidNpadButton_A) {
            if (g_py_len < 15) {
                g_py[g_py_len++] = PY_ROWS[g_py_row][g_py_col];
                g_py[g_py_len] = 0;
                name_py_changed();
            }
            audio_sfx(SFX_SET);
        }
        if (k & HidNpadButton_B) name_py_backspace();
        if (k & HidNpadButton_X) name_py_clear();
        if (k & HidNpadButton_Y) name_cand_toggle();
    } else {
        if (d) { g_cand_sel += d * 4; cand_clamp(ncand); audio_sfx(SFX_NAV); }
        if (a) { g_cand_sel += a; cand_clamp(ncand); audio_sfx(SFX_NAV); }
        if (k & HidNpadButton_ZL) name_cand_page(-1);
        if (k & HidNpadButton_ZR) name_cand_page(1);
        if (k & HidNpadButton_B) { g_edit_mode = 0; audio_sfx(SFX_NAV); }
        if (k & HidNpadButton_X) name_py_clear();
        if (k & HidNpadButton_Y) name_cand_toggle();
        if (k & HidNpadButton_A) name_pick_candidate();
    }

    if (k & HidNpadButton_Plus) name_editor_done();
    if (k & HidNpadButton_Minus) name_del_char();
}

static int py_key_hit(int x, int y, int *row, int *col)
{
    for (int r = 0; r < 3; r++) {
        int len = py_row_len(r);
        int rx = py_row_x(r);
        int ry = PY_ROW_Y0 + r * PY_ROW_STEP;
        if (y < ry - 4 || y > ry + PY_KEY_H + 4) continue;
        for (int c = 0; c < len; c++) {
            int kx = rx + c * (PY_KEY_W + PY_KEY_GAP);
            if (x >= kx - 4 && x <= kx + PY_KEY_W + 4) {
                *row = r; *col = c;
                return 1;
            }
        }
    }
    return 0;
}

static int py_cand_hit(int x, int y)
{
    if (y < PY_CAND_Y0 - 4 || y > PY_CAND_Y0 + PY_CAND_H + 4) return -1;
    for (int i = 0; i < CAND_PER_PAGE; i++) {
        int cx = PY_CAND_X0 + i * PY_CAND_STEP;
        if (x >= cx - 4 && x <= cx + PY_CAND_W + 4) return i;
    }
    if (x >= 1190 && x <= 1240) return CAND_PER_PAGE;  /* 页码：点一下翻页 */
    return -1;
}

static int py_func_hit(int x, int y)
{
    if (y < PY_FUNC_Y0 - 4 || y > PY_FUNC_Y0 + PY_FUNC_H + 4) return -1;
    for (int i = 0; i < 5; i++) {
        if (x >= PY_FUNC_X[i] - 4 && x <= PY_FUNC_X[i] + PY_FUNC_W[i] + 4) return i;
    }
    return -1;
}

static void name_editor_touch(int x, int y)
{
    int r = 0, c = 0;
    if (py_key_hit(x, y, &r, &c)) {
        g_edit_mode = 0;
        g_py_row = r; g_py_col = c;
        if (g_py_len < 15) {
            g_py[g_py_len++] = PY_ROWS[r][c];
            g_py[g_py_len] = 0;
            name_py_changed();
        }
        audio_sfx(SFX_SET);
        return;
    }

    int ci = py_cand_hit(x, y);
    if (ci >= 0) {
        if (ci == CAND_PER_PAGE) { name_cand_page(1); return; }
        const char *cands = g_py_len ? py_lookup(g_py) : NULL;
        int ncand = cands ? (int)strlen(cands) / 3 : 0;
        if (ci >= ncand) { audio_sfx(SFX_GP); return; }
        g_edit_mode = 1; g_cand_sel = ci;
        name_pick_candidate();
        return;
    }

    int fi = py_func_hit(x, y);
    if (fi >= 0) {
        switch (fi) {
        case 0: name_py_backspace(); break;
        case 1: name_py_clear();     break;
        case 2: name_cand_toggle();  break;
        case 3: name_del_char();     break;
        case 4: name_editor_done();  break;
        default: break;
        }
        return;
    }

    /* 点姓名/拼音区域：从选字回到键盘 */
    if (g_edit_mode == 1 && y >= 118 && y < 300) {
        g_edit_mode = 0;
        audio_sfx(SFX_NAV);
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

    draw_toast();
    status_badges();
}

/* ------------------------------------------------------------------ */
/*  赛前流程：选队色 → 猜先 → 选择权                                    */
/*                                                                     */
/*  ITTF 2.04/2.05：抽签胜者三选一（先发球 / 先接发球 / 选一边），        */
/*  另一方获得剩余的那项选择。这里用抛球代替抽签，猜正反决定胜者。      */
/* ------------------------------------------------------------------ */

#define PM_CARD_Y   118
#define PM_CARD_H   214
#define PM_CARD_W   540
#define PM_LX       40
#define PM_RX       700
#define PM_BTN_Y    440
#define PM_BTN_H    96

/* xorshift64：种子取系统 tick + 毫秒，避免依赖额外随机 API */
static u32 pm_rand(void)
{
    static u64 s = 0;
    if (s == 0) {
        s = (u64)svcGetSystemTick() ^ ((u64)now_ms() << 21) ^ 0x9E3779B97F4A7C15ULL;
        for (int i = 0; i < 8; i++) { s ^= s << 13; s ^= s >> 7; s ^= s << 17; }
    }
    s ^= s << 13; s ^= s >> 7; s ^= s << 17;
    return (u32)(s >> 32);
}

static const char *pm_name(int team)
{
    return G.name[G.mode == MODE_DOUBLE ? team * 2 : team];
}

static const char *color_label(int i)
{
    switch (i) {
    case 0:  return T(STR_C_RED);
    case 1:  return T(STR_C_BLUE);
    case 2:  return T(STR_C_ORANGE);
    case 3:  return T(STR_C_GREEN);
    case 4:  return T(STR_C_PURPLE);
    case 5:  return T(STR_C_YELLOW);
    default: return T(STR_C_WHITE);
    }
}

static void prematch_open(void)
{
    /* 没设过队色就跟随当前配色，保证一进来就是能直接开赛的状态 */
    if (S.colorSel[0] < 0 || S.colorSel[0] >= COLOR_N)
        S.colorSel[0] = (S.palette == 1) ? 2 : (S.palette == 2 ? 4 : 0);
    if (S.colorSel[1] < 0 || S.colorSel[1] >= COLOR_N)
        S.colorSel[1] = (S.palette == 1) ? 3 : (S.palette == 2 ? 5 : 1);
    if (S.colorSel[1] == S.colorSel[0])
        S.colorSel[1] = (S.colorSel[0] + 1) % COLOR_N;

    g_pm_step = PM_COLOR;
    g_pm_color_slot = 0;
    g_pm_guess_team = 0;
    g_pm_guess_face = 0;
    g_pm_face = 0;
    g_pm_winner = 0;
    g_pm_choice = 0;
    g_pm_side_sel = 0;
    g_pm_side_chooser = 0;
    g_pm_serve_sel = 0;
    g_pm_serve_chooser = 0;
    g_pm_need_serve = 0;
    g_pm_dbl_sel = 0;
    g_pm_left_team = 0;
    g_pm_first_server = 0;
    g_pm_anim_at = 0;
    G.dblFirst[0] = G.dblFirst[1] = 0;

    g_screen = SCR_PREMATCH;
    theme_apply();
    audio_sfx(SFX_NAV);
}

static void prematch_finish(void)
{
    G.firstServer = (unsigned char)(g_pm_first_server & 1);
    G.startFlip = (unsigned char)(g_pm_left_team & 1);   /* 1 = 身份 1 显示在左边 */
    if (G.mode != MODE_DOUBLE) { G.dblFirst[0] = G.dblFirst[1] = 0; }
    settings_save();
    match_begin();
}

/* 跳过赛前：按老行为开赛（队伍 1 先发、队伍 1 在左） */
static void prematch_skip(void)
{
    g_pm_first_server = 0;
    g_pm_left_team = 0;
    G.dblFirst[0] = G.dblFirst[1] = 0;
    prematch_finish();
}

static void pm_after_side(void)
{
    if (g_pm_need_serve) { g_pm_serve_sel = 0; g_pm_step = PM_SERVE; }
    else if (G.mode == MODE_DOUBLE) { g_pm_dbl_sel = 0; g_pm_step = PM_DBL; }
    else prematch_finish();
}

static void pm_toss_go(void)
{
    g_pm_face = (int)(pm_rand() & 1);
    g_pm_anim_at = now_ms();
    g_pm_step = PM_TOSS_ANIM;
    audio_sfx(SFX_SET);
}

static void pm_choice_go(void)
{
    if (g_pm_choice == 0) {              /* 胜者先发球 → 对方选边 */
        g_pm_first_server = g_pm_winner;
        g_pm_side_chooser = 1 - g_pm_winner;
        g_pm_need_serve = 0;
    } else if (g_pm_choice == 1) {       /* 胜者先接发球 → 对方先发 + 选边 */
        g_pm_first_server = 1 - g_pm_winner;
        g_pm_side_chooser = 1 - g_pm_winner;
        g_pm_need_serve = 0;
    } else {                             /* 胜者选边 → 对方选发球 */
        g_pm_side_chooser = g_pm_winner;
        g_pm_serve_chooser = 1 - g_pm_winner;
        g_pm_need_serve = 1;
    }
    g_pm_side_sel = 0;
    g_pm_step = PM_SIDE;
    audio_sfx(SFX_SET);
}

static void pm_side_go(void)
{
    g_pm_left_team = (g_pm_side_sel == 0) ? g_pm_side_chooser : (1 - g_pm_side_chooser);
    audio_sfx(SFX_SET);
    pm_after_side();
}

static void pm_serve_go(void)
{
    g_pm_first_server = (g_pm_serve_sel == 0) ? g_pm_serve_chooser : (1 - g_pm_serve_chooser);
    audio_sfx(SFX_SET);
    if (G.mode == MODE_DOUBLE) { g_pm_dbl_sel = 0; g_pm_step = PM_DBL; }
    else prematch_finish();
}

static void pm_dbl_go(void)
{
    G.dblFirst[g_pm_first_server] = (unsigned char)(g_pm_dbl_sel & 1);
    audio_sfx(SFX_SET);
    prematch_finish();
}

static void pm_btn(int x, int y, int w, int h, const char *s, int sel, u32 accent)
{
    gfx_round(x, y, w, h, 16, sel ? accent : TH.panel);
    gfx_text_c(x + w / 2, y + (h - 28) / 2 - 1, 28, s, sel ? TH.bg : TH.text);
}

static void draw_prematch(void)
{
    char b[160];
    int i, idx;

    gfx_clear(TH.bg);
    gfx_rect(0, 0, W, 92, TH.panel);
    gfx_rect(0, 92, W, 2, TH.panel2);
    gfx_text(40, 12, 34, T(STR_PREMATCH), TH.text);
    gfx_rect(40, 74, 116, 5, TH.p1);
    gfx_rect(160, 74, 58, 5, TH.p2);

    /* 步骤指示：队色 / 猜先 / 选择 */
    idx = (g_pm_step == PM_COLOR) ? 0
        : ((g_pm_step == PM_TOSS || g_pm_step == PM_TOSS_ANIM) ? 1 : 2);
    {
        const char *tags[3];
        int x = W - 40;
        tags[0] = T(STR_PM_STEP1); tags[1] = T(STR_PM_STEP2); tags[2] = T(STR_PM_STEP3);
        for (i = 2; i >= 0; i--) {
            x -= gfx_text_w(22, tags[i]);
            gfx_text(x, 34, 22, tags[i], i == idx ? TH.serve : TH.muted);
            x -= 34;
            if (i > 0) gfx_rect(x + 10, 46, 14, 2, TH.panel2);
        }
    }

    /* 双方队色卡片 */
    for (i = 0; i < 2; i++) {
        int x = i ? PM_RX : PM_LX;
        int act = (g_pm_step == PM_COLOR && g_pm_color_slot == i);
        u32 col = i ? TH.p2 : TH.p1;

        gfx_round(x, PM_CARD_Y, PM_CARD_W, PM_CARD_H, 18, TH.panel);
        if (act) gfx_outline(x, PM_CARD_Y, PM_CARD_W, PM_CARD_H, 3, TH.serve);
        gfx_round(x + 24, PM_CARD_Y + 24, 64, 64, 12, col);

        snprintf(b, sizeof(b), T(STR_TEAM_FMT), i + 1);
        gfx_text(x + 108, PM_CARD_Y + 18, 20, b, TH.muted);

        if (G.mode == MODE_DOUBLE)
            snprintf(b, sizeof(b), "%s / %s", G.name[i * 2], G.name[i * 2 + 1]);
        else
            snprintf(b, sizeof(b), "%s", G.name[i]);
        gfx_text(x + 108, PM_CARD_Y + 44, 28, b, TH.text);

        snprintf(b, sizeof(b), "%s %s", T(STR_PM_STEP1), color_label(S.colorSel[i]));
        gfx_text(x + 24, PM_CARD_Y + 108, 22, b, col);

        if (S.colorSel[i] >= COLOR_N - 1)
            gfx_text(x + 24, PM_CARD_Y + 142, 18, T(STR_WHITE_HINT), TH.serve);
        if (act)
            gfx_text(x + 24, PM_CARD_Y + 176, 18, "←→ · ↑↓", TH.muted);
    }

    if (g_pm_step == PM_COLOR) {
        gfx_text_c(W / 2, 560, 20, T(STR_PM_HINT_COLOR), TH.muted);
    } else if (g_pm_step == PM_TOSS || g_pm_step == PM_TOSS_ANIM) {
        const char *face;
        snprintf(b, sizeof(b), T(STR_TOSS_WHO_FMT), pm_name(g_pm_guess_team));
        gfx_text_c(W / 2, 356, 28, b, TH.text);

        if (g_pm_step == PM_TOSS_ANIM)
            face = ((now_ms() / 90) & 1) ? T(STR_TOSS_TAILS) : T(STR_TOSS_HEADS);
        else if (g_pm_anim_at)
            face = g_pm_face ? T(STR_TOSS_TAILS) : T(STR_TOSS_HEADS);
        else
            face = "?";

        gfx_dot(W / 2, 462, 64, TH.serve);
        gfx_dot(W / 2, 462, 59, TH.panel);
        gfx_text_c(W / 2, 442, 40, face, TH.text);

        if (g_pm_step == PM_TOSS) {
            pm_btn(W / 2 - 230, 548, 210, 74, T(STR_TOSS_HEADS), g_pm_guess_face == 0, TH.serve);
            pm_btn(W / 2 + 20, 548, 210, 74, T(STR_TOSS_TAILS), g_pm_guess_face == 1, TH.serve);
        }
    } else if (g_pm_step == PM_CHOICE) {
        snprintf(b, sizeof(b), T(STR_CHOOSE_FMT), pm_name(g_pm_winner));
        gfx_text_c(W / 2, 368, 28, b, TH.text);
        pm_btn(160, PM_BTN_Y, 280, PM_BTN_H, T(STR_CH_SERVE),   g_pm_choice == 0, TH.serve);
        pm_btn(500, PM_BTN_Y, 280, PM_BTN_H, T(STR_CH_RECEIVE), g_pm_choice == 1, TH.serve);
        pm_btn(840, PM_BTN_Y, 280, PM_BTN_H, T(STR_CH_SIDE),    g_pm_choice == 2, TH.serve);
    } else if (g_pm_step == PM_SIDE) {
        snprintf(b, sizeof(b), T(STR_SIDE_FMT), pm_name(g_pm_side_chooser));
        gfx_text_c(W / 2, 368, 28, b, TH.text);
        pm_btn(180, PM_BTN_Y, 420, PM_BTN_H, T(STR_SIDE_LEFT),  g_pm_side_sel == 0, TH.serve);
        pm_btn(680, PM_BTN_Y, 420, PM_BTN_H, T(STR_SIDE_RIGHT), g_pm_side_sel == 1, TH.serve);
    } else if (g_pm_step == PM_SERVE) {
        snprintf(b, sizeof(b), T(STR_SERVE_PICK_FMT), pm_name(g_pm_serve_chooser));
        gfx_text_c(W / 2, 368, 28, b, TH.text);
        pm_btn(180, PM_BTN_Y, 420, PM_BTN_H, T(STR_CH_SERVE),   g_pm_serve_sel == 0, TH.serve);
        pm_btn(680, PM_BTN_Y, 420, PM_BTN_H, T(STR_CH_RECEIVE), g_pm_serve_sel == 1, TH.serve);
    } else {
        snprintf(b, sizeof(b), T(STR_PM_DBL_FMT), pm_name(g_pm_first_server));
        gfx_text_c(W / 2, 368, 28, b, TH.text);
        pm_btn(180, PM_BTN_Y, 420, PM_BTN_H, G.name[g_pm_first_server * 2],
               g_pm_dbl_sel == 0, TH.serve);
        pm_btn(680, PM_BTN_Y, 420, PM_BTN_H, G.name[g_pm_first_server * 2 + 1],
               g_pm_dbl_sel == 1, TH.serve);
    }

    if (g_pm_step == PM_DBL) {
        snprintf(b, sizeof(b), T(STR_PM_SUMMARY_FMT),
                 pm_name(g_pm_first_server), pm_name(g_pm_left_team));
        gfx_text_c(W / 2, 600, 20, b, TH.muted);
    }

    gfx_rect(40, 632, W - 80, 2, TH.panel2);
    if (g_pm_step == PM_TOSS || g_pm_step == PM_TOSS_ANIM)
        gfx_text_c(W / 2, 652, 18, T(STR_PM_HINT_TOSS), TH.muted);
    else if (g_pm_step == PM_COLOR)
        gfx_text_c(W / 2, 652, 18, T(STR_PM_HINT_COLOR), TH.muted);
    else
        gfx_text_c(W / 2, 652, 18, T(STR_PM_HINT_PICK), TH.muted);

    draw_toast();
    status_badges();
}

static void prematch_update(u64 k, PadState *pad)
{
    int d = nav_dir(pad);     /* ↑↓ */
    int a = adj_dir(pad);     /* ←→ */

    if (g_pm_step == PM_TOSS_ANIM) {
        if (now_ms() - g_pm_anim_at >= 800) {
            g_pm_winner = (g_pm_face == g_pm_guess_face) ? g_pm_guess_team
                                                          : (1 - g_pm_guess_team);
            g_pm_step = PM_CHOICE;
            g_pm_choice = 0;
            audio_sfx(SFX_GP);
            vib_pulse(0.40f, 90);
        }
        return;
    }

    if (k & HidNpadButton_X) { prematch_skip(); return; }

    switch (g_pm_step) {
    case PM_COLOR:
        if (a) { g_pm_color_slot ^= 1; audio_sfx(SFX_NAV); }
        if (d) {
            int *c = &S.colorSel[g_pm_color_slot];
            *c = (*c + d + COLOR_N) % COLOR_N;
            if (S.colorSel[1] == S.colorSel[0])          /* 撞色就再走一格 */
                *c = (*c + d + COLOR_N) % COLOR_N;
            theme_apply();
            audio_sfx(SFX_NAV);
        }
        if (k & HidNpadButton_A) { g_pm_step = PM_TOSS; audio_sfx(SFX_SET); }
        else if (k & HidNpadButton_B) {
            settings_save();
            g_screen = SCR_SETUP;
            audio_sfx(SFX_NAV);
        }
        break;

    case PM_TOSS:
        if (d) { g_pm_guess_team ^= 1; audio_sfx(SFX_NAV); }
        if (a) { g_pm_guess_face ^= 1; audio_sfx(SFX_NAV); }
        if (k & HidNpadButton_A) pm_toss_go();
        else if (k & HidNpadButton_B) { g_pm_step = PM_COLOR; audio_sfx(SFX_NAV); }
        break;

    case PM_CHOICE:
        if (a) { g_pm_choice = (g_pm_choice + a + 3) % 3; audio_sfx(SFX_NAV); }
        if (k & HidNpadButton_A) pm_choice_go();
        else if (k & HidNpadButton_B) { g_pm_step = PM_TOSS; audio_sfx(SFX_NAV); }
        break;

    case PM_SIDE:
        if (a) { g_pm_side_sel ^= 1; audio_sfx(SFX_NAV); }
        if (k & HidNpadButton_A) pm_side_go();
        else if (k & HidNpadButton_B) { g_pm_step = PM_CHOICE; audio_sfx(SFX_NAV); }
        break;

    case PM_SERVE:
        if (a) { g_pm_serve_sel ^= 1; audio_sfx(SFX_NAV); }
        if (k & HidNpadButton_A) pm_serve_go();
        else if (k & HidNpadButton_B) { g_pm_step = PM_SIDE; audio_sfx(SFX_NAV); }
        break;

    default:   /* PM_DBL */
        if (a) { g_pm_dbl_sel ^= 1; audio_sfx(SFX_NAV); }
        if (k & HidNpadButton_A) pm_dbl_go();
        else if (k & HidNpadButton_B) {
            g_pm_step = g_pm_need_serve ? PM_SERVE : PM_SIDE;
            audio_sfx(SFX_NAV);
        }
        break;
    }
}

static int pm_hit(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static void prematch_touch(int x, int y)
{
    if (g_pm_step == PM_TOSS_ANIM) return;

    if (g_pm_step == PM_COLOR) {
        if (y >= PM_CARD_Y && y < PM_CARD_Y + PM_CARD_H) {
            int team = (x >= PM_RX) ? 1 : 0;
            if (team != g_pm_color_slot) {
                g_pm_color_slot = team;
                audio_sfx(SFX_NAV);
                return;
            }
            S.colorSel[team] = (S.colorSel[team] + 1) % COLOR_N;
            if (S.colorSel[1] == S.colorSel[0])
                S.colorSel[team] = (S.colorSel[team] + 1) % COLOR_N;
            theme_apply();
            audio_sfx(SFX_NAV);
            return;
        }
        g_pm_step = PM_TOSS;
        audio_sfx(SFX_SET);
        return;
    }

    if (g_pm_step == PM_TOSS) {
        if (pm_hit(x, y, W / 2 - 230, 548, 210, 74)) { g_pm_guess_face = 0; pm_toss_go(); return; }
        if (pm_hit(x, y, W / 2 + 20, 548, 210, 74)) { g_pm_guess_face = 1; pm_toss_go(); return; }
        return;
    }

    if (g_pm_step == PM_CHOICE) {
        for (int i = 0; i < 3; i++) {
            if (pm_hit(x, y, 160 + i * 340, PM_BTN_Y, 280, PM_BTN_H)) {
                g_pm_choice = i;
                pm_choice_go();
                return;
            }
        }
        return;
    }

    if (g_pm_step == PM_SIDE) {
        if (pm_hit(x, y, 180, PM_BTN_Y, 420, PM_BTN_H)) { g_pm_side_sel = 0; pm_side_go(); return; }
        if (pm_hit(x, y, 680, PM_BTN_Y, 420, PM_BTN_H)) { g_pm_side_sel = 1; pm_side_go(); return; }
        return;
    }

    if (g_pm_step == PM_SERVE) {
        if (pm_hit(x, y, 180, PM_BTN_Y, 420, PM_BTN_H)) { g_pm_serve_sel = 0; pm_serve_go(); return; }
        if (pm_hit(x, y, 680, PM_BTN_Y, 420, PM_BTN_H)) { g_pm_serve_sel = 1; pm_serve_go(); return; }
        return;
    }

    if (pm_hit(x, y, 180, PM_BTN_Y, 420, PM_BTN_H)) { g_pm_dbl_sel = 0; pm_dbl_go(); return; }
    if (pm_hit(x, y, 680, PM_BTN_Y, 420, PM_BTN_H)) { g_pm_dbl_sel = 1; pm_dbl_go(); return; }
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
    char b[160];
    MatchStats st;
    stats_compute(g, &st);

    gfx_clear(TH.bg);
    gfx_rect(0, 0, W, 92, TH.panel);
    gfx_rect(0, 92, W, 2, TH.panel2);
    gfx_text(40, 12, 34, T(STR_STATS), TH.text);
    gfx_rect(40, 74, 116, 5, TH.p1);
    gfx_rect(160, 74, 58, 5, TH.p2);
    if (g_muted) chip(240, 12, T(STR_MUTED), 18, TH.bg, TH.serve);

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

    draw_curve(g, 540, 118, 700, 322);

    /* 赛后一屏摘要 */
    gfx_round(540, 452, 700, 114, 18, TH.panel);
    gfx_text(560, 468, 16, T(STR_S_RUN), TH.muted);
    snprintf(b, sizeof(b), "%s %d   %s %d", T(STR_LEFT), st.run[0], T(STR_RIGHT), st.run[1]);
    gfx_text(560, 488, 19, b, TH.text);

    gfx_text(900, 468, 16, T(STR_S_KEY), TH.muted);
    snprintf(b, sizeof(b), "%d/%d  %d/%d", st.keyWon[0], st.keyTotal,
             st.keyWon[1], st.keyTotal);
    gfx_text(900, 488, 19, b, TH.text);

    gfx_text(560, 522, 16, T(STR_S_SERVE), TH.muted);
    snprintf(b, sizeof(b), "%d/%d  %d/%d", st.srvWon[0], st.srvTotal[0],
             st.srvWon[1], st.srvTotal[1]);
    gfx_text(560, 542, 19, b, TH.text);

    gfx_text(900, 522, 16, T(STR_S_DEUCE), TH.muted);
    snprintf(b, sizeof(b), "%d/%d  %d/%d", st.deuceWon[0], st.deuceTotal,
             st.deuceWon[1], st.deuceTotal);
    gfx_text(900, 542, 19, b, TH.text);

    gfx_rect(40, 600, W - 80, 2, TH.panel2);
    if (g_msg_id >= 0)
        gfx_text_c(W / 2, 610, 18, T(g_msg_id), g_msg_id == STR_SAVED ? TH.muted : TH.serve);
    gfx_text_c(W / 2, 650, 20, T(STR_HINT_STATS), TH.text);

    status_badges();
}

/* 绘制逐分明细表格（cover=1 时画成半透明覆盖层） */
static void draw_point_log(const Game *g, int cover, int page, int sel, int *pages_out)
{
    const int per = 12;
    int total = g->logLen;
    int pages = (total + per - 1) / per;
    if (pages < 1) pages = 1;
    if (page >= pages) page = pages - 1;
    if (pages_out) *pages_out = pages;

    int bx = 40, by = 130, bw = W - 80, bh = 470;
    if (cover) gfx_rect_a(0, 0, W, H, TH.bg, 210);
    gfx_round(bx, by, bw, bh, 18, TH.panel);
    gfx_text(bx + 24, by + 16, 26, T(STR_DETAIL), TH.text);
    char pg[32];
    snprintf(pg, sizeof(pg), "%d/%d", page + 1, pages);
    gfx_text_r(bx + bw - 24, by + 18, 20, pg, TH.muted);
    if (cover) chip(bx + bw - 220, by + 14, T(STR_ROLLBACK_ENTRY), 16, TH.bg, TH.serve);

    /* 表头 */
    int c1 = bx + 40, c2 = bx + 300, c3 = bx + 500, c4 = bx + 720, c5 = bx + 940;
    gfx_text(c1, by + 62, 18, T(STR_COL_NO), TH.muted);
    gfx_text(c2, by + 62, 18, T(STR_COL_SIDE), TH.muted);
    gfx_text(c3, by + 62, 18, T(STR_COL_SCORE), TH.muted);
    gfx_text(c4, by + 62, 18, T(STR_COL_SERVE), TH.muted);
    gfx_text(c5, by + 62, 18, T(STR_COL_MARK), TH.muted);
    gfx_rect(bx + 24, by + 88, bw - 48, 2, TH.panel2);

    if (total == 0) {
        gfx_text_c(W / 2, by + 200, 24, T(STR_DETAIL_EMPTY), TH.muted);
    }
    int start = page * per;
    for (int k = 0; k < per && start + k < total; k++) {
        const PointLog *p = &g->log[start + k];
        int yy = by + 96 + k * 28;
        int is_sel = cover && (start + k == sel);
        if (is_sel) {
            gfx_round(bx + 20, yy - 4, bw - 40, 26, 8, TH.p2);
        }
        char b[32];
        snprintf(b, sizeof(b), "%d·%d", (int)p->game, (int)p->no);
        gfx_text(c1, yy, 18, b, TH.muted);
        const char *who = player_name(g->mode == MODE_DOUBLE ? p->team * 2 : p->team);
        gfx_text(c2, yy, 18, who, p->team == 0 ? TH.p1 : TH.p2);
        snprintf(b, sizeof(b), "%d:%d", (int)p->s0, (int)p->s1);
        gfx_text(c3, yy, 18, b, TH.text);
        gfx_text(c4, yy, 18, p->server == 0 ? T(STR_LEFT) : T(STR_RIGHT), TH.muted);
        int mid;
        switch (p->flag) {
        case 1: mid = STR_M_GP; break;
        case 2: mid = STR_M_MP; break;
        case 3: mid = STR_M_DEUCE; break;
        case 4: mid = STR_M_GEND; break;
        case 5: mid = STR_M_MEND; break;
        default: mid = STR_M_NORMAL; break;
        }
        gfx_text(c5, yy, 18, T(mid), mid == STR_M_NORMAL ? TH.muted : TH.serve);
    }

    gfx_text_c(W / 2, by + bh - 28, 18,
               cover ? T(STR_ROLLBACK_HINT) : T(STR_DETAIL_HINT), TH.muted);
}

/* 设置持久化：names[4] 存成 4 行，其余参数存 settings.txt */
static void settings_save(void)
{
    if (!data_sd_ok()) return;

    char names[NAME_MAX * 4 + 8];
    char cfg[512];
    names[0] = 0;
    for (int i = 0; i < 4; i++) {
        strcat(names, S.names[i]);
        strcat(names, "\n");
    }
    snprintf(cfg, sizeof(cfg),
             "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
             S.mode, S.bestOf, S.target, S.handi[0], S.handi[1],
             S.theme, S.palette, S.lang, S.voiceMode, S.confirm,
             S.swapFollow, S.burnin, S.volume, S.vibrate, S.contrast,
             S.colorSel[0], S.colorSel[1], S.prematch, S.scoreStyle);

    data_write_raw("sdmc:/switch/pingpong/names.txt", names);
    data_write_raw("sdmc:/switch/pingpong/settings.txt", cfg);
}

/* 解析一行配置（settings.txt 与 preset_N.txt 共用；旧文件只有 15 个字段也能读） */
static int settings_apply_line(const char *line)
{
    int mode, bo, tg, h0, h1, th, pal, lang, voice, conf, swap, burn, vol, vib, con;
    int c0 = -1, c1 = -1, pm = 1, ss = 0;
    int n = sscanf(line, "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d",
                   &mode, &bo, &tg, &h0, &h1, &th, &pal, &lang, &voice,
                   &conf, &swap, &burn, &vol, &vib, &con, &c0, &c1, &pm, &ss);
    if (n < 15) return 0;

    if (mode == MODE_DOUBLE || mode == MODE_SINGLE) S.mode = mode;
    if (bo == 3 || bo == 5 || bo == 7) S.bestOf = bo;
    if (tg == 11 || tg == 21) S.target = tg;
    if (h0 >= 0 && h0 <= 9) S.handi[0] = h0;
    if (h1 >= 0 && h1 <= 9) S.handi[1] = h1;
    if (th == 0 || th == 1) S.theme = th;
    if (pal >= 0 && pal <= 2) S.palette = pal;
    if (lang == 0 || lang == 1) { S.lang = lang; i18n_set(S.lang); }
    if (voice >= 0 && voice <= 2) S.voiceMode = voice;
    if (conf == 0 || conf == 1) S.confirm = conf;
    if (swap == 0 || swap == 1) S.swapFollow = swap;
    if (burn == 0 || burn == 1) S.burnin = burn;
    if (vol >= 0 && vol <= 3) { S.volume = vol; audio_set_volume(g_muted ? 0 : S.volume); }
    if (vib >= 0 && vib <= 3) S.vibrate = vib;
    if (con == 0 || con == 1) S.contrast = con;
    if (n >= 17) {
        if (c0 >= -1 && c0 < COLOR_N) S.colorSel[0] = c0;
        if (c1 >= -1 && c1 < COLOR_N) S.colorSel[1] = c1;
    }
    if (n >= 18 && (pm == 0 || pm == 1)) S.prematch = pm;
    if (n >= 19 && ss >= 0 && ss <= 4) S.scoreStyle = ss;
    return 1;
}

static void settings_load(void)
{
    if (!data_sd_ok()) return;

    FILE *f = fopen("sdmc:/switch/pingpong/names.txt", "rb");
    if (f) {
        for (int i = 0; i < 4; i++) {
            if (!fgets(S.names[i], NAME_MAX, f)) break;
            int len = (int)strlen(S.names[i]);
            while (len > 0 && (S.names[i][len - 1] == '\n' || S.names[i][len - 1] == '\r'))
                S.names[i][--len] = 0;
        }
        fclose(f);
    }

    f = fopen("sdmc:/switch/pingpong/settings.txt", "rb");
    if (!f) return;
    char line[256];
    if (fgets(line, sizeof(line), f)) settings_apply_line(line);
    fclose(f);
}

/* ---- 开局模板：3 套，只存配置字段（不含姓名） ---- */
static const char *preset_path(int slot, char *buf, int n)
{
    snprintf(buf, (size_t)n, "sdmc:/switch/pingpong/preset_%d.txt", slot + 1);
    return buf;
}

static void preset_save(int slot)
{
    if (!data_sd_ok()) { g_msg_id = STR_NOSD; g_msg_timer = 180; return; }
    char path[72], cfg[512];
    preset_path(slot, path, sizeof(path));
    snprintf(cfg, sizeof(cfg),
             "%d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d\n",
             S.mode, S.bestOf, S.target, S.handi[0], S.handi[1],
             S.theme, S.palette, S.lang, S.voiceMode, S.confirm,
             S.swapFollow, S.burnin, S.volume, S.vibrate, S.contrast,
             S.colorSel[0], S.colorSel[1], S.prematch, S.scoreStyle);
    data_write_raw(path, cfg);
    g_msg_id = STR_PRESET_SAVED;
    g_msg_timer = 180;
}

static void preset_load(int slot)
{
    if (!data_sd_ok()) { g_msg_id = STR_NOSD; g_msg_timer = 180; return; }
    char path[72], line[256];
    preset_path(slot, path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) { g_msg_id = STR_PRESET_LOADED; g_msg_timer = 120; return; }
    int ok = 0;
    if (fgets(line, sizeof(line), f)) ok = settings_apply_line(line);
    fclose(f);
    theme_apply();
    settings_save();
    g_msg_id = ok ? STR_PRESET_LOADED : STR_NOSD;
    g_msg_timer = 180;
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
    snprintf(row, sizeof(row), "%s,%s,%d,%d,%d,%d,%s,%s,\"%s\",%d-%d,%s,%d,%s,%s",
             ts,
             G.mode == MODE_DOUBLE ? T(STR_DOUBLE) : T(STR_SINGLE),
             G.bestOf, G.target, G.handicap[0], G.handicap[1],
             disp_name(&G, 0), disp_name(&G, 1),
             games,
             G.games[0], G.games[1],
             G.winner >= 0 ? disp_name(&G, G.winner) : "-",
             total_points(&G),
             disp_name(&G, G.firstServer & 1),
             disp_name(&G, G.startFlip ? 1 : 0));

    g_saved = data_append("时间,模式,局数,分制,让分左,让分右,左方,右方,各局比分,局分,胜者,总得分,先发球,初始左方", row);

    /* 逐分明细写到独立文件 */
    if (g_saved && G.logLen > 0) {
        static char detail[24000];
        int dn = snprintf(detail, sizeof(detail),
                          "局,本局第几分,得分方,得分后左分,得分后右分,发球方,标记\n");
        for (int i = 0; i < G.logLen && dn < (int)sizeof(detail) - 80; i++) {
            const PointLog *p = &G.log[i];
            const char *who = player_name(G.mode == MODE_DOUBLE ? p->team * 2 : p->team);
            const char *srv = player_name(G.mode == MODE_DOUBLE ? p->server * 2 : p->server);
            const char *mark = p->flag == 1 ? "局点" : p->flag == 2 ? "赛点"
                             : p->flag == 3 ? "平分" : p->flag == 4 ? "局末"
                             : p->flag == 5 ? "赛末" : "";
            int k = snprintf(detail + dn, sizeof(detail) - (size_t)dn,
                             "%d,%d,\"%s\",%d,%d,\"%s\",%s\n",
                             (int)p->game, (int)p->no, who,
                             (int)p->s0, (int)p->s1, srv, mark);
            if (k <= 0) break;
            dn += k;
        }
        data_write_detail(detail);
    }
    g_msg_id = g_saved ? STR_SAVED : STR_NOSD;
}

/* 赛后摘要 CSV：与逐分明细分开，方便直接用 Excel 看关键指标 */
static void save_summary(void)
{
    MatchStats st;
    stats_compute(&G, &st);

    char buf[4096];
    int tp = total_points(&G);
    int n = snprintf(buf, sizeof(buf),
                     "项目,左方,右方,说明\n"
                     "胜者,%s,%s,局分 %d-%d\n"
                     "总得分,%d,%d,不含让分\n"
                     "最长连得,%d,%d,单局内\n"
                     "关键分,%d,%d,共 %d 分\n"
                     "发球得分,%d,%d,左 %d 次发球/右 %d 次发球\n"
                     "平分得分,%d,%d,共 %d 分\n",
                     G.winner == 0 ? disp_name(&G, 0) : "-",
                     G.winner == 1 ? disp_name(&G, 1) : "-",
                     G.games[0], G.games[1],
                     tp / 2, tp - tp / 2,
                     st.run[0], st.run[1],
                     st.keyWon[0], st.keyWon[1], st.keyTotal,
                     st.srvWon[0], st.srvWon[1], st.srvTotal[0], st.srvTotal[1],
                     st.deuceWon[0], st.deuceWon[1], st.deuceTotal);

    for (int i = 0; i < G.gsCount && n < (int)sizeof(buf) - 128; i++) {
        int k = snprintf(buf + n, sizeof(buf) - (size_t)n, "第%d局,%d,%d,局分\n",
                         i + 1, G.gs[i][0], G.gs[i][1]);
        if (k <= 0) break;
        n += k;
    }

    if (!data_write_summary(buf)) g_msg_id = STR_NOSD;
}

static void match_prepare(void)
{
    memset(&G, 0, sizeof(G));
    G.mode = S.mode;
    G.bestOf = S.bestOf;
    G.target = S.target;
    G.handicap[0] = S.handi[0];
    G.handicap[1] = S.handi[1];
    G.name[0] = player_name(0);
    G.name[1] = player_name(1);
    G.name[2] = player_name(2);
    G.name[3] = player_name(3);
    G.firstServer = 0;      /* 赛前流程会改写 */
    G.startFlip = 0;
    G.dblFirst[0] = G.dblFirst[1] = 0;
}

static void match_begin(void)
{
    game_reset(&G);

    g_screen = SCR_PLAY;
    g_pend_team = -1;
    g_msg_id = -1;
    g_saved = 0;
    g_last_point = 0;
    g_last_pt_team = -1;
    g_serve_flash_until = now_ms() + 1200;
    g_break_at = now_ms();
    g_tick_sec = 99;
    g_pause_active = 0;
    g_pause_by = -1;
    g_pause_tick = 99;
    g_detail = 0;
    g_detail_sel = 0;

    audio_clear();
    audio_speak(VC_START);
}

static void start_match(void)
{
    match_prepare();
    if (S.prematch) { prematch_open(); return; }
    match_begin();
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
    g_last_pt_team = team;
    g_pend_team = -1;

    before = game_serving_player(&G);
    ev = game_add_point(&G, team);
    if (before != game_serving_player(&G)) g_serve_flash_until = now_ms() + 1600;
    announce(ev, team, before != game_serving_player(&G));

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

/* ---- 暂停（白牌）：每方每场一次，60 秒 ---- */
static void pause_request(int team)
{
    if (G.phase != PH_PLAY || g_pause_active) return;
    if (team < 0 || team > 1) return;
    if (G.pauseUsed[team]) {                 /* 本场已用完 */
        g_msg_id = STR_PAUSE_DONE;
        g_msg_timer = 120;
        audio_sfx(SFX_GP);
        return;
    }
    G.pauseUsed[team] = 1;
    g_pause_active = 1;
    g_pause_by = team;
    g_pause_start = now_ms();
    g_pause_tick = 99;
    g_pend_team = -1;
    audio_sfx(SFX_SET);
    vib_pulse(0.45f, 120);
}

static void pause_end(void)
{
    if (!g_pause_active) return;
    g_pause_active = 0;
    g_pause_tick = 99;
    audio_sfx(SFX_NAV);
}

static void do_next_game(void)
{
    game_next_game(&G);
    g_swap_at = now_ms();
    g_serve_flash_until = now_ms() + 1200;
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
        int row = rows[g_row];
        if (row == R_START) {
            audio_sfx(SFX_SET);
            start_match();
        } else if (row == R_PRESET) {
            preset_save(g_preset_sel);
            audio_sfx(SFX_SET);
            return;
        } else if (row == R_NAME_L || row == R_NAME_R ||
                   row == R_NAME_L2 || row == R_NAME_R2) {
            /* 姓名行：A 进入拼音编辑器编辑自定义名字 */
            int slot = (row == R_NAME_L) ? 0
                     : (row == R_NAME_L2) ? 1
                     : (row == R_NAME_R) ? (S.mode == MODE_DOUBLE ? 2 : 1) : 3;
            name_editor_open(slot);
            return;
        } else {
            row_adjust(row, +1);
            audio_sfx(SFX_SET);
        }
    }
    if (k & HidNpadButton_B) {
        if (rows[g_row] != R_START) {
            row_adjust(rows[g_row], -1);
            audio_sfx(SFX_NAV);
        }
    }

    /* 模板行：Y 套用 */
    if ((k & HidNpadButton_Y) && rows[g_row] == R_PRESET) {
        preset_load(g_preset_sel);
        audio_sfx(SFX_SET);
    }

    if (g_row < g_row_top) g_row_top = g_row;
    if (g_row >= g_row_top + vis) g_row_top = g_row - vis + 1;
    if (g_row_top > n - vis) g_row_top = n - vis;
    if (g_row_top < 0) g_row_top = 0;
}

/* 当前局第一条明细的绝对索引（回退只能在本局内进行） */
static int cur_game_first_log(void)
{
    for (int i = 0; i < G.logLen; i++)
        if (G.log[i].game >= G.gameNo) return i;
    return G.logLen;
}

static void play_update(u64 k, PadState *pad)
{
    u64 held = padGetButtons(pad);
    int d = nav_dir(pad);

    /* 暂停覆盖层：只允许 A 提前结束 + 倒计时 */
    if (g_pause_active) {
        int remain = 60 - (int)((now_ms() - g_pause_start) / 1000);
        if (remain < 0) remain = 0;
        if (remain != g_pause_tick) {
            g_pause_tick = remain;
            if (remain > 0 && remain <= 10) audio_sfx(SFX_TICK);
            else if (remain == 0) { audio_sfx(SFX_GP); }
        }
        if (remain == 0 || (k & HidNpadButton_A)) pause_end();
        return;
    }

    /* 明细覆盖层：上下选分（自动跨页）、A 回退、Y/B 关闭 */
    if (g_detail == 1) {
        int first = cur_game_first_log();
        if (d) {
            g_detail_sel += d;
            if (g_detail_sel < first) g_detail_sel = first;
            if (g_detail_sel > G.logLen - 1) g_detail_sel = G.logLen - 1;
            if (g_detail_sel < 0) g_detail_sel = 0;
            g_detail_page = g_detail_sel / 12;
            audio_sfx(SFX_NAV);
        }
        if (k & HidNpadButton_A) {
            /* 回退到「选中这一分发生之前」：selected 索引即回退目标日志长度 */
            if (G.logLen > 0 && g_detail_sel >= 0 && g_detail_sel < G.logLen) {
                if (game_restore_to_log(&G, g_detail_sel)) {
                    g_detail = 0;
                    g_pend_team = -1;
                    g_last_point = 0;
                    audio_sfx(SFX_SET);
                    return;
                }
                audio_sfx(SFX_GP);
            } else {
                audio_sfx(SFX_GP);
            }
        }
        if (k & (HidNpadButton_Y | HidNpadButton_B)) {
            g_detail = 0; audio_sfx(SFX_NAV);
        }
        return;
    }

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
        if (k & HidNpadButton_Y) {
            g_detail = 1; g_detail_page = 0; g_detail_sel = G.logLen - 1;
            if (g_detail_sel < cur_game_first_log()) g_detail_sel = cur_game_first_log();
            if (g_detail_sel > 0) g_detail_page = g_detail_sel / 12;
            audio_sfx(SFX_NAV);
            return;
        }
        /* X+Minus 同时按 = 本局清零（原 Y），防误触 */
        if ((held & HidNpadButton_X) && (held & HidNpadButton_Minus)) {
            game_reset_points(&G); audio_sfx(SFX_NAV); return;
        }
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
            g_detail = 0;
            g_screen = SCR_STATS;
            audio_sfx(SFX_NAV);
            return;
        }
    }

    if (k & HidNpadButton_X) do_undo();
    if (k & HidNpadButton_Minus) start_match();
    if (k & HidNpadButton_ZL) audio_sfx(SFX_GP);
    if (k & HidNpadButton_ZR) audio_speak(VC_START);

    /* 长按单侧 L / R 0.5 秒请求暂停（避开 L+R 静音；每次按住只触发一次） */
    if (G.phase == PH_PLAY && !g_pause_active) {
        static u64 l_at = 0, r_at = 0;
        static int l_fired = 0, r_fired = 0;
        int both = (held & HidNpadButton_L) && (held & HidNpadButton_R);
        if (both) { l_at = r_at = 0; }
        else {
            if (held & HidNpadButton_L) {
                if (l_at == 0) l_at = now_ms();
                else if (!l_fired && now_ms() - l_at >= 500) { l_fired = 1; pause_request(team_left(&G)); }
            } else { l_at = 0; l_fired = 0; }
            if (held & HidNpadButton_R) {
                if (r_at == 0) r_at = now_ms();
                else if (!r_fired && now_ms() - r_at >= 500) { r_fired = 1; pause_request(team_right(&G)); }
            } else { r_at = 0; r_fired = 0; }
        }
    }
}

static void stats_update(u64 k, PadState *pad)
{
    int d = nav_dir(pad);

    if (g_detail == 2) {
        if (d) { g_detail_page += d; if (g_detail_page < 0) g_detail_page = 0; audio_sfx(SFX_NAV); }
        if (k & (HidNpadButton_Y | HidNpadButton_B)) { g_detail = 0; audio_sfx(SFX_NAV); }
        return;
    }

    if (k & HidNpadButton_Y) {
        g_detail = 2; g_detail_page = 0; audio_sfx(SFX_NAV);
        return;
    }
    if (k & HidNpadButton_B) {
        g_screen = SCR_SETUP;
        audio_sfx(SFX_NAV);
    }
    if (k & HidNpadButton_A) start_match();
    if (k & HidNpadButton_X) {
        if (!g_saved) save_match();
        else g_msg_id = STR_SAVED;
        save_summary();
        audio_sfx(SFX_SET);
    }
}

/* ------------------------------------------------------------------ */
/*  触屏                                                               */
/* ------------------------------------------------------------------ */

static void touch_tap(int x, int y)
{
    if (g_screen == SCR_NAME) { name_editor_touch(x, y); return; }
    if (g_screen == SCR_PREMATCH) { prematch_touch(x, y); return; }

    /* 暂停中：点屏幕＝结束暂停，禁止在这一下顺带记分 */
    if (g_pause_active) { pause_end(); return; }

    if (g_detail == 1 || g_detail == 2) { g_detail = 0; audio_sfx(SFX_NAV); return; }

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
    settings_load();       /* 读入自定义姓名与全部设置 */
    i18n_set(S.lang);
    theme_apply();
    audio_set_volume(S.volume);

    while (appletMainLoop()) {
        u32 stride = 0;
        u32 *buf;
        u64 k, held;

        padUpdate(&g_pad);
        k = padGetButtonsDown(&g_pad);
        held = padGetButtons(&g_pad);

        /* ZL+ZR 同时按住 0.3 秒 → 回设置（名字编辑里 ZL/ZR 是翻页，禁用） */
        if (g_screen != SCR_NAME) {
            static u64 combo_at = 0;
            if ((held & HidNpadButton_ZL) && (held & HidNpadButton_ZR)) {
                if (combo_at == 0) combo_at = now_ms();
                else if (now_ms() - combo_at >= 300) {
                    combo_at = 0;
                    g_detail = 0;
                    g_screen = SCR_SETUP;
                    audio_sfx(SFX_NAV);
                }
            } else combo_at = 0;
        }

        /* L+R 同时按住 0.25 秒 → 快捷静音 / 恢复（一次按住只切换一次） */
        {
            static u64 mute_at = 0;
            static int mute_fired = 0;
            if ((held & HidNpadButton_L) && (held & HidNpadButton_R)) {
                if (mute_at == 0) mute_at = now_ms();
                else if (!mute_fired && now_ms() - mute_at >= 250) {
                    mute_fired = 1;
                    g_muted = g_muted ? 0 : 1;
                    audio_set_volume(g_muted ? 0 : S.volume);
                    vib_pulse(0.35f, 90);
                    if (!g_muted) audio_sfx(SFX_SET);
                }
            } else { mute_at = 0; mute_fired = 0; }
        }

        if (k & HidNpadButton_Plus) break;

        if ((g_frame & 31) == 0) {
            check_mode(win, &fb);
            input_recover();
        }

        if      (g_screen == SCR_SETUP)    setup_update(k, &g_pad);
        else if (g_screen == SCR_PLAY)     play_update(k, &g_pad);
        else if (g_screen == SCR_PREMATCH) prematch_update(k, &g_pad);
        else if (g_screen == SCR_NAME)     name_editor_update(k, &g_pad);
        else                               stats_update(k, &g_pad);

        touch_poll();
        apply_burnin();
        vib_tick();
        if (g_msg_timer > 0) { g_msg_timer--; if (g_msg_timer == 0) g_msg_id = -1; }
        if ((g_frame & 63) == 0) data_flush_pending();

        buf = (u32 *)framebufferBegin(&fb, &stride);
        gfx_set_target(buf, (int)stride / 4, g_fb_w, g_fb_h);

        switch (g_screen) {
        case SCR_SETUP: draw_setup(); break;
        case SCR_PLAY:
            draw_play(&G);
            if (g_detail == 1) draw_point_log(&G, 1, g_detail_page, g_detail_sel, NULL);
            if (g_pause_active) draw_pause(&G);
            break;
        case SCR_NAME:  draw_name_editor(); break;
        case SCR_PREMATCH: draw_prematch(); break;
        default:
            if (g_detail == 2) draw_point_log(&G, 0, g_detail_page, -1, NULL);
            else draw_stats(&G);
            break;
        }

        framebufferEnd(&fb);
        g_frame++;
    }

    audio_shutdown();
    data_unmount();
    framebufferClose(&fb);
    return 0;
}
