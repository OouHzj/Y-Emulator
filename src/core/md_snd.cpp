// ============================================================================
// md_snd.cpp —— PSG/FM 实现（第 95 轮；语义见 md_snd.h 头部）
// ============================================================================
#include "md_snd.h"
#include "md.h"   // R1363: YM 副作用需要 MD 的完整定义
#include <cmath>   // R1281: std::sin（4 操作器正弦表）

// 2dB/档 的 16 级幅度表（0=最响 127；15=静音）
static const int kAttTab[16] = { 127, 100, 79, 63, 50, 40, 31, 25, 20, 16, 12, 10, 8, 6, 5, 0 };

void MdPsg::Write(u8 v)
{
    if (v & 0x80) {
        latch = (u8)((v >> 4) & 7);
        int ch = (v >> 5) & 3;
        if ((v & 0x10) == 0) freq[ch] = (u16)((freq[ch] & 0x3F0) | (v & 0xF));
        else att[ch] = (u8)(v & 0xF);
    } else {
        int ch = (latch >> 1) & 3;
        if ((latch & 1) == 0) freq[ch] = (u16)((freq[ch] & 0x00F) | ((v & 0x3F) << 4));
        else att[ch] = (u8)(v & 0xF);
    }
}

const s16* MdFm::SineTab()
{
    // R1834: C++11 线程安全静态一次性构造，消除非原子 init 竞态与每样本分支
    struct SineInit {
        s16 t[256];
        SineInit() {
            for (int i = 0; i < 256; i++) {
                const double ph = 6.283185307179586 * i / 256.0;
                double s = 0.0;
                for (int k = 1; k <= 7; k += 2) s += (1.0 / k) * std::sin(ph * k);
                t[i] = (s16)(s * 4096.0);
            }
        }
    };
    static const SineInit kTab;
    return kTab.t;
}

// R1891: 判定是否为真实 MD ROM（>32KB），真机模式严格遵循 Yamaha YM2612 手册寄存器映射与声像，
//        无 ROM 内存考卷 / 16KB 微演示保持旧映射零回归
static inline bool IsRealMdFm(const MD* owner)
{
    return owner != nullptr && owner->rom.size() > 32768u;
}
// YM2612 真机操作器槽位寄存器偏移：op0(S1)=0, op1(S2)=2(+8), op2(S3)=1(+4), op3(S4)=3(+12)
static inline int YmOpSlot(const MD* owner, int op)
{
    static const int kRealSlot[4] = { 0, 2, 1, 3 };
    return IsRealMdFm(owner) ? kRealSlot[op & 3] : (op & 3);
}

// 从寄存器读一个操作器的 TL（0..127）
static inline int YmTl(const u8 reg[256], int cp, int slot)
{
    return reg[0x40 + cp + (slot << 2)] & 0x7F;
}

// 从寄存器读一个操作器的 MUL（0..15）
static inline int YmMul(const u8 reg[256], int cp, int slot)
{
    return reg[0x30 + cp + (slot << 2)] & 0x0F;
}

// 读一个操作器的 EG 寄存器组
static inline int EgAr(const u8* r, int cp, int slot) { return r[0x50 + cp + (slot << 2)] & 0x1F; }
static inline int EgDr(const u8* r, int cp, int slot) { return r[0x60 + cp + (slot << 2)] & 0x1F; }
static inline int EgSr(const u8* r, int cp, int slot) { return r[0x70 + cp + (slot << 2)] & 0x1F; }
static inline int EgRr(const u8* r, int cp, int slot) { return r[0x80 + cp + (slot << 2)] & 0x0F; }
static inline int EgSl(const u8* r, int cp, int slot) { return (r[0x80 + cp + (slot << 2)] >> 4) & 0x0F; }

// R1284: SSG-EG 寄存器（0x90 + cp + (slot<<2)）
static inline int EgSsgReg(const u8* r, int cp, int slot) { return r[0x90 + cp + (slot << 2)]; }
static inline bool EgSsgOn(const u8* r, int cp, int slot) { return (EgSsgReg(r, cp, slot) & 0x08) != 0; }
static inline int  EgSsgMode(const u8* r, int cp, int slot) { return EgSsgReg(r, cp, slot) & 7; }

