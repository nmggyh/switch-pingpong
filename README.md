# 乒乓球计分板 · Nintendo Switch 自制程序

一个跑在 Switch 上的原生乒乓球比赛计分系统（libnx / devkitA64），720p 全屏、中文界面、手柄直接操作。

![对局中](mock_cn_play.png)
![比赛结束](mock_cn_match.png)

> 界面用 **Noto Sans SC**（SIL OFL 1.1，可自由分发）烘焙成 196KB 位图图集直接编进 NRO，
> 运行时零字体文件依赖；比分是 7 段数码管手绘，不是字体。

---

## 功能

- **11 分制，净胜 2 分**：10 平后进入 deuce，一直打到一方领先 2 分。
- **发球自动轮换**：每 2 分换发；10 平后每 1 分换发；每局先发球方交替。
- **3 / 5 / 7 局可选**（Best of N，先赢 `(N+1)/2` 局）。
- **局点 / 赛点提示**：临近制胜分时闪烁「局点」/「赛点」。
- **音效**：得分音效在运行时用正弦波合成，无音频素材、不占体积；左右两方用不同音高区分。
- **中文语音播报**：进入局点 / 赛点、一局结束、比赛结束时报出「左方赛点」「第三局结束」「比赛结束，右方获胜」。15 段音频用 Edge TTS 预生成、16kHz 单声道嵌入 NRO（427KB），播放时 3 倍线性插值上采样到 48kHz。
- **震动**：得分短促轻震，赢下一局/整场时震动加重。
- **撤销**：可撤销上一分，包括撤销刚打完的制胜分（回到局点前）。
- **重置本局 / 重开整场**。
- 单打、双打通用（按两队计分）。

> **音频的已知限制**：从「相册」入口（hbmenu / applet 模式）启动时，Switch 可能不授予音频设备，
> 此时程序会自动静音运行、不报错、不卡顿。想要声音，用 **title-override** 方式启动
> （长按 R 点主界面的游戏图标进 hbmenu，或做成 NSP forwarder）。

## 操作（Joy-Con / Pro 手柄 / 掌机）

| 按键 | 作用 |
| --- | --- |
| **A** | 左方 +1；一局结束后 = 进入下一局 |
| **B** | 右方 +1；一局结束后 = 进入下一局 |
| **X** | 撤销上一分 |
| **Y** | 重置本局比分（保留已赢局数） |
| **L / R** | 切换 3 / 5 / 7 局（仅开赛前有效） |
| **ZL** | 试听音效（不改变比分，用来确认声音通道） |
| **ZR** | 试听语音（播「比赛开始」） |
| **−** | 重开整场比赛 |
| **+** | 退出程序（回到 hbmenu） |

> 单只 Joy-Con 横握也能玩。

---

## 构建

项目已通过云端流水线编译出可用的 `pingpong.nro`（当前构建：中文界面 + 音效 + 震动）。
改代码后重新出包有两条路。

### 方式 A：云端编译（不用在本机装任何东西）

仓库已内置 `.github/workflows/build.yml`，推送后 GitHub 会用 `devkitpro/devkita64` 镜像自动编译。

1. 在 GitHub 新建一个空仓库（不要勾选自动生成 README）。
2. 在本项目目录执行：

   ```bash
   git config user.name  "你的名字"
   git config user.email "你的邮箱"
   git commit -m "ping pong scoreboard"
   git remote add origin https://github.com/<你的用户名>/<仓库名>.git
   git push -u origin main
   ```

3. 打开仓库的 **Actions** 页，等 `Build NRO` 跑完（约 2–4 分钟）。
4. 点进这次运行，页面底部 **Artifacts → pingpong-nro** 下载，解压即得 `pingpong.nro`。

> 想拿到无需登录就能分享的下载链接：`git tag v1.0.0 && git push origin v1.0.0`，工作流会自动把 `.nro` 附到 Release 上。

### 方式 B：本地编译

#### 1. 安装 devkitPro

Windows 推荐用 **devkitPro pacman**（基于 MSYS2），安装器：<https://github.com/devkitPro/installer/releases/latest>，安装时勾选 **Switch Development**。装好后打开 devkitPro 的 MSYS2 终端，执行：

```bash
pacman -S --needed switch-dev
```

> **国内网络注意**：`pkg.devkitpro.org` 被 Cloudflare 拦（返回 403），直连装不上，需要挂代理/VPN；否则请用上面的方式 A。

