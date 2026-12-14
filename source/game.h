/*
 * game.h — 比赛规则引擎
 *
 * 设计要点：分数永远挂在「选手身份」上，换边只改「显示映射」。
 *   team 0 = 开赛时在左边的一方       team 1 = 开赛时在右边的一方
 *   flip   = 1 表示当前显示左右互换（换边）
 * 这样换边不会碰分数，撤销也能把 flip 一起回滚。
 */
#pragma once

#include <switch.h>

#define GAME_MAX_HIST    256
#define GAME_MAX_POINTS  1200
#define GAME_MAX_GAMES   7

typedef enum { MODE_SINGLE = 0, MODE_DOUBLE = 1 } GameMode;

typedef enum {
    PH_PLAY  = 0,   /* 进行中 */
    PH_GAME  = 1,   /* 一局结束，等确认（局间倒计时跑在这里） */
    PH_MATCH = 2,   /* 全场结束 */
    PH_SWAP  = 3    /* 换边提示中，输入冻结 */
} GamePhase;

typedef enum {
    EV_NONE = 0,
    EV_POINT,        /* 普通得分 */
    EV_GAME_POINT,   /* 这一分造成局点 */
    EV_MATCH_POINT,  /* 这一分造成赛点 */
    EV_GAME_END,     /* 本局结束 */
    EV_MATCH_END,    /* 全场结束 */
    EV_SWAP_5        /* 决胜局 5 分换边 */
} GameEvent;

typedef struct {
    short s0, s1;
    short played;
    short deuce, deuceFrom;
    short flip, decidedDone, curveLen, logLen;
    short srvTeam, servesLeft;
    short srvCnt0, srvCnt1;
    unsigned char g0, g1, phase;
} GameSnap;

typedef struct {
    unsigned char game;
    short s0, s1;
} GameCurve;

/* 逐分明细（无时间戳）：局号 / 局内第几分 / 得分方 / 得分后比分 / 发球方 / 标记 */
typedef struct {
    unsigned char game;      /* 局号，1 起 */
    unsigned char no;        /* 本局第几分，1 起（不含让分） */
    unsigned char team;      /* 得分方 0/1 */
    unsigned char s0, s1;    /* 得分后比分 */
    unsigned char server;    /* 这一分的发球方 0/1（得分前） */
    unsigned char flag;      /* 0 普通 1 局点 2 赛点 3 平分 4 局末 5 赛末 */
} PointLog;

typedef struct {
    GameMode mode;
    int target;              /* 11 / 21 */
    int bestOf;              /* 3 / 5 / 7 */
    int handicap[2];

    const char *name[4];     /* 单打用 0、1；双打 0/1 为左队，2/3 为右队 */

    int s[2];
    int games[2];
    int gameNo;
    int played;              /* 本局已打出的分（不含让分） */
    int deuce;
    int deuceFrom;

    /* 发球：ITTF 2.13 —— 每 2 分发球权交换；10 平后每 1 分交换。
     * srvCnt[] 是「该队本届比赛已开始的发球轮数」，跨局累计，
     * 双打靠它决定这一轮由队里哪位发（A→B 轮转，规则 2.13.4）。 */
    int srvTeam;             /* 当前发球方 0/1 */
    int srvCnt[2];
    int servesLeft;          /* 本轮还剩几个发球 */

    int phase;
    int gameWinner;
    int winner;              /* 全场赢家（PH_MATCH 时有效） */
    int flip;
    int decidedDone;

    /* 赛前猜先结果：整场不变，所以不进比分快照（撤销不会改动它们） */
    unsigned char firstServer;   /* 第一局先发球的一方 0/1 */
    unsigned char startFlip;     /* 开局朝向：1 = 身份 1 显示在左边 */
    unsigned char dblFirst[2];   /* 双打：该队首轮由队内第几位先发 0/1 */

    int gsCount;
    int gs[GAME_MAX_GAMES][2];

    int histLen;
    GameSnap hist[GAME_MAX_HIST];

    int curveLen;
    GameCurve curve[GAME_MAX_POINTS];

    int logLen;
    PointLog log[GAME_MAX_POINTS];

    unsigned char pauseUsed[2];  /* 白牌暂停：每方每场是否已用 0/1 */
} Game;

void game_reset(Game *g);                       /* 清空、回到第一局 */
void game_reset_points(Game *g);                /* 本局清零（可撤销） */
GameEvent game_add_point(Game *g, int team);
void game_undo(Game *g);
int  game_restore_to_log(Game *g, int target_log);  /* 回退到第 target_log 条记录发生前 */
void game_next_game(Game *g);                   /* 从 PH_GAME 进入 PH_SWAP */
void game_finish_swap(Game *g);                 /* PH_SWAP → PH_PLAY */

int game_games_needed(const Game *g);
int game_is_game_point(const Game *g, int team);
int game_is_match_point(const Game *g, int team);
int game_deciding(const Game *g);
int game_serving_player(const Game *g);         /* 0..3 */
int game_receiving_player(const Game *g);       /* 0..3，双打接发球员 */
int game_serving_team(const Game *g);
int game_serve_left(const Game *g);             /* 本轮还剩几个发球 */
int game_serve_block(const Game *g);            /* 本轮的球数：2，平分为 1 */
int game_first_server(const Game *g);           /* 本局首先发球的一方 */
int game_left_team(const Game *g);              /* 当前显示在左边的一方 */
int game_team_of_player(int player);
