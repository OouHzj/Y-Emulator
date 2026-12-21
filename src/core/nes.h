// ============================================================================
// nes.h —— ★ 第 89 轮起：自研 **NES 核心**（多机种第四核；6502/2A03）
//
// 规格出处：
//   · tools/ref/6502_opcodes.txt（pastraiser 全 opcode 表：助记符/周期/标志）
//   · tools/ref/nes6502_ref.cpp（olcNES 参考——只核对语义，实现为本项目风格）
//   · tools/ref/nes_nestest.log（nestest 黄金日志：逐指令 PC/A/X/Y/P/SP/CYC）
//   · 内存映射：nestest/通用惯例（2K RAM 镜像到 1FFF、PPU 2000-3FFF、APU/IO 4000-401F、
//     PRG RAM 6000-7FFF、PRG ROM 8000-FFFF；iNES 头 16 字节）
//
// 验证策略：**nestest 对拍**——逐指令与黄金日志比对（PC/A/X/Y/P/SP/CYC 全寄存器），
//   任何 CPU 语义错误都会在数千条内暴露（比自写夹具更强）。PPU/APU R90-91。
// ============================================================================
#pragma once
#include "../common.h"
#include "cheat.h"                // ★ 第 103 轮：金手指流水线（与 NDS/GBA 共用 CheatEngine）
#include <string>
#include <vector>

class NES {
public:
    // ---- 内存 ----
    u8  ram[0x800];                 // 2KB 内部 RAM（镜像到 0x1FFF）
    u8  prgRam[0x2000];             // 6000-7FFF
    std::vector<u8> prg;            // 8000-FFFF（Mapper 0：16K 镜像或 32K 直排）
    std::vector<u8> chr;            // CHR ROM/RAM 8K（R90 PPU 用）

    // ---- CPU（6502）----
    u8  a = 0, x = 0, y = 0, sp = 0xFD, p = 0x24;
    u16 pc = 0xC000;
    u64 cyc = 0;                    // 总周期
    u64 instrCount = 0;
    bool irqLine = false, nmiLine = false;   // 中断线（由 APU/PPU 置位）
    // ★ R1366：NMI/IRQ 进入（此前 nmiOccured 置位后从未被消费）
    bool NmiIrqCheck();

    // ---- 卡带（iNES + Mapper 0）----
    int  prgBanks = 0, chrBanks = 0;
    int  mapperNo = 0;
    u8   mirrorMode = 0;            // 0 横 1 纵（R90 PPU 用）
    std::string romPath, title;

    // ---- R1337: 电池存档（iNES 头 byte 6 bit 1）----
    //   prgRam 一直是 8KB；这里补"要不要落盘"和存/读/自动加载。
    bool hasBattery = false;        // 卡带声明了电池
    bool sramDirty  = false;        // 写入过 6000-7FFF
    bool NesSaveSram(const std::string& p) const {
        FILE* f = std::fopen(p.c_str(), "wb");
        if (!f) return false;
        const size_t n = std::fwrite(prgRam, 1, sizeof(prgRam), f);
        std::fclose(f);
        return n == sizeof(prgRam);
    }
    bool NesLoadSram(const std::string& p) {
        FILE* f = std::fopen(p.c_str(), "rb");
        if (!f) return false;
        const size_t n = std::fread(prgRam, 1, sizeof(prgRam), f);
        std::fclose(f);
        return n == sizeof(prgRam);
    }
    static std::string NesSramPathFor(const std::string& romPath) {
        const size_t dot = romPath.find_last_of('.');
        const size_t sep = romPath.find_last_of("/\\");
        if (dot == std::string::npos || (sep != std::string::npos && dot < sep)) return romPath + ".sav";
        return romPath.substr(0, dot) + ".sav";
    }
    bool NesAutoLoadSram(const std::string& romPath) {
        if (!hasBattery) return false;
        return NesLoadSram(NesSramPathFor(romPath));
    }
    bool NesSaveSramFor(const std::string& romPath) const {
        if (!hasBattery) return false;
        return NesSaveSram(NesSramPathFor(romPath));
    }

