// ============================================================================
// state_simple.cpp —— 逐核即时存档（★ 第 129 轮）：WSC / NES / PCE
//
//   口径与 SFC（第 118 轮）一致，别各写各的：
//     · 只存**可变**状态：CPU 寄存器 / 内存 / 显存 / 芯片寄存器 / 时序 / 声音计数；
//     · **ROM 不入档**（视为不可变），但读档时校验 ROM 尺寸，尺寸不符直接拒绝；
//     · 音频环形缓冲不入档（只有几毫秒样本，读档后重新填充即可）；
//     · 每个档都有 4 字节魔数 + 版本，读档先验魔数，避免把别的核的档灌进来。
//
//   为什么要一次做三个核：这三个核都**没有第二个 CPU**（WSC=V30MZ、NES=6502+PPU+APU、
//   PCE=HuC6280+VDC+VCE），状态边界干净，可以做到"存了再读、跑 20 帧画面逐位相同"。
//   MD（68000+Z80+FM）与 GBA（ARM7TDMI+定时器+DMA）有第二套 CPU 与更多外设，
//   留到下一轮单独做，避免这轮为了凑数写成"半档"。
// ============================================================================
#include "wsc.h"
#include "nes.h"
#include "pce.h"
#include "gb.h"
#include "gba.h"

#include <cstring>

namespace {

// 统一的读写器：saving 时往 buf 追加，读档时按顺序取出并前移 pos
struct Blk {
    std::vector<u8>& buf;
    size_t pos = 0;
    bool saving = false;
    bool ok = true;

    Blk(std::vector<u8>& b, size_t p, bool s) : buf(b), pos(p), saving(s) {}

    bool bytes(void* ptr, size_t n)
    {
        if (!ok) return false;
        if (saving) {
            const u8* p = (const u8*)ptr;
            buf.insert(buf.end(), p, p + n);
            return true;
        }
        if (pos + n > buf.size()) { ok = false; return false; }
        memcpy(ptr, buf.data() + pos, n);
        pos += n;
        return true;
    }
    template <class T> bool f(T* v) { return bytes((void*)v, sizeof(T)); }
    bool array(auto* v, size_t n) { return bytes((void*)v, n); }
};

// 档头：4 字节魔数 + 版本（不同核用不同魔数，防止互相污染）
bool Header(Blk& sb, const char* magic, int ver)
{
    if (sb.saving) {
        u8 h[4] = { (u8)magic[0], (u8)magic[1], (u8)magic[2], (u8)ver };
        sb.buf.clear();
        return sb.bytes(h, 4);
    }
    if (sb.buf.size() < 4) return false;
    if (sb.buf[0] != (u8)magic[0] || sb.buf[1] != (u8)magic[1] || sb.buf[2] != (u8)magic[2] || sb.buf[3] != (u8)ver)
        return false;
    sb.pos = 4;
    return true;
}

// ROM 尺寸校验：一致才继续（ROM 不入档）
bool RomSize(Blk& sb, size_t romSize)
{
    u32 n = (u32)romSize;
    if (!sb.f(&n)) return false;
    if (!sb.saving && n != (u32)romSize) return false;
    return true;
}

}  // namespace

