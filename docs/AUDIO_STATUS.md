# 音频子系统说明 · Audio Architecture & Status

本文档汇总 Y-Emulator 音频输出管线与各模拟核心的音频实现范围。

---

## 一、统一跨平台音频后处理管线 (`AudioDsp`)

所有核心产生的 PCM 样本经 `src/core/audio_dsp.{h,cpp}` 统一后处理后送往平台后端：
- **无锁环形缓冲（`AudioRing`）**：解耦模拟主线程与音频回调线程；
- **48 kHz 有状态线性重采样**：统一不同主机原生采样率（32,768 Hz / 44,100 Hz / 48,000 Hz）；
- **一阶高通 DC 阻断 + 软限幅器**：消除直流偏置与多通道爆音削波；
- **动态时钟微调（±0.5% DRC）与欠载淡出**：平滑帧率轻微抖动，避免卡顿爆鸣；
- **平台输出后端**：Windows 使用原生 `waveOut`，Android 使用低延迟原生 **AAudio**（`android_src/jni/aaudio_out.cpp`）。

---

## 二、各核心音频实现清单

| 核心 | 音频实现模块 | 实现来源 | 说明 |
| :--- | :--- | :--- | :--- |
| **NDS** | 16 通道 SPU（PCM8 / PCM16 / IMA-ADPCM / PSG / 噪声） | 自研 | 含独立 SPU 单元验证 |
| **GBA** | `GbaSound`（`src/core/gba_sound.cpp`） | 自研 | DirectSound FIFO A/B 32 位立体声 + 4 通道 PSG |
| **GB / GBC** | `GbApu`（`src/core/gb_sound.cpp`） | 自研 | 4 通道脉冲/波形/噪声 |
| **NES** | APU 5 通道（含 DMC） | 自研 | 独立音频与 DMC 断言 |
| **SNES / SFC** | `SPC700` + `SDSP`（`src/core/spc700.cpp`, `src/core/sdsp.cpp`） | 自研 | 8 通道 BRR 采样、包络、高斯插值与回声 |
| **MD** | YM2612 FM + SN76489 PSG（`src/core/md_snd.cpp`） | 自研 | 含 DAC 混音、声像与包络释放路径 |
| **PS1** | SPU 24 通道 ADPCM + 混响（`src/core/psx_spu.cpp`） | 自研 | 含 ADPCM 解码与混响单元验证 |
| **PCE** | 6 通道波形音源 + ADPCM | 自研 | 基础波形合成与音量控制 |
| **WSC** | 4 通道波形 / 扫频 / 语音 / 噪声 | 自研 | 完整寄存器读写与混音 |
| **CPS1** | YM2151 FM + OKI6295 ADPCM | **Nuked-OPM v1.0** (`src/core/opm.c`, LGPL-2.1+) + 自研 OKI 适配 | 详见 [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) |
| **CPS2** | QSound 16 通道立体声 ADPCM | 自研 | 基础混音与声像路径 |
| **NeoGeo** | YM2610 4 通道 FM + ADPCM-A/B | 自研 | 基础 FM 与 ADPCM 通道 |
| **SS** | SCSP 最小音频通路 | 自研 | 实验级演示音频输出 |
| **N64** | 基础 AI/PCM 演示音频 | 自研 | 实验级演示音频输出 |
| **SMS / MSX / ZX / DOS** | SN76489 / AY-3-8910 / Beeper / PIT 通道 2 PC Speaker | 自研 | 简易硬件音源输出 |
| **J2ME** | 无独立硬件音源 | — | 仅 JVM / MIDP 运行环境 |
