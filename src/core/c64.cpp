// ============================================================================
// src/core/c64.cpp —— R1801: Commodore 64 核心实现（MOS 6510 + PLA 银行 + PRG + 存档）
// ============================================================================
#include "c64.h"
#include "zipfile.h"
#include <cstring>

C64 g_c64;

// R1884: SID 3 声道合成相位与噪声 LFSR（文件静态区，零新增 class C64 字段、SaveState 逐字节兼容）
static u32 s_c64SidPhase[3] = { 0u, 0u, 0u };
static u32 s_c64SidLfsr[3]  = { 0x7FFFF8u, 0x7FFFF8u, 0x7FFFF8u };

// ---- 6510 状态标志位 ----
static constexpr u8 F_C = 0x01;
static constexpr u8 F_Z = 0x02;
static constexpr u8 F_I = 0x04;
static constexpr u8 F_D = 0x08;
static constexpr u8 F_B = 0x10;
static constexpr u8 F_U = 0x20;
static constexpr u8 F_V = 0x40;
static constexpr u8 F_N = 0x80;

// ---- 清洁室 8×8 点阵字库（覆盖常用 PETSCII 屏码：@ A-Z 0-9 与基础符号）----
static void BuildCleanCharRom(u8 out[0x1000])
{
    std::memset(out, 0, 0x1000);
    auto setGlyph = [&](int code, const u8 rows[8]) {
        if (code < 0 || code >= 128) return;
        for (int r = 0; r < 8; r++) {
            out[code * 8 + r] = rows[r];
            out[(code + 128) * 8 + r] = (u8)(~rows[r]);       // 反相字符（128..255）
            out[0x800 + code * 8 + r] = rows[r];              // 小写区镜像
            out[0x800 + (code + 128) * 8 + r] = (u8)(~rows[r]);
        }
    };
    static const u8 kLetters[26][8] = {
        {0x18,0x3C,0x66,0x7E,0x66,0x66,0x66,0x00}, // A (1)
        {0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0x00}, // B
        {0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00}, // C
        {0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00}, // D
        {0x7E,0x60,0x60,0x78,0x60,0x60,0x7E,0x00}, // E
        {0x7E,0x60,0x60,0x78,0x60,0x60,0x60,0x00}, // F
        {0x3C,0x66,0x60,0x6E,0x66,0x66,0x3E,0x00}, // G
        {0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00}, // H
        {0x3C,0x18,0x18,0x18,0x18,0x18,0x3C,0x00}, // I
        {0x1E,0x0C,0x0C,0x0C,0x6C,0x6C,0x38,0x00}, // J
        {0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x00}, // K
        {0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00}, // L
        {0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00}, // M
        {0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x00}, // N
        {0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00}, // O
        {0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x00}, // P
        {0x3C,0x66,0x66,0x66,0x6A,0x6C,0x36,0x00}, // Q
        {0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x00}, // R
        {0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0x00}, // S
        {0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x00}, // T
        {0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00}, // U
        {0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00}, // V
        {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00}, // W
        {0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00}, // X
        {0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x00}, // Y
        {0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00}, // Z (26)
    };
    static const u8 kDigits[10][8] = {
        {0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0x00}, // 0 (48)
        {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00}, // 1
        {0x3C,0x66,0x06,0x1C,0x30,0x60,0x7E,0x00}, // 2
        {0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00}, // 3
        {0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x00}, // 4
        {0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00}, // 5
        {0x3C,0x60,0x7C,0x66,0x66,0x66,0x3C,0x00}, // 6
        {0x7E,0x06,0x0C,0x18,0x30,0x30,0x30,0x00}, // 7
        {0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00}, // 8
        {0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00}, // 9 (57)
    };
    static const u8 kAt[8]    = {0x3C,0x66,0x6E,0x6E,0x60,0x62,0x3C,0x00};
    static const u8 kBang[8]  = {0x18,0x18,0x18,0x18,0x18,0x00,0x18,0x00};
    static const u8 kColon[8] = {0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00};
    static const u8 kDot[8]   = {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00};
    static const u8 kDash[8]  = {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00};
    static const u8 kSolid[8] = {0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF};
    setGlyph(0, kAt);
    for (int i = 0; i < 26; i++) setGlyph(1 + i, kLetters[i]);
    setGlyph(33, kBang);
    setGlyph(45, kDash);
    setGlyph(46, kDot);
    for (int i = 0; i < 10; i++) setGlyph(48 + i, kDigits[i]);
    setGlyph(58, kColon);
    setGlyph(96, kSolid);     // 实心方块（用于自写演示与测试）
}

void C64::Cia::Reset()
{
    pra = 0xFF; prb = 0xFF; ddra = 0; ddrb = 0;
    ta = taLatch = 0xFFFF;
    tb = tbLatch = 0xFFFF;
    tod10 = todSec = todMin = todHr = 0;
    sdr = 0;
    icrData = 0;
    icrMask = 0;
    cra = 0; crb = 0;
}

C64::C64()
{
    InitCleanRoms();
    Reset();
}

void C64::InitCleanRoms()
{
    // BASIC ROM 清洁室占位（NOP/RTS 填充，头部放可辨识签名供银行切换验证）
    std::memset(basicRom, 0x60, sizeof(basicRom));
    basicRom[0] = 0xBA; basicRom[1] = 0x51; basicRom[2] = 0xC6; basicRom[3] = 0x40;

    // CHAR ROM 清洁室 8x8 点阵
    BuildCleanCharRom(charRom);

    // KERNAL ROM 清洁室最小向量与跳板（$E000-$FFFF 对应 kernalRom[0x0000..0x1FFF]）
    std::memset(kernalRom, 0xEA, sizeof(kernalRom));
    auto kwr = [&](u16 addr, u8 v) {
        if (addr >= 0xE000) kernalRom[addr - 0xE000] = v;
    };
    auto kwr16 = [&](u16 addr, u16 v) {
        kwr(addr, (u8)(v & 0xFF));
        kwr((u16)(addr + 1), (u8)(v >> 8));
    };
    // $FCE2: 默认 RESET 入口 -> SEI; CLD; LDX #$FF; TXS; CLI; JMP $FCE8 (空闲循环)
    const u8 resetStub[] = { 0x78, 0xD8, 0xA2, 0xFF, 0x9A, 0x58, 0x4C, 0xE8, 0xFC };
    for (size_t i = 0; i < sizeof(resetStub); i++) kwr((u16)(0xFCE2 + i), resetStub[i]);
    // $FE43: 默认 NMI 处理 -> JMP ($0318)
    kwr(0xFE43, 0x6C); kwr16(0xFE44, 0x0318);
    // $FF48: 默认 IRQ/BRK 处理 -> PHA; TXA; PHA; TYA; PHA; JMP ($0314)
    const u8 irqStub[] = { 0x48, 0x8A, 0x48, 0x98, 0x48, 0x6C, 0x14, 0x03 };
    for (size_t i = 0; i < sizeof(irqStub); i++) kwr((u16)(0xFF48 + i), irqStub[i]);
    // $EA31: 默认 ($0314) 尾部 -> PLA; TAY; PLA; TAX; PLA; RTI
    const u8 ea31[] = { 0x68, 0xA8, 0x68, 0xAA, 0x68, 0x40 };
    for (size_t i = 0; i < sizeof(ea31); i++) kwr((u16)(0xEA31 + i), ea31[i]);
    // R1884: $EA81 常用 IRQ 尾部 -> PLA; TAY; PLA; TAX; PLA; RTI
    for (size_t i = 0; i < sizeof(ea31); i++) kwr((u16)(0xEA81 + i), ea31[i]);
    // R1884: $E544 CLRSCR 清屏（$0400..$07E7 填 0x20，不碰 $07F8..$07FF 精灵指针）+ $E536 / $FF81 入口
    const u8 clrscr[] = {
        0xA2, 0x00, 0xA9, 0x20,
        0x9D, 0x00, 0x04, 0x9D, 0x00, 0x05, 0x9D, 0x00, 0x06, 0x9D, 0xE8, 0x06,
        0xE8, 0xD0, 0xF1, 0x60
    };
    for (size_t i = 0; i < sizeof(clrscr); i++) kwr((u16)(0xE544 + i), clrscr[i]);
    kwr(0xE536, 0x4C); kwr16(0xE537, 0xE544);
    kwr(0xFF81, 0x4C); kwr16(0xFF82, 0xE544);
    // R1884: $E50C / $FFF0 PLOT 光标读写（C=0: X->$D6, Y->$D3; C=1: $D6->X, $D3->Y）
    const u8 plotStub[] = { 0xB0, 0x05, 0x86, 0xD6, 0x84, 0xD3, 0x60, 0xA6, 0xD6, 0xA4, 0xD3, 0x60 };
    for (size_t i = 0; i < sizeof(plotStub); i++) kwr((u16)(0xE50C + i), plotStub[i]);
    kwr(0xFFF0, 0x4C); kwr16(0xFFF1, 0xE50C);
    // $FE47: 默认 ($0318) 尾部 -> RTI
    kwr(0xFE47, 0x40);
    // $FF9F SCNKEY / $FFEA UDTIM / $FFD2 CHROUT 最小跳板 -> RTS
    kwr(0xFF9F, 0x60);
    kwr(0xFFEA, 0x60);
    kwr(0xFFD2, 0x60);
    // R1884: $FFE4 GETIN -> LDA #$00; CLC; RTS
    const u8 getinStub[] = { 0xA9, 0x00, 0x18, 0x60 };
    for (size_t i = 0; i < sizeof(getinStub); i++) kwr((u16)(0xFFE4 + i), getinStub[i]);
    // 硬件向量 $FFFA=NMI, $FFFC=RESET, $FFFE=IRQ/BRK
    kwr16(0xFFFA, 0xFE43);
    kwr16(0xFFFC, 0xFCE2);
    kwr16(0xFFFE, 0xFF48);
}

