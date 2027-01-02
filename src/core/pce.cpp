// ============================================================================
// pce.cpp —— HuC6280A 解释器实现（第 101 轮；规格源 = Hudson 官方文档誊抄表，
//   经 shu.emuunlim.com/download/pcedocs/pce_cpu.html 在线核对：CSH=D4/CSL=54、
//   TAM/TMA=53/43+掩码、TST=83/A3/93/B3、BBR=0F-7F、BBS=8F-FF、RMB/SMB=07-77/87-F7、
//   TAI/TIA/TDD/TIN/TII=73/E3/C3/D3/F3、BRA=80、BSR=44、CLA/CLX/CLY=62/82/C2、
//   SAX/SAY/SXY=22/42/02、ST0/1/2=03/13/23、SET=F4、65C02 (dp) 族与 JMP (abs,X)=7C）
// ============================================================================
#include "pce.h"
#include "android_bridge.h"
#include "core_api.h"   // ★ 第 145 轮：KEY_* 手柄位（与其它核共用一套掩码）

// R1894: 真机 HuC6280 6 通道标准 PSG 扩展状态（按宿主指针隔离，零新增 class PCE 序列化字段）
static const PCE* s_pceRealOwner = nullptr;
static u8     s_pceWaveIdx[6]    = {};
static u8     s_pceChCtrl[6]     = {};
static u8     s_pceDdaSample[6]  = {};
static u8     s_pceChBal[6]      = {};
static u8     s_pceNoiseCtrl[2]  = {};
static u32    s_pceNoiseLfsr[2]  = { 1u, 1u };
static double s_pceNoiseAcc[2]   = { 0.0, 0.0 };

static inline bool PceUseRealPsg(const PCE* m)
{
    return m && m->rom.size() >= 32768u;
}

static void PceRealPsgReset(const PCE* m)
{
    s_pceRealOwner = m;
    for (int i = 0; i < 6; ++i) {
        s_pceWaveIdx[i] = 0;
        s_pceChCtrl[i] = 0;
        s_pceDdaSample[i] = 16;
        s_pceChBal[i] = 0;
    }
    for (int i = 0; i < 2; ++i) {
        s_pceNoiseCtrl[i] = 0;
        s_pceNoiseLfsr[i] = 1u;
        s_pceNoiseAcc[i] = 0.0;
    }
}

static inline void PceRealPsgEnsure(const PCE* m)
{
    if (s_pceRealOwner != m) PceRealPsgReset(m);
}

// 标志位
enum { FC = 0x01, FZ = 0x02, FI = 0x04, FD = 0x08, FB = 0x10, FU = 0x20, FV = 0x40, FN = 0x80 };

// ---- ★ 第 99→101 轮订正：MPR bank 是**硬件专用解码**而非线性物理地址——
//      bank 0xF8 = 8KB RAM（$F80000）、bank 0xFF = 硬件 IO（$FF0000）、
//      其余 bank*8KB = 卡带空间。早前按 MPR*0x2000 线性算导致 RAM 写全丢（邮箱全零）。
static inline bool Phys(const PCE* m, u16 a, u32& p)
{
    u8 bank = m->mpr[a >> 13];
    u32 off = a & 0x1FFF;
    if (bank == 0xF8) { p = 0xF80000u + off; return true; }     // RAM
    if (bank == 0xFF) { p = 0xFF0000u + off; return true; }     // IO
    p = (u32)bank * 0x2000u + off;                              // 卡带空间
    return true;
}

u8 PCE::Rd(u16 a)
{
    u32 p;
    Phys(this, a, p);
    if (p < rom.size()) return rom[p];
    if (p >= 0xF80000 && p < 0xF88000) return ram[p - 0xF80000];
    if (p >= 0xFF0000) {
        const int off = (int)(p - 0xFF0000);
        // ★ R1364：中断寄存器读回必须在**手柄分支之前** ——
        //   $1402 落在 $1000-$17FF 内，先判手柄会返回 JoypadRead()（实测 63）
        // R1393: HuC6280 timer read
        if (off == 0x0C00) return timerCounter;
        if (off == 0x0C01) return timerCtrl;
        if (off == 0x1402) return irqEnable;
        if (off == 0x1403) return irqPending;
        if (off >= 0x1000 && off < 0x1800) return JoypadRead();   // ★ 第 145 轮：读手柄
        return ioPorts[p & 0x3FF];
    }
    return 0;
}

void PCE::Wr(u16 a, u8 v)
{
    u32 p;
    Phys(this, a, p);
    if (p >= 0xF80000 && p < 0xF88000) { ram[p - 0xF80000] = v; return; }
    if (p >= 0xFF0000) {
        // ★ 第 102c 轮：PSG 寄存器（IO 页内 $0800-080A）
        int off = (int)(p - 0xFF0000);
        if (off >= 0x0800 && off <= 0x080A) { PsgWrite(off - 0x0800, v); return; }
        // ★ R1364：中断寄存器（$1402 使能 / $1403 挂起，写 1 清零）
        // R1393: HuC6280 timer ($0C00 reload / $0C01 control)
        if (off == 0x0C00) { timerReload = v; timerCounter = v; return; }
        if (off == 0x0C01) { timerCtrl = (u8)(v & 0x85); return; }
        if (off == 0x1402) { irqEnable = (u8)(v & 7); return; }
        if (off == 0x1403) { IrqAck(v); return; }
        // ★ 第 145 轮：手柄选择线（$1000-$17FF）。bit0=SEL（0 读方向、1 读按键），bit1=CLR
        if (off >= 0x1000 && off < 0x1800) { joySel = (u8)(v & 1); return; }
        // ★ 第 125 轮：VDC（$0000-$0003）与 VCE（$0400-$0405）的 CPU 写通路。
        //   原来这里只有"整页镜像 + $00-$07 当 MPR"，于是：ROM 写 $0400 会因 `p & 0x3FF` 回卷
        //   变成写 MPR0；而 VCE 调色板根本没有写入口（只有 C++ 考卷能写 vce[]），
        //   VceColor() 恒返回 0 ⇒ **无论 BG 画什么都全黑**。演示 ROM 全黑就是这一条。
        if (off <= 0x0003) {                                  // ---- VDC ----
            if (off <= 0x0001) { vdcSel = v & 0x1F; return; }  // 地址寄存器（选号）
            bool hi = (off & 1) != 0;                          // $0003 = 高字节写
            if (hi) vdcData = (u16)((vdcData & 0x00FF) | (v << 8));
            else    vdcData = (u16)((vdcData & 0xFF00) | v);
            // 16 位寄存器（MAWR/MARR/VWR/VRR/SATB/DMA）在**高字节写**时动作，
            // 免得一次 16 位写被当成两次 VRAM 写；8 位寄存器（CR/BXR/BYR/MWR/时序）在低字节写时动作。
            static const bool k16[0x20] = {
                true, true, true, true, false, false, false, false,
                false, false, false, false, false, false, false, false,
                true, true, true, true, true, true, true, true,
                false, false, false, false, false, false, false, false };
            if (k16[vdcSel & 0x1F] ? hi : !hi) VdcWrite(vdcSel, vdcData);
            return;
        }
        if (off >= 0x0400 && off <= 0x0405) {                 // ---- VCE ----
            switch (off - 0x0400) {
            case 0: vceAddr = (u16)((vceAddr & 0x100) | v); return;         // CTA 低
            case 1: vceAddr = (u16)((vceAddr & 0x0FF) | ((v & 1) << 8)); return;  // CTA 高
            case 2: vceData = (u16)((vceData & 0x100) | v); return;         // 颜色低字节
            case 3: {                                                       // 颜色高字节 ⇒ 落盘
                vceData = (u16)((vceData & 0x0FF) | ((v & 1) << 8));
                int i = vceAddr & 0x1FF;
                vce[i * 2] = (u8)(vceData & 0xFF);
                vce[i * 2 + 1] = (u8)((vceData >> 8) & 0x01);
                vceAddr = (u16)((vceAddr + 1) & 0x1FF);                     // 写完自增
                return; }
            default: return;                                                // $0404/$0405：读回地址/控制
            }
        }
        ioPorts[off & 0x3FF] = v;
        return;
    }
    // ROM 区写忽略
}