// ============================ WSC ============================
bool WSC::SerializeState(std::vector<u8>& buf, bool saving)
{
    Blk sb(buf, 0, saving);
    if (!Header(sb, "WSC", 2)) return false;   // R1380: +定时器/行比较
    if (!RomSize(sb, rom.size())) return false;

    // CPU（ax/cx/dx/bx 是 union，按 u16 存）
    if (!sb.f(&ax) || !sb.f(&cx) || !sb.f(&dx) || !sb.f(&bx)) return false;
    if (!sb.f(&sp) || !sb.f(&bp) || !sb.f(&si) || !sb.f(&di)) return false;
    if (!sb.f(&ip) || !sb.f(&flags)) return false;
    if (!sb.f(&cs) || !sb.f(&ds) || !sb.f(&ss) || !sb.f(&es)) return false;
    if (!sb.f(&cyc) || !sb.f(&frame) || !sb.f(&halted)) return false;

    // 内存：内部 RAM（含图块/调色板约定区）、卡带 SRAM、IO 寄存器
    if (!sb.array(ram, sizeof(ram))) return false;
    if (!sb.array(sram, sizeof(sram))) return false;
    if (!sb.array(io, sizeof(io))) return false;

    // 显示模式与声音计数（音频环本身不入档；4 个声道结构体整体入档）
    if (!sb.f(&colorMode)) return false;
    if (!sb.array(&sndCh, sizeof(sndCh))) return false;
    if (!sb.f(&sndLfsr) || !sb.f(&sndAccum) || !sb.f(&sndTotal)) return false;
        // ★ R1380：定时器与行比较状态（R1365 加的字段，原来漏存）
    if (!sb.f(&timerAcc) || !sb.f(&timerDiv)) return false;
    if (!sb.f(&lastLine) || !sb.f(&lineCompareFired)) return false;
return sb.ok;
}

extern void NesNotifyOamChanged();

// ============================ NES ============================
bool NES::SerializeState(std::vector<u8>& buf, bool saving)
{
    if (!saving) NesNotifyOamChanged();
    Blk sb(buf, 0, saving);
    if (!Header(sb, "NES", 3)) return false;   // R1786: +Mapper 1/2/3/4 完整 bank 与 MMC3 IRQ 状态
    if (!RomSize(sb, prg.size() + chr.size())) return false;

    // CPU（6502）
    if (!sb.f(&a) || !sb.f(&x) || !sb.f(&y) || !sb.f(&sp) || !sb.f(&p) || !sb.f(&pc)) return false;
    if (!sb.f(&cyc) || !sb.f(&instrCount) || !sb.f(&irqLine) || !sb.f(&nmiLine)) return false;

    // 内存与 PPU 显存
    if (!sb.array(ram, sizeof(ram))) return false;
    if (!sb.array(prgRam, sizeof(prgRam))) return false;
    if (!sb.array(vram, sizeof(vram))) return false;
    if (!sb.array(palRam, sizeof(palRam))) return false;
    if (!sb.array(oam2, sizeof(oam2))) return false;

    // PPU 寄存器与 loopy（v/t/fineX/w 全要，少一个滚动就会错位）
    if (!sb.f(&ppuCtrl) || !sb.f(&ppuMask) || !sb.f(&ppuStatus) || !sb.f(&oamAddr)) return false;
    if (!sb.f(&v) || !sb.f(&t) || !sb.f(&fineX) || !sb.f(&w)) return false;
    if (!sb.f(&scanline) || !sb.f(&dot) || !sb.f(&frame)) return false;
    if (!sb.f(&bgShiftLo) || !sb.f(&bgShiftHi) || !sb.f(&atShiftLo) || !sb.f(&atShiftHi)) return false;
    if (!sb.f(&nextTileLo) || !sb.f(&nextTileHi) || !sb.f(&nextAt)) return false;
    if (!sb.f(&nmiOccured) || !sb.f(&vramLatch) || !sb.f(&readBuf) || !sb.f(&mirrorMode)) return false;

    // APU：三个声道结构体整体入档（POD），再补计数器
    if (!sb.array(&pul, sizeof(pul))) return false;
    if (!sb.array(&tri, sizeof(tri))) return false;
    if (!sb.array(&noi, sizeof(noi))) return false;
    if (!sb.f(&frameCtr) || !sb.f(&frameStep)) return false;
    if (!sb.f(&irqInhibit) || !sb.f(&frameIrq) || !sb.f(&fiveMode) || !sb.f(&status)) return false;
    if (!sb.f(&apuReadTotal) || !sb.f(&samplesOut) || !sb.f(&apuAcc)) return false;

    // Mapper（MMC1/UxROM/CNROM/MMC3 完整状态）与手柄串行状态
    if (!sb.f(&mapperNo) || !sb.f(&mapperShift) || !sb.f(&mapperShiftCnt)) return false;
    if (!sb.f(&mmc1Ctrl) || !sb.f(&mmc1Chr0) || !sb.f(&mmc1Chr1) || !sb.f(&mmc1Prg)) return false;
    if (!sb.f(&uxromBank) || !sb.f(&cnromBank)) return false;
    if (!sb.f(&mmc3BankSel) || !sb.array(mmc3Regs, sizeof(mmc3Regs))) return false;
    if (!sb.f(&mmc3IrqLatch) || !sb.f(&mmc3IrqCtr) || !sb.f(&mmc3IrqReload) || !sb.f(&mmc3IrqEn)) return false;
    if (!sb.f(&padBits) || !sb.f(&padShift) || !sb.f(&padStrobe)) return false;
    if (!sb.f(&padBits2) || !sb.f(&padShift2)) return false;   // ★ R1378：2P
    return sb.ok;
}

