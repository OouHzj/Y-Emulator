// ============================================================================
// GBA 音频核实现（第 78 轮）。取证边界见 gba_sound.h 顶部。
// ============================================================================
#include "gba_sound.h"
#include "gba.h"
#include "../common.h"

// ---- 幅度映射：**本核心约定**（GBATEK 只说"六通道相加得 -512..+511 再叠 bias"）----
static const int kHwUnit   = 32;        // 硬件通道：包络音量 0-15 ⇒ 峰值 ±(vol*32)
static const int kFifoFull = 256;       // FIFO：有符号 8 位样本 ×256 = 100% 档
static const int kFifoHalf = 128;       // 50% 档
static const int kDutyNum[4] = { 1, 2, 4, 6 };   // 占空比高电平份数（分母 8）：12.5/25/50/75%

static inline s32 Clamp16(s64 v) { return (s32)(v < -32768 ? -32768 : (v > 32767 ? 32767 : v)); }

bool GbaFifo::Push(u32 w, int nbytes)
{
    static_assert((sizeof(data) & (sizeof(data) - 1)) == 0, "GbaFifo size must be power of 2");
    if (nbytes > (int)sizeof(data) - cnt) return false;         // 空间不足 ⇒ 整次丢弃
    for (int i = 0; i < nbytes; i++) {                          // Data0 = 最低字节 = 最先重放
        data[wr] = (u8)(w >> (i * 8));
        wr = (wr + 1) & ((int)sizeof(data) - 1);
    }
    cnt += nbytes;
    return true;
}

s8 GbaFifo::Pop()
{
    if (!cnt) return cur;                                       // 空 ⇒ 保持上一个采样值
    cur = (s8)data[rd];
    rd = (rd + 1) & ((int)sizeof(data) - 1);
    cnt--;
    return cur;
}

void GbaSound::Reset()
{
    sndcntL = sndcntH = sndcntX = 0; soundBias = 0x0200;
    ch1 = GbaChan(); ch2 = GbaChan(); ch3 = GbaChan(); ch4 = GbaChan();
    fifoA.Reset(); fifoB.Reset();
    fifoAOn = fifoBOn = false;
    lfsr = 0x7FFF; c3Pos = 0;
    for (int i = 0; i < 64; i++) waveRam[i] = 0;
    outWr = outRd = 0; sampleAcc = 0; tickDiv = 0;
    samplesOut = fifoPopA = fifoPopB = dmaReqA = dmaReqB = 0;
    for (int i = 0; i < kOutCap * 2; i++) out[i] = 0;
}

// ============================ 寄存器 ============================
u32 GbaSound::IoRead(u32 off) const
{
    switch (off & ~1u) {
        case 0x080: return sndcntL;
        case 0x082: return sndcntH;
        case 0x084: {                                   // bit0-3 = 正在放音（由 running 推导），bit7 = 总开关
            u32 f = 0;
            if (ch1.running) f |= 1;
            if (ch2.running) f |= 2;
            if (ch3.running) f |= 4;
            if (ch4.running) f |= 8;
            return f | (sndcntX & 0x80u);
        }
        case 0x088: return soundBias;
        default: break;
    }
    if (off >= 0x090 && off <= 0x09F) {                // ★ R1789：Wave RAM（总开关关时仍可读写；CPU 访问非播放 bank）
        const u32 cpuBank = ((ch3.r0 >> 5) & 1) ? 0u : 32u;
        const u32 idx = (off & ~1u) - 0x090;
        return (u32)waveRam[cpuBank + idx] | ((u32)waveRam[cpuBank + idx + 1] << 8);
    }
    if (!MasterOn()) return 0;                         // ★ 总开关清零 ⇒ 其他声音寄存器读 0（GBATEK 原文）
    switch (off & ~1u) {
        case 0x060: return ch1.r0;
        case 0x062: return ch1.r1;
        case 0x064: return ch1.r2;
        case 0x068: return ch2.r0;
        case 0x06C: return ch2.r1;
        case 0x070: return ch3.r0;
        case 0x072: return ch3.r1;
        case 0x074: return ch3.r2;
        case 0x078: return ch4.r0;
        case 0x07C: return ch4.r1;
        default: break;
    }
    return 0;                                          // 0A0h-0A6h FIFO 是只写数据口 ⇒ 读 0（未定义 ⇒ 不猜）
}

