// ============================================================================
// R1027: SPU ADPCM 解码
//   每个 4bit nibble：sample = (nibble << 12) >> shift，再套四个预测滤波器之一
//   f0: 0,      0
//   f1: 60/64,  0
//   f2: 115/64, -52/64
//   f3: 98/64,  -55/64
// ============================================================================
#include "psx_spu.h"
#include "psx_cd.h"
#include <vector>

Spu g_spu;

void Spu::DecodeBlock(const u8* in, s16* out28, s16& prev1, s16& prev2) const
{
    const u8 header = in[0];
    const int shift = header & 0x0F;
    const int filter = (header >> 4) & 0x0F;

    static const int kF[5][2] = {
        { 0, 0 },
        { 60, 0 },
        { 115, -52 },
        { 98, -55 },
        { 122, -60 },
    };
    const int f0 = (filter <= 4) ? kF[filter][0] : 0;
    const int f1 = (filter <= 4) ? kF[filter][1] : 0;
    const s32 negFix = (s32)(16 << 12) >> shift;
    s16 p1 = prev1, p2 = prev2;

    for (int i = 0; i < 14; i++) {
        const u8 byte = in[1 + i];
        const int nib0 = byte & 0x0F;
        s32 v0 = (s32)(nib0 << 12) >> shift;
        if (nib0 >= 8) v0 -= negFix;
        const s16 s0 = Clamp16(v0 + ((p1 * f0 + p2 * f1) / 64));
        out28[i * 2] = s0;
        p2 = p1; p1 = s0;

        const int nib1 = (byte >> 4) & 0x0F;
        s32 v1 = (s32)(nib1 << 12) >> shift;
        if (nib1 >= 8) v1 -= negFix;
        const s16 s1 = Clamp16(v1 + ((p1 * f0 + p2 * f1) / 64));
        out28[i * 2 + 1] = s1;
        p2 = p1; p1 = s1;
    }
    prev1 = p1;
    prev2 = p2;
}

// ============================================================================
// R1028: 声部与混音
//   音高步进：每输出一个采样，内部位置前进 pitch/0x1000 个 ADPCM 采样
//   包络：attack 线性升到 0x7FFF → decay 降到 sustain → release 降到 0
// ============================================================================
void Spu::NoteOn(int v, u32 addr)
{
    if (v < 0 || v >= 24) return;
    Voice& o = voices[v];
    // R1029c: 只清播放状态，保留音量/音高/起始地址（KON 不清这些寄存器）
    o.on = true;
    o.addr = addr & 0x7FFF8u;
    o.prev1 = o.prev2 = 0;
    o.envPhase = 0;
    o.env = 0;
    o.susLevel = o.sustain;
    o.frac = 0;
    o.blockPos = 28;
}

void Spu::NoteOff(int v)
{
    if (v < 0 || v >= 24) return;
    voices[v].envPhase = 3;
}

