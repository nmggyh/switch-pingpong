"""生成中文语音播报片段 → 16kHz 单声道 PCM → C 数组。

用 edge-tts（微软在线 TTS）合成整句，比拼接单字自然得多。
每段都做首尾静音裁剪，避免句间出现尴尬的空档。
"""
import asyncio
import os
import struct
import subprocess
import sys

import edge_tts

VOICE = "zh-CN-XiaoxiaoNeural"
RATE = 16000
OUT_DIR = "assets/romfs/voice"
HEADER = "source/voice_data.h"
IDS_HEADER = "source/voice_ids.h"

# (枚举名, 播报文本) —— 顺序即 C 端 SFX/语音索引
CLIPS = [
    ("V_G1", "第一局结束"),
    ("V_G2", "第二局结束"),
    ("V_G3", "第三局结束"),
    ("V_G4", "第四局结束"),
    ("V_G5", "第五局结束"),
    ("V_G6", "第六局结束"),
    ("V_G7", "第七局结束"),
    ("V_MATCH", "比赛结束"),
    ("V_L_WIN", "左方获胜"),
    ("V_R_WIN", "右方获胜"),
    ("V_L_GP", "左方局点"),
    ("V_R_GP", "右方局点"),
    ("V_L_MP", "左方赛点"),
    ("V_R_MP", "右方赛点"),
    ("V_START", "比赛开始"),
    # 比分播报素材：数字 + 连接词，运行时按分数拼接
    ("V_D0", "零"),
    ("V_D1", "一"),
    ("V_D2", "二"),
    ("V_D3", "三"),
    ("V_D4", "四"),
    ("V_D5", "五"),
    ("V_D6", "六"),
    ("V_D7", "七"),
    ("V_D8", "八"),
    ("V_D9", "九"),
    ("V_D10", "十"),
    ("V_BI", "比"),
    ("V_PING", "平"),
    ("V_SWAP", "交换场地"),
    ("V_L_SERVE", "左方发球"),
    ("V_R_SERVE", "右方发球"),
]


async def synth(text, path):
    c = edge_tts.Communicate(text, VOICE, rate="+8%")
    await c.save(path)


def to_pcm(mp3, raw):
    """转 16k 单声道 s16le，并裁掉首尾静音。"""
    af = ("silenceremove=start_periods=1:start_duration=0:start_threshold=-45dB,"
          "areverse,"
          "silenceremove=start_periods=1:start_duration=0:start_threshold=-45dB,"
          "areverse")
    subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", mp3,
                    "-af", af, "-ac", "1", "-ar", str(RATE),
                    "-f", "s16le", raw], check=True)


def main():
    os.makedirs(OUT_DIR, exist_ok=True)
    pcm = []
    total = 0
    for name, text in CLIPS:
        mp3 = os.path.join(OUT_DIR, name + ".mp3")
        raw = os.path.join(OUT_DIR, name + ".raw")
        if not os.path.exists(mp3):
            asyncio.run(synth(text, mp3))
        to_pcm(mp3, raw)
        data = open(raw, "rb").read()
        # 尾部补 40ms 静音，避免句尾被切得过硬
        data += b"\x00\x00" * int(RATE * 0.04)
        pcm.append((name, text, data))
        total += len(data)
        print(f"{name:10s} {text:8s} {len(data)/2/RATE:5.2f}s {len(data)/1024:6.1f}KB")

    print(f"\n合计 {total/1024:.0f} KB，总时长 {total/2/RATE:.1f}s")

    # 索引单独一个头文件：UI 侧只要 #define，不必把 600KB PCM 再复制一份
    ids = []
    ids.append("// 自动生成，勿手改：tools/gen_voice.py")
    ids.append("#pragma once")
    ids.append("")
    ids.append("#define VOICE_RATE %d" % RATE)
    ids.append("#define VOICE_COUNT %d" % len(pcm))
    ids.append("")
    for i, (name, _t, _d) in enumerate(pcm):
        ids.append("#define VC_%s %d" % (name[2:], i))
    with open(IDS_HEADER, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(ids) + "\n")

    with open(HEADER, "w", encoding="utf-8", newline="\n") as f:
        f.write("// 自动生成，勿手改：tools/gen_voice.py\n")
        f.write("// 语音：Microsoft Edge TTS (%s)，16kHz mono s16le\n" % VOICE)
        f.write("#pragma once\n\n")
        f.write('#include "voice_ids.h"\n\n')

        for name, _text, data in pcm:
            f.write(f"static const short {name}_pcm[] = {{\n")
            n = len(data) // 2
            vals = struct.unpack("<%dh" % n, data)
            for i in range(0, n, 16):
                f.write("    " + ",".join(str(v) for v in vals[i:i + 16]) + ",\n")
            f.write("};\n\n")

        f.write("static const short *const g_voice[] = {\n")
        f.write("    " + ", ".join(name + "_pcm" for name, _, _ in pcm) + ",\n};\n\n")
        f.write("static const int g_voice_len[] = {\n")
        f.write("    " + ", ".join(str(len(d) // 2) for _, _, d in pcm) + ",\n};\n")

    print("写出", HEADER, "和", IDS_HEADER)


if __name__ == "__main__":
    main()
