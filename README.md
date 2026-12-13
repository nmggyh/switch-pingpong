# 乒乓球计分板 · Nintendo Switch 自制程序

跑在 Switch 上的原生乒乓球比赛计分系统（libnx / devkitA64）。720p / 1080p、中文与英文界面、
单打双打、自动换边、中文语音报分、音效、震动、触屏计分、赛后曲线与 CSV 记录。

![对局中](mock_cn_play.png)

> 上图是上一版布局的效果图；新版加了圆角卡片、呼吸式局点提示、顶栏换边标记，其余计分板结构一致。

> 界面用 **Noto Sans SC**（SIL OFL 1.1，可自由分发）烘焙成位图图集编进 NRO，运行时零字体依赖；
> 比分是 7 段数码管手绘，不是字体。docked 1080p 是按 1.5 倍重新光栅化字形，不是把 720p 拉伸。

---

## 功能

**规则**
- 单打 / 双打。双打发球按 **A → X → B → Y** 四人轮转，每 2 分一换。
- 11 分制 / 21 分制；净胜 2 分，平分后每 1 分换发。
- 三 / 五 / 七局（Best of N）。
- 每局结束自动**换边**；**决胜局一方先到 5 分再换边一次**。
- 让分：可给任一方 0–9 分开局领先（每局生效）。

**比赛节奏**
- 局间 **60 秒倒计时**（最后 10 秒滴答，到点提示），按 A 随时开始下一局。
- 局点 / 赛点用**呼吸脉冲**提示（不是生硬的开关闪）。
- 撤销可回退上一分，包括回退制胜分与换边状态。
- 双击确认（可选）防误触；加分后有 90ms 冷却。

**声音与手感**
- 得分音效左右不同音高；局点、赛点、局末、整场结束各有音型，全部运行时正弦合成，零素材。
- 中文语音播报：比分（数字片段实时拼接，如「九比七」「十平」）、局点、赛点、第 N 局结束、
  交换场地、左右方发球、比赛结束获胜方。31 段 TTS 片段，16kHz 单声道嵌入 NRO。
- 震动：得分轻震、局末加重、整场结束最长。

**记录**
- 赛后统计页：局分、各局比分、**逐分比分曲线**（标出每局分界）。
- 自动把比赛写入 `sdmc:/switch/pingpong/matches.csv`（UTF-8 BOM，Excel 直接打开不乱码）。

**显示**
- 主题：深色 / 浅色；配色：红蓝 / 橙绿 / 紫黄。
- 中英双语一键切换。
- OLED 防烧屏：界面每 45 秒在 4 个位置间微移 1–2px。
- docked 自动切 1080p（失败自动回落 720p）。

---

## 操作

**设置页**

| 按键 | 作用 |
| --- | --- |
| ↑ / ↓（或左摇杆） | 选择项目 |
| ← / → | 调整数值 |
| A | 开始比赛（在「开始比赛」行）／下一项取值 |
| B | 上一项取值 |
| + | 退出程序 |

**比赛中**

| 按键 | 作用 |
| --- | --- |
| **A** | 左边那位得分（换边后自动跟着屏幕走，见下） |
| **B** | 右边那位得分 |
| **X** | 撤销上一分 |
| **Y** | 本局清零（可撤销） |
| **−** | 重开整场 |
| **+** | 退出 |
| **ZL / ZR** | 试听音效 / 试听语音 |
| 触屏 | 点左半屏 = 左边得分，右半屏 = 右边得分；局末点任意处继续 |

**赛后统计页**：`X` 重试写 CSV，`B` 回设置，`A` 再来一场。

### 换边后按键怎么算（关键设计）

分数永远挂在**选手身份**上，换边只改「显示映射」，绝不改分数归属。

- 默认 **跟屏幕**：`A` 永远加给**当前显示在左边**的那一位。屏幕左右跟着球台一起换，
  操作者看球台左边是谁、屏幕左边就是谁，**所见即所按**。
- 换边瞬间全屏「交换场地」+ 语音，1.3 秒内**冻结计分输入**，避免手快按错；`X` 可连换边一起撤销。
- 想换成「跟选手」（`A` 永远加给开赛时的左方）：设置 → 换边按键 → 跟选手。

---

## 手柄拔出来之后没反应？（已修）

原来只写了 `padConfigureInput(1, ...)` + `padInitializeDefault()`，等于只给 **1 个** player 配置了输入、
只挂了 `No1 + Handheld`。一旦把 Joy-Con 拔下来，它们变成 `No1 / No2` 两个独立手柄，程序就收不到按键了。

现在的做法：

```c
padConfigureInput(8, HidNpadStyleSet_NpadStandard);  /* 8 个 player 全配 */
padInitializeAny(&g_pad);                            /* No1..No8 + Handheld 全挂同一个 PadState */
```

