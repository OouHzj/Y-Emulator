// ============================================================================
// gb_sound.cpp —— GB APU 实现（第 85 轮；规格 = pandocs「Sound Controller」）
// ============================================================================
#include "gb_sound.h"
#include "gb.h"

// 占空比表（pandocs：12.5/25/50/75%）
// ★ R1399：duty 3 原来是 {0,1,1,0,0,0,1,1}（**4 个 1 = 50%**），
//   与 duty 2 完全同音；Pan Docs 的 75% 音色在 GB 核上根本不存在。
//   GBA 核 kDutyNum[3] = 6（75%）是对的 —— 跨核对照把这条抓出来了。
static const u8 kDutyTab[4][8] = {
    {0,0,0,0,0,0,0,1}, {1,0,0,0,0,0,0,1}, {1,0,0,0,0,1,1,1}, {0,1,1,1,1,1,1,0},
};
u8 GbApu::DutyPat(int d, int i) { return kDutyTab[d & 3][i & 7]; }   // ★ R1399

void GbApu::Reset()
{
    memset(sq, 0, sizeof(sq));
    memset(&wave, 0, sizeof(wave));
    memset(&noise, 0, sizeof(noise));
    nr50 = 0x77; nr51 = 0xF3;
    apuOn = false; seqStep = 0; seqTimer = 0;
    memset(out, 0, sizeof(out));
    memset(waveRam, 0, sizeof(waveRam));
    outW = 0; outReadTotal = 0; samplesOut = 0;
    cycAcc = 0; waveRamSlot = 0;
}

// ---- 通道采样 ----
int GbApu::ChSample(const GbSq& s) const
{
    if (!s.on) return 0;
    // ★ R1404：真机方波幅度 = 包络当前音量（0..15）/15。
    //   原来直接返回 ±kAmp，**完全没用 envVol** ⇒ envVol=0 与 15 输出相同，
    //   GB 音乐因此没有任何力度变化（衰减音不衰减、vel 全废）。
    const int amp = kAmp * (int)(s.envVol & 0x0F) / 15;
    return kDutyTab[s.duty & 3][s.dutyPos & 7] ? amp : -amp;
}

void GbApu::MixSample()
{
    static_assert((kOutN & (kOutN - 1)) == 0, "kOutN must be power of 2");
    if (!apuOn) {
        out[outW * 2] = 0;
        out[outW * 2 + 1] = 0;
        outW = (outW + 1) & (kOutN - 1);
        samplesOut++;
        return;
    }
    int l = 0, r = 0;
    int s0 = sq[0].on ? ChSample(sq[0]) : 0;
    int s1 = sq[1].on ? ChSample(sq[1]) : 0;
    int s2 = 0, s3 = 0;
    if (wave.on && wave.dac) {
        static const int kShift[4] = { 0, 0, 1, 2 };        // 0=静音 1=100% 2=>>1 3=>>2（pandocs NR32）
        int v = (wave.volShift & 3) == 0 ? 0 : (waveRamSlot - 8) * kAmp / 15 >> kShift[wave.volShift & 3];
        s2 = v;
    }
    if (noise.on) s3 = (noise.lfsr & 1) ? kAmp / 2 : -kAmp / 2;   // 噪声幅度未取证 ⇒ 半幅约定
    // ★ R1395：每声道左右分配是 **NR51**（bit0-3=SO1-4 右、bit4-7=SO1-4 左）。
    //   NR50 的 bit0-7 是 Vin 左右使能（DMG 无 Vin），原实现拿它当声道开关 ⇒ 静音无效、定位失效。
    if (nr51 & 0x10) l += s0;
    if (nr51 & 0x20) l += s1;
    if (nr51 & 0x40) l += s2;
    if (nr51 & 0x80) l += s3;
    if (nr51 & 0x01) r += s0;
    if (nr51 & 0x02) r += s1;
    if (nr51 & 0x04) r += s2;
    if (nr51 & 0x08) r += s3;
    // 主音量（NR50 高/低 3 位 0-7 ⇒ /8）
    l = l * ((nr50 >> 4) & 7) / 8;
    r = r * (nr50 & 7) / 8;
    out[outW * 2] = (short)l;
    out[outW * 2 + 1] = (short)r;
    outW = (outW + 1) & (kOutN - 1);
    samplesOut++;
}

