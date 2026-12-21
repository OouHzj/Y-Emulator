// ============================================================================
// md.h —— ★ 第 93 轮起：**MD（Mega Drive/Genesis）核心**（多机种第五核）
//
// CPU 采用 **Musashi 680x0**（MIT 许可，tools/ref/md_m68k*.c 落盘）——68000 指令集
// 巨大（数据移动/位操作/乘除/BCD/特权/TRACE 全族），自研成本高且 Musashi 是
// 20 年验证的参考实现；本核心职责 = 总线 + VDP + Z80 + FM/PSG（后几轮）。
// Z80（副 CPU）复用思路：轻量解释器自研（R94）。
//
// 本轮（R93）：68000 集成 + MD 总线（Z 区镜像/奇偶字节/卡头）+ 自写考卷 ROM
//   + VDP 骨架（R94 全量）。
// ============================================================================
#pragma once
#include "../common.h"
#include <cmath>
#include "../common.h"
#include "cheat.h"
#include "ss_cd.h"   // ★ R624：CD 镜像读取（复用 SS 的实现）                // ★ 第 103 轮：金手指流水线（与 NDS/GBA 共用 CheatEngine）
#include "md_z80.h"
#include "md_snd.h"
#include <string>
#include <vector>

// Musashi 680x0（MIT；md_m68k*.{h,cpp}）——C 核心，声明须 extern "C"
extern "C" {
void m68k_init(void);
void m68k_pulse_reset(void);
int  m68k_execute(int num_cycles);
void m68k_set_cpu_type(unsigned int cpu_type);
}
extern bool mdTraceOn;   // ★ 指令 trace 开关（md.cpp 定义）
// m68k_get_reg 用 m68k.h 里的（参数是 m68k_register_t）——main.cpp 已 include md.h ⇒ m68k.h