void Spu::Render(s16* out, int frames)
{
    const u32 d1 = reverbD1 ? reverbD1 : 1u;
    const u32 d2 = reverbD2 ? reverbD2 : 1u;
    if (reverbWet > 0) {
        if (revPos1 >= d1) revPos1 %= d1;
        if (revPos2 >= d2) revPos2 %= d2;
    }
    // 预筛活跃声道，跳过静默声道的每样本循环
    int active[24];
    int nActive = 0;
    for (int v = 0; v < 24; v++) {
        if (voices[v].on) active[nActive++] = v;
    }
    const bool hasCd = Cd::HasCdAudio();
    if (nActive == 0 && reverbWet <= 0 && !hasCd) {
        for (int i = 0; i < frames * 2; ++i) out[i] = 0;
        mixSamples += (u32)frames;
        return;
    }
    std::vector<s16> cdBuf;
    int cdGot = 0;
    if (hasCd) {
        cdBuf.assign((size_t)frames * 2u, 0);
        cdGot = Cd::PopCdAudio(cdBuf.data(), frames);
    }
    for (int i = 0; i < frames; i++) {
        s32 l = (i < cdGot) ? (s32)cdBuf[(size_t)i * 2u + 0u] : 0;
        s32 r = (i < cdGot) ? (s32)cdBuf[(size_t)i * 2u + 1u] : 0;
        for (int ai = 0; ai < nActive; ai++) {
            Voice& o = voices[active[ai]];
            if (!o.on) continue;
            // 需要解下一块（R1834: 未跨 512KB 边界时零拷贝直读 RAM）
            if (o.blockPos >= 28) {
                const u32 a0 = o.addr & 0x7FFFFu;
                s16 p1 = o.prev1, p2 = o.prev2;
                u8 flags;
                if (a0 <= 0x7FFF0u) {
                    DecodeBlock(ram + a0, o.block, p1, p2);
                    flags = ram[a0 + 15u];
                } else {
                    u8 blk[16];
                    for (int b = 0; b < 16; b++) blk[b] = ram[(a0 + (u32)b) & 0x7FFFFu];
                    DecodeBlock(blk, o.block, p1, p2);
                    flags = blk[15];
                }
                o.prev1 = p1; o.prev2 = p2;
                o.addr = (a0 + 16u) & 0x7FFFFu;
                o.blockPos = 0;
                if (flags & 0x01u) {                       // 块结束
                    if (flags & 0x02u) {                   // 且要循环
                        o.addr = o.repeatAddr & 0x7FFF8u;
                        o.prev1 = o.prev2 = 0;
                    } else {
                        o.on = false;                      // 不循环 → 停止发声
                    }
                }
            }
            const s32 smp = o.block[o.blockPos];
            // 包络推进
            switch (o.envPhase) {
            // R1067: 三个速率来自 ADSR 寄存器，不再是常量
            case 0: o.env += o.rateA; if (o.env >= 0x7FFF) { o.env = 0x7FFF; o.envPhase = 1; } break;
            case 1: o.env -= o.rateD; if (o.env <= o.susLevel) { o.env = o.susLevel; o.envPhase = 2; } break;
            case 2: o.env = o.susLevel; break;
            default: o.env -= o.rateR; if (o.env <= 0) { o.env = 0; o.on = false; } break;
            }
            const s32 scaled = (s32)(((long long)smp * o.env) >> 15);
            l += (s32)(((long long)scaled * o.volL) >> 14);
            r += (s32)(((long long)scaled * o.volR) >> 14);
            // 音高步进
            o.frac += o.pitch;
            while (o.frac >= 0x1000) { o.frac -= 0x1000; o.blockPos++; if (o.blockPos >= 28) { o.blockPos = 28; break; } }
            // ★ R1402：这里原来写 `break` —— 应为 continue（其它声部照常）
            if (o.blockPos >= 28) continue;
        }
        // R1048 / R1834: 混响 —— 外提模数并分支回绕，消除每样本 4 次无符号整除
        if (reverbWet > 0) {
            const s32 dry = (l + r) / 2;
            s32 wet = 0;
            {
                const u32 i1 = revPos1;
                const u32 o1 = reverbBase + i1 * 2u;
                const s16 t1 = RamS16(o1);
                SetRamS16(o1, Clamp16((s32)(((long long)t1 * (long long)reverbFbComb1) >> 7) + (dry >> 1)));
                wet += t1;
                revPos1 = (i1 + 1u < d1) ? (i1 + 1u) : 0u;
            }
            {
                const u32 i2 = revPos2;
                const u32 o2 = reverbBase + 0x1000u + i2 * 2u;
                const s16 t2 = RamS16(o2);
                SetRamS16(o2, Clamp16((s32)(((long long)t2 * (long long)reverbFbComb2) >> 7) + (dry >> 1)));
                wet += t2;
                revPos2 = (i2 + 1u < d2) ? (i2 + 1u) : 0u;
            }
            wet /= 2;
            wet = (s32)(((long long)wet * (long long)reverbFbWall) >> 7);   // R1118: vWALL
            const s32 add = (wet * reverbWet) >> 7;
            l += add;
            r += add;
        }
        out[i * 2 + 0] = Clamp16(l);
        out[i * 2 + 1] = Clamp16(r);
    }
    mixSamples += (u32)frames;
}

