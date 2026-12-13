/*
 * game.c — 规则引擎实现
 *
 * 规则来源（ITTF 现行）：
 *  · 11 分制：先到 11 且净胜 2 分；10 平后每 1 分换发
 *  · 21 分制（老规则）：先到 21 且净胜 2 分；20 平后每 1 分换发
 *  · 每 2 分换发球（双打同样 2 分一换，发球人在本队两人之间轮转）
 *  · 双打发球顺序：A → X → B → Y（A/B 一队，X/Y 一队）
 *  · 每局结束交换场地；决胜局一方先到 5 分交换场地
 */
#include "game.h"

#include <string.h>

int game_team_of_player(int player) { return (player < 2) ? 0 : 1; }

int game_games_needed(const Game *g) { return (g->bestOf + 1) / 2; }

int game_left_team(const Game *g) { return g->flip ? 1 : 0; }

int game_deciding(const Game *g) { return g->gameNo >= g->bestOf; }

/* 已经完成的发球「组」数：正常每 2 分一组，平分后每 1 分一组 */
static int serve_blocks(const Game *g)
{
    if (g->deuce) return g->deuceFrom / 2 + (g->played - g->deuceFrom);
    return g->played / 2;
}

int game_serving_player(const Game *g)
{
    /* 双打顺序 A(0) → X(2) → B(1) → Y(3)；单打就是 0 → 1 */
    static const int order4[4] = { 0, 2, 1, 3 };
    int n = (g->mode == MODE_DOUBLE) ? 4 : 2;
    int idx = (g->serveStart + serve_blocks(g)) % n;
    if (idx < 0) idx += n;
    return (g->mode == MODE_DOUBLE) ? order4[idx] : idx;
}

int game_serving_team(const Game *g) { return game_team_of_player(game_serving_player(g)); }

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
    g->serveStart = 0;
    g->phase = PH_PLAY;
    g->gameWinner = -1;
    g->winner = -1;
    g->flip = 0;
    g->decidedDone = 0;
    g->histLen = 0;
    g->gsCount = 0;
    memset(g->gs, 0, sizeof(g->gs));

    g->curveLen = 0;
    g->curve[0].game = 1;
    g->curve[0].s0 = (short)g->s[0];
    g->curve[0].s1 = (short)g->s[1];
    g->curveLen = 1;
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
    g->winner = -1;
    g->gameWinner = -1;
    if (g->phase == PH_SWAP) g->phase = PH_PLAY;
}

GameEvent game_add_point(Game *g, int team)
{
    if (g->phase != PH_PLAY) return EV_NONE;
    if (team != 0 && team != 1) return EV_NONE;

    int gp0 = game_is_game_point(g, 0);
    int gp1 = game_is_game_point(g, 1);

    push_hist(g);

    g->s[team]++;
    g->played++;

    if (g->curveLen < GAME_MAX_POINTS) {
        g->curve[g->curveLen].game = (unsigned char)g->gameNo;
        g->curve[g->curveLen].s0 = (short)g->s[0];
        g->curve[g->curveLen].s1 = (short)g->s[1];
        g->curveLen++;
    }

    if (!g->deuce && g->s[0] >= g->target - 1 && g->s[1] >= g->target - 1) {
        g->deuce = 1;
        g->deuceFrom = g->played;
    }

    int a = g->s[team], b = g->s[1 - team];
    if (a >= g->target && (a - b) >= 2) {
        g->games[team]++;
        g->gameWinner = team;
        if (g->gsCount < GAME_MAX_GAMES) {
            g->gs[g->gsCount][0] = g->s[0];
            g->gs[g->gsCount][1] = g->s[1];
            g->gsCount++;
        }
        if (g->games[team] >= game_games_needed(g)) {
            g->phase = PH_MATCH;
            g->winner = team;
            return EV_MATCH_END;
        }
        g->phase = PH_GAME;
        return EV_GAME_END;
    }

    /* 决胜局一方先到 5 分换边（只做一次） */
    if (!g->decidedDone && game_deciding(g) && (g->s[0] == 5 || g->s[1] == 5)) {
        g->decidedDone = 1;
        g->flip ^= 1;
        g->phase = PH_SWAP;
        return EV_SWAP_5;
    }

    int ngp0 = game_is_game_point(g, 0);
    int ngp1 = game_is_game_point(g, 1);
    if (ngp0 && !gp0) return game_is_match_point(g, 0) ? EV_MATCH_POINT : EV_GAME_POINT;
    if (ngp1 && !gp1) return game_is_match_point(g, 1) ? EV_MATCH_POINT : EV_GAME_POINT;
    return EV_POINT;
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
    g->serveStart = (g->serveStart + 1) % ((g->mode == MODE_DOUBLE) ? 4 : 2);
    g->flip ^= 1;                 /* 每局结束换边 */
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
    g->s[0] = g->handicap[0];
    g->s[1] = g->handicap[1];
    g->played = 0;
    g->deuce = 0;
    g->deuceFrom = 0;
}
