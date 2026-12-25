# 模拟核心状态与验证边界 · Core Status & Verification Boundaries

> **口径说明**：本文如实记录各核心当前的工程定位、源码来源（自研 vs. 集成开源组件）以及**干净克隆可复现验证范围**。
> **重要提醒**：在仓库自带的极简开源测试夹具（`samples/`、`gba/`）上能够启动并产出确定性画面，**不等于**对商业游戏具备广泛兼容性。商业游戏的真实兼容程度因卡带映射器、特殊芯片、时序精度与未实现外设而异。

---

## 一、核心分层与来源总览

| 核心 ID | 平台名称 | 当前定位 | 第三方核心组件 | 干净克隆可复现验证 | 已知限制简述 |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `nds` | Nintendo DS | 主力开发 | 无（自研） | `samples/nds-2d.nds` 确定性哈希 + `nds_hd_check.py` (6 项) | 软光栅 3D 为功能子集；部分依赖精确时序/Wi-Fi/特殊外设的商业游戏未完整支持 |
| `gba` | Game Boy Advance | 主力开发 | 无（自研） | `gba/hmds-demo.gba` 确定性哈希 | HLE BIOS 与部分冷门混合/DMA 边界仍可能与真机存在差异 |
| `gb` | Game Boy / GBC | 可玩验证 | 无（自研） | `gba/hmds-gbtest.gb` 确定性哈希 | 覆盖 MBC1/3/5 与主流寄存器；极依赖周期精确 PPU 技巧的游戏未全面覆盖 |
| `nes` | NES / Famicom | 可玩验证 | 无（自研） | `gba/hmds-nesdemo.nes` 确定性哈希 | 支持 Mapper 0/1/2/3/4 (MMC3)，冷门 Mapper 未覆盖 |
| `sfc` | SNES / Super Famicom | 进阶验证 | 无（自研） | `gba/hmds-sfcdemo.bin` + `--selfcheck` (PPU/HDMA/IRQ/SPC700) | 外部 65816/SPC700 大语料需自行下载复跑；SA-1 / SuperFX 等卡带协处理器未实现 |
| `md` | Mega Drive / Genesis | 可玩验证 | **Musashi v4.60** (MIT, 68000 CPU) + **SoftFloat 2b** | `gba/hmds-mddemo.bin` 60 帧确定性哈希 | VDP/FM/PSG 覆盖常见模式，极冷门中扫线/DMA 边界待完善 |
| `psx` | PlayStation (PS1) | 功能验证 | 无（自研） | 内置硬件单元断言（不含商业 ISO） | 未覆盖全部光盘多轨/MDEC/复杂 3D 商业游戏 |
| `pce` | PC Engine / TG-16 | 基础验证 | 无（自研） | `gba/hmds-pcedemo.bin` 确定性哈希 | 仅覆盖常见 HuCard，不支持 CD-ROM² |
| `wsc` | WonderSwan / Color | 基础验证 | 无（自研） | `gba/hmds-wscdemo.wsc` 确定性哈希 | 仅基础卡带与 SRAM/波形音频路径 |
| `sms` | Sega Master System | 基础验证 | 无（自研） | `gba/hmds-sms-draw.sms` 确定性哈希 | 仅 Mode 4 与基础 PSG |
| `cps1` | Capcom CPS1 | 演示/基础验证 | **Musashi v4.60** (MIT) + **Nuked-OPM v1.0** (LGPL-2.1+, YM2151) | `samples/cps1-demo.bin` 确定性哈希 | 仅验证基础 68K+Z80+卷轴与 YM2151/OKI 音频链路 |
| `cps2` | Capcom CPS2 | 演示/实验级 | **Musashi v4.60** (MIT) | `samples/cps2-demo.bin` 确定性哈希 | 仅演示与 QSound 基础路径，不包含解密密钥 |
| `neogeo` | SNK NeoGeo | 演示/实验级 | **Musashi v4.60** (MIT) | `samples/neogeo-demo.p1` 确定性哈希 | 仅基础 68K + YM2610 演示路径，不含官方 BIOS |
| `ss` | Sega Saturn | 实验级 | 无（自研） | `samples/ss-demo.bin` 确定性哈希 | 仅 SH-2 / SCU DMA / VDP2 演示验证，不承诺商业游戏 |
| `n64` | Nintendo 64 | 实验级 | 无（自研） | `gba/hmds-n64demo.n64` + `--selfcheck` (41 条 MIPS III 断言) | 仅 CPU 解释器与基础帧缓冲/RDP 演示，不承诺商业卡带 |
| `msx` | MSX1 | 基础验证 | 无（自研） | `gba/hmds-msx-gfx.msx` 确定性哈希 | 仅基础 TMS9918 + PSG 路径 |
| `zx` | ZX Spectrum 128K | 基础验证 | 无（自研） | `gba/hmds-zx-mc.rom` 确定性哈希 | 支持 TAP/SNA/Z80 与基础 AY/Beeper |
| `dos` | DOS (8086) | 实验级 | 无（自研） | `gba/hmds-dosdemo.com` + `--selfcheck` (111 条) + `ycore-safety-test` | 仅 16 位实模式 `.COM`/`.EXE(MZ)` 与沙箱化 `INT 21h`，不支持保护模式/DOS4GW |
| `j2me` | J2ME (JVM / MIDP) | 实验级 | 无（自研） | `--selfcheck` (Class/JAR/JVM/RMS 共 124 条断言) | 仅基础字节码与 RMS 子集，不承诺复杂商业 JAR 游戏 |

---

## 二、如何自行复现全部公开测试

在任意干净克隆的仓库中运行以下命令，即可得到当前版本的完整测试报告（含每项的 `PASS / FAIL / SKIPPED / NOT-RUN` 状态）：

```bash
cmake -S . -B build-cli -DCMAKE_BUILD_TYPE=Release
cmake --build build-cli --parallel
ctest --test-dir build-cli --output-on-failure
python3 tools/ci_report.py --cmake-dir build-cli --out TEST_REPORT.md
```

在 Windows 上编译 `hmds.exe` 后，`tools/ci_report.py` 会自动额外执行 `hmds.exe --selfcheck`（14 项无 ROM 自检，688 条断言）和 `tools/nds_hd_check.py`（6 项 NDS HD 2.0 像素与图集容错验证）。

---

## 三、外部语料与硬件实测说明

以下项目**未包含在仓库中**，因此在公开 CI 自动报告中明确标注为 `SKIPPED` 或 `NOT-RUN`：
1. **外部 CPU 向量语料**（如 TomHarte ProcessorTests 65816 与 SPC700 语料）：因体积极大且属于独立第三方测试集，需开发者自行下载后本地调用对应命令复验；
2. **Android 真机帧时与功耗采样**：需要实体 ARM64 手机与 ADB 环境；
3. **商业游戏兼容性与双盲存档校验**：因版权限制，仓库不附带任何商业游戏 ROM。
