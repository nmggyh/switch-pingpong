/*
 * game.c — 规则引擎实现
 *
 * 规则来源（ITTF 现行手册）：
 *  · 2.11/2.13 11 分制：先到 11 且净胜 2 分；10 平后每 1 分换发
 *  · 21 分制（老规则，本程序可选）：先到 21 且净胜 2 分；20 平后每 1 分换发
 *  · 2.13.3 每 2 分换发球
 *  · 2.13.4/2.13.5 双打：A→X→B→Y 依次发，每人 2 分，接发球方随之轮换
 *  · 2.13.6 一局先发球的一方，下一局先接发球
 *  · 2.13.7 决胜局一方先到 5 分交换方位
 *  · 4.1.1.1 报分：先报「下一回合即将发球一方」的得分，再报对方
 *  · 4.1.1.2 开局和交换发球员时，报完比分后报出下一回合发球员
 */
#include "game.h"

#include <string.h>

int game_team_of_player(int player) { return (player < 2) ? 0 : 1; }

int game_games_needed(const Game *g) { return (g->bestOf + 1) / 2; }

int game_left_team(const Game *g) { return g->flip ? 1 : 0; }

int game_deciding(const Game *g) { return g->gameNo >= g->bestOf; }

/* 一轮发几个球：平分（10 平 / 20 平）后每 1 分换发 */
int game_serve_block(const Game *g) { return g->deuce ? 1 : 2; }

int game_serve_left(const Game *g) { return g->servesLeft; }

/* 本局首先发球的一方：首局按猜先结果，之后每局交替（规则 2.13.6） */
int game_first_server(const Game *g)
{
    return (g->firstServer ^ ((g->gameNo - 1) & 1)) & 1;
}

static void start_serve_block(Game *g, int team)
{
    g->srvTeam = team & 1;
    g->srvCnt[g->srvTeam]++;          /* 跨局累计，双打靠它轮换队内两人 */
    g->servesLeft = game_serve_block(g);
}

int game_serving_player(const Game *g)
{
    int n = g->srvCnt[g->srvTeam] - 1;   /* 该队第几次发球（0 起） */
    if (n < 0) n = 0;

    if (g->mode == MODE_DOUBLE) {
        /* 队内两人交替；首轮由谁发由猜先后指定（规则 2.13.4 允许该对自行决定） */
        int first = g->dblFirst[g->srvTeam] & 1;
        return g->srvTeam * 2 + ((n + first) & 1);
    }

    return g->srvTeam;
}

/* 双打接发球员：与发球员同序号的对面选手（A→X→B→Y） */
int game_receiving_player(const Game *g)
{
    int srv = game_serving_player(g);
    if (g->mode != MODE_DOUBLE) return 1 - g->srvTeam;
    return (1 - g->srvTeam) * 2 + (srv & 1);
}

int game_serving_team(const Game *g) { return g->srvTeam; }

/* 这一分打完后推进发球权 */
static void advance_serve(Game *g)
{
    g->servesLeft--;

    /* 平分后每分一换；平分那一刻即使本轮还有剩球也立刻交接 */
    if (g->servesLeft <= 0 || g->deuce)
        start_serve_block(g, 1 - g->srvTeam);
}

int game_is_game_point(const Game *g, int team)
{
    if (g->phase != PH_PLAY) return 0;
    int a = g->s[team] + 1;
    int b = g->s[1 - team];
    return (a >= g->target && (a - b) >= 2);
}

int game_is_match_point(const Game *g, int team)
{
    return game_is_game_point(g, team) && (g->games[team] + 1 >= game_games_needed(g));
}

void game_reset(Game *g)
{
    if (g->bestOf != 3 && g->bestOf != 5 && g->bestOf != 7) g->bestOf = 5;
    if (g->target < 11) g->target = 11;
    if (g->target > 21) g->target = 21;
    if (g->mode != MODE_DOUBLE) g->mode = MODE_SINGLE;
    if (g->handicap[0] < 0) g->handicap[0] = 0;
    if (g->handicap[1] < 0) g->handicap[1] = 0;
    if (g->handicap[0] > 9) g->handicap[0] = 9;
    if (g->handicap[1] > 9) g->handicap[1] = 9;

    g->s[0] = g->handicap[0];
    g->s[1] = g->handicap[1];
    g->games[0] = g->games[1] = 0;
    g->gameNo = 1;
    g->played = 0;
    g->deuce = 0;
    g->deuceFrom = 0;
    g->srvCnt[0] = g->srvCnt[1] = 0;
    g->srvTeam = 0;
    g->servesLeft = 0;
    start_serve_block(g, game_first_server(g));
    g->phase = PH_PLAY;
    g->gameWinner = -1;
    g->winner = -1;
    g->flip = g->startFlip ? 1 : 0;   /* 开局朝向由猜先选边决定 */
    g->decidedDone = 0;
    g->histLen = 0;
    g->pauseUsed[0] = g->pauseUsed[1] = 0;   /* 暂停每场一次，开赛清零（不进比分快照） */
    g->gsCount = 0;
    memset(g->gs, 0, sizeof(g->gs));

    g->curveLen = 0;
    g->curve[0].game = 1;
    g->curve[0].s0 = (short)g->s[0];
    g->curve[0].s1 = (short)g->s[1];
    g->curveLen = 1;

    g->logLen = 0;
}

