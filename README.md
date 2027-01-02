<div align="center">

<img src="assets/banner.png" alt="Y-Emulator Banner" width="100%" />

<h1>Y-Emulator</h1>

<p>
  <strong>跨平台 C++20 多机种复古游戏模拟器</strong><br />
  <sub>统一多核心架构（21 经典平台 + J2ME）· Windows &amp; Android 原生双端 · NDS HD 2.0 外置 2K 显示层引擎</sub>
</p>

<p>
  <a href="README.md"><strong>简体中文</strong></a> &nbsp;·&nbsp;
  <a href="README_EN.md">English</a> &nbsp;·&nbsp;
  <a href="https://oouhzj.github.io/Y-Emulator/">项目主页</a> &nbsp;·&nbsp;
  <a href="https://github.com/OouHzj/Y-Emulator/releases">下载发行版</a> &nbsp;·&nbsp;
  <a href="docs/USER_GUIDE.md">用户手册</a> &nbsp;·&nbsp;
  <a href="THIRD_PARTY_NOTICES.md">第三方开源署名</a>
</p>

<p>
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPL--3.0-10B981?style=for-the-badge" alt="License GPL-3.0" /></a>
  <a href="https://github.com/OouHzj/Y-Emulator/releases"><img src="https://img.shields.io/badge/Release-v1.5.0-0EA5E9?style=for-the-badge" alt="Release v1.5.0" /></a>
  <a href="https://github.com/OouHzj/Y-Emulator/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/OouHzj/Y-Emulator/ci.yml?branch=main&style=for-the-badge&label=CI" alt="CI Status" /></a>
  <img src="https://img.shields.io/badge/Cores-21_%2B_J2ME-14B8A6?style=for-the-badge" alt="21 Cores + J2ME" />
  <img src="https://img.shields.io/badge/C%2B%2B20-Win64_%7C_Android_%7C_Linux_%7C_macOS-1F2937?style=for-the-badge" alt="Platforms" />
</p>

</div>

---

> 🌱 **持续更新说明**：此版本不会是最终版，项目会保持缓慢、稳定的持续更新。

