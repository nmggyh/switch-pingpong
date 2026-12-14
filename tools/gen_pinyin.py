# -*- coding: utf-8 -*-
"""
gen_pinyin.py — 由 WPS 自带的拼音字典 + pypinyin 词库 生成 C 拼音候选表。

产出 source/pinyin_data.h：
  - PINYIN_SYLS: 按音节名排序的 {"拼音", 候选字串} 数组
  - 候选字按「百家姓优先 + 词频」排序，姓名用字尽量靠前

候选字来源：WPS hanzidict.txt（411 音节、2 万字，按行 "拼音 汉字串"）。
排序权重：pypinyin phrases_dict.json 里该字出现的词条数（词频），
          再叠加百家姓/常见名字用字表加权，保证「张王李赵」排前。

字形：本脚本同时把候选字写进 tools/_pinyin_chars.txt，
      bake_font.py 会读取它，把这些字烘进 font_atlas.h。
"""
import json
import os
import sys
from collections import Counter

import pypinyin

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HANZIDICT = sys.argv[1] if len(sys.argv) > 1 else \
    r"C:\Users\apple\AppData\Local\Kingsoft\WPS Office\12.1.0.29690\office6\mui\default\resource\hanzidict\hanzidict.txt"
OUT_H = os.path.join(ROOT, "source", "pinyin_data.h")
OUT_CHARS = os.path.join(ROOT, "tools", "_pinyin_chars.txt")
MAX_CAND = 16

# 百家姓（按常见度粗排），这些字在各自音节里优先
SURNAMES = list("王李张刘陈杨黄赵吴周徐孙马朱胡郭何高林罗郑梁谢宋唐许韩冯邓曹彭曾"
                "肖田董袁潘于蒋蔡余杜叶程苏魏吕丁任沈姚卢姜崔钟谭陆汪范金石廖贾夏韦"
                "付方白邹孟熊秦邱江尹薛闫段雷侯龙史陶黎贺顾毛郝龚邵万钱严覃武戴莫孔"
                "向汤")
# 常见名字用字，次级优先
GIVEN = list("伟芳娜秀英敏静丽强磊军洋勇艳杰娟涛明超秀霞平刚桂兰文辉力俊峰建华"
             "建国志强晓东春梅雪松月波海燕婷佳怡欣宇轩浩然子涵梓萱思远嘉懿晨曦雨泽")


def load_wps_dict():
    idx = {}
    if not os.path.exists(HANZIDICT):
        print("WPS 字典不存在，回退到 pypinyin 单字反查")
        return None
    for line in open(HANZIDICT, encoding="utf-8", errors="replace"):
        parts = line.strip().split()
        if len(parts) >= 2:
            idx[parts[0].lower()] = "".join(parts[1:])
    return idx


def build_from_pypinyin():
    """回退路径：从 pypinyin_dict.json 反查音节→字。"""
    import pypinyin.pinyin_data as _pd  # noqa
    root = os.path.dirname(pypinyin.__file__)
    d = json.load(open(os.path.join(root, "pinyin_dict.json"), encoding="utf-8"))
    from pypinyin import lazy_pinyin, Style
    idx = {}
    for cp, pystr in d.items():
        ch = chr(int(cp))
        for py in pystr.split(","):
            py = py.strip().lower().replace("ü", "v")
            py = "".join(c for c in py if "a" <= c <= "z")
            if py:
                idx.setdefault(py, []).append(ch)
    return {k: "".join(v) for k, v in idx.items()}


def word_freq():
    root = os.path.dirname(pypinyin.__file__)
    ph = json.load(open(os.path.join(root, "phrases_dict.json"), encoding="utf-8"))
    freq = Counter()
    for word in ph:
        for ch in word:
            if "\u4e00" <= ch <= "\u9fff":
                freq[ch] += 1
    return freq


def main():
    idx = load_wps_dict()
    if idx is None:
        idx = build_from_pypinyin()

    freq = word_freq()
    # 权重：姓氏 1e7 档、名字用字 1e6 档，确保排在词频之前
    bonus = {}
    for i, ch in enumerate(SURNAMES):
        bonus[ch] = 20_000_000 - i * 1000
    for i, ch in enumerate(GIVEN):
        bonus.setdefault(ch, 10_000_000 - i * 1000)

    def weight(ch):
        return bonus.get(ch, 0) + freq.get(ch, 0)

    # 只保留合法无音调音节（a-z + v），剔除 WPS 里少数带符号项
    syls = {}
    for py, chars in idx.items():
        py = py.lower().strip()
        if not py or any(not ("a" <= c <= "z") for c in py):
            continue
        uniq = []
        seen = set()
        for ch in chars:
            if ch not in seen:
                seen.add(ch)
                uniq.append(ch)
        if not uniq:
            continue
        uniq.sort(key=lambda c: -weight(c))
        # 生僻字（既不在姓名表、词频又极低）直接剔除，控制字形图集体积
        kept = [c for c in uniq if (c in bonus) or freq.get(c, 0) >= 2]
        syls[py] = (kept or uniq[:1])[:MAX_CAND]

    keys = sorted(syls)
    print("音节数", len(keys), "候选字总数", sum(len(syls[k]) for k in keys))

    with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
        f.write("// 自动生成，勿手改：tools/gen_pinyin.py\n")
        f.write("// 拼音音节 → 候选汉字（按 姓氏优先 + 词频 排序）\n")
        f.write("#pragma once\n\n")
        f.write("typedef struct { const char *syl; const char *chars; } PinyinSyl;\n\n")
        f.write("static const PinyinSyl PINYIN_SYLS[] = {\n")
        for k in keys:
            f.write('    {"%s", "%s"},\n' % (k, "".join(syls[k])))
        f.write("};\n")
        f.write("#define PINYIN_SYLS_N %d\n" % len(keys))

    # 供 bake_font 补字形
    allc = sorted(set("".join("".join(syls[k]) for k in keys)))
    with open(OUT_CHARS, "w", encoding="utf-8", newline="\n") as f:
        f.write("".join(allc))

    print("写出", OUT_H, os.path.getsize(OUT_H), "字节")
    print("写出", OUT_CHARS, len(allc), "字")


if __name__ == "__main__":
    main()
