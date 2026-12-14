#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Rules mirror of source/game.c —— 纯逻辑回归，改 C 之前先在这里验一遍。

覆盖：
  · 每 2 分换发；10 平（20 平）后每 1 分换发
  · 双打 A→X→B→Y 轮转，跨局接着轮（ITTF 2.13.4）
  · 每局首先发球方交替（2.13.6）
  · 报分先报发球方（4.1.1.1）
"""

SINGLE, DOUBLE = 0, 1


class Game:
    def __init__(self, mode=SINGLE, target=11, bestOf=5, first_srv=0, dbl_first=(0, 0)):
        self.mode = mode
        self.target = target
        self.bestOf = bestOf
        self.first_srv = first_srv            # 猜先结果：首局先发球的一方
        self.dbl_first = dbl_first            # 双打：各队首轮由队内第几位先发
        self.s = [0, 0]
        self.games = [0, 0]
        self.gameNo = 1
        self.played = 0
        self.deuce = 0
        self.srvTeam = 0
        self.srvCnt = [0, 0]
        self.servesLeft = 0
        self.phase = "PLAY"
        self.winner = -1
        self.gameWinner = -1
        self.hist = []
        self.start_block(self.first_server())

    # --- serve ------------------------------------------------------
    def block_len(self):
        return 1 if self.deuce else 2

    def first_server(self):
        return (self.first_srv ^ ((self.gameNo - 1) & 1)) & 1

    def start_block(self, team):
        self.srvTeam = team & 1
        self.srvCnt[self.srvTeam] += 1
        self.servesLeft = self.block_len()

    def serving_player(self):
        n = max(self.srvCnt[self.srvTeam] - 1, 0)
        if self.mode == DOUBLE:
            return self.srvTeam * 2 + ((n + self.dbl_first[self.srvTeam]) & 1)
        return self.srvTeam

    def advance_serve(self):
        self.servesLeft -= 1
        if self.servesLeft <= 0 or self.deuce:
            self.start_block(1 - self.srvTeam)

    # --- score ------------------------------------------------------
    def needed(self):
        return (self.bestOf + 1) // 2

    def push(self):
        self.hist.append((list(self.s), list(self.games), self.phase, self.played,
                          self.deuce, self.srvTeam, self.servesLeft, list(self.srvCnt)))

    def undo(self):
        if not self.hist:
            return
        s, g, ph, pl, de, st, sl, cnt = self.hist.pop()
        self.s, self.games, self.phase = list(s), list(g), ph
        self.played, self.deuce = pl, de
        self.srvTeam, self.servesLeft, self.srvCnt = st, sl, list(cnt)
        self.winner = self.gameWinner = -1

    def add(self, team):
        """返回 (event, 报分顺序里的第一个数, 换发球了吗)"""
        if self.phase != "PLAY":
            return None
        before = self.srvTeam
        self.push()
        self.s[team] += 1
        self.played += 1

        if not self.deuce and self.s[0] >= self.target - 1 and self.s[1] >= self.target - 1:
            self.deuce = 1

        self.advance_serve()

        a, b = self.s[team], self.s[1 - team]
        changed = before != self.srvTeam
        first = self.s[self.srvTeam]          # 规则 4.1.1.1：发球方比分在前

        if a >= self.target and (a - b) >= 2:
            self.games[team] += 1
            self.gameWinner = team
            if self.games[team] >= self.needed():
                self.phase = "MATCH"
                self.winner = team
                return ("MATCH_END", first, changed)
            self.phase = "GAME"
            return ("GAME_END", first, changed)
        return ("POINT", first, changed)

    def next_game(self):
        if self.phase != "GAME":
            return
        self.s = [0, 0]
        self.played = 0
        self.deuce = 0
        self.gameNo = min(self.gameNo + 1, self.bestOf)
        self.start_block(self.first_server())
        self.phase = "PLAY"
        self.gameWinner = -1
        self.hist = []


def check(name, cond):
    print(("PASS " if cond else "FAIL ") + name)
    if not cond:
        raise SystemExit(1)


# --- 单打：每 2 分换发 ------------------------------------------------
g = Game()
seq = []
for i in range(8):
    seq.append(g.serving_player())
    g.add(i % 2)
check("单打 2 分一换: 0,0,1,1,0,0,1,1", seq == [0, 0, 1, 1, 0, 0, 1, 1])

# --- 10 平后每 1 分换发 ------------------------------------------------
g = Game()
for i in range(20):                       # 打到 10-10
    g.add(i % 2)
check("到 10-10 触发平分", g.deuce == 1 and g.s == [10, 10])
seq = []
for k in range(5):                        # 10-10 → 11-10 → 11-11 → 12-11 → 12-12 → 13-12
    seq.append(g.serving_player())
    g.add(k % 2)
# 20 分那一球是右队发的，所以 10-10 之后先由左队发，之后每分一换
check("平分后每 1 分换发", seq == [0, 1, 0, 1, 0], )

# --- 双打：A(0) → X(2) → B(1) → Y(3) ---------------------------------
g = Game(mode=DOUBLE)
seq = []
for i in range(8):
    seq.append(g.serving_player())
    g.add(i % 2)
check("双打 A→X→B→Y，每人连发 2 分", seq == [0, 0, 2, 2, 1, 1, 3, 3])

# --- 下一局先发球方是上一局先接发球方，且队内轮转接着走 --------------
g = Game(mode=DOUBLE)
for _ in range(11):                       # 11-0 拿下第一局
    g.add(0)
check("第一局结束", g.phase == "GAME")
g.next_game()

check("第二局由右队先发（2.13.6）", g.srvTeam == 1)
check("第二局发球员是 Y(3)", g.serving_player() == 3)
seq = []
for i in range(4):
    seq.append(g.serving_player())
    g.add(i % 2)
# 队内两人交替接着上一局走：Y → B → X → A
check("第二局 Y 连发 2 分，然后 B 2 分", seq == [3, 3, 1, 1])

# --- 报分顺序：发球方比分在前（4.1.1.1）-----------------------------
g = Game()
ok = True
for i in range(21):
    ev = g.add(i % 2)
    if ev and ev[1] != g.s[g.srvTeam]:
        ok = False
check("每一分报出的第一个数都是发球方的分", ok)

g = Game()
g.add(1)
g.add(1)                                  # 0-2，换发
check("0-2 之后发球方变右队", g.srvTeam == 1)
ev = g.add(0)                             # 1-2，仍是右队发
check("1-2 报分先报右队的 2", ev[1] == 2)

# --- 11-9 / 12-10 ------------------------------------------------------
g = Game()
g.s = [10, 9]
g.add(0)
check("11-9 结束本局", g.phase == "GAME" and g.games[0] == 1)

g = Game()
g.s = [10, 10]
g.add(0)
check("11-10 不结束", g.phase == "PLAY")
g.add(0)
check("12-10 结束", g.phase == "GAME")

# --- 五局三胜 ---------------------------------------------------------
g = Game(bestOf=5)
for _ in range(3):
    for _ in range(11):
        g.add(0)
    g.next_game()
check("五局三胜 3-0 收场", g.phase == "MATCH" and g.games[0] == 3)

# --- 21 分制 20 平 ----------------------------------------------------
g = Game(target=21)
for i in range(40):
    g.add(i % 2)
check("21 分制 20-20 平分", g.deuce == 1 and g.s == [20, 20])
seq = []
for k in range(4):                        # 20-20 → 21-20 → 21-21 → 22-21 → 22-22
    seq.append(g.serving_player())
    g.add(k % 2)
check("20 平后每 1 分换发", seq == [0, 1, 0, 1])

# --- 撤销能回到上一分的发球 -------------------------------------------
g = Game()
g.add(0)
g.add(0)
g.add(0)
before = (g.srvTeam, g.servesLeft, g.s[:])
g.add(0)
g.undo()
check("撤销后发球状态一起回滚", (g.srvTeam, g.servesLeft, g.s) == before)

# --- 猜先：首局先发球方可以是被指定的一方 ------------------------------
g = Game(first_srv=1)
check("猜先选右队先发", g.srvTeam == 1 and g.serving_player() == 1)
seq = []
for i in range(4):
    seq.append(g.serving_player())
    g.add(i % 2)
check("右队先发后按 2 分交替", seq == [1, 1, 0, 0])

g = Game(first_srv=1)
for _ in range(11):
    g.add(0)
check("右队先发也能正常结束一局", g.phase == "GAME" and g.games[0] == 1)
g.next_game()
check("第二局由左队先发（首局先发的下局先接）", g.srvTeam == 0)
check("第三局又回到右队先发", (g.gameNo == 2) and g.first_server() == 0)

g = Game(first_srv=1, bestOf=7)
for _ in range(3):
    for _ in range(11):
        g.add(0)
    g.next_game()
check("每一局先发球方都按首局结果交替",
      g.first_server() == ((1 ^ ((g.gameNo - 1) & 1)) & 1))

# --- 双打：先发球的一对可以指定队内谁先发 -------------------------------
g = Game(mode=DOUBLE, dbl_first=(1, 0))
seq = []
for i in range(4):
    seq.append(g.serving_player())
    g.add(i % 2)
check("双打指定乙先发：1,1,2,2", seq == [1, 1, 2, 2])

g = Game(mode=DOUBLE, first_srv=1, dbl_first=(0, 1))
seq = []
for i in range(2):
    seq.append(g.serving_player())
    g.add(i % 2)
check("右队先发且指定第二位：3,3", seq == [3, 3])

print("\nALL RULE TESTS PASSED")
