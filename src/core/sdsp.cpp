// ============================================================================
// sdsp.cpp —— ★ 第 109 轮：S-DSP 实现（规格见 sdsp.h 文件头）
// ============================================================================
#include "sdsp.h"
#include "sdsp_gauss.h"
#include <cstring>

namespace {
// ADSR/GAIN 速率表：值 = 到下一次 Step 需要的 32kHz 样本数（fullsnes 原文表）
const int kRate[32] = {
    0, 2048, 1536, 1280, 1024, 768, 640, 512,
    384, 320, 256, 192, 160, 128, 96, 80,
    64,  48,   40,   32,   24,  20,  16, 12,
    10,   8,    6,    5,    4,   3,   2,  1,
};
inline int Clamp11(int x) { return x < 0 ? 0 : (x > 0x7FF ? 0x7FF : x); }
inline int Clamp15(int x) { return x < -0x4000 ? -0x4000 : (x > 0x3FFF ? 0x3FFF : x); }
} // namespace

void SDSP::Reset(u8* aramPtr)
{
    aram = aramPtr;
    std::memset(reg, 0, sizeof(reg));
    reg[0x6C] = 0xE0;                 // FLG 复位默认：静音 + 无回声写
    for (int i = 0; i < 8; i++) {
        v[i] = Voice();
    }
    noiseLfsr = 0x4000;
    noiseCnt = 0;
    noiseLevel = 0;
    echoPtr = 0;
    echoIdx = 0;
    std::memset(echoHist, 0, sizeof(echoHist));
    outL = outR = 0;
}

u8 SDSP::Read(u8 addr)
{
    addr &= 0x7F;
    if (addr >= 0x80) return 0;
    // ENVX / OUTX 是实时值
    if ((addr & 0x0F) == 0x08 && (addr >> 4) < 8) return (u8)((v[addr >> 4].env >> 4) & 0x7F);
    if ((addr & 0x0F) == 0x09 && (addr >> 4) < 8) return (u8)((v[addr >> 4].lastOut >> 8) & 0xFF);
    if (addr == 0x7C) {               // ENDX：读后清零
        u8 e = 0;
        for (int i = 0; i < 8; i++) { if (v[i].endx) e |= (u8)(1 << i); v[i].endx = false; }
        return e;
    }
    return reg[addr];
}

void SDSP::Write(u8 addr, u8 val)
{
    addr &= 0x7F;
    reg[addr] = val;
    const u8 lo = (u8)(addr & 0x0F);
    const int ch = addr >> 4;

    if (addr == 0x4C) {                       // KON：置位即 Key-ON
        for (int i = 0; i < 8; i++) {
            if (val & (1 << i)) {
                v[i].env = 0;
                v[i].phase = 0;
                v[i].keyedOn = true;
                v[i].endx = false;
                // 取 BRR 起始地址（DIR 表）
                u16 dir = (u16)((reg[0x5D] << 8) | (reg[(i << 4) | 0x04] * 4));
                if (aram) {
                    v[i].brrAddr = aram[dir] | (aram[(u16)(dir + 1)] << 8);
                    v[i].loopAddr = aram[(u16)(dir + 2)] | (aram[(u16)(dir + 3)] << 8);
                }
                v[i].bufPos = 16;             // 强制解码第一块
                v[i].old = v[i].older = 0;
                v[i].frac = 0;
                v[i].envCnt = 0;
            }
        }
    }
    if (addr == 0x5C) {                       // KOFF
        for (int i = 0; i < 8; i++)
            if (val & (1 << i)) { v[i].phase = 3; v[i].keyedOn = false; }
    }
}