void C64::Reset()
{
    std::memset(ram, 0, sizeof(ram));
    std::memset(colorRam, 0x0E, sizeof(colorRam));   // C64 默认浅蓝前景色
    std::memset(vicRegs, 0, sizeof(vicRegs));
    std::memset(sidRegs, 0, sizeof(sidRegs));
    std::memset(sndOut, 0, sizeof(sndOut));
    std::memset(fbC64, 0, sizeof(fbC64));
    for (int i = 0; i < 8; i++) keyMatrix[i] = 0xFF;
    joyPort2 = 0xFF;

    // 默认 KERNAL RAM 间接中断向量 ($0314/$0318)
    ram[0x0314] = 0x31; ram[0x0315] = 0xEA;
    ram[0x0318] = 0x47; ram[0x0319] = 0xFE;

    // 文本屏默认填充空格（PETSCII 屏码 0x20）
    std::memset(ram + 0x0400, 0x20, 1000);

    // VIC-II 典型上电寄存器值（标准文本模式，屏址 $0400，字库 $1000，蓝底浅蓝边）
    vicRegs[0x11] = 0x1B;  // DEN=1, RSEL=1, YSCROLL=3
    vicRegs[0x16] = 0xC8;  // CSEL=1
    vicRegs[0x18] = 0x14;  // Screen=$0400, Char=$1000
    vicRegs[0x20] = 0x0E;  // 边框色 = 浅蓝
    vicRegs[0x21] = 0x06;  // 背景色 = 深蓝

    cia1.Reset();
    cia2.Reset();

    cpuDir  = 0x2F;
    cpuPort = 0x37;        // LORAM=1, HIRAM=1, CHAREN=1
    a = x = y = 0;
    sp = 0xFD;
    p = (u8)(F_U | F_I);
    cycles = 0;
    instrCount = 0;
    nmiLine = nmiPrev = nmiPending = false;
    irqLine = false;
    halted = false;
    rasterLine = 0;
    rasterCmp = 0;
    vicIrqFlag = 0;
    vicIrqMask = 0;
    sndRd = sndWr = 0;
    sndTotal = 0;
    frameCount = 0;
    for (int v = 0; v < 3; v++) { s_c64SidPhase[v] = 0u; s_c64SidLfsr[v] = 0x7FFFF8u; }

    if (hasPrg && !prgData.empty()) {
        for (size_t i = 0; i < prgData.size(); i++) {
            ram[(prgLoadAddr + i) & 0xFFFFu] = prgData[i];
        }
        pc = prgEntryPc;
    } else {
        pc = Rd16(0xFFFC);
    }
}

bool C64::LoadPRGBytes(const u8* data, size_t size, std::string& err)
{
    if (!data || size < 3) {
        err = "C64 PRG 太小（至少需要 2 字节装载地址 + 1 字节载荷）";
        return false;
    }
    const size_t payload = size - 2;
    if (payload > 0x10000) {
        err = "C64 PRG 载荷超过 64 KB 地址空间";
        return false;
    }
    const u16 loadAddr = (u16)((u16)data[0] | ((u16)data[1] << 8));
    prgLoadAddr = loadAddr;
    prgData.assign(data + 2, data + size);
    hasPrg = true;

    // 检测标准 $0801 BASIC stub（含 token 0x9E = SYS 后跟十进制地址）
    u16 entry = loadAddr;
    if (loadAddr == 0x0801 && payload >= 7) {
        for (size_t i = 4; i + 1 < payload && i < 64; i++) {
            if (prgData[i] == 0x9E) {
                size_t j = i + 1;
                while (j < payload && prgData[j] == ' ') j++;
                unsigned val = 0;
                int digits = 0;
                while (j < payload && prgData[j] >= '0' && prgData[j] <= '9' && digits < 5) {
                    val = val * 10u + (unsigned)(prgData[j] - '0');
                    j++; digits++;
                }
                if (digits > 0 && val <= 0xFFFFu) entry = (u16)val;
                break;
            }
        }
    }
    prgEntryPc = entry;
    Reset();
    return true;
}

bool C64::LoadROM(const std::string& path, std::string& err)
{
    std::vector<u8> raw;
    if (!ReadWholeFileBytes(path.c_str(), raw) || raw.empty()) {
        err = "C64: 打不开 " + path;
        return false;
    }
    return LoadPRGBytes(raw.data(), raw.size(), err);
}

// ---- 6510 端口有效值：输出位取 cpuPort，输入位受真机上拉电阻影响（bit0..2 上拉为 1）----
u8 C64::EffectivePort() const
{
    constexpr u8 kPullup = 0x17; // bit0=LORAM, bit1=HIRAM, bit2=CHAREN, bit4=CassetteSense
    return (u8)((cpuPort & cpuDir) | (kPullup & ~cpuDir));
}

u8 C64::VicRd(u8 reg)
{
    reg &= 0x3F;
    if (reg == 0x11) return (u8)((vicRegs[0x11] & 0x7F) | ((rasterLine & 0x100) ? 0x80 : 0x00));
    if (reg == 0x12) return (u8)(rasterLine & 0xFF);
    if (reg == 0x19) return (u8)((vicIrqFlag & 0x0F) | ((vicIrqFlag & vicIrqMask & 0x0F) ? 0x80 : 0x00) | 0x70);
    if (reg == 0x1A) return (u8)((vicIrqMask & 0x0F) | 0xF0);
    if (reg >= 0x20 && reg <= 0x2E) return (u8)(vicRegs[reg] | 0xF0);
    if (reg >= 0x2F) return 0xFF;
    return vicRegs[reg];
}

void C64::VicWr(u8 reg, u8 val)
{
    reg &= 0x3F;
    if (reg >= 0x2F) return;
    vicRegs[reg] = val;
    if (reg == 0x11) {
        rasterCmp = (u16)((rasterCmp & 0x00FF) | ((val & 0x80) ? 0x0100 : 0x0000));
    } else if (reg == 0x12) {
        rasterCmp = (u16)((rasterCmp & 0x0100) | val);
    } else if (reg == 0x19) {
        vicIrqFlag &= (u8)(~(val & 0x0F)); // 写 1 清除中断位
        irqLine = ((vicIrqFlag & vicIrqMask & 0x0F) != 0) || ((cia1.icrData & cia1.icrMask & 0x1F) != 0);
    } else if (reg == 0x1A) {
        vicIrqMask = (u8)(val & 0x0F);
        irqLine = ((vicIrqFlag & vicIrqMask & 0x0F) != 0) || ((cia1.icrData & cia1.icrMask & 0x1F) != 0);
    }
}

