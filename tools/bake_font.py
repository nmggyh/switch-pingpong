"""把界面用到的字形烘焙成 8bit alpha 图集，输出 C 头文件。

字体：Noto Sans SC (SIL OFL 1.1)，可随程序分发。
产物：source/font_atlas.h + atlas_preview.png（供肉眼核对）
"""
import json
import os
import re
from PIL import Image, ImageDraw, ImageFont

REG = "assets/fonts/NotoSansSC-Regular.otf"
BOLD = "assets/fonts/NotoSansSC-Bold.otf"
PX = 44          # 烘焙字号（像素 em）
SHEET_W = 512    # 图集宽度
PAD = 1

# 界面上会出现的中文 + 播报文案，全部收进来
STRINGS = [
    "乒乓球计分板",
    "左方", "右方", "队", "发球", "左方发球", "右方发球",
    "局点", "赛点", "第", "局", "局数", "分",
    "一局结束", "本局结束", "比赛结束", "获胜", "拿下本局", "领先",
    "按 A 继续", "重开", "退出", "撤销", "重置本局", "开始", "请选择局数",
    "三局两胜", "五局三胜", "七局四胜", "声音", "开", "关", "静音",
    "准备", "双方", "得分", "暂停", "历史",
    "零一二三四五六七八九十百",
    "0123456789",
    "ABCDEFGHLMNOPRSTUVWXY",
    "abcdefghijklmnopqrstuvwxyz",
    "·:-—()/.,+−",
    # 完整界面文案（逐字收录，避免渲染时缺字）
    "A / B 加分", "X 撤销", "Y 本局", "− 重开", "+ 退出",
    "A / B 加分    X 撤销    Y 本局    − 重开    + 退出",
    "第 2 局 · 五局三胜", "11 分制", "局数 1 - 2",
    "右方 获胜", "右方 拿下本局", "第 2 局结束", "按 A 继续",
]


def from_source():
    """扫描 source/main.c 里的所有字符串字面量，逐字收录。

    这样界面文案改了以后不用回来手工补字表，重跑本脚本就不会缺字。
    """
    cs = set()
    path = os.path.join("source", "main.c")
    if not os.path.exists(path):
        return cs
    files = sorted(f for f in os.listdir("source") if f.endswith(".c"))
    for f in files:
        src = open(os.path.join("source", f), encoding="utf-8").read()
        for m in re.finditer(r'"((?:\\.|[^"\\])*)"', src):
            s = m.group(1)
            s = s.replace("\\n", "").replace("\\t", "").replace('\\"', '"')
            s = s.replace("%d", "").replace("%s", "").replace("%08X", "")
            for ch in s:
                if ord(ch) > 0x20:
                    cs.add(ch)
    return cs


def charset():
    cs = set()
    for s in STRINGS:
        cs.update(s)
    src_chars = from_source()
    extra = src_chars - cs
    cs |= src_chars
    cs.discard("\n")
    cs.add(" ")

    # 拼音输入法的候选字：整批烘进图集，否则选字时缺字显示成空白
    py_chars_path = os.path.join("tools", "_pinyin_chars.txt")
    if os.path.exists(py_chars_path):
        pyc = set(open(py_chars_path, encoding="utf-8").read())
        new = pyc - cs
        cs |= pyc
        print("从拼音候选表补入 %d 个字" % len(new))

    if extra:
        print("从 main.c 补入 %d 个字: %s" % (len(extra), "".join(sorted(extra))))
    return sorted(cs)