class MD {
public:
    // ---- ★ R612：Sega CD 扩展窗口（存根）----
    u8   cdWordRam[0x40000] = {};   // Word RAM 256KB
    u16  cdRegs[8] = {};            // $A12000-$A1200F 存根
    bool cdWordRamToSub = false;    // 归属（true=Sub-CPU）
    bool cdCmdPending = false;      // ★ R617：CDC 命令挂起（存根）
    // ★ R623：FAD→LBA（Sega CD FAD 从 150 起，与 CD 规范一致；待核）
    static int cdLbaFromFad(u32 fad) { return fad > 150u ? (int)(fad - 150u) : 0; }
    u8   cdError = 0;
    // ★ R642：YM2612 LFO（三角波，最小实现）
    u8   lfoFreq = 0;               // 0x22 bit0-2
    u16  lfoPhase = 0;              // 0..1023（1/4 周期为单位）
    void LfoStep();
    int  LfoTriangle() const;       // -128..127
    u8   lfoPms = 0, lfoAms = 0;     // ★ R643：0x22 bit4-6 / bit3,7（0 = 关闭）
    int  LfoPitch(int fnum) const;  // PMS 作用于 FNum
    int  LfoAmp(int tl) const;      // AMS 作用于 TL
    // ★ R644：通道 3 特殊模式（0x27 bit6）
    bool ch3Special = false;
    u16  ch3Fnum[4] = {};
    u8   ch3Block[4] = {};
    void YmCh3Write(u8 reg, u8 val);
    // ★ R646：DAC（通道 6 直通，0x2A 数据 / 0x2B bit7 使能）
    bool dacEnable = false;
    u8   dacSample = 0;              // 6 位
    void YmDacWrite(u8 reg, u8 val);
    int  Ym6Output() const;          // -256..255
    // ★ R671：MD 混音单样本（目前只有 DAC 直通，FM 部分留 0 占位）
    int  MdMixSample() { return Ym6Output() + (fmUse4op ? FmSample4() : FmSample()); }
    // ★ R717：SRAM 存档（8KB，路径为 ASCII/UTF-8 窄字符）
    u8   sram[0x2000] = {};
    bool MdSaveSram(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) return false;
        const size_t n = std::fwrite(sram, 1, sizeof(sram), f);
        std::fclose(f);
        return n == sizeof(sram);
    }
    // R718: derive save path from rom path
    static std::string MdSramPathFor(const std::string& romPath) {
        const size_t dot = romPath.find_last_of('.');
        const size_t sep = romPath.find_last_of("/\\");
        if (dot == std::string::npos || (sep != std::string::npos && dot < sep)) return romPath + ".srm";
        return romPath.substr(0, dot) + ".srm";
    }
    bool MdAutoLoadSram(const std::string& romPath) { return MdLoadSram(MdSramPathFor(romPath)); }
    bool MdSaveSramFor(const std::string& romPath) { return MdSaveSram(MdSramPathFor(romPath)); }   // R719
    // ★ R724：存档校验和（前 8190 字节 XOR，存放于末尾 2 字节）
    u16 MdSramCrc() const {
        u16 c = 0;
        for (int i = 0; i < 0x1FFE; i++) c = (u16)(c ^ (u16)(sram[i] << ((i & 1) ? 8 : 0)));
        return c;
    }
    bool MdSramSeal() { const u16 c = MdSramCrc(); sram[0x1FFE] = (u8)(c & 0xFF); sram[0x1FFF] = (u8)(c >> 8); return true; }
    bool MdSramVerify() const { const u16 c = MdSramCrc(); return sram[0x1FFE] == (u8)(c & 0xFF) && sram[0x1FFF] == (u8)(c >> 8); }
    bool MdLoadSram(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) return false;
        const size_t n = std::fread(sram, 1, sizeof(sram), f);
        std::fclose(f);
        return n == sizeof(sram);
    }   // ★ R677：DAC + FM
    // ★ R672：每帧 PCM 缓冲（由 MdMixSample 填充，目前为常量/静音两态）
    std::vector<s16> mdPcm;
    u64  mdPcmSamples = 0;          // ★ R673：累计输出样本数（可观测）
    // ★ R674：音频推送（把 mdPcm 交出去，仅计数，不接真实声卡）
    u64  mdPushFrames = 0;
    u64  mdPushSamples = 0;
    // ★ R676：FM 单操作器（正弦查表 + 相位累加 + TL 衰减；默认关闭）
    bool fmEnable = false;
    // R1280h: **默认关闭** —— 4-op 尚未接 YM 寄存器写入（`--md-exam` 直设旧字段），
    //   强行默认打开会让既有音频测试输出直流（freq=0Hz）。接上寄存器后再改默认。
    bool fmUse4op = false;
    u32  fmPhase = 0;            // 32 位相位累加器（高 8 位查表）
    u16  fmFnum = 0x2A0;
    u8   fmTl = 0;               // 0 = 最大音量（0..127）
    static const s16* FmSineTable() {
        static s16 t[256];
        static bool init = false;
        if (!init) { init = true; for (int i = 0; i < 256; i++) {
            const double ph = 6.283185307179586 * i / 256.0;
            double s = 0.0;
            for (int k = 1; k <= 7; k += 2) s += (1.0 / k) * std::sin(ph * k);
            t[i] = (s16)(s * 4096.0);
        } }
        return t;
    }
    // ★ R692：最简包络（仅 AR 上升 / DR 衰减，10 位）
    u16  fmEnv = 1023;
    u8   fmAr = 0, fmDr = 0;
    void FmKeyOn() { fmEnv = 1023; }
    // ===== R1280: YM2612 4 操作器 FM + 8 算法 =====
    struct FmOp {
        u32 phase = 0;      // 32 位相位累加器
        u8  tl = 0;         // 0 = 最大音量（0..127）
        u8  mul = 1;        // 频率倍率（0 => x0.5，1..15 => x1..x15）
    };
    struct FmCh {
        FmOp op[4];
        u8   algo = 7;      // 默认全并联
        u16  fnum = 0x2A0;
        u8   block = 4;
    };
    FmCh fmCh[6];
    u8   fmAlgo = 7;                    // 全局算法（简化：所有通道同一算法）
    u64  fmSamples = 0;                 // 累计输出的 FM 样本数（可观测）

    static int FmMulShift(u8 mul) {
        // YM2612：mul=0 → x0.5；1..15 → x1..x15
        return mul == 0 ? -1 : (int)mul;
    }

    // 单个操作器在给定"相位调制量"下的输出
    int FmOpOut(const FmOp& o, s32 modPhase)
    {
        const s16* tab = FmSineTable();
        const u32 ph = o.phase + ((u32)modPhase << 16);   // R1283d: 同 md_snd.cpp
        const s32 raw = tab[(ph >> 24) & 0xFF];
        const s32 att = (s32)o.tl << 5;              // 每级 1/4 衰减近似（与 R676 同口径）
        s32 v = raw - (raw * att) / 4096;
        return (int)(v >> 4);                        // 每个操作器约 -2048..2047
    }

    // 操作器相位推进
    void FmOpStep(FmOp& o, u16 fnum, u8 block)
    {
        // 简化：fnum 直接当增量，block 给一个大致倍率
        // R1280h: 真实 YM2612 的相位增量 ≈ fnum * 2^block / 2^20 * 2^32；
        //   这里用 fnum << (block + 12) 近似（block=4 时约 0x2A00000，对应数百 Hz 量级）。
        u32 inc = ((u32)fnum << (block + 12));
        const int m = FmMulShift(o.mul);
        if (m == -1) inc >>= 1;
        else if (m > 1) inc = (u32)((u64)inc * (u64)m);
        o.phase += inc;
    }

    // 一个通道按算法合成
    int FmChOut(int ci)
    {
        if (ci < 0 || ci >= 6) return 0;
        FmCh& c = fmCh[ci];
        const int a = fmAlgo > 7 ? 7 : fmAlgo;

        // 先算各操作器的裸输出
        int o1 = FmOpOut(c.op[0], 0);
        int o2 = FmOpOut(c.op[1], 0);
        int o3 = FmOpOut(c.op[2], 0);
        int o4 = FmOpOut(c.op[3], 0);

        int out = 0;
        switch (a) {
        case 0:   // 1→2→3→4
            o2 = FmOpOut(c.op[1], o1 << 3);
            o3 = FmOpOut(c.op[2], o2 << 3);
            o4 = FmOpOut(c.op[3], o3 << 3);
            out = o4;
            break;
        case 1:   // (1+2)→3→4
            o3 = FmOpOut(c.op[2], (o1 + o2) << 3);
            o4 = FmOpOut(c.op[3], o3 << 3);
            out = o4;
            break;
        case 2:   // 1 + (2→3) →4
            o3 = FmOpOut(c.op[2], o2 << 3);
            o4 = FmOpOut(c.op[3], (o1 + o3) << 3);
            out = o4;
            break;
        case 3:   // (1→2) + (3→4)
            o2 = FmOpOut(c.op[1], o1 << 3);
            o4 = FmOpOut(c.op[3], o3 << 3);
            out = o2 + o4;
            break;
        case 4:   // 1→2 + 3→4
            o2 = FmOpOut(c.op[1], o1 << 3);
            o4 = FmOpOut(c.op[3], o3 << 3);
            out = o2 + o4;
            break;
        case 5:   // 1→2, 1→3, 1→4
            o2 = FmOpOut(c.op[1], o1 << 3);
            o3 = FmOpOut(c.op[2], o1 << 3);
            o4 = FmOpOut(c.op[3], o1 << 3);
            out = o2 + o3 + o4;
            break;
        case 6:   // 1→2, 1+2+3 并行
            o2 = FmOpOut(c.op[1], o1 << 3);
            out = o2 + o3 + o4;
            break;
        default:  // 7: 全并联
            out = o1 + o2 + o3 + o4;
            break;
        }
        return out >> 2;   // 归一到与旧 FmSample 相近的量级
    }

    // 6 通道混音（每采样推进所有操作器）
    int FmSample4()
    {
        if (!fmEnable) return 0;
        int sum = 0;
        for (int i = 0; i < 6; i++) {
            sum += FmChOut(i);
            for (int k = 0; k < 4; k++) FmOpStep(fmCh[i].op[k], fmCh[i].fnum, fmCh[i].block);
        }
        fmSamples++;
        return sum / 6;
    }

    int FmSample() {
        if (!fmEnable) return 0;
        const s16* tab = FmSineTable();
        const s32 raw = tab[(fmPhase >> 24) & 0xFF];
        const s32 env = (s32)fmEnv;   // 0..1023 线性包络
        const s32 att = (s32)fmTl << 5;            // 每级 1/4 衰减近似
        s32 v = raw - (raw * att) / 4096;
        fmPhase += (u32)fmFnum << 8;
        v = (v * env) / 1023 + (fmAr ? 0 : 0);
        if (fmAr > 0 && fmEnv < 1023) fmEnv = (u16)(fmEnv + fmAr > 1023 ? 1023 : fmEnv + fmAr);
        else if (fmDr > 0 && fmEnv > 0) fmEnv = (u16)(fmEnv > fmDr ? fmEnv - fmDr : 0);
        return (int)(v >> 5);                      // 归一到 -128..127 量级
    }
    // ★ R678：音频队列（把 mdPcm 追加进待播队列，供上层取走）
    std::vector<s16> mdAudioQueue;
    void MdFlushToQueue() {
        if (mdPcm.empty()) return;
        mdAudioQueue.insert(mdAudioQueue.end(), mdPcm.begin(), mdPcm.end());
    }
    // ★ R679：一帧音频步进（填充 → 推送计数 → 入队）
    // ★ R681：队列消费者（按上限取走，保证队列不无限增长）
    u64  mdConsumed = 0;
    // ★ R684：音频统计行（供日志/排障观察，不依赖 --md-status）
    // ★ R693：队列峰值绝对值（用于观察包络衰减）
    int MdQueuePeakAbs() const {
        int peak = 0;
        for (s16 v : mdAudioQueue) { int a = v < 0 ? -v : v; if (a > peak) peak = a; }
        return peak;
    }
    std::string MdAudioStats() const {
        char buf[160];
        std::snprintf(buf, sizeof(buf), "ticks=%llu push=%llu samples=%llu consumed=%llu queue=%zu peak=%d",
                      (unsigned long long)mdAudioTicks, (unsigned long long)mdPushFrames,
                      (unsigned long long)mdPcmSamples, (unsigned long long)mdConsumed, mdAudioQueue.size(), MdQueuePeakAbs());
        return std::string(buf);
    }
    size_t MdAudioConsume(size_t maxQueue) {
        if (mdAudioQueue.size() <= maxQueue) return 0;
        const size_t n = mdAudioQueue.size() - maxQueue;
        mdConsumed += (u64)MdTakeQueue(n);
        return n;
    }
    u64  mdAudioTicks = 0;
    u32  mdFrames = 0;              // R734: RunFrame 调用次数
    // R741: VDP status register ($C00004 read) bits
    u16  vdpStatus = 0;
    static const u16 kVdpVBlank = 0x0008, kVdpHBlank = 0x0004, kVdpOdd = 0x0010,
                       kVdpCollision = 0x0020, kVdpOverflow = 0x0040;
    void VdpSetStatus(u16 bits) { vdpStatus = (u16)(vdpStatus | bits); }
    void VdpClearStatus() { vdpStatus = 0; }
    bool VdpHas(u16 bits) const { return (vdpStatus & bits) != 0; }
    // R742: scanline-driven status (262 lines/frame, 0..224 active, 225..261 vblank)
    // R774: 测试帧缓冲（320x224 RGB32）与 BMP 落盘
    u32  fb[320 * 224] = {};
    u32  fbWrites = 0;
    // R782: 最小 tile 渲染（复用已有 vram u8[65536] / cram u8[64]）
    u16 MdVramW(int a) const { return (u16)(vram[a & 0xFFFF] | ((u16)vram[(a + 1) & 0xFFFF] << 8)); }
    u32 MdPalColor(int idx) const {
        const int o = (idx & 63) * 2;
        const u16 c = (u16)(cram[o & 63] | ((u16)cram[(o + 1) & 63] << 8));
        return (u32)(((c & 0x00E) << 1) | ((c & 0x0E0) << 3) | ((c & 0xE00) << 5));
    }
    // R784: 测试图案注入（明确是测试用，不是游戏数据）
    void MdInjectDemoPlane() {
        for (int i = 0; i < 0x10000; i++) vram[i] = 0;
        for (int i = 0; i < 64; i++) cram[i] = 0;
        for (int c = 1; c < 16; c++) { cram[c * 2] = (u8)(c * 0x11); cram[c * 2 + 1] = (u8)(c * 0x0E); }
        for (int t = 1; t < 64; t++) {
            const int base = t * 32;
            const int idx = 1 + (t % 15);   // R786: 每个 tile 一个色号
            const u16 w0 = (idx & 1) ? 0xFFFFu : 0u;
            const u16 w1 = (idx & 2) ? 0xFFFFu : 0u;
            const u16 w2 = (idx & 4) ? 0xFFFFu : 0u;
            const u16 w3 = (idx & 8) ? 0xFFFFu : 0u;
            for (int r = 0; r < 8; r++) {
                const int o = base + r * 8;
                vram[o + 0] = (u8)(w0 & 0xFF); vram[o + 1] = (u8)(w0 >> 8);
                vram[o + 2] = (u8)(w1 & 0xFF); vram[o + 3] = (u8)(w1 >> 8);
                vram[o + 4] = (u8)(w2 & 0xFF); vram[o + 5] = (u8)(w2 >> 8);
                vram[o + 6] = (u8)(w3 & 0xFF); vram[o + 7] = (u8)(w3 >> 8);
            }
        }
        vdpRegs[7] = 0; vdpRegs[16] = 0;
        for (int ty = 0; ty < 32; ty++)
            for (int tx = 0; tx < 32; tx++) {
                const int name = 1 + ((tx + ty) % 63);
                vram[0xC000 + (ty * 32 + tx) * 2] = (u8)((name >> 8) & 0xFF);   // R844 大端
                vram[0xC000 + (ty * 32 + tx) * 2 + 1] = (u8)(name & 0xFF);
            }
    }
    int  hscroll = 0, vscroll = 0;   // R788
    int  spX[8] = {}, spY[8] = {}, spTile[8] = {}, spPal[8] = {};   // R793
    bool spOn[8] = {};
    int  spriteDrawn = 0;
    void RenderPlaneA() {
        for (int ty = 0; ty < 32; ty++) {
            for (int tx = 0; tx < 32; tx++) {
                const int sy = (ty * 8 + (vscroll & 7)) & 7;
                const int srow = (ty + ((vscroll >> 3) & 27)) % 28;
                const int scol = (tx + ((hscroll >> 3) & 39)) % 40;
                const u16 name = MdVramW(0xC000 + (srow * 40 + scol) * 2);
                const int tile = name & 0x7FF;
                const int pal = (name >> 13) & 3;
                for (int row = 0; row < 8; row++) {
                    const int base = tile * 32 + row * 8;
                    const u16 p0 = MdVramW(base), p1 = MdVramW(base + 2);
                    const u16 p2 = MdVramW(base + 4), p3 = MdVramW(base + 6);
                    const int y = ty * 8 + ((row + sy) & 7);
                    if (y >= 224) continue;
                    for (int col = 0; col < 8; col++) {
                        const int bit = 7 - col;
                        const int idx = ((p0 >> bit) & 1) | (((p1 >> bit) & 1) << 1) | (((p2 >> bit) & 1) << 2) | (((p3 >> bit) & 1) << 3);
                        const int x = tx * 8 + col;
                        if (x >= 320) continue;
                        fb[y * 320 + x] = (idx == 0) ? 0u : MdPalColor((pal << 4) | idx);
                    }
                }
            }
        }
        fbWrites++;
    }
    void FbClear(u32 c) { for (int i = 0; i < 320 * 224; i++) fb[i] = c; fbWrites++; }
    void FbRow(int y, u32 c) { if (y < 0 || y >= 224) return; for (int x = 0; x < 320; x++) fb[y * 320 + x] = c; fbWrites++; }
    bool MdSaveBmp(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) return false;
        const int W = 320, Hh = 224, rowBytes = W * 3, pad = (4 - (rowBytes % 4)) % 4;
        const unsigned dataSize = (unsigned)((rowBytes + pad) * Hh);
        unsigned char hdr[54] = {};
        hdr[0] = 'B'; hdr[1] = 'M';
        unsigned fsz = 54 + dataSize;
        hdr[2] = (unsigned char)(fsz); hdr[3] = (unsigned char)(fsz >> 8); hdr[4] = (unsigned char)(fsz >> 16); hdr[5] = (unsigned char)(fsz >> 24);
        hdr[10] = 54; hdr[14] = 40;
        hdr[18] = (unsigned char)(W); hdr[19] = (unsigned char)(W >> 8);
        hdr[22] = (unsigned char)(Hh); hdr[23] = (unsigned char)(Hh >> 8);
        hdr[26] = 1; hdr[28] = 24;
        hdr[34] = (unsigned char)(dataSize); hdr[35] = (unsigned char)(dataSize >> 8); hdr[36] = (unsigned char)(dataSize >> 16); hdr[37] = (unsigned char)(dataSize >> 24);
        std::fwrite(hdr, 1, 54, f);
        unsigned char zero[3] = {0, 0, 0};
        for (int y = Hh - 1; y >= 0; y--) {
            for (int x = 0; x < W; x++) {
                const u32 c = fb[y * W + x];
                unsigned char px[3] = { (unsigned char)(c & 0xFF), (unsigned char)((c >> 8) & 0xFF), (unsigned char)((c >> 16) & 0xFF) };
                std::fwrite(px, 1, 3, f);
            }
            if (pad) std::fwrite(zero, 1, (size_t)pad, f);
        }
        std::fclose(f);
        return true;
    }
    u16  vdpLine = 0;
    u32  vblankIrq = 0;   // R743: VBlank 触发次数
    bool irq6Pending = false;   // R744: VBlank 中断挂起
    bool irq6Mask = false;      // R744: 68000 IRQ6 屏蔽（false = 屏蔽中）
    bool Irq6Active() const { return irq6Pending && irq6Mask; }
    void Irq6Ack() { irq6Pending = false; }
    void Irq6SetMask(bool on) { irq6Mask = on; }
    u32  irq6Requests = 0;   // R754
    // R746: 供 CPU 层查询的中断级别（6 = VBlank，0 = 无）
    int  MdIrqLevel() const { return Irq6Active() ? 6 : 0; }
    void VdpStepLines(int n) {
        for (int i = 0; i < n; i++) {
            vdpLine = (u16)((vdpLine + 1) % 262);
            vdpStatus = (u16)(vdpStatus & ~(kVdpVBlank | kVdpHBlank));
            vdpStatus = (u16)(vdpStatus | (vdpLine < 225 ? kVdpHBlank : kVdpVBlank));
            FbRow(vdpLine, 0x00100000u | ((u32)vdpLine << 8));   // R775b
            if (vdpLine >= 225) FbRow(187 + (int)(vdpLine - 225), 0u);   // R778: 底部 37 行黑
            if (vdpLine == 225) { vblankIrq++; irq6Pending = true; }   // R744
        }
    }          // ★ R682：音频帧计数（每调用一次 +1）
    void MdAudioFrame(int samplesPerFrame) {
        if (samplesPerFrame <= 0) return;
        mdAudioTicks++;
        MdFillPcm(samplesPerFrame);
        MdPushAudio();
        MdFlushToQueue();
    }
    size_t MdTakeQueue(size_t n) {
        if (n > mdAudioQueue.size()) n = mdAudioQueue.size();
        mdAudioQueue.erase(mdAudioQueue.begin(), mdAudioQueue.begin() + (std::ptrdiff_t)n);
        return n;
    }
    void MdPushAudio() {
        if (mdPcm.empty()) return;
        mdPushFrames++;
        mdPushSamples += (u64)mdPcm.size();
    }
    void MdFillPcm(int samples) {
        if (samples < 0) samples = 0;
        mdPcm.resize((size_t)samples);
        for (int i = 0; i < samples; i++) mdPcm[(size_t)i] = (s16)MdMixSample();
        mdPcmSamples += (u64)samples;
    }
    // ★ R647：定时器 A/B（0x24/0x25/0x26，0x27 控制）
    u16  timerA = 0, timerAReload = 0;
    u8   timerB = 0, timerBReload = 0;
    bool tAEn = false, tBEn = false;
    u8   ymStatus = 0;               // bit0 A 溢出 / bit1 B 溢出
    void YmTimerWrite(u8 reg, u8 val);
    // ★ R1363: 由 MdFm::WriteData 调用的分发入口（公开，供 owner 回调）
    void YmDispatchFromFm(int part, u8 a, u8 v);
    void YmTimerStep(int n);
    // ★ R648：6-button 手柄（X/Y/Z/MODE 在 TH 第 3 次切换后返回）
    u8   pad6Extra[2] = { 0x0F, 0x0F };   // 低有效：bit0 X / 1 Y / 2 Z / 3 MODE
    u8   Md6StepValue(int port, int step) const;
    // ★ R649：YM2612 定时器中断（屏蔽位 + 挂起）
    u8   ymIrqMask = 0;              // bit0 A / bit1 B
    void YmIrqMaskWrite(u8 m) { ymIrqMask = (u8)(m & 0x03); }
    bool YmIrqPending() const { return (ymIrqMask & ymStatus & 0x03) != 0; }
    // ★ R652：32X 窗口存根（$A15000-$A154FF）
    u8   x32Regs[16] = {};           // $A15000 系统寄存器
    u8   x32Comm[16] = {};           // $A15100 通信寄存器
    u8   x32Fb[0x40000] = {};        // ★ R653：32X 帧缓冲 256KB（2 页 × 128KB）
    u8   x32Page = 0;
    void X32SetPage(u8 p) { x32Page = (u8)(p & 1); }
    void X32FbWrite(u32 a, u8 v) { x32Fb[((u32)x32Page << 17) + (a & 0x1FFFF)] = v; }
    u8   X32FbRead(u32 a) const { return x32Fb[((u32)x32Page << 17) + (a & 0x1FFFF)]; }
    // ★ R654：SH-2 骨架（只做运行标志 + 周期计数 + PC 占位，不跑真指令）
    struct X32Cpu { bool running = false; u64 cycles = 0; u32 pc = 0; };
    X32Cpu sh2[2];
    void X32Sh2Step(int n) {
        for (int c = 0; c < 2; c++) if (sh2[c].running) { sh2[c].cycles += (u64)n; sh2[c].pc += (u32)(n * 2); }
    }
    // ★ R656：overlay 合成（0 = 32X 优先，1 = MD 优先；x32Opaque 表示 32X 该像素不透明）
    // ★ R658：PWM 音频骨架（双通道，周期 + 占空比 → 0..255 电平占位）
    u16  pwmPeriod[2] = { 0, 0 };
    u8   pwmDuty[2] = { 0, 0 };
    bool pwmEn[2] = { false, false };
    void X32PwmSet(int ch, u16 period, u8 duty) {
        if (ch < 0 || ch > 1) return;
        pwmPeriod[ch] = period; pwmDuty[ch] = duty; pwmEn[ch] = period != 0;
    }
    int X32PwmLevel(int ch) const {
        if (ch < 0 || ch > 1 || !pwmEn[ch] || pwmPeriod[ch] == 0) return 0;
        const int d = (pwmDuty[ch] > pwmPeriod[ch]) ? pwmPeriod[ch] : pwmDuty[ch];
        return (d * 255) / (int)pwmPeriod[ch];
    }
    // ★ R657：32X 启动守卫 —— 无 BIOS 时给出明确错误，不假装能跑
    static const char* X32BiosError() {
        return "32X 需要 32X BIOS（本项目未内置），请提供 BIOS 后再选择 32X 内容";
    }
    bool X32CanStart(bool biosPresent) const { return biosPresent; }
    u8   x32OverlayMode = 0;
    u16  X32Compose(u16 mdPix, u16 x32Pix, bool x32Opaque) const {
        if (x32OverlayMode == 0) return x32Opaque ? x32Pix : mdPix;
        return mdPix;                       // MD 优先：32X 只在 MD 无像素时出现（此处按 MD 恒有像素处理）
    }
    void X32SyncRun() {
        sh2[0].running = (x32Regs[0] & 0x01) != 0;   // ADEN（待核）
        sh2[1].running = (x32Regs[0] & 0x02) != 0;   // REN（待核）
    }                // ★ R634：最近一次读扇区错误（0 成功 / 1 未开镜像 / 2 越界）
    u32  cdFad = 150;                // ★ R629：当前读取 FAD（默认 150 = LBA 0）
    SsCdImage cdImg;                // ★ R624：已打开的镜像
    bool cdImgOpen = false;
    bool CdOpenImage(const std::string& p, std::string& err);
    u8   cdFifo[8] = {}; int cdFifoRd = 0, cdFifoWr = 0;   // ★ R621：数据 FIFO 存根
    u8   cdSector[2048] = {};       // ★ R622：当前扇区缓冲（由宿主/考卷填充）