int GbApu::PopOut(int max, short* dst)
{
    // ★ 用"累计写 - 累计读"判可用量：环形读指针在总样本数恰好多跑整数圈时 == outW ⇒
    //   旧写法提前判空（实测 65835 样本 % 8192 = 299 ⇒ 只导出最后 299 帧）。
    u64 avail = samplesOut - outReadTotal;
    int n = 0;
    while (n < max && (u64)n < avail) {
        int idx = (int)((outReadTotal + (u64)n) & (u64)(kOutN - 1));
        dst[n * 2] = out[idx * 2];
        dst[n * 2 + 1] = out[idx * 2 + 1];
        n++;
    }
    outReadTotal += n;
    return n;
}

// ---- 帧序列器 ----
void GbApu::ClockLen()
{
    for (auto& s : sq)
        if (s.lenEn && s.lenCtr > 0 && --s.lenCtr == 0) s.on = false;
    if (wave.lenEn && wave.lenCtr > 0 && --wave.lenCtr == 0) wave.on = false;
    if (noise.lenEn && noise.lenCtr > 0 && --noise.lenCtr == 0) noise.on = false;
}

void GbApu::ClockEnv()
{
    for (auto* p : { &sq[0], &sq[1] }) {
        if (p->envSweep) {
            if (++p->envTimer >= p->envSweep) {
                p->envTimer = 0;
                int v = p->envVol + (p->envInc ? 1 : -1);
                if (v >= 0 && v <= 15) p->envVol = (u8)v;
            }
        }
    }
    if (noise.envSweep) {
        if (++noise.envTimer >= noise.envSweep) {
            noise.envTimer = 0;
            int v = noise.envVol + (noise.envInc ? 1 : -1);
            if (v >= 0 && v <= 15) noise.envVol = (u8)v;
        }
    }
}

void GbApu::ClockSweep()
{
    GbSq& s = sq[0];
    if (!s.sweepOn) return;
    if (++s.sweepTimer >= s.sweepTime) {
        s.sweepTimer = 0;
        if (s.sweepShift) {
            const u16 delta = s.sweepShadow >> s.sweepShift;
            const u16 nn = s.sweepInc ? (u16)(s.sweepShadow + delta)
                                      : (delta <= s.sweepShadow ? (u16)(s.sweepShadow - delta) : 0u);
            if (nn > 2047) { s.on = false; return; }
            if (s.sweepTime > 0) { s.sweepShadow = nn; s.freq = nn; }
        }
    }
}

void GbApu::StepFrame()
{
    switch (seqStep) {
        case 0: case 4: ClockLen(); break;
        case 2: case 6: ClockLen(); ClockSweep(); break;
        case 7: ClockEnv(); break;
        default: break;
    }
    seqStep = (seqStep + 1) & 7;
}