u8 C64::CiaRd(Cia& c, bool isCia1, u8 reg)
{
    switch (reg & 0x0F) {
        case 0x0:
            if (isCia1) return (u8)((c.pra | ~c.ddra) & joyPort2);
            return (u8)(c.pra | ~c.ddra);
        case 0x1:
            if (isCia1) {
                const u8 cols = (u8)(c.pra | ~c.ddra);
                u8 rows = 0xFF;
                for (int i = 0; i < 8; i++) {
                    if ((cols & (1u << i)) == 0) rows &= keyMatrix[i];
                }
                return (u8)((c.prb & c.ddrb) | (rows & ~c.ddrb));
            }
            return (u8)(c.prb | ~c.ddrb);
        case 0x2: return c.ddra;
        case 0x3: return c.ddrb;
        case 0x4: return (u8)(c.ta & 0xFF);
        case 0x5: return (u8)(c.ta >> 8);
        case 0x6: return (u8)(c.tb & 0xFF);
        case 0x7: return (u8)(c.tb >> 8);
        case 0x8: return c.tod10;
        case 0x9: return c.todSec;
        case 0xA: return c.todMin;
        case 0xB: return c.todHr;
        case 0xC: return c.sdr;
        case 0xD: {
            const u8 out = c.icrData;
            c.icrData = 0; // 读 ICR 自动清零并即时刷新 IRQ 线
            if (isCia1) irqLine = ((vicIrqFlag & vicIrqMask & 0x0F) != 0) || ((cia1.icrData & cia1.icrMask & 0x1F) != 0);
            return out;
        }
        case 0xE: return c.cra;
        case 0xF: return c.crb;
    }
    return 0xFF;
}

void C64::CiaWr(Cia& c, bool /*isCia1*/, u8 reg, u8 val)
{
    switch (reg & 0x0F) {
        case 0x0: c.pra = val; break;
        case 0x1: c.prb = val; break;
        case 0x2: c.ddra = val; break;
        case 0x3: c.ddrb = val; break;
        case 0x4: c.taLatch = (u16)((c.taLatch & 0xFF00) | val); break;
        case 0x5:
            c.taLatch = (u16)((c.taLatch & 0x00FF) | ((u16)val << 8));
            if ((c.cra & 0x01) == 0) c.ta = c.taLatch;
            break;
        case 0x6: c.tbLatch = (u16)((c.tbLatch & 0xFF00) | val); break;
        case 0x7:
            c.tbLatch = (u16)((c.tbLatch & 0x00FF) | ((u16)val << 8));
            if ((c.crb & 0x01) == 0) c.tb = c.tbLatch;
            break;
        case 0x8: c.tod10 = (u8)(val & 0x0F); break;
        case 0x9: c.todSec = (u8)(val & 0x7F); break;
        case 0xA: c.todMin = (u8)(val & 0x7F); break;
        case 0xB: c.todHr = val; break;
        case 0xC: c.sdr = val; break;
        case 0xD:
            if (val & 0x80) c.icrMask |= (u8)(val & 0x1F);
            else            c.icrMask &= (u8)(~(val & 0x1F));
            break;
        case 0xE:
            if (val & 0x10) c.ta = c.taLatch;
            c.cra = (u8)(val & 0xEF);
            break;
        case 0xF:
            if (val & 0x10) c.tb = c.tbLatch;
            c.crb = (u8)(val & 0xEF);
            break;
    }
}

u8 C64::SidRd(u8 reg)
{
    reg &= 0x1F;
    if (reg == 0x19 || reg == 0x1A) return 0xFF; // POTX/POTY
    if (reg == 0x1B || reg == 0x1C) return sidRegs[reg];
    return 0; // SID $00-$18 为只写寄存器
}

void C64::SidWr(u8 reg, u8 val)
{
    reg &= 0x1F;
    if (reg <= 0x18) sidRegs[reg] = val;
}

// ---- PLA 地址译码：严格对齐 Commodore 64 真机 $00/$01 银行映射 ----
u8 C64::Rd8(u16 addr)
{
    if (addr == 0x0000) return cpuDir;
    if (addr == 0x0001) return EffectivePort();

    const u8 mode = (u8)(EffectivePort() & 0x07);
    const bool loram  = (mode & 0x01) != 0;
    const bool hiram  = (mode & 0x02) != 0;
    const bool charen = (mode & 0x04) != 0;

    if (addr >= 0xA000 && addr <= 0xBFFF) {
        return (loram && hiram) ? basicRom[addr - 0xA000] : ram[addr];
    }
    if (addr >= 0xD000 && addr <= 0xDFFF) {
        if (!loram && !hiram) return ram[addr];
        if (!charen) return charRom[addr - 0xD000];
        if (addr < 0xD400) return VicRd((u8)(addr & 0x3F));
        if (addr < 0xD800) return SidRd((u8)(addr & 0x1F));
        if (addr < 0xDC00) return (u8)((colorRam[addr - 0xD800] & 0x0F) | 0xF0);
        if (addr < 0xDD00) return CiaRd(cia1, true,  (u8)(addr & 0x0F));
        if (addr < 0xDE00) return CiaRd(cia2, false, (u8)(addr & 0x0F));
        return 0xFF;
    }
    if (addr >= 0xE000) {
        return hiram ? kernalRom[addr - 0xE000] : ram[addr];
    }
    return ram[addr];
}

void C64::Wr8(u16 addr, u8 val)
{
    // 真机 6510 写 $0000/$0001 仅改片上端口，不写入底层 DRAM
    if (addr == 0x0000) { cpuDir  = val; return; }
    if (addr == 0x0001) { cpuPort = val; return; }

    const u8 mode = (u8)(EffectivePort() & 0x07);
    const bool loram  = (mode & 0x01) != 0;
    const bool hiram  = (mode & 0x02) != 0;
    const bool charen = (mode & 0x04) != 0;

    if (addr >= 0xD000 && addr <= 0xDFFF && (loram || hiram) && charen) {
        if (addr < 0xD400) { VicWr((u8)(addr & 0x3F), val); return; }
        if (addr < 0xD800) { SidWr((u8)(addr & 0x1F), val); return; }
        if (addr < 0xDC00) { colorRam[addr - 0xD800] = (u8)(val & 0x0F); return; }
        if (addr < 0xDD00) { CiaWr(cia1, true,  (u8)(addr & 0x0F), val); return; }
        if (addr < 0xDE00) { CiaWr(cia2, false, (u8)(addr & 0x0F), val); return; }
        return; // $DE00-$DFFF I/O 扩展区不落 RAM
    }
    // $A000-$BFFF / $E000-$FFFF / CHAR ROM 区写入一律穿透到底层 RAM！
    ram[addr] = val;
}

u16 C64::Rd16(u16 addr)
{
    const u8 lo = Rd8(addr);
    const u8 hi = Rd8((u16)(addr + 1));
    return (u16)(lo | ((u16)hi << 8));
}

void C64::Push8(u8 v)   { ram[0x0100u + sp] = v; sp--; }
u8   C64::Pop8()        { sp++; return ram[0x0100u + sp]; }
void C64::Push16(u16 v) { Push8((u8)(v >> 8)); Push8((u8)(v & 0xFF)); }
u16  C64::Pop16()       { const u8 lo = Pop8(); const u8 hi = Pop8(); return (u16)(lo | ((u16)hi << 8)); }

void C64::SetNZ(u8 v)
{
    p = (u8)((p & ~(F_N | F_Z)) | (v == 0 ? F_Z : 0) | (v & 0x80));
}