// ============================================================================
// R1029: 声部寄存器写入（0x1F801C00 + v*0x10）
//   本函数只处理声部块与 KON/KOFF；SPUCNT/SPUSTAT 由 Psx::IoWr 直接处理。
// ============================================================================
void Spu::RegWr(u32 off, u32 v)
{
    // KON: 0x188 (voices 0..15) / 0x18A (voices 16..23)
    if (off == 0x188u || off == 0x18Au) {
        const int base = (off == 0x188u) ? 0 : 16;
        for (int i = 0; i < 16; i++) {
            if (v & (1u << i)) {
                const int vi = base + i;
                if (vi < 24) {
                    NoteOn(vi, voices[vi].startAddr);
                    voices[vi].pitch = voices[vi].pitch ? voices[vi].pitch : 0x1000;
                }
            }
        }
        return;
    }
    // KOFF: 0x18C (voices 0..15) / 0x18E (voices 16..23)
    if (off == 0x18Cu || off == 0x18Eu) {
        const int base = (off == 0x18Cu) ? 0 : 16;
        for (int i = 0; i < 16; i++) {
            if (v & (1u << i)) {
                const int vi = base + i;
                if (vi < 24) NoteOff(vi);
            }
        }
        return;
    }
    if (off >= 0x1C0u || (off % 0x10) != 0x00) {
        // 仍允许写其它寄存器位（音量/音高/地址），下面按字段处理
    }
    // R1068: 混响参数寄存器（0x1C0 段之后）
    switch (off) {
    case 0x1A2u: reverbBase = (v & 0xFFFFu) * 8u; return;              // mBASE
    case 0x1C0u: reverbD1 = (v & 0xFFFFu) ? (v & 0xFFFFu) : 1u; return; // dAPF1
    case 0x1C2u: reverbD2 = (v & 0xFFFFu) ? (v & 0xFFFFu) : 1u; return; // dAPF2
    case 0x1C4u: reverbWet = (int)(v & 0x7Fu); return;                  // vIIR
    // R1118: 三个反馈增益（本项目约定：值/128）
    case 0x1C6u: reverbFbWall  = v & 0x7Fu; return;                       // vWALL
    case 0x1C8u: reverbFbComb1 = v & 0x7Fu; return;                       // vCOMB1
    case 0x1CAu: reverbFbComb2 = v & 0x7Fu; return;                       // vCOMB2
    default: break;
    }
    if (off >= 0x200u) return;
    const int vi = (int)(off / 0x10);
    const u32 r = off % 0x10;
    if (vi < 0 || vi >= 24) return;   // 0x1C0 段的混响寄存器已在上方处理
    Voice& o = voices[vi];
    switch (r) {
    case 0x0: o.volL = (u16)(v & 0x7FFF); break;
    case 0x2: o.volR = (u16)(v & 0x7FFF); break;
    case 0x4: o.pitch = (u16)(v & 0xFFFF); break;
    case 0x6: o.startAddr = (v & 0xFFFFu) * 8u; break;
    // R1067: ADSR1 —— bit0-3 sustain 等级，bit4-7 decay shift，bit8-14 attack shift
    case 0x8: {
        const u32 sus = v & 0x0Fu;
        const u32 dsh = (v >> 4) & 0x0Fu;
        const u32 ash = (v >> 8) & 0x7Fu;
        o.susLevel = (int)(sus + 1u) * 0x0800;
        if (o.susLevel > 0x7FFF) o.susLevel = 0x7FFF;
        o.sustain = o.susLevel;
        o.rateD = Voice::ShiftToRate(dsh);
        o.rateA = Voice::ShiftToRate(ash);
        break;
    }
    case 0xE: o.repeatAddr = (v & 0xFFFFu) * 8u; break;   // R1041
    // R1067: ADSR2 —— bit0-4 release shift
    case 0xA: {
        const u32 rsh = v & 0x1Fu;
        o.rateR = Voice::ShiftToRate(rsh);
        break;
    }
    default: break;
    }
}