public:
    // ---- 内存 ----
    u8  ram68000[0x10000];         // 64K 主 RAM（$FF0000-FFFFFF）
    std::vector<u8> rom;           // ROM（$000000-3FFFFF，最大 4MB）
    // Z80 RAM 8K（$A00000-A01FFF）+ 声音区（R94）
    u8  ramZ80[0x2000];
    // VDP（R93 骨架 / R94 全量）
    u8  vram[0x10000];             // 64K VRAM
    u8  cram[0x80];                // R879: 128 字节 = 64 色（4 调色板 × 16）
    u8  vsram[0x28];               // 40×16bit 垂直滚动
    u8  hsram[0x80];               // ★ 第 95 轮：水平滚动表（64×16bit，字节存大端）
    u16 vdpRegs[32] = {};          // ★ 第 125 轮：R17/R18 窗口平面要走 31，原来只有 24 会越界
    int vdpAddr = 0, vdpCode = 0, vdpPending = 0;   // 地址锁存状态机
    // ================= ★ R1383：68000 → VDP DMA（此前 dma 计数为 0）=================
    //   $C00004 写 0x93xx/0x94xx/0x95xx/0x96xx/0x97xx 设置长度与源地址，
    //   写完 0x97xx 立即执行（简化：真机是下一条数据口写触发）。
    u16 dmaLen  = 0;                 // 传输长度（单位：字/字节，按目标定）
    u32 dmaSrc  = 0;                 // 源地址（68000 字节地址）
    u8  dmaMode = 0;                 // 0=68K→VDP，1=VRAM 填充，2=VRAM 复制
    u64 dmaCount = 0;                // 已执行 DMA 次数（考卷/诊断）
    void DmaRun();
    int scanline = 0, dot = 0, frame = 0;
    u16 fbMd[320 * 224];           // 帧缓冲（RGB565）
    // ---- 金手指（★ 第 103 轮：CheatEngine 复用；码地址 = 68K 24 位总线）----
    // 应用点在 MD::RunFrame 尾部；适配器 MdCheatMem（md.cpp）。
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;
    struct MdCheatMem* cheatMem = nullptr;    // 惰性创建（md.cpp）
    ~MD();                                    // 释放适配器
    // ★ 第 95 轮：Z80 副 CPU + 音源
    Z80     z80;
    MdAudio snd;
    bool    z80ResetHeld = true;   // $A11200：1 = Z80 处于复位
    bool    z80BusReq = false;     // $A11100：1 = 68K 请求 Z80 总线（Z80 停跑）
    u8      z80Bank = 0;           // $A06000：Z80 ROM 窗（$8000-FFFF）的 32KB 块号
    // ★ 第 97 轮：1P 三键手柄（按下=1 的本地位：0Up 1Down 2Left 3Right 4A 5B 6C 7Start）+ TH 线
    u16     mdPad = 0;            // ★ 第 167 轮：u8 → u16（6 键手柄的 Z/X/Y/MODE 在 bit8-11）
    u16     mdPad2 = 0;           // ★ 第 144 轮：玩家 2（同样 u16，留着给 6 键）
    u8      mdTh[2] = { 1, 1 };
    // ★ 第 167 轮：6 键手柄。TH 每出现一次"1→0"就往下翻一页：
    //   第 1 页 = A/Start，第 2 页 = Z/Y，第 3 页 = X/MODE（3 键手柄只会读第 1 页）。
    //   计数在**每帧开始时清零**（真机是 1.5ms 超时，这里用帧边界近似）。
    u8      mdThCnt[2] = { 0, 0 };
    u8      MdPadData(int port) const;    // 68K 总线计数（考卷用）
    u64 busReads = 0, busWrites = 0;
    u32 lastPC = 0;
    u32 lastPc = 0;
    // 完成标记（考卷）
    bool examDone = false;
    u32 examResult[16] = {};
    int examCount = 0;
    bool selftestDone = false;      // ★ 第 130 轮：MD_STATE_TEST 自检闸门（只跑一次；默认恒 false）

    std::string romPath;

    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunFrame();
    // ---- ★ 第 130 轮：即时存档（口径同 SFC / WSC / NES / PCE）----
    //   saving=true ：buf 清空后写入「魔数 'M','D',' ',0x01 + ROM 尺寸 + 68K 上下文尺寸
    //                 + 全部可变状态」，返回 true；
    //   saving=false：先验魔数 / ROM 尺寸 / 上下文尺寸 / 档长，任一不符或越界 ⇒ return false，
    //                 且**不触碰任何状态**（失败不留半套状态）。ROM 与音频环形缓冲不入档。
    bool SerializeState(std::vector<u8>& buf, bool saving);
    u64  FbHash() const;                      // 帧缓冲 FNV-1a（自检 / 回归判"同状态是否同画面"）
    void MdStateSelfTest();                   // ★ 仅由环境变量 MD_STATE_TEST 触发（默认不跑）
    u8   Rd8(u32 a);
    u16  Rd16(u32 a);
    u32  Rd32(u32 a);
    void Wr8(u32 a, u8 v);
    void Wr16(u32 a, u16 v);
    void Wr32(u32 a, u32 v);
    void VdpWr(u32 port, u16 v);               // $C00000-FF（数据/控制）
    u16  VdpRd(u32 port);
    void VdpPump();                            // 每行推进（R94 全渲染；R93 状态机）
    u8   Z80Read(u16 a);                       // ★ 第 95 轮：Z80 侧总线（RAM/音源/bank 窗）
    void Z80Write(u16 a, u8 v);
    void RenderLine(int y);                    // ★ 第 95 轮：VDP 行渲染（md_vdp.cpp）
    void RenderPlane(int y, u32 base, bool isA);
    void RenderPlanePix(int x, int y, u32 base, bool isA);
    void RenderWinPix(int x, int y, u32 wBase);
    void RenderSprites(int y);
    void RenderVdpFrame();
    void LoadDemoTiles();   // R953: 把生成的 16 个 tile 写进 VRAM   // R802
    // R803: 给真 VDP 一套最小合法配置，用于出图验证
    void MdInjectVdpDemo() {
        for (int i = 0; i < 24; i++) vdpRegs[i] = 0;
        vdpRegs[12] = 0xC1;   // H40 + display enable (bit6)
        vdpRegs[5] = 0;
        vdpRegs[2] = 0x30;   // A plane at 0xC000
        vdpRegs[17] = 20;    // R851: winRight=320，关闭窗口层
        // R857: sprite 0 at (16,16) tile 2
        vram[0] = 0x00; vram[1] = 0x90;
        vram[2] = 0x10;
        vram[3] = 0x00;
        vram[4] = 0x00; vram[5] = 0x02;
        vram[6] = 0x00; vram[7] = 0x00;
        for (int i = 0; i < 0x10000; i++) vram[i] = 0;
        for (int c = 1; c < 64; c++) { cram[c * 2] = (u8)(c * 0x0B); cram[c * 2 + 1] = (u8)(c * 0x07); }   // R879: 64 色全填
        for (int t = 1; t < 16; t++) {
            const int base = t * 32;
            const int planes = ((t % 4) == 0) ? 4 : (1 + (t % 4));   // R878: 条纹 tile 需要 4 个平面
            for (int r = 0; r < 8; r++) {   // R851: 每行 4 字节
                const int o = base + r * 4;
                for (int q = 0; q < planes; q++) {
                    if (q > 0 && (t % 4) == 0) vram[o + q] = (u8)((r & 1) ? 0xFF : 0x00);   // R878: 只在 q>=1 做条纹
                    else vram[o + q] = 0xFF; } }
        }
        for (int ty = 0; ty < 32; ty++)
            for (int tx = 0; tx < 32; tx++) {
                const int n = (1 + ((tx + ty) % 15)) | (((tx + ty) % 4) << 13);   // R879: 4 个调色板
                vram[0xC000 + (ty * 32 + tx) * 2] = (u8)((n >> 8) & 0xFF);   // R854 大端高字节
                vram[0xC000 + (ty * 32 + tx) * 2 + 1] = (u8)(n & 0xFF);
            }
    }

    // R954: 把 16 个真实 tile 铺到 A 平面第 0 行，供画面断言使用
    void MdInjectTileDemo() {
        for (int i = 0; i < 24; i++) vdpRegs[i] = 0;
        vdpRegs[12] = 0xC1;   // H40 + 显示使能
        vdpRegs[2] = 0x30;    // A 平面 @ 0xC000
        vdpRegs[17] = 20;     // 关闭窗口层
        for (int i = 0; i < 0x10000; i++) vram[i] = 0;
        for (int c = 1; c < 64; c++) {
            cram[c * 2] = (u8)((c & 7) * 0x12);
            cram[c * 2 + 1] = (u8)(((c >> 3) & 7) * 0x0A);
        }
        LoadDemoTiles();
        // 32x32 名称表：第 0-15 列分别放 tile 0-15，其余留 0
        for (int ty = 0; ty < 32; ty++)
            for (int tx = 0; tx < 32; tx++) {
                const int n = (ty == 0 || ty == 1) ? ((tx & 0x0F) | ((tx & 3) << 13)) : 0;   // R956: 每列换调色板
                vram[0xC000 + (ty * 32 + tx) * 2]     = (u8)((n >> 8) & 0xFF);
                vram[0xC000 + (ty * 32 + tx) * 2 + 1] = (u8)(n & 0xFF);
            }
    }
};

unsigned md68k_int_level(void);   // R766: 直达 CPU 的 int_level

extern unsigned g_mdIrqEntries;   // R767