// ============================ GB / GBC ============================
//   注意：GB 的 ROM 分 bank 缓存（rom0/romN）是**派生量**，但读档后不重新 bank 就会用到
//   旧的 32KB 内容，所以按"照存"处理（32KB 的代价换"绝不可能错"）。
bool GB::SerializeState(std::vector<u8>& buf, bool saving)
{
    if (saving) GbSyncRomNForSave(*this);
    else GbInvalidateRomNCache(*this);
    size_t szIn = buf.size();
    Blk sb(buf, 0, saving);
    if (!Header(sb, "GBX", 2)) return false;   // R1790: +btns, GbNoise::timer u32
    if (!RomSize(sb, rom.size())) return false;

    // CPU
    if (!sb.f(&a) || !sb.f(&f) || !sb.f(&b) || !sb.f(&c) || !sb.f(&d) || !sb.f(&e)) return false;
    if (!sb.f(&h) || !sb.f(&l) || !sb.f(&sp) || !sb.f(&pc)) return false;
    if (!sb.f(&ime) || !sb.f(&eiDelay) || !sb.f(&halted) || !sb.f(&stoped)) return false;
    if (!sb.f(&cyc) || !sb.f(&instrCount) || !sb.f(&divCnt) || !sb.f(&lineT)) return false;
    if (!sb.f(&tima) || !sb.f(&tma) || !sb.f(&tac) || !sb.f(&iff)) return false;
    if (!sb.f(&line) || !sb.f(&frameLines) || !sb.f(&frameDone) || !sb.f(&frameCount)) return false;

    // 内存与 ROM bank 缓存
    if (!sb.array(rom0, sizeof(rom0)) || !sb.array(romN, sizeof(romN))) return false;
    if (!sb.array(vram, sizeof(vram)) || !sb.array(eram, sizeof(eram))) return false;
    if (!sb.array(wram, sizeof(wram)) || !sb.array(oam, sizeof(oam))) return false;
    if (!sb.array(io, sizeof(io)) || !sb.array(hram, sizeof(hram)) || !sb.f(&ie)) return false;

    // MBC / RTC
    if (!sb.f(&mbc) || !sb.f(&romBank) || !sb.f(&ramBank) || !sb.f(&ramEnable) || !sb.f(&mbc1Mode)) return false;
    if (!sb.f(&romBanks) || !sb.f(&ramBanks)) return false;
    if (!sb.array(rtcLatch, sizeof(rtcLatch)) || !sb.f(&rtcLatched) || !sb.f(&rtcT)) return false;

    // PPU
    if (!sb.f(&lcdc) || !sb.f(&stat) || !sb.f(&scy) || !sb.f(&scx) || !sb.f(&lyc)) return false;
    if (!sb.f(&bgp) || !sb.f(&obp0) || !sb.f(&obp1) || !sb.f(&wy) || !sb.f(&wx)) return false;
    if (!sb.f(&cgb) || !sb.f(&vramHi) || !sb.f(&wramHi) || !sb.f(&winLine)) return false;
    if (!sb.array(bgPalRam, sizeof(bgPalRam)) || !sb.array(obPalRam, sizeof(obPalRam))) return false;
    if (!sb.f(&bgPalIdx) || !sb.f(&obPalIdx)) return false;

    // 输入与 APU（GbApu 是 POD，整体入档）
    if (!sb.f(&keys) || !sb.f(&btns) || !sb.f(&keySel)) return false;
    if (!sb.array(&snd, sizeof(snd))) return false;
    if (getenv("GB_ST_DBG")) LOGI("GB-ST saving=%d 入口=%zu 出口=%zu", (int)saving, szIn, buf.size());
    return sb.ok;
}

