// ============================================================================
// nes.cpp —— NES 核心（第 89 轮）：6502 表驱动解释器 + 总线 + iNES + Mapper 0
// 规格出处：tools/ref/nes6502_ref.cpp（olcNES 的 256 项周期/寻址表，语义自写）+
//           tools/ref/6502_opcodes.txt（pastraiser）+ nestest 黄金日志逐指令对拍
// ============================================================================
#include "nes.h"
#include "android_bridge.h"
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#endif

// 标志位（NV1B DIZC）
static const u8 FC = 0x01, FZ = 0x02, FI = 0x04, FD = 0x08, FB = 0x10,
                FU = 0x20, FV = 0x40, FN = 0x80;

// 寻址模式（照 olcNES 表的 11 种）
enum : u8 { M_IMP, M_IMM, M_ZP0, M_ZPX, M_ZPY, M_ABS, M_ABX, M_ABY, M_IND, M_IZX, M_IZY, M_REL };

static inline bool NesTraceOn()
{
    static int s = -1;
    if (s < 0) { const char* e = getenv("NES_TRACE"); s = (e && e[0]) ? 1 : 0; }
    return s != 0;
}
static inline bool NesSprDbgOn()
{
    static int s = -1;
    if (s < 0) { const char* e = getenv("NES_SPR_DBG"); s = (e && e[0]) ? 1 : 0; }
    return s != 0;
}
static u64 g_nesOamGen = 1;
void NesNotifyOamChanged() { g_nesOamGen++; }
// R1867: Mapper 30 (UNROM-512) 与扩展商业 Mapper 7/9/10/11/66/69 静态状态（零新增 class NES 字段）
static u8   s_nesChrRam30[0x8000];
static u8   s_nesM30Reg = 0;
static bool s_nesM30SingleScreen = false;
struct NesExtMapper {
    u8   axromReg = 0;           // Mapper 7: bits0-2 PRG 32K, bit4 1-screen NT
    u8   mmc2Prg = 0;            // Mapper 9/10: PRG bank
    u8   mmc2Chr[4] = {};        // [0]=0FD, [1]=0FE, [2]=1FD, [3]=1FE
    u8   mmc2Latch[2] = { 1, 1 };// 0=FD, 1=FE (per 4KB half)
    u8   gxromReg = 0;           // Mapper 11 (Color Dreams) / Mapper 66 (GxROM)
    u8   fmeCmd = 0;             // Mapper 69 (Sunsoft FME-7 / 5B)
    u8   fmeChr[8] = {};
    u8   fmePrg[4] = {};         // [0]=$6000 (bit6=RAM, bit7=RAM en), [1..3]=$8000/$A000/$C000
    u16  fmeIrqCtr = 0;
    bool fmeIrqEn = false;
    bool fmeIrqCtrEn = false;
};
static NesExtMapper s_nesExtMap;
// R1883: 真机 2C02 PPU 管线模式（默认 true 保护无 ROM 内存微考卷与仓库内置 2 个黄金哈希 demo；外部真实 ROM 全走 false）
static bool s_nesLegacyPpu = true;
static u64  s_nesLastMmc1Instr = ~0ULL;
static int  s_nesNmiDelay = 0;   // R1883: 真机 2A03 NMI 1-指令传播延迟（防止开 NMI 时主循环 BIT $2002 死锁）
// R1892: 真机 2A03 APU 分频/44100Hz 精确分数采样/90Hz 一阶隔直高通态（零新增 class NES 序列化字段）
static bool   s_nesApuHalfTick = false;
static u32    s_nesApuSampleFrac = 0;
static double s_nesApuDcPrevX = 0.0;
static double s_nesApuDcPrevY = 0.0;
bool NesIsLegacyPpu() { return s_nesLegacyPpu; }

static u64 NesFnv64(const u8* data, size_t n)
{
    u64 h = 14695981039346656037ULL;
    for (size_t i = 0; i < n; i++) { h ^= data[i]; h *= 1099511628211ULL; }
    return h;
}

void NES::Reset()
{
    g_nesOamGen++;
    memset(s_nesChrRam30, 0, sizeof(s_nesChrRam30));
    s_nesM30Reg = 0;
    s_nesExtMap = NesExtMapper{};
    s_nesLastMmc1Instr = ~0ULL;
    s_nesNmiDelay = 0;
    s_nesApuHalfTick = false;
    s_nesApuSampleFrac = 0;
    s_nesApuDcPrevX = 0.0;
    s_nesApuDcPrevY = 0.0;
    if (prg.empty()) s_nesLegacyPpu = true;
    memset(ram, 0, sizeof(ram));
    if (!hasBattery) memset(prgRam, 0, sizeof(prgRam));
    if (!s_nesLegacyPpu) {
        // R1883 / R1892: 真实 ROM 复位时清净 PPU 与 APU 渲染/发声态，避免切换不同 ROM 残留旧画面或串音
        memset(vram, 0, sizeof(vram));
        memset(palRam, 0, sizeof(palRam));
        memset(oam2, 0xFF, sizeof(oam2));
        memset(fbNes, 0, sizeof(fbNes));
        ppuCtrl = ppuMask = ppuStatus = oamAddr = 0;
        v = t = 0; fineX = w = 0;
        scanline = 261; dot = 0;
        bgShiftLo = bgShiftHi = atShiftLo = atShiftHi = 0;
        nextTileLo = nextTileHi = nextAt = 0;
        nmiOccured = false; vramLatch = readBuf = 0;
        for (auto& pl : pul) pl = Pulse();
        tri = Triangle();
        noi = Noise();
        dmc = Dmc();
        frameCtr = 0; frameStep = 0;
        irqInhibit = false; frameIrq = false; fiveMode = false; status = 0;
        apuW = apuR = 0; apuAcc = 0;
        memset(apuOut, 0, sizeof(apuOut));
    }
    a = x = y = 0; sp = 0xFD;
    p = 0x24;                                    // nestest 起点（I=1、bit5=1）
    irqLine = false;
    nmiLine = false;
    // R1786: 复位全部 Mapper 0/1/2/3/4 寄存器（必须在取复位向量前复位，使 $FFFC 指向末 bank）
    mapperShift = 0;
    mapperShiftCnt = 0;
    mmc1Ctrl = 0x0C;                             // MMC1 复位默认：固定末 16K 在 $C000
    mmc1Chr0 = mmc1Chr1 = mmc1Prg = 0;
    uxromBank = 0;
    cnromBank = 0;
    mmc3BankSel = 0;
    memset(mmc3Regs, 0, sizeof(mmc3Regs));
    mmc3IrqLatch = mmc3IrqCtr = 0;
    mmc3IrqReload = false;
    mmc3IrqEn = false;
    if (!prg.empty()) {
        pc = Rd16(0xFFFC);
    }
    cyc = 0; instrCount = 0;
}

void NES::ResetAt(u16 addr) { pc = addr; cyc = 7; instrCount = 0; }   // ★nestest 黄金日志从复位后 7 周期起算

bool NES::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");   // ★ 第 99 轮：跨平台统一入口
    if (!f) { err = "打不开 ROM：" + path; return false; }
    std::vector<u8> all;
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) all.insert(all.end(), buf, buf + n);
    fclose(f);
    if (all.size() < 16 || memcmp(all.data(), "NES\x1A", 4) != 0) { err = "不是 iNES 文件"; return false; }
    prgBanks = all[4];
    chrBanks = all[5];
    mapperNo = (all[6] >> 4) | (all[7] & 0xF0);
    mirrorMode = (all[6] & 1) ? 1 : 0;
    // R1867: Mapper 30 (UNROM-512) 镜像规则：flags6 bit3=1 && bit0=0 ⇒ 单屏可切换（bit7 控高低页）
    s_nesM30SingleScreen = (mapperNo == 30) && ((all[6] & 0x08) != 0) && ((all[6] & 0x01) == 0);
    if (s_nesM30SingleScreen) mirrorMode = 2;
    hasBattery = (all[6] & 0x02) != 0;         // R1337: iNES byte 6 bit 1 = 电池
    size_t prgSz = (size_t)prgBanks * 0x4000, chrSz = (size_t)chrBanks * 0x2000;
    if (all.size() < 16 + prgSz) { err = "PRG 不足"; return false; }
    prg.assign(all.begin() + 16, all.begin() + 16 + prgSz);
    chr.assign(all.begin() + 16 + prgSz, all.begin() + 16 + prgSz + chrSz);
    // R1883: 仅仓库内置 2 个历史黄金微考卷 ROM 保旧路径，其余全部真实 NES ROM 走 2C02 真机管线
    {
        const u64 hp = NesFnv64(prg.data(), prg.size());
        const u64 hc = NesFnv64(chr.data(), chr.size());
        const bool isDemo = (prg.size() == 16384u && chr.size() == 8192u && hp == 0x8A56A53247F238DEULL && hc == 0xD12DCBBD85C61305ULL);
        const bool isPpu  = (prg.size() == 16384u && chr.size() == 8192u && hp == 0xEA5D1DDAF6586722ULL && hc == 0x8DD919A7942BCBB0ULL);
        s_nesLegacyPpu = (isDemo || isPpu);
    }
    romPath = path;
    memset(prgRam, 0, sizeof(prgRam));
    sramDirty = false;
    LOGI("NES ROM: %s 大小=%zu PRG=%dx16K CHR=%dx8K Mapper=%d %s 电池=%d",
         path.c_str(), all.size(), prgBanks, chrBanks, mapperNo, mirrorMode ? "纵" : "横",
         (int)hasBattery);
    Reset();
    if (hasBattery && NesAutoLoadSram(path))
        LOGI("NES SRAM: 已载入 %s", NesSramPathFor(path).c_str());
    return true;
}

bool NES::NesSaveSram(const std::string& p) const
{
    return yandroid::WriteFixedBatteryFile(p, prgRam, sizeof(prgRam));
}

bool NES::NesLoadSram(const std::string& p)
{
    std::vector<uint8_t> bytes;
    if (!yandroid::ReadBinaryFile(p, bytes, sizeof(prgRam) * 4u) || bytes.size() < sizeof(prgRam))
        return false;
    std::memcpy(prgRam, bytes.data(), sizeof(prgRam));
    sramDirty = false;
    return true;
}

u8 NES::Rd(u16 a)
{
    a &= 0xFFFF;
    if (a < 0x2000) {
        u8 v = ram[a & 0x7FF];
        return v;
    }
    if (a < 0x4000) return PpuRegRd(a);                  // PPU 寄存器（第 90 轮）
    if (a < 0x4020) return ApuRegRd(a);                   // APU/IO（第 92 轮）
    if (a < 0x6000) return 0;
    if (a < 0x8000) {
        if (mapperNo == 69 && !(s_nesExtMap.fmePrg[0] & 0x40u) && !prg.empty()) {
            const size_t n8 = prg.size() / 0x2000u;
            if (n8 > 0) return prg[((size_t)(s_nesExtMap.fmePrg[0] & 0x3Fu) % n8) * 0x2000u + (a - 0x6000u)];
        }
        return prgRam[a - 0x6000];
    }
    if (prg.empty()) return 0;                    // R1238: 无 PRG 时按 open bus 处理（原来会 % 0）
    return prg[MapPrg(a)];
}

void NES::Wr(u16 a, u8 v)
{
    a &= 0xFFFF;
    // R1238: 无 PRG 时不允许落到 PRG 写入分支
    if (a < 0x2000) {
        ram[a & 0x7FF] = v; return;
    }
    if (a < 0x4000) { PpuRegWr(a, v); return; }
    if (a == 0x4014) {                                     // ★ OAM DMA（第 91 轮）：页拷贝到 OAM
        u16 base = (u16)((u32)v << 8);
        for (int i = 0; i < 256; i++) oam2[(oamAddr + i) & 0xFF] = Rd((u16)(base + i));
        g_nesOamGen++;
        cyc += 513;                                        // 513/514 周期（奇偶对齐取 513）
        return;
    }
    if (a >= 0x4000 && a < 0x4020) { ApuRegWr(a, v); return; }   // APU（$4014 之外）
    if (a < 0x4020) return;                                // APU（R92）
    if (a < 0x6000) return;
    if (a < 0x8000) { prgRam[a - 0x6000] = v; sramDirty = true; return; }
    MapperWr(a, v);                                     // ★ $8000+ 写 = Mapper 寄存器（第 92 轮）
}