void C64::DoAdc(u8 v)
{
    const u8 c = (p & F_C) ? 1 : 0;
    if (p & F_D) {
        // NMOS 6502/6510 精确 BCD 加法：Z 仍按二进制和，N/V 按低半字节调整后中间结果
        const u16 bin = (u16)a + v + c;
        u16 lo = (u16)((a & 0x0F) + (v & 0x0F) + c);
        if (lo > 0x09) lo += 0x06;
        u16 hi = (u16)((a & 0xF0) + (v & 0xF0) + (lo > 0x0F ? 0x10 : 0x00));
        const u8 mid = (u8)((hi & 0xF0) | (lo & 0x0F));
        const bool ov = ((~(a ^ v) & (a ^ mid)) & 0x80) != 0;
        if (hi > 0x90) hi += 0x60;
        a = (u8)((hi & 0xF0) | (lo & 0x0F));
        p = (u8)((p & ~(F_C | F_Z | F_V | F_N))
            | (hi > 0xFF ? F_C : 0)
            | ((bin & 0xFF) == 0 ? F_Z : 0)
            | (ov ? F_V : 0)
            | (mid & 0x80));
    } else {
        const u16 sum = (u16)a + v + c;
        const u8 res = (u8)sum;
        const bool ov = ((~(a ^ v) & (a ^ res)) & 0x80) != 0;
        a = res;
        p = (u8)((p & ~(F_C | F_Z | F_V | F_N))
            | (sum > 0xFF ? F_C : 0)
            | (res == 0 ? F_Z : 0)
            | (ov ? F_V : 0)
            | (res & 0x80));
    }
}

void C64::DoSbc(u8 v)
{
    const u8 borrow = (p & F_C) ? 0 : 1;
    const u16 diff = (u16)a - (u16)v - borrow;
    const u8 bin = (u8)diff;
    const bool ov = (((a ^ v) & (a ^ bin)) & 0x80) != 0;
    if (p & F_D) {
        // NMOS 6502/6510 BCD 减法：标志 N/V/Z/C 均按二进制结果，结果按半字节借位修正 -6/-0x60
        int lo = (int)(a & 0x0F) - (int)(v & 0x0F) - borrow;
        int hi = (int)(a & 0xF0) - (int)(v & 0xF0);
        if (lo < 0) { lo = (lo - 6) & 0x0F; hi -= 0x10; }
        if (hi < 0) { hi -= 0x60; }
        a = (u8)((hi & 0xF0) | (lo & 0x0F));
    } else {
        a = bin;
    }
    p = (u8)((p & ~(F_C | F_Z | F_V | F_N))
        | (diff < 0x100 ? F_C : 0)
        | (bin == 0 ? F_Z : 0)
        | (ov ? F_V : 0)
        | (bin & 0x80));
}

void C64::DoCmp(u8 regVal, u8 v)
{
    const u16 d = (u16)regVal - (u16)v;
    p = (u8)((p & ~(F_C | F_Z | F_N)) | (regVal >= v ? F_C : 0) | ((d & 0xFF) == 0 ? F_Z : 0) | (d & 0x80));
}

void C64::ServiceInterrupt(u16 vecAddr, bool isBrk)
{
    Push16(pc);
    const u8 pushedP = isBrk ? (u8)(p | F_U | F_B) : (u8)((p | F_U) & ~F_B);
    Push8(pushedP);
    p |= F_I;
    pc = Rd16(vecAddr);
    cycles += 7;
}

void C64::TriggerNmi(bool asserted)
{
    if (asserted && !nmiPrev) nmiPending = true;
    nmiPrev = nmiLine = asserted;
}

void C64::SetIrqLine(bool asserted)
{
    irqLine = asserted;
}