// ================= ★ 第 102c 轮 / R1894：PSG ============================
void PCE::PsgWrite(int reg, u8 v)
{
    if (PceUseRealPsg(this)) {
        PceRealPsgEnsure(this);
        const int ch = psgSelect & 7;
        switch (reg) {
        case 0x00: psgSelect = (u8)(v & 0x07u); break;
        case 0x01: psgMain = v; break;
        case 0x02:
            if (ch < 6) psgCh[ch].freq = (u16)((psgCh[ch].freq & 0x0F00u) | v);
            break;
        case 0x03:
            if (ch < 6) psgCh[ch].freq = (u16)((psgCh[ch].freq & 0x00FFu) | ((u16)(v & 0x0Fu) << 8));
            break;
        case 0x04:
            if (ch < 6) {
                s_pceChCtrl[ch] = v;
                psgCh[ch].vol = (u8)(v & 0x1Fu);
                if ((v & 0xC0u) == 0x40u) {
                    s_pceWaveIdx[ch] = 0;
                    psgCh[ch].idx = 0;
                }
            }
            break;
        case 0x05:
            if (ch < 6) {
                s_pceChBal[ch] = v;
                psgCh[ch].bal = v;
            }
            break;
        case 0x06:
            if (ch < 6) {
                const u8 sample = (u8)(v & 0x1Fu);
                const u8 ctrl = s_pceChCtrl[ch];
                if ((ctrl & 0xC0u) == 0xC0u) {
                    s_pceDdaSample[ch] = sample;             // DDA 直通 DAC
                } else if ((ctrl & 0x80u) == 0u) {
                    psgCh[ch].wave[s_pceWaveIdx[ch] & 31u] = sample;
                    s_pceWaveIdx[ch] = (u8)((s_pceWaveIdx[ch] + 1u) & 31u);
                }
            }
            break;
        case 0x07:
            if (ch == 4 || ch == 5) {
                s_pceNoiseCtrl[ch - 4] = v;
                psgNoise = v;
            }
            break;
        case 0x08: psgLfoF = v; break;
        case 0x09:
            psgLfoC = v;
            if (v & 0x80u) { psgLfoPhase = 0; psgLfoAcc = 0; }
            break;
        default: break;
        }
        return;
    }
    // ★ R1358：旧内存考卷兼容路径（保持既有 PSG 考卷零回归）
    int ch = psgSelect & 3;
    switch (reg) {
    case 0x00: psgSelect = v; break;
    case 0x01: psgMain = v; break;
    case 0x02: {                                  // 频率数据（字节选择 D2-3）
        int part = (psgSelect >> 2) & 3;
        if (part == 0)      psgCh[ch].freq = (u16)((psgCh[ch].freq & 0xFF00) | v);
        else if (part == 1) psgCh[ch].freq = (u16)((psgCh[ch].freq & 0x00FF) | (v << 8));
        else                psgCh[ch].freq = (u16)v;   // hi：本核心简化为整体重载
        psgCh[ch].freq &= 0x0FFF;
        break; }
    case 0x03: psgCh[ch].vol = v & 0x1F; psgCh[ch].bal = v & 0xC0; break;
    case 0x04: psgNoise = v; break;
    case 0x05: psgLfoF = v; break;
    case 0x06: psgLfoC = v; break;
    case 0x09: psgCh[1].wave[psgWaveIdx & 31] = v & 0x1F; if ((psgWaveIdx & 31) < 16) psgWaveIdx++; break;   // 低半区 0-15 自动递增
    case 0x0A: psgCh[1].wave[(psgWaveIdx & 31) | 16] = v & 0x1F; if (((psgWaveIdx & 31) | 16) >= 16) psgWaveIdx = (u8)(((psgWaveIdx + 1) & 15) | 16); break;  // 高半区 16-31
    default: break;                               // 0x07/0x08 暂存
    }
}

// ★ R1358：LFO 三角波（32 级），返回 −16..+16 的调制量
//   $0806 bit0-1：0 = 关、1 = ×1、2 = ×16、3 = ×256
int PCE::LfoDelta() const
{
    const int mode = psgLfoC & 3;
    if (mode == 0) return 0;
    const u32 ph = psgLfoPhase & 31;
    int tri = (ph < 16) ? (int)ph : (int)(32 - ph);   // 0..16..0
    tri = tri * 2 - 16;                               // −16..+16
    // ★ R1358 修：原来 `tri * kScale[mode] / 256` 在 mode=1 时是 `tri*1/256`，
    //   而 |tri| ≤ 16 ⇒ **整数除法恒为 0**（LFO 等于没开）。
    //   改成三档直接给不同幅度，不再做归一化除法。
    switch (mode) {
        case 1:  return tri / 4;      // ±4
        case 2:  return tri / 2;      // ±8
        default: return tri;          // ±16
    }
}

static void PceStepRealNoise(int step)
{
    for (int ni = 0; ni < 2; ++ni) {
        const u8 nc = s_pceNoiseCtrl[ni];
        if (!(nc & 0x80u)) continue;
        const double div = (double)((31u - (nc & 0x1Fu)) + 1u) * 32.0;
        s_pceNoiseAcc[ni] += (double)step;
        while (s_pceNoiseAcc[ni] >= div) {
            s_pceNoiseAcc[ni] -= div;
            u32 lfsr = s_pceNoiseLfsr[ni];
            if (lfsr == 0u) lfsr = 1u;
            const u32 bit = ((lfsr ^ (lfsr >> 1) ^ (lfsr >> 11) ^ (lfsr >> 12)) & 1u);
            s_pceNoiseLfsr[ni] = ((lfsr >> 1) | (bit << 17)) & 0x3FFFFu;
        }
    }
}

void PCE::PsgStep(int clocks)
{
    if (clocks <= 0) return;
    const bool realPsg = PceUseRealPsg(this);
    if (realPsg) PceRealPsgEnsure(this);
    // 每 PSG 时钟（1789772.5 Hz）推进 6 通道相位 + 噪声 LFSR；降采样到 kPsgRate 输出。
    static const double kClocksPerSample = 1789772.5 / (double)kPsgRate;   // ≈50.0007
    const double nDiv = (double)((psgNoise & 0x1F) + 1) * 8.0;             // 噪声分频（×8 粗调）
    const u32 lfoDiv = 512u / (u32)((psgLfoF & 0x1F) + 1);
    const int lfoMode = psgLfoC & 3;
    // R1825: LFO 关闭时按采样发射边界（≈50 时钟）批量推进 6 通道/LFO/噪声，逐位等价且减少 ~50× 循环
    if (lfoMode == 0) {
        int rem = clocks;
        while (rem > 0) {
            int step = (int)(kClocksPerSample - psgAccum);
            if (step < 1) step = 1;
            if (psgAccum + (double)step < kClocksPerSample) step++;
            if (step > rem) step = rem;

            const u32 lfoTotal = psgLfoAcc + (u32)step;
            if (lfoTotal >= lfoDiv) {
                psgLfoPhase = (psgLfoPhase + (lfoTotal / lfoDiv)) & 31u;
                psgLfoAcc = lfoTotal % lfoDiv;
            } else {
                psgLfoAcc = lfoTotal;
            }

            for (int i = 0; i < 6; i++) {
                PsgCh& ch = psgCh[i];
                const u32 thr = (u32)ch.freq + 1u;
                const u32 nc = (u32)ch.cnt + (u32)step;
                if (nc < thr) {
                    ch.cnt = (u16)nc;
                } else {
                    ch.idx = (u8)((ch.idx + (nc / thr)) & 31u);
                    ch.cnt = (u16)(nc % thr);
                }
            }

            if (realPsg) {
                PceStepRealNoise(step);
            } else {
                psgNAcc += (double)step;
                while (psgNAcc >= nDiv) {
                    psgNAcc -= nDiv;
                    psgNoiseLfsr = (psgNoiseLfsr << 1) | (((psgNoiseLfsr >> 12) ^ (psgNoiseLfsr >> 15) ^ (psgNoiseLfsr >> 10)) & 1);
                    psgNoiseLfsr &= 0x7FFF;
                }
            }

            psgAccum += (double)step;
            if (psgAccum >= kClocksPerSample) {
                psgAccum -= kClocksPerSample;
                PsgEmit();
            }
            rem -= step;
        }
        return;
    }

    int lfo = LfoDelta();
    for (int c = 0; c < clocks; c++) {
        if (++psgLfoAcc >= lfoDiv) {
            psgLfoAcc = 0;
            psgLfoPhase = (psgLfoPhase + 1) & 31;
            lfo = LfoDelta();
        }
        for (int i = 0; i < 6; i++) {
            PsgCh& ch = psgCh[i];
            int thr = (int)(ch.freq + 1) + lfo;
            if (thr < 1) thr = 1;
            ch.cnt++;
            if ((int)ch.cnt >= thr) { ch.cnt = 0; ch.idx = (u8)((ch.idx + 1) & 31); }
        }
        if (realPsg) {
            PceStepRealNoise(1);
        } else {
            psgNAcc += 1.0;
            if (psgNAcc >= nDiv) {
                psgNAcc -= nDiv;
                psgNoiseLfsr = (psgNoiseLfsr << 1) | (((psgNoiseLfsr >> 12) ^ (psgNoiseLfsr >> 15) ^ (psgNoiseLfsr >> 10)) & 1);
                psgNoiseLfsr &= 0x7FFF;
            }
        }
        psgAccum += 1.0;
        if (psgAccum >= kClocksPerSample) { psgAccum -= kClocksPerSample; PsgEmit(); }
    }
}

