// ============================================================================
// ngp.h —— 自研 SNK Neo Geo Pocket / Color（NGP / NGPC）核心
//
// 架构要点（100% 原创 C++20，零外部模拟核依赖）：
//   · CPU ：Toshiba TLCS-900H（32/16/8 位 4 组寄存器银行 + IX/IY/IZ/SP + 完整寻址与 ALU/分支/位/块指令 + 定时/中断）
//   · 音频：复用自研 Z80 副处理器（4 KB 共享声卡 RAM）+ T6W28 双声道独立音量 PSG（3 方波 + 1 噪声）+ 立体声 8 位 DAC
//   · 图形：K1GE / K2GE PPU（160×152 RGB565 · 4096 色 12-bit 调色板 · 双滚动平面 · 64 精灵支持链式定位/翻转/三档优先级 · 窗口裁切 · 逐扫描线光栅）
//   · 存档：AMD/Toshiba 卡带 Flash 写/擦状态机（支持电池存档导入导出）+ 确定性即时存档
// ============================================================================
#pragma once

#include "../common.h"
#include "md_z80.h"
#include <string>
#include <vector>

struct NGP {
    static constexpr int kScreenW   = 160;
    static constexpr int kScreenH   = 152;
    static constexpr int kSndRate   = 44100;
    static constexpr int kTotalLines = 199;

    // ---- TLCS-900H CPU 状态 ----
    struct Cpu {
        u32 bank[4][4] = {};        // 4 组寄存器银行 × {XWA, XBC, XDE, XHL}
        u32 xreg[4]    = {};        // {XIX, XIY, XIZ, XSP}
        u32 pc         = 0x200000;  // 24 位程序计数器
        u16 sr         = 0xF800;    // SYSM=1, IFF=7, MAX=1, RFP=0, F=0
        u8  fPrime     = 0;         // EX F,F' 影子标志位
        bool halted    = false;
        u64 cycles     = 0;

        int Rfp() const { return (sr >> 8) & 3; }
        int Iff() const { return (sr >> 12) & 7; }
        u8  F()   const { return (u8)(sr & 0xFFu); }
        void SetF(u8 v) { sr = (u16)((sr & 0xFF00u) | v); }
    } cpu;

    // ---- Z80 副 CPU + T6W28 立体声 PSG + 8-bit 立体声 DAC ----
    Z80  z80;
    bool z80Enabled = false;
    bool z80Reset   = true;
    bool sndEnabled = false;
    u8   commByte   = 0;            // $00BC / Z80 $8000 双向通信锁存

    struct T6w28 {
        u16 tonePeriod[3] = { 1, 1, 1 };
        int toneCnt[3]    = { 0, 0, 0 };
        s8  toneOut[3]    = { 1, 1, 1 };
        u8  noiseCtrl     = 0;
        u16 noiseShift    = 0x4000;
        int noiseCnt      = 0;
        s8  noiseOut      = 1;
        u8  attL[4]       = { 15, 15, 15, 15 };
        u8  attR[4]       = { 15, 15, 15, 15 };
        u8  latchCh       = 0;
        bool latchVol     = false;
        u8  dacL          = 0x80;
        u8  dacR          = 0x80;
        double sampleAcc  = 0.0;
    } psg;

    // ---- 内存与显存 ----
    u8  sfr[0x100]     = {};        // $0000-$00FF 内部 SFR
    u8  ram[0x3000]    = {};        // $4000-$6FFF 12 KB 主工作 RAM
    u8  z80Ram[0x1000] = {};        // $7000-$7FFF 4 KB 共享声卡 RAM
    u8  vram[0x4000]   = {};        // $8000-$BFFF 16 KB K1GE/K2GE 寄存器+调色板+表+字模

    // ---- 只读 BIOS 存根与卡带元信息（不入即时存档）----
    struct RomMeta {
        u8   bios[0x10000] = {};    // $FF0000-$FFFFFF 64 KB HLE BIOS 存根与矢量
        u32  entryPc       = 0x200040;
        bool colorCart     = true;
        bool flashDirty    = false;
    } romMeta;