// ---- 每指令推进（R1834: 解析式无事件快跳 + 精确边沿单拍，100% 逐位等价）----
void GbApu::Tick(GB& g, u32 t)
{
    // 产样：按 4.194304MHz / 65536Hz ≈ 每 64T 一个样本（本核心约定，外部核对器按同率对拍）
    u32 rem = t;
    while (rem > 0) {
        u32 fast = rem;
        if (cycAcc < 63u) { u32 d = 63u - cycAcc; if (d < fast) fast = d; } else fast = 0;
        if (fast && seqTimer < 8191u) { u32 d = 8191u - seqTimer; if (d < fast) fast = d; } else fast = 0;
        if (fast && sq[0].on && sq[0].timer < fast) fast = sq[0].timer;
        if (fast && sq[1].on && sq[1].timer < fast) fast = sq[1].timer;
        if (fast && wave.on  && wave.timer  < fast) fast = wave.timer;
        if (fast && noise.on && noise.timer < fast) fast = noise.timer;
        if (fast > 0) {
            cycAcc += fast;
            seqTimer = (u16)(seqTimer + fast);
            if (sq[0].on) sq[0].timer = (u16)(sq[0].timer - fast);
            if (sq[1].on) sq[1].timer = (u16)(sq[1].timer - fast);
            if (wave.on)  wave.timer  = (u16)(wave.timer  - fast);
            if (noise.on) noise.timer -= fast;
            rem -= fast;
            if (rem == 0) break;
        }
        cycAcc += 1;
        if (cycAcc >= 64) {
            cycAcc -= 64;
            MixSample();
        }
        // 帧序列器
        seqTimer += 1;
        if (seqTimer >= 8192) { seqTimer -= 8192; StepFrame(); }
        // 频率定时器（方波/波形）
        for (auto& s : sq) {
            if (!s.on) continue;
            if (s.timer > 0) { s.timer--; continue; }
            s.timer = (u16)((2048 - s.freq) * 4);
            s.dutyPos = (s.dutyPos + 1) & 7;
        }
        if (wave.on) {
            if (wave.timer > 0) wave.timer--;
            else {
                wave.timer = (u16)((2048 - wave.freq) * 2);    // 波形通道 2T/步（pandocs）
                wave.pos = (wave.pos + 1) & 31;
                waveRamSlot = g.Rd((u16)(0xFF30 + (wave.pos >> 1)));
                if (!(wave.pos & 1)) waveRamSlot >>= 4;        // 高 nibble 先
                waveRamSlot &= 0xF;
            }
        }
        if (noise.on) {
            if (noise.timer > 0) noise.timer--;
            else {
                static const u8 kDiv[8] = { 8, 16, 32, 48, 64, 80, 96, 112 };
                // ★ R1395/R1790：真机 262144/(r<<s) Hz ⇒ T-cycle 周期 = 16×(r<<s)（u32 防 shift>=6 截断）
                noise.timer = (u32)(16u * (u32)kDiv[noise.div & 7]) << (noise.shift & 0x0F);
                u16 fbBit = (u16)((noise.lfsr ^ (noise.lfsr >> 1)) & 1);
                noise.lfsr = (u16)((noise.lfsr >> 1) | (fbBit << 14));
                if (noise.width7) {
                    // ★ R1395：7 位模式还要把 bit14 置 1（真机语义），否则周期与真机不同
                    noise.lfsr = (u16)((noise.lfsr & ~0x40) | (fbBit << 6) | 0x4000);
                }
            }
        }
        rem--;
    }
}

// ---- 寄存器 ----
u8 GbApu::IoRd(u8 off)
{
    switch (off) {
        case 0x10: return (u8)(0x80 | (sq[0].sweepInc ? 0 : 8) | (sq[0].sweepTime << 4));
        case 0x11: return (u8)(0x3F | (sq[0].duty << 6));            // NR11（长度位只写）
        case 0x16: return (u8)(0x3F | (sq[1].duty << 6));
        case 0x1A: return (u8)(0x7F | (wave.dac ? 0x80 : 0));
        case 0x1C: return (u8)(0x9F | (wave.volShift << 5));
        case 0x24: return nr50;
        case 0x25: return nr51;
        case 0x26: {
            u8 bits = apuOn ? 0x80 : 0;
            if (apuOn) {
                if (sq[0].on) bits |= 1;
                if (sq[1].on) bits |= 2;
                if (wave.on) bits |= 4;
                if (noise.on) bits |= 8;
            }
            return (u8)(0x70 | bits);
        }
        default: return 0xFF;                                          // 长度/频率等写-only
    }
}