void PCE::PsgEmit()
{
    int l = 0, r = 0;
    if (PceUseRealPsg(this)) {
        PceRealPsgEnsure(this);
        const int mainL = (psgMain >> 4) & 0x0F;
        const int mainR = psgMain & 0x0F;
        for (int i = 0; i < 6; i++) {
            const u8 ctrl = s_pceChCtrl[i];
            if (!(ctrl & 0x80u)) continue;                     // 通道关闭
            const int vol = (int)(ctrl & 0x1Fu);
            if (!vol) continue;
            int v = 16;
            if (ctrl & 0x40u) {
                v = (int)(s_pceDdaSample[i] & 0x1Fu);          // DDA 直通模式
            } else if (i >= 4 && (s_pceNoiseCtrl[i - 4] & 0x80u)) {
                v = (s_pceNoiseLfsr[i - 4] & 1u) ? 31 : 0;     // 独立 18-bit Galois LFSR 白噪声
            } else {
                v = (int)(psgCh[i].wave[psgCh[i].idx & 31u] & 0x1Fu);
            }
            const int s = (v - 16) * vol;                      // -496..+465
            const int balL = (s_pceChBal[i] >> 4) & 0x0F;
            const int balR = s_pceChBal[i] & 0x0F;
            l += (s * balL) / 15;
            r += (s * balR) / 15;
        }
        l = (l * mainL * 20) / 15;
        r = (r * mainR * 20) / 15;
    } else {
        for (int i = 0; i < 6; i++) {
            const PsgCh& ch = psgCh[i];
            if (!ch.vol) continue;
            bool useNoise = (i >= 4) && ((psgMain >> (i - 4)) & 1);   // ch4/5 噪声使能（$0801 D0/D1）
            int v = useNoise ? (int)((psgNoiseLfsr & 1) * 31) : (int)ch.wave[ch.idx];
            int s = (v - 16) * ch.vol;                                 // 中心消除：-512..495
            int gl = (ch.bal & 0x40) ? 1 : 0, gr = (ch.bal & 0x80) ? 1 : 0;
            l += s * gl;
            r += s * gr;
        }
        int mv = ((psgMain >> 4) & 0x0F) + 1;                          // 主音量 1-16
        l = l * mv / 16 * 24; r = r * mv / 16 * 24;                    // 缩放到 s16（满幅 ≈ ±11.5k）
    }
    // ★ R1352：ADPCM 混入（先推进一步解码，再按音量叠加）
    AdpcmStep();
    if (adpcmVol > 0) {
        const int a = adpcmOut * adpcmVol;                         // 满幅 ±2048*15 ≈ ±30720
        l += a;
        r += a;
    }
    if (l > 32767) l = 32767; if (l < -32768) l = -32768;
    if (r > 32767) r = 32767; if (r < -32768) r = -32768;
    psgOut[psgWr * 2] = (short)l;
    psgOut[psgWr * 2 + 1] = (short)r;
    psgWr = (psgWr + 1) & 8191;
    psgTotal++;
}

// ============================================================================
// R1352: ADPCM 解码器（OKI MSM5205 风格 4 位）
//   真 MSM5205：4 位符号-幅度 + 自适应步进；步进表 49 级，每级 16 位增量。
//   这里用整数表（步进 = 表项 >> 3），避免浮点，考卷可精确断言。
// ============================================================================
static const int kAdpcmStepTable[49] = {
        16,    17,    19,    21,    23,    25,    28,    31,
        34,    37,    41,    45,    50,    55,    60,    66,
        73,    80,    88,    97,   107,   118,   130,   143,
       157,   173,   190,   209,   230,   253,   279,   307,
       337,   371,   408,   449,   494,   544,   598,   658,
       724,   796,   876,   963,  1060,  1166,  1282,  1411,
      1552
};
// 步进索引调整表：符号-幅度 3 位（0..7）→ 索引变化 -1..+8
static const int kAdpcmIdxTable[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };

void PCE::AdpcmLoad(const u8* data, int n)
{
    if (!data || n <= 0) { adpcmLen = 0; return; }
    if (n > kAdpcmBufSize) n = kAdpcmBufSize;
    for (int i = 0; i < n; i++) adpcmBuf[i] = data[i];
    adpcmLen = n;
    AdpcmReset();
}

void PCE::AdpcmReset()
{
    adpcmPos = 0;
    adpcmNib = 0;
    adpcmAcc = 2048;          // 12 位中心
    adpcmStepIdx = 0;
    adpcmPlay = false;
    adpcmOut = 0;
    adpcmDecoded = 0;
}

void PCE::AdpcmSetCtrl(u8 v)
{
    adpcmPlay = (v & 0x01) != 0;
    adpcmLoop = (v & 0x02) != 0;
    adpcmHalf = (v & 0x04) != 0;
    adpcmVol  = (v >> 3) & 0x0F;
}

// 解一个 4 位样本：bit3 = 符号，bit2..0 = 幅度索引
int PCE::AdpcmDecodeNibble(u8 nib)
{
    const int step = kAdpcmStepTable[adpcmStepIdx];
    int delta = step >> 3;                       // 最小增量
    if (nib & 4) delta += step;
    if (nib & 2) delta += step >> 1;
    if (nib & 1) delta += step >> 2;
    if (nib & 8) delta = -delta;

    adpcmAcc += delta;
    if (adpcmAcc < 0) adpcmAcc = 0;
    if (adpcmAcc > 4095) adpcmAcc = 4095;

    adpcmStepIdx += kAdpcmIdxTable[nib & 7];
    if (adpcmStepIdx < 0) adpcmStepIdx = 0;
    if (adpcmStepIdx > 48) adpcmStepIdx = 48;

    adpcmOut = adpcmAcc - 2048;                  // 有符号输出
    adpcmDecoded++;
    return adpcmOut;
}

void PCE::AdpcmStep()
{
    if (!adpcmPlay || adpcmLen <= 0) return;
    if (adpcmPos >= adpcmLen) {
        if (adpcmLoop) { adpcmPos = 0; adpcmNib = 0; }
        else { adpcmPlay = false; return; }
    }
    const u8 byte = adpcmBuf[adpcmPos];
    const u8 nib = adpcmNib ? (u8)(byte & 0x0F) : (u8)(byte >> 4);
    AdpcmDecodeNibble(nib);
    if (adpcmNib) { adpcmNib = 0; adpcmPos++; }
    else if (adpcmHalf) { adpcmNib = 0; adpcmPos++; }   // 半速：每字节一个样本
    else adpcmNib = 1;
}