int C64::StepCpu()
{
    if (halted) { cycles += 2; return 2; }
    // 中断优先级：NMI 边沿 > IRQ 电平（未屏蔽时）
    if (nmiPending) {
        nmiPending = false;
        ServiceInterrupt(0xFFFA, false);
        return 7;
    }
    if (irqLine && (p & F_I) == 0) {
        ServiceInterrupt(0xFFFE, false);
        return 7;
    }

    const u64 cycStart = cycles;
    const u8 op = Rd8(pc++);
    instrCount++;

    auto fetch8  = [&]() -> u8  { return Rd8(pc++); };
    auto fetch16 = [&]() -> u16 { const u8 lo = Rd8(pc++); const u8 hi = Rd8(pc++); return (u16)(lo | ((u16)hi << 8)); };

    // 寻址辅助（带精确跨页周期）
    auto aZp   = [&]() -> u16 { return fetch8(); };
    auto aZpX  = [&]() -> u16 { return (u8)(fetch8() + x); };
    auto aZpY  = [&]() -> u16 { return (u8)(fetch8() + y); };
    auto aAbs  = [&]() -> u16 { return fetch16(); };
    auto aAbsX = [&](bool extraOnCross, int& c) -> u16 {
        const u16 base = fetch16();
        const u16 ea = (u16)(base + x);
        if (extraOnCross && ((base ^ ea) & 0xFF00)) c++;
        return ea;
    };
    auto aAbsY = [&](bool extraOnCross, int& c) -> u16 {
        const u16 base = fetch16();
        const u16 ea = (u16)(base + y);
        if (extraOnCross && ((base ^ ea) & 0xFF00)) c++;
        return ea;
    };
    auto aIndX = [&]() -> u16 {
        const u8 zp = (u8)(fetch8() + x);
        return (u16)(Rd8(zp) | ((u16)Rd8((u8)(zp + 1)) << 8));
    };
    auto aIndY = [&](bool extraOnCross, int& c) -> u16 {
        const u8 zp = fetch8();
        const u16 base = (u16)(Rd8(zp) | ((u16)Rd8((u8)(zp + 1)) << 8));
        const u16 ea = (u16)(base + y);
        if (extraOnCross && ((base ^ ea) & 0xFF00)) c++;
        return ea;
    };
    auto branch = [&](bool cond, int& c) {
        const s8 rel = (s8)fetch8();
        if (cond) {
            const u16 nextPc = (u16)(pc + (s16)rel);
            c += ((pc ^ nextPc) & 0xFF00) ? 2 : 1;
            pc = nextPc;
        }
    };

    int c = 2;
    switch (op) {
        // ---- 控制 / 栈 / 转移 ----
        case 0x00: pc++; ServiceInterrupt(0xFFFE, true); return 7;                     // BRK
        case 0x20: { const u16 dst = fetch16(); Push16((u16)(pc - 1)); pc = dst; c = 6; break; } // JSR
        case 0x40: p = (u8)((Pop8() & ~F_B) | F_U); pc = Pop16(); c = 6; break;        // RTI
        case 0x60: pc = (u16)(Pop16() + 1); c = 6; break;                              // RTS
        case 0x4C: pc = fetch16(); c = 3; break;                                       // JMP abs
        case 0x6C: {                                                                   // JMP (ind) — NMOS 页内回绕！
            const u16 ptr = fetch16();
            const u16 hiPtr = (u16)((ptr & 0xFF00) | ((ptr + 1) & 0x00FF));
            pc = (u16)(Rd8(ptr) | ((u16)Rd8(hiPtr) << 8));
            c = 5; break;
        }
        case 0x08: Push8((u8)(p | F_B | F_U)); c = 3; break;                           // PHP
        case 0x28: p = (u8)((Pop8() & ~F_B) | F_U); c = 4; break;                      // PLP
        case 0x48: Push8(a); c = 3; break;                                             // PHA
        case 0x68: a = Pop8(); SetNZ(a); c = 4; break;                                 // PLA

        // ---- 分支 ----
        case 0x10: branch((p & F_N) == 0, c); break; // BPL
        case 0x30: branch((p & F_N) != 0, c); break; // BMI
        case 0x50: branch((p & F_V) == 0, c); break; // BVC
        case 0x70: branch((p & F_V) != 0, c); break; // BVS
        case 0x90: branch((p & F_C) == 0, c); break; // BCC
        case 0xB0: branch((p & F_C) != 0, c); break; // BCS
        case 0xD0: branch((p & F_Z) == 0, c); break; // BNE
        case 0xF0: branch((p & F_Z) != 0, c); break; // BEQ

        // ---- 标志位与传送 ----
        case 0x18: p &= (u8)~F_C; break; // CLC
        case 0x38: p |= F_C;      break; // SEC
        case 0x58: p &= (u8)~F_I; break; // CLI
        case 0x78: p |= F_I;      break; // SEI
        case 0xB8: p &= (u8)~F_V; break; // CLV
        case 0xD8: p &= (u8)~F_D; break; // CLD
        case 0xF8: p |= F_D;      break; // SED
        case 0xAA: x = a; SetNZ(x); break; // TAX
        case 0x8A: a = x; SetNZ(a); break; // TXA
        case 0xA8: y = a; SetNZ(y); break; // TAY
        case 0x98: a = y; SetNZ(a); break; // TYA
        case 0xBA: x = sp; SetNZ(x); break; // TSX
        case 0x9A: sp = x; break;           // TXS (不改标志)
        case 0xCA: x--; SetNZ(x); break; // DEX
        case 0xE8: x++; SetNZ(x); break; // INX
        case 0x88: y--; SetNZ(y); break; // DEY
        case 0xC8: y++; SetNZ(y); break; // INY
        case 0xEA: break;                // NOP

        // ---- ORA ----
        case 0x09: a |= fetch8();             SetNZ(a); c = 2; break;
        case 0x05: a |= Rd8(aZp());           SetNZ(a); c = 3; break;
        case 0x15: a |= Rd8(aZpX());          SetNZ(a); c = 4; break;
        case 0x0D: a |= Rd8(aAbs());          SetNZ(a); c = 4; break;
        case 0x1D: c = 4; a |= Rd8(aAbsX(true, c)); SetNZ(a); break;
        case 0x19: c = 4; a |= Rd8(aAbsY(true, c)); SetNZ(a); break;
        case 0x01: a |= Rd8(aIndX());         SetNZ(a); c = 6; break;
        case 0x11: c = 5; a |= Rd8(aIndY(true, c)); SetNZ(a); break;

        // ---- AND ----
        case 0x29: a &= fetch8();             SetNZ(a); c = 2; break;
        case 0x25: a &= Rd8(aZp());           SetNZ(a); c = 3; break;
        case 0x35: a &= Rd8(aZpX());          SetNZ(a); c = 4; break;
        case 0x2D: a &= Rd8(aAbs());          SetNZ(a); c = 4; break;
        case 0x3D: c = 4; a &= Rd8(aAbsX(true, c)); SetNZ(a); break;
        case 0x39: c = 4; a &= Rd8(aAbsY(true, c)); SetNZ(a); break;
        case 0x21: a &= Rd8(aIndX());         SetNZ(a); c = 6; break;
        case 0x31: c = 5; a &= Rd8(aIndY(true, c)); SetNZ(a); break;

        // ---- EOR ----
        case 0x49: a ^= fetch8();             SetNZ(a); c = 2; break;
        case 0x45: a ^= Rd8(aZp());           SetNZ(a); c = 3; break;
        case 0x55: a ^= Rd8(aZpX());          SetNZ(a); c = 4; break;
        case 0x4D: a ^= Rd8(aAbs());          SetNZ(a); c = 4; break;
        case 0x5D: c = 4; a ^= Rd8(aAbsX(true, c)); SetNZ(a); break;
        case 0x59: c = 4; a ^= Rd8(aAbsY(true, c)); SetNZ(a); break;
        case 0x41: a ^= Rd8(aIndX());         SetNZ(a); c = 6; break;
        case 0x51: c = 5; a ^= Rd8(aIndY(true, c)); SetNZ(a); break;

        // ---- ADC ----
        case 0x69: DoAdc(fetch8());              c = 2; break;
        case 0x65: DoAdc(Rd8(aZp()));            c = 3; break;
        case 0x75: DoAdc(Rd8(aZpX()));           c = 4; break;
        case 0x6D: DoAdc(Rd8(aAbs()));           c = 4; break;
        case 0x7D: c = 4; DoAdc(Rd8(aAbsX(true, c))); break;
        case 0x79: c = 4; DoAdc(Rd8(aAbsY(true, c))); break;
        case 0x61: DoAdc(Rd8(aIndX()));          c = 6; break;
        case 0x71: c = 5; DoAdc(Rd8(aIndY(true, c))); break;

        // ---- SBC ----
        case 0xE9: DoSbc(fetch8());              c = 2; break;
        case 0xE5: DoSbc(Rd8(aZp()));            c = 3; break;
        case 0xF5: DoSbc(Rd8(aZpX()));           c = 4; break;
        case 0xED: DoSbc(Rd8(aAbs()));           c = 4; break;
        case 0xFD: c = 4; DoSbc(Rd8(aAbsX(true, c))); break;
        case 0xF9: c = 4; DoSbc(Rd8(aAbsY(true, c))); break;
        case 0xE1: DoSbc(Rd8(aIndX()));          c = 6; break;
        case 0xF1: c = 5; DoSbc(Rd8(aIndY(true, c))); break;

        // ---- CMP / CPX / CPY ----
        case 0xC9: DoCmp(a, fetch8());              c = 2; break;
        case 0xC5: DoCmp(a, Rd8(aZp()));            c = 3; break;
        case 0xD5: DoCmp(a, Rd8(aZpX()));           c = 4; break;
        case 0xCD: DoCmp(a, Rd8(aAbs()));           c = 4; break;
        case 0xDD: c = 4; DoCmp(a, Rd8(aAbsX(true, c))); break;
        case 0xD9: c = 4; DoCmp(a, Rd8(aAbsY(true, c))); break;
        case 0xC1: DoCmp(a, Rd8(aIndX()));          c = 6; break;
        case 0xD1: c = 5; DoCmp(a, Rd8(aIndY(true, c))); break;
        case 0xE0: DoCmp(x, fetch8());              c = 2; break;
        case 0xE4: DoCmp(x, Rd8(aZp()));            c = 3; break;
        case 0xEC: DoCmp(x, Rd8(aAbs()));           c = 4; break;
        case 0xC0: DoCmp(y, fetch8());              c = 2; break;
        case 0xC4: DoCmp(y, Rd8(aZp()));            c = 3; break;
        case 0xCC: DoCmp(y, Rd8(aAbs()));           c = 4; break;

        // ---- BIT ----
        case 0x24: case 0x2C: {
            const u16 ea = (op == 0x24) ? aZp() : aAbs();
            const u8 v = Rd8(ea);
            p = (u8)((p & ~(F_N | F_V | F_Z)) | (v & (F_N | F_V)) | ((a & v) == 0 ? F_Z : 0));
            c = (op == 0x24) ? 3 : 4;
            break;
        }

        // ---- LDA / LDX / LDY ----
        case 0xA9: a = fetch8();             SetNZ(a); c = 2; break;
        case 0xA5: a = Rd8(aZp());           SetNZ(a); c = 3; break;
        case 0xB5: a = Rd8(aZpX());          SetNZ(a); c = 4; break;
        case 0xAD: a = Rd8(aAbs());          SetNZ(a); c = 4; break;
        case 0xBD: c = 4; a = Rd8(aAbsX(true, c)); SetNZ(a); break;
        case 0xB9: c = 4; a = Rd8(aAbsY(true, c)); SetNZ(a); break;
        case 0xA1: a = Rd8(aIndX());         SetNZ(a); c = 6; break;
        case 0xB1: c = 5; a = Rd8(aIndY(true, c)); SetNZ(a); break;

        case 0xA2: x = fetch8();             SetNZ(x); c = 2; break;
        case 0xA6: x = Rd8(aZp());           SetNZ(x); c = 3; break;
        case 0xB6: x = Rd8(aZpY());          SetNZ(x); c = 4; break;
        case 0xAE: x = Rd8(aAbs());          SetNZ(x); c = 4; break;
        case 0xBE: c = 4; x = Rd8(aAbsY(true, c)); SetNZ(x); break;

        case 0xA0: y = fetch8();             SetNZ(y); c = 2; break;
        case 0xA4: y = Rd8(aZp());           SetNZ(y); c = 3; break;
        case 0xB4: y = Rd8(aZpX());          SetNZ(y); c = 4; break;
        case 0xAC: y = Rd8(aAbs());          SetNZ(y); c = 4; break;
        case 0xBC: c = 4; y = Rd8(aAbsX(true, c)); SetNZ(y); break;

        // ---- STA / STX / STY ----
        case 0x85: Wr8(aZp(),  a); c = 3; break;
        case 0x95: Wr8(aZpX(), a); c = 4; break;
        case 0x8D: Wr8(aAbs(), a); c = 4; break;
        case 0x9D: { int d = 0; Wr8(aAbsX(false, d), a); c = 5; break; }
        case 0x99: { int d = 0; Wr8(aAbsY(false, d), a); c = 5; break; }
        case 0x81: Wr8(aIndX(), a); c = 6; break;
        case 0x91: { int d = 0; Wr8(aIndY(false, d), a); c = 6; break; }

        case 0x86: Wr8(aZp(),  x); c = 3; break;
        case 0x96: Wr8(aZpY(), x); c = 4; break;
        case 0x8E: Wr8(aAbs(), x); c = 4; break;

        case 0x84: Wr8(aZp(),  y); c = 3; break;
        case 0x94: Wr8(aZpX(), y); c = 4; break;
        case 0x8C: Wr8(aAbs(), y); c = 4; break;

        // ---- ASL / LSR / ROL / ROR (A 与内存) ----
        case 0x0A: p = (u8)((p & ~F_C) | (a >> 7)); a <<= 1; SetNZ(a); break;
        case 0x4A: p = (u8)((p & ~F_C) | (a & 1));  a >>= 1; SetNZ(a); break;
        case 0x2A: { const u8 oc = p & F_C; p = (u8)((p & ~F_C) | (a >> 7)); a = (u8)((a << 1) | oc); SetNZ(a); break; }
        case 0x6A: { const u8 oc = p & F_C; p = (u8)((p & ~F_C) | (a & 1));  a = (u8)((a >> 1) | (oc << 7)); SetNZ(a); break; }

        case 0x06: case 0x16: case 0x0E: case 0x1E: {
            int d = 0;
            const u16 ea = (op == 0x06) ? aZp() : (op == 0x16) ? aZpX() : (op == 0x0E) ? aAbs() : aAbsX(false, d);
            u8 v = Rd8(ea); Wr8(ea, v); p = (u8)((p & ~F_C) | (v >> 7)); v <<= 1; Wr8(ea, v); SetNZ(v);
            c = (op == 0x06) ? 5 : (op == 0x1E) ? 7 : 6; break;
        }
        case 0x46: case 0x56: case 0x4E: case 0x5E: {
            int d = 0;
            const u16 ea = (op == 0x46) ? aZp() : (op == 0x56) ? aZpX() : (op == 0x4E) ? aAbs() : aAbsX(false, d);
            u8 v = Rd8(ea); Wr8(ea, v); p = (u8)((p & ~F_C) | (v & 1)); v >>= 1; Wr8(ea, v); SetNZ(v);
            c = (op == 0x46) ? 5 : (op == 0x5E) ? 7 : 6; break;
        }
        case 0x26: case 0x36: case 0x2E: case 0x3E: {
            int d = 0;
            const u16 ea = (op == 0x26) ? aZp() : (op == 0x36) ? aZpX() : (op == 0x2E) ? aAbs() : aAbsX(false, d);
            u8 v = Rd8(ea); Wr8(ea, v); const u8 oc = p & F_C; p = (u8)((p & ~F_C) | (v >> 7)); v = (u8)((v << 1) | oc); Wr8(ea, v); SetNZ(v);
            c = (op == 0x26) ? 5 : (op == 0x3E) ? 7 : 6; break;
        }
        case 0x66: case 0x76: case 0x6E: case 0x7E: {
            int d = 0;
            const u16 ea = (op == 0x66) ? aZp() : (op == 0x76) ? aZpX() : (op == 0x6E) ? aAbs() : aAbsX(false, d);
            u8 v = Rd8(ea); Wr8(ea, v); const u8 oc = p & F_C; p = (u8)((p & ~F_C) | (v & 1)); v = (u8)((v >> 1) | (oc << 7)); Wr8(ea, v); SetNZ(v);
            c = (op == 0x66) ? 5 : (op == 0x7E) ? 7 : 6; break;
        }

        // ---- INC / DEC 内存（R1884: NMOS 6510 真机 RMW 先写旧值再写新值，确保 ASL/INC/DEC $D019 清 VIC 中断）----
        case 0xE6: case 0xF6: case 0xEE: case 0xFE: {
            int d = 0;
            const u16 ea = (op == 0xE6) ? aZp() : (op == 0xF6) ? aZpX() : (op == 0xEE) ? aAbs() : aAbsX(false, d);
            const u8 oldV = Rd8(ea); Wr8(ea, oldV); const u8 v = (u8)(oldV + 1); Wr8(ea, v); SetNZ(v);
            c = (op == 0xE6) ? 5 : (op == 0xFE) ? 7 : 6; break;
        }
        case 0xC6: case 0xD6: case 0xCE: case 0xDE: {
            int d = 0;
            const u16 ea = (op == 0xC6) ? aZp() : (op == 0xD6) ? aZpX() : (op == 0xCE) ? aAbs() : aAbsX(false, d);
            const u8 oldV = Rd8(ea); Wr8(ea, oldV); const u8 v = (u8)(oldV - 1); Wr8(ea, v); SetNZ(v);
            c = (op == 0xC6) ? 5 : (op == 0xDE) ? 7 : 6; break;
        }

        // ---- 未定义/非法操作码最小兼容（JAM/KIL 停机，其余 NOP 步过）----
        case 0x02: case 0x12: case 0x22: case 0x32: case 0x42: case 0x52:
        case 0x62: case 0x72: case 0x92: case 0xB2: case 0xD2: case 0xF2:
            halted = true; c = 2; break;
        default:
            c = 2; break;
    }

    cycles += (u64)c;
    return (int)(cycles - cycStart);
}

