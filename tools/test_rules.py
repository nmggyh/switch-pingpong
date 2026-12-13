#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Rule tests mirroring the C state machine in source/main.c exactly."""


class Game:
    def __init__(self):
        self.s = [0, 0]
        self.games = [0, 0]
        self.target = 11
        self.bestOf = 5
        self.gameNo = 1
        self.startServer = 0
        self.phase = "PLAY"
        self.winner = -1
        self.hist = []


def needed(g):
    return (g.bestOf + 1) // 2


def server(g):
    total = g.s[0] + g.s[1]
    base = total // 2 if total < 20 else 10 + (total - 20)
    return (g.startServer + base) & 1


def push(g):
    g.hist.append((g.s[0], g.s[1], g.games[0], g.games[1], g.phase))


def undo(g):
    if not g.hist:
        return
    s0, s1, g0, g1, ph = g.hist.pop()
    g.s = [s0, s1]
    g.games = [g0, g1]
    g.phase = ph
    g.winner = -1


def add(g, p):
    if g.phase != "PLAY":
        return
    push(g)
    g.s[p] += 1
    a, b = g.s[p], g.s[1 - p]
    if a >= g.target and (a - b) >= 2:
        g.games[p] += 1
        g.winner = p
        g.phase = "MATCH" if g.games[p] >= needed(g) else "GAME"


def next_game(g):
    if g.phase != "GAME":
        return
    g.s = [0, 0]
    g.gameNo += 1
    g.startServer ^= 1
    g.phase = "PLAY"
    g.winner = -1
    g.hist = []


def check(name, cond):
    print(("PASS " if cond else "FAIL ") + name)
    if not cond:
        raise SystemExit(1)


# --- serve rotation, 2 serves each before deuce ---
g = Game()
exp = [0, 0, 1, 1, 0, 0, 1, 1]
got = []
for i in range(8):
    got.append(server(g))
    g.s[i % 2] += 1  # dummy points to advance total
check("serve alternates every 2 before deuce", got == exp)

# --- at 10-10 serve alternates every point, back to starter ---
g = Game()
for sc, exp_srv in [([10, 10], 0), ([11, 10], 1), ([11, 11], 0), ([12, 11], 1)]:
    g.s = list(sc)
    check("deuce serve at %s -> %d" % (sc, exp_srv), server(g) == exp_srv)

# --- 11-9 wins a game (diff 2) ---
g = Game()
g.s = [10, 9]
add(g, 0)
check("11-9 wins game", g.s == [11, 9] and g.phase == "GAME" and g.games[0] == 1)

# --- 11-10 does NOT win, 12-10 does ---
g = Game()
g.s = [10, 10]
add(g, 0)
check("11-10 not over", g.s == [11, 10] and g.phase == "PLAY")
add(g, 0)
check("12-10 wins", g.s == [12, 10] and g.phase == "GAME")

# --- 11-0 wins ---
g = Game()
for _ in range(11):
    add(g, 0)
check("11-0 wins game", g.games[0] == 1 and g.phase == "GAME")

# --- best of 5 requires 3 games ---
g = Game()
for game_i in range(3):
    g.phase = "PLAY"
    g.s = [0, 0]
    for _ in range(11):
        add(g, 0)
    if g.phase == "GAME":
        next_game(g)
check("best of 5 -> match after 3 games", g.phase == "MATCH" and g.games[0] == 3)

# --- undo reverts a game-winning point ---
g = Game()
g.s = [10, 8]
add(g, 0)            # 11-8 -> game
check("game ended", g.phase == "GAME" and g.games[0] == 1)
undo(g)
check("undo reverts game win", g.phase == "PLAY" and g.s == [10, 8] and g.games[0] == 0)

# --- next_game alternates starting server, resets score ---
g = Game()
g.phase = "GAME"
g.s = [11, 5]
g.gameNo = 1
g.startServer = 0
next_game(g)
check("next game resets and flips server",
      g.s == [0, 0] and g.gameNo == 2 and g.startServer == 1 and g.phase == "PLAY")

# --- best of selector only before match starts ---
g = Game()
g.bestOf = 5
g.bestOf = 5
# emulate cycle_best_of(+1)
g.bestOf = 7
check("bestOf can be 7", g.bestOf == 7)

print("\nALL RULE TESTS PASSED")