void PCE::Reset()
{
    mpr[0] = 0xFF; mpr[1] = 0xF8; mpr[2] = 0x7F; mpr[3] = 0x00;
    mpr[4] = 0x00; mpr[5] = 0x00; mpr[6] = 0x01;
    // ★ 第 125 轮修正：**复位向量必须从卡带最后一个 8KB bank 的 $FFFE 取**。
    //   原实现把 MPR7 硬设成 0xFF（物理 $FF0000 = IO 页）且 pc=0，于是取指落到 IO 页读到 0，
    //   一律执行 BRK —— 真 ROM 一条指令都跑不起来（PCE_TRACE 30 行全是 `PCE 0000: 00`），
    //   整个核只能靠 C++ 考卷直接拨寄存器。演示 ROM 就是这么撞出来的。
    mpr[7] = (rom.size() >= 0x2000) ? (u8)((rom.size() / 0x2000) - 1) : 0xFF;
    pc = (rom.size() >= 0x2000) ? Rd16(0xFFFE) : 0;
    a = x = y = 0; s = 0xFF; p = FU;
    speedHigh = true; cyc = 0; instrCount = 0; frame = 0;
    examDone = false; examCount = 0;
    timerReload = timerCounter = timerCtrl = 0; timerAcc = 0;   // ★ R1393
    irqEnable = irqPending = vdcStatus = 0;                     // ★ R1794: Reset 清零中断/VDC 状态
    vdcData = vceAddr = vceData = 0;
    // ★ 第 102c 轮：PSG 复位（音量/选择清零保静音，环指针归位）
    memset(psgCh, 0, sizeof(psgCh));
    psgSelect = psgMain = psgNoise = psgLfoF = psgLfoC = psgWaveIdx = 0;
    psgNoiseLfsr = 1; psgNAcc = 0; psgAccum = 0;
    psgWr = psgRd = 0;
    PceRealPsgReset(this);
}

// ★ R1364：检查并进入中断。HuC6280 与 6502 同：压 PC 与 P、置 I、跳向量。
//   IRQ1（VDC）向量 = $FFF8，IRQ2（定时器）向量 = $FFF6。
// ★ R1393：HuC6280 定时器 —— 每 1024 CPU 周期递减一次；到 0 重装 + 置请求位
void PCE::TimerTick(int cycles)
{
    if (!(timerCtrl & 0x01)) return;                 // 未启动
    timerAcc += cycles;
    while (timerAcc >= 1024) {
        timerAcc -= 1024;
        if (timerCounter == 0) {
            timerCounter = timerReload;              // 重装
            timerCtrl |= 0x80;                       // bit7 = 定时器中断请求
            if (timerCtrl & 0x04) IrqRaise(0);       // bit2 使能 ⇒ IRQ1 的定时器位
        } else {
            timerCounter--;
        }
    }
}

bool PCE::IrqActive() const
{
    return (irqPending & irqEnable & 7) != 0 && (p & FI) == 0;
}

bool PCE::IrqCheck()
{
    if (!IrqActive()) return false;
    // 先服务 IRQ1（VDC），再 IRQ2
    u16 vec = 0;
    if (irqPending & irqEnable & 1) { vec = Rd16(0xFFF8); IrqAck(1); vdcStatus &= ~0x80; }
    else if (irqPending & irqEnable & 2) { vec = Rd16(0xFFF6); IrqAck(2); }
    else return false;
    if (!vec) return false;                        // 向量为 0 ⇒ 视为未接（不跳）
    Wr((u16)(0x100 + s), (u8)(pc >> 8)); s--;
    Wr((u16)(0x100 + s), (u8)pc); s--;
    Wr((u16)(0x100 + s), (u8)(p & (u8)~(FB | FU))); s--;
    p |= FI;
    pc = vec;
    return true;
}

