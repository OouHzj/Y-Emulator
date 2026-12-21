<div align="center">

<img src="assets/banner.png" alt="Y-Emulator Banner" width="100%" />

<h1>Y-Emulator</h1>

<p>
  <strong>零第三方模拟核心依赖 · 从零手写的跨平台 C++20 多机种复古游戏模拟器</strong><br />
  <sub>18 大经典主机/掌机/街机/微机核心 + J2ME · Windows &amp; Android 旗舰双端 · NDS HD 2.0 2K 绘本渲染引擎</sub>
</p>

<p>
  <a href="README.md"><strong>简体中文</strong></a> &nbsp;·&nbsp;
  <a href="README_EN.md">English</a> &nbsp;·&nbsp;
  <a href="https://oouhzj.github.io/Y-Emulator/">官方网站</a> &nbsp;·&nbsp;
  <a href="https://github.com/OouHzj/Y-Emulator/releases">下载发行版</a> &nbsp;·&nbsp;
  <a href="docs/USER_GUIDE.md">用户手册</a>
</p>

<p>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0-10B981?style=for-the-badge" alt="License GPL-3.0" /></a>
  <a href="https://github.com/OouHzj/Y-Emulator/releases"><img src="https://img.shields.io/badge/Version-v1.3.0_(R1911)-0EA5E9?style=for-the-badge" alt="Version v1.3.0" /></a>
  <img src="https://img.shields.io/badge/Cores-18_%2B_J2ME-14B8A6?style=for-the-badge" alt="18 Cores + J2ME" />
  <img src="https://img.shields.io/badge/C%2B%2B20-Zero_Core_Deps-6366F1?style=for-the-badge" alt="C++20 Zero Core Deps" />
  <img src="https://img.shields.io/badge/Platforms-Win64_%7C_Android_%7C_Linux_%7C_macOS-1F2937?style=for-the-badge" alt="Platforms" />
  <img src="https://img.shields.io/badge/Regression_Gates-497_Passing-22C55E?style=for-the-badge" alt="497 Regression Gates" />
</p>

</div>

---

> 🌱 **持续演进**：此版本不会是最终版，项目会保持缓慢、稳定的持续更新。

## ✨ 为什么选择 Y-Emulator？

**Y-Emulator**（简称 **Y**）是一套历时 **1,900+ 工程迭代**、从底层 CPU / PPU / SPU 到双端现代 UI 全线自研的多机种复古模拟器项目。它不封装 libretro、不套壳现有核心，坚持**纯净 C++20 零第三方模拟库依赖、硬件级测试驱动验证与原生端流畅体验**：

- 🎮 **18 核 + J2ME 统一自研架构**：一套核心代码同时驱动 Windows 桌面端、Android 旗舰移动端及 Linux/macOS CLI，覆盖 NDS、GBA、GB/GBC、NES、SNES/SFC、MD、PS1、Saturn、N64、PCE、WSC、SMS、CPS1、CPS2、NeoGeo、MSX、ZX Spectrum、DOS 及 J2ME（MIDP）。
- 🎨 **NDS HD 2.0 外置 2K 绘本渲染引擎**：独创零侵入显示层替换架构——支持 1×–6×（最高单屏 `1536×1152`）输出、BG0–3 扩调 256 色背景与 OAM 精灵全图层识别、16K 高速图集（`atlas.txt`）、帧内写代数缓存与行级连续合并零冗余 2D 跳过，**ROM、原生 VRAM 与存档保持 100% 逐字节一致**。
- 🖥️ **现代 Win64 桌面端（零框架依赖）**：基于纯 Win32 + GDI+ 打造的暗色翡翠青游戏库，支持原路径多选导入、瞬时搜索、收藏/标签、宽窄屏自适应、只读 2K 图集探测、游戏内玻璃悬浮顶栏（实时命中率）与暂停菜单、XInput 手柄、倒带、即时存档与内置金手指引擎。
- 📱 **旗舰 Android 端（纯 Java + JNI + OpenGL ES）**：36 模块零第三方 UI 库精工打造，OpenGL ES 硬件渲染与着色器滤镜（Sharp Bilinear / CRT / LCD / Vibrant）、AAudio 低延迟音频、120Hz 硬件 PPU 子帧插值、分机种自适应虚拟手柄、自由屏幕拖拽、合盖/零权限吹麦/RTC 时钟、离线金手指库、实时内存搜索与 **2K 图集开局自动加载**。
- 🧪 **497 项自动化回归闸门**：包含 1,490,200 条 65816 外部 CPU 语料对拍、3,000 条 SPC700 对拍、18 核独立自研考卷 ROM、黄金显存双哈希防漂移与存档字段零破坏守门，**0 编译器告警**基线。
- 🔒 **纯净、离线、零遥测**：不联网、不收集数据、不申请麦克风/定位/通讯录等冗余权限，所有功能 100% 本地闭环。