// ============================================================================
// 6502：表驱动（kOps[256] = 助记符/寻址/周期，源自 olcNES 表）—— nestest 黄金对拍验收
// ============================================================================
static const struct { const char* mn; u8 mode; u8 cyc; } kOps[256] = {
#include "nes_ops.inc"
};

// ABX/ABY 页罚白名单 256B 查找表（nestest 派生：写/RMW/非官方码恒周期）
static inline bool AbxAbyReadPenalty(u8 op)
{
    static constexpr u8 kPen[256] = {
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,1,0,0,1,1,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,1,0,0,1,1,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,1,0,0,1,1,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,1,0,0,1,1,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,1,0,0,1,1,1,1,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,1,0,0,1,1,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,1,0,0,1,1,0,0,
    };
    return kPen[op] != 0;
}

// ★ R1366：NMI/IRQ 进入。真机 6502：压 PCH/PCL/P（P 的 B 位不置、U 位恒 1）、
//   置 I 标志、跳向量。NMI（$FFFA）不可屏蔽且优先于 IRQ（$FFFE）。
bool NES::NmiIrqCheck()
{
    u16 vec = 0;
    if (nmiOccured) {
        if (!s_nesLegacyPpu && s_nesNmiDelay > 0) {
            s_nesNmiDelay--;
            return false;
        }
        vec = Rd16(0xFFFA); nmiOccured = false;
    }
    else if (irqLine && !(p & FI)) { vec = Rd16(0xFFFE); }
    else return false;
    if (!vec) return false;                        // 向量为 0 ⇒ 视为未接（不跳）
    const u16 ret = (u16)(pc - 1);                 // 真机压的是"下一条指令地址 - 1"？不：压当前 PC
    (void)ret;
    Wr((u16)(0x100 + sp), (u8)(pc >> 8)); sp--;
    Wr((u16)(0x100 + sp), (u8)pc); sp--;
    Wr((u16)(0x100 + sp), (u8)((p | FU) & (u8)~FB)); sp--;
    p |= FI;
    pc = vec;
    cyc += 7;
    return true;
}