void GbaSound::IoWrite(GBA& g, u32 off, u32 v)
{
    if (off == 0x084) {                                // SOUNDCNT_X 自身必须一直可写，否则永远开不回来
        sndcntX = (u16)(v & 0x80u);                    // bit0-3 是状态位，写不进去
        if (!(v & 0x80)) { ch1.running = ch2.running = ch3.running = ch4.running = false; }
        return;
    }
    if (off == 0x080) { sndcntL = (u16)v; return; }
    if (off == 0x082) {
        if (v & 0x0800) { fifoA.Reset(); fifoAOn = false; }   // R1789: bit11/15 为只写脉冲位，每次写 1 均复位且不锁存
        if (v & 0x8000) { fifoB.Reset(); fifoBOn = false; }
        sndcntH = (u16)(v & ~0x8800u);
        return;
    }
    if (off == 0x088) { soundBias = (u16)v; return; }
    if (off >= 0x090 && off <= 0x09F) {                // ★ R1789：Wave RAM 16 位写（CPU 访问非播放 bank）
        const u32 cpuBank = ((ch3.r0 >> 5) & 1) ? 0u : 32u;
        const u32 idx = (off & ~1u) - 0x090;
        waveRam[cpuBank + idx] = (u8)(v & 0xFFu);
        waveRam[cpuBank + idx + 1] = (u8)((v >> 8) & 0xFFu);
        return;
    }
    if (off >= 0x0A0 && off <= 0x0A6) {                // FIFO：16 位写 = 塞 2 字节（Data0/Data1 或 Data2/Data3）
        GbaFifo& f = (off < 0x0A4) ? fifoA : fifoB;
        f.Push(v & 0xFFFF, 2);
        return;
    }
    if (!MasterOn()) return;                           // ★ 总开关关 ⇒ 通道寄存器写无效
    switch (off & ~1u) {
        case 0x060: ch1.r0 = (u16)v; break;
        case 0x062: ch1.r1 = (u16)v; break;
        case 0x064: ch1.r2 = (u16)v; if (v & 0x8000) LoadPulse(g, ch1, true);  break;
        case 0x068: ch2.r0 = (u16)v; break;
        case 0x06C: ch2.r1 = (u16)v; if (v & 0x8000) LoadPulse(g, ch2, false); break;
        case 0x070: ch3.r0 = (u16)v; if (!(v & 0x80)) ch3.running = false; break;
        case 0x072: ch3.r1 = (u16)v; break;
        case 0x074: ch3.r2 = (u16)v; if (v & 0x8000) LoadWave(ch3); break;
        case 0x078: ch4.r0 = (u16)v; break;
        case 0x07C: ch4.r1 = (u16)v; if (v & 0x8000) LoadNoise(ch4); break;
        default: break;                                // 0x066/0x06A/0x06E/0x076/0x07A/0x07E：空隙，忽略
    }
}

