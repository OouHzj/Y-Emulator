# 音频实现状态（R1781 复核，与 `tools/probe_matrix.py` 实算一致）

> 本表与 `tools/probe_matrix.py` 的 `audio_impl_cores()` 及 `tools/regress.py` 实测考卷保持同步：
> 「音频实现」对应真实运行的音频核心/输出环；「响度考卷」对应 `EXAMS` 中已注册的 `--<核>-loudness-exam`（SFC 对应 `--sfc-sdsp-*` 111 条）。

| 核 | 音频实现 | 响度考卷 | 说明 |
|---|---|---|---|
| nds | 有 | 有 | `--nds-loudness-exam` + `--nds-spu-exam`（50 条） |
| gba | 有 | 有 | 实现：`GbaSound`（`gba_sound.cpp`，含 Sound2 IO/Wave RAM/FIFO A&B 32 位）；`--gba-loudness-exam` + `--gba-audio-exam`（38 条） |
| gb | 有 | 有 | 实现：`GbApu`（`gb_sound.cpp`）；`--gb-loudness-exam` |
| nes | 有 | 有 | `--nes-loudness-exam` + `--nes-dmc-exam` |
| md | 有 | 有 | `--md-loudness-exam`（18 条，含 YM2612 DAC 混音/声像与 `EG_RELEASE` 尾音）+ YM2612/PSG 考卷 |
| pce | 有 | 有 | `--pce-loudness-exam` + ADPCM/PSG 考卷 |
| wsc | 有 | 有 | `--wsc-loudness-exam` + `--wsc-snd-full-exam` |
| sfc | **有** | **是**（`--sfc-sdsp-*` 九个考卷共 **111** 条） | 唯一音频实现 = `sdsp.h`/`SDSP`（R109 接线）。平行实现 `SfcDsp` 已于 R1445 **删除**（断言先行移植，见 `tools/impl_registry.txt`） |
| n64 | 有 | 有 | `--n64-loudness-exam`（13 条）+ `--n64-audio-exam`（11 条） |
| ss | 有 | 有 | `--ss-loudness-exam`（10 条），SCSP 最小通路 |
| cps1 | 有 | 有 | `--cps1-loudness-exam`（8 条）+ OKI6295 / YM2151 |
| cps2 | 有 | 有 | QSound 16 通道立体声 ADPCM；`--cps2-loudness-exam`（12 条）+ `--cps2-qsound-exam`（7 条） |
| neogeo | 有 | 有 | YM2610 4ch 立体声 FM（含自反馈/4 通道独立声像）+ ADPCM-A/B；`--neogeo-loudness-exam`（12 条） |
| msx | 有 | 不适用 | PSG 输出（`--msx-audio`） |
| zx | 有 | 不适用 | Beeper 输出（`--zx-audio`） |
| dos | 有 | 不适用 | PC Speaker（`--dos-spk-exam` 8 条） |
| java | 无 | 不适用 | J2ME 运行环境，无独立硬件音源 |
| psx | 有 | 有 | `--psx-loudness-exam` + SPU 考卷 |

## 结论（R1816 复核）

1. **硬件音频核响度基线 100% 闭环**：全部 14 个独立硬件音频核（`nds/gba/gb/nes/md/pce/wsc/sfc/n64/ss/cps1/cps2/neogeo/psx`）均已具备实跑音频输出与响度/DSP 基线考卷，缺口为 **0**。
2. **跨平台统一音频后处理管线**：R1809 新增 `AudioDsp`（`src/core/audio_dsp.h/.cpp`，含无锁 `AudioRing`、48 kHz 有状态线性重采样、一阶高通 DC 阻断、软限幅器、±0.5% DRC 动态时钟微调与欠载淡出），已接入 Android 原生 AAudio 低延迟后端（`android_src/jni/aaudio_out.cpp`）并通过 `--android-audio-exam` 32 条红绿双验。
3. **非独立音频硬件/简易音源核**：`msx`/`zx`/`dos` 已有 `--*-audio`/`--dos-spk-exam` 覆盖；`java` 无独立音频硬件。
4. 覆盖矩阵总缺口（含死寄存器/跨核配对维度）：**18**（基线 18，见 `python tools/probe_matrix.py`）。

## 为什么要把「缺考卷」与「缺实现」分开

「缺考卷」是一轮能补的事；「缺实现」是多轮硬件建模工作。把两者分开统计，才能在 W2 阶段精准投入到 `neogeo` YM2610 与 `cps2` QSound 输出环上。