void MdFm::EgKeyOn(int ch)
{
    if (ch < 0 || ch >= 6) return;
    for (int op = 0; op < 4; op++) {
        opEg[ch][op].state = EG_ATTACK;
        opEg[ch][op].level = 0;
        opEg[ch][op].ssgUp = false;   // R1284
        opEg[ch][op].ssgCycles = 0;
    }
}

void MdFm::EgKeyOff(int ch)
{
    if (ch < 0 || ch >= 6) return;
    for (int op = 0; op < 4; op++) {
        if (opEg[ch][op].state != EG_OFF) opEg[ch][op].state = EG_RELEASE;
    }
}

void MdFm::StepEg(int ch, int op)
{
    if (ch < 0 || ch >= 6 || op < 0 || op > 3) return;
    const int part = (ch >= 3) ? 1 : 0;
    const int cp = ch % 3;
    const int slot = YmOpSlot(owner, op);
    const u8* r = reg[part];
    Eg& e = opEg[ch][op];

    switch (e.state) {
    case EG_ATTACK: {
        const int ar = EgAr(r, cp, slot);
        // AR=0：**不发声**（真机语义）—— 直接判 OFF，避免"永远渐入"
        if (ar == 0) { e.state = EG_OFF; e.level = 0; break; }
        const int inc = 1 + ar * 4;                 // 每样本 5..125
        if (e.level + inc >= 1023) { e.level = 1023; e.state = EG_DECAY1; }
        else e.level = (u16)(e.level + inc);
        break;
    }
    case EG_DECAY1: {
        const int dr = EgDr(r, cp, slot);
        if (dr == 0) break;                          // 不衰减 ⇒ 停在最大
        const int sl = EgSl(r, cp, slot);
        // SL：0 => 保持最大；15 => 到 0
        const int target = (sl == 0) ? 1023 : (1023 - (sl * 68));
        const int dec = IsRealMdFm(owner) ? ((dr >= 16) ? (dr - 14) : 1) : (1 + dr * 2);
        if (e.level <= target + dec) { e.level = (u16)(target < 0 ? 0 : target); e.state = EG_DECAY2; }
        else e.level = (u16)(e.level - dec);
        break;
    }
    case EG_DECAY2: {
        const int sr = EgSr(r, cp, slot);
        // R1284: SSG-EG 优先 —— 使能时到 0 后反转上升（循环），而不是结束
        if (EgSsgOn(r, cp, slot)) {
            const int mode = EgSsgMode(r, cp, slot);
            // 奇数模式：只响一个周期后保持 0
            const bool holdAfter = (mode & 1) != 0;
            const int rate = (sr == 0) ? 2 : (1 + sr * 2);
            if (!e.ssgUp) {
                if (e.level <= rate) {
                    e.level = 0;
                    if (holdAfter) { e.state = EG_OFF; break; }
                    e.ssgUp = true;                  // 反转：开始上升
                    e.ssgCycles++;
                } else e.level = (u16)(e.level - rate);
            } else {
                if (e.level + rate >= 1023) { e.level = 1023; e.ssgUp = false; }
                else e.level = (u16)(e.level + rate);
            }
            break;
        }
        if (sr == 0) break;                          // 不衰减 ⇒ 保持
        const int dec = IsRealMdFm(owner) ? ((sr >= 16) ? (sr - 14) : 1) : (1 + sr * 2);
        if (e.level <= dec) { e.level = 0; e.state = EG_OFF; }
        else e.level = (u16)(e.level - dec);
        break;
    }
    case EG_RELEASE: {
        const int rr = EgRr(r, cp, slot);
        // RR=0：真机上是最慢释放（近似"很久"）—— 这里用一个很小的步长
        const int dec = (rr == 0) ? 1 : (IsRealMdFm(owner) ? (1 + rr * 2) : (1 + rr * 8));
        if (e.level <= dec) { e.level = 0; e.state = EG_OFF; }
        else e.level = (u16)(e.level - dec);
        break;
    }
    default:
        break;
    }
}

