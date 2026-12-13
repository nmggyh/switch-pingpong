#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Pixel-accurate mock of source/main.c draw() for layout verification.
Uses the same coordinates / geometry as the C code. Requires Pillow.
Outputs mock_play.png and mock_over.png at 1280x720.
"""
import os, re
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
HDR = os.path.normpath(os.path.join(HERE, "..", "source", "font5x7.h"))

W, H = 1280, 720

C_BG = (10, 13, 18)
C_PANEL = (20, 25, 33)
C_PANEL2 = (30, 37, 48)
C_TEXT = (230, 237, 243)
C_MUTED = (120, 134, 150)
C_P1 = (255, 77, 77)
C_P1_DIM = (64, 26, 28)
C_P1_OFF = (20, 25, 33)
C_P2 = (52, 211, 255)
C_P2_DIM = (20, 48, 60)
C_P2_OFF = (20, 25, 33)
C_SERVE = (255, 214, 64)
C_BLACK = (0, 0, 0)


def load_font():
    text = open(HDR, encoding="utf-8").read()
    glyphs = {}
    for m in re.finditer(r"\{\s*((?:0x[0-9A-Fa-f]{2},\s*){6}0x[0-9A-Fa-f]{2})\s*\},\s*/\*\s*(\d+)", text):
        vals = [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", m.group(1))]
        glyphs[int(m.group(2))] = vals
    return glyphs


FONT = load_font()


def make():
    img = Image.new("RGB", (W, H), C_BG)
    return img, ImageDraw.Draw(img)


def rect(d, x, y, w, h, c):
    if w <= 0 or h <= 0:
        return
    d.rectangle([x, y, x + w - 1, y + h - 1], fill=c)


def outline(d, x, y, w, h, t, c):
    rect(d, x, y, w, t, c)
    rect(d, x, y + h - t, w, t, c)
    rect(d, x, y, t, h, c)
    rect(d, x + w - t, y, t, h, c)


def circle(d, cx, cy, r, c):
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=c)


def ring(d, cx, cy, r, th, c):
    d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=c, width=th)


def text_width(scale, s):
    n = len(s)
    return 0 if n == 0 else n * 6 * scale - scale


def draw_text(d, x, y, scale, s, c):
    cx = x
    for ch in s:
        if ch.islower():
            ch = ch.upper()
        g = FONT.get(ord(ch)) or FONT.get(32)
        for row in range(7):
            bits = g[row]
            if not bits:
                continue
            for col in range(5):
                if (bits >> col) & 1:
                    rect(d, cx + col * scale, y + row * scale, scale, scale, c)
        cx += 6 * scale


def text_center(d, cx, y, scale, s, c):
    draw_text(d, cx - text_width(scale, s) // 2, y, scale, s, c)


SEG = [0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F]


def draw_7seg(d, x, y, w, h, digit, on, off):
    t = max(6, w // 6)
    ym = y + (h - t) // 2
    xL, xR = x, x + w - t
    hx, hw = x + t, w - 2 * t
    tv0, tv1 = y + t + t // 2, ym - t // 2
    bv0, bv1 = ym + t + t // 2, y + h - t - t // 2
    m = SEG[digit % 10]

    def seg(n):
        return on if ((m >> n) & 1) else off

    rect(d, hx, y, hw, t, seg(0))
    rect(d, xR, tv0, t, tv1 - tv0, seg(1))
    rect(d, xR, bv0, t, bv1 - bv0, seg(2))
    rect(d, hx, y + h - t, hw, t, seg(3))
    rect(d, xL, bv0, t, bv1 - bv0, seg(4))
    rect(d, xL, tv0, t, tv1 - tv0, seg(5))
    rect(d, hx, ym, hw, t, seg(6))


NAME = ["PLAYER 1", "PLAYER 2"]


def games_needed(g):
    return (g["bestOf"] + 1) // 2


def current_server(g):
    total = g["s"][0] + g["s"][1]
    base = total // 2 if total < 20 else 10 + (total - 20)
    return (g["startServer"] + base) & 1


def is_game_point(g, p):
    if g["phase"] != "PLAY":
        return False
    a = g["s"][p] + 1
    b = g["s"][1 - p]
    return a >= g["target"] and (a - b) >= 2


def draw_panel(d, g, i, x, y, w, h, serving, frame):
    accent = C_P1 if i == 0 else C_P2
    dim = C_P1_DIM if i == 0 else C_P2_DIM
    off = C_P1_OFF if i == 0 else C_P2_OFF

    rect(d, x, y, w, h, C_PANEL)
    outline(d, x, y, w, h, 2, C_PANEL2)
    rect(d, x, y, w, 6, accent)
    if serving:
        rect(d, x, y + h - 8, w, 8, C_SERVE)

    draw_text(d, x + 28, y + 26, 2, NAME[i], accent)
    if serving:
        draw_text(d, x + w - 28 - text_width(2, "SERVE"), y + 26, 2, "SERVE", C_SERVE)

    dw, dh, gap = 116, 196, 26
    total = 2 * dw + gap
    sx = x + (w - total) // 2
    sy = y + 64
    draw_7seg(d, sx, sy, dw, dh, g["s"][i] // 10, accent, off)
    draw_7seg(d, sx + dw + gap, sy, dw, dh, g["s"][i] % 10, accent, off)

    if is_game_point(g, i) and ((frame // 30) & 1) == 0:
        text_center(d, x + w // 2, y + 276, 2, "GAME POINT", C_TEXT)

    need = games_needed(g)
    r, sp = 12, 44
    dots_w = need * (2 * r) + (need - 1) * (sp - 2 * r)
    dx = x + (w - dots_w) // 2
    cy = y + h - 56
    for k in range(need):
        cx = dx + r + k * sp
        if k < g["games"][i]:
            circle(d, cx, cy, r, accent)
        else:
            ring(d, cx, cy, r, 3, dim)


def draw_overlay(img, g, frame):
    ov = Image.new("RGBA", (W, H), (0, 0, 0, 140))
    img = Image.alpha_composite(img.convert("RGBA"), ov).convert("RGB")
    d = ImageDraw.Draw(img)
    col = C_P1 if g["winner"] == 0 else C_P2

    cw, ch = 900, 360
    cx, cy = (W - cw) // 2, 158
    rect(d, cx, cy, cw, ch, C_PANEL)
    rect(d, cx, cy, cw, 6, col)
    outline(d, cx, cy, cw, ch, 2, C_PANEL2)

    if g["phase"] == "GAME":
        text_center(d, W // 2, cy + 42, 8, "GAME", C_TEXT)
        text_center(d, W // 2, cy + 150, 3, "%s TAKES THE GAME" % NAME[g["winner"]], col)
        if ((frame // 30) & 1) == 0:
            text_center(d, W // 2, cy + 250, 2, "PRESS A TO CONTINUE", C_TEXT)
    else:
        text_center(d, W // 2, cy + 42, 8, "MATCH", C_TEXT)
        text_center(d, W // 2, cy + 150, 3, "%s WINS" % NAME[g["winner"]], col)
        text_center(d, W // 2, cy + 205, 2, "GAMES  %d - %d" % (g["games"][0], g["games"][1]), C_MUTED)
        text_center(d, W // 2, cy + 262, 2, "MINUS: NEW MATCH    PLUS: EXIT", C_TEXT)
    return img


def draw(g, frame=0):
    img, d = make()
    rect(d, 0, 0, W, H, C_BG)
    rect(d, 0, 0, W, 92, C_PANEL)
    rect(d, 0, 92, W, 2, C_PANEL2)

    draw_text(d, 40, 30, 3, "PING PONG", C_TEXT)
    rect(d, 40, 78, 120, 4, C_P1)
    rect(d, 164, 78, 60, 4, C_P2)

    buf = "BEST OF %d" % g["bestOf"]
    draw_text(d, W - 40 - text_width(2, buf), 22, 2, buf, C_MUTED)
    buf = "GAME %d  TO %d" % (g["gameNo"], g["target"])
    draw_text(d, W - 40 - text_width(2, buf), 50, 2, buf, C_TEXT)

    srv = current_server(g)
    playing = g["phase"] == "PLAY"
    draw_panel(d, g, 0, 40, 110, 580, 384, playing and srv == 0, frame)
    draw_panel(d, g, 1, 660, 110, 580, 384, playing and srv == 1, frame)

    if playing:
        stxt = "LEFT SERVING" if srv == 0 else "RIGHT SERVING"
        pw = max(260, text_width(2, stxt) + 96)
        px = W // 2 - pw // 2
        rect(d, px, 528, pw, 56, C_PANEL)
        outline(d, px, 528, pw, 56, 2, C_PANEL2)
        circle(d, px + 26, 556, 7, C_SERVE)
        draw_text(d, px + 48, 549, 2, stxt, C_SERVE)

    rect(d, 40, 612, W - 80, 2, C_PANEL2)
    text_center(d, W // 2, 640, 2,
                "A LEFT+1   B RIGHT+1   X UNDO   Y RESET   L/R BEST OF   - NEW MATCH   + EXIT",
                C_MUTED)

    if g["phase"] != "PLAY":
        img = draw_overlay(img, g, frame)
    return img


base = dict(s=[7, 9], games=[1, 0], bestOf=5, gameNo=2, startServer=0,
            target=11, phase="PLAY", winner=-1)
img = draw(base, frame=0)
p1 = os.path.normpath(os.path.join(HERE, "..", "mock_play.png"))
img.save(p1)

over = dict(base)
over.update(s=[11, 9], games=[2, 1], gameNo=3, phase="GAME", winner=0)
img2 = draw(over, frame=0)
p2 = os.path.normpath(os.path.join(HERE, "..", "mock_over.png"))
img2.save(p2)

print("wrote", p1)
print("wrote", p2)

# --- digit strip verification: 0-9 with off segments nearly invisible ---
strip = Image.new("RGB", (1280, 300), C_PANEL)
sd = ImageDraw.Draw(strip)
for i in range(10):
    draw_7seg(sd, 40 + i * 124, 40, 100, 200, i, C_P1, C_P1_OFF)
p3 = os.path.normpath(os.path.join(HERE, "..", "mock_digits.png"))
strip.save(p3)
print("wrote", p3)
