// ============================================================================
// src/core/c64.h —— R1801: Commodore 64 核心（第 19 核，全新干净模块化骨架）
//   MOS 6510 CPU（完整官方 151 条指令 + BCD + 6510 $00/$01 端口 + PLA 银行切换）
//   预留 VIC-II (R1803)、CIA 6526 #1/#2 与 SID 6581/8580 (R1804) 寄存器与总线结构
//   纯平台无关 C++20，零 Win32 依赖，桌面与 Android 共用。
// ============================================================================
#pragma once

#include "common.h"
#include <cstdint>
#include <string>
#include <vector>

struct C64 {
    static constexpr int kScreenW = 320;
    static constexpr int kScreenH = 200;
    static constexpr int kSampleRate = 44100;
    static constexpr int kAudioRingCap = 8192;
    // PAL C64: 985248 Hz / 50.125 Hz ≈ 19656 cycles/frame (312 lines × 63 cycles)
    static constexpr int kCyclesPerLine = 63;
    static constexpr int kLinesPerFrame = 312;

    // ---- MOS 6510 CPU 寄存器 ----
    u8  a = 0, x = 0, y = 0, sp = 0xFD, p = 0x24;
    u16 pc = 0xFCE2;
    u64 cycles = 0;
    u64 instrCount = 0;
    bool nmiLine = false;
    bool nmiPrev = false;
    bool nmiPending = false;
    bool irqLine = false;
    bool halted = false;

    // ---- 6510 片上 I/O 端口（$0000 方向 / $0001 数据；真机上拉 bit0..2=1）----
    u8  cpuDir  = 0x2F;
    u8  cpuPort = 0x37;

    // ---- 内存与 ROM（无版权清洁室最小 KERNAL/BASIC/CHAR ROM）----
    u8  ram[0x10000] = {};
    u8  colorRam[0x400] = {};     // $D800-$DBFF，低 4 位有效
    u8  basicRom[0x2000] = {};    // $A000-$BFFF
    u8  charRom[0x1000]  = {};    // $D000-$DFFF (CHAREN=0)
    u8  kernalRom[0x2000] = {};   // $E000-$FFFF

    // ---- VIC-II ($D000-$D03F) ----
    u8  vicRegs[64] = {};
    u16 rasterLine = 0;
    u16 rasterCmp  = 0;
    u8  vicIrqFlag = 0;
    u8  vicIrqMask = 0;

    // ---- CIA 6526 #1 ($DC00) & #2 ($DD00) ----
    struct Cia {
        u8  pra = 0xFF, prb = 0xFF, ddra = 0, ddrb = 0;
        u16 ta = 0xFFFF, taLatch = 0xFFFF;
        u16 tb = 0xFFFF, tbLatch = 0xFFFF;
        u8  tod10 = 0, todSec = 0, todMin = 0, todHr = 0;
        u8  sdr = 0;
        u8  icrData = 0;
        u8  icrMask = 0;
        u8  cra = 0, crb = 0;
        void Reset();
    };
    Cia cia1, cia2;
    u8  keyMatrix[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    u8  joyPort2 = 0xFF;          // 低有效：bit0=Up bit1=Down bit2=Left bit3=Right bit4=Fire

    // ---- SID 6581/8580 ($D400-$D41F) ----
    u8  sidRegs[32] = {};
    s16 sndOut[kAudioRingCap * 2] = {};
    int sndRd = 0, sndWr = 0;
    u64 sndTotal = 0;

    // ---- 帧缓冲（320×200 RGB565）----
    u16 fbC64[kScreenW * kScreenH] = {};
    u64 frameCount = 0;

    // ---- 已载入的 PRG 缓存（Reset 时可重装）----
    std::vector<u8> prgData;
    u16 prgLoadAddr = 0x0801;
    u16 prgEntryPc  = 0x0801;
    bool hasPrg = false;

    // ---- 生命周期与装载 ----
    C64();
    void InitCleanRoms();
    void Reset();
    bool LoadPRGBytes(const u8* data, size_t size, std::string& err);
    bool LoadROM(const std::string& path, std::string& err);

    // ---- 总线与 PLA 银行切换 ----
    u8   EffectivePort() const;
    u8   Rd8(u16 addr);
    void Wr8(u16 addr, u8 val);
    u16  Rd16(u16 addr);

    // ---- CPU 单步与帧推进 ----
    int  StepCpu();
    void TriggerNmi(bool asserted);
    void SetIrqLine(bool asserted);
    void RunFrame();
    void RenderFrame();

    // ---- 即时存档（确定性序列化）----
    bool SaveState(std::vector<u8>& out) const;
    bool LoadState(const std::vector<u8>& in);

private:
    u8   VicRd(u8 reg);
    void VicWr(u8 reg, u8 val);
    u8   CiaRd(Cia& c, bool isCia1, u8 reg);
    void CiaWr(Cia& c, bool isCia1, u8 reg, u8 val);
    u8   SidRd(u8 reg);
    void SidWr(u8 reg, u8 val);

    void Push8(u8 v);
    u8   Pop8();
    void Push16(u16 v);
    u16  Pop16();
    void SetNZ(u8 v);
    void DoAdc(u8 v);
    void DoSbc(u8 v);
    void DoCmp(u8 regVal, u8 v);
    void ServiceInterrupt(u16 vecAddr, bool isBrk);
};

extern C64 g_c64;
