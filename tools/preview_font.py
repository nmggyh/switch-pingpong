#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Render a sample of font5x7 glyphs to a PNG for visual verification.
Pure stdlib (zlib + struct) so it runs anywhere. Not needed for the build.
"""
import os, re, struct, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
HDR = os.path.normpath(os.path.join(HERE, "..", "source", "font5x7.h"))

def load_font():
    text = open(HDR, encoding="utf-8").read()
    glyphs = {}
    for m in re.finditer(r"\{\s*((?:0x[0-9A-Fa-f]{2},\s*){6}0x[0-9A-Fa-f]{2})\s*\},\s*/\*\s*(\d+)", text):
        vals = [int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{2}", m.group(1))]
        glyphs[int(m.group(2))] = vals
    return glyphs

def draw_text(canvas, W, H, x0, y0, scale, s, color):
    x = x0
    for ch in s.upper():
        g = canvas_font.get(ord(ch))
        if g is None:
            g = canvas_font.get(32)
        for row in range(7):
            bits = g[row]
            for col in range(5):
                if (bits >> col) & 1:
                    for dy in range(scale):
                        for dx in range(scale):
                            px = x + col*scale + dx
                            py = y0 + row*scale + dy
                            if 0 <= px < W and 0 <= py < H:
                                canvas[py][px] = color
        x += 6*scale
    return x

def write_png(path, W, H, pixels):
    raw = bytearray()
    for y in range(H):
        raw.append(0)
        for x in range(W):
            r, g, b = pixels[y][x]
            raw += bytes((r, g, b))
    def chunk(typ, data):
        c = struct.pack(">I", len(data)) + typ + data
        c += struct.pack(">I", zlib.crc32(typ + data) & 0xffffffff)
        return c
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", W, H, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(bytes(raw), 9))
    png += chunk(b"IEND", b"")
    open(path, "wb").write(png)

canvas_font = load_font()
BG = (14, 17, 22)
FG = (230, 237, 243)
ACC = (255, 77, 77)

W, H = 760, 260
canvas = [[BG for _ in range(W)] for _ in range(H)]
draw_text(canvas, W, H, 14, 14, 3, "PING PONG  SCOREBOARD", FG)
draw_text(canvas, W, H, 14, 52, 2, "PLAYER 1   PLAYER 2", ACC)
draw_text(canvas, W, H, 14, 88, 2, "BEST OF 5   GAME 3   SERVE", FG)
draw_text(canvas, W, H, 14, 124, 2, "0123456789", FG)
draw_text(canvas, W, H, 14, 160, 2, "A +1  B +1  X UNDO  Y RESET", FG)
draw_text(canvas, W, H, 14, 196, 2, "MATCH WINS  LEFT RIGHT  11:9", FG)

out = os.path.normpath(os.path.join(HERE, "..", "font-sample.png"))
write_png(out, W, H, canvas)
print("wrote", out)