// ============================ GBA ============================
//   关键点：ARM7TDMI 是**多寄存器组**架构（FIQ/IRQ/SVC/ABT/UND/SYS 各有自己的 R13/R14/SPSR，
//   FIQ 还独占 R8-R12）。只存 "当前 r[16] + cpsr" 是常见的错：一旦在 FIQ 里存档、
//   回主模式读档，别的模式的寄存器就全错了。所以六组 bank 全部入档。
bool GBA::SerializeState(std::vector<u8>& buf, bool saving)
{
    Blk sb(buf, 0, saving);
    if (!Header(sb, "GBA", 3)) return false;   // R1789: +GbaSound::tickDiv
    if (!RomSize(sb, rom.size())) return false;

    // ---- CPU ----
    if (!sb.array(cpu.r, sizeof(cpu.r))) return false;
    if (!sb.f(&cpu.cpsr)) return false;
    if (!sb.array(cpu.bank_r8, sizeof(cpu.bank_r8))) return false;
    if (!sb.array(cpu.bank_r13, sizeof(cpu.bank_r13))) return false;
    if (!sb.array(cpu.bank_r14, sizeof(cpu.bank_r14))) return false;
    if (!sb.array(cpu.bank_spsr, sizeof(cpu.bank_spsr))) return false;
    if (!sb.f(&cpu.halted) || !sb.f(&cpu.idleCycles)) return false;

    // ---- 时序与中断 ----
    if (!sb.f(&cyc) || !sb.f(&lineCyc) || !sb.f(&line)) return false;
    if (!sb.f(&frameDone) || !sb.f(&frameCount)) return false;
    if (!sb.f(&ie) || !sb.f(&iff) || !sb.f(&ime)) return false;
    if (!sb.f(&dispstat) || !sb.f(&dispcnt) || !sb.f(&vCountLatch)) return false;

    // ---- 内存与显存 ----
    if (!sb.array(ewram, sizeof(ewram)) || !sb.array(iwram, sizeof(iwram))) return false;
    if (!sb.array(biosVec, sizeof(biosVec))) return false;
    if (!sb.array(pal, sizeof(pal)) || !sb.array(vram, sizeof(vram)) || !sb.array(oam, sizeof(oam))) return false;

    // ---- 定时器 / DMA ----
    if (!sb.array(&tm, sizeof(tm))) return false;
    if (!sb.array(&dma, sizeof(dma))) return false;

    // ---- 输入 ----
    if (!sb.f(&keyInput) || !sb.f(&keyCnt)) return false;

    // ---- 电池备份芯片（FLASH/EEPROM 的命令状态机也是一半的状态）----
    if (!sb.f(&flIdMode) || !sb.f(&flWriteArm) || !sb.f(&flBankArm) || !sb.f(&flBank)) return false;
    if (!sb.f(&eeState) || !sb.f(&eeBits) || !sb.f(&eeAcc) || !sb.f(&eeBlock) || !sb.f(&eeData)) return false;

    // ---- 音频（四通道 + FIFO；结构体是 POD，整体入档）----
    if (!sb.array(&snd, sizeof(snd))) return false;
        // ★ R1379：IO 寄存器组（1KB）—— 漏存会让读档后所有硬件寄存器归零
    //   不存 backupMem[0x20000]：电池存档由独立 .sav 持久化
    if (!sb.array(io, sizeof(io))) return false;
    if (!sb.array(affX, sizeof(affX))) return false;
    if (!sb.array(affY, sizeof(affY))) return false;
    if (!sb.f(&flState) || !sb.f(&savEnabled) || !sb.f(&savWrites)) return false;
return sb.ok;
}