static void push_hist(Game *g)
{
    if (g->histLen >= GAME_MAX_HIST) {
        /* 满了就整体前移一格（丢最旧的），保证还能撤销 */
        memmove(&g->hist[0], &g->hist[1], sizeof(GameSnap) * (GAME_MAX_HIST - 1));
        g->histLen = GAME_MAX_HIST - 1;
    }
    GameSnap *sn = &g->hist[g->histLen++];
    sn->s0 = (short)g->s[0];
    sn->s1 = (short)g->s[1];
    sn->g0 = (unsigned char)g->games[0];
    sn->g1 = (unsigned char)g->games[1];
    sn->phase = (unsigned char)g->phase;
    sn->played = (short)g->played;
    sn->deuce = (short)g->deuce;
    sn->deuceFrom = (short)g->deuceFrom;
    sn->flip = (short)g->flip;
    sn->decidedDone = (short)g->decidedDone;
    sn->curveLen = (short)g->curveLen;
    sn->logLen = (short)g->logLen;
    sn->srvTeam = (short)g->srvTeam;
    sn->servesLeft = (short)g->servesLeft;
    sn->srvCnt0 = (short)g->srvCnt[0];
    sn->srvCnt1 = (short)g->srvCnt[1];
}

void game_undo(Game *g)
{
    if (g->histLen <= 0) return;
    GameSnap *sn = &g->hist[--g->histLen];
    g->s[0] = sn->s0;
    g->s[1] = sn->s1;
    g->games[0] = sn->g0;
    g->games[1] = sn->g1;
    g->phase = sn->phase;
    g->played = sn->played;
    g->deuce = sn->deuce;
    g->deuceFrom = sn->deuceFrom;
    g->flip = sn->flip;
    g->decidedDone = sn->decidedDone;
    g->curveLen = sn->curveLen;
    g->logLen = sn->logLen;
    g->srvTeam = sn->srvTeam;
    g->servesLeft = sn->servesLeft;
    g->srvCnt[0] = sn->srvCnt0;
    g->srvCnt[1] = sn->srvCnt1;
    g->winner = -1;
    g->gameWinner = -1;
    if (g->phase == PH_SWAP) g->phase = PH_PLAY;
}

/* 把这一分写进明细；flag 由调用处按事件给定 */
static void push_log(Game *g, int team, int no, int s0, int s1, int server, int flag)
{
    if (g->logLen >= GAME_MAX_POINTS) {
        memmove(&g->log[0], &g->log[1], sizeof(PointLog) * (GAME_MAX_POINTS - 1));
        g->logLen = GAME_MAX_POINTS - 1;
    }
    PointLog *p = &g->log[g->logLen++];
    p->game = (unsigned char)g->gameNo;
    p->no = (unsigned char)no;
    p->team = (unsigned char)team;
    p->s0 = (unsigned char)s0;
    p->s1 = (unsigned char)s1;
    p->server = (unsigned char)server;
    p->flag = (unsigned char)flag;
}