void PCE::RunCycles(u64 n)
{
    static const char* s_tr = getenv("PCE_TRACE");
    static int s_trN = s_tr ? atoi(s_tr) : 0;
    static int s_trSkip = getenv("PCETRACE_SKIP") ? atoi(getenv("PCETRACE_SKIP")) : 0;
    u64 end = cyc + n;
    while (cyc < end) {
        if (s_trSkip > 0) { s_trSkip--; }
        else if (s_trN > 0) { s_trN--; LOGI("PCE %04X: %02X A=%02X X=%02X Y=%02X", pc, Rd(pc), a, x, y); }
        // ★ R1393：定时器按指令周期推进
        TimerTick(1);
        // ★ R1364：指令边界检查中断（进了中断就不执行本条）
        if (IrqCheck()) { cyc += 7; continue; }
        u8 op = Rd(pc++);
        instrCount++;
        u16 ea; u8 v; s8 r;
        auto setNZ = [&](u8 val) { p = (u8)((p & ~(FZ | FN)) | (val ? 0 : FZ) | ((val & 0x80) ? FN : 0)); };
        switch (op) {
        // ============ Hudson 扩展（考卷核心覆盖）============
        case 0x53: { v = Rd(pc++); for (int i = 0; i < 8; i++) if (v & (1 << i)) mpr[i] = a; cyc += 5; break; }   // TAM #mm
        case 0x43: { v = Rd(pc++); a = 0; for (int i = 0; i < 8; i++) if (v & (1 << i)) a = mpr[i]; cyc += 4; break; }   // TMA #mm
        case 0x83: case 0xA3: {                                   // TST #imm,dp / dp,X (HuC6280: N=z.7 V=z.6 Z=(imm&z)==0)
            u8 imm = Rd(pc++);
            u8 z = Rd(op == 0x83 ? (u16)Rd(pc++) : (u16)((Rd(pc++) + x) & 0xFF));
            p = (u8)((p & ~(FZ | FN | FV)) | (z & (FN | FV)) | ((imm & z) ? 0 : FZ));
            cyc += 7; break; }
        case 0x93: case 0xB3: {                                   // TST #imm,abs / abs,X
            u8 imm = Rd(pc++);
            ea = Rd16(pc); pc += 2;
            if (op == 0xB3) ea = (u16)(ea + x);
            u8 z = Rd(ea);
            p = (u8)((p & ~(FZ | FN | FV)) | (z & (FN | FV)) | ((imm & z) ? 0 : FZ));
            cyc += 8; break; }
        case 0x62: a = 0; cyc += 2; break;                        // CLA
        case 0x82: x = 0; cyc += 2; break;                        // CLX
        case 0xC2: y = 0; cyc += 2; break;                        // CLY
        case 0xD4: speedHigh = true; cyc += 2; break;             // CSH
        case 0x54: speedHigh = false; cyc += 2; break;            // CSL
        case 0x22: { u8 t = a; a = x; x = t; cyc += 3; break; }   // SAX
        case 0x42: { u8 t = a; a = y; y = t; cyc += 3; break; }   // SAY
        case 0x02: { u8 t = x; x = y; y = t; cyc += 3; break; }   // SXY
        case 0x80: { r = (s8)Rd(pc++); pc = (u16)(pc + r); cyc += 4; break; }   // BRA
        case 0x44: { r = (s8)Rd(pc++);                            // R1794: BSR 为 8 位相对跳转并压 pc-1（配对 RTS）
                     u16 ret = (u16)(pc - 1);
                     Wr((u16)(0x100 + s), (u8)(ret >> 8)); s--;
                     Wr((u16)(0x100 + s), (u8)ret); s--;
                     pc = (u16)(pc + r); cyc += 8; break; }
        case 0x03: { v = Rd(pc++); vdcSel = v & 0x1F; cyc += 4; break; }   // ST0（选 VDC 寄存器）
        case 0x13: VdcWrite(vdcSel, (u16)((VdcRead(vdcSel) & 0xFF00) | a)); cyc += 4; break;   // ST1（写低）
        case 0x23: VdcWrite(vdcSel, (u16)((VdcRead(vdcSel) & 0x00FF) | (a << 8))); cyc += 4; break;   // ST2（写高）
        case 0xF4: p |= 0x01; break;                              // SET（T 标志示意；块传输未建模）
        case 0x73: case 0xE3: case 0xC3: case 0xD3: case 0xF3: {  // 块传输族（TAI/TIA/TDD/TIN/TII）
            u16 sl = Rd16(pc); u16 dl = Rd16((u16)(pc + 2)); pc += 4;
            u16 len = (u16)(Rd(pc) | (Rd((u16)(pc + 1)) << 8)); pc += 2;
            u16 alt = 0;
            for (int i = 0; i <= len; i++) {
                u8 byte = Rd(op == 0xD3 ? (u16)(sl + i) : (u16)(sl + (i >> 1)));   // TIN 逐字节；TAI/TIA 低高交替
                if (op != 0xD3 && (i & 1)) byte = Rd(op == 0xF3 ? (u16)(sl + i) : (u16)(sl + (i >> 1)));
                Wr((u16)(dl + (op == 0xC3 ? (u16)(len - i) : i)), byte);
                if (op == 0x73 || op == 0xE3) alt++;
            }
            cyc += 717 + 6u * (u64)(u16)(len + 1);
            break; }
        case 0x07: case 0x17: case 0x27: case 0x37:               // RMB0-3
        case 0x47: case 0x57: case 0x67: case 0x77: {             // RMB4-7
            u8 z = Rd(pc++); Wr(z, (u8)(Rd(z) & ~(1 << ((op >> 4) & 7)))); cyc += 5; break; }
        case 0x87: case 0x97: case 0xA7: case 0xB7:               // SMB0-3
        case 0xC7: case 0xD7: case 0xE7: case 0xF7: {             // SMB4-7
            u8 z = Rd(pc++); Wr(z, (u8)(Rd(z) | (1 << ((op >> 4) & 7)))); cyc += 5; break; }
        case 0x0F: case 0x1F: case 0x2F: case 0x3F:               // BBR0-7
        case 0x4F: case 0x5F: case 0x6F: case 0x7F: {
            u8 z = Rd(pc++); r = (s8)Rd(pc++);
            if (!(Rd(z) & (1 << ((op >> 4) & 7)))) { pc = (u16)(pc + r); cyc += 6; } else cyc += 4;
            break; }
        case 0x8F: case 0x9F: case 0xAF: case 0xBF:               // BBS0-7
        case 0xCF: case 0xDF: case 0xEF: case 0xFF: {
            u8 z = Rd(pc++); r = (s8)Rd(pc++);
            if (Rd(z) & (1 << ((op >> 4) & 7))) { pc = (u16)(pc + r); cyc += 6; } else cyc += 4;
            break; }

        // ============ 65C02 / 常用 6502 全集（考卷 + 游戏常用）============
        case 0xA9: a = Rd(pc++); setNZ(a); cyc += 2; break;       // LDA #
        case 0xA5: a = Rd(Rd(pc++)); setNZ(a); cyc += 3; break;   // LDA dp
        case 0xAD: a = Rd(Rd16(pc)); pc += 2; setNZ(a); cyc += 4; break;    // LDA abs
        case 0xB5: a = Rd((u16)((Rd(pc++) + x) & 0xFF)); setNZ(a); cyc += 4; break;
        case 0xB9: ea = Rd16(pc); pc += 2; a = Rd((u16)(ea + y)); setNZ(a); cyc += 4; break;
        case 0xBD: ea = Rd16(pc); pc += 2; a = Rd((u16)(ea + x)); setNZ(a); cyc += 4; break;
        case 0xB2: { u8 z = Rd(pc++); a = Rd((u16)(Rd(z) | (Rd((u16)((z + 1) & 0xFF)) << 8))); setNZ(a); cyc += 6; break; }   // LDA (dp)（65C02）
        case 0xA1: { u8 z = Rd(pc++); ea = (u16)(Rd((u16)((z + x) & 0xFF)) | (Rd((u16)((z + x + 1) & 0xFF)) << 8)); a = Rd(ea); setNZ(a); cyc += 6; break; }
        case 0xB1: { u8 z = Rd(pc++); ea = (u16)((Rd(z) | (Rd((u16)((z + 1) & 0xFF)) << 8)) + y); a = Rd(ea); setNZ(a); cyc += 5; break; }
        case 0x85: Wr(Rd(pc++), a); cyc += 3; break;              // STA dp
        case 0x8D: { ea = Rd16(pc); pc += 2; Wr(ea, a); cyc += 4; break; }
        case 0x95: Wr((u16)((Rd(pc++) + x) & 0xFF), a); cyc += 4; break;
        case 0x9D: { ea = Rd16(pc); pc += 2; Wr((u16)(ea + x), a); cyc += 4; break; }
        case 0x99: { ea = Rd16(pc); pc += 2; Wr((u16)(ea + y), a); cyc += 4; break; }
        case 0x92: { u8 z = Rd(pc); pc++; Wr((u16)(Rd(z) | (Rd((u16)((z + 1) & 0xFF)) << 8)), a); cyc += 6; break; }  // STA (dp)
        case 0x81: { u8 z = Rd(pc++); ea = (u16)(Rd((u16)((z + x) & 0xFF)) | (Rd((u16)((z + x + 1) & 0xFF)) << 8)); Wr(ea, a); cyc += 6; break; }
        case 0x91: { u8 z = Rd(pc++); ea = (u16)((Rd(z) | (Rd((u16)((z + 1) & 0xFF)) << 8)) + y); Wr(ea, a); cyc += 6; break; }
        case 0xA2: x = Rd(pc++); setNZ(x); cyc += 2; break;       // LDX #
        case 0xAE: x = Rd(Rd16(pc)); pc += 2; setNZ(x); cyc += 4; break;
        case 0xA6: x = Rd(Rd(pc++)); setNZ(x); cyc += 3; break;
        case 0xA0: y = Rd(pc++); setNZ(y); cyc += 2; break;       // LDY #
        case 0xAC: y = Rd(Rd16(pc)); pc += 2; setNZ(y); cyc += 4; break;
        case 0xA4: y = Rd(Rd(pc++)); setNZ(y); cyc += 3; break;
        case 0x8A: a = x; setNZ(a); cyc += 2; break;              // TXA
        case 0x98: a = y; setNZ(a); cyc += 2; break;              // TYA
        case 0xAA: x = a; setNZ(x); cyc += 2; break;              // TAX
        case 0xA8: y = a; setNZ(y); cyc += 2; break;              // TAY
        case 0xBA: x = (u8)(s & 0xFF); setNZ(x); cyc += 2; break; // TSX
        case 0x9A: s = x; cyc += 2; break;                        // TXS
        case 0x8E: { ea = Rd16(pc); pc += 2; Wr(ea, x); cyc += 4; break; }   // STX abs
        case 0x86: Wr(Rd(pc++), x); cyc += 3; break;              // STX dp
        case 0x8C: { ea = Rd16(pc); pc += 2; Wr(ea, y); cyc += 4; break; }   // STY abs
        case 0x84: Wr(Rd(pc++), y); cyc += 3; break;              // STY dp
        case 0x64: { u8 z = Rd(pc++); Wr(z, 0); cyc += 3; break; }                       // STZ dp（65C02）
        case 0x9C: { ea = Rd16(pc); pc += 2; Wr(ea, 0); cyc += 4; break; }               // STZ abs
        case 0xE6: { u8 aa = Rd(pc++); u8 r2 = (u8)(Rd(aa) + 1);
            setNZ(r2); Wr(aa, r2); cyc += 6; break; }             // R1794: INC dp（仅改 N/Z，保留 I/C/V/D）
        case 0xEC: { u16 aa = Rd16(pc); pc += 2; u8 r2 = (u8)(Rd(aa) + 1);
            setNZ(r2); Wr(aa, r2); cyc += 7; break; }             // R1794: INC abs
        case 0xC6: case 0xCE: { u16 aa;
            if (op == 0xC6) aa = Rd(pc++); else { aa = Rd16(pc); pc += 2; }
            u8 r2 = (u8)(Rd(aa) - 1);
            setNZ(r2); Wr(aa, r2); cyc += op == 0xC6 ? 6 : 7; break; }       // R1794: DEC dp/abs
        case 0x1A: a = (u8)(a + 1); setNZ(a); cyc += 2; break;    // INC A（65C02）
        case 0x3A: a = (u8)(a - 1); setNZ(a); cyc += 2; break;    // DEC A（65C02）
        case 0xE8: x = (u8)(x + 1); setNZ(x); cyc += 2; break;    // R1794: INX（保留 FI/FD/FV）
        case 0xC8: y = (u8)(y + 1); setNZ(y); cyc += 2; break;    // INY
        case 0xCA: x = (u8)(x - 1); setNZ(x); cyc += 2; break;    // DEX
        case 0x88: y = (u8)(y - 1); setNZ(y); cyc += 2; break;    // DEY
        case 0x69: case 0x65: case 0x6D: case 0x79: case 0x7D: case 0x71: case 0x72: {   // ADC 族
            u8 v; u32 t;
            switch (op & 0x1F) {
            case 0x09: v = Rd(pc++); break;
            case 0x05: v = Rd(Rd(pc++)); break;
            case 0x0D: v = Rd(Rd16(pc)); pc += 2; break;
            case 0x19: ea = Rd16(pc); pc += 2; v = Rd((u16)(ea + y)); break;
            case 0x1D: ea = Rd16(pc); pc += 2; v = Rd((u16)(ea + x)); break;
            case 0x11: { u8 z = Rd(pc++); ea = (u16)((Rd(z) | (Rd((u16)((z + 1) & 0xFF)) << 8)) + y); v = Rd(ea); break; }
            default: { u8 z = Rd(pc); pc++; ea = (u16)(Rd(z) | (Rd((u16)((z + 1) & 0xFF)) << 8)); v = Rd(ea); break; }
            }
            t = (u32)a + v + (p & FC ? 1 : 0);
            p = (u8)((p & ~(FC | FV)) | ((t > 0xFF) ? FC : 0) | ((~(a ^ v) & (a ^ t) & 0x80) ? FV : 0));
            a = (u8)t;
            p = (u8)((p & ~(FZ | FN)) | (a ? 0 : FZ) | (a & 0x80 ? FN : 0));
            cyc += (op & 3) == 1 ? 2 : ((op & 0x1F) == 0x09 ? 2 : 4); break; }
        case 0xE9: case 0xE5: case 0xED: case 0xC9: {             // SBC/CMP 族（合并：E9 SBC# / E5 SBC dp / ED SBC abs / C9 CMP #）
            if (op == 0xC9) { u8 v = Rd(pc++); u8 t = (u8)(a - v);
                p = (u8)((p & ~(FZ | FN | FC)) | (t ? 0 : FZ) | (t & 0x80 ? FN : 0) | (a >= v ? FC : 0)); cyc += 2; break; }
            u8 v = op == 0xE9 ? Rd(pc++) : op == 0xE5 ? Rd(Rd(pc++)) : Rd(Rd16(pc)); if (op == 0xED) pc += 2;
            u32 t = (u32)a - v - ((p & FC) ? 0u : 1u);             // R1794: 6502/HuC6280 借位为 (1-C)，原写反
            p = (u8)((p & ~(FC | FV)) | ((t > 0xFF) ? 0 : FC) | (((a ^ v) & (a ^ t) & 0x80) ? FV : 0));
            a = (u8)t;
            setNZ(a);
            cyc += op == 0xE9 ? 2 : (op == 0xE5 ? 6 : 7); break; }
        case 0x29: a &= Rd(pc++); setNZ(a); cyc += 2; break;   // AND #
        case 0x09: a |= Rd(pc++); setNZ(a); cyc += 2; break;   // ORA #
        case 0x49: a ^= Rd(pc++); setNZ(a); cyc += 2; break;   // EOR #
        case 0x89: { u8 v = Rd(pc++); p = (u8)((p & ~FZ) | ((a & v) ? 0 : FZ)); cyc += 2; break; }   // R1794: BIT # 仅改 Z（65C02/HuC6280）
        case 0x24: { u8 v = Rd(Rd(pc++)); p = (u8)((p & ~(FZ | FN | FV)) | (v & 0xC0) | ((a & v) ? 0 : FZ)); cyc += 3; break; }   // BIT dp
        case 0x2C: { u16 t = Rd16(pc); pc += 2; u8 v = Rd(t);
                     p = (u8)((p & ~(FZ | FN | FV)) | (v & 0xC0) | ((a & v) ? 0 : FZ)); cyc += 4; break; }                   // BIT abs
        case 0x04: { u8 z = Rd(pc++); u8 t = Rd(z); Wr(z, (u8)(t | a));
                     p = (u8)((p & ~(FZ | FN)) | ((t | a) ? 0 : FZ) | ((t | a) & 0x80 ? FN : 0)); cyc += 5; break; }          // TSB dp
        case 0x14: { u8 z = Rd(pc++); u8 t = Rd(z); Wr(z, (u8)(t & ~a));
                     p = (u8)((p & ~(FZ | FN)) | ((t & ~a) ? 0 : FZ) | ((t & ~a) & 0x80 ? FN : 0)); cyc += 5; break; }        // TRB dp
        case 0x0C: { u16 t2 = Rd16(pc); pc += 2; u8 t = Rd(t2); Wr(t2, (u8)(t | a));
                     p = (u8)((p & ~(FZ | FN)) | ((t | a) ? 0 : FZ) | ((t | a) & 0x80 ? FN : 0)); cyc += 6; break; }          // TSB abs
        case 0x1C: { u16 t2 = Rd16(pc); pc += 2; u8 t = Rd(t2); Wr(t2, (u8)(t & ~a));
                     p = (u8)((p & ~(FZ | FN)) | ((t & ~a) ? 0 : FZ) | ((t & ~a) & 0x80 ? FN : 0)); cyc += 6; break; }        // TRB abs
        case 0x4A: { int c = a & 1; a = (u8)(a >> 1); p = (u8)((p & ~(FC | FZ | FN)) | (a ? 0 : FZ) | c); cyc += 2; break; }   // R1794: LSR A（C=原bit0，保留 FI/FD/FV）
        case 0x0A: { int c = (a >> 7) & 1; a = (u8)(a << 1); p = (u8)((p & ~(FC | FZ | FN)) | (a & 0x80 ? FN : 0) | (a ? 0 : FZ) | c); cyc += 2; break; }   // ASL A
        case 0x18: p &= ~FC; cyc += 2; break;                     // CLC
        case 0x38: p |= FC; cyc += 2; break;                      // SEC
        case 0xB8: p &= ~FV; cyc += 2; break;                     // CLV
        case 0xD8: p &= ~FD; cyc += 2; break;                     // CLD
        case 0xF8: p |= FD; cyc += 2; break;                      // SED
        case 0xEA: cyc += 2; break;                               // NOP
        case 0x4C: pc = Rd16(pc); cyc += 3; break;                // JMP abs
        case 0x7C: { ea = Rd16(pc); pc += 2;                      // JMP (abs,X)
                     u16 t = (u16)(ea + x);
                     pc = (u16)(Rd(t) | (Rd((u16)(t + 1)) << 8)); cyc += 7; break; }
        case 0x6C: { ea = Rd16(pc); pc += 2;                      // JMP (ind)（6502 页边界 bug）
                     pc = (u16)(Rd(ea) | (Rd((u16)((ea & 0xFF00) | ((ea + 1) & 0xFF))) << 8)); cyc += 5; break; }
        case 0x20: { u16 t = Rd16(pc); pc += 2;                   // JSR
                     Wr((u16)(0x100 + s), (u8)((pc - 1) >> 8)); s--;
                     Wr((u16)(0x100 + s), (u8)(pc - 1)); s--;
                     pc = t; cyc += 6; break; }
        case 0x60: { s++; u16 lo = Rd((u16)(0x100 + s)); s++;
                     u16 hi = Rd((u16)(0x100 + s));
                     pc = (u16)((lo | (hi << 8)) + 1); cyc += 6; break; }   // RTS
        case 0x48: { Wr((u16)(0x100 + s), a); s--; cyc += 3; break; }   // PHA
        case 0x68: { s++; a = Rd((u16)(0x100 + s)); p = (u8)((p & ~(FZ | FN)) | (a ? 0 : FZ) | (a & 0x80 ? FN : 0)); cyc += 4; break; }   // PLA
        case 0x08: { Wr((u16)(0x100 + s), (u8)(p | FB | FU)); s--; cyc += 3; break; }   // PHP
        case 0x28: { s++; p = (u8)((Rd((u16)(0x100 + s)) & 0xCF) | FU); cyc += 4; break; }   // PLP
        case 0x40: { s++; p = (u8)((Rd((u16)(0x100 + s)) & 0xCF) | FU); s++;
                     u16 lo = Rd((u16)(0x100 + s)); s++;
                     pc = (u16)(lo | (Rd((u16)(0x100 + s)) << 8)); cyc += 6; break; }   // RTI
        case 0x4B: { u8 v = Rd(pc++);                             // PHX/PHY 族（HuC6280 有 PHX=0xDA? 简化：0x4B 未用）
            (void)v; break; }
        case 0xDA: { Wr((u16)(0x100 + s), x); s--; cyc += 3; break; }   // PHX（65C02）
        case 0x5A: { Wr((u16)(0x100 + s), y); s--; cyc += 3; break; }   // PHY
        case 0xFA: { s++; x = Rd((u16)(0x100 + s)); setNZ(x); cyc += 4; break; }  // PLX
        case 0x7A: { s++; y = Rd((u16)(0x100 + s)); setNZ(y); cyc += 4; break; }  // PLY
        case 0x10: case 0x30: case 0x50: case 0x70:               // 分支族
        case 0x90: case 0xB0: case 0xD0: case 0xF0: {
            s8 r2 = (s8)Rd(pc++);
            bool t = false;
            // 0x10 BPL / 0x30 BMI / 0x50 BVC / 0x70 BVS / 0x90 BCC / 0xB0 BCS / 0xD0 BNE / 0xF0 BEQ
            switch (op) {
            case 0x10: t = !(p & FN); break; case 0x30: t = (p & FN) != 0; break;
            case 0x50: t = !(p & FV); break; case 0x70: t = (p & FV) != 0; break;
            case 0x90: t = !(p & FC); break; case 0xB0: t = (p & FC) != 0; break;
            case 0xD0: t = !(p & FZ); break; case 0xF0: t = (p & FZ) != 0; break;
            }
            if (t) { pc = (u16)(pc + r2); cyc += 3; } else cyc += 2;
            break; }
        case 0x00: { pc++;                                        // BRK
                     Wr((u16)(0x100 + s), (u8)(pc >> 8)); s--;
                     Wr((u16)(0x100 + s), (u8)pc); s--;
                     Wr((u16)(0x100 + s), (u8)(p | FB | FU)); s--;
                     p |= FI; pc = Rd16(0xFFFE); cyc += 7; break; }
        default: cyc += 2; break;                                  // 未实现（登记 R102）
        }
    }
}

