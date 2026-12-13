#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""渲染「拼音输入姓名」「逐分明细」两屏，核对排版（无真机时用）。
字形来自 atlas.json，度量与 NRO 里一致。"""
import json
from PIL import Image, ImageDraw

W, H = 1280, 720
EM = 44
C_BG = (10, 13, 18); C_PANEL = (20, 25, 33); C_PANEL2 = (30, 37, 48)
C_TEXT = (230, 237, 243); C_MUTED = (120, 134, 150)
C_P1 = (255, 77, 77); C_P2 = (52, 211, 255); C_SERVE = (255, 214, 64)

META = json.load(open("atlas.json", encoding="utf-8"))
GLYPH = {g["cp"]: g for g in META["glyphs"]}
ATLAS = Image.open(META["sheet"]).convert("L")
_cache = {}


def glyph_img(g, sc):
    if not g or g["w"] == 0 or g["h"] == 0: return None
    key = (g["x"], g["y"], round(sc, 3))
    if key in _cache: return _cache[key]
    crop = ATLAS.crop((g["x"], g["y"], g["x"] + g["w"], g["y"] + g["h"]))
    img = crop.resize((max(1, round(g["w"] * sc)), max(1, round(g["h"] * sc))), Image.BILINEAR)
    _cache[key] = img
    return img


def tw(size, s):
    sc = size / EM
    return sum(GLYPH.get(ord(c), {"adv": 0})["adv"] for c in s) * sc


def text(img, x, y, size, s, color):
    sc = size / EM; cx = x
    for ch in s:
        g = GLYPH.get(ord(ch))
        if not g: cx += size * 0.5; continue
        gi = glyph_img(g, sc)
        if gi is not None:
            layer = Image.new("RGB", gi.size, color)
            img.paste(layer, (round(cx + g["left"] * sc), round(y + g["top"] * sc)), gi)
        cx += g["adv"] * sc
    return cx


def text_c(img, cx, y, size, s, color): text(img, cx - tw(size, s) / 2, y, size, s, color)
def text_r(img, rx, y, size, s, color): text(img, rx - tw(size, s), y, size, s, color)


def rr(d, x, y, w, h, r, c): d.rounded_rectangle([x, y, x + w - 1, y + h - 1], radius=r, fill=c)


# ---------- 拼音输入姓名 ----------
def draw_name():
    img = Image.new("RGB", (W, H), C_BG); d = ImageDraw.Draw(img)
    d.rectangle([0, 0, W, 92], fill=C_PANEL); d.rectangle([0, 92, W, 94], fill=C_PANEL2)
    text(img, 40, 12, 34, "拼音输入姓名", C_TEXT)
    rr(d, 40, 118, W - 80, 96, 18, C_PANEL)
    text(img, 64, 128, 20, "左方名字", C_MUTED)
    text(img, 64, 156, 44, "张伟", C_TEXT)
    rr(d, 40, 226, W - 80, 62, 14, C_PANEL2)
    text(img, 64, 236, 20, "拼音", C_MUTED)
    text(img, 220, 234, 30, "zhang|", C_SERVE)
    text(img, 64, 288, 18, "选字母拼拼音", C_MUTED)
    alpha = "abcdefghijklmnopqrstuvwxyz"
    cols = 6; cw = 150; ch = 54; x0 = 70; y0 = 322
    for i in range(26):
        cx = x0 + (i % cols) * cw; cy = y0 + (i / cols) * ch
        sel = (i == 0)
        rr(d, cx, cy, cw - 12, ch - 8, 10, C_P1 if sel else C_PANEL)
        text_c(img, cx + (cw - 12) / 2, cy + 8, 28, alpha[i], C_BG if sel else C_TEXT)
    d.rectangle([40, 600, W - 40, 602], fill=C_PANEL2)
    text_c(img, W / 2, 622, 18, "方向键选字母  A 添加  B 退格  X 清空  Y 选字", C_MUTED)
    text_c(img, W / 2, 656, 18, "+ 完成  − 删一字", C_MUTED)
    img.save("preview_pinyin.png")
    print("wrote preview_pinyin.png")


# ---------- 逐分明细 ----------
def draw_detail():
    img = Image.new("RGB", (W, H), C_BG); d = ImageDraw.Draw(img)
    d.rectangle([0, 0, W, H], fill=(6, 8, 11))
    rr(d, 40, 130, W - 80, 470, 18, C_PANEL)
    text(img, 64, 146, 26, "逐分明细", C_TEXT)
    text_r(img, W - 64, 148, 20, "1/2", C_MUTED)
    c1, c2, c3, c4, c5 = 80, 340, 540, 760, 980
    text(img, c1, 192, 18, "分", C_MUTED); text(img, c2, 192, 18, "得分", C_MUTED)
    text(img, c3, 192, 18, "比分", C_MUTED); text(img, c4, 192, 18, "发球", C_MUTED)
    text(img, c5, 192, 18, "标记", C_MUTED)
    d.rectangle([64, 218, W - 64, 220], fill=C_PANEL2)
    rows = [
        ("1·1", "张伟", "1:0", "左方", "-", C_P1), ("1·2", "李四", "1:1", "左方", "-", C_P2),
        ("1·3", "张伟", "2:1", "右方", "-", C_P1), ("1·4", "李四", "2:2", "右方", "-", C_P2),
        ("1·5", "张伟", "3:2", "左方", "-", C_P1), ("1·6", "李四", "3:3", "左方", "-", C_P2),
        ("1·7", "张伟", "4:3", "右方", "-", C_P1), ("1·8", "李四", "4:4", "右方", "-", C_P2),
        ("1·9", "张伟", "5:4", "左方", "-", C_P1), ("1·10", "张伟", "6:4", "左方", "-", C_P1),
        ("1·11", "李四", "6:5", "右方", "-", C_P2), ("1·12", "张伟", "7:5", "右方", "局点", C_P1),
    ]
    for k, (no, who, sc, srv, mark, col) in enumerate(rows):
        yy = 226 + k * 28
        text(img, c1, yy, 18, no, C_MUTED); text(img, c2, yy, 18, who, col)
        text(img, c3, yy, 18, sc, C_TEXT); text(img, c4, yy, 18, srv, C_MUTED)
        text(img, c5, yy, 18, mark, C_SERVE if mark != "-" else C_MUTED)
    text_c(img, W / 2, 572, 18, "↑↓ 翻页  Y/B 返回", C_MUTED)
    img.save("preview_detail.png")
    print("wrote preview_detail.png")


draw_name()
draw_detail()
