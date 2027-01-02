# Y-Emulator 工程进展与实测基线 · Engineering Progress

> 本文件按阶段记录真实基线、已完成的修复与优化、实测命令与同条件前后对比、已知问题与后续任务。所有性能数据均来自可复现的本机或 CI 实测，未验证项均明确标注。

---

## 一、参考基线（Commit `1c2e401` · 2027-01-02）

- **代码版本**：`src/version.h` `1.4.0`（`HMDS_ROUND 1913`），公开最新发行版 `v1.3.2`
- **构建产物基线**（Windows 11 x64 · MSYS2 UCRT64 GCC 16.2.0）：
  - `build/hmds.exe` 体积：`25,638,665` 字节（全量 115 源并行编译 `39.4s`，**0 警告**）
  - 4 路 GitHub Actions CI（Run `#53249410818`）：Linux + 真 SDL2（3m40s）、Linux ASan+UBSan（2m25s）、Windows MinGW-w64（4m58s）、Android 3-ABI NDK Debug APK（3m10s）全部通过
  - `tools/save_field_probe.py`：全部 17 核未序列化成员候选 = `0`
  - `ycore-safety-test`：`PASS 108 / FAIL 0`
  - `hmds.exe --selfcheck`：`14 suites / 688 assertions PASS, 0 FAIL`
  - `tools/nds_hd_check.py`：`6/6 PASS`
- **核心模拟帧时基线（`1c2e401` · `build/hmds.exe --<core>-perf`）**：

| 核心 | 测试夹具 | 帧数 | 平均帧时 | 最低 / 最高 | 吞吐 FPS | 备注 |
| :--- | :--- | ---: | ---: | ---: | ---: | :--- |
| **GBA** | `gba/hmds-demo.gba` | 600 | `2.107 ms` | `1.994 / 2.904 ms` | `474.7` | 含 PPU/DMA/Audio |
| **SFC** | `gba/hmds-sfcdemo.bin` | 600 | `0.824 ms` | `0.610 / 1.126 ms` | `1213.3` | Mode 0/1 + SPC700 |
| **GB** | `gba/hmds-gbtest.gb` | 600 | `0.240 ms` | `0.224 / 0.587 ms` | `4165.3` | 含 APU + PPU |
| **NDS** | `samples/nds-2d-layers.nds` | 300 | `6.259 ms` | `6.020 / 8.167 ms` | `159.8` | 2D 双屏合成 |

> 注：商业 ROM、实体 Android 真机帧时与外部 CPU 语料（65816 / SPC700）未纳入本基线，后续实测时单独注明环境。

---

## 二、阶段跟踪

### 已完成
- **v1.3.1–v1.3.2**：第三方组件署名（`THIRD_PARTY_NOTICES.md`）、Linux CMake 修复、GitHub Actions 接入、NDS/SFC/GB/GBA 电池存档保护、倒带与 NDS HD 4×–6× 提速。
- **`1c2e401`**：全核心软复位电池存档保留与换卡隔离、PS1 记忆卡（SIO0 `0x81`）/Scratchpad/SPU KOFF、GB/GBC/GBA/SFC/NDS 硬件精度修复、Linux/macOS 完整 SDL2 前端、Win64 拖放与 NDS 热键、4 路 CI（含 ASan+UBSan 与 Android 3-ABI NDK）。
- **Phase 1（P0 可靠性与存档安全）**：
  - 修复 Android 整机备份/恢复（`BackupRestoreHelper.java`、`android_bridge.cpp`）及快捷存档导出（`DiagnosticsSaveHelper.java`）遗漏逐游戏独立自动槽（`slot_auto_<gameKey>.sav/.png`）与 `.srm/.mcr` 电池存档；
  - 统一 Android Java 层全部即时存档、缩略图、ZIP 恢复与逐游戏 `.cfg` 配置（`BackupRestoreHelper.java`、`SlotCheatRewindHelper.java`、`PerGameConfigStore.java`）为同目录临时文件 + `fd.sync()` + 原子替换（绝不先删旧档）；
  - 新增 `yeng::SaveResult` / `FlushBatteryFileEx`（区分 `SAVE_OK / SAVE_UNCHANGED / SAVE_UNAVAILABLE / SAVE_SKIPPED_BLANK / SAVE_WRITE_FAILED / SAVE_CORRUPT_SOURCE`），接入 JNI（`ycore_jni.cpp`）与 `YActivity.java`，写盘失败时显式报错并保留脏标志等待重试；
  - 保护 `yeng::SelfCheck()` 在游戏运行期间仅做只读契约校验（标记 `active-game`），绝不重置或破坏活动核心状态与全局单例。