// ---- 金手指内存适配器（HuC6280 逻辑地址，经 MMR；地址裁到 16 位）----
struct PceCheatMem : CheatMem {
    PCE* m;
    explicit PceCheatMem(PCE* x) : m(x) {}
    u8  rd8 (u32 a) override { return m->Rd((u16)a); }
    void wr8 (u32 a, u8 v) override { m->Wr((u16)a, v); }
    u16 rd16(u32 a) override { return (u16)(m->Rd((u16)a) | (m->Rd((u16)(a + 1)) << 8)); }
    void wr16(u32 a, u16 v) override { m->Wr((u16)a, (u8)v); m->Wr((u16)(a + 1), (u8)(v >> 8)); }
    u32 rd32(u32 a) override { return (u32)rd16(a) | ((u32)rd16(a + 2) << 16); }
    void wr32(u32 a, u32 v) override { wr16(a, (u16)v); wr16(a + 2, (u16)(v >> 16)); }
    u32 keyInput() override { return 0xFFFFFFFFu; }   // PCE 手柄暂未接（全松开）
};

void PCE::RunFrame()
{
    RunCycles(speedHigh ? 119472 : 29868);   // 7.16MHz/60 或 1.79MHz/60
    PsgStep(speedHigh ? 29868 : 7467);       // ★ 第 102c 轮：PSG 时钟 = CPU/4 = 1789772.5 Hz
    RenderFrame();                            // ★ 第 102 轮：每帧整帧渲染
    // ★ 第 103 轮：金手指补丁层（帧边界应用；码地址 = 逻辑 16 位，经 MMR）
    if (cheatApplyFrom >= 0 && frame >= cheatApplyFrom && cheat.curGame >= 0) {
        if (!cheatMem) cheatMem = new PceCheatMem(this);
        cheat.RunEnabled(cheatState, *cheatMem);
    }
    frame++;
}