void SDSP::DecodeBlock(int ch)
{
    Voice& x = v[ch];
    if (!aram) return;
    const int base = x.brrAddr & 0xFFFF;
    const u8 hdr = aram[base];
    int shift = (hdr >> 4) & 0x0F;
    int filter = (hdr >> 2) & 0x03;
    int flags = hdr & 0x03;

    // 解码 16 个半字节（每字节高半字节在前，将 filter 分支外提到循环外）
    int old = x.old, older = x.older;
    auto decodeSample = [&](int s) -> int {
        return (shift <= 12) ? ((s << shift) >> 1) : (((s >> 3) << 12) >> 1);
    };
    int raw16[16];
    for (int i = 0; i < 8; i++) {
        const u8 byte = aram[(base + 1 + i) & 0xFFFF];
        const int hi = (int)(byte >> 4);
        const int lo = (int)(byte & 0x0F);
        raw16[i * 2]     = decodeSample(hi >= 8 ? hi - 16 : hi);
        raw16[i * 2 + 1] = decodeSample(lo >= 8 ? lo - 16 : lo);
    }
    switch (filter) {
    case 0:
        for (int k = 0; k < 16; ++k) {
            const int out = Clamp15(raw16[k]);
            older = old; old = out; x.bufp[k] = out;
        }
        break;
    case 1:
        for (int k = 0; k < 16; ++k) {
            const int out = Clamp15(raw16[k] + old + ((-old) >> 4));
            older = old; old = out; x.bufp[k] = out;
        }
        break;
    case 2:
        for (int k = 0; k < 16; ++k) {
            const int out = Clamp15(raw16[k] + 2 * old + ((-3 * old) >> 5) - older + (older >> 4));
            older = old; old = out; x.bufp[k] = out;
        }
        break;
    default:
        for (int k = 0; k < 16; ++k) {
            const int out = Clamp15(raw16[k] + 2 * old + ((-13 * old) >> 6) - older + ((3 * older) >> 4));
            older = old; old = out; x.bufp[k] = out;
        }
        break;
    }
    x.old = old;
    x.older = older;

    // 下一块地址 / 循环
    if (flags == 1 || flags == 3) {
        x.brrAddr = x.loopAddr;
        x.endx = true;
        if (flags == 1) { x.phase = 3; x.env = 0; }     // End+Mute
    } else {
        x.brrAddr = (base + 9) & 0xFFFF;
    }
    x.bufPos = 0;
}

void SDSP::StepEnvelope(int ch)
{
    Voice& x = v[ch];
    const u8 adsr1 = reg[(ch << 4) | 0x05];
    const u8 adsr2 = reg[(ch << 4) | 0x06];
    const u8 gain  = reg[(ch << 4) | 0x07];

    int rate = 0, step = 0;
    if (x.phase == 3) {                                   // Release
        rate = 31;
        step = -8;
    } else if (adsr1 & 0x80) {                            // ADSR
        if (x.phase == 0) {                               // Attack
            int n = adsr1 & 0x0F;
            rate = n * 2 + 1;
            step = (rate == 31) ? 1024 : 32;
        } else if (x.phase == 1) {                        // Decay
            int n = (adsr1 >> 4) & 0x07;
            rate = n * 2 + 16;
            step = -(((x.env - 1) >> 8) + 1);
        } else {                                          // Sustain
            int n = adsr2 & 0x1F;
            rate = n;
            step = -(((x.env - 1) >> 8) + 1);
        }
    } else {                                              // GAIN
        if (gain & 0x80) {
            rate = gain & 0x1F;
            switch ((gain >> 5) & 3) {
            case 0: step = -32; break;
            case 1: step = -(((x.env - 1) >> 8) + 1); break;
            case 2: step = +32; break;
            default: step = (x.env < 0x600) ? +32 : +8; break;
            }
        } else {
            x.env = Clamp11((gain & 0x7F) * 16);          // Direct Gain
            return;
        }
    }

    const int per = kRate[rate & 0x1F];
    if (per <= 0) return;                                  // 00h = Stop
    if (++x.envCnt >= per) {
        x.envCnt = 0;
        x.env = Clamp11(x.env + step);
    }

    // 相位迁移（ADSR）
    if ((adsr1 & 0x80) && x.phase < 3) {
        if (x.phase == 0 && x.env >= 0x7E0) { x.phase = 1; if (x.env >= 0x800) x.env = 0x7FF; }
        else if (x.phase == 1) {
            int boundary = (((adsr2 >> 5) & 0x07) + 1) * 0x100;
            if (x.env <= boundary) x.phase = 2;
        }
    }
}