// ============================ 装载 / 触发 ============================
void GbaSound::LoadPulse(GBA&, GbaChan& c, bool isCh1)
{
    const u16 freqReg = isCh1 ? c.r2 : c.r1;           // ★ R1789：ch2 频率/触发在 r1（0x06C），原读 r2 恒 0
    u32 n = freqReg & 0x7FFu;                          // 频率 0-2047
    c.period = (2048u - n) * 128u;                     // 131072/(2048-n) Hz，声音时基 = CPU/8
    u32 duty = isCh1 ? ((c.r1 >> 6) & 3) : ((c.r0 >> 6) & 3);
    c.dutyCycles = c.period * kDutyNum[duty & 3] / 8;
    c.envPeriod  = isCh1 ? ((c.r1 >> 8) & 7) : ((c.r0 >> 8) & 7);
    c.envAcc = 0;
    c.vol = isCh1 ? ((c.r1 >> 12) & 15) : ((c.r0 >> 12) & 15);
    bool envUp = isCh1 ? ((c.r1 >> 11) & 1) : ((c.r0 >> 11) & 1);
    if (!c.envPeriod) c.vol = envUp ? 15 : c.vol;      // 无包络：GB 用"固定全音量"表示常幅
    c.high = false; c.phase = 0;
    c.lenEnable = (freqReg & 0x4000) != 0;
    u32 lenRaw = isCh1 ? (c.r1 & 63) : (c.r0 & 63);
    c.lenLeft = (int)(64 - lenRaw);
    c.lenAcc = 0;
    c.running = true;
    if (isCh1) {
        c.swpShadow = n;
        c.swpAcc = 0;
    }
}

void GbaSound::LoadNoise(GbaChan& c)
{
    u32 r = c.r1 & 7, s = (c.r1 >> 4) & 15;            // 524288/r/2^(s+1) Hz，r=0 按 0.5
    // 频率 = 524288/r/2^(s+1) Hz（r=0 按 0.5）⇒ 周期 = 16777216/频率 = r·2^(s+6) 个 CPU 周期；
    // r=0 时是 0.5 ⇒ 周期 = 2^(s+5)。全整数算，避免浮点带来的跨平台不确定。
    c.period = r ? (u32)r << (s + 6) : (u32)1 << (s + 5);
    if (c.period < 1) c.period = 1;
    c.dutyCycles = c.period / 2;                       // 噪声的"高电平"由 LFSR 决定，这里只占位
    c.envPeriod = (c.r0 >> 8) & 7;
    c.envAcc = 0;
    c.vol = (c.r0 >> 12) & 15;
    if (!c.envPeriod && ((c.r0 >> 11) & 1)) c.vol = 15;
    c.phase = 0; c.lenEnable = (c.r1 & 0x4000) != 0;
    c.lenLeft = (int)(64 - (c.r0 & 63)); c.lenAcc = 0;
    c.running = true;
    lfsr = 0x7FFF;                                     // 初值未取证 ⇒ 只保证非全 0（全 0 会永久静音）
}

void GbaSound::LoadWave(GbaChan& c)
{
    u32 n = c.r2 & 0x7FFu;
    c.period = (2048u - n) * 128u;                     // 频率 = 每个 digit 的采样率
    if (c.r0 & 0x40) c.period *= 2;                    // 64 digits ⇒ 重复率再除 2
    c.dutyCycles = 0;
    c.envPeriod = 0;
    c.lenEnable = (c.r2 & 0x4000) != 0;
    c.lenLeft = 256 - (int)(c.r1 & 0xFF);
    c.lenAcc = 0; c.phase = 0; c.high = false;
    c3Pos = 0;
    c.running = (c.r0 & 0x80) != 0;
}

// ============================ 512 Hz 时基：包络 / 长度 / 扫频 ============================
void GbaSound::StepTick(GbaChan& c, int which)
{
    if (c.running && c.envPeriod) {                    // 包络：步进 n/64 s ⇒ 每 n 个 512Hz 拍走一步
        if (++c.envAcc >= (u32)c.envPeriod) {
            c.envAcc = 0;
            if ((c.r0 || c.r1) && ((which == 1 ? c.r1 : c.r0) >> 11) & 1) { if (c.vol < 15) c.vol++; }
            else if (c.vol > 0) c.vol--;
        }
    }
    if (c.running && c.lenEnable) {
        if (++c.lenAcc >= 1) { c.lenAcc = 0; if (c.lenLeft > 0 && --c.lenLeft == 0) c.running = false; }
    }
    if (which == 1 && c.running) {                     // 扫频：X(t) = X(t-1) ± X(t-1)/2^n，128 Hz 节拍
        u32 time = (c.r0 >> 4) & 7, shift = c.r0 & 7;
        if (time && shift) {
            if (++c.swpAcc >= time * 4) {              // 512Hz 拍累加 ⇒ 每 4 拍 = 1 个 128Hz 拍
                c.swpAcc = 0;
                u32 d = (u32)c.swpShadow >> shift;
                if ((c.r0 & 0x0008) == 0) c.swpShadow += d; else if (c.swpShadow > d) c.swpShadow -= d;
                if (c.swpShadow > 2047) c.swpShadow = 2047;   // ★ 溢出即停声的 GB 规则未取证 ⇒ 只夹取
                u32 n = c.swpShadow & 0x7FFu;
                c.period = (2048u - n) * 128u;
                u32 duty = (c.r1 >> 6) & 3;
                c.dutyCycles = c.period * kDutyNum[duty & 3] / 8;
            }
        }
    }
}

