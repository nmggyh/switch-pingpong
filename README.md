# 乒乓球计分板 · Nintendo Switch 自制程序

一个跑在 Switch 上的原生乒乓球比赛计分系统（libnx / devkitA64），720p 全屏、像素风 UI、手柄直接操作。

![对局中](mock_play.png)
![一局结束](mock_over.png)

> 想先在电脑上试玩？直接双击打开 `preview.html`，规则与界面跟 NRO 完全一致。

---

## 功能

- **11 分制，净胜 2 分**：10 平后进入 deuce，一直打到一方领先 2 分。
- **发球自动轮换**：每 2 分换发；10 平后每 1 分换发；每局先发球方交替。
- **3 / 5 / 7 局可选**（Best of N，先赢 `(N+1)/2` 局）。
- **局点 / 赛点提示**：临近制胜分时闪烁 `GAME POINT` / `MATCH POINT`。
- **撤销**：可撤销上一分，包括撤销刚打完的制胜分（回到局点前）。
- **重置本局 / 重开整场**。
- 单打、双打通用（按两队计分）。

## 操作（Joy-Con / Pro 手柄 / 掌机）

| 按键 | 作用 |
| --- | --- |
| **A** | 左方 +1；一局结束后 = 进入下一局 |
| **B** | 右方 +1；一局结束后 = 进入下一局 |
| **X** | 撤销上一分 |
| **Y** | 重置本局比分（保留已赢局数） |
| **L / R** | 切换 3 / 5 / 7 局（仅开赛前有效） |
| **−** | 重开整场比赛 |
| **+** | 退出程序（回到 hbmenu） |

> 单只 Joy-Con 横握也能玩。

---

## 构建

本仓库**不附带预编译的 `.nro`**，需要用 devkitPro 编译。两条路，任选其一。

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

## 规则实现说明

- **每局**：先到 11 分且领先 ≥2 分者胜；10:10 后必须领先 2 分。
- **发球**：设本局先发方为 `S`，已打总分为 `T`：
  - `T < 20`：`server = (S + T/2) % 2`（每 2 分换发）
  - `T ≥ 20`：`server = (S + 10 + (T-20)) % 2`（10 平后每 1 分换发）
- **局数**：`Best of 5` → 先赢 3 局；`Best of 3/7` 同理。
- **撤销**：每次加分前压入一份比分/局数快照，撤销即弹栈恢复，因此能精确回退制胜分。

## 自定义

- **选手名**：`source/main.c` 中的 `NAME[2]`。
- **配色**：`C_P1` / `C_P2` 等颜色宏（左方红、右方青）。
- **默认局数**：`main()` 里的 `g.bestOf = 5;`。
- **每局分数**：`reset_match()` 里的 `g->target = 11;`。

## 目录结构

```
Makefile                    构建脚本（devkitPro 官方模板）
.github/workflows/build.yml 云端编译（GitHub Actions → 自动产出 pingpong.nro）
icon.jpg                    256×256 应用图标
source/main.c               全部逻辑与渲染
source/font5x7.h            5×7 点阵字体（由 tools/genfont.py 生成）
tools/genfont.py            字体生成器（改字形后重跑）
tools/build_preview.py      生成浏览器预览页 preview.html
tools/mock.py               按 C 相同坐标渲染布局校验图
tools/test_rules.py         计分规则断言测试
preview.html                浏览器可试玩版
```

## 已验证内容

- `python tools/test_rules.py`：发球轮换、10 平每球换发、净胜 2 分、局数判定、撤销、下一局换发方，全部通过。
- `tools/mock.py` + 逐段像素采样：7 段数码管 0–9 编码与布局坐标校验通过。
- `preview.html` 已在 Chromium 无头模式实际渲染确认（见 `preview_shot.png`）。

## 限制

- 必须运行在**已破解（CFW，如 Atmosphère）**的 Switch 上，通过 hbmenu 启动；官方系统无法安装自制程序。
- 界面按 **1280×720** 设计；若要 1080p，需要同时改 `W/H` 并微调各处坐标。
- 双打按“两队”计分与轮换；如需严格四人轮转发球，可在状态机里扩展发球序列。
