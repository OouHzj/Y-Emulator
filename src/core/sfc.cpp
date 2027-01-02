// ============================================================================
// sfc.cpp —— ★ 第 106 轮：SFC（SNES）核心实现
//   65816 全指令集 + 24 位总线（LoROM/HiROM/SRAM）+ PPU（BG 0-3/7 + 精灵）
//   + GDMA/HDMA + 手柄（手动串读/自动读）+ 逐扫描线渲染。
// 规格出处：tools/ref/fullsnes.txt（nocash）。
// ============================================================================
#include "sfc.h"
#include "android_bridge.h"
#include <algorithm>

// ======================== 65816 操作码表 ========================
namespace {

enum Mode : u8 {
    M_IMP, M_ACC, M_IMM_M, M_IMM_X, M_IMM8, M_IMM16,
    M_DP, M_DPX, M_DPY, M_ABS, M_ABSX, M_ABSY,
    M_LONG, M_LONGX, M_DPL, M_DPLY, M_DPIN, M_DPINX, M_DPINY,
    M_SR, M_SRINY, M_REL8, M_REL16, M_BLOCK,
    M_JMPABS, M_JMPLONG, M_JSRABS, M_JSL, M_JMPIND, M_JMPINDX, M_JSRINDX, M_LONGIN
};

enum Kind : u8 {
    K_ORA, K_AND, K_EOR, K_ADC, K_SBC, K_CMP,
    K_LDA, K_LDX, K_LDY, K_STA, K_STX, K_STY, K_STZ,
    K_BIT, K_TSB, K_TRB, K_ASL, K_LSR, K_ROL, K_ROR, K_INC, K_DEC,
    K_CPX, K_CPY, K_BRANCH, K_BRK, K_COP, K_WDM, K_STP, K_WAI, K_NOP,
    K_CLC, K_SEC, K_CLI, K_SEI, K_CLD, K_SED, K_CLV,
    K_REP, K_SEP, K_XCE, K_XBA,
    K_TAX, K_TAY, K_TXA, K_TYA, K_TSX, K_TXS, K_TXY, K_TYX,
    K_TCD, K_TDC, K_TSC, K_TCS,
    K_PHP, K_PHA, K_PHX, K_PHY, K_PHB, K_PHK, K_PHD, K_PEI, K_PEA, K_PER,
    K_PLP, K_PLA, K_PLX, K_PLY, K_PLD, K_PLB,
    K_INX, K_INY, K_DEX, K_DEY,
    K_JMP, K_JML, K_JSR, K_JSL, K_RTS, K_RTL, K_RTI,
    K_MVN, K_MVP
};

struct OpInfo { u8 kind, mode; };

// 256 项操作码表（行 = 高 3 位操作族，列 = 低 5 位寻址模式）
static const OpInfo kOp[256] = {
    // 0x00: ORA / 特殊
    {K_BRK,M_IMP},{K_ORA,M_DPINX},{K_COP,M_IMM8},{K_ORA,M_SR},
    {K_TSB,M_DP},{K_ORA,M_DP},{K_ASL,M_DP},{K_ORA,M_DPL},
    {K_PHP,M_IMP},{K_ORA,M_IMM_M},{K_ASL,M_ACC},{K_PHD,M_IMP},
    {K_TSB,M_ABS},{K_ORA,M_ABS},{K_ASL,M_ABS},{K_ORA,M_LONG},
    {K_BRANCH,M_REL8},{K_ORA,M_DPINY},{K_ORA,M_DPIN},{K_ORA,M_SRINY},
    {K_TRB,M_DP},{K_ORA,M_DPX},{K_ASL,M_DPX},{K_ORA,M_DPLY},
    {K_CLC,M_IMP},{K_ORA,M_ABSY},{K_INC,M_ACC},{K_TCS,M_IMP},
    {K_TRB,M_ABS},{K_ORA,M_ABSX},{K_ASL,M_ABSX},{K_ORA,M_LONGX},
    // 0x20: AND
    {K_JSR,M_JSRABS},{K_AND,M_DPINX},{K_JSL,M_JSL},{K_AND,M_SR},
    {K_BIT,M_DP},{K_AND,M_DP},{K_ROL,M_DP},{K_AND,M_DPL},
    {K_PLP,M_IMP},{K_AND,M_IMM_M},{K_ROL,M_ACC},{K_PLD,M_IMP},
    {K_BIT,M_ABS},{K_AND,M_ABS},{K_ROL,M_ABS},{K_AND,M_LONG},
    {K_BRANCH,M_REL8},{K_AND,M_DPINY},{K_AND,M_DPIN},{K_AND,M_SRINY},
    {K_BIT,M_DPX},{K_AND,M_DPX},{K_ROL,M_DPX},{K_AND,M_DPLY},
    {K_SEC,M_IMP},{K_AND,M_ABSY},{K_DEC,M_ACC},{K_TSC,M_IMP},
    {K_BIT,M_ABSX},{K_AND,M_ABSX},{K_ROL,M_ABSX},{K_AND,M_LONGX},
    // 0x40: EOR
    {K_RTI,M_IMP},{K_EOR,M_DPINX},{K_WDM,M_IMM8},{K_EOR,M_SR},
    {K_MVP,M_BLOCK},{K_EOR,M_DP},{K_LSR,M_DP},{K_EOR,M_DPL},
    {K_PHA,M_IMP},{K_EOR,M_IMM_M},{K_LSR,M_ACC},{K_PHK,M_IMP},
    {K_JMP,M_JMPABS},{K_EOR,M_ABS},{K_LSR,M_ABS},{K_EOR,M_LONG},
    {K_BRANCH,M_REL8},{K_EOR,M_DPINY},{K_EOR,M_DPIN},{K_EOR,M_SRINY},
    {K_MVN,M_BLOCK},{K_EOR,M_DPX},{K_LSR,M_DPX},{K_EOR,M_DPLY},
    {K_CLI,M_IMP},{K_EOR,M_ABSY},{K_PHY,M_IMP},{K_TCD,M_IMP},
    {K_JML,M_JMPLONG},{K_EOR,M_ABSX},{K_LSR,M_ABSX},{K_EOR,M_LONGX},
    // 0x60: ADC
    {K_RTS,M_IMP},{K_ADC,M_DPINX},{K_PER,M_REL16},{K_ADC,M_SR},
    {K_STZ,M_DP},{K_ADC,M_DP},{K_ROR,M_DP},{K_ADC,M_DPL},
    {K_PLA,M_IMP},{K_ADC,M_IMM_M},{K_ROR,M_ACC},{K_RTL,M_IMP},
    {K_JMP,M_JMPIND},{K_ADC,M_ABS},{K_ROR,M_ABS},{K_ADC,M_LONG},
    {K_BRANCH,M_REL8},{K_ADC,M_DPINY},{K_ADC,M_DPIN},{K_ADC,M_SRINY},
    {K_STZ,M_DPX},{K_ADC,M_DPX},{K_ROR,M_DPX},{K_ADC,M_DPLY},
    {K_SEI,M_IMP},{K_ADC,M_ABSY},{K_PLY,M_IMP},{K_TDC,M_IMP},
    {K_JMP,M_JMPINDX},{K_ADC,M_ABSX},{K_ROR,M_ABSX},{K_ADC,M_LONGX},
    // 0x80: STA
    {K_BRANCH,M_REL8},{K_STA,M_DPINX},{K_BRANCH,M_REL16},{K_STA,M_SR},
    {K_STY,M_DP},{K_STA,M_DP},{K_STX,M_DP},{K_STA,M_DPL},
    {K_DEY,M_IMP},{K_BIT,M_IMM_M},{K_TXA,M_IMP},{K_PHB,M_IMP},
    {K_STY,M_ABS},{K_STA,M_ABS},{K_STX,M_ABS},{K_STA,M_LONG},
    {K_BRANCH,M_REL8},{K_STA,M_DPINY},{K_STA,M_DPIN},{K_STA,M_SRINY},
    {K_STY,M_DPX},{K_STA,M_DPX},{K_STX,M_DPY},{K_STA,M_DPLY},
    {K_TYA,M_IMP},{K_STA,M_ABSY},{K_TXS,M_IMP},{K_TXY,M_IMP},
    {K_STZ,M_ABS},{K_STA,M_ABSX},{K_STZ,M_ABSX},{K_STA,M_LONGX},
    // 0xA0: LDA / LDX / LDY
    {K_LDY,M_IMM_X},{K_LDA,M_DPINX},{K_LDX,M_IMM_X},{K_LDA,M_SR},
    {K_LDY,M_DP},{K_LDA,M_DP},{K_LDX,M_DP},{K_LDA,M_DPL},
    {K_TAY,M_IMP},{K_LDA,M_IMM_M},{K_TAX,M_IMP},{K_PLB,M_IMP},
    {K_LDY,M_ABS},{K_LDA,M_ABS},{K_LDX,M_ABS},{K_LDA,M_LONG},
    {K_BRANCH,M_REL8},{K_LDA,M_DPINY},{K_LDA,M_DPIN},{K_LDA,M_SRINY},
    {K_LDY,M_DPX},{K_LDA,M_DPX},{K_LDX,M_DPY},{K_LDA,M_DPLY},
    {K_CLV,M_IMP},{K_LDA,M_ABSY},{K_TSX,M_IMP},{K_TYX,M_IMP},
    {K_LDY,M_ABSX},{K_LDA,M_ABSX},{K_LDX,M_ABSY},{K_LDA,M_LONGX},
    // 0xC0: CMP / CPX / CPY
    {K_CPY,M_IMM_X},{K_CMP,M_DPINX},{K_REP,M_IMM8},{K_CMP,M_SR},
    {K_CPY,M_DP},{K_CMP,M_DP},{K_DEC,M_DP},{K_CMP,M_DPL},
    {K_INY,M_IMP},{K_CMP,M_IMM_M},{K_DEX,M_IMP},{K_WAI,M_IMP},
    {K_CPY,M_ABS},{K_CMP,M_ABS},{K_DEC,M_ABS},{K_CMP,M_LONG},
    {K_BRANCH,M_REL8},{K_CMP,M_DPINY},{K_CMP,M_DPIN},{K_CMP,M_SRINY},
    {K_PEI,M_DP},{K_CMP,M_DPX},{K_DEC,M_DPX},{K_CMP,M_DPLY},
    {K_CLD,M_IMP},{K_CMP,M_ABSY},{K_PHX,M_IMP},{K_STP,M_IMP},
    {K_JML,M_LONGIN},{K_CMP,M_ABSX},{K_DEC,M_ABSX},{K_CMP,M_LONGX},
    // 0xE0: SBC / CPX / INC
    {K_CPX,M_IMM_X},{K_SBC,M_DPINX},{K_SEP,M_IMM8},{K_SBC,M_SR},
    {K_CPX,M_DP},{K_SBC,M_DP},{K_INC,M_DP},{K_SBC,M_DPL},
    {K_INX,M_IMP},{K_SBC,M_IMM_M},{K_NOP,M_IMP},{K_XBA,M_IMP},
    {K_CPX,M_ABS},{K_SBC,M_ABS},{K_INC,M_ABS},{K_SBC,M_LONG},
    {K_BRANCH,M_REL8},{K_SBC,M_DPINY},{K_SBC,M_DPIN},{K_SBC,M_SRINY},
    {K_PEA,M_IMM16},{K_SBC,M_DPX},{K_INC,M_DPX},{K_SBC,M_DPLY},
    {K_SED,M_IMP},{K_SBC,M_ABSY},{K_PLX,M_IMP},{K_XCE,M_IMP},
    {K_JSR,M_JSRINDX},{K_SBC,M_ABSX},{K_INC,M_ABSX},{K_SBC,M_LONGX},
};

// 每条指令的模式附加周期
static inline int ModeCycles(int m)
{
    switch (m) {
    case M_DP: return 1;
    case M_DPX: case M_DPY: return 2;
    case M_ABS: case M_ABSX: case M_ABSY: return 2;
    case M_LONG: case M_LONGX: return 3;
    case M_DPL: case M_DPLY: return 4;
    case M_DPIN: case M_DPINY: return 3;
    case M_DPINX: return 4;
    case M_SR: return 2;
    case M_SRINY: return 5;
    case M_BLOCK: return 5;
    case M_REL16: return 2;
    case M_IMM16: return 2;
    case M_JMPABS: return 1;
    case M_JMPLONG: return 2;
    case M_JSRABS: return 4;
    case M_JSL: return 6;
    case M_JMPIND: return 3;
    case M_JMPINDX: return 4;
    case M_JSRINDX: return 6;
    case M_LONGIN: return 4;
    default: return 0;
    }
}

static inline bool IsWriteMode(int m) { return m == M_DP || m == M_DPX || m == M_DPY || m == M_ABS || m == M_ABSX || m == M_ABSY || m == M_LONG || m == M_LONGX || m == M_DPL || m == M_DPLY; }
static inline bool IsIndexedWrite(int m) { return m == M_DPX || m == M_DPY || m == M_ABSX || m == M_ABSY || m == M_LONGX; }

} // namespace

// ======================== 卡带加载 / 复位 ========================
bool SFC::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "SFC: 打不开 " + path; return false; }
    rom.clear();
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    fclose(f);
    if (rom.size() % 0x8000 == 512) rom.erase(rom.begin(), rom.begin() + 512);  // 去掉 copier 头
    romPath = path;

    // 头判定：LoROM @ 0x7FC0、HiROM @ 0xFFC0；校验和、映射字节（+0x15）与复位向量（+0x3C）联合打分
    auto score = [&](size_t h, bool expectHi) -> int {
        if (h + 0x40 > rom.size()) return -100;
        int s = 0;
        u16 ck = (u16)(rom[h + 0x1C] | (rom[h + 0x1D] << 8));
        u16 cp = (u16)(rom[h + 0x1E] | (rom[h + 0x1F] << 8));
        if ((u16)(ck ^ cp) == 0xFFFF) s += 4;
        u8 map = rom[h + 0x15] & 0x0F;
        if (!expectHi && (map == 0x00 || map == 0x02 || map == 0x03)) s += 2;   // LoROM / S-DD1 / SA-1
        if (expectHi  && (map == 0x01 || map == 0x05)) s += 2;                  // HiROM / ExHiROM
        u16 rv = (u16)(rom[h + 0x3C] | (rom[h + 0x3D] << 8));
        if (rv >= 0x8000 && rv != 0xFFFF) s += 2;
        return s;
    };
    int sl = score(0x7FC0, false), sh = score(0xFFC0, true);
    int sex = (rom.size() > 0x400000u) ? score(0x40FFC0, true) : -100;
    hiRom = (sh > sl) || (sex > sl && sex >= sh);
    size_t h = (hiRom && rom.size() > 0x400000u && sex >= sh) ? 0x40FFC0
             : (hiRom ? (rom.size() >= 0x10000 ? 0xFFC0 : 0x7FC0) : 0x7FC0);
    if (hiRom && rom.size() < 0x10000) hiRom = false;
    if (h + 0x30 <= rom.size()) {
        char t[22] = {0};
        for (int i = 0; i < 21; i++) { char ch = (char)rom[h + i]; t[i] = (ch >= 32 && ch < 127) ? ch : ' '; }
        title.clear();
        for (int i = 20; i >= 0 && t[i] == ' '; i--) t[i] = 0;
        title = t;
        if (title.empty()) title = hiRom ? "SFC HiROM" : "SFC LoROM";
        int sr = rom[h + 0x18] & 0x0F;
        sramSize = (sr == 0) ? 0 : (1 << sr) * 1024;
        if (sramSize > (int)sizeof(sram)) sramSize = sizeof(sram);
    } else {
        title = "SFC";
        sramSize = 0x2000;
    }

    // ★ 第 117 轮：ROM 加载后自动尝试同名 .sav（真游戏靠它续档）
    memset(sram, 0, sizeof(sram));
    {
        const std::string sav = DefaultSavPath(path);
        if (LoadSRAM(sav)) LOGI("SFC: 已载入存档 %s（%d 字节）", sav.c_str(), sramSize);
    }
    return true;
}