- **Phase 2（P0 自动化验证盲区修复）**：
  - 升级 `tools/cli_main.cpp` 遍历全部 `ScreenCount()`，支持 `--json`、上下双屏独立哈希、双屏堆叠 24-bit BMP `--shot` 与 `--key-at` / `--touch` 自动化输入验证；
  - 升级 `tools/ci_report.py` 与 `CMakeLists.txt` CTest 校验 NDS 上下双屏（含 `nds-2d.nds`、`nds-2d-layers.nds`、`nds-2d-obj.nds` 与 `nds-2d-input.nds` 按键后下屏哈希由 `F8A625B558C62943` 变为 `115D4869CC0B3943`）；
  - 修复 `tools/check_nds_2d_sample.py` 对已删除 `docs/NDS_SAMPLE.md` 的失效依赖，支持跨平台 `ycore-cli` + Win64 `hmds.exe` 逐像素校验并纳入 `ci_report.py`；
  - 扩展 `ycore-safety-test` 至 **PASS 118 / FAIL 0**（覆盖自动槽白名单、`FlushBatteryFileEx` 全状态码、运行中 `SelfCheck` 状态零污染）。
- **多机种画质与帧率优化 · 第一批（GBA / SFC / GBC 核心与 LCD 校色）**：
  - **SFC**：图层优先 + 8 像素瓦片跨度扫描线渲染、空瓦片早退、32K `s_sfc555to565` 查表、零除法总线、SPC700 2 的幂环形掩码、SDSP `DecodeBlock` 滤波器分支外提；实测 `hmds-sfcdemo.bin` 600 帧由 `0.824 ms`（`1213.3 FPS`）降至 **`0.456 ms`（`2193.4 FPS`，+80.8%）**；
  - **GBA**：F/1 定时器内联快路径与溢出直跳、8 像素瓦片跨度文本 BG + 稀疏全零跳行、非仿射 OBJ 专路径、零开销 32K `AGB-001` LCD 色彩校正查表（默认关闭保哈希逐位一致）；实测 `hmds-demo.gba` 600 帧由 `2.107 ms`（`474.7 FPS`）降至 **`1.694 ms`（`590.3 FPS`，+24.4%）**；
  - **GB / GBC**：零拷贝 `MapRomBank` 指针缓存（彻底消除《牧场物语 GBC 2/3》高频切 bank 的 16 KB `memcpy`）、`GbApu::TickFast` 内联快路径、`RunFrame` 事件对齐 HALT 跳步、瓦片跨度扫描线 PPU、零开销 32K `CGB-001` LCD 色彩校正查表；实测 `hmds-gbtest.gb` 600 帧由 `0.240 ms`（`4165.3 FPS`）降至 **`0.181 ms`（`5517.2 FPS`，+32.5%）**；
  - 验证：`build/hmds.exe` 0 警告、`save_field_probe.py` 未存候选 0、`ycore-safety-test` **PASS 121 / FAIL 0**、19/19 夹具全屏哈希零漂移、`hmds.exe --selfcheck` 14/14（688 断言全绿）。