void C64::RenderFrame()
{
    // R1884: 完整 VIC-II 320×200 五模式背景渲染 + 8 枚硬件精灵（单色/多色/2x拉伸/背景优先级）
    static const u16 kPal565[16] = {
        0x0000, 0xFFFF, 0x81C6, 0x7559, 0x8A33, 0x5549, 0x4192, 0xBF4D,
        0x8A85, 0x5200, 0xB34C, 0x52AA, 0x7BEF, 0x9F71, 0x7B59, 0xAD55
    };
    const bool den = (vicRegs[0x11] & 0x10u) != 0;
    if (!den) {
        const u16 brd = kPal565[vicRegs[0x20] & 0x0Fu];
        for (int i = 0; i < kScreenW * kScreenH; i++) fbC64[i] = brd;
        return;
    }

    const u16 vicBank = (u16)((3u - (u32)(cia2.pra & 3u)) << 14);
    auto vicRd = [&](u16 off) -> u8 {
        const u16 addr = (u16)(vicBank + (off & 0x3FFFu));
        if ((addr >= 0x1000u && addr < 0x2000u) || (addr >= 0x9000u && addr < 0xA000u)) {
            return charRom[addr & 0x0FFFu];
        }
        return ram[addr];
    };

    const bool bmm = (vicRegs[0x11] & 0x20u) != 0;
    const bool ecm = (vicRegs[0x11] & 0x40u) != 0;
    const bool mcm = (vicRegs[0x16] & 0x10u) != 0;
    const u16 scrOff = (u16)(((vicRegs[0x18] >> 4) & 0x0Fu) * 0x0400u);
    const u16 chrOff = (u16)(((vicRegs[0x18] >> 1) & 0x07u) * 0x0800u);
    const u16 bmpOff = (u16)((vicRegs[0x18] & 0x08u) ? 0x2000u : 0x0000u);

    const u8 bg0 = (u8)(vicRegs[0x21] & 0x0Fu);
    const u8 bg1 = (u8)(vicRegs[0x22] & 0x0Fu);
    const u8 bg2 = (u8)(vicRegs[0x23] & 0x0Fu);
    const u8 bg3 = (u8)(vicRegs[0x24] & 0x0Fu);
    const u8 bgArr[4] = { bg0, bg1, bg2, bg3 };

    static u8 fgMask[kScreenW * kScreenH];

    for (int cy = 0; cy < 25; cy++) {
        for (int cx = 0; cx < 40; cx++) {
            const int cell = cy * 40 + cx;
            const u8 scrByte = vicRd((u16)(scrOff + cell));
            const u8 colByte = (u8)(colorRam[cell] & 0x0Fu);
            for (int r = 0; r < 8; r++) {
                const int py = cy * 8 + r;
                const int rowOff = py * kScreenW + cx * 8;
                if (bmm) {
                    const u8 bits = vicRd((u16)(bmpOff + cell * 8 + r));
                    if (mcm) {
                        // 多色位图模式（160×200 双宽 2bpp）
                        const u8 pal4[4] = { bg0, (u8)((scrByte >> 4) & 0x0Fu), (u8)(scrByte & 0x0Fu), colByte };
                        for (int k = 0; k < 4; k++) {
                            const u8 p2 = (u8)((bits >> (6 - k * 2)) & 3u);
                            const u16 c16 = kPal565[pal4[p2]];
                            const u8 isFg = (p2 >= 2u) ? 1u : 0u;
                            fbC64[rowOff + k * 2]     = c16;
                            fbC64[rowOff + k * 2 + 1] = c16;
                            fgMask[rowOff + k * 2]     = isFg;
                            fgMask[rowOff + k * 2 + 1] = isFg;
                        }
                    } else {
                        // 标准高分位图模式（320×200 1bpp）
                        const u16 cFg = kPal565[(scrByte >> 4) & 0x0Fu];
                        const u16 cBg = kPal565[scrByte & 0x0Fu];
                        for (int b = 0; b < 8; b++) {
                            const bool set = ((bits >> (7 - b)) & 1u) != 0;
                            fbC64[rowOff + b]  = set ? cFg : cBg;
                            fgMask[rowOff + b] = set ? 1u : 0u;
                        }
                    }
                } else {
                    const u8 chIdx = ecm ? (u8)(scrByte & 0x3Fu) : scrByte;
                    const u8 bits = vicRd((u16)(chrOff + (u16)chIdx * 8u + r));
                    if (mcm && !ecm && (colByte & 0x08u)) {
                        // 多色文本模式（4×8 双宽四色：00=D021, 01=D022, 10=D023, 11=colorRam&7）
                        const u8 pal4[4] = { bg0, bg1, bg2, (u8)(colByte & 0x07u) };
                        for (int k = 0; k < 4; k++) {
                            const u8 p2 = (u8)((bits >> (6 - k * 2)) & 3u);
                            const u16 c16 = kPal565[pal4[p2]];
                            const u8 isFg = (p2 >= 2u) ? 1u : 0u;
                            fbC64[rowOff + k * 2]     = c16;
                            fbC64[rowOff + k * 2 + 1] = c16;
                            fgMask[rowOff + k * 2]     = isFg;
                            fgMask[rowOff + k * 2 + 1] = isFg;
                        }
                    } else {
                        // 标准文本 / 扩展背景色文本（ECM）
                        const u16 cFg = kPal565[mcm ? (colByte & 0x07u) : colByte];
                        const u16 cBg = kPal565[ecm ? bgArr[(scrByte >> 6) & 3u] : bg0];
                        for (int b = 0; b < 8; b++) {
                            const bool set = ((bits >> (7 - b)) & 1u) != 0;
                            fbC64[rowOff + b]  = set ? cFg : cBg;
                            fgMask[rowOff + b] = set ? 1u : 0u;
                        }
                    }
                }
            }
        }
    }

    // 8 枚 VIC-II 硬件精灵（按 7..0 逆序叠画以保证低号优先）
    const u8 sprEn = vicRegs[0x15];
    if (sprEn) {
        const u8 xMsb  = vicRegs[0x10];
        const u8 yExp  = vicRegs[0x17];
        const u8 bgPri = vicRegs[0x1B];
        const u8 sprMc = vicRegs[0x1C];
        const u8 xExp  = vicRegs[0x1D];
        const u16 mc0  = kPal565[vicRegs[0x25] & 0x0Fu];
        const u16 mc1  = kPal565[vicRegs[0x26] & 0x0Fu];
        for (int s = 7; s >= 0; s--) {
            const u8 bit = (u8)(1u << s);
            if ((sprEn & bit) == 0) continue;
            const int sx = (int)vicRegs[s * 2] + ((xMsb & bit) ? 256 : 0) - 24;
            const int sy = (int)vicRegs[s * 2 + 1] - 50;
            const bool xe = (xExp & bit) != 0;
            const bool ye = (yExp & bit) != 0;
            const bool mc = (sprMc & bit) != 0;
            const bool behind = (bgPri & bit) != 0;
            const u16 sCol = kPal565[vicRegs[0x27 + s] & 0x0Fu];
            const u8 ptr = vicRd((u16)(scrOff + 0x03F8u + s));
            const u16 base = (u16)((u32)ptr * 64u);
            const int hOut = ye ? 42 : 21;
            const int wOut = xe ? 48 : 24;
            for (int dy = 0; dy < hOut; dy++) {
                const int py = sy + dy;
                if (py < 0 || py >= kScreenH) continue;
                const int srcRow = ye ? (dy >> 1) : dy;
                const u8 b0 = vicRd((u16)(base + srcRow * 3 + 0));
                const u8 b1 = vicRd((u16)(base + srcRow * 3 + 1));
                const u8 b2 = vicRd((u16)(base + srcRow * 3 + 2));
                const u32 rowBits = ((u32)b0 << 16) | ((u32)b1 << 8) | (u32)b2;
                if (rowBits == 0u) continue;
                for (int dx = 0; dx < wOut; dx++) {
                    const int px = sx + dx;
                    if (px < 0 || px >= kScreenW) continue;
                    if (behind && fgMask[py * kScreenW + px]) continue;
                    const int srcX = xe ? (dx >> 1) : dx;
                    if (mc) {
                        const int pairIdx = srcX >> 1;
                        const u8 p2 = (u8)((rowBits >> (22 - pairIdx * 2)) & 3u);
                        if (p2 == 0u) continue;
                        fbC64[py * kScreenW + px] = (p2 == 1u) ? mc0 : (p2 == 2u ? sCol : mc1);
                    } else {
                        if (((rowBits >> (23 - srcX)) & 1u) == 0u) continue;
                        fbC64[py * kScreenW + px] = sCol;
                    }
                }
            }
        }
    }
}

