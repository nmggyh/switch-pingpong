#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate icon.jpg (256x256) for the Switch NRO. Requires Pillow."""
from PIL import Image, ImageDraw, ImageFilter
import math, os

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.normpath(os.path.join(HERE, "..", "icon.jpg"))

S = 512  # supersample then downscale for smooth edges
img = Image.new("RGB", (S, S), (10, 13, 18))
d = ImageDraw.Draw(img)

pad = 28
r = 96
# rounded panel
d.rounded_rectangle([pad, pad, S - pad, S - pad], radius=r, fill=(20, 25, 33))
d.rounded_rectangle([pad, pad, S - pad, S - pad], radius=r, outline=(38, 47, 60), width=6)

# top accent bars
d.rounded_rectangle([pad + 36, pad + 36, pad + 36 + 150, pad + 48], radius=6, fill=(255, 77, 77))
d.rounded_rectangle([pad + 200, pad + 36, pad + 200 + 90, pad + 48], radius=6, fill=(52, 211, 255))

# ping pong paddle (red)
paddle_c = (168, 232)
paddle_r = 104
d.ellipse([paddle_c[0] - paddle_r, paddle_c[1] - paddle_r,
           paddle_c[0] + paddle_r, paddle_c[1] + paddle_r], fill=(255, 77, 77))
d.ellipse([paddle_c[0] - paddle_r + 14, paddle_c[1] - paddle_r + 14,
           paddle_c[0] + paddle_r - 14, paddle_c[1] + paddle_r - 14], outline=(200, 40, 40), width=8)
# paddle face highlight
d.ellipse([paddle_c[0] - 60, paddle_c[1] - 70, paddle_c[0] + 10, paddle_c[1] - 4], fill=(255, 128, 120))

# handle
ang = math.radians(38)
hx = paddle_c[0] + math.cos(ang) * (paddle_r - 6)
hy = paddle_c[1] + math.sin(ang) * (paddle_r - 6)
hw = 34
ex = hx + math.cos(ang) * 120
ey = hy + math.sin(ang) * 120
px, py = -math.sin(ang) * hw / 2, math.cos(ang) * hw / 2
d.polygon([(hx + px, hy + py), (hx - px, hy - py), (ex - px, ey - py), (ex + px, ey + py)],
          fill=(120, 88, 60))
d.rounded_rectangle([ex - 20, ey - 20, ex + 20, ey + 20], radius=12, fill=(90, 64, 44))

# ball (cyan)
ball_c = (372, 150)
ball_r = 34
d.ellipse([ball_c[0] - ball_r, ball_c[1] - ball_r,
           ball_c[0] + ball_r, ball_c[1] + ball_r], fill=(52, 211, 255))
d.ellipse([ball_c[0] - 16, ball_c[1] - 22, ball_c[0] + 4, ball_c[1] - 2], fill=(190, 245, 255))

# subtle shadow under paddle
sh = Image.new("RGBA", (S, S), (0, 0, 0, 0))
sd = ImageDraw.Draw(sh)
sd.ellipse([paddle_c[0] - paddle_r + 6, paddle_c[1] + paddle_r - 18,
            paddle_c[0] + paddle_r - 6, paddle_c[1] + paddle_r + 18],
           fill=(0, 0, 0, 90))
sh = sh.filter(ImageFilter.GaussianBlur(12))
img = Image.alpha_composite(img.convert("RGBA"), sh).convert("RGB")

img = img.resize((256, 256), Image.LANCZOS)
img.save(OUT, "JPEG", quality=95, optimize=True)
print("wrote", OUT, img.size)