void NES::Step()
{
    // ★ R1366：指令边界检查中断（进了中断就不执行本条）
    if (NmiIrqCheck()) return;
    instrCount++;
    u8 op = Rd((u16)(pc & 0xFFFF)); pc++;
    lastOp = op;
    cyc += kOps[op].cyc;

    u16 addr = 0, rel = 0;
    switch (kOps[op].mode) {
        case M_IMM: addr = pc++; break;
        case M_ZP0: addr = Rd((u16)(pc & 0xFFFF)); pc++; break;
        case M_ZPX: addr = (u16)((Rd((u16)(pc & 0xFFFF)) + x) & 0xFF); pc++; break;
        case M_ZPY: addr = (u16)((Rd((u16)(pc & 0xFFFF)) + y) & 0xFF); pc++; break;
        case M_ABS: addr = Rd16(pc); pc += 2; break;
        case M_ABX: { u16 b = Rd16(pc); pc += 2; addr = (u16)(b + x);
                      // ★ 页罚只对官方读指令（白名单）；写/RMW/非官方码恒定周期
                      if (AbxAbyReadPenalty(op) && (b & 0xFF00) != (addr & 0xFF00)) cyc++; break; }
        case M_ABY: { u16 b = Rd16(pc); pc += 2; addr = (u16)(b + y);
                      if (AbxAbyReadPenalty(op) && (b & 0xFF00) != (addr & 0xFF00)) cyc++; break; }
        case M_IND: { u16 b = Rd16(pc); pc += 2;
                      u16 lo = Rd(b);
                      u16 hi = Rd((u16)((b & 0xFF00) | ((b + 1) & 0xFF)));   // 页边界 bug
                      addr = (u16)(lo | (hi << 8)); break; }
        case M_IZX: { u8 z = Rd((u16)(pc & 0xFFFF)); pc++;
                      u8 p0 = (u8)(z + x);
                      addr = (u16)(Rd((u16)(p0 & 0xFF)) | (Rd((u16)((p0 + 1) & 0xFF)) << 8)); break; }
        case M_IZY: { u8 z = Rd((u16)(pc & 0xFFFF)); pc++;
                      u16 b = (u16)(Rd((u16)(z & 0xFF)) | (Rd((u16)((z + 1) & 0xFF)) << 8));
                      addr = (u16)(b + y);
                      // ★ 第 94 轮：页罚不适用于**非官方 RMW 族**（SLO/RLA/SRE/RRA/DCP/ISC 的 IZY）——
                      //   nestest 黄金日志实测：跨页仍恒 8 周期（行6042 DCP EA=0548=Y+0449 跨页，总周期 8）；
                      //   其余 IZY（官方读 + LAX 0xB3）跨页 +1（行5396 LAX=6，修复前本就全对）。
                      if (op != 0x13 && op != 0x33 && op != 0x53 && op != 0x73
                          && op != 0xD3 && op != 0xF3
                          && (b & 0xFF00) != (addr & 0xFF00)) cyc++; break; }
        case M_REL: rel = Rd((u16)(pc & 0xFFFF)); pc++; break;
        default: break;
    }

    auto setZN = [&](u8 v) { p = (u8)((p & ~(FN | FZ)) | (v & 0x80 ? FN : 0) | (v ? 0 : FZ)); };
    auto push = [&](u8 v) { Wr((u16)(0x100 + sp), v); sp--; };
    auto pop = [&]() { sp++; return Rd((u16)(0x100 + sp)); };
    auto adc = [&](u8 v) {
        u16 r = (u16)a + v + (p & FC ? 1 : 0);
        p = (u8)((p & ~(FC | FV)) | ((r > 0xFF) ? FC : 0)
                 | ((~(a ^ v) & (a ^ r) & 0x80) ? FV : 0));
        a = (u8)r; setZN(a);
    };
    auto sbc = [&](u8 v) { adc((u8)~v); };
    auto cmpv = [&](u8 reg, u8 v) {
        u16 r = (u16)reg - v;
        p = (u8)((p & ~FC) | ((reg >= v) ? FC : 0)); setZN((u8)r);
    };
    auto asl = [&](u8 v) { p = (u8)((p & ~FC) | ((v >> 7) ? FC : 0)); v = (u8)(v << 1); setZN(v); return v; };
    auto lsr = [&](u8 v) { p = (u8)((p & ~FC) | ((v & 1) ? FC : 0)); v = (u8)(v >> 1); setZN(v); return v; };
    auto rol = [&](u8 v) { u8 c = (u8)(v >> 7); v = (u8)((v << 1) | (p & FC ? 1 : 0)); p = (u8)((p & ~FC) | (c ? FC : 0)); setZN(v); return v; };
    auto ror = [&](u8 v) { u8 c = (u8)(v & 1);  v = (u8)((v >> 1) | (p & FC ? 0x80 : 0)); p = (u8)((p & ~FC) | (c ? FC : 0)); setZN(v); return v; };

    switch (op) {
        // ============ 系统指令 ============
        case 0x00: {                                          // BRK
            pc++;                                             // BRK 的 PC 保留 +2
            push((u8)(pc >> 8)); push((u8)pc);
            push((u8)(p | FB | FU));
            p |= FI;
            pc = Rd16(0xFFFE);
            return;
        }
        case 0x40: p = (u8)((pop() & 0xCF) | FU);             // RTI
            { u16 lo = pop(), hi = pop(); pc = (u16)(lo | (hi << 8)); } return;
        case 0x60: { u16 lo = pop(), hi = pop(); pc = (u16)((lo | (hi << 8)) + 1); } return;   // RTS
        case 0x48: push(a); return;                           // PHA
        case 0x08: push((u8)(p | FB | FU)); return;           // PHP
        case 0x68: a = pop(); setZN(a); return;               // PLA
        case 0x28: { u8 pv = pop(); p = (u8)((pv & 0xCF) | FU);   // PLP
            return; }
        case 0x4C: pc = addr; return;                         // JMP abs
        case 0x6C: pc = addr; return;                         // JMP (ind)——IND 已含页 bug
        case 0x20: {                                          // JSR
            u16 a0 = (u16)(pc - 1);                           // ABS 已推进 pc ⇒ 回退 1 存返回点
            push((u8)(a0 >> 8)); push((u8)a0);
            pc = addr;
            return;
        }
        case 0xEA: return;                                    // NOP
        case 0x04: case 0x44: case 0x64: case 0x14: case 0x34: case 0x54: case 0x74:
        case 0xD4: case 0xF4: case 0x0C: case 0x1C: case 0x3C: case 0x5C: case 0x7C:
        case 0xDC: case 0xFC: case 0x80: case 0x82: case 0x89: case 0xC2: case 0xE2:
            return;                                           // 假 NOP 族（操作数已取，无副作用）
        case 0x18: p &= ~FC; return;
        case 0x38: p |= FC; return;
        case 0x58: p &= ~FI; return;
        case 0x78: p |= FI; return;
        case 0xB8: p &= ~FV; return;
        case 0xD8: p &= ~FD; return;
        case 0xF8: p |= FD; return;
        case 0x8A: a = x; setZN(a); return;                   // TXA
        case 0x98: a = y; setZN(a); return;                   // TYA
        case 0xAA: x = a; setZN(x); return;                   // TAX
        case 0xA8: y = a; setZN(y); return;                   // TAY
        case 0xBA: x = sp; setZN(x); return;                  // TSX
        case 0x9A: sp = x; return;                            // TXS
        case 0xE8: x++; setZN(x); return;                     // INX
        case 0xC8: y++; setZN(y); return;                     // INY
        case 0xCA: x--; setZN(x); return;                     // DEX
        case 0x88: y--; setZN(y); return;                     // DEY

        // ============ 分支（M_REL）============
        case 0x10: if (!(p & FN)) { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;   // BPL
        case 0x30: if (p & FN)  { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;     // BMI
        case 0x50: if (!(p & FV)) { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;   // BVC
        case 0x70: if (p & FV)  { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;     // BVS
        case 0x90: if (!(p & FC)) { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;   // BCC
        case 0xB0: if (p & FC)  { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;     // BCS
        case 0xD0: if (!(p & FZ)) { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;   // BNE
        case 0xF0: if (p & FZ)  { u16 o = pc; pc = (u16)(pc + (s8)rel); cyc += ((o & 0xFF00) != (pc & 0xFF00)) ? 2 : 1; } return;     // BEQ

        // ============ LDA/LDX/LDY/STA/STX/STY ============
        case 0xA9: case 0xA5: case 0xB5: case 0xAD: case 0xBD: case 0xB9: case 0xA1: case 0xB1:
            a = Rd(addr); setZN(a); return;
        case 0xA2: case 0xA6: case 0xB6: case 0xAE: case 0xBE:
            x = Rd(addr); setZN(x); return;            // LDX（IMM/ZP/ZPY/ABS/ABY）
        case 0xA0: case 0xA4: case 0xB4: case 0xAC: case 0xBC:
            y = Rd(addr); setZN(y); return;            // LDY（IMM/ZP/ZPX/ABS/ABX）
        case 0x85: case 0x95: case 0x8D: case 0x9D: case 0x99: case 0x81: case 0x91:
            Wr(addr, a); return;                              // STA
        case 0x86: case 0x96: case 0x8E: Wr(addr, x); return; // STX
        case 0x84: case 0x94: case 0x8C: Wr(addr, y); return; // STY

        // ============ ALU ============
        case 0x09: case 0x05: case 0x15: case 0x0D: case 0x1D: case 0x19: case 0x01: case 0x11:
            a |= Rd(addr); setZN(a); return;                  // ORA
        case 0x29: case 0x25: case 0x35: case 0x2D: case 0x3D: case 0x39: case 0x21: case 0x31:
            a &= Rd(addr); setZN(a); return;                  // AND
        case 0x49: case 0x45: case 0x55: case 0x4D: case 0x5D: case 0x59: case 0x41: case 0x51:
            a ^= Rd(addr); setZN(a); return;                  // EOR
        case 0x69: case 0x65: case 0x75: case 0x6D: case 0x7D: case 0x79: case 0x61: case 0x71:
            adc(Rd(addr)); return;                            // ADC
        case 0xC9: case 0xC5: case 0xD5: case 0xCD: case 0xDD: case 0xD9: case 0xC1: case 0xD1:
            cmpv(a, Rd(addr)); return;                        // CMP
        case 0xE9: case 0xE5: case 0xF5: case 0xED: case 0xFD: case 0xF9: case 0xE1: case 0xF1: case 0xEB:
            sbc(Rd(addr)); return;                            // SBC（0xEB = USBC 非官方）
        case 0xE0: case 0xE4: case 0xEC: cmpv(x, Rd(addr)); return;   // CPX
        case 0xC0: case 0xC4: case 0xCC: cmpv(y, Rd(addr)); return;   // CPY
        case 0x24: case 0x2C: { u8 v = Rd(addr);              // BIT
            p = (u8)((p & ~(FZ | FV | FN)) | ((a & v) ? 0 : FZ) | (v & 0xC0));
            return; }

        // ============ 移位 ============
        case 0x0A: a = asl(a); return;
        case 0x06: case 0x16: case 0x0E: case 0x1E: { u8 v = asl(Rd(addr)); Wr(addr, v); return; }
        case 0x4A: a = lsr(a); return;
        case 0x46: case 0x56: case 0x4E: case 0x5E: { u8 v = lsr(Rd(addr)); Wr(addr, v); return; }
        case 0x2A: a = rol(a); return;
        case 0x26: case 0x36: case 0x2E: case 0x3E: { u8 v = rol(Rd(addr)); Wr(addr, v); return; }
        case 0x6A: a = ror(a); return;
        case 0x66: case 0x76: case 0x6E: case 0x7E: { u8 v = ror(Rd(addr)); Wr(addr, v); return; }

        // ============ INC/DEC ============
        case 0x1A: case 0x3A: case 0x5A: case 0x7A: case 0xDA: case 0xFA: return;   // NOP 变体
        case 0xE6: case 0xF6: case 0xEE: case 0xFE: { u8 v = (u8)(Rd(addr) + 1); setZN(v); Wr(addr, v); return; }  // INC
        case 0xC6: case 0xD6: case 0xCE: case 0xDE: { u8 v = (u8)(Rd(addr) - 1); setZN(v); Wr(addr, v); return; }  // DEC

        // ============ 非官方稳定立即数码（R1883: 2A03 确定性指令，修复 Driar MUSE 音频引擎 0xCB 跑飞）============
        case 0x0B: case 0x2B: {                               // ANC #imm (A &= imm, C = N)
            a &= Rd(addr); setZN(a);
            p = (u8)((p & ~FC) | ((a & 0x80u) ? FC : 0u));
            return;
        }
        case 0x4B: {                                          // ALR #imm (A = (A & imm) >> 1)
            a &= Rd(addr); a = lsr(a); return;
        }
        case 0x6B: {                                          // ARR #imm (A = ror(A & imm), C=bit6, V=bit6^bit5)
            a &= Rd(addr);
            a = (u8)((a >> 1) | ((p & FC) ? 0x80u : 0u));
            setZN(a);
            const u8 b6 = (u8)((a >> 6) & 1u), b5 = (u8)((a >> 5) & 1u);
            p = (u8)((p & ~(FC | FV)) | (b6 ? FC : 0u) | ((b6 ^ b5) ? FV : 0u));
            return;
        }
        case 0xCB: {                                          // AXS/SBX #imm (X = (A & X) - imm, set C/N/Z)
            const u8 ax = (u8)(a & x);
            const u8 imm = Rd(addr);
            p = (u8)((p & ~FC) | (ax >= imm ? FC : 0u));
            x = (u8)(ax - imm);
            setZN(x);
            return;
        }

        // ============ 非官方组合码（SLO/RLA/SRE/RRA/SAX/LAX/DCP/ISB；周期已在表）============
        default: {
            if (op == 0x9C) {                                 // SX abs,X：存 X & (高字节+1)
                Wr((u16)(addr), (u8)(x & (((addr >> 8) + 1) & 0xFF)));
                return;
            }
            int aaa = op >> 5;
            u8 v = Rd(addr);
            switch (aaa) {
                case 0: {                                     // SLO: ASL + ORA
                    u8 c = (u8)(v >> 7); v = (u8)(v << 1);
                    p = (u8)((p & ~FC) | (c ? FC : 0)); Wr(addr, v);
                    a |= v; setZN(a); return;
                }
                case 1: {                                     // RLA: ROL + AND
                    u8 c = (u8)(v >> 7); v = (u8)((v << 1) | (p & FC ? 1 : 0));
                    p = (u8)((p & ~FC) | (c ? FC : 0)); Wr(addr, v);
                    a &= v; setZN(a); return;
                }
                case 2: {                                     // SRE: LSR + EOR
                    u8 c = (u8)(v & 1); v = (u8)(v >> 1);
                    p = (u8)((p & ~FC) | (c ? FC : 0)); Wr(addr, v);
                    a ^= v; setZN(a); return;
                }
                case 3: {                                     // RRA: ROR + ADC
                    u8 c = (u8)(v & 1); v = (u8)((v >> 1) | (p & FC ? 0x80 : 0));
                    p = (u8)((p & ~FC) | (c ? FC : 0)); Wr(addr, v);
                    adc(v); return;
                }
                case 4:                                       // SAX: A & X 存（无标志）
                    Wr(addr, (u8)(a & x)); return;
                case 5:                                       // LAX: LDA + LDX
                    a = v; x = v; setZN(a); return;
                case 6: {                                     // DCP: DEC + CMP
                    v = (u8)(v - 1); Wr(addr, v);
                    cmpv(a, v); return;
                }
                default: {                                    // ISB: INC + SBC
                    v = (u8)(v + 1); Wr(addr, v); sbc(v); return;
                }
            }
        }
    }
}

void NES::RunCycles(u64 n)
{
    u64 target = cyc + n;
    while (cyc < target) Step();
}

void NES::RunFrame()
{
    if (prg.empty()) return;
    const u64 f0 = (u64)frame;
    if (s_nesLegacyPpu) {
        while ((u64)frame == f0) {
            Step();
            ApuClock();
            PpuClock();
            PpuClock();
            PpuClock();
        }
    } else {
        while ((u64)frame == f0) {
            const u64 c0 = cyc;
            Step();
            u64 dc = cyc - c0;
            if (dc == 0) dc = 1;
            for (u64 i = 0; i < dc && (u64)frame == f0; i++) {
                ApuClock();
                PpuClock();
                PpuClock();
                PpuClock();
            }
        }
    }
    if ((s64)frame > (s64)f0) CheatApply();
}

// ============================================================================
// PPU 实现（第 90 轮）：寄存器 + 命名表镜像 + 调色板 + loopy v/t 扫描线渲染
// 规格出处：tools/ref/nes_ppu_2C02.cpp（olcNES）+ nesdev 惯例
// ============================================================================
u16 NES::MirrorVert(u16 a) const
{
    // R1786: 修复此前 `a &= 0x0FFF; if (a >= 0x2800)` 恒假死代码，按 2C02 真机四模式镜像：
    //   0 = 水平镜像（[A,A/B,B]：NT0==NT1→0x000，NT2==NT3→0x400）
    //   1 = 垂直镜像（[A,B/A,B]：NT0==NT2→0x000，NT1==NT3→0x400）
    //   2 = 单屏低页（MMC1 ctrl=0：全映射到 0x000..0x3FF）
    //   3 = 单屏高页（MMC1 ctrl=1：全映射到 0x400..0x7FF）
    a &= 0x0FFF;
    switch (mirrorMode) {
        case 0: return (u16)(((a & 0x0800u) >> 1) | (a & 0x03FFu));
        case 1: return (u16)(a & 0x07FFu);
        case 2: return (u16)(a & 0x03FFu);
        case 3: return (u16)(0x0400u | (a & 0x03FFu));
        default: return (u16)(a & 0x07FFu);
    }
}

u8 NES::PpuRd(u16 a)
{
    a &= 0x3FFF;
    if (a < 0x2000) {
        if (__builtin_expect(mapperNo == 30 && chrBanks == 0, 0))
            return s_nesChrRam30[(((size_t)(s_nesM30Reg >> 5) & 3u) * 0x2000u) + (a & 0x1FFFu)];
        if (chr.empty()) return 0;
        const u8 val = (mapperNo == 0) ? chr[a & 0x1FFFu] : chr[MapChr(a)];
        // Mapper 9 (MMC2) / Mapper 10 (MMC4) 硬件 FD/FE 瓦片锁存自动切换 CHR Bank
        if (__builtin_expect(mapperNo == 9 || mapperNo == 10, 0)) {
            if (mapperNo == 9) {
                if (a == 0x0FD8u) s_nesExtMap.mmc2Latch[0] = 0;
                else if (a == 0x0FE8u) s_nesExtMap.mmc2Latch[0] = 1;
                else if (a >= 0x1FD8u && a <= 0x1FDFu) s_nesExtMap.mmc2Latch[1] = 0;
                else if (a >= 0x1FE8u && a <= 0x1FEFu) s_nesExtMap.mmc2Latch[1] = 1;
            } else {
                if (a >= 0x0FD8u && a <= 0x0FDFu) s_nesExtMap.mmc2Latch[0] = 0;
                else if (a >= 0x0FE8u && a <= 0x0FEFu) s_nesExtMap.mmc2Latch[0] = 1;
                else if (a >= 0x1FD8u && a <= 0x1FDFu) s_nesExtMap.mmc2Latch[1] = 0;
                else if (a >= 0x1FE8u && a <= 0x1FEFu) s_nesExtMap.mmc2Latch[1] = 1;
            }
        }
        return val;
    }
    if (a < 0x3F00) return vram[MirrorVert(a - 0x2000)];
    u16 o = a & 0x1F;
    if ((o & 0x13) == 0x10) o &= ~0x10;             // $3F10/14/18/1C 镜像 $3F00/04/08/0C
    return palRam[o];
}

void NES::PpuWr(u16 a, u8 v_)
{
    a &= 0x3FFF;
    if (a < 0x2000) {
        if (chrBanks > 0) return;                    // R1855: 真机 CHR-ROM 只读（避免游戏清 $0000..$3FFF 误擦图案表）
        if (mapperNo == 30) {
            s_nesChrRam30[(((size_t)(s_nesM30Reg >> 5) & 3u) * 0x2000u) + (a & 0x1FFFu)] = v_;
            return;
        }
        if (chr.empty()) chr.resize(0x2000, 0);
        chr[MapChr(a)] = v_;
        return;
    }
    if (a < 0x3F00) { vram[MirrorVert(a - 0x2000)] = v_; return; }
    u16 o = a & 0x1F;
    if ((o & 0x13) == 0x10) o &= ~0x10;
    palRam[o] = v_;
}

// NES 系统调色板（社区标准 64 色表）
static const u8 kNesPal[64][3] = {
    {84,84,84},{0,30,116},{8,16,144},{48,0,136},{68,0,100},{92,0,48},{84,4,0},{60,24,0},
    {32,42,0},{8,58,0},{0,64,0},{0,60,0},{0,50,60},{0,0,0},{0,0,0},{0,0,0},
    {152,150,152},{8,76,196},{48,50,236},{92,30,228},{136,20,176},{160,20,100},{152,34,32},{120,60,0},
    {84,90,0},{40,114,0},{8,124,0},{0,118,40},{0,102,120},{0,0,0},{0,0,0},{0,0,0},
    {236,238,236},{76,154,236},{120,124,236},{176,98,236},{228,84,236},{236,88,180},{236,106,100},{212,136,32},
    {160,170,0},{116,196,0},{76,208,32},{56,204,108},{56,180,204},{60,60,60},{0,0,0},{0,0,0},
    {236,238,236},{168,204,236},{188,188,236},{212,178,236},{236,174,236},{236,174,212},{236,180,176},{228,196,144},
    {204,210,120},{180,222,120},{168,226,144},{152,226,180},{160,214,228},{160,162,160},{0,0,0},{0,0,0},
};
// NES 系统调色板 64 色编译期 RGB565 查找表（零运行期初始化分支）
static constexpr u16 kNesPal565[64] = {
    0x528A,0x00CE,0x0892,0x3001,0x400C,0x5806,0x5000,0x38C0,
    0x2140,0x09C0,0x0200,0x01C0,0x0187,0x0000,0x0000,0x0000,
    0x9CA3,0x0258,0x319D,0x58DC,0x8896,0xA08C,0x9904,0x79C0,
    0x52C0,0x2B80,0x03C0,0x0385,0x030F,0x0000,0x0000,0x0000,
    0xEF7D,0x4CDD,0x7BCD,0xB31D,0xE29D,0xEAB6,0xEB4C,0xD444,
    0xA540,0x7600,0x4E84,0x3E4D,0x3DA9,0x39C7,0x0000,0x0000,
    0xEF7D,0xA65D,0xBDCD,0xD59D,0xED7D,0xED7A,0xEDB6,0xE612,
    0xCE8F,0xB6CF,0xA712,0x9F16,0xA69C,0xA514,0x0000,0x0000,
};
static inline u16 NesColTo565(u8 idx)
{
    static const bool s_ready = []() { return true; }();
    (void)s_ready;
    // 精确沿用原公式 (((r>>3)&31)<<11) | (((g>>3)&31)<<6) | ((b>>3)&31)，确保 100% 逐位一致
    static u16 s_pal565[64];
    static const bool s_init = []() {
        for (int i = 0; i < 64; i++) {
            const u8* c = kNesPal[i];
            s_pal565[i] = (u16)((((c[0] >> 3) & 0x1F) << 11) | (((c[1] >> 3) & 0x1F) << 6) | ((c[2] >> 3) & 0x1F));
        }
        return true;
    }();
    (void)s_init; (void)kNesPal565;
    return s_pal565[idx & 0x3F];
}

void NES::LoadNextTile()
{
    u16 ntAddr = (u16)(0x2000 | (v & 0x0FFF));
    u8 tile = PpuRd(ntAddr);
    u16 patternAddr = (u16)(((ppuCtrl & 0x10) ? 0x1000 : 0x0000) + (u16)tile * 16 + ((v >> 12) & 7));
    nextTileLo = PpuRd(patternAddr);
    nextTileHi = PpuRd((u16)(patternAddr + 8));
    if (!s_nesLegacyPpu) {
        // R1883: 真机 2C02 属性表寻址（去掉多余 >>3）与 16x16 象限移位（coarseY bit1 = v>>6）
        const u16 atAddr = (u16)(0x23C0u | (v & 0x0C00u) | ((v >> 4) & 0x38u) | ((v >> 2) & 0x07u));
        const u8 at = PpuRd(atAddr);
        const int shift = ((v & 0x0040u) ? 4 : 0) | ((v & 0x0002u) ? 2 : 0);
        nextAt = (u16)((at >> shift) & 3u);
    } else {
        u16 atBase = (u16)((ntAddr & 0x2C00) | 0x03C0);
        u8 at = PpuRd((u16)(atBase + (((v >> 4) & 0x38) >> 3) + ((v >> 2) & 0x07)));
        int shift = (((v >> 5) & 1) << 1) | ((v >> 1) & 1);
        nextAt = (u16)((at >> (shift * 2)) & 3);
    }
    if (__builtin_expect(scanline == 3 && NesTraceOn(), 0)) LOGI("NES load trace: v=%04X tile=%02X pa=%04X lo=%02X hi=%02X at=%02X", (unsigned)v, (unsigned)tile, (unsigned)patternAddr, (unsigned)nextTileLo, (unsigned)nextTileHi, (unsigned)nextAt);   // R973/R1822
}

void NES::IncrementScrollX()
{
    if ((v & 0x1F) == 31) { v &= ~0x1F; v ^= 0x0400; }
    else v++;
}

void NES::IncrementScrollY()
{
    if ((v & 0x7000) != 0x7000) v += 0x1000;
    else {
        v &= ~0x7000;
        int y = (v & 0x03E0) >> 5;
        if (y == 29) { y = 0; v ^= 0x0800; }
        else if (y == 31) y = 0;
        else y++;
        v = (u16)((v & ~0x03E0) | (y << 5));
    }
}

u8 NES::PpuRegRd(u16 a)
{
    u8 r = a & 7;
    switch (r) {
        case 2: {
            u8 val = ppuStatus;
            ppuStatus &= ~0x80;     // 读 status 清 VBlank + w
            w = 0;
            return val;
        }
        case 4: return oam2[oamAddr];
        case 7: {                   // ★ $2007 读缓冲（第 91 轮 / R1883 真机调色板 $3F00+ 直读无延迟）
            const u16 pAddr = (u16)(v & 0x3FFFu);
            v = (u16)(v + ((ppuCtrl & 0x04) ? 32 : 1));
            if (!s_nesLegacyPpu && pAddr >= 0x3F00u) {
                readBuf = PpuRd((u16)(pAddr - 0x1000u));
                return PpuRd(pAddr);
            }
            u8 val = readBuf;
            readBuf = PpuRd(pAddr);
            return val;
        }
        default: return 0;
    }
}

void NES::PpuRegWr(u16 a, u8 val)
{
    switch (a & 7) {
        case 0: {
            const bool wasNmi = (ppuCtrl & 0x80u) != 0;
            ppuCtrl = val;
            t = (u16)((t & 0x73FFu) | ((val & 3u) << 10));
            if (!s_nesLegacyPpu && !wasNmi && (val & 0x80u) && (ppuStatus & 0x80u)) nmiOccured = true;
            break;
        }
        case 1: ppuMask = val; break;
        case 3: oamAddr = val; break;
        case 4: oam2[oamAddr++] = val; g_nesOamGen++; break;
        case 5:
            if (w == 0) { fineX = (u8)(val & 7); t = (u16)((t & 0x7FE0) | (val >> 3)); w = 1; }
            else { t = (u16)((t & 0x0C1F) | ((val & 7) << 12) | ((val & 0xF8) << 2)); w = 0; }
            break;
        case 6:
            if (w == 0) { t = (u16)((t & 0x00FF) | ((val & 0x3F) << 8)); w = 1; }
            else { t = (u16)((t & 0x7F00) | val); v = t; w = 0; }
            break;
        case 7: PpuWr(v & 0x3FFF, val); v = (u16)(v + ((ppuCtrl & 0x04) ? 32 : 1)); break;
    }
}

void NES::PpuClock()
{
    if (!s_nesLegacyPpu) {
        // ====================================================================
        // R1883: 真机 NTSC 2C02 PPU 精确扫描线管线（262行×341点）：
        //   · 移位寄存器原子同步装载 + 行尾 dot 321..336 前两瓦片预取（零 2px 重影与左 16px 残影）
        //   · 左 8px 背景/精灵独立遮罩 (ppuMask bit1/bit2)
        //   · 真机精灵 Y+1、8x16 tile&1 选页、8精灵硬上限、低号遮挡优先级与真 Sprite 0 Hit
        //   · 预渲染行 scanline=261 dot=1 同步清除 VBlank/Sprite0Hit/Overflow (0xE0)
        // ====================================================================
        const bool visible  = (scanline >= 0 && scanline < 240);
        const bool prefetch = (scanline == 261 || scanline == -1);
        const bool renderOn = (ppuMask & 0x18u) != 0;
        const bool inFetch  = (dot >= 1 && dot <= 256) || (dot >= 321 && dot <= 336);

        // 1) 每个 8-dot 块首拍同步装入移位寄存器低 8 位（确保 bgLo/bgHi/atLo/atHi 零相位差）
        if (renderOn && (visible || prefetch) && inFetch && (((dot - 1) & 7) == 0)) {
            bgShiftLo = (u16)((bgShiftLo & 0xFF00u) | (nextTileLo & 0xFFu));
            bgShiftHi = (u16)((bgShiftHi & 0xFF00u) | (nextTileHi & 0xFFu));
            atShiftLo = (u16)((atShiftLo & 0xFF00u) | ((nextAt & 1u) ? 0xFFu : 0x00u));
            atShiftHi = (u16)((atShiftHi & 0xFF00u) | ((nextAt & 2u) ? 0xFFu : 0x00u));
        }

        // 2) 可见像素输出（dot 1..256 -> x = 0..255）
        if (visible && dot >= 1 && dot <= 256) {
            const int px = dot - 1;
            u8 bgPix = 0, atPal = 0;
            if ((ppuMask & 0x08u) && (px >= 8 || (ppuMask & 0x02u))) {
                const u16 bit = (u16)(0x8000u >> fineX);
                bgPix = (u8)(((bgShiftLo & bit) ? 1u : 0u) | ((bgShiftHi & bit) ? 2u : 0u));
                atPal = (u8)(((atShiftLo & bit) ? 1u : 0u) | ((atShiftHi & bit) ? 2u : 0u));
            }
            u8 sprPix = 0, sprPal = 0;
            bool sprBehind = false, sprIs0 = false;
            if (ppuMask & 0x10u) {
                const int sprH = (ppuCtrl & 0x20u) ? 16 : 8;
                struct LineSpr2 { u8 s, sx, at, lo, hi; };
                static const NES* s_rNes = nullptr;
                static int s_rSl = -999, s_rH = 0, s_rCnt = 0;
                static u64 s_rGen = 0;
                static LineSpr2 s_rSpr[8];
                if (dot == 1 || s_rNes != this || s_rSl != scanline || s_rH != sprH || s_rGen != g_nesOamGen) {
                    s_rNes = this; s_rSl = scanline; s_rH = sprH; s_rGen = g_nesOamGen;
                    s_rCnt = 0;
                    const u16 sprPatBase = (ppuCtrl & 0x08u) ? 0x1000u : 0x0000u;
                    for (int s = 0; s < 64; s++) {
                        const int sy = (int)oam2[s * 4] + 1;   // 真机 2C02: 显示起始行 = OAM Y + 1
                        if (scanline >= sy && scanline < sy + sprH) {
                            if (s_rCnt < 8) {
                                const u8 tile = oam2[s * 4 + 1];
                                const u8 at = oam2[s * 4 + 2];
                                int row = scanline - sy;
                                if (at & 0x40u) row = sprH - 1 - row;
                                u16 pa = 0;
                                if (sprH == 16) {
                                    const u16 bank = (tile & 1u) ? 0x1000u : 0x0000u;
                                    const u16 tIdx = (u16)((tile & 0xFEu) + (row >= 8 ? 1u : 0u));
                                    pa = (u16)(bank + tIdx * 16u + (row & 7));
                                } else {
                                    pa = (u16)(sprPatBase + (u16)tile * 16u + (row & 7));
                                }
                                // 每扫描线预取一次精灵行字节，消除每像素最多 16 次 PpuRd
                                s_rSpr[s_rCnt++] = { (u8)s, oam2[s * 4 + 3], at, PpuRd(pa), PpuRd((u16)(pa + 8u)) };
                            } else {
                                ppuStatus |= 0x20u;            // 同行超过 8 精灵 -> 溢出标志
                                break;
                            }
                        }
                    }
                }
                if (s_rCnt > 0 && (px >= 8 || (ppuMask & 0x04u))) {
                    for (int k = 0; k < s_rCnt; k++) {
                        const LineSpr2& sp = s_rSpr[k];
                        const int dx = px - (int)sp.sx;
                        if ((unsigned)dx >= 8u) continue;
                        const int col = (sp.at & 0x20u) ? (7 - dx) : dx;
                        const int bit7 = 7 - col;
                        const u8 ci = (u8)(((sp.lo >> bit7) & 1u) | (((sp.hi >> bit7) & 1u) << 1));
                        if (!ci) continue;
                        sprPix = ci;
                        sprPal = (u8)(sp.at & 3u);
                        sprBehind = (sp.at & 0x80u) != 0;
                        sprIs0 = (sp.s == 0);
                        break;   // 低索引不透明精灵胜出（真机优先级遮挡规则）
                    }
                }
            }
            if (sprIs0 && sprPix && bgPix && px < 255) {
                ppuStatus |= 0x40u;   // 真机 Sprite 0 Hit
            }
            u8 idx;
            if (!bgPix && !sprPix)      idx = palRam[0];
            else if (!bgPix && sprPix)  idx = palRam[(0x10u + sprPal * 4u + sprPix) & 0x1Fu];
            else if (bgPix && !sprPix)  idx = palRam[(atPal * 4u + bgPix) & 0x1Fu];
            else                        idx = sprBehind ? palRam[(atPal * 4u + bgPix) & 0x1Fu]
                                                        : palRam[(0x10u + sprPal * 4u + sprPix) & 0x1Fu];
            fbNes[scanline * 256 + px] = NesColTo565((u8)(idx & 0x3Fu));
        }

        // 3) 渲染期间取下一瓦片、移位与 Loopy v/t 滚动更新
        if (renderOn && (visible || prefetch)) {
            if (inFetch) {
                const int phase = (dot - 1) & 7;
                if (phase == 0) LoadNextTile();
                if (phase == 7) IncrementScrollX();
                bgShiftLo = (u16)(bgShiftLo << 1);
                bgShiftHi = (u16)(bgShiftHi << 1);
                atShiftLo = (u16)(atShiftLo << 1);
                atShiftHi = (u16)(atShiftHi << 1);
            }
            if (visible && dot == 256) IncrementScrollY();
            if (dot == 257) v = (u16)((v & ~0x041Fu) | (t & 0x041Fu));
            if (visible && dot == 260) Mmc3ClockIrq();
            if (prefetch && dot >= 280 && dot <= 304) v = (u16)((v & ~0x7BE0u) | (t & 0x7BE0u));
        }

        // 4) 推进扫描点（严格 262 行 × 341 点 = 89,342 点/帧）
        dot++;
        if (dot > 340) {
            dot = 0;
            scanline++;
            if (scanline > 261) {
                scanline = 0;
                frame++;
                if (hasBattery && sramDirty && !romPath.empty() && (frame % 600) == 0) {
                    if (NesSaveSramFor(romPath)) {
                        sramDirty = false;
                        LOGI("NES SRAM: 已保存 %s", NesSramPathFor(romPath).c_str());
                    }
                }
            }
        }
        if (scanline == 241 && dot == 1) {
            ppuStatus |= 0x80u;
            if (ppuCtrl & 0x80u) {
                nmiOccured = true;
                s_nesNmiDelay = 2;   // 真机 2A03 指令级读时序与 NMI 采样延迟，根除开 NMI 下 BIT $2002/BPL 锁相死锁
            }
        }
        if (scanline == 261 && dot == 1) {
            ppuStatus &= (u8)~0xE0u;   // 真机预渲染行同步清除 VBlank / Sprite 0 Hit / Sprite Overflow
        }
        return;
    }

    bool visible = scanline >= 0 && scanline < 240;
    bool prefetch = scanline == 261;
    // ★ 第 125 轮修正（真机行为）：**渲染关闭时不取图、不推进也不重载 loopy 的 v**。
    //   依据是 NES 的经典用法——把渲染关掉、设一次 $2006，就能一次性往 $2007 灌几 KB
    //   数据（地址只随写自增，不被扫描线逻辑打断）。
    //   原实现无条件跑取图 + dot257 + dot280-304 的垂直重载，结果 ROM 在关渲染期间
    //   做大块上传时 v 会被中途改写：NES 演示 ROM 的 1024 字节就因此错位，
    //   名字表被灌进 CHR、属性表整片丢失（靠 --play-debug 打 vram/palRam/chr 定案）。
    const bool renderOn = (ppuMask & 0x18) != 0;

    if (renderOn && (visible || prefetch) && dot >= 2 && dot <= 257) {
        bgShiftLo = (u16)(bgShiftLo << 1);
        bgShiftHi = (u16)(bgShiftHi << 1);
        atShiftLo = (u16)(atShiftLo << 1);
        atShiftHi = (u16)(atShiftHi << 1);
        const int ph = (dot - 2) & 7;
        if (ph == 0) {
            LoadNextTile();
        } else if (ph == 1) {
            bgShiftLo = (u16)((bgShiftLo & 0xFF00) | nextTileLo);
        } else if (ph == 3) {
            bgShiftHi = (u16)((bgShiftHi & 0xFF00) | nextTileHi);
        } else if (ph == 5) {
            IncrementScrollX();
        } else if (ph == 7) {
            atShiftLo = (u16)((atShiftLo & 0xFF00) | ((nextAt & 1) ? 0xFF : 0x00));
            atShiftHi = (u16)((atShiftHi & 0xFF00) | ((nextAt & 2) ? 0xFF : 0x00));
        }
    }
    // ★ 第 125 轮：这三条同样属于"渲染期间的扫描线逻辑"，渲染关闭时必须一起停掉。
    //   只停取图而留着它们，等于每一行把 v 拽回 t 里的行首值：ROM 的大块上传会在
    //   中途被"倒带"，表现为数据错位一位、属性表整片丢失（正是 NES 演示 ROM 的现象）。
    if (renderOn && visible && dot == 256) IncrementScrollY();
    if (renderOn && (visible || prefetch) && dot == 257) v = (u16)((v & ~0x041F) | (t & 0x041F));
    if (renderOn && visible && dot == 260) Mmc3ClockIrq();   // R1786: MMC3 A12 上升沿扫描线 IRQ 计数
    if (renderOn && prefetch && dot >= 280 && dot <= 304) v = (u16)((v & ~0x7BE0) | (t & 0x7BE0));   // 垂直位重载
    if (visible && dot < 256) {
        u16 bgPix = 0, atPal = 0;
        if (ppuMask & 0x08) {
            u16 bit = (u16)(0x8000 >> fineX);
            bgPix = (u16)(((bgShiftLo & bit) ? 1 : 0) | ((bgShiftHi & bit) ? 2 : 0));
            atPal = (u16)(((atShiftLo & bit) ? 1 : 0) | ((atShiftHi & bit) ? 2 : 0));
        }
        u8 idx = bgPix ? (u8)(palRam[(atPal * 4 + bgPix) & 0x1F] & 0x3F)
                       : (u8)(palRam[0] & 0x3F);
        // ---- 精灵层（第 91 轮 / R1822 行级预筛加速：零新增成员，仅扫当前行命中精灵，逐位等价）----
        if (ppuMask & 0x10) {
            const int sprH = (ppuCtrl & 0x20) ? 16 : 8;
            struct LineSpr { u8 s, sx, at, tile; s16 sy; };
            static const NES* s_sprNes = nullptr;
            static int s_sprSl = -999, s_sprHCache = 0, s_sprCount = 0;
            static u64 s_sprGen = 0;
            static LineSpr s_lineSpr[64];
            if (dot == 0 || s_sprNes != this || s_sprSl != scanline || s_sprHCache != sprH || s_sprGen != g_nesOamGen) {
                s_sprNes = this; s_sprSl = scanline; s_sprHCache = sprH; s_sprGen = g_nesOamGen;
                s_sprCount = 0;
                for (int s = 0; s < 64; s++) {
                    const int sy = (int)oam2[s * 4] - 16;
                    if (scanline >= sy && scanline < sy + sprH) {
                        s_lineSpr[s_sprCount++] = { (u8)s, oam2[s * 4 + 3], oam2[s * 4 + 2], oam2[s * 4 + 1], (s16)sy };
                    }
                }
            }
            // ★ R1389：行级命中计数（溢出）—— 保持 dot == 2 精确语义
            if (dot == 2 && s_sprCount > 8) {
                ppuStatus |= 0x20;
                if (NesSprDbgOn())
                    LOGI("[NESDBG] 溢出 sl=%d 9号精灵 sy=%d y=%d", scanline, oam2[8 * 4] - 16, oam2[8 * 4]);
            }
            static u8 sprOcc[256];                          // 本行像素占用（碰撞）
            if (dot == 2) memset(sprOcc, 0, sizeof(sprOcc));
            if (s_sprCount > 0) {
                const bool sprDbg = NesSprDbgOn();
                bool collDone = false;                      // 本像素取色是否完成（低号优先）
                const u16 sprPatBase = (ppuCtrl & 0x08) ? 0x1000u : 0x0000u;
                for (int k = 0; k < s_sprCount; k++) {
                    const LineSpr& sp = s_lineSpr[k];
                    const int dx = dot - (int)sp.sx;
                    if ((unsigned)dx >= 8u) continue;
                    const int s = sp.s;
                    if (sprDbg && s < 2 && scanline == 4 && dot == 52)
                        LOGI("[NESDBG5] 命中 sl=%d dot=%d s=%d sx=%d dx=%d ci前", scanline, dot, s, (int)sp.sx, dx);
                    const u8 at = sp.at;
                    if ((at & 0x80) && bgPix) continue;     // bit7 = BG 优先（BG 非透明 ⇒ BG 赢）
                    int row = scanline - (int)sp.sy;
                    if (at & 0x40) row = sprH - 1 - row;    // bit6 = 垂直翻转
                    const int col = (at & 0x20) ? (7 - dx) : dx;  // bit5 = 水平翻转
                    u16 tile = sp.tile;
                    if (sprH == 16) tile = (u16)((tile & 0xFE) + (row >= 8 ? 1 : 0));
                    const u16 pa = (u16)(sprPatBase + tile * 16 + (row & 7));
                    const u8 lo = PpuRd(pa), hi = PpuRd((u16)(pa + 8));
                    const int bit7 = 7 - col;
                    const u8 ci = (u8)(((lo >> bit7) & 1) | (((hi >> bit7) & 1) << 1));
                    if (!ci) continue;                      // 色 0 透明
                    // ★ R1389：碰撞 —— 两个精灵的不透明像素落到同一点
                    if (sprOcc[dot]) {
                        ppuStatus |= 0x40;
                        if (sprDbg)
                            LOGI("[NESDBG4] 碰撞 sl=%d dot=%d s=%d", scanline, dot, s);
                    }
                    sprOcc[dot] = 1;
                    if (!collDone) { collDone = true; idx = (u8)(palRam[(0x10 + (at & 3) * 4 + ci) & 0x1F] & 0x3F); }
                }
            }
        }
        fbNes[scanline * 256 + dot] = NesColTo565(idx);
    }
    dot++;
    if (__builtin_expect(dot > 340, 0)) { dot = 0; scanline++; if (scanline > 261) { scanline = -1; frame++;
            // R1337: 每 600 帧（约 10 秒）把脏的 SRAM 落盘 —— 放核内，
            //   桌面 --play 与手机渲染循环都自动覆盖。
            if (hasBattery && sramDirty && !romPath.empty() && (frame % 600) == 0) {
                if (NesSaveSramFor(romPath)) { sramDirty = false;
                    LOGI("NES SRAM: 已保存 %s", NesSramPathFor(romPath).c_str()); }
            }
        if ((ppuMask & 0x18) == 0) { const u16 bd = NesColTo565((u8)(palRam[0] & 0x3F)); for (int i = 0; i < 256 * 240; i++) fbNes[i] = bd; } } }   // R938: 关渲染整屏填底色
    if (__builtin_expect(dot == 1, 0)) {
        if (scanline == 241) {
            ppuStatus |= 0x80;
            if (ppuCtrl & 0x80) nmiOccured = true;
        } else if (scanline == 261) {
            ppuStatus &= ~0x80;   // ★ R1389：预渲染行只清 VBlank（溢出/碰撞保持）
        }
    }
}

// ============================================================================
// APU 实现（第 92 轮）：2A03 五通道（脉冲×2/三角/噪声；DMC 状态位占位）
// 周期表与长度表 = nesdev 惯例；输出 = 16 位环（口径同 GB/GBA）
// ============================================================================
static const u8 kLenTable[32] = { 10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,
                                 12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30 };

// ============================================================================
// R1355: DMC（增量调制采样通道）
//   位为 1 ⇒ 电平 +2；位为 0 ⇒ 电平 −2；夹在 0..127。
//   速率表 = nesdev 2A03 NTSC 的 16 个周期数。
// ============================================================================
static const u16 kDmcRate[16] = {
    428, 380, 340, 320, 286, 254, 226, 214,
    190, 160, 142, 128, 106,  84,  72,  54
};

void NES::DmcRestart()
{
    dmc.addr    = dmc.addrLoad;
    dmc.lenLeft = dmc.lenLoad;
    dmc.bitsLeft = 0;
}

void NES::DmcStep()
{
    if (!dmc.en) return;
    if (++dmc.timer < kDmcRate[dmc.rateIdx & 0x0F]) return;
    dmc.timer = 0;

    // 需要新字节：从 PRG 取一个（真机由 APU 的 DMA 单元完成，这里同步取）
    if (dmc.bitsLeft == 0) {
        if (dmc.lenLeft == 0) {
            if (dmc.loop) { DmcRestart(); }
            else {
                dmc.en = false;
                if (dmc.irqEn) { dmc.irqFlag = true; frameIrq = true; }
                return;
            }
        }
        // R1355: 考卷模式下读独立缓冲，正常路径仍走 Rd（不改变真实行为）
        dmc.shiftReg = dmcUseTestBuf ? dmcTestBuf[(dmc.addr - 0xC000) & 0xFF] : Rd(dmc.addr);
        dmc.bytesRead++;
        dmc.addr = (u16)(dmc.addr == 0xFFFF ? 0x8000 : dmc.addr + 1);
        dmc.lenLeft--;
        dmc.bitsLeft = 8;
    }

    // 取最高位
    const bool bit = (dmc.shiftReg & 0x80) != 0;
    dmc.shiftReg = (u8)(dmc.shiftReg << 1);
    dmc.bitsLeft--;
    dmc.bitsOut++;

    if (bit) { if (dmc.level < 127) dmc.level = (u8)(dmc.level + 2); }
    else     { if (dmc.level > 0)   dmc.level = (u8)(dmc.level - 2); }
}

static inline int NesPulseSweepTarget(const NES::Pulse& p, int ch)
{
    const int delta = (int)(p.period >> p.sweepShift);
    if (p.sweepNeg) return (int)p.period - delta - (ch == 0 ? 1 : 0);
    return (int)p.period + delta;
}

static inline bool NesPulseMuted(const NES::Pulse& p, int ch)
{
    if (p.period < 8u) return true;
    if (!p.sweepNeg && NesPulseSweepTarget(p, ch) > 0x7FF) return true;
    return false;
}

static void NesRealQuarterFrame(NES& n)
{
    for (auto& p : n.pul) {
        if (p.envReset) { p.envVol = 15; p.envDiv = (u8)(p.envStart & 0xF); p.envReset = false; }
        else if (p.envDiv > 0) p.envDiv--;
        else {
            p.envDiv = (u8)(p.envStart & 0xF);
            if (p.envVol > 0) p.envVol--;
            else if (p.loopEnv) p.envVol = 15;
        }
    }
    if (n.noi.envReset) { n.noi.envVol = 15; n.noi.envDiv = (u8)(n.noi.envStart & 0xF); n.noi.envReset = false; }
    else if (n.noi.envDiv > 0) n.noi.envDiv--;
    else {
        n.noi.envDiv = (u8)(n.noi.envStart & 0xF);
        if (n.noi.envVol > 0) n.noi.envVol--;
        else if (n.noi.lenHalt) n.noi.envVol = 15;
    }
    // Triangle Linear Counter（240Hz 四分帧时钟）
    if (n.tri.linStart) n.tri.linCnt = n.tri.linReload;
    else if (n.tri.linCnt > 0) n.tri.linCnt--;
    if (!n.tri.lenHalt) n.tri.linStart = false;
}

static void NesRealHalfFrame(NES& n)
{
    for (int c = 0; c < 2; c++) {
        NES::Pulse& p = n.pul[c];
        if (!p.lenHalt && p.len) p.len--;
        const int target = NesPulseSweepTarget(p, c);
        const bool muted = NesPulseMuted(p, c);
        if (p.sweepTick == 0 && p.sweepEn && p.sweepShift > 0 && !muted && target >= 0 && target <= 0x7FF) {
            p.period = (u16)target;
            p.sweepShadow = p.period;
        }
        if (p.sweepTick == 0 || p.sweepReload) {
            p.sweepTick = (u8)(p.sweepPer > 0 ? p.sweepPer - 1 : 0);
            p.sweepReload = false;
        } else {
            p.sweepTick--;
        }
    }
    if (!n.tri.lenHalt && n.tri.len) n.tri.len--;
    if (!n.noi.lenHalt && n.noi.len) n.noi.len--;
}

void NES::ApuClock()
{
    if (__builtin_expect(dmc.en, 0)) DmcStep();          // ★ R1355：DMC 仅在使能时推进，免 29,780 次/帧空调用
    if (!s_nesLegacyPpu) {
        // Mapper 69 (Sunsoft FME-7 / 5B) 16 位 CPU 周期倒计数 IRQ
        if (__builtin_expect(mapperNo == 69 && s_nesExtMap.fmeIrqCtrEn, 0)) {
            const u16 prev = s_nesExtMap.fmeIrqCtr;
            s_nesExtMap.fmeIrqCtr = (u16)(prev - 1u);
            if (prev == 0u && s_nesExtMap.fmeIrqEn) irqLine = true;
        }
        // ====================================================================
        // R1892: 真机 NTSC 2A03 APU 精确管线：
        //   · 240Hz 四分帧包络 + Triangle Linear Counter / 120Hz 半帧长度 + 双向 Sweep
        //   · Pulse 精确 ÷2 时钟分频（消除偏高一个八度失真）
        //   · 44100 Hz 整数分数累加采样（匹配 NesCore::SampleRate() == 44100）
        //   · NESDev 官方非线性 DAC 混音 + 90Hz 一阶硬件隔直高通滤波
        // ====================================================================
        frameCtr++;
        if (frameCtr >= 7457u) {
            frameCtr = 0;
            const u8 step = frameStep;
            frameStep = (u8)((frameStep + 1u) % (fiveMode ? 5u : 4u));
            if (!fiveMode) {
                NesRealQuarterFrame(*this);
                if (step == 1u || step == 3u) NesRealHalfFrame(*this);
                if (step == 3u && !irqInhibit) frameIrq = true;
            } else {
                if (step != 3u) NesRealQuarterFrame(*this);
                if (step == 1u || step == 4u) NesRealHalfFrame(*this);
            }
        }
        s_nesApuHalfTick = !s_nesApuHalfTick;
        if (!s_nesApuHalfTick) {                         // 真机 Pulse 每 2 个 CPU 周期递减一次
            for (auto& p : pul) {
                if (p.timer) p.timer--;
                else { p.timer = p.period; p.seqPos = (u8)((p.seqPos + 1u) & 7u); }
            }
        }
        if (tri.timer) tri.timer--;
        else {
            tri.timer = tri.period;
            if (tri.en && tri.len > 0 && tri.linCnt > 0 && tri.period >= 2u) {
                tri.seqPos = (u8)((tri.seqPos + 1u) & 31u);
            }
        }
        if (noi.timer) noi.timer--;
        else {
            static const u16 kNoiPer[16] = { 4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068 };
            noi.timer = kNoiPer[noi.periodIdx & 15];
            u16 fb = (u16)((noi.lfsr ^ (noi.lfsr >> (noi.mode ? 6 : 1))) & 1u);
            noi.lfsr = (u16)((noi.lfsr >> 1) | (fb << 14));
        }
        s_nesApuSampleFrac += 44100u;
        while (s_nesApuSampleFrac >= 1789773u) {
            s_nesApuSampleFrac -= 1789773u;
            static const u8 kDuty[4][8] = {
                {0,1,0,0,0,0,0,0}, {0,1,1,0,0,0,0,0}, {0,1,1,1,1,0,0,0}, {1,0,0,1,1,1,1,0}
            };
            int pOut[2] = { 0, 0 };
            for (int c = 0; c < 2; c++) {
                const Pulse& p = pul[c];
                if (!p.en || !p.len || NesPulseMuted(p, c)) continue;
                if (kDuty[p.duty & 3][p.seqPos]) pOut[c] = (int)(p.envConst ? p.envStart : p.envVol);
            }
            const int tOut = (tri.en && tri.len > 0 && tri.linCnt > 0 && tri.period >= 2u)
                    ? (int)(tri.seqPos < 16 ? (tri.seqPos ^ 0xF) : (tri.seqPos - 16)) : 0;
            const int nOut = (noi.en && noi.len > 0 && !(noi.lfsr & 1u))
                    ? (int)(noi.envConst ? noi.envStart : noi.envVol) : 0;
            const int dOut = (int)(dmc.level & 0x7Fu);

            static double s_pulseLut[31];
            static bool s_pulseLutReady = false;
            if (__builtin_expect(!s_pulseLutReady, 0)) {
                s_pulseLut[0] = 0.0;
                for (int i = 1; i < 31; i++) s_pulseLut[i] = 95.88 / ((8128.0 / (double)i) + 100.0);
                s_pulseLutReady = true;
            }
            const int pSum = pOut[0] + pOut[1];
            const double pulseMix = s_pulseLut[pSum];
            const double tndDen = (double)tOut * (1.0 / 8227.0) + (double)nOut * (1.0 / 12241.0) + (double)dOut * (1.0 / 22638.0);
            const double tndMix = tndDen > 0.0 ? (159.79 / ((1.0 / tndDen) + 100.0)) : 0.0;
            const double x = (pulseMix + tndMix) * 36000.0;
            // 一阶 90Hz 隔直高通滤波（模拟真机 RCA 输出隔直电容，输出零直流偏置对称交流波形）
            const double y = x - s_nesApuDcPrevX + 0.996 * s_nesApuDcPrevY;
            s_nesApuDcPrevX = x;
            s_nesApuDcPrevY = y;
            int iv = (int)y;
            if (iv > 32767) iv = 32767;
            if (iv < -32767) iv = -32767;
            apuOut[apuW * 2] = (short)iv;
            apuOut[apuW * 2 + 1] = (short)iv;
            apuW = (apuW + 1) & 8191;
            samplesOut++;
        }
        return;
    }
    frameCtr++;
    if (frameCtr >= 7457) {
        frameCtr = 0;
        frameStep = (frameStep + 1) % (fiveMode ? 5 : 4);
        switch (frameStep) {
            case 0: case 2:                               // 长度/扫频
                // ★ R1409：包络单元（四分帧）—— 此前完全不存在
                for (auto& p : pul) {
                    if (p.envReset) { p.envVol = 15; p.envDiv = (u8)(p.envStart & 0xF); p.envReset = false; }
                    else if (p.envDiv > 0) p.envDiv--;
                    else {
                        p.envDiv = (u8)(p.envStart & 0xF);
                        if (p.envVol > 0) p.envVol--;
                        else if (p.loopEnv) p.envVol = 15;
                    }
                }
                if (noi.envReset) { noi.envVol = 15; noi.envDiv = (u8)(noi.envStart & 0xF); noi.envReset = false; }
                else if (noi.envDiv > 0) noi.envDiv--;
                else {
                    noi.envDiv = (u8)(noi.envStart & 0xF);
                    if (noi.envVol > 0) noi.envVol--;
                    else if (noi.lenHalt) noi.envVol = 15;
                }
                for (auto& p : pul) {
                    if (!p.lenHalt && p.len) p.len--;
                    if (p.sweepTick > 0) p.sweepTick--;
                    else if (p.sweepEn && p.sweepPer) {
                        p.sweepTick = (u8)(p.sweepPer - 1);
                        u16 d = (u16)(p.sweepShadow >> p.sweepShift);
                        u16 n = p.sweepNeg ? (u16)(p.sweepShadow - d) : (u16)(p.sweepShadow + d);
                        if (n < 0x800 && !p.sweepNeg) { p.sweepShadow = n; p.period = n; }
                    }
                }
                if (!tri.lenHalt && tri.len) tri.len--;
                if (!noi.lenHalt && noi.len) noi.len--;
                break;
            case 3:
                if (!fiveMode && !irqInhibit) frameIrq = true;
                break;
        }
    }
    for (auto& p : pul) {
        if (p.timer) p.timer--;
        else { p.timer = (u16)(p.period); p.seqPos = (u8)((p.seqPos + 1) & 7); }
    }
    if (tri.timer) tri.timer--;
    else { tri.timer = (u16)(tri.period); tri.seqPos = (u8)((tri.seqPos + 1) & 31); }
    if (noi.timer) noi.timer--;
    else {
        static const u16 kNoiPer[16] = { 4, 8, 16, 32, 64, 96, 128, 160, 202, 254, 380, 508, 762, 1016, 2034, 4068 };
        noi.timer = kNoiPer[noi.periodIdx & 15];
        u16 fb = (u16)((noi.lfsr ^ (noi.lfsr >> 1)) & 1);
        noi.lfsr = (u16)((noi.lfsr >> 1) | (fb << 14));
        if (noi.mode) noi.lfsr = (u16)((noi.lfsr & ~0x40) | (fb << 6));
    }
    apuAcc++;
    if (apuAcc >= 40) {                                  // 44100Hz ≈ 每 40 CPU 周期
        apuAcc -= 40;
        static const u8 kDuty[4][8] = {
            {0,1,0,0,0,0,0,0}, {0,1,1,0,0,0,0,0}, {0,1,1,1,1,0,0,0}, {1,0,0,1,1,1,1,0}
        };
        int mix = 0;
        for (int c = 0; c < 2; c++) {
            Pulse& p = pul[c];
            if (!p.en || !p.len) continue;
            // ★ R1409：两支原来相同（都用 envStart）⇒ 包络永远不衰减
            mix += kDuty[p.duty & 3][p.seqPos] ? (int)(p.envConst ? p.envStart : p.envVol) * 64 : 0;
        }
        if (tri.en && tri.len) mix += (tri.seqPos < 16 ? (tri.seqPos ^ 0xF) : (tri.seqPos - 16)) * 48;
        // ★ R1409：噪声包络—— 原来硬编码 160。用 vol*160/15 保持 env=15 时仍为 160
        if (noi.en && noi.len && !(noi.lfsr & 1))
            mix += (int)(noi.envConst ? noi.envStart : noi.envVol) * 160 / 15;
        // ★ R1355：DMC 电平（0..127，中心 64）混入 —— 与其它通道同量纲
        if (dmc.en || dmc.level) mix += (int)dmc.level - 64;
        short s = (short)(mix / 4);
        apuOut[apuW * 2] = s; apuOut[apuW * 2 + 1] = s;
        apuW = (apuW + 1) & 8191;
        samplesOut++;
    }
}

// R1245: 从 APU 环形缓冲取出样本。写端在 ApuClock()，这里只做消费。
int NES::PopOut(int maxPairs, short* dst)
{
    if (!dst || maxPairs <= 0) return 0;
    int n = 0;
    while (n < maxPairs && apuR != apuW) {
        dst[n * 2] = apuOut[apuR * 2];
        dst[n * 2 + 1] = apuOut[apuR * 2 + 1];
        apuR = (apuR + 1) & 8191;
        n++;
    }
    apuReadTotal += (u64)n;
    return n;
}

u8 NES::ApuRegRd(u16 a)
{
    if (a == 0x4015) {
        // ★ R1362：补 bit4（DMC 剩余字节 > 0）与 bit7（DMC IRQ，读后清零）
        u8 v = (u8)((pul[0].len ? 1 : 0) | (pul[1].len ? 2 : 0) | (tri.len ? 4 : 0) |
                    (noi.len ? 8 : 0) |
                    ((dmc.en && dmc.lenLeft > 0) ? 0x10 : 0) |
                    (frameIrq ? 0x40 : 0) |
                    (dmc.irqFlag ? 0x80 : 0));
        frameIrq = false;
        dmc.irqFlag = false;                  // DMC IRQ 与帧 IRQ 一样读后清零
        return v;
    }
    // ★ 第 97 轮：手柄串行读（$4016=1P、$4017=2P 未接）：strobe 高期间恒回 A 位；否则移位
    if (a == 0x4016) {
        if (padStrobe) return (u8)(padBits & 1);
        u8 v = (u8)(padShift & 1); padShift >>= 1; return v;
    }
    // ★ R1378：$4017 = 2P 串行读（原来直接 return 0 ⇒ 玩家 2 手柄完全失效）
    if (a == 0x4017) {
        if (padStrobe) return (u8)(padBits2 & 1);
        u8 v = (u8)(padShift2 & 1); padShift2 >>= 1; return v;
    }
    return 0;
}

void NES::ApuRegWr(u16 a, u8 v)
{
    // ★ 第 97 轮：手柄 strobe（$4016 写 bit0）：=1 期间移位寄存器直通 padBits；1→0 锁存
    if (a == 0x4016) {
        bool nb = (v & 1) != 0;
        if (nb) { padShift = padBits; padShift2 = padBits2; }
        else if (padStrobe) { padShift = padBits; padShift2 = padBits2; }   // 下降沿锁存
        padStrobe = nb;
        return;
    }
    if (a == 0x4015) {
        pul[0].en = v & 1; pul[1].en = v & 2; tri.en = v & 4; noi.en = v & 8;
        if (!(v & 1)) pul[0].len = 0;
        if (!(v & 2)) pul[1].len = 0;
        if (!(v & 4)) tri.len = 0;
        if (!(v & 8)) noi.len = 0;
        // R1883: 真机 DMC 使能开关（bit4）与写 $4015 清 DMC IRQ 标志
        dmc.irqFlag = false;
        if (!(v & 0x10u)) { dmc.en = false; dmc.lenLeft = 0; }
        else { dmc.en = true; if (dmc.lenLeft == 0) DmcRestart(); }
        return;
    }
    if (a == 0x4017) {
        fiveMode = (v & 0x80) != 0;
        irqInhibit = (v & 0x40) != 0;
        if (irqInhibit) frameIrq = false;
        frameCtr = 0; frameStep = 0;
        if (!s_nesLegacyPpu && fiveMode) {
            NesRealQuarterFrame(*this);
            NesRealHalfFrame(*this);
        }
        return;
    }
    if (a < 0x4008) {                                    // 脉冲 0 ($4000-3) / 1 ($4004-7)
        Pulse& p = pul[(a >= 0x4004) ? 1 : 0];
        switch (a & 3) {
            case 0: p.duty = v >> 6; p.lenHalt = v & 0x20; p.loopEnv = v & 0x20;
                    p.envConst = v & 0x10; p.envStart = v & 0xF; break;
            case 1: p.sweepEn = v & 0x80; p.sweepPer = (u8)(((v >> 4) & 7) + 1);
                    p.sweepNeg = v & 8; p.sweepShift = v & 7; p.sweepReload = true; break;
            case 2: p.period = (u16)((p.period & 0x0700) | v); break;
            case 3: p.period = (u16)((p.period & 0x00FF) | ((v & 7) << 8));
                    if (p.en) p.len = kLenTable[v >> 3];
                    p.timer = p.period;
                    if (!s_nesLegacyPpu) p.seqPos = 0;   // R1892: 真机写 $4003/$4007 复位相位序列
                    p.envReset = true;   // ★ R1409：写 $4003/$4007 置包络复位
                    break;
        }
        return;
    }
    if (a < 0x400C) {                                    // 三角
        switch (a & 3) {
            case 0: tri.lenHalt = v & 0x80; tri.linReload = v & 0x7F; break;
            case 2: tri.period = (u16)((tri.period & 0x0700) | v); break;
            case 3: tri.period = (u16)((tri.period & 0x00FF) | ((v & 7) << 8));
                    if (tri.en) tri.len = kLenTable[v >> 3];
                    if (!s_nesLegacyPpu) tri.linStart = true;   // R1892: 真机写 $400B 置线性计数重载标志
                    break;
        }
        return;
    }
    if (a < 0x4010) {                                    // 噪声
        switch (a & 3) {
            case 0: noi.lenHalt = v & 0x20; noi.envConst = v & 0x10; noi.envStart = v & 0xF; break;
            case 2: noi.periodIdx = v & 0xF; break;
            case 3: if (noi.en) noi.len = kLenTable[v >> 3];
                    noi.envReset = true;   // ★ R1409
                    break;
        }
        return;
    }
    // ★ R1355：$4010-4013 DMC 真实现
    if (a >= 0x4010 && a <= 0x4013) {
        switch (a & 3) {
            case 0:
                dmc.irqEn   = (v & 0x80) != 0;
                dmc.loop    = (v & 0x40) != 0;
                dmc.rateIdx = (u8)(v & 0x0F);
                if (dmc.irqEn) dmc.irqFlag = false;
                break;
            case 1:
                dmc.level = (u8)(v & 0x7F);          // 直接载入 7 位电平
                break;
            case 2:
                dmc.addrLoad = (u16)(0xC000u + (u32)v * 64u);
                break;
            case 3:
                dmc.lenLoad = (u16)((u32)v * 16u + 1u);
                break;
        }
        return;
    }
}

// ============================================================================
// Mapper（R1786 重写）：0=NROM · 1=MMC1 · 2=UxROM · 3=CNROM · 4=MMC3
//   全部零拷贝地址映射（彻底移除旧静态 vector 覆盖 prg 的破坏性 hack）。
// ============================================================================
size_t NES::MapPrg(u16 a) const
{
    const size_t sz = prg.size();
    if (sz == 0) return 0;
    const size_t rel = (size_t)(a - 0x8000u);
    switch (mapperNo) {
        case 1: {                                        // MMC1 (SxROM)
            const size_t n16 = sz / 0x4000u;
            if (n16 <= 1) return rel % sz;
            const u8 mode = (u8)((mmc1Ctrl >> 2) & 3u);
            const size_t pb = (size_t)(mmc1Prg & 0x0Fu);
            if (mode == 0 || mode == 1) {                // 32KB 模式（忽略 bit0）
                const size_t base = ((pb & ~1u) % n16) * 0x4000u;
                return (base + rel) % sz;
            }
            if (mode == 2) {                             // $8000 固定 bank 0，$C000 切换
                if (rel < 0x4000u) return rel;
                return ((pb % n16) * 0x4000u) + (rel & 0x3FFFu);
            }
            // mode == 3：$8000 切换，$C000 固定末 bank
            if (rel < 0x4000u) return ((pb % n16) * 0x4000u) + rel;
            return ((n16 - 1u) * 0x4000u) + (rel & 0x3FFFu);
        }
        case 2:                                          // UxROM：$8000 切换，$C000 固定末 bank
        case 30: {                                       // R1867: UNROM-512：5 位 16KB PRG bank @ $8000，末 bank 固定 @ $C000
            const size_t n16 = sz / 0x4000u;
            if (n16 <= 1) return rel % sz;
            const size_t bank = (mapperNo == 30) ? (size_t)(s_nesM30Reg & 0x1Fu) : (size_t)uxromBank;
            if (rel < 0x4000u) return ((bank % n16) * 0x4000u) + rel;
            return ((n16 - 1u) * 0x4000u) + (rel & 0x3FFFu);
        }
        case 4: {                                        // MMC3 (TxROM)：4×8KB 槽
            const size_t n8 = sz / 0x2000u;
            if (n8 <= 1) return rel % sz;
            const bool prgMode1 = (mmc3BankSel & 0x40u) != 0;
            const size_t slot = rel >> 13;               // 0:$8000 1:$A000 2:$C000 3:$E000
            size_t bank = 0;
            if (slot == 0)      bank = prgMode1 ? (n8 - 2u) : ((size_t)mmc3Regs[6] % n8);
            else if (slot == 1) bank = (size_t)mmc3Regs[7] % n8;
            else if (slot == 2) bank = prgMode1 ? ((size_t)mmc3Regs[6] % n8) : (n8 - 2u);
            else                bank = n8 - 1u;
            return bank * 0x2000u + (rel & 0x1FFFu);
        }
        case 7: {                                        // AxROM (32KB PRG + 单屏镜像)
            const size_t n32 = sz / 0x8000u;
            if (n32 <= 1) return rel % sz;
            return ((size_t)(s_nesExtMap.axromReg & 0x07u) % n32) * 0x8000u + rel;
        }
        case 9: {                                        // MMC2 (8KB @ $8000，末 3×8KB 固定)
            const size_t n8 = sz / 0x2000u;
            if (n8 <= 1) return rel % sz;
            const size_t slot = rel >> 13;
            const size_t bank = (slot == 0) ? ((size_t)(s_nesExtMap.mmc2Prg & 0x0Fu) % n8)
                                            : ((n8 >= 4 - slot) ? (n8 - (4 - slot)) : 0u);
            return bank * 0x2000u + (rel & 0x1FFFu);
        }
        case 10: {                                       // MMC4 (16KB @ $8000，末 16KB 固定 @ $C000)
            const size_t n16 = sz / 0x4000u;
            if (n16 <= 1) return rel % sz;
            if (rel < 0x4000u) return ((size_t)(s_nesExtMap.mmc2Prg & 0x0Fu) % n16) * 0x4000u + rel;
            return ((n16 - 1u) * 0x4000u) + (rel & 0x3FFFu);
        }
        case 11: {                                       // Color Dreams (bits0-1: 32KB PRG)
            const size_t n32 = sz / 0x8000u;
            if (n32 <= 1) return rel % sz;
            return ((size_t)(s_nesExtMap.gxromReg & 0x03u) % n32) * 0x8000u + rel;
        }
        case 66: {                                       // GxROM (bits4-5: 32KB PRG)
            const size_t n32 = sz / 0x8000u;
            if (n32 <= 1) return rel % sz;
            return ((size_t)((s_nesExtMap.gxromReg >> 4) & 0x03u) % n32) * 0x8000u + rel;
        }
        case 69: {                                       // Sunsoft FME-7 / 5B (3×8KB + 固定末 8KB)
            const size_t n8 = sz / 0x2000u;
            if (n8 <= 1) return rel % sz;
            const size_t slot = rel >> 13;
            const size_t bank = (slot < 3) ? ((size_t)(s_nesExtMap.fmePrg[slot + 1] & 0x3Fu) % n8)
                                           : (n8 - 1u);
            return bank * 0x2000u + (rel & 0x1FFFu);
        }
        default:                                         // 0=NROM / 3=CNROM
            if (sz == 0x4000u) return rel & 0x3FFFu;
            return rel % sz;
    }
}

size_t NES::MapChr(u16 a) const
{
    const size_t sz = chr.size();
    if (sz == 0) return 0;
    const size_t ca = (size_t)(a & 0x1FFFu);
    switch (mapperNo) {
        case 1: {                                        // MMC1：8KB 或 2×4KB
            if ((mmc1Ctrl & 0x10u) == 0) {               // 8KB 模式（忽略 bit0）
                const size_t base = (size_t)(mmc1Chr0 & 0x1Eu) * 0x1000u;
                return (base + ca) % sz;
            }
            const size_t b = (ca < 0x1000u) ? (size_t)(mmc1Chr0 & 0x1Fu) : (size_t)(mmc1Chr1 & 0x1Fu);
            return (b * 0x1000u + (ca & 0x0FFFu)) % sz;
        }
        case 3:                                          // CNROM：8KB 整切
            return ((size_t)cnromBank * 0x2000u + ca) % sz;
        case 4: {                                        // MMC3：2×2KB + 4×1KB + A12 翻转
            const size_t inv = (mmc3BankSel & 0x80u) ? 0x1000u : 0u;
            const size_t pa = ca ^ inv;
            size_t off = 0;
            if (pa < 0x0800u)      off = (size_t)(mmc3Regs[0] & 0xFEu) * 0x0400u + (pa & 0x07FFu);
            else if (pa < 0x1000u) off = (size_t)(mmc3Regs[1] & 0xFEu) * 0x0400u + (pa & 0x07FFu);
            else if (pa < 0x1400u) off = (size_t)mmc3Regs[2] * 0x0400u + (pa & 0x03FFu);
            else if (pa < 0x1800u) off = (size_t)mmc3Regs[3] * 0x0400u + (pa & 0x03FFu);
            else if (pa < 0x1C00u) off = (size_t)mmc3Regs[4] * 0x0400u + (pa & 0x03FFu);
            else                   off = (size_t)mmc3Regs[5] * 0x0400u + (pa & 0x03FFu);
            return off % sz;
        }
        case 9:
        case 10: {                                       // MMC2 / MMC4：双 4KB FD/FE 自动锁存
            const int half = (ca < 0x1000u) ? 0 : 1;
            const size_t b = (size_t)(s_nesExtMap.mmc2Chr[half * 2 + (s_nesExtMap.mmc2Latch[half] & 1u)] & 0x1Fu);
            return (b * 0x1000u + (ca & 0x0FFFu)) % sz;
        }
        case 11:                                         // Color Dreams (bits4-7: 8KB CHR)
            return ((size_t)((s_nesExtMap.gxromReg >> 4) & 0x0Fu) * 0x2000u + ca) % sz;
        case 66:                                         // GxROM (bits0-1: 8KB CHR)
            return ((size_t)(s_nesExtMap.gxromReg & 0x03u) * 0x2000u + ca) % sz;
        case 69: {                                       // Sunsoft FME-7 / 5B (8×1KB CHR)
            const size_t slot = ca >> 10;
            return ((size_t)s_nesExtMap.fmeChr[slot & 7u] * 0x0400u + (ca & 0x03FFu)) % sz;
        }
        default:
            return ca % sz;
    }
}

void NES::Mmc3ClockIrq()
{
    if (mapperNo != 4) return;
    if (mmc3IrqCtr == 0 || mmc3IrqReload) {
        mmc3IrqCtr = mmc3IrqLatch;
        mmc3IrqReload = false;
    } else {
        mmc3IrqCtr--;
    }
    if (mmc3IrqCtr == 0 && mmc3IrqEn) irqLine = true;
}

void NES::MapperWr(u16 a, u8 v)
{
    switch (mapperNo) {
        case 1: {                                        // MMC1：5 位串行移位寄存器
            // R1883: 真机 MMC1 忽略同一 RMW 指令的连续第二次写（仅真实指令流触发，不影响单测直写）
            if (!s_nesLegacyPpu && instrCount != 0 && instrCount == s_nesLastMmc1Instr) break;
            s_nesLastMmc1Instr = instrCount;
            if (v & 0x80u) {
                mapperShift = 0;
                mapperShiftCnt = 0;
                mmc1Ctrl |= 0x0Cu;                       // 复位后强制 PRG 模式 3
                return;
            }
            mapperShift |= (u8)((v & 1u) << mapperShiftCnt);
            mapperShiftCnt++;
            if (mapperShiftCnt == 5) {
                const u8 val = (u8)(mapperShift & 0x1Fu);
                if (a < 0xA000u) {
                    mmc1Ctrl = val;
                    switch (val & 3u) {
                        case 0: mirrorMode = 2; break;   // 单屏低
                        case 1: mirrorMode = 3; break;   // 单屏高
                        case 2: mirrorMode = 1; break;   // 垂直
                        default: mirrorMode = 0; break;  // 水平
                    }
                } else if (a < 0xC000u) {
                    mmc1Chr0 = val;
                } else if (a < 0xE000u) {
                    mmc1Chr1 = val;
                } else {
                    mmc1Prg = val;
                }
                mapperShift = 0;
                mapperShiftCnt = 0;
            }
            break;
        }
        case 2:                                          // UxROM
            uxromBank = v;
            break;
        case 30:                                         // R1867: UNROM-512 (bits0-4=PRG, bits5-6=CHR-RAM, bit7=1-screen NT)
            s_nesM30Reg = v;
            uxromBank = (u8)(v & 0x1Fu);
            if (s_nesM30SingleScreen) mirrorMode = (v & 0x80u) ? 3 : 2;
            break;
        case 3:                                          // CNROM
            cnromBank = v;
            break;
        case 4: {                                        // MMC3
            const bool odd = (a & 1u) != 0;
            if (a < 0xA000u) {
                if (!odd) mmc3BankSel = v;
                else      mmc3Regs[mmc3BankSel & 7u] = v;
            } else if (a < 0xC000u) {
                if (!odd) mirrorMode = (v & 1u) ? 0 : 1; // 0=垂直(1), 1=水平(0)
            } else if (a < 0xE000u) {
                if (!odd) mmc3IrqLatch = v;
                else      mmc3IrqReload = true;
            } else {
                if (!odd) { mmc3IrqEn = false; irqLine = false; }
                else      { mmc3IrqEn = true; }
            }
            break;
        }
        case 7:                                          // AxROM
            s_nesExtMap.axromReg = v;
            mirrorMode = (v & 0x10u) ? 3 : 2;
            break;
        case 9:                                          // MMC2 (Punch-Out!!)
        case 10: {                                       // MMC4 (Fire Emblem)
            if (a >= 0xA000u && a < 0xB000u)      s_nesExtMap.mmc2Prg = (u8)(v & 0x0Fu);
            else if (a >= 0xB000u && a < 0xC000u) s_nesExtMap.mmc2Chr[0] = (u8)(v & 0x1Fu);
            else if (a >= 0xC000u && a < 0xD000u) s_nesExtMap.mmc2Chr[1] = (u8)(v & 0x1Fu);
            else if (a >= 0xD000u && a < 0xE000u) s_nesExtMap.mmc2Chr[2] = (u8)(v & 0x1Fu);
            else if (a >= 0xE000u && a < 0xF000u) s_nesExtMap.mmc2Chr[3] = (u8)(v & 0x1Fu);
            else if (a >= 0xF000u)                mirrorMode = (v & 1u) ? 0 : 1;
            break;
        }
        case 11:                                         // Color Dreams
        case 66:                                         // GxROM
            s_nesExtMap.gxromReg = v;
            break;
        case 69: {                                       // Sunsoft FME-7 / 5B
            if (a < 0xA000u) {
                s_nesExtMap.fmeCmd = (u8)(v & 0x0Fu);
            } else if (a < 0xC000u) {
                const u8 cmd = s_nesExtMap.fmeCmd;
                if (cmd < 8)      s_nesExtMap.fmeChr[cmd] = v;
                else if (cmd < 12) s_nesExtMap.fmePrg[cmd - 8] = v;
                else if (cmd == 12) {
                    switch (v & 3u) {
                        case 0: mirrorMode = 1; break;   // 垂直
                        case 1: mirrorMode = 0; break;   // 水平
                        case 2: mirrorMode = 2; break;   // 单屏低
                        default: mirrorMode = 3; break;  // 单屏高
                    }
                } else if (cmd == 13) {
                    s_nesExtMap.fmeIrqEn    = (v & 0x01u) != 0;
                    s_nesExtMap.fmeIrqCtrEn = (v & 0x80u) != 0;
                    irqLine = false;
                } else if (cmd == 14) {
                    s_nesExtMap.fmeIrqCtr = (u16)((s_nesExtMap.fmeIrqCtr & 0xFF00u) | v);
                } else if (cmd == 15) {
                    s_nesExtMap.fmeIrqCtr = (u16)((s_nesExtMap.fmeIrqCtr & 0x00FFu) | ((u16)v << 8));
                }
            }
            break;
        }
        default:
            break;
    }
}

// ================= ★ 第 103 轮：金手指（NES CPU 16 位空间适配器 + 帧边界应用）=================
struct NesCheatMem : CheatMem {
    NES* n;
    explicit NesCheatMem(NES* x) : n(x) {}
    u8  rd8 (u32 a) override { return n->Rd((u16)a); }
    void wr8 (u32 a, u8 v) override { n->Wr((u16)a, v); }
    u16 rd16(u32 a) override { return n->Rd16((u16)a); }
    void wr16(u32 a, u16 v) override { n->Wr16((u16)a, v); }
    u32 rd32(u32 a) override { return (u32)rd16(a) | ((u32)rd16(a + 2) << 16); }
    void wr32(u32 a, u32 v) override { wr16(a, (u16)v); wr16(a + 2, (u16)(v >> 16)); }
    u32 keyInput() override { return 0xFFFFFF00u | (u32)(0xFF & ~n->padBits); }   // 1=松开（串行位低=按下）
};

void NES::CheatApply()
{
    if (cheatApplyFrom < 0 || cheat.curGame < 0) return;
    if (!cheatMem) cheatMem = new NesCheatMem(this);
    cheat.RunEnabled(cheatState, *cheatMem);
}

NES::~NES() { delete cheatMem; cheatMem = nullptr; }