// ============================ PCE ============================
bool PCE::SerializeState(std::vector<u8>& buf, bool saving)
{
    Blk sb(buf, 0, saving);
    if (!Header(sb, "PCE", 4)) return false;   // R1393: +定时器
    if (!RomSize(sb, rom.size())) return false;

    // CPU（HuC6280）
    if (!sb.f(&a) || !sb.f(&x) || !sb.f(&y) || !sb.f(&s) || !sb.f(&p) || !sb.f(&pc)) return false;
    if (!sb.array(mpr, sizeof(mpr))) return false;
    if (!sb.f(&speedHigh) || !sb.f(&cyc) || !sb.f(&instrCount) || !sb.f(&frame)) return false;

    // 内存 / VRAM / 调色板 / 精灵表 / IO 页
    if (!sb.array(ram, sizeof(ram))) return false;
    if (!sb.array(vram, sizeof(vram))) return false;
    if (!sb.array(vce, sizeof(vce))) return false;
    if (!sb.array(satb, sizeof(satb))) return false;
    if (!sb.array(ioPorts, sizeof(ioPorts))) return false;

    // VDC/VCE 寄存器与写通路拼装状态
    if (!sb.array(vdcReg, sizeof(vdcReg))) return false;
    if (!sb.f(&vdcSel) || !sb.f(&vdcWidth) || !sb.f(&vdcHeight)) return false;
    if (!sb.f(&bgX) || !sb.f(&bgY) || !sb.f(&bgEnabled) || !sb.f(&sprEnabled)) return false;
    if (!sb.f(&vramWritePending) || !sb.f(&vdcData) || !sb.f(&vceAddr) || !sb.f(&vceData)) return false;

    // PSG（6 通道 wavetable）：通道结构体整体入档 + 标量寄存器/累加器
    if (!sb.array(&psgCh, sizeof(psgCh))) return false;
    if (!sb.f(&psgSelect) || !sb.f(&psgMain) || !sb.f(&psgNoise)) return false;
    if (!sb.f(&psgLfoF) || !sb.f(&psgLfoC) || !sb.f(&psgWaveIdx)) return false;
    if (!sb.f(&psgNoiseLfsr) || !sb.f(&psgNAcc) || !sb.f(&psgAccum)) return false;
    if (!sb.f(&psgWr) || !sb.f(&psgRd)) return false;
        // ★ R1376：ADPCM 解码状态（R1352 加的字段，原来漏存）
    //   不存 adpcmBuf[65536]：样本由宿主/ROM 初始化时灌入，读档时缓冲区已在内存
    if (!sb.f(&adpcmLen) || !sb.f(&adpcmPos) || !sb.f(&adpcmNib)) return false;
    if (!sb.f(&adpcmAcc) || !sb.f(&adpcmStepIdx)) return false;
    if (!sb.f(&adpcmPlay) || !sb.f(&adpcmLoop) || !sb.f(&adpcmHalf)) return false;
    if (!sb.f(&adpcmVol) || !sb.f(&adpcmOut) || !sb.f(&adpcmDecoded)) return false;
    // ★ R1377：中断状态（R1364）、LFO（R1358）、手柄、VDP 状态
    if (!sb.f(&irqEnable) || !sb.f(&irqPending) || !sb.f(&vdcStatus)) return false;
    if (!sb.f(&psgLfoAcc) || !sb.f(&psgLfoPhase)) return false;
    if (!sb.f(&joySel) || !sb.f(&padState)) return false;

    // R1393: HuC6280 timer state
    if (!sb.f(&timerReload) || !sb.f(&timerCounter) || !sb.f(&timerCtrl)) return false;
    if (!sb.f(&timerAcc)) return false;
return sb.ok;
}