void C64::RunFrame()
{
    auto tickCia = [](Cia& c, int cyc) {
        if (c.cra & 0x01u) {
            if (c.ta <= (u16)cyc) {
                c.icrData |= 0x01u;
                if (c.icrMask & 0x01u) c.icrData |= 0x80u;
                c.ta = c.taLatch ? c.taLatch : 0xFFFFu;
                if (c.cra & 0x08u) c.cra &= (u8)~0x01u;
            } else {
                c.ta = (u16)(c.ta - (u16)cyc);
            }
        }
        if (c.crb & 0x01u) {
            if (c.tb <= (u16)cyc) {
                c.icrData |= 0x02u;
                if (c.icrMask & 0x02u) c.icrData |= 0x80u;
                c.tb = c.tbLatch ? c.tbLatch : 0xFFFFu;
                if (c.crb & 0x08u) c.crb &= (u8)~0x01u;
            } else {
                c.tb = (u16)(c.tb - (u16)cyc);
            }
        }
    };

    for (int line = 0; line < kLinesPerFrame; line++) {
        rasterLine = (u16)line;
        if (rasterLine == rasterCmp) vicIrqFlag |= 0x01;
        tickCia(cia1, kCyclesPerLine);
        tickCia(cia2, kCyclesPerLine);
        irqLine = ((vicIrqFlag & vicIrqMask & 0x0F) != 0) || ((cia1.icrData & cia1.icrMask & 0x1F) != 0);
        int rem = kCyclesPerLine;
        while (rem > 0) rem -= StepCpu();
    }

    // R1884: 3 声道 SID 波形音频合成（44100Hz / 50Hz = 882 对/帧）
    const int masterVol = (int)(sidRegs[0x18] & 0x0Fu);
    for (int s = 0; s < 882; s++) {
        int mix = 0;
        if (masterVol > 0) {
            for (int v = 0; v < 3; v++) {
                const int b = v * 7;
                const u8 ctrl = sidRegs[b + 4];
                if ((ctrl & 0x01u) == 0u) continue;   // GATE 关
                const u32 freq = (u32)sidRegs[b] | ((u32)sidRegs[b + 1] << 8);
                if (freq == 0u) continue;
                const u32 prevPh = s_c64SidPhase[v];
                s_c64SidPhase[v] = (prevPh + freq * 22u) & 0xFFFFFFu;
                const u32 top12 = (s_c64SidPhase[v] >> 12) & 0xFFFu;
                int wave = 0;
                if (ctrl & 0x10u) {                   // 三角波
                    const u32 t = (top12 & 0x800u) ? (0xFFFu - top12) : top12;
                    wave = (int)(t << 1) - 2048;
                } else if (ctrl & 0x20u) {            // 锯齿波
                    wave = (int)top12 - 2048;
                } else if (ctrl & 0x40u) {            // 矩形脉冲波
                    const u32 pw = (u32)sidRegs[b + 2] | (((u32)sidRegs[b + 3] & 0x0Fu) << 8);
                    wave = (top12 >= pw) ? 2047 : -2048;
                } else if (ctrl & 0x80u) {            // 噪声 LFSR
                    if (((prevPh ^ s_c64SidPhase[v]) & 0x080000u) != 0u) {
                        u32 r = s_c64SidLfsr[v];
                        const u32 bit = ((r >> 22) ^ (r >> 17)) & 1u;
                        s_c64SidLfsr[v] = ((r << 1) | bit) & 0x7FFFFFu;
                    }
                    wave = (int)((s_c64SidLfsr[v] >> 11) & 0xFFFu) - 2048;
                }
                mix += wave;
            }
        }
        int out = (mix * masterVol) / 16;
        if (out > 32767) out = 32767;
        if (out < -32768) out = -32768;
        const int idx = (sndWr & 4095) * 2;
        sndOut[idx] = (short)out;
        sndOut[idx + 1] = (short)out;
        sndWr = (sndWr + 1) & 4095;
        sndTotal++;
    }

    RenderFrame();
    frameCount++;
}

