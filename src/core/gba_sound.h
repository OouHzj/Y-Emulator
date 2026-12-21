// ============================================================================
// GBA 音频核（第 78 轮）
//
// 取证边界（别当"全部有出处"）：
//   ★ 有原文依据（本机 /tmp/gbatek.txt，已誊进 docs/GBA.md §3.10）：
//     - 0A0h/0A4h FIFO_A/FIFO_B：32 位写 = Data0..Data3，**Data0 在最低字节且最先重放**；
//       FIFO 容量 8×32bit = 32 字节；样本是**有符号 8 位**（-128..+127）。
//     - 消费时机："定时器溢出 ⇒ 从 FIFO 取 8 位给声音电路；若 FIFO 只剩 4×32bit(16B) ⇒ 发 DMA 请求，
//       每次 DMA 收 4×32bit(16B)"。定时器选择 = SOUNDCNT_H bit10(A)/bit14(B)（0=Timer0,1=Timer1）。
//     - SOUNDCNT_H(082h)：0-1 Sound1-4 音量(0=25%,1=50%,2=100%,3 禁用)｜2=A 音量(0=50%,1=100%)｜3=B 音量｜
//       8/9=A 右/左｜10=A 定时器｜11=A 复位｜12/13=B 右/左｜14=B 定时器｜15=B 复位。
//     - SOUNDCNT_L(080h)：0-2 右主音量、4-6 左主音量（**只管 Sound1-4**）、8-11 右使能、12-15 左使能。
//     - SOUNDCNT_X(084h)：bit0-3 放音标志（启动自动置位、长度到期自动清零；**包络结束不清**）、
//       bit7 总开关，**清零期间其他声音寄存器不可访问**。
//     - 频率：脉冲 `131072/(2048-n) Hz`；噪声 `524288/r/2^(s+1) Hz`（r=0 按 0.5）；
//       占空比 0=12.5% 1=25% 2=50% 3=75%；包络步进 `n/64 s`、扫频 `7.8 ms` ⇒ 时基 512 Hz；
//       扫频 `X(t) = X(t-1) ± X(t-1)/2^n`；长度 ch1/2/4 `(64-n)/256 s`、ch3 `(256-n)/256 s`。
//   ★ **未取证 ⇒ 不写断言**（实现了但不证明，登记在 docs/GBA.md §九）：
//     - 噪声 LFSR 的反馈抽头；波形 RAM 的地址与**半字节先后**；
//     - 混音到最终输出的**幅度标度**与 SOUNDBIAS 的 10 位映射。
//       ⇒ 下面的 kHwUnit/kFifoFull/kFifoHalf 与 SOUNDBIAS 处理都是**本核心约定**，不是硬件规格。
//
// 时钟口径：CPU = 16.777216 MHz ⇒ 32768 Hz 输出时**每样本正好 512 周期**；
//          声音时基 = CPU/8 = 2.097152 MHz ⇒ 脉冲周期 = (2048-n)×16 声音拍 = (2048-n)×128 CPU 周期。
//          ★ 高于约 16 kHz 的脉冲会被 32768 Hz 采样混叠（本核心的采样率决定，非硬件行为）。
// ============================================================================
#pragma once
#include "../common.h"

class GBA;

// ---- DMA Sound FIFO（A / B）----
struct GbaFifo {
    u8  data[32] = {};
    int rd = 0, wr = 0, cnt = 0;
    s8  cur = 0;
    bool Push(u32 w, int nbytes);       // Data0 在最低字节、最先重放；剩余空间不足则整次丢弃
    s8  Pop();                          // 空 ⇒ 返回上一次的采样值
    void Reset() { rd = wr = cnt = 0; cur = 0; }
    bool NeedDma() const { return cnt <= 16; }          // GBATEK：只剩 4×32bit 时请求 DMA
};

// ---- 一个硬件通道（ch1 脉冲+扫频 / ch2 脉冲 / ch3 波形 / ch4 噪声）----
struct GbaChan {
    u16 r0 = 0, r1 = 0, r2 = 0;         // ch1: sweep/duty-len-env/freq；ch2: duty-len-env/freq/0；
                                        // ch3: ctrl/len-vol/freq；ch4: len-env/freq/0
    u32 phase = 0;                      // 周期内已走过的 CPU 周期
    u32 period = 0;                     // 一个完整周期的 CPU 周期（0 = 不发声）
    u32 dutyCycles = 0;                 // 高电平占用的 CPU 周期
    bool high = false;
    int  vol = 0;                       // 包络当前音量 0-15
    u32 envAcc = 0, swpAcc = 0, lenAcc = 0;   // 512 Hz 时基累加（CPU 周期）
    u8   envPeriod = 0;                 // 0 = 无包络（音量固定在初始值）
    bool lenEnable = false;
    int  lenLeft = 0;                   // 剩余 512Hz 拍数
    bool running = false;
    u32 swpShadow = 0;                  // 扫频影子频率（GB 行为：触发时锁存）
};

class GbaSound {
public:
    static const int kOutRate = 32768;
    static const int kOutCap  = 32768 * 2;
    static const u32 kCyclesPerSample = 512;            // 16.777216 MHz / 32768
    static const u32 kTickCycles      = 32768;          // 512 Hz 时基 = 16.777216 MHz / 512

    short out[kOutCap * 2] = {};
    int  outWr = 0, outRd = 0;
    u64  samplesOut = 0, fifoPopA = 0, fifoPopB = 0, dmaReqA = 0, dmaReqB = 0;
    u32  sampleAcc = 0;
    u32  tickDiv = 0;                                   // R1789: 512Hz 分频计数（原为函数内 static，Reset/读档会串态）

    u16 sndcntL = 0, sndcntH = 0, sndcntX = 0, soundBias = 0x0200;
    GbaChan ch1, ch2, ch3, ch4;
    GbaFifo fifoA, fifoB;
    bool fifoAOn = false, fifoBOn = false;              // 被定时器消费过才算"启用中"
    u32 lfsr = 0x7FFF;
    u32 c3Pos = 0;
    u8  waveRam[64] = {};

    void Reset();
    void Tick(GBA& g, u32 cycles);                      // 推进时基并产生输出样本
    void OnTimerOverflow(GBA& g, int t);                // 定时器溢出 ⇒ 消费 FIFO / 请求 DMA
    u32  IoRead(u32 off) const;
    void IoWrite(GBA& g, u32 off, u32 v);               // 只按 16 位粒度调用（32 位由 GBA 侧拆成两次）
    bool Handles(u32 off) const { return (off >= 0x060 && off <= 0x08A) || (off >= 0x090 && off <= 0x0A6); }
    int  OutAvail() const { int n = outWr - outRd; return n < 0 ? n + kOutCap : n; }
    int  PopOut(int n, short* dst);
    bool MasterOn() const { return (sndcntX & 0x80) != 0; }

    // ---- R1354：考卷钩子（LoadPulse / StepTick 是私有的）----
    void TestLoadPulse(GBA& g, GbaChan& c, bool isCh1) { LoadPulse(g, c, isCh1); }
    void TestStepTick(GbaChan& c, int which) { StepTick(c, which); }
    void TestEmit(GBA& g) { Emit(g); }   // ★ R1396：考卷直接产样（验证声道分配）

private:
    void LoadPulse(GBA& g, GbaChan& c, bool isCh1);
    void LoadNoise(GbaChan& c);
    void LoadWave(GbaChan& c);
    void StepTick(GbaChan& c, int which);               // 512 Hz：包络 / 扫频 / 长度
    void Emit(GBA& g);
    int  Ch3Sample() const;
};