// ======================== 即时存档（★ 第 118 轮）=======================
// 序列化口径：
//   · 只存**可变**状态：CPU 寄存器 / WRAM / SRAM / VRAM / CGRAM / OAM / PPU 寄存器 /
//     DMA 通道 / 手柄 / 乘法除法 / 时序 / APU（SPC700 + DSP 寄存器）；
//   · ROM 不入档（视为不可变），但读档时校验 ROM 尺寸一致；
//   · 音频环形缓冲不入档（几毫秒的样本，读档后重新填充即可）。
bool SFC::SerializeState(std::vector<u8>& buf, bool saving)
{
    size_t pos = 0;
    auto need = [&](size_t n) { return pos + n <= buf.size(); };
    auto blk = [&](void* ptr, size_t n) -> bool {
        if (saving) { const u8* p = (const u8*)ptr; buf.insert(buf.end(), p, p + n); return true; }
        if (!need(n)) return false;
        memcpy(ptr, buf.data() + pos, n); pos += n; return true;
    };
    auto f32 = [&](auto* v) -> bool { return blk(v, sizeof(*v)); };

    if (saving) { buf.clear(); buf.push_back(0x53); buf.push_back(0x46); buf.push_back(0x43); buf.push_back(0x02); }   // R1380: v2
    else {
        if (buf.size() < 4 || buf[0] != 0x53 || buf[1] != 0x46 || buf[2] != 0x43 || buf[3] != 0x02) return false;
        pos = 4;
    }

    // ---- 卡带尺寸校验 ----
    u32 romSize = (u32)rom.size();
    if (!blk(&romSize, 4)) return false;
    if (!saving && romSize != (u32)rom.size()) return false;

    // ---- CPU ----
    if (!f32(&c) || !f32(&x) || !f32(&y) || !f32(&sp) || !f32(&d) || !f32(&pc) ||
        !f32(&pbr) || !f32(&dbr) || !f32(&p) || !f32(&e) || !f32(&cyc) || !f32(&frame) ||
        !f32(&stopped) || !f32(&waiting) || !f32(&nmiPending) || !f32(&irqPending) ||
        !f32(&nmiFlag) || !f32(&irqFlag) || !f32(&nmitimen)) return false;

    // ---- 内存 ----
    if (!blk(wram, sizeof(wram)) || !blk(sram, sizeof(sram))) return false;
    if (!f32(&sramSize) || !f32(&hiRom)) return false;

    // ---- PPU ----
    if (!blk(vram, sizeof(vram)) || !blk(cgram, sizeof(cgram)) || !blk(oam, sizeof(oam))) return false;
    u8* ppuB[] = { &inidisp, &obsel, &bgmode, &mosaic, &bg12nba, &bg34nba, &vmain,
                   &tm, &ts, &tmw, &tsw, &cgwsel, &cgadsub, &coldata, &setini, &m7sel,
                   &wbglog, &wobjlog, &stat77, &stat78, &memsel,
                   &cgAddr, &vramLatch, &m7latch };
    for (u8* q : ppuB) if (!f32(q)) return false;
    if (!f32(&wramPort)) return false;   // R1779: wramPort 升为 u32（17 位 WRAM 端口）
    bool* ppuBool[] = { &vramReadPending, &cgLatchHi, &oamLatchHi, &ophctHigh, &counterLatched };
    for (bool* q : ppuBool) if (!f32(q)) return false;
    u16* ppuW[] = { &vramAddr, &vramReadBuf, &cgLatch, &oamAddr,
                    &fixedColor, &htime, &vtime, &latchedH, &latchedV, &hCount, &vCount,
                    &m7a, &m7b, &m7c, &m7d };
    for (u16* q : ppuW) if (!f32(q)) return false;
    if (!f32(&oamLatch)) return false;   // oamLatch 是 u8
    if (!blk(bgsc, sizeof(bgsc)) || !blk(bghofs, sizeof(bghofs)) || !blk(bgvofs, sizeof(bgvofs)) ||
        !blk(scrollLatch, sizeof(scrollLatch)) || !blk(window, sizeof(window))) return false;
    if (!blk(&m7x, sizeof(m7x)) || !blk(&m7y, sizeof(m7y)) ||
        !blk(&m7hofs, sizeof(m7hofs)) || !blk(&m7vofs, sizeof(m7vofs))) return false;

    // ---- DMA ----
    if (!blk(dma, sizeof(dma)) || !f32(&mdmaen) || !f32(&hdmaen)) return false;

    // ---- 输入 / 乘除 / 时序 ----
    if (!f32(&padState) || !f32(&joy1) || !f32(&joy2) || !f32(&joySer1) || !f32(&joySer2) || !f32(&joyStrobe)) return false;
    if (!f32(&wrmpya) || !f32(&wrmpyb) || !f32(&wrdividend) || !f32(&wrdivisor) || !f32(&rddiv) || !f32(&rdmpy)) return false;
    if (!f32(&curLine) || !f32(&inVblank) || !f32(&frameStart) || !f32(&apuTargetCyc)) return false;

    // ---- APU（SPC700 + DSP）----
    SPC700& a = apu;
    if (!f32(&a.a) || !f32(&a.x) || !f32(&a.y) || !f32(&a.sp) || !f32(&a.psw) || !f32(&a.pc)) return false;
    if (!f32(&a.cyc) || !f32(&a.stopped) || !f32(&a.sleeping)) return false;
    if (!blk(a.ram, sizeof(a.ram))) return false;
    if (!blk(a.dspReg, sizeof(a.dspReg)) || !blk(a.aux, sizeof(a.aux)) ||
        !blk(a.tDiv, sizeof(a.tDiv)) || !blk(a.tOut, sizeof(a.tOut))) return false;
    if (!blk(a.tCount, sizeof(a.tCount)) || !blk(a.tAcc, sizeof(a.tAcc)) || !blk(a.tEnabled, sizeof(a.tEnabled))) return false;
    if (!f32(&a.testReg) || !f32(&a.control) || !f32(&a.dspAddr)) return false;
    if (!blk(a.mainToApu, sizeof(a.mainToApu)) || !blk(a.apuToMain, sizeof(a.apuToMain))) return false;
    if (!f32(&a.dspAcc)) return false;
    if (!blk(a.dsp.reg, sizeof(a.dsp.reg))) return false;
    for (int i = 0; i < 8; i++) {
        SDSP::Voice& vv = a.dsp.v[i];
        if (!f32(&vv.brrAddr) || !f32(&vv.brrNext) || !f32(&vv.loopAddr)) return false;
        if (!blk(vv.bufp, sizeof(vv.bufp))) return false;
        if (!f32(&vv.bufPos) || !f32(&vv.cur) || !f32(&vv.old) || !f32(&vv.older)) return false;
        if (!f32(&vv.frac) || !f32(&vv.env) || !f32(&vv.phase) || !f32(&vv.envCnt)) return false;
        if (!f32(&vv.keyedOn) || !f32(&vv.endx) || !f32(&vv.lastOut)) return false;
    }
    if (!f32(&a.dsp.noiseLfsr) || !f32(&a.dsp.noiseCnt) || !f32(&a.dsp.noiseLevel)) return false;
    if (!f32(&a.dsp.echoPtr) || !blk(a.dsp.echoHist, sizeof(a.dsp.echoHist)) || !f32(&a.dsp.echoIdx)) return false;

        // ★ R1380：玩家 2 手柄串行位 + 隔行场极性
    if (!blk(&padState2, sizeof(padState2))) return false;
    if (!blk(&fieldParity, sizeof(fieldParity))) return false;
return true;
}