    // ---- 卡带 ROM 与 Flash 电池存档 ----
    std::vector<u8> rom;            // 原始只读 ROM（≤4 MB）
    std::vector<u8> flash;          // 运行时可读/可编程 Flash 镜像（与 rom 同长）
    u8   flashState  = 0;           // AMD/Toshiba Flash 命令机状态
    bool flashIdMode = false;
    std::string romPath;
    std::string cartTitle;

    // ---- 定时器、microDMA 与光栅状态 ----
    struct MicroDma {
        u32 dmas[4] = {};           // 32-bit 源地址
        u32 dmad[4] = {};           // 32-bit 目标地址
        u16 dmac[4] = {};           // 16-bit 剩余传输次数
        u8  dmam[4] = {};           // 8-bit 模式 (bits0..1=宽度 0:1B/1:2B/2:4B, bits2..4=步进模式)
    } dma;
    u8   tReg[4]     = {};          // TREG0..TREG3 比较值
    u8   tCnt[4]     = {};          // 8-bit 定时器计数
    u32  tPrescale   = 0;
    int  scanline    = 0;
    u32  frameCount  = 0;
    u32  irqPending  = 0;           // bit0=VBlank, bit1=HBlank, bit2=T0, bit3=T1, bit4=Z80, bit5=T2, bit6=T3

    // ---- 输入（active-high: 0Up 1Down 2Left 3Right 4A 5B 6Option）----
    u8   padState    = 0;

    // ---- 输出缓冲（瞬态音频环不入即时存档）----
    u16 fb[kScreenW * kScreenH] = {};
    struct AudioBuf {
        short out[8192 * 2] = {};
        int   rd = 0, wr    = 0;
        u64   total         = 0;
    } audio;

    // ---- 生命周期 ----
    bool LoadROM(const std::string& path, std::string& err);
    void Reset();
    void RunFrame();

    // ---- 总线读写 ----
    u8   Rd8(u32 a);
    u16  Rd16(u32 a);
    u32  Rd32(u32 a);
    void Wr8(u32 a, u8 v);
    void Wr16(u32 a, u16 v);
    void Wr32(u32 a, u32 v);

    // ---- Z80 总线与音频 ----
    u8   Z80Rd(u16 a);
    void Z80Wr(u16 a, u8 v);
    void PsgWrite(bool isLeft, u8 v);
    void AudioStep(int cpuCycles);

    // ---- 渲染与存档 ----
    void RenderScanline(int y);
    bool SerializeState(std::vector<u8>& buf, bool saving);
    bool ExportBattery(std::vector<u8>& out) const;
    bool ImportBattery(const std::vector<u8>& in);
    void ClearBatteryDirty() { romMeta.flashDirty = false; }

private:
    void InitBiosHle();
    void HandleBiosSyscall();
    bool TriggerMicroDma(u8 vecCode);
    void StepTimers(int cyc);
    void CheckInterrupts();
    int  StepCpu();

    // TLCS-900H 寄存器读写辅助
    u8   GetR8(u8 code) const;
    void SetR8(u8 code, u8 v);
    u16  GetR16(u8 code) const;
    void SetR16(u8 code, u16 v);
    u32  GetR32(u8 code) const;
    void SetR32(u8 code, u32 v);
    u8   GetShortR8(int r3) const;
    void SetShortR8(int r3, u8 v);
    u16  GetShortR16(int r3) const;
    void SetShortR16(int r3, u16 v);
    u32  GetShortR32(int r3) const;
    void SetShortR32(int r3, u32 v);
    bool EvalCond(int cc) const;

    u8   Fetch8();
    u16  Fetch16();
    u32  Fetch24();
    u32  Fetch32();
    void Push16(u16 v);
    void Push32(u32 v);
    u16  Pop16();
    u32  Pop32();

    // ALU 辅助（统一维护 S/Z/H/V/N/C 标志位）
    u32  AluAdd(u32 a, u32 b, u32 cin, int bits);
    u32  AluSub(u32 a, u32 b, u32 bin, int bits);
    u32  AluLogic(u32 res, int bits, bool setH);
    u32  AluShift(int op, u32 val, int cnt, int bits);
    int  ExecRegOp(int sizeBits, u8 regCode);
    int  ExecSrcMemOp(int sizeBits, u32 ea, u8 srcPrefix);
    int  ExecDstMemOp(u32 ea);
    u32  DecodeMemEA(u8 prefix, int& extraCyc);
};