// ============================ 推进与混音 ============================
void GbaSound::Tick(GBA& g, u32 cycles)
{
    sampleAcc += cycles;
    int guard = 0;
    while (sampleAcc >= kCyclesPerSample && guard++ < 4096) {
        sampleAcc -= kCyclesPerSample;
        GbaChan* cs[4] = { &ch1, &ch2, &ch3, &ch4 };
        for (int i = 0; i < 4; i++) {
            GbaChan& c = *cs[i];
            if (c.running && c.period) {
                c.phase += kCyclesPerSample;
                if (i == 3) {
                    while (c.phase >= c.period) {
                        c.phase -= c.period;
                        // 噪声：每周期翻一次 LFSR（抽头未取证 ⇒ 见文件头）
                        bool wide = (c.r1 & 0x0008) != 0;
                        u32 bit = wide ? (((lfsr >> 0) ^ (lfsr >> 1)) & 1u)
                                       : (((lfsr >> 0) ^ (lfsr >> 6)) & 1u);
                        lfsr = (lfsr >> 1) | (bit << (wide ? 6 : 14));
                    }
                } else if (c.phase >= c.period) {
                    c.phase -= c.period;
                    if (c.phase >= c.period) c.phase %= c.period;
                }
                c.high = (i == 3) ? ((lfsr & 1u) != 0) : (c.phase < c.dutyCycles);
                if (i == 2) {                          // 波形：每 digit 一次 ⇒ 用相位算索引
                    u32 digits = (c.r0 & 0x40) ? 64u : 32u;
                    c3Pos = (u32)((u64)c.phase * digits / c.period);
                }
            }
        }
        Emit(g);
        static_assert(kTickCycles % kCyclesPerSample == 0, "时基必须是样本周期的整数倍");
        static const u32 kSamplesPerTick = kTickCycles / kCyclesPerSample;   // 512Hz ⇒ 64 样本
        if (++tickDiv >= kSamplesPerTick) {
            tickDiv = 0;
            StepTick(ch1, 1); StepTick(ch2, 2); StepTick(ch3, 3); StepTick(ch4, 4);
        }
    }
}

int GbaSound::Ch3Sample() const
{
    // ★ 半字节先后未取证 ⇒ 这里按"低 nibble = 偶数 digit"实现（与 4bpp 瓦片同序），但**不写断言**
    u32 bank = ((ch3.r0 >> 5) & 1) ? 32u : 0u;
    u8  b = waveRam[(bank + (c3Pos >> 1)) % 64];
    return (int)((c3Pos & 1) ? (b >> 4) : (b & 15));
}

