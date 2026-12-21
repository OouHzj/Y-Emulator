// ============================================================================
// sms.h —— ★ R602：SMS / Game Gear 核心骨架（Z80 + 内存映射 + VDP 端口协议）
// 规格出处：tools/ref/sms_notes.md（R601 采集，SMS Power 三份文档）
// 本轮范围：内存图 + Sega mapper + VDP 寄存器/VRAM/CRAM 端口协议 + 帧推进 + 手柄端口 + 状态字节
// 未做：Mode 4 背景/精灵渲染、PSG 合成、行中断精确时序（后续轮）
// ============================================================================
#pragma once
#include "../common.h"
#include "md_z80.h"
#include <string>
#include <vector>

class SMS {
public:
    std::vector<u8> rom;            // 卡带 ROM（原始 .sms/.gg）
    u8 ram[0x2000] = {};            // $C000-$DFFF（8KB，$E000 起镜像）
    u8 vram[0x4000] = {};           // 16KB
    u8 cram[0x20] = {};             // 32 字节（前 16 背景 / 后 16 精灵）
    u8 vdpRegs[0x10] = {};
    u16 vdpAddr = 0;
    u8  vdpLatch = 0;               // 控制端口第一字节
    bool vdpLatchFull = false;
    u8  status = 0;                 // bit7 vblank / bit6 line / bit5 collision / bit4 overflow
    int mapper[3] = { 0, 1, 2 };    // 三个 16KB 槽（以 16KB 为单位）
    bool gg = false;                // Game Gear 模式（12 位调色板）
    u8  pad1 = 0xFF, pad2 = 0xFF;   // 低有效
    u16 cramGg[32] = {};             // ★ R609：GG 12 位调色板（0x0RGB）
    bool resetKey = false;          // ★ R609：复位键（$DD bit4，0=按下）
    u8  ggStereo = 0xFF;
    u8  ggLatch = 0;                 // ★ R1796：从 static 迁入实例（可 Reset/序列化）
    int frame = 0;
    long z80CyclesPerFrame = 59736; // NTSC 262×342/3×2

    u16 fbSms[256 * 192] = {};       // ★ R603：RGB565 帧缓冲
    u16 fbGg[160 * 144] = {};        // ★ R607：GG 视窗（256×192 取 (48,6)）
    bool linePending = false;       // ★ R607：行中断挂起（无独立状态位）
    u8  sprMask[256 * 192] = {};    // ★ R1388：精灵占用位图（碰撞检测用）
    u16 pal565[32] = {};
    void BuildPalette();
    void RenderFrame();

    Z80 z80;
    std::string romPath, title;

    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunFrame();
    u8   Rd(u16 a);
    void Wr(u16 a, u8 v);
    u8   In(u16 port);
    void Out(u16 port, u8 v);
    void SetPad(u8 p1, u8 p2) { pad1 = p1; pad2 = p2; }
    bool SerializeState(std::vector<u8>& io, bool save);   // ★ R605
    // ---- ★ R606：SN76489 PSG ----
    u16 psgFreq[4] = {};            // 10 位分频（0 ⇒ 1024）
    u8  psgVol[4] = {};             // 4 位衰减（0 最响，15 静音）
    bool psgTone[4] = { true, true, true, false };   // 通道 3 为噪声
    u8  psgNoiseCfg = 0;            // 3 位（bit2 白噪声、bit1-0 速率）
    u16 psgLfsr = 0x8000;
    // ★ R1401：考卷钩子 —— 只走一步 LFSR（读真实实现，不做副本）
    u16 PsgNoiseStepForTest() {
        const u16 tapBit = (psgNoiseCfg & 4) ? (u16)((psgLfsr >> 3) & 1) : (u16)0;
        const u16 bit = (u16)(((psgLfsr & 1) ^ tapBit) & 1);
        psgLfsr = (u16)((psgLfsr >> 1) | (bit << 15));
        return psgLfsr;
    }
    int psgCounter[4] = {};
    bool psgOut[4] = {};
    u8  psgLatch = 0;
    void PsgWrite(u8 v);
    void PsgStep(int samples);       // 35795Hz 输出
    short psgRing[8192 * 2] = {};
    int psgWr = 0, psgRd = 0;
    static const int kSmsSndRate = 35795;
};
