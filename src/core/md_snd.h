// ============================================================================
// md_snd.h —— ★ 第 95 轮：MD 音源（PSG SN76489 行为级 + YM2612 寄存器精确/音色简化）
//
// PSG（SN76489，Sega 手册语义）：
//   · 写入口 = 单字节：bit7=1 为 latch（bit6-5=通道、bit4=类型(0=频率/1=衰减)、bit3-0=低 4 位数据）；
//     bit7=0 为数据续写（6 位，与 latch 的低 4 位拼 10 位频率 / 或直接 4 位衰减）。
//   · 音调控率 = clk/(32*N)（N=10 位频率值，0 视作 0=静音约定）；噪声率 = clk/(16*M)，
//     M ∈ {16,32,64} 或「跟 ch2 频率」（bit1-0=0..2 固定 / 3=ch2）；bit2 = 白噪声/周期噪声。
//   · 衰减 4 位：0=最响、15=静音（2dB 档，用 16 级线性近似表）。
// YM2612（简化）：寄存器文件全收（0x20-0xFF × 2 part）；音色 = 每活动通道一个三角波，
//   频率 = fnum × 2^(block-7) 比例、幅度取 TL（0x40+槽）反向、key-on 由 0x28 位驱动。
//   ★ 寄存器行为精确（供考卷回读），音色为可听级近似——完整 FM 包络/调制登记 R96+。
// ============================================================================
#pragma once
#include "../common.h"

struct MdPsg {
    u16 freq[4] = {};          // 10 位频率（ch3 = 噪声模式字）
    u8  att[4] = { 15, 15, 15, 15 };
    u8  latch = 0;
    int cnt[4] = {};           // 分频计数
    bool out[4] = {};
    u32 lfsr = 0x8000;
    // ★ R1401：考卷钩子 —— 只走一步 LFSR（与 MdAudio::TickZ80 内同一公式）
    u32 NoiseStepForTest() {
        int fb = (freq[3] & 4) ? ((int)(lfsr ^ (lfsr >> 3)) & 1) : (int)(lfsr & 1);
        lfsr = (lfsr >> 1) | ((u32)fb << 15);
        return lfsr;
    }
    u64 clkAcc = 0;
    u32 sub = 0;               // R1788: PSG /16 分频子周期状态（原为函数内 static，Reset/读档会串态）

    void Write(u8 v);
};

// ★ R1363: MD 是不完整类型，头文件里不能调它的方法 ⇒ 在 md_snd.cpp 里实现
void MdFmDispatchToOwner(class MD* owner, int part, u8 a, u8 v);

struct MdFm {
    class MD* owner = nullptr;      // ★ R1363: 宿主指针（YM 副作用需要）
    u8  reg[2][256] = {};
    int addrLatch[2] = {};
    bool keyOn[6] = {};
    u32 phase[6] = {};              // 旧三角波相位（保留，供回读/对照）
    u64 clkAcc = 0;

    // ===== R1281: 4 操作器（每个操作器独立相位）=====
    u32 opPhase[6][4] = {};
    u64 opSamples = 0;              // 累计合成样本数（可观测）

    // ===== R1282: 每个操作器独立的 EG =====
    enum EgState : u8 { EG_OFF = 0, EG_ATTACK = 1, EG_DECAY1 = 2, EG_DECAY2 = 3, EG_RELEASE = 4 };
    struct Eg {
        u16 level = 0;              // 0..1023（1023 = 最大）
        u8  state = EG_OFF;
        // R1284: SSG-EG —— 到 0 后反转上升，形成循环包络
        bool ssgUp = false;         // 当前是否在"上升"半周期
        u8   ssgCycles = 0;         // 已完成的循环数（可观测）
    };
    Eg  opEg[6][4];
    // ===== R1283: 反馈 + 立体声 =====
    mutable int fbLast[6] = {};     // 上一采样的通道输出（反馈用）
    bool panWritten[6] = {};        // 是否写过 0xB4（未写过 = 双声道都开，保零回归）
    int  PanL(int ch) const;        // 0/1
    int  PanR(int ch) const;

    // 一个操作器的 EG 推进一"样本"
    void StepEg(int ch, int op);
    // key on：所有操作器进 ATTACK
    void EgKeyOn(int ch);
    // key off：进 RELEASE
    void EgKeyOff(int ch);

    void WriteAddr(int part, u8 v) { addrLatch[part] = v; }
    void WriteData(int part, u8 v) {
        const u8 a = (u8)addrLatch[part];
        reg[part][a] = v;
        // R1283: 记录"写过 0xB4"（用于区分"默认全开"与"显式关掉"）
        if (a >= 0xB4 && a <= 0xB6) {
            const int ch = (part ? 3 : 0) + (a - 0xB4);
            if (ch >= 0 && ch < 6) panWritten[ch] = true;
        }
        // ★ R1363 修死代码：把 Timer/DAC/Ch3 分发出去（原来只写 reg 数组，
        //   YmTimerWrite/YmDacWrite/YmCh3Write 全是零调用者 ⇒ ymStatus 永远不变）
        //   MD 实例经 owner 指针拿到（不能依赖全局 g_md —— main.cpp 的 g_md
        //   与 md.cpp 的 static g_md 是两个东西）。
        MdFmDispatchToOwner(owner, part, a, v);   // 实现在 md_snd.cpp（MD 是不完整类型）
        if (part == 0 && a == 0x28) SyncKey();    // R1788: 仅 Part0 0x28 触发 Key On/Off，避免杂写误杀通道
    }
    void SyncKey();

    // 正弦表（与 md.h 的 FmSineTable 同口径，但独立一份，避免相互依赖）
    static const s16* SineTab();
    // 一个通道按寄存器合成（返回 -2048..2047 量级）
    int ChannelOut(int ch) const;
    // 推进一个通道所有操作器的相位
    void StepChannel(int ch);
};

struct MdAudio {
    MdPsg psg;
    MdFm  fm;
    short ring[16384 * 2] = {};
    int   rd = 0, wr = 0;
    u64   samples = 0;
    void TickZ80(u64 z80cycles);       // 按 Z80 周期推进 PSG+FM 并写环
    int  PopOut(int maxSamples, short* out);
};
