# SFC（SNES / Super Famicom）核心

第 106 轮新增的多机种第八核（`src/core/sfc.h` / `src/core/sfc.cpp`）。规格出处：`tools/ref/fullsnes.txt`（nocash 1.28MB）。

## 覆盖

| 模块 | 本轮实现 |
|---|---|
| CPU | 65816 **全 256 操作码**：8/16 位 A/X/Y、直接页/绝对/长/间接/栈相对/块搬移寻址，REP/SEP/XCE、BCD 加减、BRK/COP/IRQ/NMI/WAI/STP |
| 总线 | 24 位；LoROM（00-3F/80-BF:8000-FFFF）、HiROM（40-7D/C0-FF）、WRAM 128K、SRAM（70-7D / 30-3F:6000-7FFF） |
| PPU | VRAM 64KB（32K 字）、CGRAM 256 色、OAM 544B；BG 模式 0-6 + Mode 7 仿射；4/16/256 色瓦片、32/64 瓦片图、XY 翻转、逐图块优先级；精灵 128 个、8-64 像素尺寸、主屏 TM、亮度；**逐扫描线渲染** |
| DMA | 8 通道 GDMA（模式 0-7、A→B / B→A、地址步进）；HDMA 直接表（逐行改寄存器） |
| 手柄 | `$4218` 自动读（`$4200` bit0）+ `$4016` 手动串读 |
| 其他 | 乘法/除法寄存器、NMI（VBlank）、V-IRQ 简化触发 |

## 未覆盖（后续轮次）

- SPC700 CPU + DSP 音频（R107 计划）。
- 色彩运算（CGADSUB/COLDATA）、窗口、马赛克、副屏/512 像素高分辨率、隔行。
- HDMA 间接表、精确 H/V IRQ 时序、S-DD1/SA-1/SPC7110 等增强芯片。

## 考卷

```bash
python tools/sfcexam.py --out gba/hmds-sfc.bin        # 64KB LoROM 考卷（含独立模型期望值）
python tools/sfcexam.py --expect-out gba/hmds-sfc.expect
./build/hmds.exe --sfc-exam
```

- CPU/总线：ROM 程序把结果写入 `$7E:1000` 邮箱（tag4 + u32），与 `.expect` 逐项对拍。
- PPU/DMA/手柄/NMI：harness 直接注入场景，检查 `fbSfc` 像素、CGRAM/VRAM/OAM、手柄寄存器与 NMI 计数。
- 窗口/外壳经 `IEmulatorCore` 路由 `.sfc` / `.smc`（256×224 单屏，R106 静音）。

## ★ 第 107 轮：逐指令**外部**对拍（他证，不是自证）

上面的 `--sfc-exam` 的期望值全部由 `tools/sfcexam.py` 自己算 —— 与实现共享同一套假设，
左右同错时仍然全绿（项目记忆 §4 第一条陷阱）。R107 补了**第三方**基准：

```bash
python tools/fetch_tests.py --wave 1 --modes e   # 取 SingleStepTests/65816（git 稀疏克隆，逐文件重试）
./build/hmds.exe --sfc-cputest tools/testroms/sst-sparse/v1            # 全量
./build/hmds.exe --sfc-cputest tools/testroms/sst-sparse/v1/69.e.json  # 单操作码
./build/hmds.exe --sfc-cputest <file> --sfc-cputest-limit 200          # 只跑前 N 条
```

判定口径：执行**一条**指令后比对 `A/X/Y/S/P/D/DBR/PBR/PC/E` 与内存（`final.ram` 全项 +
"我方写过的地址"反向核对）；**不比对 cycles**（本核周期是估算值，见 R106 报告"已知限制"）。

### 外部基准逮到的口径（都能当规格用）

| 项 | 真规则 | 反例 |
|---|---|---|
| 仿真模式 S | E=1 时 **S 高字节恒 $01**（不碰栈也要规范化） | `s=0xF207` → `0x0107` |
| 十进制 V（ADC/SBC） | **最高半字节的 4 位有符号溢出**，低半字节的十进制进位参与其加法 | `0xD4+0xA3` → V=1；`0xDA+0xA1` → V=0 |
| `dp,X` / `dp,Y` / `(dp,X)` | **条件回绕**：D 低字节==0 才按 8 位回绕，否则进位进 D 高字节 | D=0xC700,dp=0xEA,X=0xB2 → 0xC79C；D=0x5F0E → 0x60EA |
| `abs,X` / `abs,Y` | 进位**进到 bank**（24 位加），不在 bank 内回绕 | 0x7C0000+0xFFA9+0x93 = 0x7D003C |
| `(dp)` / `(dp),Y` / `(sr,S),Y` | 有效地址落在**数据 bank（DBR）**，指针仍在 bank 0 读 | DBR=0xE3 时读 `0xE3:0x8FB9` |

当前状态：**12 个操作码 × 1 万条 = 12 万条全绿**（ADC/SBC + LDA 的十种寻址）。
语料仍在按 `tools/fetch_tests.py` 的 WAVE1 清单补齐（覆盖操作族 × 寻址模式的其余组合与原生模式）。

## 四口径（R1665 补记）

| 口径 | 状态 | 依据 |
|---|---|---|
| **能启动** | ✅ | `hmds.exe --sfc-exam` 可执行并返回 0 |
| **有考卷** | ✅ | `--sfc-exam` **43 条**，0 失败 |
| **有样例** | ✅ | `gba/hmds-sfcdemo.bin`，`nonUniform=50176` |
| **有文档** | ✅ | 本文件 |

> 本小节由 R1665 的文档复核补写：此前本文件没有「四口径」小节，
> 判定表虽然给了 4/4，但文档本身读不出这四项。