void GbApu::IoWr(GB& g, u8 off, u8 v)
{
    if (!apuOn && off != 0x26) {                                       // 电源关 ⇒ 全忽略（除 NR52）
        if (off >= 0x30) { }                                           // 波形 RAM 电源关仍可写（DMG 特例，此处放行）
        else return;
    }
    switch (off) {
        case 0x10: sq[0].sweepTime = (v >> 4) & 7; sq[0].sweepInc = !(v & 8); sq[0].sweepShift = v & 7; break;
        case 0x11: sq[0].duty = v >> 6; sq[0].lenCtr = (u16)(64 - (v & 0x3F)); break;
        case 0x12: sq[0].envStart = v >> 4; sq[0].envInc = (v & 8) != 0; sq[0].envSweep = v & 7; break;
        case 0x13: sq[0].freq = (u16)((sq[0].freq & 0x700) | v); break;
        case 0x14: {
            sq[0].freq = (u16)((sq[0].freq & 0xFF) | ((v & 7) << 8));
            sq[0].lenEn = (v & 0x40) != 0;
            if (v & 0x80) {
                sq[0].on = true;
                sq[0].timer = (u16)((2048 - sq[0].freq) * 4);
                sq[0].envVol = sq[0].envStart;
                sq[0].envTimer = sq[0].envSweep;
                sq[0].sweepShadow = sq[0].freq;
                sq[0].sweepTimer = sq[0].sweepTime;
                sq[0].sweepOn = sq[0].sweepTime || sq[0].sweepShift;
                if (sq[0].lenCtr == 0) sq[0].lenCtr = 64;
            }
            break;
        }
        case 0x16: sq[1].duty = v >> 6; sq[1].lenCtr = (u16)(64 - (v & 0x3F)); break;
        case 0x17: sq[1].envStart = v >> 4; sq[1].envInc = (v & 8) != 0; sq[1].envSweep = v & 7; break;
        case 0x18: sq[1].freq = (u16)((sq[1].freq & 0x700) | v); break;
        case 0x19: {
            sq[1].freq = (u16)((sq[1].freq & 0xFF) | ((v & 7) << 8));
            sq[1].lenEn = (v & 0x40) != 0;
            if (v & 0x80) {
                sq[1].on = true;
                sq[1].timer = (u16)((2048 - sq[1].freq) * 4);
                sq[1].envVol = sq[1].envStart;
                sq[1].envTimer = sq[1].envSweep;
                if (sq[1].lenCtr == 0) sq[1].lenCtr = 64;
            }
            break;
        }
        case 0x1A: wave.dac = (v & 0x80) != 0; if (!wave.dac) wave.on = false; break;
        case 0x1B: wave.lenCtr = (u16)(256 - v); break;
        case 0x1C: wave.volShift = (v >> 5) & 3; break;
        case 0x1D: wave.freq = (u16)((wave.freq & 0x700) | v); break;
        case 0x1E: {
            wave.freq = (u16)((wave.freq & 0xFF) | ((v & 7) << 8));
            wave.lenEn = (v & 0x40) != 0;
            if (v & 0x80) {
                wave.on = wave.dac;                                    // R1790: DAC 关时触发不能开通道
                wave.pos = 0;                                          // 触发复位位置指针
                wave.timer = (u16)((2048 - wave.freq) * 2);
                if (wave.lenCtr == 0) wave.lenCtr = 256;
            }
            break;
        }
        case 0x20: noise.lenCtr = (u16)(64 - (v & 0x3F)); break;
        case 0x21: noise.envStart = v >> 4; noise.envInc = (v & 8) != 0; noise.envSweep = v & 7; break;
        case 0x22: noise.shift = v >> 4; noise.width7 = (v & 8) != 0; noise.div = v & 7; break;
        case 0x23: {
            noise.lenEn = (v & 0x40) != 0;
            if (v & 0x80) {
                noise.on = true;
                noise.lfsr = 0x7FFF;                                   // 触发重置 LFSR
                noise.envVol = noise.envStart;
                noise.envTimer = noise.envSweep;
                if (noise.lenCtr == 0) noise.lenCtr = 64;
            }
            break;
        }
        case 0x24: nr50 = v; break;
        case 0x25: nr51 = v; break;
        case 0x26:
            apuOn = (v & 0x80) != 0;
            if (!apuOn) {                                              // 关电源清全部状态
                for (auto& s : sq) { s.on = false; s.lenCtr = 0; s.envVol = 0; }
                wave.on = false; wave.lenCtr = 0;
                noise.on = false; noise.lenCtr = 0;
                seqStep = 0; seqTimer = 0;
            }
            break;
        default:
            if (off >= 0x30) { /* 波形 RAM 由 GB::Wr 直写 vram 外的数组——此处不需处理 */ }
            break;
    }
}