---

## 🖼️ 双端界面与 2K 绘本画廊

### Windows 现代游戏库 & Android 旗舰真机端

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/desktop-library.png" alt="Windows 现代 GDI+ 游戏库" width="100%" /><br />
      <sub><strong>Win64 现代 GDI+ 游戏库</strong> · Hero 横幅、原路径导入、高清图集一键开关</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-home.png" alt="Android 横屏游戏大厅" width="100%" /><br />
      <sub><strong>Android 旗舰横屏大厅</strong>（vivo V2199A 实拍）· 搜索、平台筛选与排序</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="assets/android-2k-live.png" alt="Android 真机 4x 1K 2K 绘本实拍" width="100%" /><br />
      <sub><strong>Android 真机 4× 1K 实时 2K 绘本渲染</strong> · 实测 59.9 FPS（P95 15.66 ms）</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-timing.png" alt="Android NDS 专属工具与帧时监控" width="100%" /><br />
      <sub><strong>NDS 专属工具面板</strong> · 开局自动加载、自动升档、实时命中率与 P95 帧时监控</sub>
    </td>
  </tr>
</table>

### NDS HD 2.0 · 2K（6×）绘本实机前后对比（左：原生 / 右：外置 2K 图集）

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/hd2k-tent-compare.png" alt="NDS HD 2.0 忘忧谷彩绘大帐篷 6x 对比" width="100%" /><br />
      <sub><strong>野外场景全图层 6× 绘本重制</strong> · 地面、植被、帐篷与角色精灵无缝融色</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/hd2k-bag-compare.png" alt="NDS HD 2.0 手绘背包农具与农舍 6x 对比" width="100%" /><br />
      <sub><strong>OAM 精灵与 UI 矢量重建</strong> · 手绘农具图标、侧栏按钮与高对比矢量数字</sub>
    </td>
  </tr>
</table>