int SDSP::Gauss(int ch, int frac)
{
    // ★ 第 112 轮：按 fullsnes「4-Point Gaussian Interpolation」原文实现。
    //   i 取音高计数器的 bit4-11（这里就是 frac 的高 8 位）。
    const Voice& x = v[ch];
    const int i = (frac >> 4) & 0xFF;
    const int nNew    = x.bufp[x.bufPos & 15];
    const int nOld    = x.bufp[(x.bufPos + 15) & 15];
    const int nOlder  = x.bufp[(x.bufPos + 14) & 15];
    const int nOldest = x.bufp[(x.bufPos + 13) & 15];

    // ★ R1440：每次乘加加半再移位，避免负数四舍五入时系统性偏低
    int out = (kGaussTab[0x0FF - i] * nOldest + 512) >> 10;
    out    += (kGaussTab[0x1FF - i] * nOlder  + 512) >> 10;
    out    += (kGaussTab[0x100 + i] * nOld    + 512) >> 10;
    out    += (kGaussTab[0x000 + i] * nNew    + 512) >> 10;
    out = (out + 1) >> 1;                 // 16 位结果 → 15 位（四舍五入）
    // 原文说明四项之和会在 7FFh..801h 抖动，超过 800h 时可能溢出；
    // 这里按 15 位饱和处理（不逐次复刻加法溢出，见 r112 报告「已知简化」）。
    if (out >  0x3FFF) out =  0x3FFF;
    if (out < -0x4000) out = -0x4000;
    return out;
}