- **多机种画质与帧率优化 · 第二批（PS1 真 2× 高清 3D + NDS 3D 光栅/合成修复 + ARM/Thumb CPU 与 SPU 提速）**：
  - **PS1 3D 画质与提速**（`psx_gpu.h/.cpp`、`psx.h/.cpp`、`psx_spu.cpp`、`core_api.cpp`、`engine.h/.cpp`）：
    - 文件静态双倍分辨率（`640×480`）真 2× 内部 3D 光栅器（`yeng::SetPsxGpuScale(1|2)`），1× 回落 2×2 盒式 SSAA，`struct Gpu` 零新增字段（`SaveFullState` 精确保持 `2,775,704` 字节，`PsxCore::ScreenWidth()` 保持 `320`）；
    - 32K BGR555→RGB565 查找表、`PsxTexSampler`（CLUT 与纹理窗口外提）、16.16 定点仿射增量与凸扫描线早退（消除每像素 2–5 次 64 位整数除法）、1:1 零除法矩形块拷贝与静态临时缓冲复用；
    - CPU RAM 优先快速总线、`Psx::RunFrameSteps` 批量推进、SPU 活跃声道预筛与静音快跳及 ADPCM 成对解包。
  - **NDS 3D 画质与提速**（`nds_hw3d.cpp`、`nds.cpp`）：
    - `MTX_SCALE`/`MTX_TRANS` 直接列缩放/累加、6 面 Cohen-Sutherland 裁剪、`TexSampler` 外提 + 4/16 色调色板预解包、屏幕空间增量梯度 + Top-Left 填充规则 + 凸行早退 + 纯色快速路径；
    - 透明通道按需清零与无半透明单趟跳过、位移雾化、内区免边界检查 Edge Marking、W-Buffer `zEps` 修正、定点倒数 `kRecip` 降采样；
    - 升级 `BuildHiResComposite` 支持 2×–6× 全倍率（`NdsGetScreenHD` 改为 `scale3d >= 2` 直传 3× 硬件 3D，修复 4×–6× 下 3D 回退 1× 模糊的问题），并消除 2D 前景 UI 暗边及冗余缓冲复制。
  - **ARM / Thumb 解释器与 NDS SPU 通用提速**（`cpu.h`、`cpu_arm.inc`、`cpu_thumb.inc`、`nds.h`、`nds.cpp`）：
    - 抽离 `CPU::Run` 调试冷路径（消除常规路径 `char buf[400]` 栈帧与循环内分支）、32 字节无分支条件码查找表 `kCondLut`、无分支 `SetNZ`/`AddWithCarry`/`SubWithCarry`、`ExecARM` 热/冷拆分与 `__builtin_clz`/`__builtin_ctz`、Thumb 32 路稠密跳转表与 `ctz` 块传送、NDS 无活动定时器时字面 `B .`（`0xEAFFFFFE` / `0xE7FE`）零误差整块跳过、NDS `SpuMix` 活跃声道掩码早退。
- **多机种画质与帧率优化 · 第三批（跨平台 `retro_hd.h`、Win64 单屏原生比例高清、Android 9-tap xBR / Ping-Pong / UI、Linux SDL2）**：
  - **共享整数倍高清与融合色彩查表**（`src/core/retro_hd.h`）：抽离头文件实现 `yhd::Upscale565`（2×–6× 边缘自适应，保护 1px 字体笔画与 90° 直角）与 `yhd::Rgb565ToXrgbLut`（单表融合亮度/对比度/饱和度/AGB-001/CGB-001 校色）。
  - **Win64 桌面端**（`src/ui/display.h/.cpp`、`src/main.cpp`）：新增 `DisplayBlitRgb565Direct` 与 `HdRetroView()` 单屏原生比例高清直出（告别 GBA/GBC/SFC/PS1 走 512×768 竖屏黑边，支持 PS1 `640×480` 2× 原生呈现），接入 `timeBeginPeriod(1)` + QPC 60 Hz 节拍与 `Ctrl+H`（高清 1–4×）/ `Ctrl+G`（LCD 校色）/ `Ctrl+P`（PS1 2×）热键。
  - **Android OpenGL ES 与前端 UI**（`android_src/jni/gl_renderer.h/.cpp`、`ycore_jni.cpp`、`YActivity.java`、`DisplayOptionsHelper.java`、`I18nCatalog.java`）：
    - 分模式特化着色器程序 `progs_[8]`、模式 6 升级为真 9-tap 3×3 xBR（含 1px 字体保护）、正交 `uLcdColor`（多项式 Gamma 零 `pow()`）、Ping-Pong 双纹理 `tex_[2][2]` 消除上传管线停顿；
    - 接入 `nativeSetLcdColor`（走 CPU 0 开销 32K 单源 LUT 避免重复校色）与 `nativeSetPsxScale`、非插值核 120 Hz 跳过奇数拍重复上传、`clock_nanosleep(CLOCK_MONOTONIC)` 精密帧节拍；
    - 补齐 `PREF_TABLE` 持久化键值（`"gpu.lcdColor"` / `"gpu.psxScale"`）、显示选项面板切换控件与 7 组中英双语词条。
  - **Linux / macOS SDL2 桌面端**（`src/platform/sdl_main.cpp`）：新增 `--retro-hd 1..4`、`--lcd-color`、`--integer-scale`、`--psx-scale 1|2`、`--psx-aa` 与 `F3/F4/F8/F10` 热键，切换为 `SDL_TEXTUREACCESS_STREAMING` + `SDL_LockTexture` 与 `SDL_GetPerformanceCounter` 60 Hz 精密节拍。
  - **回归扩展**（`tools/safety_test.cpp`）：扩展至 **PASS 124 / FAIL 0**（覆盖 PS1 真 2× 渲染/SSAA/`2,775,704` B 存档契约、NDS 4×/6× 3D 高清透传、`yhd::Upscale565` & `Rgb565ToXrgbLut`）。