    // ---- PPU（第 90 轮；规格 = olcNES 2C02 参考实现 + nesdev 惯例）----
    // ---- PPU（第 90 轮；规格 = olcNES 2C02 参考实现 + nesdev 惯例）----
    u8  vram[0x4000];               // 命名表/属性表区（含镜像；0x3000-0x3EFF 镜像 0x2000）
    u8  palRam[0x20];               // 调色板 RAM（0x3F00-0x3F1F；背景 0 镜像）
    u8  oam2[256];                  // OAM
    u8  ppuCtrl = 0, ppuMask = 0, ppuStatus = 0;
    u8  oamAddr = 0;
    u16 v = 0, t = 0;               // 当前/暂存 VRAM 地址（loopy）
    u8  fineX = 0, w = 0;           // 细滚动 X / 写触发器
    int scanline = -1;              // ★-1..261（-1 = pre-render；从 0 起会让首帧粗Y 偏 1）
    int dot = 0;                    // 0..340
    int frame = 0;
    u16 fbNes[256 * 240];           // RGB565 帧缓冲（NES 输出 256x240）
    u16 bgShiftLo = 0, bgShiftHi = 0, atShiftLo = 0, atShiftHi = 0;
    u16 nextTileLo = 0, nextTileHi = 0, nextAt = 0;
    bool nmiOccured = false;
    u8  vramLatch = 0, readBuf = 0;
    void LoadNextTile();
    void IncrementScrollX();
    void IncrementScrollY();
    u8  PpuRegRd(u16 a);
    void PpuRegWr(u16 a, u8 val);
    void PpuClock();                // 每 CPU 周期 3 PPU 点
    u8  PpuRd(u16 a);
    void PpuWr(u16 a, u8 v_);
    u16 MirrorVert(u16 a) const;    // 命名表镜像（先横/纵）
    // ---- APU（第 92 轮；规格 = nesdev 2A03 惯例；断言只压有据部分）----
    // 脉冲×2：定时器/占空比4档/长度/包络/扫频；三角：定时器/长度/线性计数；噪声：LFSR/长度
    struct Pulse {
        bool en = false; u16 timer = 0, period = 0; u8 duty = 0, seqPos = 0;
        u8 len = 0; bool lenHalt = false, loopEnv = false;
        u8 envVol = 15, envStart = 0, envDiv = 0, envTick = 0;   // R1409: power-on = full volume
        bool envConst = false, envReset = false;
        bool sweepEn = false; u8 sweepPer = 0, sweepShift = 0, sweepTick = 0; bool sweepNeg = false;
        u16 sweepShadow = 0; bool sweepReload = false;
    } pul[2];
    struct Triangle {
        bool en = false; u16 timer = 0, period = 0; u8 seqPos = 0;
        u8 len = 0; bool lenHalt = false; u8 linReload = 0, linCnt = 0; bool linStart = false;
    } tri;
    struct Noise {
        bool en = false; u16 timer = 0; u8 periodIdx = 0; u16 lfsr = 1;
        u8 len = 0; bool lenHalt = false, mode = false;
        u8 envVol = 15, envStart = 0, envDiv = 0, envTick = 0;   // R1409: power-on = full volume
        bool envConst = false, envReset = false;
    } noi;