u64 SFC::FrameHash() const
{
    // FNV-1a over 帧缓冲（考卷用它判"同状态是否同画面"）
    u64 h = 1469598103934665603ull;
    const u8* p = (const u8*)fbSfc;
    for (size_t i = 0; i < sizeof(fbSfc); i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

// ======================== 电池存档（★ 第 117 轮）=======================
std::string SFC::DefaultSavPath(const std::string& romPath)
{
    // 与 ROM 同名、扩展名换 .sav（与 NDS/GBA/GB 的约定一致）
    size_t dot = romPath.find_last_of('.');
    size_t sl = romPath.find_last_of("/\\");
    if (dot == std::string::npos || (sl != std::string::npos && dot < sl))
        return romPath + ".sav";
    return romPath.substr(0, dot) + ".sav";
}

bool SFC::SaveSRAM(const std::string& path)
{
    const size_t want = (size_t)(sramSize > 0 ? sramSize : 0x2000);
    return want <= sizeof(sram) && yandroid::WriteFixedBatteryFile(path, sram, want);
}

bool SFC::LoadSRAM(const std::string& path)
{
    std::vector<u8> data;
    if (!yandroid::ReadBinaryFile(path, data)) return false;
    memcpy(sram, data.data(), std::min(data.size(), sizeof(sram)));
    return true;
}

void SFC::Reset(bool preserveSram)
{
    memset(wram, 0, sizeof(wram));
    if (!preserveSram) memset(sram, 0, sizeof(sram));
    c = x = y = 0; sp = 0x01FF; d = 0; pc = 0;
    pbr = dbr = 0; p = 0x34; e = true;
    stopped = waiting = false;
    nmiPending = irqPending = false;
    nmiFlag = irqFlag = false;
    nmitimen = 0;
    cyc = 0; frame = 0; curLine = 0; inVblank = false;

    memset(vram, 0, sizeof(vram));
    memset(cgram, 0, sizeof(cgram));
    memset(oam, 0, sizeof(oam));
    memset(fbSfc, 0, sizeof(fbSfc));
    inidisp = 0x80; obsel = 0; bgmode = 0; mosaic = 0;
    memset(bgsc, 0, sizeof(bgsc)); bg12nba = bg34nba = 0;
    memset(bghofs, 0, sizeof(bghofs)); memset(bgvofs, 0, sizeof(bgvofs));
    memset(scrollLatch, 0, sizeof(scrollLatch));
    vmain = 0; vramAddr = 0; vramLatch = 0; vramReadBuf = 0; vramReadPending = false;
    cgAddr = 0; cgLatch = 0; cgLatchHi = false;
    oamAddr = 0; oamLatch = 0; oamLatchHi = false;
    tm = ts = tmw = tsw = 0; cgwsel = cgadsub = coldata = 0; fixedColor = 0; setini = 0;
    m7sel = 0; m7a = m7b = m7c = m7d = 0; m7x = m7y = m7hofs = m7vofs = 0; m7latch = 0;
    memset(window, 0, sizeof(window)); wbglog = wobjlog = 0;
    stat77 = stat78 = 0; wramPort = 0; memsel = 0; hCount = vCount = 0;
    memset(dma, 0, sizeof(dma)); mdmaen = hdmaen = 0;
    padState = 0; joy1 = joy2 = 0; joySer1 = joySer2 = 0; joyStrobe = 0;
    wrmpya = wrmpyb = 0; wrdividend = 0; wrdivisor = 0; rddiv = rdmpy = 0;

    // ★ 第 108 轮：APU 复位（SPC700 从 IPL 引导，等待主 CPU 的 $2140-43 握手）
    apu.Reset();
    apuTargetCyc = 0;

    pc = (u16)(Rd(0x00FFFC) | (Rd(0x00FFFD) << 8));
    if (pc == 0 || pc == 0xFFFF) pc = 0x8000;
}

// R1818: 缓存 SFC_TRACE 环境变量，消除每行/每像素热路径重复 getenv 系统调用
static inline bool SfcTraceOn()
{
    static const bool on = (getenv("SFC_TRACE") != nullptr);
    return on;
}

// 32K BGR555 -> RGB565 零开销查表（与 CgramColor 逐位一致）
static u16 s_sfc555to565[32768];
static const bool s_sfcLutReady = []() {
    for (u32 v = 0; v < 32768u; ++v) {
        const u32 r = v & 31u;
        const u32 g = (v >> 5) & 31u;
        const u32 b = (v >> 10) & 31u;
        const u32 g6 = (g << 1) | (g >> 4);
        s_sfc555to565[v] = (u16)((r << 11) | (g6 << 5) | b);
    }
    return true;
}();

static inline u32 SfcFastMod(u32 o, u32 sz)
{
    return __builtin_expect(o < sz, 1) ? o : (o % sz);
}

// ======================== 24 位总线 ========================
u8 SFC::Rd(u32 a)
{
    if (__builtin_expect(cpuTestMode, 0)) return TestRd(a);       // ★ 第 107 轮：逐指令对拍走扁平 24 位内存
    a &= 0xFFFFFF;
    const u8 bank = (u8)(a >> 16);
    const u16 off = (u16)a;
    if (bank == 0x7E || bank == 0x7F) return wram[(((u32)bank - 0x7E) << 16) | off];

    const u32 rsz = (u32)rom.size();
    if (!hiRom) {
        // LoROM：00-3F / 80-BF:8000-FFFF，以及扩展区 40-6F / C0-EF 与 70-7D/F0-FF:8000-FFFF（含镜像取模）
        if (bank <= 0x3F || (bank >= 0x80 && bank <= 0xBF)) {
            if (off < 0x2000) return wram[off];
            if (off < 0x6000) return IoRd(off);
            if (off < 0x8000) return 0;                       // Expansion
            if (__builtin_expect(rsz == 0, 0)) return 0;
            const u32 o = SfcFastMod(((u32)(bank & 0x7F) << 15) | (u32)(off & 0x7FFF), rsz);
            return rom[o];
        }
        // LoROM SRAM：70-7D / F0-FF:0000-7FFF（按实际 sramSize 镜像）
        if ((bank >= 0x70 && bank <= 0x7D) || bank >= 0xF0) {
            if (off < 0x8000) {
                if (sramSize <= 0) return 0;
                const u32 o = SfcFastMod(((u32)(bank & 0x0F) << 15) | off, (u32)sramSize);
                return sram[o];
            }
            if (__builtin_expect(rsz == 0, 0)) return 0;
            const u32 o = SfcFastMod(((u32)(bank & 0x7F) << 15) | (u32)(off & 0x7FFF), rsz);
            return rom[o];
        }
        if ((bank >= 0x40 && bank <= 0x6F) || (bank >= 0xC0 && bank <= 0xEF)) {
            if (__builtin_expect(rsz == 0, 0)) return 0;
            const u32 o = SfcFastMod(((u32)(bank & 0x7F) << 15) | (u32)(off & 0x7FFF), rsz);
            return rom[o];
        }
        return 0;
    }
    // HiROM / ExHiROM（>4MB：C0-FF 映低 4MB，00-3F/40-7D/80-BF 映高段 +0x400000）
    const bool exHi = rsz > 0x400000u;
    if (bank <= 0x3F || (bank >= 0x80 && bank <= 0xBF)) {
        if (off < 0x2000) return wram[off];
        if (off < 0x6000) return IoRd(off);
        if (off < 0x8000) {                                   // HiROM SRAM 30-3F/B0-BF:6000-7FFF
            if (sramSize <= 0) return 0;
            const u32 o = SfcFastMod(((u32)(bank & 0x0F) << 13) | (off & 0x1FFF), (u32)sramSize);
            return sram[o];
        }
        if (__builtin_expect(rsz == 0, 0)) return 0;
        const u32 o = ((u32)(bank & 0x3F) << 16) | off;
        if (exHi) {
            const u32 hi = 0x400000u + o;
            return (hi < rsz) ? rom[hi] : rom[SfcFastMod(o, rsz)];
        }
        return rom[SfcFastMod(o, rsz)];
    }
    if ((bank >= 0x40 && bank <= 0x7D) || bank >= 0xC0) {
        if (__builtin_expect(rsz == 0, 0)) return 0;
        const u32 o = ((u32)(bank & 0x3F) << 16) | off;
        if (exHi && bank < 0xC0) {
            const u32 hi = 0x400000u + o;
            return (hi < rsz) ? rom[hi] : rom[SfcFastMod(o, rsz)];
        }
        return rom[SfcFastMod(o, rsz)];
    }
    return 0;
}

void SFC::Wr(u32 a, u8 v)
{
    if (__builtin_expect(cpuTestMode, 0)) { TestWr(a, v); return; }   // ★ 第 107 轮：逐指令对拍走扁平 24 位内存
    a &= 0xFFFFFF;
    const u8 bank = (u8)(a >> 16);
    const u16 off = (u16)a;
    if (bank == 0x7E || bank == 0x7F) { wram[(((u32)bank - 0x7E) << 16) | off] = v; return; }

    if (!hiRom) {
        if (bank <= 0x3F || (bank >= 0x80 && bank <= 0xBF)) {
            if (off < 0x2000) { wram[off] = v; return; }
            if (off < 0x6000) { IoWr(off, v); return; }
            return;
        }
        if (((bank >= 0x70 && bank <= 0x7D) || bank >= 0xF0) && off < 0x8000) {
            if (sramSize > 0) {
                const u32 o = SfcFastMod(((u32)(bank & 0x0F) << 15) | off, (u32)sramSize);
                sram[o] = v;
            }
            return;
        }
        return;
    }
    if (bank <= 0x3F || (bank >= 0x80 && bank <= 0xBF)) {
        if (off < 0x2000) { wram[off] = v; return; }
        if (off < 0x6000) { IoWr(off, v); return; }
        if (off < 0x8000) {
            if (sramSize > 0) {
                const u32 o = SfcFastMod(((u32)(bank & 0x0F) << 13) | (off & 0x1FFF), (u32)sramSize);
                sram[o] = v;
            }
        }
    }
}

// ======================== 内部 IO / B-Bus ========================
u8 SFC::IoRd(u16 off)
{
    // ★ 第 113 轮：这几个寄存器**落在 0x2100-0x213F 区间内**，必须在 PPU 通用分发之前拦截
    if (off == 0x213C) {                       // OPHCT：低字节先、高字节后（9 位）
        if (!ophctHigh) { ophctHigh = true; return (u8)(latchedH & 0xFF); }
        ophctHigh = false;
        return (u8)((latchedH >> 8) & 1);
    }
    if (off == 0x213D) {                       // OPVCT：同上
        if (!ophctHigh) { ophctHigh = true; return (u8)(latchedV & 0xFF); }
        ophctHigh = false;
        return (u8)((latchedV >> 8) & 1);
    }
    if (off == 0x213F) {                       // STAT78：bit6 = 锁存标志（读后清零）
        u8 v = (u8)((counterLatched ? 0x40 : 0) | 0x03);
        counterLatched = false;
        return v;
    }
    // ★ 第 108 轮 / R1863：APU 四字节信箱（SPC700 已在 RunFrame 按真机 26:10 细粒度锁步，此处仅读锁存，绝不抢跑/错拍）
    if (off >= 0x2140 && off <= 0x2143) return apu.apuToMain[off - 0x2140];
    if (off >= 0x2100 && off <= 0x213F) return PpuRead((u16)(off - 0x2100));
    if (off == 0x2180) {
        u8 v = wram[wramPort & 0x1FFFFu];
        wramPort = (wramPort + 1u) & 0x1FFFFu;
        return v;
    }
    if (off == 0x4016) { u8 v = (joySer1 & 0x8000) ? 1 : 0; joySer1 <<= 1; return v; }
    if (off == 0x4017) { u8 v = (joySer2 & 0x8000) ? 1 : 0; joySer2 <<= 1; return v; }

    if (off == 0x4210) { u8 v = (nmiFlag ? 0x80 : 0) | 0x02; nmiFlag = false; return v; }
    if (off == 0x4211) { u8 v = irqFlag ? 0x80 : 0; irqFlag = false; return v; }
    if (off == 0x4212) {
        bool hb = ((cyc - frameStart) % kLineCycles) > 200;
        return (u8)((inVblank ? 0x80 : 0) | (hb ? 0x40 : 0));
    }
    if (off >= 0x4218 && off <= 0x421F) {
        u16 v = 0;
        switch (off) {
        case 0x4218: v = joy1; break;
        case 0x4219: v = (u16)(joy1 >> 8); break;
        case 0x421A: v = joy2; break;
        case 0x421B: v = (u16)(joy2 >> 8); break;
        default: v = 0; break;
        }
        return (u8)v;
    }
    if (off == 0x4214) return (u8)rddiv;
    if (off == 0x4215) return (u8)(rddiv >> 8);
    if (off == 0x4216) return (u8)rdmpy;
    if (off == 0x4217) return (u8)(rdmpy >> 8);
    if (off >= 0x4300 && off <= 0x437F) {
        int ch = (off - 0x4300) >> 4;
        int r = (off - 0x4300) & 0x0F;
        DmaCh& d = dma[ch];
        switch (r) {
        case 0x0: return d.dmap;
        case 0x1: return d.bbad;
        case 0x2: return (u8)d.a1t;
        case 0x3: return (u8)(d.a1t >> 8);
        case 0x4: return d.a1b;
        case 0x5: return (u8)d.das;
        case 0x6: return (u8)(d.das >> 8);
        case 0x7: return d.dasb;
        case 0x8: return (u8)d.a2a;
        case 0x9: return (u8)(d.a2a >> 8);
        case 0xA: return d.ntrl;
        default: return 0;
        }
    }
    return 0;
}

void SFC::IoWr(u16 off, u8 v)
{
    // ★ 第 113 轮：同上，先于 PPU 通用分发
    // ★ 第 113 轮：$2137 (SLHV) 是**写入触发**锁存（读它返回开总线，不做锁存）
    if (off == 0x2137) {
        latchedH = hCount;
        latchedV = vCount;
        counterLatched = true;
        ophctHigh = false;
        return;
    }
    // ★ 第 108 轮 / R1856：APU 四字节信箱（只写锁存，绝不在 IoWr 中途步进 SPC700，防 16位 STA $2140 写完低字节就提前读走旧 $2141 致驱动整体错位 1 字节）
    if (off >= 0x2140 && off <= 0x2143) { apu.mainToApu[off - 0x2140] = v; return; }
    if (off >= 0x2100 && off <= 0x213F) { PpuWrite((u16)(off - 0x2100), v); return; }
    if (off == 0x2180) { wram[wramPort & 0x1FFFFu] = v; wramPort = (wramPort + 1u) & 0x1FFFFu; return; }
    if (off == 0x2181) { wramPort = (wramPort & 0x1FF00u) | (u32)v; return; }
    if (off == 0x2182) { wramPort = (wramPort & 0x100FFu) | ((u32)v << 8); return; }
    if (off == 0x2183) { wramPort = (wramPort & 0x0FFFFu) | (((u32)v & 1u) << 16); return; }

    if (off == 0x4016) {
        if (!(v & 1) && (joyStrobe & 1)) { joySer1 = padState; joySer2 = padState2; }
        joyStrobe = v;
        return;
    }
    if (off == 0x4200) { nmitimen = v; return; }    // ★ 第 113 轮：H/V 计数定时器设定
    if (off == 0x4207) { htime = (u16)((htime & 0x100) | v); return; }
    if (off == 0x4208) { htime = (u16)((htime & 0x0FF) | ((v & 1) << 8)); return; }
    if (off == 0x4209) { vtime = (u16)((vtime & 0x100) | v); return; }
    if (off == 0x420A) { vtime = (u16)((vtime & 0x0FF) | ((v & 1) << 8)); return; }

    if (off == 0x4202) { wrmpya = v; return; }
    if (off == 0x4203) { wrmpyb = v; rdmpy = (u16)(wrmpya * wrmpyb); return; }
    if (off == 0x4204) { wrdividend = (u16)((wrdividend & 0xFF00) | v); return; }
    if (off == 0x4205) { wrdividend = (u16)((wrdividend & 0x00FF) | (v << 8)); return; }
    if (off == 0x4206) {
        wrdivisor = v;
        if (v) { rddiv = (u16)(wrdividend / v); rdmpy = (u16)(wrdividend % v); }
        else { rddiv = 0xFFFF; rdmpy = wrdividend; }
        return;
    }
    if (off >= 0x4207 && off <= 0x420A) return;               // H/V IRQ 时间（本核简化为固定 VBlank）
    if (off == 0x420B) { mdmaen = v; DmaRun(v); return; }
    if (off == 0x420C) { hdmaen = v; HdmaReset(); return; }
    if (off == 0x420D) { memsel = v & 1; return; }

    if (off >= 0x4300 && off <= 0x437F) {
        int ch = (off - 0x4300) >> 4;
        int r = (off - 0x4300) & 0x0F;
        DmaCh& d = dma[ch];
        switch (r) {
        case 0x0: d.dmap = v; break;
        case 0x1: d.bbad = v; break;
        case 0x2: d.a1t = (u16)((d.a1t & 0xFF00) | v); break;
        case 0x3: d.a1t = (u16)((d.a1t & 0x00FF) | (v << 8)); break;
        case 0x4: d.a1b = v; break;
        case 0x5: d.das = (u16)((d.das & 0xFF00) | v); break;
        case 0x6: d.das = (u16)((d.das & 0x00FF) | (v << 8)); break;
        case 0x7: d.dasb = v; break;
        case 0x8: d.a2a = (u16)((d.a2a & 0xFF00) | v); break;
        case 0x9: d.a2a = (u16)((d.a2a & 0x00FF) | (v << 8)); break;
        case 0xA: d.ntrl = v; break;
        default: break;
        }
    }
}

// ======================== PPU 端口 ========================
void SFC::PpuWrite(u16 off, u8 v)
{
    static const int incStep[4] = {1, 32, 128, 128};
    auto vramInc = [&]() {
        u16 inc = (u16)incStep[vmain & 3];
        vramAddr = (u16)((vramAddr + inc) & 0x7FFF);
    };
    auto vramTrans = [&](u16 a) -> u16 {
        int t = (vmain >> 2) & 3;
        if (!t) return a;
        int bits = 8 + t;
        u16 mask = (u16)((1u << bits) - 1);
        u16 low = (u16)(a & mask);
        low = (u16)(((low >> 3) | (low << (bits - 3))) & mask);
        return (u16)((a & ~mask) | low);
    };

    switch (off) {
    case 0x00: inidisp = v; break;
    case 0x01: obsel = v; break;
    case 0x02: oamAddr = (u16)((oamAddr & 0x200u) | ((u16)v << 1)); break;
    case 0x03: oamAddr = (u16)((oamAddr & 0x1FEu) | ((u16)(v & 1u) << 9)); break;
    case 0x04: {
        const u16 idx = (oamAddr < 0x200u) ? oamAddr : (u16)(0x200u | (oamAddr & 0x1Fu));
        oam[idx] = v;
        oamAddr = (u16)((oamAddr + 1u) & 0x3FFu);
        break;
    }
    case 0x05: bgmode = v; break;
    case 0x06: mosaic = v; break;
    case 0x07: case 0x08: case 0x09: case 0x0A: bgsc[off - 0x07] = v; break;
    case 0x0B: bg12nba = v; break;
    case 0x0C: bg34nba = v; break;
    case 0x0D: case 0x0E: case 0x0F: case 0x10:
    case 0x11: case 0x12: case 0x13: case 0x14: {
        int idx = off - 0x0D;
        int bg = idx >> 1;
        bool vert = (idx & 1) != 0;
        u16& tgt = vert ? bgvofs[bg] : bghofs[bg];
        tgt = (u16)((v << 8) | (scrollLatch[idx] & ~7u) | ((tgt >> 8) & 7));
        scrollLatch[idx] = v;
        if (!vert && bg == 0) { m7hofs = (s16)((v << 8) | m7latch); m7latch = v; }
        if (vert && bg == 0)  { m7vofs = (s16)((v << 8) | m7latch); m7latch = v; }
        break;
    }
    case 0x15: vmain = v; break;
    case 0x16: vramAddr = (u16)((vramAddr & 0x7F00) | v); vramReadBuf = vram[vramTrans(vramAddr)]; break;
    case 0x17: vramAddr = (u16)((vramAddr & 0x00FF) | ((v & 0x7F) << 8)); vramReadBuf = vram[vramTrans(vramAddr)]; break;
    case 0x18: {
        u16 a = vramTrans(vramAddr);
        vram[a] = (u16)((vram[a] & 0xFF00) | v);
        if (!(vmain & 0x80)) vramInc();
        break;
    }
    case 0x19: {
        u16 a = vramTrans(vramAddr);
        vram[a] = (u16)((vram[a] & 0x00FF) | (v << 8));
        if (vmain & 0x80) vramInc();
        break;
    }
    case 0x1A: m7sel = v; break;
    case 0x1B: m7a = (u16)((v << 8) | m7latch); m7latch = v; break;
    case 0x1C: m7b = (u16)((v << 8) | m7latch); m7latch = v; break;
    case 0x1D: m7c = (u16)((v << 8) | m7latch); m7latch = v; break;
    case 0x1E: m7d = (u16)((v << 8) | m7latch); m7latch = v; break;
    case 0x1F: m7x = (s16)((v << 8) | m7latch); m7latch = v; break;
    case 0x20: m7y = (s16)((v << 8) | m7latch); m7latch = v; break;
    case 0x21: cgAddr = v; cgLatchHi = false; break;
    case 0x22:
        if (!cgLatchHi) { cgLatch = v; cgLatchHi = true; }
        else { cgram[cgAddr] = (u16)((v << 8) | cgLatch) & 0x7FFF; cgAddr = (u8)(cgAddr + 1); cgLatchHi = false; }
        break;
    case 0x23: case 0x24: case 0x25: case 0x26: case 0x27: case 0x28: case 0x29:
        window[off - 0x23] = v; break;
    case 0x2A: wbglog = v; break;
    case 0x2B: wobjlog = v; break;
    case 0x2C: tm = v; break;
    case 0x2D: ts = v; break;
    case 0x2E: tmw = v; break;
    case 0x2F: tsw = v; break;
    case 0x30: cgwsel = v; break;
    case 0x31: cgadsub = v; break;
    case 0x32: {
        coldata = v;
        const u16 val = (u16)(v & 0x1Fu);
        if (v & 0x20u) fixedColor = (u16)((fixedColor & ~0x001Fu) | val);
        if (v & 0x40u) fixedColor = (u16)((fixedColor & ~0x03E0u) | (val << 5));
        if (v & 0x80u) fixedColor = (u16)((fixedColor & ~0x7C00u) | (val << 10));
        break;
    }
    case 0x33: setini = v; break;
    default: break;
    }
}

u8 SFC::PpuRead(u16 off)
{
    switch (off) {
    case 0x38: {
        const u16 idx = (oamAddr < 0x200u) ? oamAddr : (u16)(0x200u | (oamAddr & 0x1Fu));
        u8 v = oam[idx];
        oamAddr = (u16)((oamAddr + 1u) & 0x3FFu);
        return v;
    }
    case 0x39: {
        u8 v = (u8)(vramReadBuf & 0xFF);
        if (!(vmain & 0x80)) { u16 inc = (u16)((vmain & 3) == 0 ? 1 : (vmain & 3) == 1 ? 32 : 128); vramAddr = (u16)((vramAddr + inc) & 0x7FFF); vramReadBuf = vram[vramAddr]; }
        return v;
    }
    case 0x3A: {
        u8 v = (u8)(vramReadBuf >> 8);
        if (vmain & 0x80) { u16 inc = (u16)((vmain & 3) == 0 ? 1 : (vmain & 3) == 1 ? 32 : 128); vramAddr = (u16)((vramAddr + inc) & 0x7FFF); vramReadBuf = vram[vramAddr]; }
        return v;
    }
    case 0x3B: {
        u8 v = cgLatchHi ? (u8)(cgram[cgAddr] >> 8) : (u8)(cgram[cgAddr] & 0xFF);
        if (cgLatchHi) { cgAddr = (u8)(cgAddr + 1); cgLatchHi = false; }
        else cgLatchHi = true;
        return v;
    }
    case 0x3C: return (u8)(hCount & 0xFF);
    case 0x3D: return (u8)(vCount & 0xFF);
    case 0x3E: return stat77;
    case 0x3F: return (u8)((stat78 & 0x3F) | 0x02);
    default: return 0;
    }
}

// ======================== DMA ========================
void SFC::DmaRun(u8 channels)
{
    static const int unitSz[8] = {1, 2, 2, 4, 4, 4, 2, 4};
    u64 total = 0;
    for (int ch = 0; ch < 8; ch++) {
        if (!(channels & (1 << ch))) continue;
        DmaCh& d = dma[ch];
        int unit = unitSz[d.dmap & 7];
        int step = (d.dmap >> 3) & 3;
        bool toB = !(d.dmap & 0x80);
        u32 len = d.das ? (u32)d.das : 0x10000u;   // R1779: das==0 表示 64KB，原 u16 截断为 0
        u32 src = ((u32)d.a1b << 16) | d.a1t;
        int bOff[4] = {0, 0, 0, 0};
        for (int k = 0; k < unit; k++) {
            switch (d.dmap & 7) {
            case 0: bOff[k] = 0; break;
            case 1: bOff[k] = k; break;
            case 2: case 6: bOff[k] = 0; break;
            case 3: case 7: bOff[k] = k >> 1; break;
            case 4: bOff[k] = k; break;
            case 5: bOff[k] = k & 1; break;
            }
        }
        for (u32 i = 0; i < len; i++) {
            int k = i % unit;
            if (toB) {
                u8 v = Rd(src);
                IoWr((u16)(0x2100 + d.bbad + bOff[k]), v);
            } else {
                u8 v = IoRd((u16)(0x2100 + d.bbad + bOff[k]));
                Wr(src, v);
            }
            if (step == 0) src = (src & 0xFF0000) | ((src + 1) & 0xFFFF);
            else if (step == 2) src = (src & 0xFF0000) | ((src - 1) & 0xFFFF);
        }
        d.a1t = (u16)(src & 0xFFFFu);   // R1863: 真机通用 DMA 结束后写回推进后的 A1T 源地址（修复 DMA-LZ4 解压）
        d.das = 0;
        total += len;
    }
    mdmaen = 0;
    cyc += total * 2 + 8;   // DMA 期间 CPU 暂停
}

void SFC::HdmaReset()
{
    for (int ch = 0; ch < 8; ch++) {
        dma[ch].a2a = dma[ch].a1t;
        dma[ch].ntrl = 0;
        dma[ch].repeat = false;
        dma[ch].terminated = false;
    }
}

void SFC::HdmaLine()
{
    if (!hdmaen) return;
    static const int unitSz[8] = {1, 2, 2, 4, 4, 4, 2, 4};
    const bool trace = SfcTraceOn();
    for (int ch = 0; ch < 8; ch++) {
        if (!(hdmaen & (1 << ch))) continue;
        DmaCh& d = dma[ch];
        if (d.terminated) continue;
        const bool ind = (d.dmap & 0x40) != 0;

        bool doXfer = d.repeat;
        if (d.ntrl == 0) {                                    // 取新表项
            u32 tbl = ((u32)d.a1b << 16) | d.a2a;
            u8 ctl = Rd(tbl);
            if (__builtin_expect(trace && ch == 0, 0)) LOGI("SFC hdma trace: ch=%d tbl=%06X ctl=%02X", ch, tbl, ctl);   // R923
            d.a2a = (u16)(d.a2a + 1);
            if (!ctl) { d.terminated = true; continue; }      // 本帧终止，不破坏 $420C (hdmaen)
            d.repeat = (ctl & 0x80) != 0;
            d.ntrl = (u8)(ctl & 0x7F);
            if (d.repeat && d.ntrl == 0) d.ntrl = 128;        // 0x80 = 128 行重复模式
            if (d.ntrl == 0) d.ntrl = 1;
            if (ind) {                                        // 间接：表里跟 2 字节地址
                u16 lo = Rd(((u32)d.a1b << 16) | d.a2a);
                u16 hi = Rd(((u32)d.a1b << 16) | (u16)(d.a2a + 1));
                d.das = (u16)(lo | (hi << 8));
                d.a2a = (u16)(d.a2a + 2);
            }
            doXfer = true;
        }

        if (doXfer) {
            const int unit = unitSz[d.dmap & 7];
            for (int k = 0; k < unit; k++) {
                int bOff = 0;
                switch (d.dmap & 7) {
                case 0: bOff = 0; break;
                case 1: bOff = k; break;
                case 2: case 6: bOff = 0; break;
                case 3: case 7: bOff = k >> 1; break;
                case 4: bOff = k; break;
                case 5: bOff = k & 1; break;
                }
                u8 v;
                if (ind) { v = Rd(((u32)d.dasb << 16) | d.das); d.das = (u16)(d.das + 1); }
                else     { v = Rd(((u32)d.a1b << 16) | (u16)(d.a2a + k)); }
                if (__builtin_expect(trace && ch == 0, 0)) LOGI("SFC hwr trace: bbad=%02X bOff=%d v=%02X inidisp_before=%02X addr=%06X a2a=%04X", d.bbad, bOff, v, inidisp, ((u32)d.a1b << 16) | (u16)(d.a2a + bOff), d.a2a);   // R924
                IoWr((u16)(0x2100 + d.bbad + bOff), v);
                if (__builtin_expect(trace && ch == 0, 0)) LOGI("SFC hwr2: v=%02X inidisp_after=%02X", v, inidisp);   // R928
            }
            if (!ind && !d.repeat) d.a2a = (u16)(d.a2a + unit);
        }
        d.ntrl--;
        if (d.ntrl == 0 && !ind && d.repeat) d.a2a = (u16)(d.a2a + unitSz[d.dmap & 7]);
    }
}

// ======================== 65816 辅助 ========================
void SFC::SetNZ(u16 v, bool wide)
{
    p &= (u8)~(FZ | FN);
    if (wide ? (v == 0) : ((v & 0xFF) == 0)) p |= FZ;
    if (wide ? (v & 0x8000) : (v & 0x80)) p |= FN;
}

void SFC::Push8(u8 v)
{
    // ★ 第 325 轮（BRK/COP/JSR 的 E 模式用例逮到，181 条残余的主因）：
    //   仿真模式（E=1）下压栈也**在页 1 内回绕** —— S=0x0100 再压一次落到 0x01FF，
    //   而不是降到 0x00FF。（外部语料 fin ram 明确给出 0x01FF/0x0100 的写入值。）
    Wr(sp, v);
    if (e) sp = (u16)(0x0100 | ((sp - 1) & 0xFF));
    else sp--;
}

u8 SFC::Pop8()
{
    // ★ 第 107 轮（PLA/PLP/PLY/PLX/RTS 用例）：弹出在**页 1 内回绕** ——
    //   S=0x01FF 时 POP 读的是 0x0100（不是 0x0200），结束后 S=0x0100。
    if (e) sp = (u16)(0x0100 | ((sp + 1) & 0xFF));
    else sp++;
    return Rd(sp);
}

// R324：E 模式下读取地址用 16 位 S+1（S 低字节 0xFF 时读 0x0200），
// 结束后把 S 规范化成 0x01xx。外部语料里 PLB/RTL 的用例要求这个语义（ab.e / 6b.e），
// 而 PLA/PLP/PLX/PLY/RTS 的用例要求页内回绕（Pop8）——两者在语料里不一致，
// 所以按指令分开用，不再全局改 Pop8。
u8 SFC::Pop8Linear()
{
    // R325d：中途**不再**把 S 掩码到 0x01xx —— 连续三次弹出必须一路 0x0200/0x0201/0x0202 读下去。
    //   "S 高字节恒 0x01" 的规范化统一放到指令结束时做（见 ExecOne 末尾）。
    sp++;
    return Rd(sp);
}

// R325：E 模式下压栈**不绕页**（原始 16 位 S 递减）。
// 外部语料里 PEA/PEI/PER 的用例要求这个语义（S=0x0100 压两次 ⇒ 0x0100 / 0x00FF），
// 而 BRK/COP/JSR 的用例要求页内回绕（Push8）。与弹出一致：按指令分支，不再全局统一。
void SFC::Push8Linear(u8 v)
{
    Wr(sp, v);
    sp--;          // R325d：同样不中途掩码
}
void SFC::Push16Linear(u16 v) { Push8Linear((u8)(v >> 8)); Push8Linear((u8)v); }

void SFC::Push16(u16 v) { Push8((u8)(v >> 8)); Push8((u8)v); }
u16 SFC::Pop16() { u8 lo = Pop8(); u8 hi = Pop8(); return (u16)(lo | (hi << 8)); }

u16 SFC::RdWide(u32 a, bool wide)
{
    u8 lo = Rd(a);
    if (!wide) return lo;
    u32 a2 = (a & 0xFF0000) | ((a + 1) & 0xFFFF);
    return (u16)(lo | (Rd(a2) << 8));
}

void SFC::WrWide(u32 a, u16 v, bool wide)
{
    Wr(a, (u8)v);
    if (wide) { u32 a2 = (a & 0xFF0000) | ((a + 1) & 0xFFFF); Wr(a2, (u8)(v >> 8)); }
}

u32 SFC::Ea(int mode, bool writeOp)
{
    (void)writeOp;
    switch (mode) {
    case M_DP:  return (u32)(u16)(d + Fetch8());
    // ★ 第 107 轮（外部测试集，1 万条 dp,X 用例拟合）：
    //   `dp,X` / `dp,Y` / `(dp,X)` 的索引加法是**条件回绕** ——
    //     D 的低字节 == 0  ⇒ 先按 8 位回绕（6502 零页式），再叠加 D；
    //     D 的低字节 != 0  ⇒ 一路按 16 位相加，进位进到 D 的高字节。
    //   反例 A：D=0xC700 dp=0xEA X=0xB2 ⇒ 期望 0xC79C（=D+0x9C，回绕）
    //   反例 B：D=0x5F0E dp=0xFD X=0xDF ⇒ 期望 0x60EA（=D+0x1DC，不回绕）
    case M_DPX: { u8 b = Fetch8(); return (u32)((d & 0xFF) ? (u16)(d + b + x) : (u16)(d + (u8)(b + x))); }
    case M_DPY: { u8 b = Fetch8(); return (u32)((d & 0xFF) ? (u16)(d + b + y) : (u16)(d + (u8)(b + y))); }
    case M_ABS:  return ((u32)dbr << 16) | Fetch16();
    // ★ 第 107 轮（外部测试集）：`abs,X` / `abs,Y` 的进位**要进到 bank**（24 位加），
    //   不是"在 bank 内回绕"。反例：DBR=0x7C、操作数=0xFFA9、X=0x93
    //   ⇒ 读 0x7D003C（0x7C0000+0x1003C），而 0x7C0000+0x003C=0x7C003C 是错的。
    case M_ABSX: { u16 bs = Fetch16(); return (u32)((((u32)dbr << 16) + bs + x) & 0xFFFFFF); }
    case M_ABSY: { u16 bs = Fetch16(); return (u32)((((u32)dbr << 16) + bs + y) & 0xFFFFFF); }
    case M_LONG:  return Fetch24();
    case M_LONGX: { u32 bs = Fetch24(); return (u32)((bs + x) & 0xFFFFFF); }
    case M_DPL: {
        u16 dp = (u16)(d + Fetch8());
        return (u32)Rd(dp) | ((u32)Rd((u16)(dp + 1)) << 8) | ((u32)Rd((u16)(dp + 2)) << 16);
    }
    case M_DPLY: {
        u16 dp = (u16)(d + Fetch8());
        u32 p = (u32)Rd(dp) | ((u32)Rd((u16)(dp + 1)) << 8) | ((u32)Rd((u16)(dp + 2)) << 16);
        return (u32)((p + y) & 0xFFFFFF);
    }
    // ★ 第 107 轮（外部测试集）：`(dp)` / `(dp),Y` / `(sr,S),Y` 的**有效地址在数据 bank（DBR）**，
    //   指针本身仍在 bank 0 的直页/栈上读。旧实现返回 16 位地址 ⇒ 读到 bank 0，全错。
    case M_DPIN: {
        u16 dp = (u16)(d + Fetch8());
        u16 p = (u16)(Rd(dp) | (Rd((u16)(dp + 1)) << 8));
        return ((u32)dbr << 16) | p;
    }
    case M_DPINX: {
        u8 b = Fetch8();
        u16 dp = (u16)((d & 0xFF) ? (d + b + x) : (d + (u8)(b + x)));   // 同 dp,X 的条件回绕
        u16 p = (u16)(Rd(dp) | (Rd((u16)(dp + 1)) << 8));
        return ((u32)dbr << 16) | p;                                     // 同 (dp)：落在 DBR
    }
    case M_DPINY: {
        u16 dp = (u16)(d + Fetch8());
        u16 p = (u16)(Rd(dp) | (Rd((u16)(dp + 1)) << 8));
        return (u32)((((u32)dbr << 16) + p + y) & 0xFFFFFF);
    }
    case M_SR:  return (u32)(u16)(sp + Fetch8());
    case M_SRINY: {
        u16 dp = (u16)(sp + Fetch8());
        u16 p = (u16)(Rd(dp) | (Rd((u16)(dp + 1)) << 8));
        return (u32)((((u32)dbr << 16) + p + y) & 0xFFFFFF);
    }
    default: return 0;
    }
}

void SFC::AdcOp(u16 v, bool wide)
{
    u16 a = wide ? c : (u16)(c & 0xFF);
    if (p & FD) {
        // ★★ 第 107 轮：十进制加法按"**逐半字节 + 十进制进位链**"实现，
        //    V 取**最高半字节的 4 位有符号溢出**（低半字节的十进制进位参与高半字节的加法）。
        //    这条规则是从 SingleStepTests 的 1 万条 ADC 用例拟合出来的，三个"直觉规则"全错：
        //      0xD4+0xA3+0  ⇒ 期望 V=1（二进制和给 0、最终值给 0）
        //      0xDA+0xA1+0  ⇒ 期望 V=0（二进制和给 1）
        //      0xD2+0xFB+1  ⇒ 期望 V=0（最终值给 1）
        int cin = (p & FC) ? 1 : 0;
        int np  = wide ? 4 : 2;
        u32 r = 0;
        int ovTop = 0;
        for (int k = 0; k < np; k++) {
            int da = (a >> (4 * k)) & 0x0F, dv = (v >> (4 * k)) & 0x0F;
            int sum = da + dv + cin;
            if (k == np - 1) ovTop = (~(da ^ dv) & (da ^ sum)) & 0x08;   // 4 位有符号溢出
            if (sum > 9) { sum += 6; cin = 1; } else cin = 0;            // 十进制进位出本位
            r |= (u32)((sum & 0x0F) << (4 * k));
        }
        p &= (u8)~(FC | FV);
        if (cin)   p |= FC;
        if (ovTop) p |= FV;
        SetNZ((u16)r, wide);
        c = wide ? (u16)r : (u16)((c & 0xFF00) | (r & 0xFF));
        return;
    }
    u32 r = (u32)a + v + (p & FC);
    p &= (u8)~(FC | FV);
    if (!wide) {
        if (r > 0xFF) p |= FC;
        if ((~(a ^ v) & (a ^ r) & 0x80) != 0) p |= FV;
        r &= 0xFF;
    } else {
        if (r > 0xFFFF) p |= FC;
        if ((~(a ^ v) & (a ^ r) & 0x8000) != 0) p |= FV;
    }
    SetNZ((u16)r, wide);
    c = wide ? (u16)r : (u16)((c & 0xFF00) | (r & 0xFF));
}

void SFC::SbcOp(u16 v, bool wide)
{
    u16 a = wide ? c : (u16)(c & 0xFF);
    int borrow = (p & FC) ? 0 : 1;
    if (p & FD) {
        // ★ 第 107 轮：十进制减法同样走"逐半字节 + 十进制借位链"，
        //   V 取最高半字节的 4 位有符号溢出（减法形式：(da^dv)&(da^diff)）。
        int binB = borrow;
        int np   = wide ? 4 : 2;
        u32 r = 0;
        int ovTop = 0;
        for (int k = 0; k < np; k++) {
            int da = (a >> (4 * k)) & 0x0F, dv = (v >> (4 * k)) & 0x0F;
            int diff = da - dv - binB;
            if (k == np - 1) ovTop = ((da ^ dv) & (da ^ diff)) & 0x08;
            if (diff < 0) { diff -= 6; binB = 1; } else binB = 0;   // 十进制借位进入下一本位
            r |= (u32)((diff & 0x0F) << (4 * k));
        }
        p &= (u8)~(FC | FV);
        if (!binB) p |= FC;
        if (ovTop) p |= FV;
        SetNZ((u16)r, wide);
        c = wide ? (u16)r : (u16)((c & 0xFF00) | (r & 0xFF));
        return;
    }
    u32 r = (u32)a - v - borrow;
    p &= (u8)~(FC | FV);
    if (!wide) {
        if (r < 0x100) p |= FC;
        if (((a ^ v) & (a ^ r) & 0x80) != 0) p |= FV;
        r &= 0xFF;
    } else {
        if (r < 0x10000) p |= FC;
        if (((a ^ v) & (a ^ r) & 0x8000) != 0) p |= FV;
    }
    SetNZ((u16)r, wide);
    c = wide ? (u16)r : (u16)((c & 0xFF00) | (r & 0xFF));
}

void SFC::CmpOp(u16 a, u16 b, bool wide)
{
    u32 r = (u32)a - b;
    p &= (u8)~(FC | FZ | FN);
    if (a >= b) p |= FC;
    if (wide ? ((r & 0xFFFF) == 0) : ((r & 0xFF) == 0)) p |= FZ;
    if (wide ? (r & 0x8000) : (r & 0x80)) p |= FN;
}

void SFC::DoInterrupt(int kind, bool breakFlag)
{
    if (!e) Push8(pbr);
    Push16(pc);
    // R1856: 65816 原生模式(E=0) 压栈保留真实 M/X 位；仅仿真模式(E=1) 才按 6502 置 bit5/B
    Push8(e ? (u8)(((p & ~0x10) | (breakFlag ? 0x10 : 0)) | 0x20) : p);
    p |= FI;
    p &= (u8)~FD;
    if (kind == 0) { nmiPending = false; nmiFlag = true; }
    else if (kind == 1) { irqPending = false; irqFlag = true; }
    pbr = 0;
    u16 vec = 0;
    switch (kind) {
    case 0: vec = e ? 0xFFFA : 0xFFEA; break;
    case 1: vec = e ? 0xFFFE : 0xFFEE; break;
    case 2: vec = e ? 0xFFFE : 0xFFE6; break;
    default: vec = e ? 0xFFF4 : 0xFFE4; break;
    }
    pc = (u16)(Rd(vec) | (Rd((u16)(vec + 1)) << 8));
    if (kind == 1) irqTotal++;      // ★ 第 113 轮：考卷用它数"每帧投递了几次 IRQ"
    waiting = false;
}

// ======================== 65816 执行 ========================
void SFC::ExecOne()
{
    // ★ 第 107 轮：仿真模式下 S 高字节恒 $01。指令**开始前**先规范化一次，
    //   因为 `sr,S`（栈相对）直接拿 S 参与加法（a3 用例：s=0x7F98 时按 0x0198 寻址）。
    if (e) sp = (u16)(0x0100 | (sp & 0xFF));

    if (nmiPending) { DoInterrupt(0, false); return; }
    if (irqPending && !(p & FI)) { DoInterrupt(1, false); return; }

    u8 op = Fetch8();
    const OpInfo& oi = kOp[op];
    int kind = oi.kind, mode = oi.mode;
    int cs = 2 + ModeCycles(mode);
    bool wideA = !m8();
    bool wideX = !x8();

    // 读写类指令的写周期修正
    if (kind == K_STA || kind == K_STX || kind == K_STY || kind == K_STZ) {
        if (IsIndexedWrite(mode)) cs++;
    }
    if (kind == K_ASL || kind == K_LSR || kind == K_ROL || kind == K_ROR ||
        kind == K_INC || kind == K_DEC || kind == K_TSB || kind == K_TRB) {
        if (mode != M_ACC) cs += 2;
    }

    switch (kind) {
    case K_ORA: case K_AND: case K_EOR: {
        u16 v = (mode == M_IMM_M) ? (wideA ? Fetch16() : Fetch8())
                                 : RdWide(Ea(mode, false), wideA);
        u16 a = wideA ? c : (u16)(c & 0xFF);
        u16 r = (kind == K_ORA) ? (u16)(a | v) : (kind == K_AND) ? (u16)(a & v) : (u16)(a ^ v);
        if (wideA) c = r; else c = (u16)((c & 0xFF00) | (r & 0xFF));
        SetNZ(r, wideA);
        break;
    }
    case K_ADC: {
        u16 v = (mode == M_IMM_M) ? (wideA ? Fetch16() : Fetch8())
                                 : RdWide(Ea(mode, false), wideA);
        AdcOp(v, wideA);
        break;
    }
    case K_SBC: {
        u16 v = (mode == M_IMM_M) ? (wideA ? Fetch16() : Fetch8())
                                 : RdWide(Ea(mode, false), wideA);
        SbcOp(v, wideA);
        break;
    }
    case K_CMP: {
        u16 v = (mode == M_IMM_M) ? (wideA ? Fetch16() : Fetch8())
                                 : RdWide(Ea(mode, false), wideA);
        CmpOp(wideA ? c : (u16)(c & 0xFF), v, wideA);
        break;
    }
    case K_LDA: {
        u16 v = (mode == M_IMM_M) ? (wideA ? Fetch16() : Fetch8())
                                 : RdWide(Ea(mode, false), wideA);
        if (wideA) c = v; else c = (u16)((c & 0xFF00) | (v & 0xFF));
        SetNZ(v, wideA);
        break;
    }
    case K_LDX: {
        u16 v = (mode == M_IMM_X) ? (wideX ? Fetch16() : Fetch8())
                                 : RdWide(Ea(mode, false), wideX);
        x = wideX ? v : (u16)(v & 0xFF);
        SetNZ(v, wideX);
        break;
    }
    case K_LDY: {
        u16 v = (mode == M_IMM_X) ? (wideX ? Fetch16() : Fetch8())
                                 : RdWide(Ea(mode, false), wideX);
        y = wideX ? v : (u16)(v & 0xFF);
        SetNZ(v, wideX);
        break;
    }
    case K_STA: WrWide(Ea(mode, true), c, wideA); break;
    case K_STX: WrWide(Ea(mode, true), x, wideX); break;
    case K_STY: WrWide(Ea(mode, true), y, wideX); break;
    case K_STZ: WrWide(Ea(mode, true), 0, wideA); break;
    case K_BIT: {
        u16 v;
        if (mode == M_IMM_M) v = wideA ? Fetch16() : Fetch8();
        else v = RdWide(Ea(mode, false), wideA);
        // ★ 第 107 轮（0x89 用例逮到）：`BIT #imm` **只改 Z**，N/V 保持原样；
        //   只有对内存操作数时才用操作数最高两位重写 N/V。旧实现把立即形式的 N/V 也清了。
        p &= (u8)~FZ;
        u16 a = wideA ? c : (u16)(c & 0xFF);
        if ((a & v) == 0) p |= FZ;
        if (mode != M_IMM_M) {
            p &= (u8)~(FN | FV);
            if (wideA) { if (v & 0x8000) p |= FN; if (v & 0x4000) p |= FV; }
            else { if (v & 0x80) p |= FN; if (v & 0x40) p |= FV; }
        }
        break;
    }
    case K_TSB: case K_TRB: {
        u32 ea = Ea(mode, true);
        u16 v = RdWide(ea, wideA);
        u16 a = wideA ? c : (u16)(c & 0xFF);
        p &= (u8)~FZ;
        if ((v & a) == 0) p |= FZ;
        if (kind == K_TSB) v = (u16)(v | a); else v = (u16)(v & ~a);
        WrWide(ea, v, wideA);
        break;
    }
    case K_ASL: case K_LSR: case K_ROL: case K_ROR: {
        auto shift = [&](u16 v, bool wide) -> u16 {
            u16 r = 0;
            bool carry = (p & FC) != 0;
            p &= (u8)~FC;
            if (kind == K_ASL) {
                if (wide) { if (v & 0x8000) p |= FC; r = (u16)(v << 1); }
                else { if (v & 0x80) p |= FC; r = (u16)((v << 1) & 0xFF); }
            } else if (kind == K_LSR) {
                if (v & 1) p |= FC;
                r = wide ? (u16)(v >> 1) : (u16)((v >> 1) & 0x7F);
            } else if (kind == K_ROL) {
                if (wide) { if (v & 0x8000) p |= FC; r = (u16)((v << 1) | (carry ? 1 : 0)); }
                else { if (v & 0x80) p |= FC; r = (u16)(((v << 1) | (carry ? 1 : 0)) & 0xFF); }
            } else {
                if (v & 1) p |= FC;
                r = (u16)((v >> 1) | (carry ? (wide ? 0x8000 : 0x80) : 0));
            }
            SetNZ(r, wide);
            return r;
        };
        if (mode == M_ACC) {
            u16 v = wideA ? c : (u16)(c & 0xFF);
            u16 r = shift(v, wideA);
            if (wideA) c = r; else c = (u16)((c & 0xFF00) | (r & 0xFF));
        } else {
            u32 ea = Ea(mode, true);
            u16 v = RdWide(ea, wideA);
            WrWide(ea, shift(v, wideA), wideA);
        }
        break;
    }
    case K_INC: case K_DEC: {
        if (mode == M_ACC) {
            u16 v = wideA ? c : (u16)(c & 0xFF);
            v = (u16)((kind == K_INC) ? v + 1 : v - 1);
            if (!wideA) v &= 0xFF;
            if (wideA) c = v; else c = (u16)((c & 0xFF00) | v);
            SetNZ(v, wideA);
        } else {
            u32 ea = Ea(mode, true);
            u16 v = RdWide(ea, wideA);
            v = (u16)((kind == K_INC) ? v + 1 : v - 1);
            if (!wideA) v &= 0xFF;
            WrWide(ea, v, wideA);
            SetNZ(v, wideA);
        }
        break;
    }
    case K_CPX: {
        u16 v = (mode == M_IMM_X) ? (wideX ? Fetch16() : Fetch8()) : RdWide(Ea(mode, false), wideX);
        CmpOp(wideX ? x : (u16)(x & 0xFF), v, wideX);
        break;
    }
    case K_CPY: {
        u16 v = (mode == M_IMM_X) ? (wideX ? Fetch16() : Fetch8()) : RdWide(Ea(mode, false), wideX);
        CmpOp(wideX ? y : (u16)(y & 0xFF), v, wideX);
        break;
    }
    case K_BRANCH: {
        s8 rel = (s8)Fetch8();
        bool take = false;
        switch (op) {
        case 0x10: take = !(p & FN); break;   // BPL
        case 0x30: take = (p & FN) != 0; break; // BMI
        case 0x50: take = !(p & FV); break;   // BVC
        case 0x70: take = (p & FV) != 0; break; // BVS
        case 0x90: take = !(p & FC); break;   // BCC
        case 0xB0: take = (p & FC) != 0; break; // BCS
        case 0xD0: take = !(p & FZ); break;   // BNE
        case 0xF0: take = (p & FZ) != 0; break; // BEQ
        case 0x80: take = true; break;        // BRA
        case 0x82: {                          // BRL
            s16 r16 = (s16)((u8)rel | (Fetch8() << 8));
            pc = (u16)(pc + r16);
            break;
        }
        }
        if (op != 0x82 && take) {
            u16 old = pc;
            pc = (u16)(pc + rel);
            cs += 1;
            if (e && ((old ^ pc) & 0xFF00)) cs += 1;
        }
        break;
    }
    case K_BRK: pc++; DoBrk(false); break;
    case K_COP: pc++; DoBrk(true); break;
    case K_WDM: pc++; break;
    case K_STP: stopped = true; break;
    case K_WAI: waiting = true; break;
    case K_NOP: break;
    case K_CLC: p &= (u8)~FC; break;
    case K_SEC: p |= FC; break;
    case K_CLI: p &= (u8)~FI; break;
    case K_SEI: p |= FI; break;
    case K_CLD: p &= (u8)~FD; break;
    case K_SED: p |= FD; break;
    case K_CLV: p &= (u8)~FV; break;
    case K_REP: {
        u8 m = Fetch8();
        p &= (u8)~m;
        if (e) p |= (FM | FX);
        if (x8()) { x &= 0xFF; y &= 0xFF; }
        break;
    }
    case K_SEP: {
        u8 m = Fetch8();
        p |= m;
        if (e) p |= (FM | FX);
        if (x8()) { x &= 0xFF; y &= 0xFF; }
        break;
    }
    case K_XCE: {
        bool oldE = e;
        e = (p & FC) != 0;
        if (e) { p |= (FM | FX); sp = (u16)(0x0100 | (sp & 0xFF)); }
        if (oldE) p |= FC; else p &= (u8)~FC;
        break;
    }
    case K_XBA: {
        c = (u16)((c >> 8) | (c << 8));
        SetNZ((u16)(c & 0xFF), false);
        break;
    }
    case K_TAX: x = wideX ? c : (u16)(c & 0xFF); SetNZ(x, wideX); break;
    case K_TAY: y = wideX ? c : (u16)(c & 0xFF); SetNZ(y, wideX); break;
    case K_TXA: c = wideA ? x : (u16)((c & 0xFF00) | (x & 0xFF)); SetNZ(c, wideA); break;
    case K_TYA: c = wideA ? y : (u16)((c & 0xFF00) | (y & 0xFF)); SetNZ(c, wideA); break;
    case K_TSX: x = wideX ? sp : (u16)(sp & 0xFF); SetNZ(x, wideX); break;
    case K_TXS: sp = wideX ? x : (u16)(x & 0xFF); if (e) sp = (u16)(0x0100 | (sp & 0xFF)); break;
    case K_TXY: y = x; SetNZ(y, wideX); break;
    case K_TYX: x = y; SetNZ(x, wideX); break;
    case K_TCD: d = c; SetNZ(d, true); break;
    case K_TDC: c = d; SetNZ(c, true); break;
    case K_TSC: c = sp; SetNZ(c, true); break;
    case K_TCS: sp = c; if (e) sp = (u16)(0x0100 | (sp & 0xFF)); break;
    // R1856: 65816 原生模式(E=0) PHP/PLP 保留完整 M/X 位，仅 E=1 强制 |0x30（修复所有真 SNES 16位 C/汇编函数 PLP 崩溃）
    case K_PHP: Push8(e ? (u8)(p | 0x30) : p); cs++; break;
    case K_PHA: if (wideA) Push16(c); else Push8((u8)c); cs++; break;
    case K_PHX: if (wideX) Push16(x); else Push8((u8)x); cs++; break;
    case K_PHY: if (wideX) Push16(y); else Push8((u8)y); cs++; break;
    case K_PHB: Push8(dbr); cs++; break;
    case K_PHK: Push8(pbr); cs++; break;
    case K_PHD: Push16(d); cs++; break;
    case K_PEI: { u16 dp = (u16)(d + Fetch8()); Push16Linear((u16)(Rd(dp) | (Rd((u16)(dp + 1)) << 8))); cs += 4; break; }   // R325
    case K_PEA: Push16Linear(Fetch16()); cs += 3; break;   // R325
    case K_PER: { s16 rel = (s16)Fetch16(); Push16Linear((u16)(pc + rel)); cs += 4; break; }   // R325
    case K_PLP: {
        u8 v = Pop8();
        p = e ? (u8)((v & 0xCF) | 0x30) : v;
        if (e) { p |= (FM | FX); sp = (u16)(0x0100 | (sp & 0xFF)); }
        if (x8()) { x &= 0xFF; y &= 0xFF; }
        cs += 2;
        break;
    }
    case K_PLA: {
        if (wideA) c = Pop16(); else c = (u16)((c & 0xFF00) | Pop8());
        SetNZ(wideA ? c : (u16)(c & 0xFF), wideA);
        cs += 2;
        break;
    }
    case K_PLX: x = wideX ? Pop16() : (u16)(Pop8()); SetNZ(x, wideX); cs += 2; break;
    case K_PLY: y = wideX ? Pop16() : (u16)(Pop8()); SetNZ(y, wideX); cs += 2; break;
    case K_PLD: d = Pop16(); SetNZ(d, true); cs += 2; break;
    case K_PLB: dbr = Pop8Linear(); SetNZ(dbr, false); cs += 2; break;   // R324
    case K_INX: x = wideX ? (u16)(x + 1) : (u16)((x + 1) & 0xFF); SetNZ(x, wideX); break;
    case K_INY: y = wideX ? (u16)(y + 1) : (u16)((y + 1) & 0xFF); SetNZ(y, wideX); break;
    case K_DEX: x = wideX ? (u16)(x - 1) : (u16)((x - 1) & 0xFF); SetNZ(x, wideX); break;
    case K_DEY: y = wideX ? (u16)(y - 1) : (u16)((y - 1) & 0xFF); SetNZ(y, wideX); break;
    case K_JMP:
        if (mode == M_JMPIND) {
            u16 a = Fetch16();
            pc = (u16)(Rd(a) | (Rd((u16)(a + 1)) << 8));
        } else if (mode == M_JMPINDX) {
            // R1863: 65816 规范 JMP (abs,X) (0x7C) 从程序 Bank PBR 读取跳转表（而非 Bank 00）
            u16 a = (u16)(Fetch16() + x);
            u32 pb = (u32)pbr << 16;
            pc = (u16)(Rd(pb | a) | (Rd(pb | (u16)(a + 1)) << 8));
        } else {
            pc = Fetch16();
        }
        cs++;
        break;
    case K_JML:
        if (mode == M_LONGIN) {
            u16 a = Fetch16();
            u32 t = (u32)Rd(a) | ((u32)Rd((u16)(a + 1)) << 8) | ((u32)Rd((u16)(a + 2)) << 16);
            pbr = (u8)(t >> 16);
            pc = (u16)t;
        } else {
            u32 t = Fetch24();
            pbr = (u8)(t >> 16);
            pc = (u16)t;
        }
        cs += 2;
        break;
    case K_JSR:
        if (mode == M_JSRINDX) {
            // R1863: 65816 规范 JSR (abs,X) (0xFC) 从程序 Bank PBR 读取跳转表（而非 Bank 00）
            u16 a = (u16)(Fetch16() + x);
            u32 pb = (u32)pbr << 16;
            u16 t = (u16)(Rd(pb | a) | (Rd(pb | (u16)(a + 1)) << 8));
            Push16((u16)(pc - 1));
            pc = t;
        } else {
            u16 t = Fetch16();
            Push16((u16)(pc - 1));
            pc = t;
        }
        cs += 4;
        break;
    case K_JSL: {
        // R325c：JSL 与 RTL 必须成对 —— RTL 用线性弹出，JSL 就用线性压栈（语料 22.e 74 条 + 6b 剩余）
        u32 t = Fetch24();
        Push8Linear(pbr);
        Push16Linear((u16)(pc - 1));
        pbr = (u8)(t >> 16);
        pc = (u16)t;
        cs += 6;
        break;
    }
    case K_RTS: pc = (u16)(Pop16() + 1); cs += 4; break;
    // R324：RTL 的三个字节都按不绕页弹出（语料 6b.e 要求）
    case K_RTL: {
        const u8 plo = Pop8Linear();
        const u8 phi = Pop8Linear();
        pc = (u16)(((u16)(plo | (phi << 8))) + 1);
        pbr = Pop8Linear();
        cs += 4;
        break;
    }
    case K_RTI: {
        u8 pv = Pop8();
        p = e ? (u8)(pv | 0x30) : pv;
        pc = Pop16();
        if (!e) pbr = Pop8();
        if (e) { p |= (FM | FX); sp = (u16)(0x0100 | (sp & 0xFF)); }
        if (x8()) { x &= 0xFF; y &= 0xFF; }
        cs += 4;
        break;
    }
    case K_MVN: case K_MVP: {
        // ★ 第 114 轮（外部语料 44/54 = MVN/MVP）：按"一条指令搬完整块"实现。
        //   真机是每搬一字节就把 PC 回退 3 重取指令（可被中断打断），单步测试模型则是
        //   一次性跑到计数器耗完 —— 两者语义等价，这里取后者（也更快）。
        //   计数口径：仿真模式只递减 A 的低 8 位、以 0xFF 结束（并把 B 置 FF）。
        // ★ 编码顺序是 **目的 bank 在前、源 bank 在后**（MVN src,dst 汇编成 54 dst src）。
        //   第一版读反了 ⇒ 源/目的互换、DBR 也被设错（外部用例 44 e 1 逮到）。
        const u8 dst = Fetch8();
        const u8 src = Fetch8();
        dbr = dst;                        // ★ MVN/MVP 结束会把 DBR 设成**目的** bank
        for (;;) {
            Wr(((u32)dst << 16) | y, Rd(((u32)src << 16) | x));
            // 仿真/8位索引模式下 X/Y 是 8 位：增量必须在该字节内回绕，且高字节保持 0
            if (x8()) {
                const int step = (kind == K_MVN) ? 1 : -1;
                x = (u16)((u8)(x + step));
                y = (u16)((u8)(y + step));
            } else if (kind == K_MVN) { x = (u16)(x + 1); y = (u16)(y + 1); }
            else { x = (u16)(x - 1); y = (u16)(y - 1); }
            // 实测（44.e 的 cycles 数组）：迭代次数 = **完整 16 位 A + 1**，
            // 仿真模式也不例外（A=0121h ⇒ 290 次）。
            c = (u16)(c - 1);
            if (c == 0xFFFF) break;
        }
        cs += 5;
        break;
    }
    default: break;
    }

    // ★ 第 107 轮（外部单步测试集逮到）：仿真模式下 **S 的高字节恒为 $01**。
    //   即使本指令完全不碰栈，寄存器读出的 S 也已经规范化（测试集 final.s = 0x01xx）。
    //   旧实现只在 PUSH/POP/RTI 里顺手做过，纯寄存器路径（以及指令尾）漏掉了。
    if (e) sp = (u16)(0x0100 | (sp & 0xFF));

    cyc += (u64)cs;
}

void SFC::Step(int cycles)
{
    u64 end = cyc + (u64)cycles;
    while (cyc < end) {
        if (stopped) { cyc = end; break; }
        if (waiting) { cyc += 4; continue; }
        ExecOne();
    }
}

// ======================== 渲染 ========================
u16 SFC::CgramColor(int idx) const
{
    (void)s_sfcLutReady;
    return s_sfc555to565[cgram[idx & 0xFF] & 0x7FFF];
}

u16 SFC::ShadeColor(u16 c, int bright) const
{
    if (bright >= 15) return c;
    const u32 mul = (u32)(bright + 1);
    const u32 r = (((c >> 11) & 31u) * mul) >> 4;
    const u32 g = (((c >> 5) & 63u) * mul) >> 4;
    const u32 b = ((c & 31u) * mul) >> 4;
    return (u16)((r << 11) | (g << 5) | b);
}

void SFC::RenderFrame()
{
    for (int y = 0; y < 224; y++) RenderLine(y);
    // ★ 第 401 轮：hi-res（Mode 5/6）的**真子像素配对**。
    //   做法：把整行按"只开 BG1"和"只开 BG2"各渲染一次（`tm` 的 bit0/bit1 是层使能），
    //   BG1 写偶数列、BG2 写奇数列 —— 这正是 Mode 5 的定义（两层各 4bpp，左右子像素交替）。
    //   仍然**不含** 8bpp 合成（BG1 低位 + BG2 高位拼成 256 色），也不含隔行（R402）。
    //   代价：hi-res 模式下每帧多渲染两遍（仅该模式；常规模式完全不受影响）。
    if (OutWidth() == 512) {
        const u8 savedTm = tm;
        for (int pass = 0; pass < 2; pass++) {
            tm = (u8)(savedTm & (pass == 0 ? 0x01 : 0x02));      // 只留 BG1 / 只留 BG2
            for (int y = 0; y < 224; y++) {
                RenderLine(y);
                const u16* srow = fbSfc + y * 256;
                u16* drow = fbSfcHi + y * 512;
                for (int x = 0; x < 256; x++) drow[x * 2 + pass] = srow[x];
            }
        }
        tm = savedTm;
        hiResPasses += 2;
    }

    // ★ 第 402 轮：隔行 —— 把本帧的 224 行按场写入 448 行缓冲的偶/奇数行；
    //   另一场保留上一帧内容（真机就是这样扫描的）。宽带时从 fbSfcHi 取，否则从 fbSfc。
    if (OutHeight() == 448) {
        const int field = fieldParity & 1;
        const int sw = OutWidth();
        for (int y = 0; y < 224; y++) {
            const u16* srow = (sw == 512) ? (fbSfcHi + y * 512) : (fbSfc + y * 256);
            u16* drow = fbSfcI + (size_t)(y * 2 + field) * 512;
            if (sw == 512) memcpy(drow, srow, 512 * sizeof(u16));
            else for (int x = 0; x < 256; x++) { drow[x * 2] = srow[x]; drow[x * 2 + 1] = srow[x]; }
        }
        fieldParity = (u8)(field ^ 1);
        interlaceFields++;
    }
}

void SFC::RenderLine(int y)
{
    if (y < 0 || y >= 224) return;
    u16* const dstRow = fbSfc + y * 256;
    const int bright = inidisp & 0x0F;
    if ((inidisp & 0x80) || bright == 0) {
        std::memset(dstRow, 0, 256 * sizeof(u16));
        return;
    }
    const int mode = bgmode & 7;

    // 各 BG 的色深 / 基础优先级
    int bpp[4] = {0, 0, 0, 0};
    int baseP[4] = {0, 0, 0, 0};
    int nbg = 0;
    switch (mode) {
    case 0: bpp[0]=bpp[1]=bpp[2]=bpp[3]=2; baseP[0]=7; baseP[1]=6; baseP[2]=3; baseP[3]=2; nbg=4; break;
    case 1: bpp[0]=bpp[1]=4; bpp[2]=2; baseP[0]=6; baseP[1]=5; baseP[2]=(bgmode&8)?11:1; nbg=3; break;
    case 2: bpp[0]=bpp[1]=4; bpp[2]=2; baseP[0]=6; baseP[1]=5; baseP[2]=1; nbg=3; break;
    case 3: bpp[0]=8; bpp[1]=4; baseP[0]=7; baseP[1]=5; nbg=2; break;
    case 4: bpp[0]=8; bpp[1]=2; baseP[0]=7; baseP[1]=5; nbg=2; break;
    case 5: bpp[0]=4; bpp[1]=2; baseP[0]=6; baseP[1]=5; nbg=2; break;
    case 6: bpp[0]=4; baseP[0]=6; nbg=1; break;
    case 7: bpp[0]=8; baseP[0]=6; nbg=1; break;
    default: nbg = 0; break;
    }

    const bool trace = SfcTraceOn();
    // 本行有效精灵
    struct Spr { int x, y, w, h, tile, attr, pal, prio; };
    Spr lspr[128]; int nspr = 0;
    if ((tm | ts) & 0x10) {
        const int szsel = (obsel >> 5) & 7;
        static const int smallW[8] = {8, 8, 8, 16, 16, 32, 16, 16};
        static const int smallH[8] = {8, 8, 8, 16, 16, 32, 32, 32};
        static const int largeW[8] = {16, 32, 64, 32, 64, 64, 32, 32};
        static const int largeH[8] = {16, 32, 64, 32, 64, 64, 64, 32};
        const int sw = smallW[szsel], sh = smallH[szsel], lw = largeW[szsel], lh = largeH[szsel];
        for (int i = 0; i < 128; i++) {
            const u8 b0 = oam[i * 4], b1 = oam[i * 4 + 1], b2 = oam[i * 4 + 2], b3 = oam[i * 4 + 3];
            const u8 hi = oam[0x200 + (i >> 2)];
            const bool large = ((hi >> ((i & 3) * 2 + 1)) & 1) != 0;
            int sx = b0 | (((hi >> ((i & 3) * 2)) & 1) << 8);
            if (sx >= 256) sx -= 512;
            const int sy = b1;
            const int w = large ? lw : sw;
            const int h = large ? lh : sh;
            const int dy = (y - sy) & 0xFF;
            if (dy >= h) continue;
            Spr& s = lspr[nspr++];
            s.x = sx; s.y = sy; s.w = w; s.h = h;
            s.tile = b2 | ((b3 & 1) << 8);
            s.attr = b3;
            s.pal = (b3 >> 1) & 7;
            static const int pr[4] = {2, 4, 7, 10};
            s.prio = pr[(b3 >> 4) & 3];
            if (nspr >= 128) break;
        }
        if (__builtin_expect(trace && y == 16, 0)) LOGI("SFC spr trace: nspr=%d tm=%02X obsel=%02X oam0=%d,%d", nspr, tm, obsel, oam[0], oam[1]);
    }

    // 扫描线级常量外提
    u32 bgMapBase[4] = {}, bgCb[4] = {};
    int bgSize[4] = {}, bgWMask[4] = {}, bgHMask[4] = {};
    for (int bg = 0; bg < nbg; bg++) {
        const int sc = bgsc[bg];
        bgMapBase[bg] = (u32)(sc & 0xFC) << 8;
        bgSize[bg] = sc & 3;
        bgWMask[bg] = ((sc & 1) ? 511 : 255);
        bgHMask[bg] = ((sc & 2) ? 511 : 255);
        if (bg == 0) bgCb[bg] = (u32)(bg12nba & 0xF) << 12;
        else if (bg == 1) bgCb[bg] = (u32)((bg12nba >> 4) & 0xF) << 12;
        else if (bg == 2) bgCb[bg] = (u32)(bg34nba & 0xF) << 12;
        else bgCb[bg] = (u32)((bg34nba >> 4) & 0xF) << 12;
    }
    const u32 sprBase = (u32)(obsel & 7) << 13;
    const u32 sprGap  = (u32)((obsel >> 3) & 3) << 12;
    const int mosSize = (mosaic >> 4) & 0x0F;
    const u8  mosEn   = mosaic & 0x0F;

    const int mathSel = (cgwsel >> 4) & 3;
    const int forceSel = (cgwsel >> 6) & 3;
    const bool subFromScreen = (cgwsel & 0x02) != 0;
    const bool needSub = subFromScreen && (ts != 0) && (mathSel != 3) && ((cgadsub & 0x3F) != 0);

    // 预计算激活的窗口掩码（仅当该层启用了窗口时才计算，常见扫描线零开销）
    u8 winMask[6][256];
    bool winActive[6] = {};
    const u8 anyLayerWinMask = (u8)((tmw & tm) | (needSub ? (tsw & ts) : 0));
    const bool needMathWin = (mathSel == 1 || mathSel == 2 || forceSel == 1 || forceSel == 2);
    if ((anyLayerWinMask || needMathWin) && ((window[0] | window[1] | window[2]) != 0)) {
        const int w1l = window[3], w1r = window[4];
        const int w2l = window[5], w2r = window[6];
        for (int layer = 0; layer < 6; ++layer) {
            if (layer < 5 && !(anyLayerWinMask & (1u << layer))) continue;
            if (layer == 5 && !needMathWin) continue;
            const int sel = (layer < 2) ? ((window[0] >> (layer * 4)) & 0x0F)
                          : (layer < 4) ? ((window[1] >> ((layer - 2) * 4)) & 0x0F)
                          : (layer == 4) ? (window[2] & 0x0F) : ((window[2] >> 4) & 0x0F);
            const int w1 = sel & 3, w2 = (sel >> 2) & 3;
            if (!w1 && !w2) continue;
            winActive[layer] = true;
            const int logic = (layer < 4) ? ((wbglog >> (layer * 2)) & 3)
                                          : ((wobjlog >> (layer == 4 ? 0 : 2)) & 3);
            for (int x = 0; x < 256; ++x) {
                const bool in1 = (x >= w1l && x <= w1r);
                const bool in2 = (x >= w2l && x <= w2r);
                const bool a1 = w1 ? ((w1 == 1) ? in1 : !in1) : false;
                const bool a2 = w2 ? ((w2 == 1) ? in2 : !in2) : false;
                bool inside;
                if (w1 && w2) {
                    if (logic == 0) inside = a1 || a2;
                    else if (logic == 1) inside = a1 && a2;
                    else if (logic == 2) inside = a1 != a2;
                    else inside = a1 == a2;
                } else {
                    inside = w1 ? a1 : a2;
                }
                winMask[layer][x] = inside ? 1u : 0u;
            }
        }
    }

    // 图层优先 + 瓦片跨度扫描线合成器（每 8 像素仅取一次 tilemap 与位平面，跳过空瓦片）
    auto renderScreen = [&](u8 mask, u8 tmwsel, u8 outLayer[256], u8 outCidx[256]) {
        s8 bestP[256];
        std::memset(bestP, -1, 256);
        std::memset(outLayer, 6, 256);
        std::memset(outCidx, 0, 256);
        if (!mask) return;

        for (int bg = 0; bg < nbg; ++bg) {
            const int bgBpp = bpp[bg];
            if (!bgBpp || !(mask & (1u << bg))) continue;
            const bool bgWin = ((tmwsel >> bg) & 1u) != 0 && winActive[bg];
            const u8* const wBuf = bgWin ? winMask[bg] : nullptr;
            const bool mosBg = (mosSize != 0) && ((mosEn & (1u << bg)) != 0);

            if (mode == 7 && bg == 0) {
                const int sy0 = mosBg ? (y - (y % (mosSize + 1))) : y;
                const s32 a7 = (s32)(s16)m7a, b7 = (s32)(s16)m7b;
                const s32 c7 = (s32)(s16)m7c, d7 = (s32)(s16)m7d;
                const s32 cy = (s32)sy0 - m7y + m7vofs;
                const int over = (m7sel >> 6) & 3;
                const bool flipX = (m7sel & 1) != 0;
                const bool flipY = (m7sel & 2) != 0;
                s32 accX = a7 * ((s32)0 - m7x + m7hofs) + b7 * cy;
                s32 accY = c7 * ((s32)0 - m7x + m7hofs) + d7 * cy;
                for (int x = 0; x < 256; ++x) {
                    if (wBuf && wBuf[x]) { accX += a7; accY += c7; continue; }
                    s32 ox, oy;
                    if (!mosBg) {
                        ox = (accX >> 8) + m7x;
                        oy = (accY >> 8) + m7y;
                        accX += a7;
                        accY += c7;
                    } else {
                        const s32 cx = (s32)(x - (x % (mosSize + 1))) - m7x + m7hofs;
                        ox = ((a7 * cx + b7 * cy) >> 8) + m7x;
                        oy = ((c7 * cx + d7 * cy) >> 8) + m7y;
                    }
                    if (flipX) ox = 255 - ox;
                    if (flipY) oy = 255 - oy;
                    if (ox < 0 || ox >= 1024 || oy < 0 || oy >= 1024) {
                        if (over == 2) continue;
                        if (over == 3) { ox = 0; oy = 0; }
                        else { ox &= 1023; oy &= 1023; }
                    }
                    const u8 tile = (u8)(vram[(((oy >> 3) & 127) * 128 + ((ox >> 3) & 127)) & 0x7FFF] & 0xFF);
                    const int pix = (vram[(tile * 64 + (oy & 7) * 8 + (ox & 7)) & 0x7FFF] >> 8) & 0xFF;
                    if (!pix) continue;
                    const s8 prio = (s8)(baseP[0] + ((tile & 0x80) ? 1 : 0));
                    if (prio > bestP[x]) { bestP[x] = prio; outLayer[x] = 0; outCidx[x] = (u8)pix; }
                }
                continue;
            }

            const bool bigTile = (bgmode & (0x10 << bg)) != 0;
            const int size = bgSize[bg];
            const u32 mapBase = bgMapBase[bg];
            const u32 cb = bgCb[bg];
            const int hofs = bghofs[bg];
            const int vofs = bgvofs[bg];
            const int mode0PBase = (mode == 0) ? (bg * 0x20) : 0;
            const s8 loPrio = (mode == 1) ? (bg == 0 ? 6 : (bg == 1 ? 5 : 1)) : (s8)baseP[bg];
            const s8 hiPrio = (mode == 1) ? (bg == 0 ? 9 : (bg == 1 ? 8 : ((bgmode & 8) ? 11 : 3))) : (s8)(baseP[bg] + 1);

            if (!mosBg && !bigTile) {
                const int wMask = bgWMask[bg];
                const int hMask = bgHMask[bg];
                const int sy = (y + vofs) & hMask;
                const u32 screenY = (size >= 2 && sy >= 256) ? (size == 3 ? 0x800u : 0x400u) : 0u;
                const u32 rowBase = mapBase + screenY + (u32)((sy & 255) >> 3) * 32u;
                const int pyRaw = sy & 7;
                const int tileMask = (bgBpp == 8) ? 0x1FF : 0x3FF;

                int x = 0;
                while (x < 256) {
                    const int sx = (x + hofs) & wMask;
                    const int fineX = sx & 7;
                    int span = 8 - fineX;
                    if (x + span > 256) span = 256 - x;

                    const u32 screenX = ((size & 1) && sx >= 256) ? 0x400u : 0u;
                    const u32 mapAddr = rowBase + screenX + (u32)((sx & 255) >> 3);
                    const u16 entry = vram[mapAddr & 0x7FFF];
                    const int tile = entry & tileMask;
                    const int pal = (entry >> 10) & 7;
                    const s8 prio = (entry & 0x2000) ? hiPrio : loPrio;
                    const int py = (entry & 0x8000) ? (7 - pyRaw) : pyRaw;
                    const bool hflip = (entry & 0x4000) != 0;

                    if (bgBpp == 2) {
                        const u16 w0 = vram[(cb + (u32)tile * 8u + (u32)py) & 0x7FFF];
                        if (w0 != 0) {
                            const u8 pbase = (u8)(mode0PBase + pal * 4);
                            for (int k = 0; k < span; ++k) {
                                const int xx = x + k;
                                if (wBuf && wBuf[xx]) continue;
                                const int bit = hflip ? (fineX + k) : (7 - (fineX + k));
                                const int pix = (int)((w0 >> bit) & 1u) | (int)(((w0 >> (8 + bit)) & 1u) << 1);
                                if (pix && prio > bestP[xx]) {
                                    bestP[xx] = prio; outLayer[xx] = (u8)bg; outCidx[xx] = (u8)(pbase + pix);
                                }
                            }
                        }
                    } else if (bgBpp == 4) {
                        const u32 ta = cb + (u32)tile * 16u + (u32)py;
                        const u16 w0 = vram[ta & 0x7FFF];
                        const u16 w1 = vram[(ta + 8u) & 0x7FFF];
                        if ((w0 | w1) != 0) {
                            const u8 pbase = (u8)(mode0PBase + pal * 16);
                            for (int k = 0; k < span; ++k) {
                                const int xx = x + k;
                                if (wBuf && wBuf[xx]) continue;
                                const int bit = hflip ? (fineX + k) : (7 - (fineX + k));
                                const int pix = (int)((w0 >> bit) & 1u) | (int)(((w0 >> (8 + bit)) & 1u) << 1)
                                              | (int)(((w1 >> bit) & 1u) << 2) | (int)(((w1 >> (8 + bit)) & 1u) << 3);
                                if (pix && prio > bestP[xx]) {
                                    bestP[xx] = prio; outLayer[xx] = (u8)bg; outCidx[xx] = (u8)(pbase + pix);
                                }
                            }
                        }
                    } else {
                        const u32 ta = cb + (u32)tile * 32u + (u32)py;
                        const u16 w0 = vram[ta & 0x7FFF];
                        const u16 w1 = vram[(ta + 8u) & 0x7FFF];
                        const u16 w2 = vram[(ta + 16u) & 0x7FFF];
                        const u16 w3 = vram[(ta + 24u) & 0x7FFF];
                        if ((w0 | w1 | w2 | w3) != 0) {
                            for (int k = 0; k < span; ++k) {
                                const int xx = x + k;
                                if (wBuf && wBuf[xx]) continue;
                                const int bit = hflip ? (fineX + k) : (7 - (fineX + k));
                                const int pix = (int)((w0 >> bit) & 1u) | (int)(((w0 >> (8 + bit)) & 1u) << 1)
                                              | (int)(((w1 >> bit) & 1u) << 2) | (int)(((w1 >> (8 + bit)) & 1u) << 3)
                                              | (int)(((w2 >> bit) & 1u) << 4) | (int)(((w2 >> (8 + bit)) & 1u) << 5)
                                              | (int)(((w3 >> bit) & 1u) << 6) | (int)(((w3 >> (8 + bit)) & 1u) << 7);
                                if (pix && prio > bestP[xx]) {
                                    bestP[xx] = prio; outLayer[xx] = (u8)bg; outCidx[xx] = (u8)pix;
                                }
                            }
                        }
                    }
                    x += span;
                }
            } else {
                // 马赛克或 16x16 大瓦片回退路径（语义与逐像素版 100% 一致）
                const int wMask = bigTile ? ((size & 1) ? 1023 : 511) : bgWMask[bg];
                const int hMask = bigTile ? ((size & 2) ? 1023 : 511) : bgHMask[bg];
                const int scrSpan = bigTile ? 512 : 256;
                const int sy0 = mosBg ? (y - (y % (mosSize + 1))) : y;
                const int sy = (sy0 + vofs) & hMask;
                const int ly = sy & (scrSpan - 1);
                const int tileMask = (bgBpp == 8) ? 0x1FF : 0x3FF;
                for (int x = 0; x < 256; ++x) {
                    if (wBuf && wBuf[x]) continue;
                    const int sx0 = mosBg ? (x - (x % (mosSize + 1))) : x;
                    const int sx = (sx0 + hofs) & wMask;
                    int screen = 0;
                    if (size == 1) screen = (sx >= scrSpan) ? 1 : 0;
                    else if (size == 2) screen = (sy >= scrSpan) ? 1 : 0;
                    else if (size == 3) screen = (sx >= scrSpan ? 1 : 0) + (sy >= scrSpan ? 2 : 0);
                    const int lx = sx & (scrSpan - 1);
                    const u32 mapAddr = mapBase + (u32)screen * 0x400u
                                      + (u32)(ly >> (bigTile ? 4 : 3)) * 32u + (u32)(lx >> (bigTile ? 4 : 3));
                    const u16 entry = vram[mapAddr & 0x7FFF];
                    int tile = entry & tileMask;
                    const int pal = (entry >> 10) & 7;
                    const s8 prio = (entry & 0x2000) ? hiPrio : loPrio;
                    int px, py;
                    if (bigTile) {
                        int bx = lx & 15, by = ly & 15;
                        if (entry & 0x4000) bx = 15 - bx;
                        if (entry & 0x8000) by = 15 - by;
                        tile = (tile + (bx >> 3) + ((by >> 3) << 4)) & tileMask;
                        px = bx & 7; py = by & 7;
                    } else {
                        px = lx & 7; py = ly & 7;
                        if (entry & 0x4000) px = 7 - px;
                        if (entry & 0x8000) py = 7 - py;
                    }
                    const int bit = 7 - px;
                    int pix = 0;
                    if (bgBpp == 2) {
                        const u16 w0 = vram[(cb + (u32)tile * 8u + (u32)py) & 0x7FFF];
                        pix = (int)((w0 >> bit) & 1u) | (int)(((w0 >> (8 + bit)) & 1u) << 1);
                    } else if (bgBpp == 4) {
                        const u32 ta = cb + (u32)tile * 16u + (u32)py;
                        const u16 w0 = vram[ta & 0x7FFF], w1 = vram[(ta + 8u) & 0x7FFF];
                        pix = (int)((w0 >> bit) & 1u) | (int)(((w0 >> (8 + bit)) & 1u) << 1)
                            | (int)(((w1 >> bit) & 1u) << 2) | (int)(((w1 >> (8 + bit)) & 1u) << 3);
                    } else {
                        const u32 ta = cb + (u32)tile * 32u + (u32)py;
                        const u16 w0 = vram[ta & 0x7FFF], w1 = vram[(ta + 8u) & 0x7FFF];
                        const u16 w2 = vram[(ta + 16u) & 0x7FFF], w3 = vram[(ta + 24u) & 0x7FFF];
                        pix = (int)((w0 >> bit) & 1u) | (int)(((w0 >> (8 + bit)) & 1u) << 1)
                            | (int)(((w1 >> bit) & 1u) << 2) | (int)(((w1 >> (8 + bit)) & 1u) << 3)
                            | (int)(((w2 >> bit) & 1u) << 4) | (int)(((w2 >> (8 + bit)) & 1u) << 5)
                            | (int)(((w3 >> bit) & 1u) << 6) | (int)(((w3 >> (8 + bit)) & 1u) << 7);
                    }
                    if (!pix) continue;
                    if (prio > bestP[x]) {
                        bestP[x] = prio;
                        outLayer[x] = (u8)bg;
                        outCidx[x] = (bgBpp == 8) ? (u8)pix : (u8)(mode0PBase + pal * (bgBpp == 4 ? 16 : 4) + pix);
                    }
                }
            }
        }

        // 精灵层：按 OAM 顺序首个非透明像素锁死该列（sprHit[x]=1），再与 BG 比 prio
        if (nspr > 0 && (mask & 0x10)) {
            const bool sprWin = ((tmwsel >> 4) & 1u) != 0 && winActive[4];
            const u8* const wBuf = sprWin ? winMask[4] : nullptr;
            u8 sprHit[256] = {};
            for (int i = 0; i < nspr; ++i) {
                const Spr& s = lspr[i];
                const int x0 = s.x < 0 ? 0 : s.x;
                const int x1 = (s.x + s.w > 256) ? 256 : (s.x + s.w);
                if (x0 >= x1) continue;
                int ty = (y - s.y) & 0xFF;
                if (s.attr & 0x80) ty = s.h - 1 - ty;
                const int tileHi = s.tile & 0x100;
                const int tileRow = (((s.tile >> 4) + (ty >> 3)) & 0xF) << 4;
                const int py = ty & 7;
                const u32 tb = tileHi ? (sprBase + sprGap) : sprBase;
                const bool hflip = (s.attr & 0x40) != 0;
                const u8 palBase = (u8)(128 + s.pal * 16);
                const s8 sPrio = (s8)s.prio;

                int x = x0;
                while (x < x1) {
                    const int tx = hflip ? (s.w - 1 - (x - s.x)) : (x - s.x);
                    const int tileX = tx >> 3;
                    const int px0 = tx & 7;
                    int span = hflip ? (px0 + 1) : (8 - px0);
                    if (x + span > x1) span = x1 - x;

                    const int tile = tileHi | tileRow | ((s.tile + tileX) & 0xF);
                    const u32 ta = tb + (u32)tile * 16u + (u32)py;
                    const u16 w0 = vram[ta & 0x7FFF];
                    const u16 w1 = vram[(ta + 8u) & 0x7FFF];
                    if ((w0 | w1) != 0) {
                        for (int k = 0; k < span; ++k) {
                            const int xx = x + k;
                            if (sprHit[xx]) continue;
                            if (wBuf && wBuf[xx]) continue;
                            const int px = hflip ? (px0 - k) : (px0 + k);
                            const int bit = 7 - px;
                            const int pix = (int)((w0 >> bit) & 1u) | (int)(((w0 >> (8 + bit)) & 1u) << 1)
                                          | (int)(((w1 >> bit) & 1u) << 2) | (int)(((w1 >> (8 + bit)) & 1u) << 3);
                            if (!pix) continue;
                            sprHit[xx] = 1;
                            if (sPrio >= bestP[xx]) {
                                bestP[xx] = sPrio; outLayer[xx] = 4; outCidx[xx] = (u8)(palBase + pix);
                            }
                        }
                    }
                    x += span;
                }
            }
        }
    };

    u8 mLayer[256], mIdx[256], sLayer[256], sIdx[256];
    renderScreen(tm, tmw, mLayer, mIdx);
    if (needSub) renderScreen(ts, tsw, sLayer, sIdx);

    const u16 bg0Color = (u16)(cgram[0] & 0x7FFF);
    const bool noColorMath = (forceSel == 0) && (mathSel == 3 || (cgadsub & 0x3F) == 0);

    // 极速直出路径：满亮度 + 无色彩运算/强黑（覆盖绝大多数 2D/农田/对话框扫描线）
    if (noColorMath && bright >= 15 && __builtin_expect(!trace, 1)) {
        for (int x = 0; x < 256; ++x) {
            const u16 mcol = (mLayer[x] != 6) ? (u16)(cgram[mIdx[x]] & 0x7FFF) : bg0Color;
            dstRow[x] = s_sfc555to565[mcol];
        }
        return;
    }

    auto cmix = [](int a, int b, bool sub, bool half) -> int {
        int r = sub ? (a - b) : (a + b);
        if (half) r >>= 1;
        return r < 0 ? 0 : (r > 31 ? 31 : r);
    };

    const bool subOp = (cgadsub & 0x80) != 0;
    const bool halfOp = (cgadsub & 0x40) != 0 && (cgwsel & 0x02) != 0;
    const u8* const mathW = winActive[5] ? winMask[5] : nullptr;

    for (int x = 0; x < 256; ++x) {
        const u8 ml = mLayer[x];
        const u8 mi = mIdx[x];
        u16 mcol = (ml != 6) ? (u16)(cgram[mi] & 0x7FFF) : bg0Color;
        const bool inWin = mathW ? (mathW[x] != 0) : false;

        bool forceBlack;
        if (forceSel == 3) forceBlack = true;
        else if (forceSel == 0) forceBlack = false;
        else forceBlack = (forceSel == 2) ? inWin : !inWin;
        if (forceBlack) mcol = 0;

        bool mathOn;
        if (mathSel == 0) mathOn = true;
        else if (mathSel == 3) mathOn = false;
        else mathOn = (mathSel == 1) ? inWin : !inWin;

        bool target = false;
        if (mathOn) {
            if (ml == 6) target = ((cgadsub >> 5) & 1u) != 0;
            else if (ml == 4) target = (((mi - 128) >> 4) >= 4) && (((cgadsub >> 4) & 1u) != 0);
            else target = ((cgadsub >> ml) & 1u) != 0;
        }

        u16 out = mcol;
        if (mathOn && target) {
            const u16 scol = (needSub && sLayer[x] != 6) ? (u16)(cgram[sIdx[x]] & 0x7FFF) : fixedColor;
            const int r = cmix(mcol & 31, scol & 31, subOp, halfOp);
            const int g = cmix((mcol >> 5) & 31, (scol >> 5) & 31, subOp, halfOp);
            const int b = cmix((mcol >> 10) & 31, (scol >> 10) & 31, subOp, halfOp);
            out = (u16)(r | (g << 5) | (b << 10));
        }
        if (__builtin_expect(trace && y == 0 && x == 7, 0)) {
            LOGI("SFC trace: layer=%d idx=%d mcol=%04X out=%04X bright=%d cg1=%04X cgwsel=%02X forceSel=%d",
                 (int)ml, (int)mi, mcol, out, bright, cgram[1], cgwsel, forceSel);
        }
        const u16 rgb565 = s_sfc555to565[out];
        dstRow[x] = (bright >= 15) ? rgb565 : ShadeColor(rgb565, bright);
    }
}

// 占位：避免编译告警（精灵高度 = 宽度，SFC 精灵为正方形）

// ★ 第 131 轮：金手指内存适配器（SFC 是 24 位总线地址空间；须定义在 RunFrame 之前）
struct SfcCheatMem : CheatMem {
    SFC* m;
    explicit SfcCheatMem(SFC* x) : m(x) {}
    u8  rd8 (u32 a) override { return m->Rd(a & 0xFFFFFF); }
    void wr8 (u32 a, u8 v) override { m->Wr(a & 0xFFFFFF, v); }
    u16 rd16(u32 a) override { return (u16)(m->Rd(a & 0xFFFFFF) | (m->Rd((a + 1) & 0xFFFFFF) << 8)); }
    void wr16(u32 a, u16 v) override { m->Wr(a & 0xFFFFFF, (u8)v); m->Wr((a + 1) & 0xFFFFFF, (u8)(v >> 8)); }
    u32 rd32(u32 a) override { return (u32)rd16(a) | ((u32)rd16(a + 2) << 16); }
    void wr32(u32 a, u32 v) override { wr16(a, (u16)v); wr16(a + 2, (u16)(v >> 16)); }
    u32 keyInput() override {
        // SFC 的 $4218-$421B 是自动读取的按键字；金手指的"按键条件"码用它
        return (u32)m->joy1 | (u32)(m->joy2 << 16);
    }
};

SFC::~SFC() { delete cheatMem; cheatMem = nullptr; }

// ======================== 帧推进 ========================
void SFC::RunFrame()
{
    frameStart = cyc;
    curLine = 0;
    inVblank = false;
    HdmaReset();
    // R1856: APU 逐行同步推进（22727/262 ≈ 87 SPC 周期/行），避免主 CPU 在帧内延时等待或发完跳执行命令后 APU 整帧冻结
    if (apuTargetCyc < apu.cyc) apuTargetCyc = apu.cyc;
    const u64 apuFrameBase = apuTargetCyc;
    const u64 apuFrameEnd = apuFrameBase + (u64)kSpcCyclesPerFrame;

    // R1818/R1863: 以增量阈值追踪行边界 + 真机 65816:SPC700 细粒度锁步（每 26 65816 周期同步推进 10 SPC 周期，
    // 严格匹配 59474:22727 真机时钟比，彻底消除 IPL 跳执行后 $F1 清端口竞态且绝不拆裂 16 位 STA $2140）
    const u64 frameEnd = frameStart + (u64)kFrameCycles;
    u64 curLineCyc = frameStart;
    u64 nextLineCyc = frameStart + (u64)kLineCycles;
    u64 nextApuCyc = frameStart + 26u;
    while (cyc < frameEnd) {
        while (__builtin_expect(cyc >= nextLineCyc && curLine < 262, 0)) {
            if (curLine < 224) { HdmaLine(); RenderLine(curLine); }
            // ★ 第 113 轮：H/V 计数定时器中断
            //   VTIME<=261 ⇒ V 计数等于 VTIME 时置标志（每帧 1 次，含 VBlank 区）
            //   VTIME>261  ⇒ 退化为 H-IRQ：每行在 HTIME 处触发（每帧 262 次）
            if (nmitimen & 0x20) {
                if (vtime <= 261) {
                    if (curLine == (int)vtime) { irqFlag = true; irqPending = true; irqHits++; }
                } else {
                    irqFlag = true; irqPending = true; irqHits++;   // H-IRQ：每行一次
                }
            }
            curLine++;
            curLineCyc = nextLineCyc;
            nextLineCyc += (u64)kLineCycles;
            if (curLine == 225) {
                inVblank = true;
                nmiFlag = true;
                if (nmitimen & 0x80) nmiPending = true;
                joy1 = padState;
                joy2 = padState2;
            }
        }
        if (__builtin_expect(cyc >= nextApuCyc, 0)) {
            nextApuCyc += 26u;
            if (__builtin_expect(cyc >= nextApuCyc, 0)) {
                nextApuCyc += ((cyc - nextApuCyc) / 26u + 1u) * 26u;
            }
            const u32 dt = (u32)(cyc - frameStart);
            const u64 apuWant = apuFrameBase + ((u64)dt * (u64)kSpcCyclesPerFrame) / (u64)kFrameCycles;
            if (apu.cyc < apuWant) {
                const u64 d = apuWant - apu.cyc;
                apu.Run((int)(d > 4096u ? 4096u : d));
            }
        }
        vCount = (u16)curLine;
        hCount = (u16)((u32)(cyc - curLineCyc) * 6u);
        if (stopped) { cyc += kLineCycles; continue; }
        if (waiting) {
            if (nmiPending || (irqPending && !(p & FI))) waiting = false;
            else { cyc += 4; continue; }
        }
        ExecOne();
    }
    while (curLine < 262) {
        if (curLine < 224) { HdmaLine(); RenderLine(curLine); }
        // ★ 第 113 轮：尾部循环同样要做 H/V 中断判定，否则 VTIME=261 这一行永远不触发
        if (nmitimen & 0x20) {
            if (vtime <= 261) {
                if (curLine == (int)vtime) { irqFlag = true; irqPending = true; irqHits++; }
            } else {
                irqFlag = true; irqPending = true; irqHits++;
            }
        }
        curLine++;
        if (curLine == 225) {
            inVblank = true;
            nmiFlag = true;
            if (nmitimen & 0x80) nmiPending = true;
            joy1 = padState;
            joy2 = padState2;
        }
    }

    // ★ 第 108 轮 / R1856 / R1863：补齐本帧末尾剩余 SPC 周期（绝不回退 apuTargetCyc）
    {
        if (apuTargetCyc < apuFrameEnd) apuTargetCyc = apuFrameEnd;
        long long todo = (long long)(apuTargetCyc - apu.cyc);
        if (todo > 0 && todo < 200000) apu.Run((int)todo);
        else if (todo >= 200000) { apu.Run(200000); apuTargetCyc = apu.cyc; }   // 防卡死：单帧封顶
    }
    // ★ 第 131 轮：金手指补丁层（帧边界应用；与 NDS/GBA/GB/NES/MD/PCE 同一套引擎）
    if (cheatApplyFrom >= 0 && (int)frame >= cheatApplyFrom && cheat.curGame >= 0) {
        if (!cheatMem) cheatMem = new SfcCheatMem(this);
        cheat.RunEnabled(cheatState, *cheatMem);
    }
    frame++;
}