def render(font, ch):
    """渲染单字，返回 (alpha_image, advance, top, left)。

    top/left 都是相对「绘制原点（行框左上角）」的偏移，C 端按同一约定摆放。
    """
    w = int(font.getlength(ch)) + PX
    img = Image.new("L", (w, PX * 2), 0)
    d = ImageDraw.Draw(img)
    d.text((PX // 2, PX // 2), ch, font=font, fill=255)
    bbox = img.getbbox()
    if bbox is None:
        return None, int(font.getlength(ch)), 0, 0
    cropped = img.crop(bbox)
    adv = font.getlength(ch)
    top = bbox[1] - (PX // 2)
    left = bbox[0] - (PX // 2)
    return cropped, adv, top, left


def main():
    reg = ImageFont.truetype(REG, PX)
    chars = charset()
    print(f"字符数: {len(chars)}")

    glyphs = []
    for ch in chars:
        img, adv, top, left = render(reg, ch)
        if img is None:
            glyphs.append({"ch": ch, "w": 0, "h": 0, "adv": int(adv), "top": 0,
                           "left": 0, "px": None})
            continue
        glyphs.append({"ch": ch, "w": img.width, "h": img.height,
                       "adv": int(round(adv)), "top": top, "left": left, "px": img})

    # 行式打包
    x = y = 0
    row_h = 0
    for g in glyphs:
        if g["w"] == 0:
            g["x"] = g["y"] = 0
            continue
        if x + g["w"] + PAD > SHEET_W:
            x = 0
            y += row_h + PAD
            row_h = 0
        g["x"], g["y"] = x, y
        x += g["w"] + PAD
        row_h = max(row_h, g["h"])
    sheet_h = y + row_h + PAD

    sheet = Image.new("L", (SHEET_W, sheet_h), 0)
    for g in glyphs:
        if g["w"]:
            sheet.paste(g["px"], (g["x"], g["y"]))
    sheet.save("atlas_preview.png")
    print(f"图集: {SHEET_W}x{sheet_h} = {SHEET_W * sheet_h} 字节 ({SHEET_W * sheet_h / 1024:.0f} KB)")

    # 直方图检查：确认有抗锯齿灰阶
    hist = sheet.histogram()
    nonzero = sum(hist[32:])
    print(f"非空像素: {nonzero} | 中间灰阶数: {sum(1 for i in range(32, 224) if hist[i])}")

    # 生成 C 头文件
    data = sheet.tobytes()
    with open("source/font_atlas.h", "w", encoding="utf-8", newline="\n") as f:
        f.write("// 自动生成，勿手改：tools/bake_font.py\n")
        f.write("// 字体：Noto Sans SC (SIL OFL 1.1)\n")
        f.write("#pragma once\n\n")
        f.write(f"#define ATLAS_W {SHEET_W}\n#define ATLAS_H {sheet_h}\n")
        f.write(f"#define ATLAS_EM {PX}\n\n")
        f.write("typedef struct { unsigned int cp; short x, y, w, h, adv, top, left; } Glyph;\n\n")
        f.write(f"static const Glyph g_glyphs[{len(glyphs)}] = {{\n")
        for g in glyphs:
            cp = ord(g["ch"])
            f.write("    {0x%X,%d,%d,%d,%d,%d,%d,%d},\n"
                    % (cp, g["x"], g["y"], g["w"], g["h"], g["adv"], g["top"], g["left"]))
        f.write("};\n\n")
        f.write(f"#define GLYPH_COUNT {len(glyphs)}\n\n")
        f.write("static const unsigned char g_atlas[] = {\n")
        for i in range(0, len(data), 32):
            f.write("    " + ",".join(str(b) for b in data[i:i + 32]) + ",\n")
        f.write("};\n")
    print("wrote source/font_atlas.h")

    with open("atlas_metrics.json", "w", encoding="utf-8") as f:
        json.dump({"em": PX, "chars": [g["ch"] for g in glyphs]}, f, ensure_ascii=False)

    # 给 Python 侧 mock 用的完整度量（与 C 头文件同源）
    with open("atlas.json", "w", encoding="utf-8") as f:
        json.dump({
            "em": PX, "w": SHEET_W, "h": sheet_h, "sheet": "atlas_preview.png",
            "glyphs": [{"cp": ord(g["ch"]), "x": g["x"], "y": g["y"], "w": g["w"],
                        "h": g["h"], "adv": g["adv"], "top": g["top"],
                        "left": g["left"]} for g in glyphs],
        }, f, ensure_ascii=False)
    print("wrote atlas.json")


if __name__ == "__main__":
    main()