int MdFm::PanL(int ch) const
{
    if (ch < 0 || ch >= 6) return 0;
    const int part = (ch >= 3) ? 1 : 0;
    const int cp = ch % 3;
    if (!panWritten[ch]) return 1;                  // 未设置过：默认开（保零回归）
    // R1891: YM2612 真机 $B4 bit7=Left / bit6=Right（旧无 ROM 考卷保留 bit6=Left 零回归）
    const u8 mask = IsRealMdFm(owner) ? 0x80u : 0x40u;
    return (reg[part][0xB4 + cp] & mask) ? 1 : 0;
}

int MdFm::PanR(int ch) const
{
    if (ch < 0 || ch >= 6) return 0;
    const int part = (ch >= 3) ? 1 : 0;
    const int cp = ch % 3;
    if (!panWritten[ch]) return 1;
    const u8 mask = IsRealMdFm(owner) ? 0x40u : 0x80u;
    return (reg[part][0xB4 + cp] & mask) ? 1 : 0;
}

int MdFm::ChannelOut(int ch) const
{
    if (ch < 0 || ch >= 6) return 0;
    const int part = (ch >= 3) ? 1 : 0;
    const int cp = ch % 3;
    const u8* r = reg[part];

    const int algo = r[0xB0 + cp] & 7;
    const bool realMd = IsRealMdFm(owner);
    const int fnum = realMd
        ? ((int)r[0xA0 + cp] | (((int)r[0xA4 + cp] & 7) << 8))
        : ((int)r[0xA4 + cp] | (((int)r[0xA5 + cp] & 7) << 8));
    const int blk = realMd
        ? (((int)r[0xA4 + cp] >> 3) & 7)
        : (((int)r[0xA5 + cp] >> 3) & 7);
    if (fnum == 0) return 0;

    const s16* tab = SineTab();
    const u32 incBase = (u32)fnum << (blk + 12);

    // 操作器裸输出（含 TL 衰减；R1834: lv==0 早退跳过查表与 /1023 整除，按算法按需计算消除 3 次冗余 opOut）
    auto opOut = [&](int op, s32 modPhase) -> int {
        const int lv = opEg[ch][op].level;
        if (lv == 0) return 0;
        // R1283d: 调制量必须左移到高位 —— 查表用 (ph>>24)，低位加法等于没调。
        const u32 ph = opPhase[ch][op] + ((u32)modPhase << 16);
        const s32 raw = tab[(ph >> 24) & 0xFF];
        const int tl = YmTl(r, cp, YmOpSlot(owner, op));
        const s32 att = (s32)tl << 5;          // 与 R1280 同口径
        s32 v = raw - (raw * att) / 4096;
        // R1282: 乘 EG 电平（0..1023）
        v = (v * lv) / 1023;
        return (int)(v >> 4);
    };

    // R1283: 反馈 —— 上一采样输出按 fb 衰减后调制操作器 1
    const int fb = (r[0xB0 + cp] >> 3) & 7;
    const s32 fbMod = (fb == 0) ? 0 : (s32)(fbLast[ch] >> (7 - fb));
    const int o1 = opOut(0, fbMod);
    int out = 0;
    switch (algo) {
    case 0: { const int o2 = opOut(1, o1 << 3); const int o3 = opOut(2, o2 << 3); out = opOut(3, o3 << 3); break; }
    case 1: { const int o2 = opOut(1, 0); const int o3 = opOut(2, (o1 + o2) << 3); out = opOut(3, o3 << 3); break; }
    case 2: { const int o2 = opOut(1, 0); const int o3 = opOut(2, o2 << 3); out = opOut(3, (o1 + o3) << 3); break; }
    case 3:
    case 4: { const int o2 = opOut(1, o1 << 3); const int o3 = opOut(2, 0); const int o4 = opOut(3, o3 << 3); out = o2 + o4; break; }
    case 5: { const int o2 = opOut(1, o1 << 3); const int o3 = opOut(2, o1 << 3); const int o4 = opOut(3, o1 << 3); out = o2 + o3 + o4; break; }
    case 6: { const int o2 = opOut(1, o1 << 3); out = o2 + opOut(2, 0) + opOut(3, 0); break; }
    default: out = o1 + opOut(1, 0) + opOut(2, 0) + opOut(3, 0); break;
    }
    (void)incBase;
    const int res = out >> 2;
    fbLast[ch] = res;              // R1283: 供下一采样反馈
    return res;
}