GameEvent game_add_point(Game *g, int team)
{
    if (g->phase != PH_PLAY) return EV_NONE;
    if (team != 0 && team != 1) return EV_NONE;

    int gp0 = game_is_game_point(g, 0);
    int gp1 = game_is_game_point(g, 1);
    int server_before = g->srvTeam;   /* 这一分的发球方（推进前） */

    push_hist(g);

    g->s[team]++;
    g->played++;

    if (g->curveLen < GAME_MAX_POINTS) {
        g->curve[g->curveLen].game = (unsigned char)g->gameNo;
        g->curve[g->curveLen].s0 = (short)g->s[0];
        g->curve[g->curveLen].s1 = (short)g->s[1];
        g->curveLen++;
    }

    int became_deuce = 0;
    if (!g->deuce && g->s[0] >= g->target - 1 && g->s[1] >= g->target - 1) {
        g->deuce = 1;
        g->deuceFrom = g->played;
        became_deuce = 1;
    }

    /* 发球权先推进：报分要用「下一回合发球方」的比分在前（规则 4.1.1.1） */
    advance_serve(g);

    int ev = EV_POINT;
    int a = g->s[team], b = g->s[1 - team];
    int no = g->played;
    int s0 = g->s[0], s1 = g->s[1];

    if (a >= g->target && (a - b) >= 2) {
        int match_end;
        g->games[team]++;
        g->gameWinner = team;
        if (g->gsCount < GAME_MAX_GAMES) {
            g->gs[g->gsCount][0] = g->s[0];
            g->gs[g->gsCount][1] = g->s[1];
            g->gsCount++;
        }
        match_end = (g->games[team] >= game_games_needed(g));
        if (match_end) {
            g->phase = PH_MATCH;
            g->winner = team;
            ev = EV_MATCH_END;
        } else {
            g->phase = PH_GAME;
            ev = EV_GAME_END;
        }
        push_log(g, team, no, s0, s1, server_before, match_end ? 5 : 4);
        return (GameEvent)ev;
    }

    /* 决胜局一方先到 5 分换边（只做一次） */
    if (!g->decidedDone && game_deciding(g) && (g->s[0] == 5 || g->s[1] == 5)) {
        g->decidedDone = 1;
        g->flip ^= 1;
        g->phase = PH_SWAP;
        push_log(g, team, no, s0, s1, server_before, became_deuce ? 3 : 0);
        return EV_SWAP_5;
    }

    int ngp0 = game_is_game_point(g, 0);
    int ngp1 = game_is_game_point(g, 1);
    if (ngp0 && !gp0) {
        ev = game_is_match_point(g, 0) ? EV_MATCH_POINT : EV_GAME_POINT;
    } else if (ngp1 && !gp1) {
        ev = game_is_match_point(g, 1) ? EV_MATCH_POINT : EV_GAME_POINT;
    }
    push_log(g, team, no, s0, s1, server_before,
             became_deuce ? 3 : (ev == EV_MATCH_POINT ? 2 : (ev == EV_GAME_POINT ? 1 : 0)));
    return (GameEvent)ev;
}

void game_next_game(Game *g)
{
    if (g->phase != PH_GAME) return;

    g->s[0] = g->handicap[0];
    g->s[1] = g->handicap[1];
    g->played = 0;
    g->deuce = 0;
    g->deuceFrom = 0;
    g->gameNo++;
    if (g->gameNo > g->bestOf) g->gameNo = g->bestOf;
    g->flip ^= 1;                 /* 每局结束换边 */
    start_serve_block(g, game_first_server(g));   /* 每局首先发球方交替 */
    g->decidedDone = 0;
    g->gameWinner = -1;
    g->histLen = 0;
    g->phase = PH_SWAP;

    if (g->curveLen < GAME_MAX_POINTS) {
        g->curve[g->curveLen].game = (unsigned char)g->gameNo;
        g->curve[g->curveLen].s0 = (short)g->s[0];
        g->curve[g->curveLen].s1 = (short)g->s[1];
        g->curveLen++;
    }
}

void game_finish_swap(Game *g)
{
    if (g->phase == PH_SWAP) g->phase = PH_PLAY;
}

void game_reset_points(Game *g)
{
    if (g->phase != PH_PLAY) return;
    push_hist(g);
    /* 抹掉本局已记的明细（撤销时会随 logLen 一起恢复） */
    while (g->logLen > 0 && g->log[g->logLen - 1].game == g->gameNo) g->logLen--;
    g->s[0] = g->handicap[0];
    g->s[1] = g->handicap[1];
    g->played = 0;
    g->deuce = 0;
    g->deuceFrom = 0;
    start_serve_block(g, game_first_server(g));   /* 本局重来，发球也回到开局 */
}

/* 回退到「第 target_log 条记录发生之前」的状态。
 * 实现方式：反复 game_undo 直到 logLen 降到 target_log。
 * 仅在本局内有效（game_next_game 会清空 hist）。成功返回 1。 */
int game_restore_to_log(Game *g, int target_log)
{
    if (target_log < 0) target_log = 0;
    if (target_log >= g->logLen) return 0;   /* 没有可回退的 */
    while (g->histLen > 0 && g->logLen > target_log)
        game_undo(g);
    /* 撤销可能把 phase 从 PLAY 拉回 PLAY，确保停在可继续记分的状态 */
    if (g->phase == PH_SWAP) g->phase = PH_PLAY;
    return 1;
}