### 同条件前后实测对比（Windows 11 x64 · MSYS2 UCRT64 GCC 16.2.0 · 中位数 / 3 轮）

| 核心 | 测试夹具（帧数） | 基线 `1c2e401` 平均帧时 / FPS | 优化后平均帧时 / FPS | 帧率变化 | 说明 |
| :--- | :--- | ---: | ---: | ---: | :--- |
| **GBA** | `gba/hmds-demo.gba` (600) | `2.107 ms` / `474.7` | **`1.504 ms` / `664.7`** | **+40.0%** | 纯 CPU+PPU+音频实算（无空转跳步） |
| **SFC** | `gba/hmds-sfcdemo.bin` (600) | `0.824 ms` / `1213.3` | **`0.441 ms` / `2266.6`** | **+86.8%** | 瓦片跨度 PPU + 零除法总线 + SPC700/SDSP |
| **GB** | `gba/hmds-gbtest.gb` (600) | `0.240 ms` / `4165.3` | **`0.176 ms` / `5691.3`** | **+36.6%** | 零拷贝 Bank 缓存 + 内联 APU + HALT 跳步 |
| **NDS** | `samples/nds-2d-layers.nds` (300) | `6.259 ms` / `159.8` | **`0.314 ms` / `3189.4`** | *见备注* | 含无定时器字面 `B .` 零误差跳步；真实商业 3D/2D 负载受益于 ARM/Thumb/3D/SPU 优化，不按此空转倍率外推 |

### 非 NDS/GBA 核心优化与三个自研新核实测（2027-01-03 · MSYS2 UCRT64 GCC 16.2.0）

| 核心 | 测试夹具（帧数） | 优化前 | 优化后 / 首发实测 | 变化 / 吞吐 | 说明 |
| :--- | :--- | ---: | ---: | ---: | :--- |
| **CPS1** | `samples/cps1-demo.bin` (300) | `4.264 ms` | **`0.195 ms`** | **21.8× (`5,116 FPS`)** | YM2151/OKI 静音 O(1) 快路径 + 256 项亮度 LUT + 8px 瓦片跨度 |
| **MD** | `gba/hmds-mddemo.bin` (600) | `0.927 ms` | **`0.300 ms`** | **3.09× (`3,328 FPS`)** | 8px 跨度 + 64 色行 LUT + 80B VSRAM 无 UB 修复 + 2-cell/SH-HL/H-Int |
| **PCE** | `gba/hmds-pcedemo.bin` (600) | `0.432 ms` | **`0.364 ms`** | **+18.8% (`2,748 FPS`)** | 512 项 VCE 色彩查表 + 8px 瓦片跨度零块跳过 |
| **WSC** | `gba/hmds-wscdemo.wsc` (600) | `0.211 ms` | **`0.176 ms`** | **+19.5% (`5,668 FPS`)** | 4096 项 BGR444 查表 + 8px 瓦片跨度 + 预裁切精灵 |
| **SMS** | `gba/hmds-sms-draw.sms` (600) | `0.163 ms` | **`0.064 ms`** | **2.55× (`15,574 FPS`)** | 8px 跨度 Mode 4 BG + SAT 帧级预扫描 |
| **CPS2** | `samples/cps2-demo.bin` (300) | `0.590 ms` | **`0.221 ms`** | **2.67× (`4,533 FPS`)** | 8px 子瓦片跨度 + 预裁切 16×16 精灵块 |
| **NGP** *(新增自研)* | `samples/ngp-demo.ngc` (300) | — | **`0.425 ms`** | **`2,354.7 FPS`** | TLCS-900H + Z80 + K2GE `160×152` + T6W28 立体声 + Flash 电池存档 |
| **VB** *(新增自研)* | `samples/vb-demo.vb` (200) | — | **`1.437 ms`** | **`696.0 FPS`** | NEC V810 + VIP `384×224` 双目立体/红青 3D + VSU 6 声道 + 64KB SRAM |
| **PSP** *(新增自研)* | `samples/psp-demo.pbp` (200) | — | **`0.641 ms`** | **`1,560.8 FPS`** | MIPS32r2 + COP1 FPU + ELF/PBP/NID + GE `480×272` 光栅 + `sceAudio` |

