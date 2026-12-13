#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""渲染「对局中」画面，用来核对发球提示的排版（无真机时用）。

坐标与 source/main.c 的 draw_play / draw_panel / draw_serve_bar 一一对应，
字形来自 atlas.json，所以度量与 NRO 里一致。

  python tools/mock_serve.py            # 生成 preview_serve.png
"""
import json
from PIL import Image, ImageDraw

W, H = 1280, 720
EM = 44

C_BG = (10, 13, 18)
C_PANEL = (20, 25, 33)
C_PANEL2 = (30, 37, 48)
C_TEXT = (230, 237, 243)
C_MUTED = (120, 134, 150)
C_P1 = (255, 77, 77)
C_P2 = (52, 211, 255)
C_SERVE = (255, 214, 64)

META = json.load(open("atlas.json", encoding="utf-8"))
GLYPH = {g["cp"]: g for g in META["glyphs"]}
ATLAS = Image.open(META["sheet"]).convert("L")

_cache = {}


def glyph_img(g, sc):
    if ATLAS is None or g["w"] == 0 or g["h"] == 0:
        return None
    key = (g["x"], g["y"], round(sc, 3))
    if key in _cache:
        return _cache[key]
    crop = ATLAS.crop((g["x"], g["y"], g["x"] + g["w"], g["y"] + g["h"]))
    img = crop.resize((max(1, round(g["w"] * sc)), max(1, round(g["h"] * sc))), Image.BILINEAR)
    _cache[key] = img
    return img


def tw(size, s):
    sc = size / EM
    return sum(GLYPH.get(ord(c), {"adv": 0})["adv"] for c in s) * sc


def text(img, x, y, size, s, color):
    sc = size / EM
    cx = x
    for ch in s:
        g = GLYPH.get(ord(ch))
        if not g:
            cx += size * 0.5
            continue
        gi = glyph_img(g, sc)
        if gi is not None:
            layer = Image.new("RGB", gi.size, color)
            img.paste(layer, (round(cx + g["left"] * sc), round(y + g["top"] * sc)), gi)
        cx += g["adv"] * sc
    return cx


def text_c(img, cx, y, size, s, color):
    text(img, cx - tw(size, s) / 2, y, size, s, color)


def rr(d, x, y, w, h, r, c):
    d.rounded_rectangle([x, y, x + w - 1, y + h - 1], radius=r, fill=c)


def tri(d, x, y, w, h, direction, c):
    for i in range(w):
        sh = (h * (i + 1)) // w if direction < 0 else (h * (w - i)) // w
        sh = max(sh, 1)
        d.rectangle([x + i, y + (h - sh) // 2, x + i, y + (h - sh) // 2 + sh - 1], fill=c)


def seg7(d, x, y, w, h, digit, on, off):
    pass  # 分数用简单数字块占位即可，这里只关心发球元素


def panel(img, d, name, score, accent, x, y, w, h, serving):
    inner = 3 if serving else 0
    if serving:
        rr(d, x, y, w, h, 23, C_SERVE)
    rr(d, x + inner, y + inner, w - inner * 2, h - inner * 2, 20 - inner, C_PANEL)
    d.rounded_rectangle([x + inner, y + inner, x + inner + w - inner * 2 - 1, y + inner + 8],
                        radius=4, fill=accent)

    text(img, x + 28, y + 24, 26, name, C_SERVE if serving else accent)

    if serving:
        tag = "发球"
        t_w = tw(18, tag) + 30
        rr(d, x + w - t_w - 24, y + 18, t_w, 34, 17, C_SERVE)
        text(img, x + w - t_w - 24 + 15, y + 24, 18, tag, C_BG)

    text_c(img, x + w / 2, y + 110, 190, str(score), accent)


img = Image.new("RGB", (W, H), C_BG)
d = ImageDraw.Draw(img)

# 顶栏
d.rectangle([0, 0, W, 92], fill=C_PANEL)
d.rectangle([0, 92, W, 94], fill=C_PANEL2)
text(img, 40, 12, 34, "乒乓球计分板", C_TEXT)
text(img, 900, 14, 22, "第 3 局 · BO5", C_MUTED)

panel(img, d, "张三", 7, C_P1, 40, 106, 580, 370, True)
panel(img, d, "李四", 5, C_P2, 660, 106, 580, 370, False)

# 发球条
bar_y, bh = 486, 64
b = "张三 发球"
pw = tw(26, b) + 220
px = (W - pw) / 2
cy = bar_y + bh // 2

rr(d, px + 4, bar_y + 8, pw, bh, 32, C_PANEL2)
rr(d, px, bar_y, pw, bh, 32, C_SERVE)
rr(d, px + 3, bar_y + 3, pw - 6, bh - 6, 29, C_PANEL)

text_c(img, W / 2, bar_y + 18, 26, b, C_SERVE)

tri(d, px + 34, cy - 11, 18, 22, -1, C_SERVE)

n, left_used = 2, 2
dx = px + pw - 40 - n * 20
for i in range(n):
    rr(d, dx + i * 20, cy - 7, 14, 14, 7, C_SERVE if i < left_used else C_PANEL2)

d.rectangle([40, 574, W - 40, 575], fill=C_PANEL2)
text_c(img, W / 2, 594, 18, "A / B 加分   X 撤销   Y 本局   − 重开   + 退出", C_MUTED)

img.save("preview_serve.png")
print("wrote preview_serve.png")