- 拔出手柄、插回掌机、接 Pro 手柄、单只 Joy-Con 横握，都能直接接管，**不用重启程序**。
- 每 32 帧检查一次连接状态，重新连上时自动重挂输入与震动设备。
- 底部会提示「手柄未连接」，不会让你对着没反应的按键猜。

---

## 构建

### 方式 A：云端编译（不用装任何东西）

仓库内置 `.github/workflows/build.yml`，推送后 GitHub 用 `devkitpro/devkita64` 镜像编译。

1. 打开仓库 **Actions** → 等 `Build NRO` 完成（2–4 分钟）。
2. 进这次运行，底部 **Artifacts → pingpong-nro** 下载，解压得 `pingpong.nro`。
3. 想要免登录下载链接：打 tag（`git tag v1.1.0 && git push origin v1.1.0`），会自动附到 Release。

### 方式 B：本地编译

1. 装 **devkitPro pacman**（<https://github.com/devkitPro/installer/releases/latest>），勾选 **Switch Development**。
2. `pacman -S --needed switch-dev`（需要能访问 `pkg.devkitpro.org`，国内多半要代理）。
3. 项目根目录 `make`，产物 `pingpong.nro`。

### 部署

拷到 `sd:/switch/pingpong/pingpong.nro`，注入 payload 进 Atmosphère，按住 R 打开相册进 hbmenu 运行。
或 `nxlink -s pingpong.nro` 无线推送。

---

## 声音自检

左下角只在**异常时**才显示 `audio 0x........ st N`：`st 2/3` = 音频设备打开失败，`st 4` = 缓冲被拒，
`st 5` = 音频线程没起来。正常时不占屏。

历史上踩过的坑：`0xD401`（invalid current memory）来自多余的
`audoutOpenAudioOut(NULL, NULL, ...)`——它的设备名参数是 0x100 字节缓冲区，传 NULL 必炸。
`audoutInitialize()` 内部已经打开了默认输出设备，正确写法就是初始化后直接
`audoutGetSampleRate()` 读回 48000 → `audoutStartAudioOut()`。

---

## 规则实现

- **发球组数**：`blocks = deuce ? deuceFrom/2 + (played - deuceFrom) : played/2`
- **发球人**：单打 `order = {0,1}`；双打 `order = {0,2,1,3}`（A→X→B→Y）；
  `server = order[(serveStart + blocks) % n]`，每局 `serveStart+1` 轮转。
- **得分**：`s >= target && s-other >= 2`。
- **换边**：每局结束 `flip ^= 1`；决胜局首次有方到 5 分 `flip ^= 1`（只一次）。
- **撤销**：每次加分前压入快照（比分/局数/阶段/发球进度/换边/曲线长度），撤销即弹栈。

## 自定义 / 改文案

界面文字是**预烘焙位图**，新增文案必须重跑烘焙，否则新字空白：

1. `python tools/bake_font.py`（会自动扫描 `source/*.c` 里所有字符串字面量，中英文一起收）
2. 重新编译。

改语音：编辑 `tools/gen_voice.py` 的 `CLIPS` → `python tools/gen_voice.py`
→ 重新生成 `source/voice_ids.h`（索引）与 `source/voice_data.h`（PCM）。

## 目录结构

```
source/main.c        界面、输入、触屏、主题、显示模式、赛后统计
source/game.c/.h     规则引擎（身份与显示分离、双打轮转、换边、让分、事件）
source/gfx.c/.h      绘制层（缩放/圆角/线条/7段/字形缓存）
source/audio.c/.h    audout 输出、音效合成、语音队列与拼接
source/i18n.c/.h     中英文案表
source/data.c/.h     SD 挂载、CSV 追加、时间戳
source/font_atlas.h  字形图集（自动生成）
source/voice_ids.h   语音索引（自动生成）
source/voice_data.h  语音 PCM（自动生成）
tools/bake_font.py   字体烘焙
tools/gen_voice.py   语音生成（Edge TTS）
tools/test_rules.py  规则断言测试
assets/fonts/        Noto Sans SC + OFL 许可证
```

## 尚未实现

- **NSP forwarder**（主界面直达图标）：需要独立打包流程（hacbrewpack + 目标 title id + sigpatches），
  跟 NRO 构建是两条线，README 里给的是手工生成方案。
- **两台机局域网同步记分**：需要 socket 服务 + 双机协议与联调，无法在本机验证，故未做。

## 限制

- 必须运行在已破解（Atmosphère 等 CFW）的 Switch 上，通过 hbmenu 启动。
- applet 模式（相册入口）下若系统拒绝音频设备，会自动静音运行、不报错不卡；用 title-override 启动更稳。
- 选手名册是内置预设（10 个名字）；Switch 上无法调输入法，所以不做自由输入。