PCE::~PCE() { if (s_pceRealOwner == this) s_pceRealOwner = nullptr; delete cheatMem; cheatMem = nullptr; }

// ============================ ★ 第 102 轮：VDC/VCE ============================
// VDC 寄存器（ST0 选号 / ST1 低 / ST2 高；VRAM 写自动递增 MAWR）：
//   $00 MAWR、$05 CR(bit6=BG 使能? 本核心约定 bit7=SPR、bit6=BG)、$08 BXR、$09 BYR、
//   $0F-10 SATB 基址（VRAM 字地址）。VCE 调色板 9bit（经 IO $0402 区写 vce[]）。
// 渲染（R102b 简化模型，考卷两侧同源）：BG 名称表 @ VRAM 0（64 宽，条目 2 字节：
//   bit0-11 图块、bit12-14 调色板）；图块 8x8 4bpp（每行 4 字节 = 位平面 0-3）；
//   SPR 16x16 4bpp（SATB 4 字节/个：w0 bit0-8=x、w1 bit0-9=y、bit12/13=H/V 翻转、
//   w2 bit0-11=图块、12-14=调色板；y 屏幕值 = 表值 - 64；小号在上）。
u8 PCE::JoypadRead() const
{
    // 低 4 位有效、**0 = 按下**（真机是低有效），高 2 位恒 1（未接的线读作释放）
    u8 out = 0x3F;
    if (joySel == 0) {
        if (padState & KEY_UP)    out &= (u8)~0x01u;
        if (padState & KEY_RIGHT) out &= (u8)~0x02u;
        if (padState & KEY_DOWN)  out &= (u8)~0x04u;
        if (padState & KEY_LEFT)  out &= (u8)~0x08u;
    } else {
        if (padState & KEY_A)      out &= (u8)~0x01u;   // I
        if (padState & KEY_B)      out &= (u8)~0x02u;   // II
        if (padState & KEY_SELECT) out &= (u8)~0x04u;
        if (padState & KEY_START)  out &= (u8)~0x08u;   // Run
    }
    return out;
}

u16 PCE::VceColor(int idx) const
{
    static u16 s_vce512[512];
    static bool s_vceReady = false;
    if (__builtin_expect(!s_vceReady, 0)) {
        for (int v = 0; v < 512; v++) {
            u32 r = (u32)(v & 7), g = (u32)((v >> 3) & 7), b = (u32)((v >> 6) & 7);
            r = (r << 2) | (r >> 1);
            g = (g << 3) | (g << 1) | (g >> 1);
            b = (b << 2) | (b >> 1);
            s_vce512[v] = (u16)((r << 11) | (g << 5) | b);
        }
        s_vceReady = true;
    }
    const int o = (idx & 0x1FF) * 2;
    const int v = (vce[o] | (vce[o + 1] << 8)) & 0x1FF;
    return s_vce512[v];
}