// ---- 确定性状态序列化 ----
static void C64PutU8(std::vector<u8>& o, u8 v)   { o.push_back(v); }
static void C64PutU16(std::vector<u8>& o, u16 v) { o.push_back((u8)v); o.push_back((u8)(v >> 8)); }
static void C64PutU64(std::vector<u8>& o, u64 v) { for (int i = 0; i < 8; i++) o.push_back((u8)(v >> (i * 8))); }
static bool C64GetU8(const std::vector<u8>& in, size_t& pos, u8& v) {
    if (pos >= in.size()) return false;
    v = in[pos++]; return true;
}
static bool C64GetU16(const std::vector<u8>& in, size_t& pos, u16& v) {
    if (pos + 2 > in.size()) return false;
    v = (u16)(in[pos] | ((u16)in[pos + 1] << 8)); pos += 2; return true;
}
static bool C64GetU64(const std::vector<u8>& in, size_t& pos, u64& v) {
    if (pos + 8 > in.size()) return false;
    v = 0; for (int i = 0; i < 8; i++) v |= ((u64)in[pos + i] << (i * 8)); pos += 8; return true;
}

bool C64::SaveState(std::vector<u8>& out) const
{
    out.clear();
    out.reserve(0x11000);
    // 魔数 + 版本
    out.insert(out.end(), { 'C','6','4','S', 1, 0, 0, 0 });
    C64PutU8(out, a); C64PutU8(out, x); C64PutU8(out, y); C64PutU8(out, sp); C64PutU8(out, p);
    C64PutU16(out, pc);
    C64PutU64(out, cycles); C64PutU64(out, instrCount); C64PutU64(out, frameCount);
    C64PutU8(out, (u8)((nmiLine ? 1 : 0) | (nmiPrev ? 2 : 0) | (nmiPending ? 4 : 0) | (irqLine ? 8 : 0) | (halted ? 16 : 0)));
    C64PutU8(out, cpuDir); C64PutU8(out, cpuPort);
    C64PutU16(out, rasterLine); C64PutU16(out, rasterCmp);
    C64PutU8(out, vicIrqFlag); C64PutU8(out, vicIrqMask);
    auto putCia = [&](const Cia& c) {
        C64PutU8(out, c.pra); C64PutU8(out, c.prb); C64PutU8(out, c.ddra); C64PutU8(out, c.ddrb);
        C64PutU16(out, c.ta); C64PutU16(out, c.taLatch); C64PutU16(out, c.tb); C64PutU16(out, c.tbLatch);
        C64PutU8(out, c.tod10); C64PutU8(out, c.todSec); C64PutU8(out, c.todMin); C64PutU8(out, c.todHr);
        C64PutU8(out, c.sdr); C64PutU8(out, c.icrData); C64PutU8(out, c.icrMask); C64PutU8(out, c.cra); C64PutU8(out, c.crb);
    };
    putCia(cia1); putCia(cia2);
    out.insert(out.end(), vicRegs, vicRegs + sizeof(vicRegs));
    out.insert(out.end(), sidRegs, sidRegs + sizeof(sidRegs));
    out.insert(out.end(), colorRam, colorRam + sizeof(colorRam));
    out.insert(out.end(), ram, ram + sizeof(ram));
    return true;
}

bool C64::LoadState(const std::vector<u8>& in)
{
    if (in.size() < 8 || in[0] != 'C' || in[1] != '6' || in[2] != '4' || in[3] != 'S' || in[4] != 1)
        return false;
    size_t pos = 8;
    u8 flags = 0;
    if (!C64GetU8(in, pos, a) || !C64GetU8(in, pos, x) || !C64GetU8(in, pos, y) ||
        !C64GetU8(in, pos, sp) || !C64GetU8(in, pos, p) || !C64GetU16(in, pos, pc) ||
        !C64GetU64(in, pos, cycles) || !C64GetU64(in, pos, instrCount) || !C64GetU64(in, pos, frameCount) ||
        !C64GetU8(in, pos, flags) || !C64GetU8(in, pos, cpuDir) || !C64GetU8(in, pos, cpuPort) ||
        !C64GetU16(in, pos, rasterLine) || !C64GetU16(in, pos, rasterCmp) ||
        !C64GetU8(in, pos, vicIrqFlag) || !C64GetU8(in, pos, vicIrqMask))
        return false;
    nmiLine = (flags & 1) != 0; nmiPrev = (flags & 2) != 0; nmiPending = (flags & 4) != 0;
    irqLine = (flags & 8) != 0; halted  = (flags & 16) != 0;
    auto getCia = [&](Cia& c) -> bool {
        return C64GetU8(in, pos, c.pra) && C64GetU8(in, pos, c.prb) && C64GetU8(in, pos, c.ddra) && C64GetU8(in, pos, c.ddrb) &&
               C64GetU16(in, pos, c.ta) && C64GetU16(in, pos, c.taLatch) && C64GetU16(in, pos, c.tb) && C64GetU16(in, pos, c.tbLatch) &&
               C64GetU8(in, pos, c.tod10) && C64GetU8(in, pos, c.todSec) && C64GetU8(in, pos, c.todMin) && C64GetU8(in, pos, c.todHr) &&
               C64GetU8(in, pos, c.sdr) && C64GetU8(in, pos, c.icrData) && C64GetU8(in, pos, c.icrMask) && C64GetU8(in, pos, c.cra) && C64GetU8(in, pos, c.crb);
    };
    if (!getCia(cia1) || !getCia(cia2)) return false;
    const size_t tail = sizeof(vicRegs) + sizeof(sidRegs) + sizeof(colorRam) + sizeof(ram);
    if (pos + tail > in.size()) return false;
    std::memcpy(vicRegs, in.data() + pos, sizeof(vicRegs));   pos += sizeof(vicRegs);
    std::memcpy(sidRegs, in.data() + pos, sizeof(sidRegs));   pos += sizeof(sidRegs);
    std::memcpy(colorRam, in.data() + pos, sizeof(colorRam)); pos += sizeof(colorRam);
    std::memcpy(ram, in.data() + pos, sizeof(ram));           pos += sizeof(ram);
    return true;
}