`switch-dev` 会一并装好 `devkitA64`、`libnx`、`switch-tools`（含 `elf2nro`、`nacptool`）等。

确认环境变量 `DEVKITPRO` 指向安装目录（默认 `C:/devkitPro`）。

#### 2. 编译

在项目根目录（本 README 所在目录）执行：

```bash
make
```

成功后同目录生成 **`pingpong.nro`**。清理用 `make clean`。

> 项目已附带 `icon.jpg`（256×256）和 `APP_TITLE` 等元数据，会一起打包进 NRO。
> 如果你删掉了图标，可用 `make NO_ICON=1` 跳过图标。

#### 3. 部署到 Switch

1. 用读卡器把 SD 卡接到电脑。
2. 把 `pingpong.nro` 拷到 SD 卡，例如：
   `sd:/switch/pingpong/pingpong.nro`
3. SD 卡插回，注入 payload 进入 **Atmosphère**（CFW）。
4. 打开相册（Album），**按住 R 键**启动进入 **hbmenu**，找到 `pingpong` 运行。

无线部署（可选）：Switch 与电脑同一局域网，hbmenu 里开启 `nxlink`，然后：

```bash
nxlink -s pingpong.nro
```

---

## 没有声音？先看底部自检行

程序左下角常驻一行音频状态，直接告诉你是哪一环出问题，不用猜：

| 屏幕显示 | 含义 |
| --- | --- |
| `音频 48 kHz · 已播 N 次` | 一切正常，N 会随每次发声递增 |
| `音频不可用 0x... 阶段 2` | `audoutInitialize()` 失败（服务拿不到） |
| `音频不可用 0x... 阶段 3` | `audoutStartAudioOut()` 失败 |
| `音频已开 但送数据被拒 0x...` | 设备开了但拒收缓冲（多与内存对齐有关） |
| `音频线程没启动` | 线程创建失败（反馈给我） |

### 曾经踩过的坑：0x0000D401

`0xD401` 是内核结果「invalid current memory」。原因是错误地调用了
`audoutOpenAudioOut(NULL, NULL, ...)`——它的两个设备名参数是 0x100 字节缓冲区，
传 `NULL` 会让内核直接拒绝。

**而且这个调用本身是多余的**：`audoutInitialize()` 内部已经打开了默认输出设备
（`DeviceOut` / 48kHz / 立体声 / s16）。正确写法就是初始化后直接读回参数：

```c
Result rc = audoutInitialize();
u32 rate = audoutGetSampleRate();     /* 48000 */
audoutStartAudioOut();
```

顺带说明：`audout:u` 在 **applet 模式（相册启动）下也能拿到**，所以从相册进也应该有声音。
如果仍然听不到，才需要换应用模式启动。

### 如果还是没声音

**方式一：标题接管（零成本）**

在主界面**按住 R 键**，再点任意已安装的游戏/应用（提示选用户时继续按住 R）。
这样进入的 hbmenu 是**应用模式**，内存与音频资源都完整，再运行 `pingpong`。

**方式二：做成 forwarder（永久，主界面有游戏图标）**

用 NSP Forwarder 生成器（`https://nsp-forwarder.n8.io/`）：
- Title ID 选一个你自己已安装的游戏（会借用它的图标和名字），或填随机值
- NRO 路径填 `/switch/pingpong/pingpong.nro`
- 下载生成的 `.nsp`，用 DBI / Tinfoil / Goldleaf 安装

安装 forwarder 需要机器上有 **sigpatches**。装好后点主界面图标即应用模式启动。

> 自制程序无法伪装成官方签名应用，所以「变成游戏」只能靠 forwarder：主界面一个图标，实际执行 SD 卡上的 `.nro`。

---

## 规则实现说明

- **每局**：先到 11 分且领先 ≥2 分者胜；10:10 后必须领先 2 分。
- **发球**：设本局先发方为 `S`，已打总分为 `T`：
  - `T < 20`：`server = (S + T/2) % 2`（每 2 分换发）
  - `T ≥ 20`：`server = (S + 10 + (T-20)) % 2`（10 平后每 1 分换发）
- **局数**：`Best of 5` → 先赢 3 局；`Best of 3/7` 同理。
- **撤销**：每次加分前压入一份比分/局数快照，撤销即弹栈恢复，因此能精确回退制胜分。

## 自定义