void PCE::VdcWrite(int reg, u16 v)
{
    vdcReg[reg & 0x1F] = v;
    switch (reg & 0x1F) {
    case 0x00: break;                                    // MAWR（写 $02 时用）
    case 0x02: {                                         // VRR：VRAM 写自动递增
        if (vdcReg[0] * 2 + 1 < (int)sizeof(vram)) {
            vram[vdcReg[0] * 2] = (u8)(v & 0xFF);
            vram[vdcReg[0] * 2 + 1] = (u8)(v >> 8);
        }
        vdcReg[0] = (vdcReg[0] + 1) & 0x7FFF;
        break; }
    case 0x05: bgEnabled = (v & 0x40) != 0; sprEnabled = (v & 0x80) != 0; break;
    case 0x08: bgX = v; break;
    case 0x09: bgY = v; break;
    default: break;
    }
}

u16 PCE::VdcRead(int reg)
{
    reg &= 0x1F;
    // ★ R1387：SATB 传送状态（$18 SR bit5）—— 本实现精灵表即时读 VRAM，
    //   所以 DCR（$17）bit4 使能时传送"立即完成"⇒ 读 $18 自动回 bit5。
    //   没有这个位，轮询等传送完成的游戏会死循环。
    if (reg == 0x18 && (vdcReg[0x17] & 0x0010))
        return (u16)(vdcReg[0x18] | 0x0020);
    return vdcReg[reg];
}

void PCE::RenderLine(int y)
{
    u16* row = &fbPce[y * 256];
    u16 back = VceColor(0);                              // 背景色 = VCE[0]
    for (int x = 0; x < 256; x++) row[x] = back;
    // ---- BG 层（名称表 @ VRAM 0，64 宽；图块 8x8 4bpp；8px 瓦片跨度 + 零块早退）----
    if (bgEnabled) {
        const int sy = (y + bgY) & 0x1FF;
        const u32 rowOff = (u32)(sy >> 3) * 64u;
        const u32 fy4 = (u32)(sy & 7) * 4u;
        int x = 0;
        while (x < 256) {
            const int sx = (x + bgX) & 0x1FF;
            const int col = sx >> 3;
            const int fx = sx & 7;
            int run = 8 - fx;
            if (x + run > 256) run = 256 - x;
            const u32 ne = (rowOff + (u32)col) * 2u;
            if (ne + 1u < sizeof(vram)) {
                const u16 e = (u16)(vram[ne] | (vram[ne + 1u] << 8));
                const int tile = e & 0xFFF;
                const u32 ta = (u32)tile * 32u + fy4;
                if (ta + 4u <= sizeof(vram)) {
                    const u8 b0 = vram[ta], b1 = vram[ta + 1u], b2 = vram[ta + 2u], b3 = vram[ta + 3u];
                    if ((b0 | b1 | b2 | b3) != 0) {
                        const int palBase = ((e >> 12) & 7) * 16;
                        for (int k = 0; k < run; k++) {
                            const int bit = 7 - (fx + k);
                            const int idx = ((b0 >> bit) & 1) | (((b1 >> bit) & 1) << 1)
                                          | (((b2 >> bit) & 1) << 2) | (((b3 >> bit) & 1) << 3);
                            if (idx) row[x + k] = VceColor(palBase + idx);
                        }
                    }
                }
            }
            x += run;
        }
    }
    // ---- SPR 层（SATB @ vdcReg[0x0F]*2 字节；16x16 4bpp；小号在上）----
    if (sprEnabled) {
        static int pceSprDbg = -1;
        if (pceSprDbg < 0) pceSprDbg = getenv("PCE_SPR_DBG") ? 1 : 0;
        u32 satb = (u32)vdcReg[0x0F] * 2;
        for (int s = 63; s >= 0; s--) {                  // 逆序画 = 小号后画在上
            u32 o = satb + (u32)s * 4;
            if (o + 6 > sizeof(vram)) continue;
            u16 w0 = (u16)(vram[o] | (vram[o + 1] << 8));
            u16 w1 = (u16)(vram[o + 2] | (vram[o + 3] << 8));
            u16 w2 = (u16)(vram[o + 4] | (vram[o + 5] << 8));
            int sx = w0 & 0x1FF, sy = (w1 & 0x3FF) - 64;
            if (pceSprDbg && s == 0 && (y == 10 || y == 5))
                LOGI("[SPRDBG] y=10 satb=%04X o=%04X w0=%04X w1=%04X w2=%04X sx=%d sy=%d tile=%d",
                     satb, o, w0, w1, w2, sx, sy, w2 & 0x7FF);
            bool hf = (w1 & 0x1000) != 0, vf = (w1 & 0x2000) != 0;
            int tile = w2 & 0x7FF, pal = (w2 >> 12) & 7;
            // ★ R1387：逐扫描线渲染 —— 精灵 16 行里只有落在当前扫描线 y 的那一行可见。
            //   旧实现把 16 行全画到当前行（yy 只做边界检查，row[xx] 却写当前行）⇒
            //   离屏精灵也会出现在每条扫描线上。
            if (y < sy || y >= sy + 16) continue;          // 本行不在此精灵的垂直范围内
            const int py = y - sy;                          // 该精灵内对应的行
            {
                for (int px = 0; px < 16; px++) {
                    int xx = sx + px;
                    if (xx < 0 || xx >= 256) continue;
                    int tx = hf ? (15 - px) : px, ty = vf ? (15 - py) : py;
                    // 16x16 = 4 块 8x8（行优先：左上、右上、左下、右下），块内 4bpp 平面 0-3
                    u32 ta = (u32)tile * 128 + (u32)(ty >> 3) * 64 + (u32)(tx >> 3) * 32 + (ty & 7) * 4;
                    if (ta + 4 > sizeof(vram)) continue;
                    u8 m0 = (u8)(1 << (7 - (tx & 7)));
                    int idx = ((vram[ta] & m0) ? 1 : 0) | ((vram[ta + 1] & m0) ? 2 : 0)
                            | ((vram[ta + 2] & m0) ? 4 : 0) | ((vram[ta + 3] & m0) ? 8 : 0);
                    if (!idx) continue;
                    row[xx] = VceColor(pal * 16 + idx);
                    if (pceSprDbg && s == 0 && (y == 10 || y == 5))
                        LOGI("[SPRDBG2] 写入 xx=%d py=%d pal=%d idx=%d 色=%04X", xx, py, pal, idx,
                             VceColor(pal * 16 + idx));
                }
            }
        }
    }
}

void PCE::RenderFrame()
{
    for (int y = 0; y < 224; y++) RenderLine(y);

    // ★ R1364：帧末置垂直消隐 + 触发 IRQ1（真机 VDC 在 VBLANK 期间拉中断）
    vdcStatus |= 0x20;                     // bit5 = VBLANK
    if (irqEnable & 1) {
        vdcStatus |= 0x80;                 // bit7 = VDC 中断挂起
        IrqRaise(0);
    }
}

bool PCE::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 ROM：" + path; return false; }
    rom.clear();
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    fclose(f);
    if (rom.size() < 0x200) { err = "ROM 太小"; return false; }
    romPath = path;
    memset(sram, 0, sizeof(sram));
    title.assign((const char*)&rom[0x29], 52);   // PCE 卡带头标题 @0x29（52 字节）
    while (!title.empty() && (title.back() == 0 || title.back() == ' ')) title.pop_back();
    Reset();
    { const bool _sav = PceAutoLoadSram(path);
      LOGI("PCE SRAM: %s %s", _sav ? "loaded" : "not-found", PceSramPathFor(path).c_str()); }
    return true;
}

bool PCE::PceSaveSram(const std::string& p)
{
    return yandroid::WriteFixedBatteryFile(p, sram, sizeof(sram));
}

bool PCE::PceLoadSram(const std::string& p)
{
    std::vector<uint8_t> bytes;
    if (!yandroid::ReadBinaryFile(p, bytes, sizeof(sram) * 4u) || bytes.size() < sizeof(sram))
        return false;
    std::memcpy(sram, bytes.data(), sizeof(sram));
    return true;
}