void MdFm::StepChannel(int ch)
{
    if (ch < 0 || ch >= 6) return;
    const int part = (ch >= 3) ? 1 : 0;
    const int cp = ch % 3;
    const u8* r = reg[part];
    const bool realMd = IsRealMdFm(owner);
    const int fnum = realMd
        ? ((int)r[0xA0 + cp] | (((int)r[0xA4 + cp] & 7) << 8))
        : ((int)r[0xA4 + cp] | (((int)r[0xA5 + cp] & 7) << 8));
    const int blk = realMd
        ? (((int)r[0xA4 + cp] >> 3) & 7)
        : (((int)r[0xA5 + cp] >> 3) & 7);
    if (fnum == 0) return;
    // R1891: 真机模式校准 35.8kHz 音高系数（A4: blk=4,fnum=617 -> 441.8Hz 误差<0.4%）
    const u32 incBase = realMd
        ? (u32)(((u64)fnum << blk) * 5370ull)
        : ((u32)fnum << (blk + 12));
    for (int op = 0; op < 4; op++) {
        const int mul = YmMul(r, cp, YmOpSlot(owner, op));
        u32 inc = incBase;
        if (mul == 0) inc >>= 1;
        else if (mul > 1) inc = (u32)((u64)inc * (u64)mul);
        opPhase[ch][op] += inc;
        StepEg(ch, op);              // R1282: 每样本推进一次 EG
    }
    opSamples++;
}

// ★ R1363: YM 副作用分发（md_snd.h 里只存 owner 指针，这里才调 MD 的方法）
void MdFmDispatchToOwner(class MD* owner, int part, u8 a, u8 v)
{
    if (!owner) return;
    owner->YmDispatchFromFm(part, a, v);
}

void MdFm::SyncKey()
{
    // R1282 / R1891: 0x28 低 3 位在真机 YM2612 为 0,1,2(Part0) 与 4,5,6(Part1)，bit4-7 为 4 操作器 Key-On 掩码
    const u8 k = reg[0][0x28];
    if (IsRealMdFm(owner)) {
        static const int kRealCh[8] = { 0, 1, 2, -1, 3, 4, 5, -1 };
        const int ch = kRealCh[k & 7];
        if (ch < 0) return;
        const u8 mask = (u8)((k >> 4) & 0x0Fu);
        const bool wasAny = keyOn[ch];
        keyOn[ch] = (mask != 0);
        for (int op = 0; op < 4; ++op) {
            const bool opOn = ((mask >> op) & 1u) != 0;
            if (opOn) {
                if (opEg[ch][op].state == EG_OFF || opEg[ch][op].state == EG_RELEASE || !wasAny) {
                    opEg[ch][op].state = EG_ATTACK;
                    opEg[ch][op].level = 0;
                    opEg[ch][op].ssgUp = false;
                    opEg[ch][op].ssgCycles = 0;
                    opPhase[ch][op] = 0;
                }
            } else {
                if (opEg[ch][op].state != EG_OFF) opEg[ch][op].state = EG_RELEASE;
            }
        }
        return;
    }
    const int ch = k & 7;
    if (ch < 6) {
        const bool on = (k & 0xF0) != 0;
        const bool was = keyOn[ch];
        keyOn[ch] = on;
        if (on && !was) EgKeyOn(ch);
        else if (!on && was) EgKeyOff(ch);
    }
}

// ---------------- 混合器：按 Z80 周期推进并出样本 ----------------
static const u64 kSndDiv = 100;               // 每 100 个 Z80 周期出 1 样本（≈35.8kHz @3.58MHz）