- **队名**：`source/main.c` 中的 `NAME[2]`（默认「左方」「右方」）。
- **配色**：`C_P1` / `C_P2` 等颜色宏（左方红、右方青）。
- **默认局数**：`main()` 里的 `g.bestOf = 5;`。
- **每局分数**：`reset_match()` 里的 `g->target = 11;`。
- **音效音量/音高**：`synth_sfx()` 里每条 `add_tone(频率, 时长, 音量)`。
- **震动强弱**：`vib_pulse()` 的 `0.55f`（普通得分）与 `add_point()` 里的 `0.75f`（赢局）。

### 改界面文字（重要）

界面文字不是用系统字体渲染的，而是预先烘焙成位图图集。所以**新增界面文字时必须重跑烘焙**，否则新字会显示为空白：

1. 在 `tools/bake_font.py` 的 `CHARSET` 里加上要用的字（或整段文案）。
2. `python tools/bake_font.py` → 重新生成 `source/font_atlas.h` 与 `atlas_preview.png`。
3. `python tools/mock_cn.py` → 生成中文效果图，确认排版没挤没裁。
4. 重新编译。

字号以 `ATLAS_EM = 44` 为基准缩放，所以同一个字在 18 / 22 / 26 / 30 / 34 / 52 号下由运行时双线性缩放得到并缓存，不需要为每个字号单独烘焙。

### 改语音

1. 编辑 `tools/gen_voice.py` 里的 `CLIPS`（枚举名 + 播报文本）和 `VOICE`（音色，可用 `zh-CN-YunxiNeural`、`zh-CN-XiaoyiNeural` 等）。
2. `python tools/gen_voice.py` → 重新生成 `source/voice_data.h`（首次合成会联网，之后复用缓存）。
3. 在 `source/main.c` 里用 `voice_enqueue(VC_xxx)` 调用；索引宏由脚本自动生成。

想调节奏就改 `edge_tts.Communicate(..., rate="+8%")` 里的百分比。

## 目录结构

```
Makefile                     构建脚本（devkitPro 官方模板，链接 -lnx -lm）
.github/workflows/build.yml  云端编译（GitHub Actions → 自动产出 pingpong.nro）
icon.jpg                     256×256 应用图标
source/main.c                全部逻辑、渲染、音效合成、语音调度、震动
source/font_atlas.h          中文字形图集（196KB 位图，由 bake_font.py 生成）
source/voice_data.h          中文语音 PCM（427KB，由 gen_voice.py 生成）
assets/fonts/NotoSansSC-*.otf 字体源文件 + OFL 许可证（不参与编译，仅供重新烘焙）
tools/bake_font.py           字体烘焙：TTF/OTF → 字形图集 + 度量
tools/gen_voice.py           语音生成：Edge TTS → 16kHz PCM → C 数组（自动裁静音）
tools/mock_cn.py             用同一套图集渲染整屏中文效果图（真机预览的可靠替代）
tools/test_rules.py          计分规则断言测试
preview.html                 规则演示版（旧版英文界面，仅用于验证计分逻辑）
tools/mock.py                旧版英文界面布局校验（已由 mock_cn.py 取代）
```

## 已验证内容

- `python tools/test_rules.py`：发球轮换、10 平每球换发、净胜 2 分、局数判定、撤销、下一局换发方，全部通过。
- 7 段数码管 0–9 编码：逐段像素采样校验，坐标与编码无误。
- 字形图集：136 字形，逐字渲染检查无裁切、无粘连；界面用到的 60 个字符全部覆盖（脚本自检）。
- 中文整屏效果图由 `mock_cn.py` 用**与 C 端完全相同的位图和度量**渲染，即真机预期效果。
- 云端编译产物 `pingpong.nro`（843KB）结构校验：NRO 分段链自洽、图标 JPEG 正常、NACP 标题/作者正确、中文字符串已嵌入、语音 PCM 落在只读段。
- 语音片段：15 段全部生成并逐段校验时长（0.83–1.01s/段，合计 13.7s）；`assets/romfs/voice/_preview.wav` 可直接试听效果。

## 限制

- 必须运行在**已破解（CFW，如 Atmosphère）**的 Switch 上，通过 hbmenu 启动；官方系统无法安装自制程序。
- **音频在 applet 模式（相册入口）可能被系统拒绝**，此时音效与语音都静音、程序不报错也不卡；要声音请用 title-override 方式启动。
- 界面按 **1280×720** 设计；若要 1080p，需要同时改 `W/H` 并微调各处坐标。
- 双打按“两队”计分与轮换；如需严格四人轮转发球，可在状态机里扩展发球序列。