    // ★ R1355：DMC（增量调制采样通道）—— 此前只有状态位占位
    struct Dmc {
        bool en = false;                 // $4015 bit4
        bool irqEn = false;              // $4010 bit7
        bool loop = false;               // $4010 bit6
        u8   rateIdx = 0;                // $4010 bit0-3
        u8   level = 0;                  // 7 位输出电平 0..127（$4011 可直载）
        u16  addr = 0xC000;              // 当前读地址
        u16  addrLoad = 0xC000;          // 重载值
        u16  lenLeft = 1;                // 剩余字节数
        u16  lenLoad = 1;                // 重载值
        u8   shiftReg = 0;               // 当前字节
        int  bitsLeft = 0;               // 本字节还剩几位
        u32  timer = 0;                  // 速率分频计数
        bool irqFlag = false;            // 采样结束且非循环
        long bytesRead = 0;              // 累计读字节（考卷断言用）
        long bitsOut = 0;                // 累计输出位（考卷断言用）
    } dmc;
    void DmcStep();                      // 每 CPU 周期推进
    // R1355: 考卷钩子 —— DMC 采样源。**独立缓冲**，不碰 PRG 映射
    //   （实测：直接写 prg 时与 Rd 的映射不一致，读到的是 0x00 而不是 0xFF）
    u8 dmcTestBuf[256] = {};
    bool dmcUseTestBuf = false;
    void DmcTestFill(u8 v) { for (int i = 0; i < 256; i++) dmcTestBuf[i] = v; dmcUseTestBuf = true; }
    void DmcTestClear() { dmcUseTestBuf = false; }
    void DmcRestart();                   // 从 addrLoad/lenLoad 重新开始
    // ★ R1409：frameCtr 原为 u8、但与 7457 比较 ⇒ **帧序列器从未运行**（长度/扫频/帧 IRQ 全死）
    u16 frameCtr = 0; u8 frameStep = 0;               // 帧计数器（4/5 步序列，7457 需 16 位）
    bool irqInhibit = false, frameIrq = false, fiveMode = false;
    u8  status = 0;                                  // $4015
    // 采样环（复用 GB APU 口径）
    short apuOut[8192 * 2];
    volatile int apuW = 0; u64 apuReadTotal = 0, samplesOut = 0; u32 apuAcc = 0;
    int apuR = 0;                     // R1245: 读指针
    void ApuClock();                                 // 每 CPU 周期（=APU 半周期粒度）
    int PopOut(int maxPairs, short* dst);   // R1245: 取出 APU 样本（与 GB/GBA 同名同义）
    u8   ApuRegRd(u16 a);
    void ApuRegWr(u16 a, u8 v_);
    // ---- Mapper（第 92 轮起；R1786 补全 Mapper 0/1/2/3/4 真实 PRG/CHR 映射与 MMC3 IRQ）----
    u8  mapperShift = 0, mapperShiftCnt = 0;         // MMC1 5 位移位
    u8  mmc1Ctrl = 0x0C, mmc1Chr0 = 0, mmc1Chr1 = 0; // MMC1 寄存器（默认 PRG 模式 3）
    u8  mmc1Prg = 0;                                 // MMC1 PRG bank
    u8  uxromBank = 0;                               // Mapper 2 (UxROM) 16KB PRG bank
    u8  cnromBank = 0;                               // Mapper 3 (CNROM) 8KB CHR bank
    u8  mmc3BankSel = 0;                             // Mapper 4 (MMC3) $8000 选择/模式
    u8  mmc3Regs[8] = {};                            // Mapper 4 R0..R7
    u8  mmc3IrqLatch = 0;                            // Mapper 4 $C000
    u8  mmc3IrqCtr = 0;                              // Mapper 4 扫描线计数器
    bool mmc3IrqReload = false;                      // Mapper 4 $C001
    bool mmc3IrqEn = false;                          // Mapper 4 $E000/$E001
    // ★ 第 97 轮：1P 手柄（串行）：padBits = 并行按下位（串行序 A,B,Sel,Start,Up,Down,Left,Right = bit0-7）
    u8  padBits = 0, padShift = 0; bool padStrobe = false;
    u8  padBits2 = 0, padShift2 = 0;   // ★ 第 144 轮：玩家 2（$4017）
    size_t MapPrg(u16 a) const;
    size_t MapChr(u16 a) const;
    void MapperWr(u16 a, u8 v_);
    void Mmc3ClockIrq();
    // ★ 第 129 轮：逐核即时存档（实现见 state_simple.cpp；ROM 不入档，只校验尺寸）
    bool SerializeState(std::vector<u8>& buf, bool saving);
    // ---- nestest 对拍状态 ----
    bool nestestMode = false;
    u8   lastOp = 0;
    u16  lastPC = 0;


    bool LoadROM(const std::string& path, std::string& err);
    void Reset();                   // 复位到 reset 向量
    void ResetAt(u16 addr);         // nestest：直接从指定地址跑
    void Step();                    // 执行一条指令（含周期）
    void RunCycles(u64 n);

    // ---- 总线 ----
    u8   Rd(u16 a);
    void Wr(u16 a, u8 v);
    u16  Rd16(u16 a) { return (u16)(Rd(a) | (Rd((u16)((a + 1) & 0xFFFF)) << 8)); }
    void Wr16(u16 a, u16 v) { Wr(a, (u8)v); Wr((u16)((a + 1) & 0xFFFF), (u8)(v >> 8)); }

    // ---- 金手指（★ 第 103 轮：CheatEngine 复用；码地址 = NES CPU 16 位空间）----
    // 应用点 = CheatApply()（core_api 的 NesCore::RunFrame 帧边界调用）；适配器 NesCheatMem（nes.cpp）。
    CheatEngine cheat;
    CheatEngine::State cheatState;
    int  cheatApplyFrom = -1;
    struct NesCheatMem* cheatMem = nullptr;
    ~NES();
    void CheatApply();      // 惰性创建适配器并应用已启用条目
};
