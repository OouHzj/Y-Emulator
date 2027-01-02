// ============================================================================
// gb_sound.h —— ★ 第 85 轮：GB/GBC APU（四通道 + 帧序列器）
// 规格出处：tools/ref/pandocs.txt「Sound Controller」章（勿凭记忆写数字）
//   NR10 扫频 / NR11-12 占空比+包络 / NR13-14 频率+触发+长度使能
//   NR30 波形开关 / NR31 长度 / NR32 音量档 / NR33-34 频率+触发
//   NR41-43 噪声 / NR50 左右使能+音量 / NR51 声像 / NR52 电源+通道激活位
//   帧序列器 = 512 Hz（每 8192 T 一步 0-7）：长度 256Hz（步 0,2,4,6）、包络 64Hz（步 7）、扫频 128Hz（步 2,6）
//   通道激活位（NR52 bit1-4）= 长度/触发语义的硬证据（触发置位、长度到 0 清除）
//   频率定时器 = (2048 - freq) * 4 T/步（方波/波形）；噪声 = 分频移位
//   ★ 未取证不写断言：噪声 LFSR 抽头序列精确相位、DAC 偏置/模拟量标度（本核心约定 ×2048 满幅）
// ============================================================================
#pragma once
#include "../common.h"

struct GbSq {                  // 方波通道 1/2
    u8  duty = 0;              // NR11/NR21 bit6-7
    u16 freq = 0;              // 11 位
    u8  dutyPos = 0;
    u16 timer = 0;             // 频率定时器（T 周期）
    bool on = false;
    u16 lenCtr = 0;            // 64Hz 递减
    bool lenEn = false;
    u8  envStart = 0, envVol = 0, envSweep = 0;   // 包络：初值/当前/步周期
    bool envInc = false;
    u8  envTimer = 0;
    u8  sweepShift = 0, sweepTime = 0;            // 仅通道 1
    bool sweepInc = false, sweepOn = false;
    u8  sweepTimer = 0;
    u16 sweepShadow = 0;
    bool sweepNegCalc = false;
};

struct GbWave {                // 波形通道 3
    bool on = false;
    bool dac = false;
    u16 freq = 0;
    u16 timer = 0;
    u8  pos = 0;               // 0-31
    u8  volShift = 0;          // NR32 bits5-6：0=静音 1=100% 2=50% 3=25%
    u16 lenCtr = 0;
    bool lenEn = false;
};

struct GbNoise {               // 噪声通道 4
    bool on = false;
    u32 timer = 0;             // R1790: u16→u32，防止 shift>=6 时 16*kDiv<<shift 截断归零
    u8  shift = 0;             // NR43 bits4-7
    bool width7 = false;       // bit3：0=15 位 1=7 位
    u8  div = 0;               // bits0-2
    u16 lfsr = 0x7FFF;
    u8  envVol = 0, envStart = 0, envSweep = 0;
    bool envInc = false;
    u8  envTimer = 0;
    u16 lenCtr = 0;
    bool lenEn = false;
};

class GB;
class GbApu {
public:
    GbSq sq[2];
    GbWave wave;
    GbNoise noise;
    u8  nr50 = 0x77, nr51 = 0xF3;
    bool apuOn = false;                 // NR52 bit7
    u8  seqStep = 0;                    // 帧序列器步 0-7
    u16 seqTimer = 0;                   // 8192 T 计数
    // 输出环（与 NDS/GBA SPU 同形状：立体声 16 位）
    static const int kOutN = 8192;
    u8  waveRam[16];                // 波形 RAM（0xFF30-0xFF3F，16 字节 = 32 nibble）
    short out[kOutN * 2];
    volatile int outW = 0;
    u64  outReadTotal = 0;          // ★ 累计读数（outR 环绕判空会在恰好整圈时丢 64K 样本——实测 65835%8192=299）
    u64 samplesOut = 0;
    u32 cycAcc = 0;                 // 产样分频累加（64T/样本 ≈ 65536Hz，本核心约定）
    u8  waveRamSlot = 0;            // 波形 RAM 当前 nibble 缓存（Tick 里从宿主 VRAM 外区读）
    static const int kAmp = 2048;   // 本核心约定：单通道满幅（绝对标度未取证）

    void Reset();
    void Tick(GB& g, u32 t);            // 每条指令后推进（频率定时器 + 帧序列器 + 产样）
    inline void TickFast(GB& g, u32 t) {
        if (__builtin_expect(cycAcc + t < 64u && seqTimer + t < 8192u &&
                             (!sq[0].on || sq[0].timer >= t) &&
                             (!sq[1].on || sq[1].timer >= t) &&
                             (!wave.on  || wave.timer  >= t) &&
                             (!noise.on || noise.timer >= t), 1)) {
            cycAcc += t;
            seqTimer = (u16)(seqTimer + t);
            if (sq[0].on) sq[0].timer = (u16)(sq[0].timer - t);
            if (sq[1].on) sq[1].timer = (u16)(sq[1].timer - t);
            if (wave.on)  wave.timer  = (u16)(wave.timer  - t);
            if (noise.on) noise.timer -= t;
            return;
        }
        Tick(g, t);
    }
    u8  IoRd(u8 off);
    void IoWr(GB& g, u8 off, u8 v);
    int  PopOut(int max, short* dst);
    bool Handles(u8 off) const { return off >= 0x10 && off <= 0x3F; }
    void MixSample();                   // ★ R1395：提到 public（考卷直接产样验证声道分配）
    // ★ R1399：考卷读**真实**占空比表（原来考卷读 main.cpp 里的副本 ⇒ 反向验证不会红）
    static u8 DutyPat(int d, int i);
private:
    void StepFrame();                   // 帧序列器一步
    void ClockLen();                    // 256Hz
    void ClockEnv();                    // 64Hz
    void ClockSweep();                  // 128Hz
    int  ChSample(const GbSq& s) const;
};