void SDSP::Sample()
{
    // ---- 噪声（15 位 LFSR，时钟来自 FLG 低 5 位）----
    {
        int rate = reg[0x6C] & 0x1F;
        const int per = kRate[rate];
        if (per <= 0) { noiseCnt = 0; }
        else if (++noiseCnt >= per) {
            noiseCnt = 0;
            int fb = ((noiseLfsr & 1) ^ ((noiseLfsr >> 1) & 1)) & 1;
            noiseLfsr = (noiseLfsr >> 1) | (fb << 14);
            noiseLevel = (noiseLfsr & 1) ? -0x4000 : 0x3FFF;
        }
    }

    int mixL = 0, mixR = 0;
    int voiceEchoL = 0, voiceEchoR = 0;   // ★ 第 112 轮：EON 声道的干声之和
    const u8 pmon = reg[0x2D], non = reg[0x3D], eon = reg[0x4D];
    for (int c = 0; c < 8; c++) {
        Voice& x = v[c];
        StepEnvelope(c);

        // 音高推进：每输出样本前进 pitch/1000h 个 BRR 样本
        const int rbase = c << 4;
        int pitch = (reg[rbase | 0x02] | ((reg[rbase | 0x03] & 0x3F) << 8)) & 0x3FFF;

        if (c > 0 && (pmon & (1 << c))) {
            int factor = (v[c - 1].lastOut >> 4) + 0x400;
            if (factor < 0) factor = 0;
            if (factor > 0x7FF) factor = 0x7FF;
            pitch = (pitch * factor) >> 10;
        }
        x.frac += pitch;
        if (__builtin_expect(x.frac >= 0x1000, 0)) {
            do {
                x.frac -= 0x1000;
                x.bufPos++;
                if (x.bufPos >= 16) DecodeBlock(c);
            } while (x.frac >= 0x1000);
        }

        if (x.env == 0) {
            x.lastOut = 0;
            continue;
        }
        const int s0 = (non & (1 << c)) ? noiseLevel : Gauss(c, x.frac);
        // 包络（11 位）缩放，得到 15 位
        const int s = (s0 * x.env) >> 11;
        x.lastOut = s;

        const int voll = (s8)reg[rbase | 0x00];
        const int volr = (s8)reg[rbase | 0x01];
        const int outVL = (s * voll) >> 7;
        const int outVR = (s * volr) >> 7;
        mixL += outVL;
        mixR += outVR;
        if (eon & (1 << c)) { voiceEchoL += outVL; voiceEchoR += outVR; }
    }

    // 主音量（8 位有符号）
    const int mvL = (s8)reg[0x0C], mvR = (s8)reg[0x1C];
    mixL = (mixL * mvL) >> 7;
    mixR = (mixR * mvR) >> 7;

    // ---- 回声：8 抽头 FIR + 反馈（★ 第 112 轮按原文重写）----
    //   缓冲区条目 = 4 字节：[L 低 7 位<<1][L 高 8 位][R 低 7 位<<1][R 高 8 位]
    //   FIR 系数 = 0Fh/1Fh/.../7Fh 共 8 个；EVOL 2Ch/3Ch 调整后混入主输出；
    //   EFB 0Dh 决定回声输出回灌到回声输入的比例。
    if (!(reg[0x6C] & 0x20) && aram) {
        const int edl = reg[0x7D] & 0x0F;
        const u32 base = (u32)(reg[0x6D] & 0xFF) << 8;
        const u32 size = (u32)(edl ? edl * 0x800 : 4);
        const u32 ep = (u32)echoPtr;
        const u32 ai = (ep < size) ? ep : (ep % size);
        const u32 a = (base + ai) & 0xFFFF;
        const u32 a0 = a, a1 = (a + 1) & 0xFFFF, a2 = (a + 2) & 0xFFFF, a3 = (a + 3) & 0xFFFF;

        const int eL = (s16)(((aram[a0] & 0xFE) | (aram[a1] << 8)));
        const int eR = (s16)(((aram[a2] & 0xFE) | (aram[a3] << 8)));

        echoHist[echoIdx][0] = eL;             // 最新一个回声样本进历史
        echoHist[echoIdx][1] = eR;
        int firL = 0, firR = 0;
        for (int k = 0; k < 8; k++) {
            const int tap = (echoIdx - k + 8) & 7;
            const int coef = (s8)reg[0x0F + (k << 4)];
            firL += (echoHist[tap][0] * coef) >> 7;
            firR += (echoHist[tap][1] * coef) >> 7;
        }
        firL = firL < -0x8000 ? -0x8000 : (firL > 0x7FFF ? 0x7FFF : firL);
        firR = firR < -0x8000 ? -0x8000 : (firR > 0x7FFF ? 0x7FFF : firR);

        mixL += ((s8)reg[0x2C] * firL) >> 7;   // EVOL 混入主输出
        mixR += ((s8)reg[0x3C] * firR) >> 7;

        const int efb = (s8)reg[0x0D];
        const int wL = Clamp15(voiceEchoL + ((firL * efb) >> 7));
        const int wR = Clamp15(voiceEchoR + ((firR * efb) >> 7));
        aram[a0] = (u8)((wL >> 1) & 0xFE);
        aram[a1] = (u8)((wL >> 8) & 0xFF);
        aram[a2] = (u8)((wR >> 1) & 0xFE);
        aram[a3] = (u8)((wR >> 8) & 0xFF);
        echoIdx = (echoIdx + 1) & 7;
        const u32 nextEp = ai + 4u;
        echoPtr = (int)((nextEp < size) ? nextEp : 0u);
    }

    // MUTE（FLG.6）与最终钳位
    if (reg[0x6C] & 0x40) { mixL = mixR = 0; }
    mixL = mixL < -0x8000 ? -0x8000 : (mixL > 0x7FFF ? 0x7FFF : mixL);
    mixR = mixR < -0x8000 ? -0x8000 : (mixR > 0x7FFF ? 0x7FFF : mixR);
    outL = (s16)mixL;
    outR = (s16)mixR;
}