void GbaSound::Emit(GBA& g)
{
    static_assert((kOutCap & (kOutCap - 1)) == 0, "kOutCap must be power of 2");
    const bool master = MasterOn();
    if (!master) {
        out[outWr * 2] = 0;
        out[outWr * 2 + 1] = 0;
        outWr = (outWr + 1) & (kOutCap - 1);
        if (outWr == outRd) outRd = (outRd + 1) & (kOutCap - 1);
        samplesOut++;
        (void)g;
        return;
    }
    s64 L = 0, R = 0;
    const u32 hwVolCode = sndcntH & 3;                 // 0=25% 1=50% 2=100% 3=禁用（按 100% 处理）
    const int hwScale = hwVolCode == 0 ? 1 : (hwVolCode == 1 ? 2 : 4);   // /4 制
    const int mR = ((sndcntL & 7) + 1), mL = (((sndcntL >> 4) & 7) + 1); // 主音量 (n+1)/8
    GbaChan* cs[4] = { &ch1, &ch2, &ch3, &ch4 };
    for (int i = 0; i < 4; i++) {
        GbaChan& c = *cs[i];
        if (!c.running) continue;
        int s = (i == 2) ? Ch3Sample() : (c.high ? c.vol : 0);
        if (i == 2) {
            u32 vc = (c.r1 >> 13) & 3;
            if (c.r1 & 0x8000) vc = 3;                 // Force Volume ⇒ 固定 75%（当作 3/4 档）
            if (vc == 0) continue;                     // Mute
            int amp = (s * 2 - 15) * kHwUnit;
            if (vc == 2) amp /= 2; else if (vc == 3) amp = amp * 3 / 4;
            if (sndcntL & (0x1000 << 2)) L += (amp * mL * hwScale) / 32;
            if (sndcntL & (0x0100 << 2)) R += (amp * mR * hwScale) / 32;
            continue;
        }
        int amp = (c.high ? 1 : -1) * c.vol * kHwUnit;
        if (sndcntL & (0x1000 << i)) L += (amp * mL * hwScale) / 32;     // 左使能 bit12-15
        if (sndcntL & (0x0100 << i)) R += (amp * mR * hwScale) / 32;     // 右使能 bit8-11
    }
    // DMA Sound：不受 Sound1-4 的主音量影响（GBATEK 的 SOUNDCNT_L 明确只写 Sound1-4）
    if (fifoAOn || fifoA.cnt) {
        int a = (int)fifoA.cur * ((sndcntH & 0x0004) ? kFifoFull : kFifoHalf);
        if (sndcntH & 0x0200) L += a;                  // bit9 = A 左
        if (sndcntH & 0x0100) R += a;                  // bit8 = A 右
    }
    if (fifoBOn || fifoB.cnt) {
        int b = (int)fifoB.cur * ((sndcntH & 0x0008) ? kFifoFull : kFifoHalf);
        if (sndcntH & 0x2000) L += b;                  // bit13 = B 左
        if (sndcntH & 0x1000) R += b;                  // bit12 = B 右
    }
    out[outWr * 2] = (short)Clamp16(L);
    out[outWr * 2 + 1] = (short)Clamp16(R);
    outWr = (outWr + 1) & (kOutCap - 1);
    if (outWr == outRd) outRd = (outRd + 1) & (kOutCap - 1);   // R1789: 满环前进读指针，避免 OutAvail 骤降归零
    samplesOut++;
    (void)g;
}

// ============================ 定时器驱动 FIFO ============================
void GbaSound::OnTimerOverflow(GBA& g, int t)
{
    if (!MasterOn()) return;
    if (((sndcntH >> 10) & 1) == (u32)t) {             // A 用哪个定时器：bit10
        fifoA.Pop(); fifoAOn = true; fifoPopA++;
        if (fifoA.NeedDma()) { dmaReqA++; g.FifoDrq(1); }
    }
    if (((sndcntH >> 14) & 1) == (u32)t) {             // B：bit14
        fifoB.Pop(); fifoBOn = true; fifoPopB++;
        if (fifoB.NeedDma()) { dmaReqB++; g.FifoDrq(2); }
    }
}

int GbaSound::PopOut(int n, short* dst)
{
    int avail = OutAvail();
    if (n > avail) n = avail;
    for (int k = 0; k < n; k++) {
        dst[k * 2] = out[outRd * 2];
        dst[k * 2 + 1] = out[outRd * 2 + 1];
        outRd = (outRd + 1) & (kOutCap - 1);
    }
    return n;
}
