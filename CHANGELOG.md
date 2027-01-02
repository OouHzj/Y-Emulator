# 更新日志 · Changelog

本项目遵循 [语义化版本 (SemVer)](https://semver.org/lang/zh-CN/)。

> 🌱 **说明**：此版本不会是最终版，项目会保持缓慢、稳定的持续更新。

---

## [1.5.0] — 2027-01-03（三个全新自研核深度强化与真实开源自制实测 · 跨平台高清材质包 · 局域网存档同步 · 5 路含 macOS CI）

> 🌱 [下载 Windows x64 绿色版与 Android 通用正式版](https://github.com/OouHzj/Y-Emulator/releases/tag/v1.5.0) · [查看完整改动](https://github.com/OouHzj/Y-Emulator/compare/v1.4.0...v1.5.0)

### 三个全新 100% 自研核心（全栈接入并完成真实外部开源自制程序实测）
- **Sony PlayStation Portable（`psp` · `.elf` / `.prx` / `.pbp` / `.iso` / `.cso`）**：
  - 自研 MIPS32r2 Allegrex CPU + COP1 FPU + **完整 128 寄存器 VFPU 矢量单元**（`VPFXS/T/D`、标量/矢量/四元/矩阵加载存储、点积/叉积/矩阵乘/变换与分支）；
  - 原生 ELF32/PRX 重定位、`.rodata.sceModuleInfo` `$gp` 初始化与 `.lib.stub` NID 自动链接，PBP / ISO9660 / CSO 透明装载；
  - 升级 GE `480×272` 光栅器：支持**硬件纹理映射、CLUT4/8 调色板、16×8 Swizzle 反交错、Alpha 混合、12.4 定点屏幕偏移 (`0x4C/0x4D`)、硬件块拷贝 (`TRXSBP/TRXDBP/TRXKICK`) 与流式 Stall 地址队列 (`sceGeListUpdateStallAddr`)**；
  - 新增 **HLE 协作多线程调度器**（最多 16 线程、信号量、事件标志、回调、阻塞音频让权与线程返回自动退出桩）、`SysMem` 内存查询与沙箱只读 `IoFileMgrForUser` 同目录资源读取、`sceRtc` / `scePower` / `Stdio` / `Kernel_Library` / `UtilsForUser` 完整常用桩与稀疏 4 KB 页压缩即时存档；
  - 配套开源 PBP 夹具 [`samples/psp-demo.pbp`](samples/psp-demo.pbp)（`0.641 ms` / `1,560 FPS`）；本地使用开源 PSPSDK C 自制程序 **PSPalatro**（`v1.1.6`）实测成功启动 `crt0`、读取 `settings.ini`、并发 6 线程、执行 71 组 GE 显示列表并清晰渲染 Swizzled RGBA4444 彩色文字。
- **Neo Geo Pocket / Color（`ngp` · `.ngp` / `.ngc`）**：
  - 自研 Toshiba TLCS-900H 32/16/8 位 CPU + 复用自研 Z80 + K1GE/K2GE `160×152` 4096 色逐扫描线 PPU + T6W28 立体声 PSG + Flash 电池存档；
  - 补齐 **4 通道 microDMA**（`LDC` 控制寄存器、VBlank/HBlank/Timer0–3 自动触发并纳入 `NGP2` 确定性存档）、块传送/块比较（`LDI/LDIR/LDD/LDDR/CPI/CPIR/CPD/CPDR`）、`DAA`、`BS1F/BS1B`、`MIRR`、`MUL/DIV` 与完整 `0x80–0xCF` 目标内存位/进位指令；
  - 修复 TLCS-900H 扩展寄存器 `$E0..$FF` 4 字节步距映射与真实 NGPC BIOS RAM 中断向量槽位（INT4 VBlank `$6FCC`）；配套 [`samples/ngp-demo.ngc`](samples/ngp-demo.ngc)（`0.425 ms` / `2,354 FPS`），并在本地使用开源 2 MB RPG 自制程序 **Guardians of the Nocturne** 实测成功渲染全彩标题画面。
- **Nintendo Virtual Boy（`vb` · `.vb` / `.vboy`）**：
  - 自研 NEC V810 32-bit RISC CPU（含 **Format `0x1F` 全部位串指令** `MOVBSU` / `SCH0/1BSU/D` / `ORBSU` / `ANDBSU` / `XORBSU` 等）、VIP `384×224` 双目立体引擎（补齐 **`$00078000–$0007FFFF` 线性 2048 字符 CHR RAM 镜像窗**、`DPSTTS/XPSTTS` 状态同步与外部硬件中断 `PSW.EP` 修复）、VSU 6 声道立体声音频与 64 KB 电池 SRAM；
  - **全平台 3D 配色实时切换**（经典红黑 / 红青 3D 立体眼镜 / 灰度）：覆盖 Win64（`Ctrl+V`）、Linux/macOS SDL2（`--vb-palette 0|1|2` / `F6`）与 Android（显示选项三选一胶囊与持久化）；
  - 配套 [`samples/vb-demo.vb`](samples/vb-demo.vb)（`1.437 ms` / `696 FPS`），并在本地通过开源 VB 自制程序 **VUE Snake**、**BLOX**、**Red Square** 实测出图。
- *诚实边界说明*：上述三个新增核心已在内置开源夹具、自动化安全/契约测试及多款外部开源自制程序中完成实测闭环，但**尚未对商业加密游戏做广泛兼容性承诺**（PSP 核心仅支持未加密自制 ELF/PBP/BOOT.BIN）。

### 非 NDS/GBA 既有核心深度强化与性能优化
- **PS1 影音与外设深度补全**（严守 `struct Psx/Cd/Spu` 零改动，精确保持 **`2,775,704` B** 即时存档兼容）：
  - CD-ROM 新增 `GetlocL (0x10)`、`GetlocP (0x11)`、`Setfilter (0x0D)`、`Mute/Demute (0x0B/0x0C)`、`ReadTOC (0x1E)`、`ReadN/ReadS` 连续流式预取、**XA-ADPCM** Mode 2 Form 2 解码重采样（37.8/18.9 kHz → 44.1 kHz）及 **CD-DA 音轨流播放**，并自动混入 SPU；
  - 新增 **MDEC 硬件宏块视频解码器**（`0x1F801820/0x1F801824` + DMA0/DMA1、ZigZag + 8×8 二维 IDCT + YCbCr→RGB555/RGB888）与 **DualShock 模拟手柄协议（`0x73` 9 字节摇杆包，`0x43/0x44` 配置模式）**（默认保持 `0x41` 数字手柄向后兼容）。
- **N64 3D 深度渲染扩展**（文件静态硬件状态扩展，精确保持 **`4,194,580` B** 即时存档兼容）：新增 RDP `SET_Z_IMAGE`、`SET_OTHER_MODES`（`Z_CMP/Z_UPD`）、`SET_SCISSOR`、`SET_TEX_IMAGE`、`SET_FOG_COLOR`、`SET_ENV_COLOR`、`SET_TILE/LOAD_TLUT` 与带 16 位 Z-Buffer 深度测试、Gouraud 插值、纹理采样与硬件裁剪的 `0xD2` 3D 三角形光栅器。
- **CPS1**：新增 YM2151 / OKI 静音 O(1) 快路径与 256 项亮度查找表、8px 瓦片跨度零块跳过；`samples/cps1-demo.bin` 300 帧实测 `4.264 ms` → **`0.195 ms`（5,116 FPS，提速 21.8×）**。
- **Mega Drive (MD)**：升级 8px 瓦片跨度 + 每行 64 色 CRAM 查找表；真机 ROM 路径补齐 80 字节 2-cell 垂直列滚动（消除 `vsram[40]` 越界 UB）、零滚动窗口平面、先到先得精灵优先级 + `X==0` 硬件遮罩、Shadow/Highlight 与 H-Interrupt Level 4 IRQ；`gba/hmds-mddemo.bin` 600 帧实测 `0.927 ms` → **`0.300 ms`（3,328 FPS，提速 3.09×）**。
- **NES**：新增 5 组经典商业卡带 Mapper——**Mapper 7 (AxROM)**、**Mapper 9/10 (MMC2/MMC4 含 FD/FE 锁存)**、**Mapper 11 (Color Dreams)**、**Mapper 66 (GxROM)** 与 **Mapper 69 (Sunsoft FME-7 + 16-bit CPU 周期 IRQ)**，并优化 2C02 精灵行预取与 2A03 查表。
- **PCE / WSC / SMS(GG) / CPS2**：全面切换至查找表与 8px 瓦片跨度渲染 + 精灵 SAT 帧级预扫描；实测帧率提升：**PCE** `0.432 → 0.364 ms`（+18.8%）、**WSC** `0.211 → 0.176 ms`（+19.5%）、**SMS** `0.163 → 0.064 ms`（2.55×）、**CPS2** `0.590 → 0.221 ms`（2.67×）。

### 跨平台无侵入复古高清材质替换（`.yhdp`）与独立工具链
- 新增 [`src/core/retro_hd_pack.h`](src/core/retro_hd_pack.h) / [`src/core/retro_hd_pack.cpp`](src/core/retro_hd_pack.cpp)：面向 GBA / SFC / GB / GBC / NES / MD / PCE / WSC / SMS / NGPC 的无侵入显示层 8×8 RGB565 瓦片指纹替换引擎（FNV-1a 64-bit，自动匹配水平/垂直翻转、Alpha 混合、`YHDP` v1 二进制材质包、默认关闭零开销、支持自动导出瓦片目录），全端接入（Win64 / Linux & macOS SDL2 `--retro-pack` / Android）。
- 新增零依赖 Python 标准库工具链 [`tools/retro_hd_pack.py`](tools/retro_hd_pack.py)（`dump-to-png` / `pack` / `inspect` / `extract`，内置纯 Python RGBA PNG 编解码器）。

### 局域网存档同步 · 双手柄与回滚联机脚手架 · 封面与游玩时长
- **纯局域网跨设备存档同步**（[`tools/lan_sync.py`](tools/lan_sync.py)）：零外部依赖、零云端/遥测，提供 6 位 PIN 码认证、响应式移动端中文网页端、存档扩展名白名单、路径穿越防护、原子写入与 SHA-256 校验（含 `--self-test` 自测）。
- **双人手柄热插拔与确定性回滚联机骨架**：SDL2 桌面端升级支持双人手柄热插拔（1P/2P 独立映射）；新增 [`src/core/netplay.h`](src/core/netplay.h) / [`src/core/netplay.cpp`](src/core/netplay.cpp)（24 字节 CRC32 `InputPacket` 编解码与基于即时存档的 `RollbackSession` 回滚会话骨架）。
- **游戏库自动末帧封面与游玩时长统计**：Win64 与 SDL2 桌面端切出/退出游戏时自动保存 160×120 24bpp 封面缩略图（`.cover.bmp`）并累计每款游戏的真实游玩时长（自动持久化至 `library.json`）。

### 工程质量、验证闭环与 5 路跨平台 CI（新增 macOS）
- **历史遗留检查项清零**：修复 `--android-bridge-exam` 中 2 项遗留路径依赖（干净克隆下全部通过，**0 FAIL**）；新增可选外部 CPU 单步语料验证器 [`tools/cpu_singlestep_check.py`](tools/cpu_singlestep_check.py)（缺失外部语料时诚实报告 `SKIPPED`）。
- **安全与回归断言扩展至 138 项**：[`ycore-safety-test`](tools/safety_test.cpp) 覆盖 PSP VFPU/GE/多线程、NGP microDMA/块指令、VB 位串/CHR 镜像、PS1 XA-ADPCM/CD-DA/MDEC/DualShock、N64 Z-Buffer、`.yhdp` 材质包替换与损坏拒收、以及 `ynet::RollbackSession` 确定性回滚。
- **CI 升级为 5 路并发验证**（[`.github/workflows/ci.yml`](.github/workflows/ci.yml)）：新增 **`macOS · CMake + SDL2 Frontend, CTest & Report`** 流水线，并在 CI 中纳入 `lan_sync.py --self-test` 与 `cpu_singlestep_check.py`。

---

## [1.4.0] — 2027-01-02（多机种画质与帧率双优化 · 五机种硬件精度修复 · 存档原子保护 · 完整 SDL2 桌面端）

> 🌱 [下载 Windows x64 绿色版与 Android 通用正式版](https://github.com/OouHzj/Y-Emulator/releases/tag/v1.4.0) · [查看完整改动](https://github.com/OouHzj/Y-Emulator/compare/v1.3.2...v1.4.0)

### 五机种硬件级精度提升（面向《牧场物语》/《符文工房》等长线作品与同类商业游戏）
- **PS1**：新增标准 128 KiB 记忆卡协议（SIO0 `0x81` 读/写/GetID + `.mcr` 电池存档导入导出）；独立隔离 1 KiB Scratchpad (`0x1F800000–0x1F8003FF`) 防止覆盖主存低地址；修复 SPU `KOFF (0x18C)` 误触发 `NoteOn` 导致的持续挂音问题。
- **GB / GBC**：修复 CGB 精灵 VRAM Bank 1 寻址、BG-to-OAM 优先级位 (`attr bit7`)、OAM 下标优先规则与 DMG `LCDC.0=0` 清屏；将 CGB HDMA (`$FF51–$FF55`) 修正为逐 HBlank 传输 16 字节并支持中止；修复 MBC1 1MB+ ROM 切 bank 时丢失高两位与 Mode 0 映射；补全 MBC3 RTC 寄存器写入、Halt 暂停位、512 天溢出标志与越界保护；修复 APU 通道 1 负向扫频未写回频率寄存器的问题。
- **GBA**：将窗口裁切修正为标准 GBATEK 优先级（`WIN0 > WIN1 > OBJWIN > WINOUT`）、调整 OBJWIN 扫描顺序使其正确作用于 BG0–3、支持 `X1 > X2` / `Y1 > Y2` 窗口回绕；修正 2D 8bpp 精灵行步距与 Tile 1023 边界、过滤禁用 OBJ Mode 3；补全 `DISPSTAT` HBlank 标志、写入 `BG2X/BG3X` 即时锁存、限制 HBlank DMA 仅在 0..159 可见扫描线触发；修复 `SWI 0x13 HuffUnComp` 非根左子树偏移与 FLASH 单字节 `0xF0` 退出 ID 模式。
- **SNES / SFC**：修复 OAM 写/读掩码错误（消除 128 精灵被折叠到前 8 个的缺陷）与 `$2102/$2103` 字地址语义、精灵 9 位有符号 X / Y 环绕、按 OAM 下标优先顺序与多瓦片 16×16 网格回绕；实现 `$2132 COLDATA` 更新固定色（修复黄昏/夜晚/雨天色彩混合失效）；修正 Mode 1 `BGMODE.3` 优先级表（仅提升 BG3 高优先级瓦片）；修正 LoROM 头 SRAM 容量偏移（`+0x18`）与总线镜像；修复 HDMA 帧末终止清空 `$420C` 导致次帧失效与 `HdmaReset` 时机问题。
- **NDS**：修复卡带 AUX SPI (`0x1A0/0x1A2`) 清除 `hold (bit13)` 时提前释放片选导致最后一字节丢失与单字节命令卡滞的问题；修正 ST Flash `0xDB` 为 256 字节页擦除（不再误清整片存档）并补充 `0x60/0xC7` 整片擦除；完善 64 KiB EEPROM（2 字节地址）识别与换卡重置；实现 PMIC 5 字节内部寄存器读写；修复硬件 3D 纹理矩阵 Mode 1 平移缺少 `<< 4`、实现 Shadow Volume (`polyMode == 3`) 模板阴影与半透明同 PolyID 防自混、修正 W-Buffer 下 `equalDepth` 容差并补全 Rear-Plane Clear Image (`DISP3DCNT bit14` + `0x356`)。

### 全核心卡带电池存档与软复位保护
- **GBA / GB / NES / MD / PCE / WSC / PS1**：软复位统一保留电池存档内容，切换新卡带时彻底清空旧 SRAM 防止串档；将 NES/MD/PCE/WSC 原始 `fopen` 落盘统一升级为跨平台 UTF-8 原子写入与边界读取。
- **Win64 桌面端统一电池持久化**：自动加载、定时落盘、`F5` 手动写盘与退出安全落盘覆盖全部带电池核心（含 PS1 `.mcr`）。

### 跨平台桌面端体验升级
- **Linux / macOS 完整可玩 SDL2 桌面前端**（[`src/platform/sdl_main.cpp`](src/platform/sdl_main.cpp)）：接入 48 kHz `AudioDsp` + `AudioRing` 音频回调、NDS 双屏布局切换 (`F2`) 与鼠标触控映射、NDS HD 2.0 (`--hd-scale`/`--hd-dir`/`F3`)、吹麦 (`F6`) / 合盖 (`F9`)、`.zip/.7z/.cso/.chd/.m3u` 自动解包、电池存档自动读写、SDL2 手柄热插拔、多槽位即时存档 (`F5`/`F7`/`1–5`)、倒带 (`Backspace`)、快进 (`Tab`)、全屏 (`F11`) 与截图 (`F12`)。
- **Win64 桌面端体验增强**：新增原生文件/文件夹拖放（`WM_DROPFILES`，支持中文路径与压缩包自动识别）；扩展游戏库格式识别（补齐 PS1/N64/SMS/MSX/ZX/DOS）；新增 NDS 外设快捷键（按住 `Ctrl+M` 吹麦、`Ctrl+L` 合盖、`Ctrl+T` 切换系统实时时钟）；修复 CLI `--rom` 加载 `.zip/.7z/.m3u` 丢弃核心识别的问题。

### 存档原子可靠性与自动化验证补齐
- **Android 存档与备份原子化**：补全整机备份/恢复及快捷存档导出对逐游戏独立自动槽（`slot_auto_<gameKey>.sav/.png`）与 `.srm/.mcr` 电池存档的覆盖；统一即时存档、缩略图、ZIP 恢复与逐游戏配置为同目录临时文件 + `fd.sync()` + 原子替换；新增 `yeng::SaveResult` / `FlushBatteryFileEx` 并在 JNI 与 Java 层显式上报失败原因同时保留脏标志。
- **运行态自检保护与 NDS 双屏自动化回归**：`yeng::SelfCheck()` 在游戏运行期间切换为只读契约校验（不破坏活动核心）；升级 `ycore-cli`、`ci_report.py`、`check_nds_2d_sample.py` 与 `CTest` 覆盖 NDS 上下双屏哈希与按键响应验证。

### 多机种画质与帧率双优化（GBA / SFC / GBC / PS1 / NDS · 全平台显示管线）
- **GBA / SFC / GBC 核心提速与硬件 LCD 色彩校正**：
  - **SFC**：图层优先 8 像素瓦片跨度 PPU、32K 色彩查表、零除法总线与 SPC700/SDSP 热路径提速（`hmds-sfcdemo.bin` 600 帧实测 `0.824 → 0.441 ms`，`+86.8% FPS`）。
  - **GBA**：定时器内联与溢出直跳、瓦片跨度文本 BG + 稀疏跳行、非仿射 OBJ 专路径、零开销 32K `AGB-001` LCD 色彩校正查表；叠加 ARM/Thumb 优化后 `hmds-demo.gba` 600 帧实测 `2.107 → 1.504 ms`（`+40.0% FPS`）。
  - **GB / GBC**：零拷贝 `MapRomBank` 指针缓存、内联 `GbApu::TickFast`、事件对齐 HALT 跳步、瓦片跨度扫描线 PPU 与 32K `CGB-001` LCD 色彩校正查表（`hmds-gbtest.gb` 600 帧实测 `0.240 → 0.176 ms`，`+36.6% FPS`）。
- **PS1 真 2×（`640×480`）高清 3D 与核心提速**：新增独立文件静态 2× 内部 3D 光栅器与 2×2 盒式 SSAA 回落（保持精确 `2,775,704` B 即时存档契约），消除每像素 64 位整数除法，加入 32K 色彩查表、CLUT/纹理窗口外提、RAM 优先总线与 SPU 活跃声道预筛。
- **NDS 3D 画质/速度修复与 ARM/Thumb 通用提速**：修复 4×–6× NDS HD 下 3D 回退 1× 模糊与 2D 前景 UI 暗边问题，升级 3D 屏幕空间增量梯度、Top-Left 填充规则、6 面裁剪、调色板预解包与条件透明通道清零；重构 ARM/Thumb 解释器热/冷路径、无分支条件码/标志位计算与 NDS SPU 活跃声道掩码早退。
- **跨平台显示与着色器升级**：抽离 [`src/core/retro_hd.h`](src/core/retro_hd.h) 边缘自适应整数倍高清（2×–6×，带 1px 字体保护）与 64K 融合色彩查表；Win64 新增单屏原生比例高清直出、QPC 60 Hz 节拍与 `Ctrl+H / Ctrl+G / Ctrl+P` 热键；Android 升级 9-tap 3×3 xBR 着色器、分模式特化 Shader、Ping-Pong 双纹理、`clock_nanosleep` 精密节拍及显示选项 UI（LCD 校色 / PS1 2×）；Linux SDL2 新增高清/校色/整数缩放/PS1 2× 参数与 `SDL_LockTexture` 流式上传。

### 内存安全与 4 路自动化 CI
- [`CMakeLists.txt`](CMakeLists.txt) 新增 `-DYBUILD_SANITIZERS=ON`（AddressSanitizer + UndefinedBehaviorSanitizer）。
- [`ycore-safety-test`](tools/safety_test.cpp) 扩展至 **124 项**自动化断言，全面覆盖硬件精度、跨核电池隔离、原子存档状态码、PS1 真 2× / NDS 4×–6× 3D 透传与 `retro_hd.h` 算法契约。
- [`.github/workflows/ci.yml`](.github/workflows/ci.yml) 升级为 **4 路并发验证**：Linux CMake + 真 SDL2 编译、Linux ASan + UBSan 内存安全验证、Windows MinGW-w64 + 14 项无 ROM 自检 + NDS HD 校验、以及 Android 3-ABI NDK 构建与 APK 权限白名单校验。

---

## [1.3.2] — 2026-12-30（存档保护 · 倒带提速 · NDS HD 双屏合成优化）

> 🌱 [下载 Windows x64 绿色版与 Android 通用正式版](https://github.com/OouHzj/Y-Emulator/releases/tag/v1.3.2) · [查看完整改动](https://github.com/OouHzj/Y-Emulator/compare/v1.3.1...v1.3.2)

### 双端版本与升级
- **Windows x64** 和 **Android** 统一显示 `1.3.2`。Windows 可在 `hmds.exe` 的文件属性中查看版本，也可运行 `hmds.exe --version`。
- **Windows 便携启动**。修复 `--portable` 被误判为未知参数的问题。只指定 `--rewind` 或 `--portable` 时直接进入游戏库，无需准备默认卡带。
- **Android** 沿用包名 `ou.zz.hsh` 与原正式版签名，`versionCode` 从 `1911` 升至 `1912`。此前 v1.3.1 的应用信息中显示的 `1.1911` 是旧版本编号，升级时请直接覆盖安装。

### 卡带存档与即时存档
- **NDS 换卡不串档**。载入新游戏时重新初始化备份芯片，再读取该游戏的 `.sav`。修复大于 512 KiB 的存档经统一引擎导入时被截短的问题，最大支持 8 MiB。
- **SFC 软复位保留 SRAM**。修复读到同名 `.sav` 后，启动复位又把进度清空的问题。换卡时仍会重新初始化卡带内存。
- **GB / GBA 存档写回保护**。根据核心实际映射容量读写，保留原文件超出映射范围的尾部。修复 GB 的 MBC2 写入未标记存档变更的问题。
- **写完再替换**。卡带存档和桌面端即时存档先写入同目录的独立临时文件。写入、关闭或替换失败时，保留原文件。详见 [存档机制说明](docs/SAVE.md)。

### 倒带与 NDS HD 2.0
- **倒带记录随游戏和读档进度一起切换**。换游戏、成功读入即时存档后清空旧记录，读档失败时保留原来的倒带记录。连续倒带后从回退位置重新计帧。
- **减少整份快照复制**。桌面端和移动端共用倒带采样逻辑，生成的快照直接移入缓冲区。本机 NDS 样例单次快照耗时由 `2.201 ms` 降至 `0.868 ms`。
- **双屏高清合成共用同一套实现**。按倍率选择放大算法，4×–6× 只在需要混色的角落计算边缘像素。移动端纯 2D 路径同步跳过已被全不透明图块覆盖的底图区域。

### 音频诊断与回归验证
- 修复 PS1、CPS2、NeoGeo 的音频诊断持续等待缓冲区读空、无法结束的问题。静音样例仍会单独标记为 `SILENT`。
- [`ycore-safety-test`](tools/safety_test.cpp) 从 **23 项扩展至 73 项**。倒带自检改用仓库自带的 NDS 样例，干净克隆后即可运行。
- **本地对照**　1×–6× 共 120 组输入的 18,594,576 个输出像素逐字节一致。NDS 样例第 10 帧的即时存档也逐字节一致，新版可读回旧版存档。
- **验证范围**　17 个内置开源样例的屏幕哈希全部匹配，Win64 的 14 组无 ROM 自检和 6 项高清图集检查通过。Android 三种 ABI 的原生库编译通过，本轮未复测手机真机帧率与商业游戏兼容性。

---

## [1.3.1] — 2026-12（开源审查修复 · Linux 构建与可复现验证完善）

### 构建与跨平台修复
- **修复 Linux / CMake 构建失败**：重写 [`CMakeLists.txt`](CMakeLists.txt)，用显式源文件清单替代 `file(GLOB_RECURSE)`，补充 `src/core/md_m68k_cpu` 头文件路径、显式加入 `src/core/opm.c`（C11）并排除 `md_m68k_in.cpp` 等模板片段；补充完整 `CTest` 回归项。
- **启用真实 GitHub Actions 持续集成**：将 CI 与 GitHub Pages 工作流移入 `.github/workflows/`，在 `ubuntu-latest` 与 `windows-latest` 上自动执行干净克隆编译、CTest、安全测试与自动化验证报告生成。

### 许可证合规与诚实署名
- 新增 [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md)，完整如实署名并附带核心层集成的开源组件条款：
  - **Musashi v4.60**（MIT License，Karl Stenerud，用于 MD / CPS1 / CPS2 / NeoGeo 68000 CPU 模拟）
  - **MAME `m68kmmu.h`**（随 Musashi 附带的 PMMU 辅助实现）
  - **Nuked-OPM v1.0**（LGPL-2.1-or-later，Nuke.YKT，用于 CPS1 YM2151 FM 音频模拟）
  - **Berkeley SoftFloat Release 2b**（John R. Hauser，随 Musashi FPU 集成）
- 移除了 README、官网与文档中不准确的“零第三方核心依赖 / 全线自研”绝对化表述，并在发行版压缩包中随附 `LICENSE` 与 `THIRD_PARTY_NOTICES.md`。

### 安全边界修正与可复现测试报告
- 新增跨平台内存与边界安全测试目标 [`ycore-safety-test`](tools/safety_test.cpp)（23 项断言，已接入 CTest/CI），覆盖畸形/截断 ROM、损坏 ZIP/7z/CSO、ZIP 路径穿越隔离、损坏即时存档、截断 J2ME RMS 及真实 DOS `.COM` 沙箱拦截验证。
- 修正 [`SECURITY.md`](SECURITY.md)，如实说明 DOS 8086 沙箱采用 `dos/` 只读输入与 `dos_out/` 可写输出分离策略（非纯只读）。
- 新增干净克隆可复现自动测试报告脚本 [`tools/ci_report.py`](tools/ci_report.py)，明确区分 `PASS`、`FAIL`、`SKIPPED`（外部 CPU 语料 / 跨平台专属目标）与 `NOT-RUN`（实体移动端硬件 / 商业 ROM）。

### 文档整理
- 统一发行版包名（`Y-Emulator-v1.3.1-win64.zip`、`Y-Emulator-v1.3.1-android.apk`）与文档描述；
- 重写过时的 [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md)、[`docs/INSTALL.md`](docs/INSTALL.md)、[`docs/DEV_GUIDE.md`](docs/DEV_GUIDE.md)、[`docs/CORE_VERDICTS.md`](docs/CORE_VERDICTS.md) 与 [`docs/PLAN_NDS_HD_PILOT.md`](docs/PLAN_NDS_HD_PILOT.md)，修复全部失效链接并清理内部开发过程性记录。

---

## [1.3.0] — 2026-12（首个公开发布开源版本）

### NDS HD 2.0 外置高清渲染引擎
- 支持 NDS 双屏 1×–6×（单屏最高 `1536×1152`）显示层替换，支持 BG0–3（含 256 色扩展调色板）与 OAM 精灵识别、16,384 容量分页 `atlas.txt` 图集、ROM 指纹隔离与帧内写代数缓存。
- 落地纯 2D 零冗余合成优化（同行连续块批量 `memcpy` + 全不透明 2K 块跳过冗余底图放大），Win64 6× 合成 P95 降低 18.9%（`3.497 → 2.838 ms`），移除暂停瞬间的命中率提前清零。
- 显示层替换与原生 VRAM、ROM、即时存档完全解耦。

### Windows x64 现代桌面端
- 全新 Win32 + GDI+ 暗色翡翠青游戏库：支持原路径多选导入（含中文与空格路径）、实时搜索、平台筛选、收藏与标签、只读 2K 图集探测、游戏内半透明顶栏（实时倍率与命中率）与暂停菜单、XInput 手柄、倒带、即时存档与内置金手指引擎。

### Android 移动端
- 36 模块纯 Java 前端 + JNI + OpenGL ES 硬件着色器（Sharp Bilinear / CRT / LCD / Vibrant）+ AAudio 低延迟音频、分机种虚拟手柄、自由双屏拖拽、零权限合成吹麦、离线金手指库、内存搜索与 2K 图集开局自动加载。
- 在 vivo V2199A (ARM64, 60 Hz) 上使用 3,802 块 2K 测试图集实测：2×/3×/4× 达 59.9–60.0 FPS，6× 达 59.0 FPS。