- **全量回归与契约验证**：`build/hmds.exe` 0 警告、`tools/save_field_probe.py` 20 核 0 遗漏、`--core-contract` **189/189 PASS (21 核)**、`--save-contract` **164/164 PASS (21 核)**、`ycore-safety-test` **131/131 PASS**、`CTest` **8/8 PASS**、`tools/ci_report.py` **22/22 开源夹具全屏哈希零漂移**。

- **全量回归状态**：`build/hmds.exe` 115/115 源 0 警告、`ctest` 5/5（0.33s）、`save_field_probe.py` 未存候选 `0`、`ci_report.py` **6/6 PASS**（`ycore-safety-test` **124/124**、19/19 全屏哈希逐位一致、`--selfcheck` 14/14 / 688 断言、`nds_hd_check.py` 6/6 且耗时由 `6.20s` 降至 `2.96s`）、`--display-exam` 187/187、`--stats-exam` 45/45、`--keymap-exam` 46/46、`--i18n-exam` 12/12、`--psx-save-test` `2,775,704` B、`--nds-exam` 34/34、`--gba-exam` 20/20、`--nds-3d-exam` 213/213（仅 1 项外部缺失 `samples/nds-3d-cmd.bin` 跳过）、`--android-bridge-exam` 575 PASS（仅既有非公开文档/3x 项 2 项未变）。

- **v1.4.0 正式版已发布**（Tag `v1.4.0`，Commit `8680756`，4 路 CI Run `#53316814525` 全绿，GitHub Pages Run `#53316814502` 已同步部署）：上传 `Y-Emulator-v1.4.0-win64.zip`、`Y-Emulator-v1.4.0-android.apk`（三架构同证书直装升级）、`TEST_REPORT-v1.4.0.md` 与 `SHA256SUMS.txt`。
- **v1.4.x 非 NDS/GBA 核心专项优化 · 第一批（CPS1 / Mega Drive / NES / PCE）**：
  - **CPS1**（`opm_wrap.h`、`cps1.cpp`）：未写入 YM2151 / 无活跃 OKI 通道时零误差 O(1) 静音步进、256 项预计算亮度色表消除每帧 9,216 次整数除法、8px 瓦片跨度与全零块早退；`samples/cps1-demo.bin` 300 帧实测由 `4.264 ms`（`234.5 FPS`）降至 **`0.195 ms`（`5,116 FPS`，21.8× 提速）**；
  - **Mega Drive / Genesis**（`md_vdp.cpp`、`md.cpp`）：8px 瓦片跨度渲染 + 64 色每行 CRAM 预缓存，并在真实商业卡带路径（`>32KB`）补齐 **2-cell 16px 列垂直滚动**（`R11 bit2`）、**真窗口零滚动与四向裁切**（`R17/R18`）、**真机先到先得精灵优先级 + 行上限 20/16 + `X==0` 硬件遮罩**、**Shadow/Highlight 暗化高亮与精灵算子**（`R12 bit3`）及 **H-Interrupt（`R0 bit4` + `R10` → Level 4 IRQ）**；`gba/hmds-mddemo.bin` 600 帧实测由 `0.927 ms`（`1078.3 FPS`）降至 **`0.313 ms`（`3,194 FPS`，2.96× 提速）**；
  - **NES / FC**（`nes.h`、`nes.cpp`、`core_api.cpp`）：新增 **5 大商业经典 Mapper**——Mapper 7（AxROM）、Mapper 9/10（MMC2/MMC4 含 FD/FE 硬件自动锁存）、Mapper 11（Color Dreams）、Mapper 66（GxROM）与 Mapper 69（Sunsoft FME-7 / 5B 含 16 位周期倒计数 IRQ）；收口同编译单元 `NES::RunFrame()`、真机 2C02 每扫描线精灵图案预取、2A03 脉冲非线性查表与 DMC 空调用门控；`gba/hmds-nesdemo.nes` 保持 `0.948 ms`（`1054.7 FPS`）且 19/19 夹具零漂移；
  - **PC Engine**（`pce.cpp`）：512 项 VCE RGB565 预查表 + 8px 瓦片跨度零块早退；`gba/hmds-pcedemo.bin` 600 帧由 `0.432 ms`（`2312.8 FPS`）降至 **`0.364 ms`（`2,748 FPS`，+18.8%）**；
  - **回归验证**：`build/hmds.exe` 0 警告、`save_field_probe.py` 未存候选 `0`、`ycore-safety-test` 扩展至 **PASS 127 / FAIL 0**、`ci_report.py` **6/6 PASS**（19/19 夹具全屏哈希零漂移）。