> 🚀 **2027.01.03 · [v1.5.0 正式版](https://github.com/OouHzj/Y-Emulator/releases/tag/v1.5.0)**　三大全新自研核心（NGPC / VB / PSP）+ 真实开源自制程序实测 · PS1/N64/街机多核深化 · 跨平台复古高清包 · 纯局域网同步 · 5 路含 macOS CI
>
> **核心与体验大步跃升**：新增 **NGPC / Virtual Boy / PSP** 三个 100% 自研核心（PSP 补齐 128 寄存器 VFPU、GE Swizzle 纹理/Alpha/块拷贝与多线程调度，实测跑通开源 `PSPalatro`；NGPC 补齐 4 通道 microDMA 与真实向量，实测跑通开源 RPG `Guardians of the Nocturne`；VB 补齐 V810 位串指令、CHR 镜像与三端红青 3D 配色切换，实测跑通 3 款开源自制）；PS1 补齐 **XA-ADPCM / CD-DA / MDEC 硬件视频解码 / DualShock**（严守 `2,775,704` B 存档兼容），N64 补齐 16 位 Z-Buffer 3D 光栅，CPS1/MD/NES/PCE/WSC/SMS/CPS2 全面提速；新增跨平台无侵入复古高清材质替换（`.yhdp`）、零云端纯局域网存档同步（`tools/lan_sync.py`）、双人手柄热插拔与回滚联机骨架、自动封面/游玩时长，并将 CI 升级为含 **macOS** 的 **5 路并发验证**（`ycore-safety-test` 扩至 **138 项**）。
>
> [查看本次更新日志](CHANGELOG.md) · [用户手册](docs/USER_GUIDE.md) · [测试与性能数据](#-可复现测试与性能基准说明)

## ✨ 项目简介

**Y-Emulator**（简称 **Y**）是一套面向 Windows、Android 与 Linux/macOS 的 C++20 多机种复古游戏模拟器工程。项目以统一的核心接口（`IEmulatorCore` / `yeng`）驱动多种主机、掌机、街机与微机模拟核心，并提供轻量无外部 UI 框架依赖的 Windows 桌面端、Android 移动端及跨平台命令行运行器。

核心特性：
- 🎮 **多机种统一架构（21 个平台核 + J2ME）**：覆盖 NDS、GBA、GB/GBC、NES、SNES/SFC、MD、PS1、Saturn、N64、PCE、WSC、SMS/GG、CPS1、CPS2、NeoGeo、MSX、ZX Spectrum、DOS、**Neo Geo Pocket / Color（NGPC）**、**Virtual Boy（VB）**、**PlayStation Portable（PSP）** 与 J2ME（MIDP）。绝大多数核心逻辑、音频 DSP 与双端外壳为本项目独立编写，同时在 68000 CPU、YM2151 音频与浮点支持中如实集成了成熟开源组件（见下方 [第三方开源组件清单](#-第三方开源组件与许可证)）。
- 🎨 **NDS HD 2.0 & 跨平台复古高清材质替换（`.yhdp`）**：支持 NDS 双屏 1×–6×（最高单屏 `1536×1152`）外置高清图集替换与 16K 分页图集（`atlas.txt`），同时新增面向 GBA/SFC/GBC/NES/MD/PCE/WSC/SMS/NGPC 的 8×8 瓦片指纹无侵入材质替换（`YHDP` v1 格式 + [`tools/retro_hd_pack.py`](tools/retro_hd_pack.py) 零依赖打包工具），**绝不改写原始 ROM、原生 VRAM 与存档数据**。
- 🖥️ **现代 Win64 桌面端**：基于原生 Win32 + GDI+ 实现暗色翡翠青游戏库，支持原生文件/文件夹拖放与原路径多选导入（兼容中文与空格路径）、自动末帧封面与游玩时长统计、搜索、平台筛选、收藏与标签、只读 2K 图集探测、游戏内半透明悬浮顶栏、全核心电池存档自动落盘、XInput 手柄、倒带、即时存档、VB 3D 配色切换（`Ctrl+V`）、NDS 吹麦/合盖/RTC 快捷键与内置 Action Replay 金手指。
- 🐧 **跨平台 Linux / macOS SDL2 桌面端与 CLI**：支持完整 SDL2 窗口、48 kHz 音频、NDS 双屏布局与鼠标触控、双人手柄热插拔、自动封面、`.yhdp` 高清包、VB 3D 配色（`--vb-palette` / `F6`）、压缩包自动解析、即时存档与倒带；同时提供无头 `ycore-cli` 与零云端纯局域网存档同步工具 [`tools/lan_sync.py`](tools/lan_sync.py)。
- 📱 **原生 Android 移动端**：36 模块纯 Java 界面 + JNI + OpenGL ES 硬件着色器（含 9-tap xBR / LCD / CRT / Vibrant）+ AAudio 低延迟音频、自适应虚拟手柄、自由双屏拖拽、VB 三配色（红黑/红青 3D/灰度）即时切换、零权限软件吹麦、离线金手指与 **2K 图集开局自动加载**。
- 🧪 **5 路跨平台 CI 与边界安全测试**：提供基于 CMake / CTest 的跨平台构建与验证脚本 [`tools/ci_report.py`](tools/ci_report.py)，覆盖 **Linux SDL2 / Linux ASan+UBSan / macOS SDL2 / Windows MinGW-w64 / Android 3-ABI NDK** 五路并发验证，包含 22 份内置开源夹具确定性哈希、**138 项**边界安全与硬件回归测试（`ycore-safety-test`）、14 项无 ROM 自检及局域网同步自测，明确区分通过、跳过与未实测项。
- 🔒 **离线本地优先**：零遥测、零统计上报、不申请麦克风/定位/通讯录等无关权限，沙箱边界与限制详见 [`SECURITY.md`](SECURITY.md)。

---

## 📦 第三方开源组件与许可证

本项目整体基于 [**GNU General Public License v3.0 (GPL-3.0)**](LICENSE) 开源发布，并在 `src/core/` 中集成了以下第三方开源组件（完整版权声明与许可证条款见 [**THIRD_PARTY_NOTICES.md**](THIRD_PARTY_NOTICES.md)，发行版压缩包内同步附带）：

| 组件 | 版本 | 作者 / 版权 | 许可证 | 源码位置 | 用途 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Musashi** | 4.60 | Karl Stenerud | MIT License | `src/core/md_m68kcpu.cpp`、`src/core/md_m68k_cpu/*` 等 | MD / CPS1 / CPS2 / NeoGeo 的 68000 CPU 模拟 |
| **MAME `m68kmmu.h`** *(随 Musashi 附带)* | — | R. Belmont; Nicola Salmoria & MAME Team | BSD-3-Clause / GPL-2.0+ *(上游 MAME 协议)* | `src/core/m68kmmu.h` | Musashi 680x0 核心内部包含的 PMMU 辅助头 |
| **Nuked-OPM** | 1.0 | Nuke.YKT | LGPL-2.1-or-later | `src/core/opm.c`、`src/core/opm.h` | CPS1 的 Yamaha YM2151 FM 音频芯片模拟 |
| **Berkeley SoftFloat** *(随 Musashi FPU 附带)* | Release 2b | John R. Hauser (ICSI / UC Berkeley) | SoftFloat 2b Permissive Notice | `src/core/softfloat/*` | Musashi 68881/68040 浮点运算支持 |

---

## 🖼️ 双端界面与 2K 图集画廊

### Windows 现代游戏库 & Android 真机端

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/desktop-library.png" alt="Windows 现代 GDI+ 游戏库" width="100%" /><br />
      <sub><strong>Win64 现代 GDI+ 游戏库</strong> · 原路径导入、搜索筛选与高清图集开关</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-home.png" alt="Android 横屏游戏大厅" width="100%" /><br />
      <sub><strong>Android 横屏大厅</strong>（vivo V2199A 实拍）· 搜索、平台筛选与排序</sub>
    </td>
  </tr>
  <tr>
    <td width="50%" align="center">
      <img src="assets/android-2k-live.png" alt="Android 真机 4x 1K 2K 图集实拍" width="100%" /><br />
      <sub><strong>Android 真机 4× (1K) 实时高清渲染</strong> · 本机实测 59.9 FPS（P95 15.66 ms）</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/android-timing.png" alt="Android NDS 专属工具与帧时监控" width="100%" /><br />
      <sub><strong>NDS 专属工具面板</strong> · 开局自动加载、自动升档、实时命中率与 P95 帧时</sub>
    </td>
  </tr>
</table>

### NDS HD 2.0 · 6× (2K) 实机对比（左：原生 / 右：外置 2K 图集）

<table>
  <tr>
    <td width="50%" align="center">
      <img src="assets/hd2k-tent-compare.png" alt="NDS HD 2.0 野外场景 6x 对比" width="100%" /><br />
      <sub><strong>野外场景全图层 6× 替换</strong> · 背景图层与角色精灵无侵入叠加</sub>
    </td>
    <td width="50%" align="center">
      <img src="assets/hd2k-bag-compare.png" alt="NDS HD 2.0 背包农具与农舍 6x 对比" width="100%" /><br />
      <sub><strong>OAM 精灵与 UI 替换</strong> · 高清图标、侧栏按钮与字体替换</sub>
    </td>
  </tr>
</table>

> 💡 可在项目主页体验交互式滑块对比 👉 [**Y-Emulator 项目主页**](https://oouhzj.github.io/Y-Emulator/#hd-showcase)

---

## 🏗️ 系统架构全景

```mermaid
flowchart TB
    subgraph Cores["核心模拟层 · C++20 (src/core/)"]
        direction LR
        C1["掌机核<br/>NDS · GBA · GB/GBC · WSC · NGPC · VB · PSP"]
        C2["家用机核<br/>NES · SFC/SNES · MD(Musashi) · PCE · SMS · PS1 · SS · N64"]
        C3["街机 / 微机 / JVM<br/>CPS1(Musashi+Nuked-OPM) · CPS2 · NeoGeo · MSX · ZX · DOS · J2ME"]
    end

    subgraph Engine["统一引擎总线 (yeng)"]
        direction LR
        V["视频管线<br/>帧同步 · 硬件 PPU 子帧插值"]
        HD["NDS HD 2.0 渲染层<br/>ROM指纹隔离 · 16K 图集 · 零冗余 2D 跳过<br/>(不修改原生 VRAM 与存档)"]
        A["48kHz AudioDsp<br/>立体声混音 · 柔性限幅 · 重采样"]
        S["状态与辅助<br/>即时存档 · 倒带 · 金手指 · 内存扫描"]
    end

    subgraph Shells["跨平台原生外壳"]
        direction LR
        W["Windows x64 桌面端<br/>Win32 + GDI+ 游戏库<br/>waveOut / XInput"]
        M["Android 移动端<br/>36 模块纯 Java + JNI<br/>OpenGL ES + AAudio"]
        L["Linux / macOS<br/>CMake 无头 CLI<br/>+ 可选 SDL2 外壳"]
    end

    Cores --> Engine
    Engine --> Shells
```

---

## 🎯 核心状态与诚实边界

> **重要提醒**：各核心目前处于不同开发阶段。干净克隆中内置的 22 份极简开源夹具 ROM（覆盖 20 个核心）用于验证核心编译、启动、输入与确定性帧输出，**不等于对商业游戏具备广泛兼容性**。完整分层、第三方组件标注与已知限制详见 [CORE_VERDICTS.md](docs/CORE_VERDICTS.md) 与 [COMPAT.md](docs/COMPAT.md)。

| 类别 | 核心 | 成熟度定位 | 架构 / 集成说明 | 干净克隆可复现验证 |
| :--- | :--- | :--- | :--- | :--- |
| **掌机** | **NDS** | 主力开发 | ARM9/ARM7、双 2D 引擎、软光栅 3D 子集、SPU、**NDS HD 2.0** | `samples/nds-2d.nds` + `nds_hd_check.py` (6 项) |
| **掌机** | **GBA** | 主力开发 | ARM7TDMI、HLE BIOS、Mode 0–5、4 通道 DMA、DirectSound A/B | `gba/hmds-demo.gba` 确定性哈希 |
| **掌机** | **GB / GBC** | 可玩验证 | LR35902、MBC1/3/5、四模式 STAT、4 通道 PSG | `gba/hmds-gbtest.gb` 确定性哈希 |
| **掌机** | **WSC** | 基础验证 | NEC V30MZ、纵横屏、4096 色查找表 + 8px 跨度渲染、4 通道音源与 256KB SRAM | `gba/hmds-wscdemo.wsc` 确定性哈希 |
| **掌机** | **NGP / NGPC** *(自研)* | 自制实测 | TLCS-900H（含 microDMA/块指令/真实向量）+ 复用自研 Z80、K1GE/K2GE `160×152`、T6W28 立体声 PSG 与 Flash 存档（不承诺商业兼容性） | `samples/ngp-demo.ngc` + 本地实测开源 `Guardians of the Nocturne` |
| **掌机** | **Virtual Boy** *(自研)* | 自制实测 | NEC V810（含位串指令）、VIP `384×224` 双目立体（线性 CHR 镜像 + 全平台红黑/红青 3D/灰度切换）、VSU 6 声道与 64KB SRAM（不承诺商业兼容性） | `samples/vb-demo.vb` + 本地实测 3 款开源 VB 自制 |
| **掌机** | **PSP** *(自研)* | 自制实测 | MIPS32r2 Allegrex + COP1 FPU + 128 寄存器 VFPU、ELF/PRX NID 链接、PBP/ISO/CSO、GE 纹理/Swizzle/Alpha/块拷贝与 HLE 多线程调度（仅覆盖未加密自制程序） | `samples/psp-demo.pbp` + 本地实测开源 `PSPalatro` |
| **家用机** | **SNES / SFC** | 进阶验证 | 65816、BG Mode 0–7、GDMA/HDMA、SPC700 + S-DSP | `gba/hmds-sfcdemo.bin` + `--selfcheck` (PPU/HDMA/IRQ/SPC700) |
| **家用机** | **NES / FC** | 可玩验证 | 6502、逐扫描线 PPU、5 通道 APU、Mapper 0/1/2/3/4/7/9/10/11/66/69 | `gba/hmds-nesdemo.nes` 确定性哈希 |
| **家用机** | **Mega Drive (MD)** | 可玩验证 | **Musashi v4.60** (68000) + Z80、VDP（含 2-cell 列滚动/窗口/SH-HL/H-Int）、YM2612 + PSG | `gba/hmds-mddemo.bin` 60 帧确定性哈希 |
| **家用机** | **PS1** | 功能验证 | MIPS R3000A、GTE、GPU（含真 2× `640×480`）、CD-ROM（XA-ADPCM / CD-DA / 流式读）、MDEC 硬件解码、DualShock 与 24 通道 SPU | 内置硬件单元断言 + `ycore-safety-test`（不含商业 ISO） |
| **家用机** | **PCE / SMS** | 基础验证 | HuC6280/VDC 与 Z80/VDP Mode 4 基础通路 | `hmds-pcedemo.bin` / `hmds-sms-draw.sms` |
| **家用机** | **Saturn / N64** | 实验级 | SH-2/VDP2 与 MIPS III / RDP 16 位 Z-Buffer 3D 光栅演示验证，不承诺商业游戏 | `ss-demo.bin` / `hmds-n64demo.n64` + `--selfcheck` (41 条) |
| **街机** | **CPS1 / CPS2 / NeoGeo** | 演示/基础验证 | **Musashi v4.60** (68000) + **Nuked-OPM** (CPS1 YM2151) / QSound / YM2610 | `cps1-demo.bin` / `cps2-demo.bin` / `neogeo-demo.p1` |
| **微机** | **MSX1 / ZX 128K** | 基础验证 | Z80、TMS9918 / AY PSG、TAP/SNA/Z80 快照 | `hmds-msx-gfx.msx` / `hmds-zx-mc.rom` |
| **微机** | **DOS (8086)** | 实验级 | 16 位实模式 `.COM`/`.EXE(MZ)` 与分离式 `dos/` + `dos_out/` 沙箱 | `hmds-dosdemo.com` + `--selfcheck` (111 条) + `ycore-safety-test` |
| **移动端** | **J2ME (JVM / MIDP)** | 实验级 | `.class` 解析、JAR/ZIP、JVM 解释器与 RMS RecordStore | `--selfcheck` (Class/JAR/JVM/RMS 共 124 条) + `ycore-safety-test` |

---

## 🧪 可复现测试与性能基准说明

### 1. 干净克隆自动测试范围（任何人 clone 后均可直接复现）

运行 `ctest` 与 `python3 tools/ci_report.py` 会自动产出测试报告，明确区分 **PASS / FAIL / SKIPPED / NOT-RUN**：

| 套件 | 干净克隆可复现？ | CI 运行状态 | 验证内容 |
| :--- | :---: | :---: | :--- |
| `ycore-cli --selftest` | ✅ | Linux / macOS / Windows CI | 核心门面空载健壮性 |
| [`ycore-safety-test`](tools/safety_test.cpp) | ✅ | Linux / ASan+UBSan / macOS / Windows CI | **138 项**检查，覆盖畸形 ROM、压缩包与 DOS 沙箱、原子存档状态码、PS1 XA-ADPCM/CD-DA/MDEC/DualShock、N64 Z-Buffer、`.yhdp` 高清材质包、回滚联机骨架与 NGP / VB / PSP 硬件回归 |
| 20 核内置开源夹具确定性校验（22 份） | ✅ | Linux / ASan+UBSan / macOS / Windows CI | 逐一比对 22 份内置样例的全部屏幕哈希（含 NDS 双屏与按键响应、NGP、VB、PSP 开源自制夹具） |
| Linux / macOS SDL2 桌面端构建 (`ycore-sdl`) | ✅ | Linux & macOS CI (`SDL2`) | 验证完整 SDL2 图形/音频/双人手柄前端在 Linux 与 macOS 下编译与启动 |
| 纯局域网存档同步自测 (`tools/lan_sync.py`) | ✅ | Linux & macOS CI | 验证 PIN 认证、路径穿越防护、原子上传下载与 SHA-256 校验 |
| Android 3-ABI NDK 构建与 APK 卫生检查 | ✅ | Android CI (`ubuntu-latest`) | 编译 `arm64-v8a` / `armeabi-v7a` / `x86_64` 调试包，自动验证三架构 `.so` 与最小权限白名单 |
| `hmds.exe --selfcheck` | ✅ (Windows) | Windows CI | **14 项无 ROM 自检（688 条断言）**，覆盖显示/统计/SFC/SPC700/音频/Class/JAR/JVM/N64/RMS/DOS/快捷键 |
| `tools/nds_hd_check.py` | ✅ (Windows) | Windows CI | **6 项** NDS HD 2.0 像素对齐、图集一致与损坏回退验证 |
| 外部 65816 / SPC700 CPU 向量语料 | ❌ 需自行下载外部语料 | 标注 `SKIPPED` | 仓库不随附第三方大体积 CPU 测试向量集 |
| Android 实体真机帧时 & 商业 ROM 验证 | ❌ 需实体设备 / 合法个人 ROM | 标注 `NOT-RUN` | 仓库不含商业 ROM，且公共 CI 无实体手机 |

> 可在 [GitHub Actions](https://github.com/OouHzj/Y-Emulator/actions/workflows/ci.yml) 查看每次提交的 Linux / Windows 测试报告。正式版的验证结果请以对应 [Release](https://github.com/OouHzj/Y-Emulator/releases) 随附的报告为准。

### 2. 多机种核心与 NDS 倒带/高清实测（Win64 本机同条件对比）

**v1.4.0 多核心帧时实测（2027.01.02 · MSYS2 UCRT64 GCC 16.2.0 · 3 轮中位数）**：

| 核心 | 测试夹具（帧数） | 优化前 (`1c2e401`) | v1.4.0 | 帧率提升 | 说明 |
| :--- | :--- | ---: | ---: | ---: | :--- |
| **GBA** | `gba/hmds-demo.gba` (600) | `2.107 ms` (`474.7 FPS`) | **`1.504 ms` (`664.7 FPS`)** | **+40.0%** | 纯 CPU+PPU+音频实算 |
| **SFC** | `gba/hmds-sfcdemo.bin` (600) | `0.824 ms` (`1213.3 FPS`) | **`0.441 ms` (`2266.6 FPS`)** | **+86.8%** | 瓦片跨度 PPU + 零除法总线 + SPC700/SDSP |
| **GB** | `gba/hmds-gbtest.gb` (600) | `0.240 ms` (`4165.3 FPS`) | **`0.176 ms` (`5691.3 FPS`)** | **+36.6%** | 零拷贝 Bank 缓存 + 内联 APU + HALT 跳步 |

**NDS 倒带与单屏高清放大实测（`samples/nds-2d-layers.nds` · 5 轮中位数）**：

| 测试项目 | 优化前 | 优化后 | 耗时降低 |
| :--- | ---: | ---: | ---: |
| 生成一份 NDS 快照并放入倒带缓冲区 | 2.201 ms | **0.868 ms** | **60.6%** |
| 4× 单屏 2D 放大（`1024×768`） | 162.0 μs | **57.8 μs** | **64.3%** |
| 5× 单屏 2D 放大（`1280×960`） | 230.3 μs | **106.2 μs** | **53.9%** |
| 6× 单屏 2D 放大（`1536×1152`） | 290.6 μs | **134.6 μs** | **53.7%** |

> 📌 **测试范围**　表中只计快照或单屏放大这一步的耗时。实际帧率还受游戏负载、双屏合成和设备性能影响。下方保留此前使用外置图集的整机实测数据。

### 3. 本地开发者实测参考数据（NDS HD 2.0 · 3,802 块 2K 测试图集）

> 以下为开发者本机与实体 Android 设备的参考性能采样（非公共 CI 自动跑出）：
> - **Android 真机**（vivo V2199A · ARM64 · 60 Hz）：2× (`512×384`) **60.0 FPS** (P95 14.86 ms) · 3× (`768×576`) **60.0 FPS** (P95 14.72 ms) · 4× 1K (`1024×768`) **59.9 FPS** (P95 15.66 ms) · 6× 2K (`1536×1152`) **59.0 FPS** (P95 17.97 ms，GL 上传 0.95 ms)。
> - **Win64 零冗余 2K 合成优化**（60 帧对比，8/8 逐位输出哈希一致）：3× 合成 P95 `1.843 → 1.412 ms` (-23.4%) · 4× `2.578 → 2.153 ms` (-16.5%) · 6× `3.497 → 2.838 ms` (-18.9%，单帧总 P95 `7.818 ms`)。

---

## 🚀 快速开始与构建

### 方式一：下载预编译发行版（推荐玩家）

前往 [**GitHub Releases**](https://github.com/OouHzj/Y-Emulator/releases) 下载对应平台文件（建议对照 `SHA256SUMS.txt` 校验）：
- **Windows 64 位绿色版**：下载 **`Y-Emulator-v1.5.0-win64.zip`**（内含 `hmds.exe`、`LICENSE`、`THIRD_PARTY_NOTICES.md` 与 `TEST_REPORT.md`），解压双击 `hmds.exe` 即可打开游戏库。
- **Android 正式版 APK**：下载安装 **`Y-Emulator-v1.5.0-android.apk`**（含 `arm64-v8a` / `armeabi-v7a` / `x86_64` 原生库，与旧正式版同签名可直接覆盖升级）。

### 方式二：从源码编译（开发者）

#### 🐧 Linux / 🍎 macOS (CMake + C++20)

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure

# 生成完整的干净克隆自动测试报告
python3 tools/ci_report.py --cmake-dir build-cli
```

> 若系统安装了 `SDL2` 开发库，CMake 会同时编译窗口版 `ycore-sdl`；无头构建可加 `-DYBUILD_SDL=OFF`。

#### 🪟 Windows (MinGW-w64 GCC 13+ / UCRT64)

```bash
git clone https://github.com/OouHzj/Y-Emulator.git
cd Y-Emulator

# 1. 并行构建桌面端（0 告警基线，产出 build/hmds.exe）
python tools/build.py

# 2. 运行 14 项内置无 ROM 自检与 6 项 NDS HD 验证
./build/hmds.exe --selfcheck
python tools/nds_hd_check.py

# 3. 启动桌面游戏库
./build/hmds.exe
```

#### 🤖 Android (Gradle 8.7 + Android NDK)

```bash
python tools/build_android.py --build
# 或在 android/local.properties 配置 Android SDK/NDK 后执行：cd android && gradle assembleDebug
```

---

## 📚 文档导航

| 文档 | 说明 |
| :--- | :--- |
| [第三方开源组件与许可证 (THIRD_PARTY_NOTICES.md)](THIRD_PARTY_NOTICES.md) | Musashi、Nuked-OPM、SoftFloat、MAME `m68kmmu.h` 完整署名与协议条款 |
| [安全政策与沙箱边界 (SECURITY.md)](SECURITY.md) | 隐私承诺、DOS `dos/` 与 `dos_out/` 沙箱说明及内存安全测试 |
| [用户手册 (docs/USER_GUIDE.md)](docs/USER_GUIDE.md) | Windows 现代游戏库、Android 端、快捷键、存档与 NDS HD 2.0 指南 |
| [卡带存档说明 (docs/SAVE.md)](docs/SAVE.md) | NDS 存档容量、落盘时机、写入失败处理与 GB / GBA / SFC 存档边界 |
| [安装与构建说明 (docs/INSTALL.md)](docs/INSTALL.md) | 发行版校验、便携模式与各平台编译步骤 |
| [核心状态与验证边界 (docs/CORE_VERDICTS.md)](docs/CORE_VERDICTS.md) | 21 核 + J2ME 的成熟度分层、组件来源与诚实边界 |
| [平台兼容性说明 (docs/COMPAT.md)](docs/COMPAT.md) | 各操作系统与硬件环境已测/未测范围 |
| [NDS HD 2.0 技术说明 (docs/PLAN_NDS_HD_PILOT.md)](docs/PLAN_NDS_HD_PILOT.md) | 外置高清图集格式、图块扫描工具与性能实测口径 |
| [开发者手册 (docs/DEV_GUIDE.md)](docs/DEV_GUIDE.md) | 目录结构、构建清单同步原则与本地验证流程 |
| [常见问题 (docs/FAQ.md)](docs/FAQ.md) | 排障、DOS 沙箱、存档迁移与高频问题解答 |
| [更新日志 (CHANGELOG.md)](CHANGELOG.md) | 版本演进与修复记录 |

---

## ⚖️ 开源协议与免责声明

- 本项目整体基于 [**GNU General Public License v3.0 (GPL-3.0)**](LICENSE) 开源发布，所集成第三方组件的署名与协议说明见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
- **版权声明**：本仓库**不包含任何商业游戏 ROM、官方 BIOS 镜像或受第三方版权保护的游戏美术素材**（`samples/` 与 `gba/` 目录中仅含本项目编写的极简开源测试夹具 ROM）。请仅使用您合法拥有的个人卡带备份。
- 本项目为独立社区开源项目，与 Nintendo、Sony、Sega、SNK、Capcom、Bandai 或 Marvelous 等公司无任何关联。

---

<div align="center">
  <p>如果 <strong>Y-Emulator</strong> 对你有帮助或启发，欢迎点一颗 ⭐ <strong>Star</strong> 支持！</p>
  <p><sub>此版本不会是最终版，会缓慢持续更新 · Built with C++20 · Maintained by <a href="https://github.com/OouHzj">OouHzj</a></sub></p>
</div>