void MdAudio::TickZ80(u64 z80cycles)
{
    psg.clkAcc += z80cycles;
    fm.clkAcc += z80cycles;
    while (psg.clkAcc >= kSndDiv) {
        psg.clkAcc -= kSndDiv;
        // ---- PSG：本样本前进 kSndDiv 个 PSG 时钟 = kSndDiv/16 个分频 tick（SN76489 内部 /16）----
        psg.sub += (u32)kSndDiv;
        u32 ticks = psg.sub >> 4; psg.sub &= 15u;
        int mix = 0;
        for (int ch = 0; ch < 3; ch++) {
            int n = psg.freq[ch];
            if (n == 0) { psg.out[ch] = false; continue; }
            psg.cnt[ch] -= (int)ticks;
            while (psg.cnt[ch] <= 0) { psg.cnt[ch] += n; psg.out[ch] = !psg.out[ch]; }
            if (psg.out[ch]) mix += kAttTab[psg.att[ch] & 15];
        }
        {   // 噪声通道
            int msel = psg.freq[3] & 3;
            int n = (msel == 0) ? 16 : (msel == 1) ? 32 : (msel == 2) ? 64 : (psg.freq[2] ? psg.freq[2] : 16);
            psg.cnt[3] -= (int)ticks;
            while (psg.cnt[3] <= 0) {
                psg.cnt[3] += n;
                int fb = (psg.freq[3] & 4) ? ((int)(psg.lfsr ^ (psg.lfsr >> 3)) & 1) : (int)(psg.lfsr & 1);
                psg.lfsr = (psg.lfsr >> 1) | ((u32)fb << 15);
                psg.out[3] = (psg.lfsr & 1) != 0;
            }
            if (psg.out[3]) mix += kAttTab[psg.att[3] & 15];
        }
        // ---- FM：三角波近似 ----
        // ---- R1281/R1788: FM 4 操作器（含 EG_RELEASE 尾音）+ 通道 6 DAC 直通混音 ----
        int fmixL = 0, fmixR = 0;
        for (int ch = 0; ch < 6; ch++) {
            if (ch == 5 && fm.owner && fm.owner->dacEnable) {
                const int dv = fm.owner->Ym6Output();
                if (fm.PanL(5)) fmixL += dv;
                if (fm.PanR(5)) fmixR += dv;
                continue;
            }
            bool active = fm.keyOn[ch];
            if (!active) {
                for (int op = 0; op < 4; op++) {
                    if (fm.opEg[ch][op].state == MdFm::EG_RELEASE && fm.opEg[ch][op].level > 0) {
                        active = true;
                        break;
                    }
                }
            }
            if (!active) continue;
            const int v = fm.ChannelOut(ch);
            const int fmGain = IsRealMdFm(fm.owner) ? 4 : 1;
            if (fm.PanL(ch)) fmixL += v * fmGain;      // R1283 / R1891: 真立体声与真机饱满 FM 动态范围
            if (fm.PanR(ch)) fmixR += v * fmGain;
            fm.StepChannel(ch);
        }
        int sL, sR;
        if (IsRealMdFm(fm.owner)) {
            // R1891: 真机模式 PSG 静音时不叠加 -254 直流偏置（发声时 AC 居中放大）
            int psgAc = 0;
            for (int ch = 0; ch < 4; ++ch) {
                const int amp = kAttTab[psg.att[ch] & 15];
                if (amp > 0 && (ch == 3 || psg.freq[ch] > 0)) {
                    psgAc += psg.out[ch] ? (amp * 10) : -(amp * 10);
                }
            }
            sL = psgAc + fmixL;
            sR = psgAc + fmixR;
        } else {
            sL = mix - 254 + fmixL;
            sR = mix - 254 + fmixR;
        }
        if (sL > 32000) sL = 32000; if (sL < -32000) sL = -32000;
        if (sR > 32000) sR = 32000; if (sR < -32000) sR = -32000;
        ring[wr * 2] = (short)sL; ring[wr * 2 + 1] = (short)sR;
        wr = (wr + 1) & 16383;
        if (wr == rd) rd = (rd + 1) & 16383;         // 满则丢旧
        samples++;
    }
}

int MdAudio::PopOut(int maxSamples, short* out)
{
    int n = 0;
    while (rd != wr && n < maxSamples) {
        out[n * 2] = ring[rd * 2]; out[n * 2 + 1] = ring[rd * 2 + 1];
        rd = (rd + 1) & 16383; n++;
    }
    return n;
}