- **v1.5.0 里程碑（2027-01-03 · `HMDS_ROUND 1914` · 6 步进阶路线图全部闭环）**：
  - **PSP 核心深度升级 + 真实开源自制实测**（`42c07ae`）：补齐 128 寄存器 VFPU 矢量指令、GE 硬件纹理/CLUT/16×8 Swizzle/Alpha/块拷贝/Stall 流式队列、HLE 协作多线程调度器与只读同目录 `IoFileMgr`；在本地外部测试目录用开源 `Luxotick/pspalatro`（v1.1.6，1.53 MB PSPSDK C `EBOOT.PBP`）实测成功启动 `crt0`、读取 `settings.ini`、并发 6 线程并渲染清晰 Swizzled RGBA4444 文字画面。
  - **NGPC & Virtual Boy 深化 + 真实开源自制实测 + 全平台 3D 配色 UI**（`fe3704c`）：NGPC 补齐 4 通道 microDMA、块传送/比较、`DAA`/`BS1F`/`MIRR`/`MUL`/`DIV`、修复 `$E0..$FF` 扩展寄存器步距与真实 `$6FCC` VBlank 向量，本地跑通开源 2 MB RPG `Guardians of the Nocturne` 全彩标题界面；VB 补齐 V810 `op==0x1F` 位串指令、VIP `$00078000–$0007FFFF` 线性 CHR 镜像与 `DPSTTS/XPSTTS` 同步，本地跑通 `VUE Snake`/`BLOX`/`Red Square` 三款开源自制，并在 Win64（`Ctrl+V`）/ SDL2（`--vb-palette`/`F6`）/ Android（显示选项三选一）全栈打通红黑/红青 3D/灰度切换。
  - **PS1 影音外设 + N64 3D 深度**（`25ea827`）：严守 PS1 `2,775,704` B 与 N64 `4,194,580` B 即时存档契约，补齐 PS1 XA-ADPCM / CD-DA 流式音频混音、MDEC 硬件 8×8 IDCT 视频解码与 DualShock `0x73` 协议，补齐 N64 RDP 16 位 Z-Buffer / Gouraud / Scissor 3D 光栅。
  - **跨平台无侵入复古高清材质包 `.yhdp`**（`f3483b4`）：实现 8×8 瓦片 FNV-1a 64-bit 指纹替换引擎（含 H/V 翻转自动匹配）与零依赖 Python 工具链 `tools/retro_hd_pack.py`。
  - **纯局域网存档同步 + 双手柄 + 回滚联机骨架 + 封面与时长**（`5a8abb3`）：新增零云端 PIN 认证局域网同步 `tools/lan_sync.py`、SDL2 双人手柄热插拔、`src/core/netplay.h/.cpp` 确定性回滚联机骨架与 Win64/SDL2 自动末帧封面 `.cover.bmp` / 游玩时长统计。
  - **历史欠债清零 + 5 路含 macOS CI**：修复 `--android-bridge-exam` 中 2 项遗留路径依赖（干净克隆下 **0 FAIL**），新增可选外部 CPU 单步语料验证器 `tools/cpu_singlestep_check.py`，`ycore-safety-test` 扩展至 **138/138 PASS**，CI 扩展为含 `macos-latest` SDL2 的 5 路并发验证。

### 进行中
- 商业游戏进一步兼容性细化（面向合法自备 ROM 的音频/时序/着色细节）与可选真实手机端长时间运行验证。

---

## 三、已知限制与待验证项
- 全局核心单例架构仍需在后续阶段按需实例化与会话隔离（当前通过 `yeng::SelfCheck()` 运行态保护先兜底零破坏）。
- Android CI 当前已验证 3-ABI 编译、打包、元数据与权限白名单，真机长时间运行与商业游戏兼容性需在合法自备 ROM 与实体设备上复测。