> 💡 想亲自拖拽滑块对比原生画质与 2K 绘本重制？欢迎访问交互式体验页 👉 [**Y-Emulator 官方网站**](https://oouhzj.github.io/Y-Emulator/#hd-showcase)

---

## 🏗️ 系统架构全景

```mermaid
flowchart TB
    subgraph Cores["核心模拟层 · C++20 零第三方依赖 (src/core/)"]
        direction LR
        C1["掌机核<br/>NDS · GBA · GB/GBC · WSC"]
        C2["家用机核<br/>NES · SFC/SNES · MD · PCE · SMS · PS1 · SS · N64"]
        C3["街机 & 微机 & JVM<br/>CPS1 · CPS2 · NeoGeo · MSX · ZX · DOS · J2ME"]
    end

    subgraph Engine["统一引擎总线 (yeng)"]
        direction LR
        V["视频管线<br/>帧同步 · 硬件 PPU 子帧插值"]
        HD["NDS HD 2.0 渲染层<br/>ROM指纹隔离 · 16K 图集 · 零冗余 2D 跳过<br/>(永不污染原生 VRAM 与存档)"]
        A["48kHz AudioDsp<br/>立体声混音 · 柔性限幅 · 重采样"]
        S["确定性状态与辅助<br/>即时存档 · 倒带 · 金手指引擎 · 内存扫描"]
    end

    subgraph Shells["跨平台原生外壳"]
        direction LR
        W["Windows x64 桌面端<br/>Win32 + GDI+ 游戏库<br/>waveOut / XInput"]
        M["Android 旗舰端<br/>36 模块纯 Java + JNI<br/>OpenGL ES + AAudio"]
        L["Linux / macOS<br/>CMake 无头 CLI<br/>+ 可选 SDL2 外壳"]
    end

    Cores --> Engine
    Engine --> Shells
```

---

## 🎯 18 核 + J2ME 支持矩阵

> Y-Emulator 秉持**完全透明、有一说一**的工程文化：商业卡带兼容性因游戏硬件特性差异极大，各核心当前状态与实证边界均记录于 [CORE_VERDICTS.md](docs/CORE_VERDICTS.md) 与 [COMPAT.md](docs/COMPAT.md)。

| 类别 | 核心 | 架构亮点 | 自动化考卷 / 验证方式 |
| :--- | :--- | :--- | :--- |
| **掌机** | **NDS** | ARM9/ARM7 双核、2D 双引擎、软光栅 3D（最高 3×）、SPU 16 通道、**NDS HD 2.0 1×–6× 外置 2K 引擎** | `nds-guard` 黄金双哈希 + 2D 154 条 + 3D 217 条 |
| **掌机** | **GBA** | ARM7TDMI、HLE BIOS、Mode 0–5 全模式、4 通道 DMA、DirectSound A/B + PSG 立体声 | GBA 独立夹具 ROM 85+ 断言 + 商业游戏实机验证 |
| **掌机** | **GB / GBC** | LR35902、MBC1/3/5、四模式 STAT 中断、4 通道 PSG、经典四色调色板 | GB 硬件自检 ROM + 渲染与音频考卷 |
| **掌机** | **WonderSwan (WSC)** | NEC V30MZ、纵横双屏、4 通道波形/扫频/语音/噪声音源、256KB SRAM | WSC 音频/SRAM 往返考卷 |
| **家用机** | **SNES / SFC** | 65816 全 256 指令、BG Mode 0–7 仿射、GDMA/HDMA、SPC700 + S-DSP 完整音源 | 1,490,199/1,490,200 外部 65816 语料 + 3,000/3,000 SPC700 |
| **家用机** | **NES / FC** | 6502、PPU 逐扫描线、APU 5 通道、Mapper 0/1/2/3/4 (MMC3) | NES CPU/PPU/Mapper 独立考卷 |
| **家用机** | **Mega Drive (MD)** | 68000 + Z80、VDP 精灵与滚动、YM2612 FM + SN76489 PSG | MD VDP / IRQ / 音频链路 / SRAM 考卷 |
| **家用机** | **PC Engine (PCE)** | HuC6280、VDC 图形芯片、6 通道波形音源 | PCE 演示 ROM 与自检考卷 |
| **家用机** | **Master System (SMS)** | Z80、VDP Mode 4、PSG 音源 | SMS 独立绘屏考卷 |
| **家用机** | **PlayStation (PS1)** | MIPS R3000A、GTE 几何变换、GPU 2D/3D、SPU 24 通道 ADPCM + 混响 | 9 组 PSX 考卷共 **214 条**断言 |
| **家用机** | **Sega Saturn (SS)** | SH-2、SCU DMA、VDP1/VDP2、SCSP 音源（演示验证级） | SS 独立演示 ROM 与 DMA/IRQ 考卷 |
| **家用机** | **Nintendo 64 (N64)** | MIPS III CPU + 基础音频/帧缓冲演示（实验级） | N64 CPU 41 条考卷 |
| **街机** | **CPS1 / CPS2 / NeoGeo** | 68000 + Z80、YM2151 / QSound / YM2610 响度验证、卷轴精灵图层 | 独立演示 ROM + 音频响度闸门 |
| **微机** | **MSX1 / ZX Spectrum 128K** | Z80、TMS9918 / AY-3-8910 PSG、TAP/SNA/Z80 磁带与快照装载 | MSX / ZX 音频、端口与快照考卷 |
| **微机** | **DOS (8086)** | 8086 CPU、`.COM` + `.EXE(MZ)` 重定位、只读沙箱 INT 21h（实验级） | DOS 111 条指令与文件 I/O 考卷 |
| **移动端** | **J2ME (JVM / MIDP)** | 自研 `.class` 解析器、JAR/ZIP、JVM 解释器、RMS RecordStore（实验级） | Class / JAR / JVM / RMS 共 117 条考卷 |

---

## 📊 实测性能基准（R1911）

### 1. Android 真机实测（vivo V2199A · ARM64 · 60 Hz · 加载 3,802 块 2K 图集）

| 输出倍率 | 单屏分辨率 | 每帧 GL 上传 | 真机 FPS | 真机 P95 帧时 | 模拟 / 显示 P95 | GL 上传 P95 | 结论 |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: | :--- |
| **2× 高清** | `512 × 384` | 0.75 MiB | **59.9–60.0** | **14.86 ms** | 12.25 / 2.88 ms | 0.19 ms | 满帧 60 fps |
| **3× 超清** | `768 × 576` | 1.69 MiB | **59.9–60.0** | **14.72 ms** | 11.64 / 3.30 ms | 0.33 ms | **满帧 60 fps（默认自动升档）** |
| **4× 2D (1K)** | `1024 × 768` | 3.00 MiB | **59.9** | **15.66 ms** | 11.28 / 4.76 ms | 0.55 ms | **满帧 60 fps（1K 真机流畅上限）** |
| **6× 2D (2K)** | `1536 × 1152` | 6.75 MiB | **59.0** | **17.97 ms** | 11.35 / 6.75 ms | 0.95 ms | 近满帧 59 fps（仅超 16.7 ms 1.27 ms） |

### 2. Win64 2K 合成引擎零冗余优化前后对比（`tools/nds_hd_bench.py` · 60 帧 · 8/8 逐位哈希一致）

| 倍率（含 3,802 块图集） | 合成中位耗时 | 合成 P95 耗时 | 加速幅度 | 单帧总 P95 |
| :---: | :---: | :---: | :---: | :---: |
| **2×** | 1.552 → **1.381 ms** | 1.651 → 1.800 ms | **-11.0%**（中位） | 7.389 ms |
| **3×** | 1.648 → **1.332 ms** | 1.843 → **1.412 ms** | **-23.4%**（P95） | **6.499 ms** |
| **4×** | 2.447 → **1.968 ms** | 2.578 → **2.153 ms** | **-16.5%**（P95） | **7.396 ms** |
| **6× (2K)** | 3.321 → **2.638 ms** | 3.497 → **2.838 ms** | **-18.9%**（P95） | **7.818 ms** |

---

## 🚀 快速开始与构建

### 方式一：直接下载成品（推荐玩家）

前往 [**GitHub Releases**](https://github.com/OouHzj/Y-Emulator/releases) 下载最新预编译安装包：
- **Windows 64 位绿色版**：解压后双击 `hmds.exe` 即可打开现代游戏库，点击 `+ 添加游戏` 选择你自备的合法 ROM 文件即可游玩。
- **Android 正式版 APK**：安装 `Y-1.1911-arm64-release.apk`（含 `arm64-v8a` / `armeabi-v7a` / `x86_64` 全架构），在大厅点击 `+ 导入` 或 `扫目录` 即可开始。

### 方式二：从源码编译（开发者）

#### 🪟 Windows (MinGW-w64 GCC 13+ / UCRT64)

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

# 1. 一键并行构建（自动探测 MinGW-w64，零第三方依赖，产出 build/hmds.exe）
python tools/build.py

# 2. 运行 14 项内置无 ROM 自检（确认全部 PASS）
./build/hmds.exe --selfcheck

# 3. 启动现代桌面游戏库
./build/hmds.exe
```

#### 🐧 Linux / 🍎 macOS (CMake + C++20)

```bash
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli -j

# 使用内置自研开源样例 ROM 验证核心运行与确定性哈希
./build-cli/ycore-cli --core md --rom gba/hmds-mddemo.bin --frames 60 --hash
```

> 若系统已安装 `SDL2`，CMake 将自动同时构建带窗口的 `ycore-sdl` 可执行文件。

#### 🤖 Android (Gradle 8.7 + Android NDK)

```bash
# 同步最新核心源与 36 个纯 Java 模块并构建 Debug APK
python tools/build_android.py --build

# 或直接在 android/ 目录下用标准 Gradle 构建（需配置 local.properties 指向 Android SDK/NDK）
cd android && gradle assembleDebug
```

---

## 🧩 外置 NDS HD 2.0 高清图集说明

Y-Emulator 原生支持按 **ROM 指纹（16 位十六进制）** 自动隔离与加载用户自制或获授权的外置 2K 图集（支持单图 `tiles.txt` 与高速分页 `atlas.txt` 格式）：

- **Windows**：将 `<ROM_ID>/` 放置于程序同级 `nds-hd/` 目录，打开游戏库右上角「高清图块」开关，启动匹配 ROM 时将自动识别并按图块分辨率升档。
- **Android**：将 `<ROM_ID>/` 放置于 `Android/data/ou.zz.hsh/files/nds-hd/`，在游戏内侧边栏 `画面 → NDS 专属工具` 中点击「加载高清图块」，并可开启「开局自动加载高清图块」。
- 开发者可使用 `hmds.exe --nds-hd-scan out.csv` 导出当前画面可见图层图块键，构建完全属于自己的高清重制包（详见 [PLAN_NDS_HD_PILOT.md](docs/PLAN_NDS_HD_PILOT.md) 与 [tools/nds_hd_check.py](tools/nds_hd_check.py)）。

---

## 📚 文档导航

| 文档 | 说明 |
| :--- | :--- |
| [用户手册 (USER_GUIDE.md)](docs/USER_GUIDE.md) | 桌面端键位、存档、金手指、录屏与排障完整指南 |
| [开发者手册 (DEV_GUIDE.md)](docs/DEV_GUIDE.md) | 架构约定、如何新增模拟核心、编写考卷与闸门规范 |
| [兼容性与核心定论 (CORE_VERDICTS.md)](docs/CORE_VERDICTS.md) | 18 核 + J2ME 当前成熟度与诚实能力边界 |
| [NDS HD 2.0 高清试点 (PLAN_NDS_HD_PILOT.md)](docs/PLAN_NDS_HD_PILOT.md) | 外置高清图块引擎设计、验收口径与双端性能实测 |
| [常见问题 (FAQ.md)](docs/FAQ.md) | 画面、音频、帧率与安装包校验高频问题解答 |
| [变更日志 (CHANGELOG.md)](CHANGELOG.md) | 重要版本里程碑演进记录 |
| [贡献指南 (CONTRIBUTING.md)](CONTRIBUTING.md) | 提交 Issue / PR 规范与代码卫生要求 |

---

## ⚖️ 开源协议与免责声明

- 本项目源码基于 [**GNU General Public License v3.0 (GPL-3.0)**](LICENSE) 开源发布。欢迎学习、研究、二次开发与社区共建；如基于本项目修改并对外分发，请遵守 GPL-3.0 协议同样开源相应衍生代码。
- **版权声明**：本仓库**不包含任何商业游戏 ROM、官方 BIOS 镜像或受第三方版权保护的游戏美术素材**（`samples/` 与 `gba/` 目录中仅含本项目从零编写的极简测试夹具 ROM）。请仅使用您合法拥有的个人卡带备份进行游玩与研究。
- 本项目为独立社区开源项目，与 Nintendo、Sony、Sega、SNK、Capcom、Bandai 或 Marvelous 等公司无任何关联。

---

<div align="center">
  <p>如果 <strong>Y-Emulator</strong> 对你有帮助或启发，欢迎点一颗 ⭐ <strong>Star</strong> 支持这份从零手写的坚持！</p>
  <p><sub>此版本不会是最终版，会缓慢持续更新 · Crafted with dedication in C++20 · Made by <a href="https://github.com/OouHzj">OouHzj</a></sub></p>
</div>
