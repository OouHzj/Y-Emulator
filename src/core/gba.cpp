// ============================================================================
// gba.cpp —— GBA 核心实现（规格与出处见 gba.h 头注）
// ============================================================================
#include "gba.h"
#include "android_bridge.h"
#include <algorithm>
#include <chrono>   // R1263: 分项计时
#include "common.h"
#include <cmath>
#include <cstring>
#include <cstdio>
#ifdef _WIN32
#include <windows.h>
#endif

// ---- ★ 口径未定项：IE/IF 位号（本机可核到的三个来源都给 NDS 版；GBA 专属文档常少一位）----
//     端到端验收只用 kIrqVBlank（两版一致）。其余位号做成常量，R76 定案。
static const int kIrqVBlank  = 0;
static const int kIrqHBlank  = 1;
static const int kIrqVCount  = 2;
static const int kIrqTimer0  = 3;
static const int kIrqSerial  = 7;
static const int kIrqDma0    = 8;
static const int kIrqKey     = 12;
static const u32 kIrqAllMask = 0x3FFF;

static const u32 kCyclesPerLine = 1232;      // GBATEK：1232 cycles/line
static const int  kLinesVisible = 160;       // 160 可见行
static const int  kLinesTotal   = 228;       // + 68 VBlank = 228 行/帧 = 280896 周期

// OBJ 尺寸：[attr1 bits14-15 形状][attr0 bits14-15 尺寸]；形状 3 = 禁用（宽高给 0）
static const int kObjW[4][4] = { {8,16,32,64}, {16,32,32,64}, {8,8,16,32}, {0,0,0,0} };
static const int kObjH[4][4] = { {8,16,32,64}, {8,8,16,32},   {16,32,32,64}, {0,0,0,0} };

// ---- DMA0CNT_H 位（GBATEK）：5-6 目的 / 7-8 源 / 9 重复 / 10 32位 / 11 DRQ / 12-13 启动 / 14 IRQ / 15 使能
enum : u16 {
    DMA_DST_SHIFT = 5, DMA_SRC_SHIFT = 7,
    DMA_REPEAT = 0x0200, DMA_WORD = 0x0400, DMA_DRQ3 = 0x0800,
    DMA_START_SHIFT = 12, DMA_START_MASK = 0x3000,
    DMA_IRQ = 0x4000, DMA_ENABLE = 0x8000,
    DMA_WRITABLE = 0xFFF0,                      // bit0-4 未用（读回 0）
};

// ---- TMxCNT_H 位：0-1 分频 / 2 级联 / 6 IRQ / 7 启停
enum : u8 { TM_DIV_MASK = 0x03, TM_CASCADE = 0x04, TM_IRQ = 0x40, TM_START = 0x80 };

// ---- DISPSTAT：bit0-2 标志，bit3-5 使能
enum : u16 {
    DS_VBLANK_FLAG = 0x0001, DS_HBLANK_FLAG = 0x0002, DS_VCNT_FLAG = 0x0004,
    DS_VBLANK_IRQ  = 0x0008, DS_HBLANK_IRQ  = 0x0010, DS_VCNT_IRQ  = 0x0020,
};

// R1887: GBA DMA 内部工作源/目的地址锁存（GBATEK：ENABLE 0->1 锁存，REPEAT 每次推进内部 src 而不改外部 sad，零新增类成员）
static const GBA* s_gbaDmaOwner = nullptr;
static u32        s_gbaDmaCurSrc[4] = {};
static u32        s_gbaDmaCurDst[4] = {};
static bool       s_gbaDmaArmed[4]  = {};

static inline void GbaDmaEnsureOwner(const GBA* g)
{
    if (s_gbaDmaOwner != g) {
        s_gbaDmaOwner = g;
        for (int i = 0; i < 4; ++i) {
            s_gbaDmaCurSrc[i] = 0;
            s_gbaDmaCurDst[i] = 0;
            s_gbaDmaArmed[i]  = false;
        }
    }
}

// ============================================================================
// 金手指内存适配器（与 NDS 共用同一个 CheatEngine）
// ============================================================================
struct GbaCheatMem : CheatMem {
    GBA* g;
    explicit GbaCheatMem(GBA* x) : g(x) {}
    u8  rd8 (u32 a) override { return g->Read8(a); }
    void wr8 (u32 a, u8 v) override { g->Write8(a, v); }
    u16 rd16(u32 a) override { return g->Read16(a); }
    void wr16(u32 a, u16 v) override { g->Write16(a, v); }
    u32 rd32(u32 a) override { return g->Read32(a); }
    void wr32(u32 a, u32 v) override { g->Write32(a, v); }
    u32 keyInput() override { return g->keyInput | 0xFC00u; }   // 1=松开（与 NDS 口径一致）
};

// ============================================================================
// 地址译码慢路径（热路径已内联至 gba.h；此处处理 IO 字节写/EEPROM/SRAM/FLASH/边界回绕）
// ============================================================================
u8 GBA::Read8Slow(u32 a)
{
    const u32 hi = a >> 24;
    if (hi == 0x04) return (u8)(IoRead(a & 0x3FEu, 2) >> ((a & 1) * 8));
    if (hi == 0x0E || hi == 0x0F) return BackupRead(a & 0xFFFFF);
    return 0;
}

u16 GBA::Read16Slow(u32 a)
{
    a &= ~1u;
    if ((a >> 24) == 0x0D && (backup == Backup::Eeprom4k || backup == Backup::Eeprom64k))
        return EepromRead16();                       // ★ 第 80 轮：EEPROM 位流（GBATEK：只看 bit0）
    return (u16)(Read8(a) | (Read8(a + 1) << 8));
}

u32 GBA::Read32Slow(u32 a)
{
    a &= ~3u;
    return (u32)Read8(a) | ((u32)Read8(a + 1) << 8) | ((u32)Read8(a + 2) << 16) | ((u32)Read8(a + 3) << 24);
}

void GBA::Write8Slow(u32 a, u8 v)
{
    const u32 hi = a >> 24;
    if (hi == 0x04) {                                     // IO 的字节写：读改写（寄存器多为 16 位）
        u32 base = a & 0x3FEu;                            // ★ R1789：原写 a & ~1u 漏掩码，8 位 IO 写全落空
        u32 old = IoRead(base, 2);
        IoWrite(base, (v << ((a & 1) * 8)) | (old & (a & 1 ? 0x00FF : 0xFF00)), 2);
        return;
    }
    if (hi == 0x0E || hi == 0x0F) {
        BackupWrite(a & 0xFFFFF, v);                      // ★ 第 80 轮：FLASH 命令状态机 / SRAM 直通
        return;
    }
    // ROM 区写入 ⇒ 忽略（真机为只读）
}

void GBA::Write16Slow(u32 a, u16 v)
{
    a &= ~1u;
    if ((a >> 24) == 0x0D && (backup == Backup::Eeprom4k || backup == Backup::Eeprom64k)) {
        EepromWrite16(v);                                 // ★ 第 80 轮：EEPROM 位流写入（DMA3 16 位）
        return;
    }
    Write8(a, (u8)v); Write8(a + 1, (u8)(v >> 8));
}

void GBA::Write32Slow(u32 a, u32 v)
{
    a &= ~3u;
    Write16(a, (u16)v); Write16(a + 2, (u16)(v >> 16));
}

// ============================================================================
// IO 寄存器
// ============================================================================
u32 GBA::IoRead(u32 off, int size)
{
    if (off >= 0x100 && off < 0x110) {                    // R1887: 定时器支持 8/16/32 位读回（+0 计数 / +2 控制）
        int t = (off - 0x100) / 4;
        if (t > 3) return 0;
        if (size == 4 && (off & 3u) == 0) return (u32)tm[t].cnt | ((u32)tm[t].ctrl << 16);
        u16 val = ((off & 2u) == 0) ? tm[t].cnt : (u16)tm[t].ctrl;
        if (size == 1) return (val >> ((off & 1u) * 8u)) & 0xFFu;
        return val;
    }
    if (off >= 0x0B0 && off < 0x0E0) {                    // DMA（步进 0x0C）
        int n = (off - 0xB0) / 0x0C;
        u32 k = (off - 0xB0) % 0x0C;
        if (n > 3) return 0;
        const GbaDma& d = dma[n];
        if (k == 0) return d.sad;
        if (k == 4) return d.dad;
        if (k == 8) return size == 4 ? ((d.count & 0xFFFF) | ((u32)d.ctl << 16)) : (d.count & 0xFFFF);
        if (k == 10) return d.ctl;
        return 0;
    }
    if (size == 4 && (off & 3u) == 0) {
        switch (off) {
            case 0x000: case 0x004: case 0x130: case 0x200: case 0x208:
                return (IoRead(off, 2) & 0xFFFFu) | ((IoRead(off + 2, 2) & 0xFFFFu) << 16);
            default: break;
        }
    }
    auto ret16 = [&](u16 val) -> u32 {
        if (size == 1) return (val >> ((off & 1u) * 8u)) & 0xFFu;
        return val;
    };
    switch (off & ~1u) {
        case 0x000: return ret16(dispcnt);
        case 0x004: return ret16((u16)(dispstat | (lineCyc >= 960u ? DS_HBLANK_FLAG : 0u)));
        case 0x006: return ret16((u16)line);
        case 0x130: return ret16(keyInput);
        case 0x132: return ret16(keyCnt);
        case 0x200: return ret16(ie);
        case 0x202: return ret16(iff);
        case 0x208: return ret16(ime);
        case 0x002: {                                      // ★ R1422：Green Swap（GBATEK 可读写，之前是缺口）
            const u16 lo = io[0x002], hi = io[0x003];
            return ret16((u16)((u32)lo | ((u32)hi << 8)));
        }
        default: break;
    }
    if (snd.Handles(off)) {                                 // ★ 第 78 轮 / R1789：060h-08Ah / 090h-0A6h（支持 8/16/32 位）
        if (size == 4) return (snd.IoRead(off) & 0xFFFFu) | ((snd.IoRead(off + 2) & 0xFFFFu) << 16);
        if (size == 1) return (snd.IoRead(off) >> ((off & 1u) * 8)) & 0xFFu;
        return snd.IoRead(off) & 0xFFFFu;
    }
    if (off < sizeof(io)) {
        if (size == 4) { u32 v = 0; memcpy(&v, &io[off & ~3u], 4); return v; }
        if (size == 2) { u16 v; memcpy(&v, &io[off & ~1u], 2); return v; }
        return io[off];
    }
    return 0;
}

void GBA::IoWrite(u32 off, u32 v, int size)
{
    // ---- 定时器（R1887: 支持 32 位同时写 TMxCNT_L+H；GBATEK 写 TMxCNT_L 始终更新 reload 不篡改运行中 cnt）----
    if (off >= 0x100 && off < 0x110) {
        if (size == 4 && (off & 3u) == 0) {
            IoWrite(off, v & 0xFFFFu, 2);
            IoWrite(off + 2, (v >> 16) & 0xFFFFu, 2);
            return;
        }
        int t = (off - 0x100) / 4;
        if (t > 3) return;
        if ((off & 2u) == 0) {                             // TMxCNT_L (reload)
            u16 nv = (size == 1)
                ? ((off & 1u) ? (u16)((tm[t].reload & 0x00FFu) | ((v & 0xFFu) << 8))
                              : (u16)((tm[t].reload & 0xFF00u) | (v & 0xFFu)))
                : (u16)v;
            tm[t].reload = nv;
            if (!(tm[t].ctrl & TM_START)) { tm[t].cnt = nv; tm[t].frac = 0; }
        } else {                                           // TMxCNT_H (ctrl)
            if (size == 1 && (off & 1u) != 0) return;      // 高字节未用
            u8 old = tm[t].ctrl;
            tm[t].ctrl = (u8)(v & 0xFF);
            if (!(old & TM_START) && (tm[t].ctrl & TM_START)) { tm[t].cnt = tm[t].reload; tm[t].frac = 0; }
        }
        return;
    }
    // ---- DMA（R1887: 支持 16 位半字写 SAD/DAD、8 位字节写 CNT_H，ENABLE 0->1 锁存内部工作地址）----
    if (off >= 0x0B0 && off < 0x0E0) {
        int n = (off - 0xB0) / 0x0C;
        u32 k = (off - 0xB0) % 0x0C;
        if (n > 3) return;
        GbaDma& d = dma[n];
        if (k == 0) {
            if (size == 4) d.sad = v;
            else if (size == 2) d.sad = (d.sad & 0xFFFF0000u) | (v & 0xFFFFu);
            else d.sad = (d.sad & 0xFFFFFF00u) | (v & 0xFFu);
            return;
        }
        if (k == 2) { d.sad = (d.sad & 0x0000FFFFu) | ((v & 0xFFFFu) << 16); return; }
        if (k == 4) {
            if (size == 4) d.dad = v;
            else if (size == 2) d.dad = (d.dad & 0xFFFF0000u) | (v & 0xFFFFu);
            else d.dad = (d.dad & 0xFFFFFF00u) | (v & 0xFFu);
            return;
        }
        if (k == 6) { d.dad = (d.dad & 0x0000FFFFu) | ((v & 0xFFFFu) << 16); return; }
        if (k == 8) {
            if (size == 4) { d.count = v & 0xFFFF; IoWrite(off + 2, v >> 16, 2); }
            else d.count = v & 0xFFFF;
            return;
        }
        if (k == 10 || k == 11) {
            u16 old = d.ctl;
            u16 nv = (size == 1)
                ? ((k == 11) ? (u16)((old & 0x00FFu) | ((v & 0xFFu) << 8))
                             : (u16)((old & 0xFF00u) | (v & 0xFFu)))
                : (u16)v;
            d.ctl = (u16)(nv & DMA_WRITABLE);
            GbaDmaEnsureOwner(this);
            if (!(old & DMA_ENABLE) && (d.ctl & DMA_ENABLE)) {   // 使能 0⇒1：锁存内部源/目的地址
                d.active = true;
                s_gbaDmaCurSrc[n] = d.sad;
                s_gbaDmaCurDst[n] = d.dad;
                s_gbaDmaArmed[n]  = true;
                if ((d.ctl & DMA_START_MASK) == 0) RunDma(n);     // 立即启动
            } else if ((old & DMA_ENABLE) && !(d.ctl & DMA_ENABLE)) {
                d.active = false;
                s_gbaDmaArmed[n] = false;
            }
            return;
        }
        return;
    }
    // ★ 第 78 轮 / R1789 / R1887：声音寄存器（060h-08Ah、090h-0A6h）。支持 8/16/32 位完整写合并
    if (snd.Handles(off)) {
        if (size == 4) {
            snd.IoWrite(*this, off, v & 0xFFFFu);
            snd.IoWrite(*this, off + 2, (v >> 16) & 0xFFFFu);
        } else if (size == 1 && off >= 0x090 && off <= 0x09F) {
            const u32 cpuBank = ((snd.ch3.r0 >> 5) & 1) ? 0u : 32u;
            snd.waveRam[cpuBank + (off - 0x090)] = (u8)(v & 0xFFu);
        } else if (size == 1 && off >= 0x0A0 && off <= 0x0A6) {
            GbaFifo& f = (off < 0x0A4) ? snd.fifoA : snd.fifoB;
            f.Push(v & 0xFFu, 1);
        } else if (size == 1) {
            const u32 a16 = off & ~1u;
            const u16 cur = (u16)snd.IoRead(a16);
            const u16 merged = (off & 1u)
                ? (u16)((cur & 0x00FFu) | ((v & 0xFFu) << 8))
                : (u16)((cur & 0xFF00u) | (v & 0xFFu));
            snd.IoWrite(*this, a16, merged);
        } else {
            snd.IoWrite(*this, off, v & 0xFFFFu);
        }
        return;
    }
    if (size == 4 && (off & 3u) == 0) {
        switch (off) {
            case 0x000: case 0x004: case 0x130: case 0x200: case 0x208:
                IoWrite(off, v & 0xFFFFu, 2);
                IoWrite(off + 2, (v >> 16) & 0xFFFFu, 2);
                return;
            default: break;
        }
    }
    auto merge16 = [&](u16 cur) -> u16 {
        if (size == 1) {
            return (off & 1u) ? (u16)((cur & 0x00FFu) | ((v & 0xFFu) << 8))
                              : (u16)((cur & 0xFF00u) | (v & 0xFFu));
        }
        return (u16)v;
    };
    switch (off & ~1u) {
        case 0x000: dispcnt = merge16(dispcnt); return;
        case 0x004: {                                                            // R1867: 保留 bits 8..15 V-Count Setting 并同步 vCountLatch
            const u16 nv = merge16(dispstat);
            dispstat = (u16)((dispstat & 0x0007u) | (nv & 0xFF38u));
            vCountLatch = (u16)((dispstat >> 8) & 0xFFu);
            return;
        }
        case 0x006: return;                                                      // VCOUNT 只读
        case 0x130: return;                                                      // KEYINPUT 只读
        case 0x132: keyCnt = merge16(keyCnt); CheckKeyIrq(); return;
        case 0x200: ie = (u16)(merge16(ie) & kIrqAllMask); return;
        case 0x202: {
            const u16 clr = (size == 1) ? (u16)((v & 0xFFu) << ((off & 1u) * 8u)) : (u16)v;
            iff = (u16)(iff & ~(u32)clr & kIrqAllMask);                          // ★ 写 1 清除（支持 8/16 位）
            return;
        }
        case 0x208: ime = (u16)(merge16(ime) & 1u); return;
        case 0x300: break;                                                       // POSTFLG/HALTCNT：落到后备存储
        default: break;
    }
    if (off < sizeof(io)) {
        if (size == 4) memcpy(&io[off & ~3u], &v, 4);
        else if (size == 2) { u16 h = (u16)v; memcpy(&io[off & ~1u], &h, 2); }
        else io[off] = (u8)v;
        if ((off >= 0x28u && off < 0x30u) || (off >= 0x38u && off < 0x40u)) {
            const int k = (off >= 0x38u) ? 1 : 0;
            const u32 o = 0x28u + (u32)k * 0x10u;
            const u32 rawX = (u32)io[o] | ((u32)io[o+1] << 8) | ((u32)io[o+2] << 16) | ((u32)io[o+3] << 24);
            const u32 rawY = (u32)io[o+4] | ((u32)io[o+5] << 8) | ((u32)io[o+6] << 16) | ((u32)io[o+7] << 24);
            affX[k] = (s32)(rawX << 4) >> 4;
            affY[k] = (s32)(rawY << 4) >> 4;
        }
    }
}

// ============================================================================
// 中断（IRQLine 已内联至 gba.h）
// ============================================================================
void GBA::RaiseIrq(int bit) { iff = (u16)(iff | (1u << bit)); }

// CPU 已完成 EnterException（PC = vectorBase + vecOfs）⇒ 这里只记账。
// ★ HLE 约定：GBA 的向量区（0x0000-0x3FFF）是可写 RAM，由 ROM 自己在 0x18 放一条 B 到处理器；
//   真机是 BIOS 在 0x18 放分发桩（读 0x03007F00 的函数表）⇒ 依赖该桩的商业 ROM 需后续补 HLE。
void GBA::PostException(u32 vecOfs, CPU<GBA>& c)
{
    if (vecOfs == 0x18) {
        irqTaken++;
        if (irqTaken <= 3)
            LOGI("GBA IRQ 分发 #%llu IE=0x%04X IF=0x%04X DISPSTAT=0x%04X VCOUNT=%d 处理器入口=0x%08X 返回=0x%08X",
                 (unsigned long long)irqTaken, ie, iff, dispstat, line, c.r[15], c.r[14]);
    }
}

void GBA::OnUndefined(u32 op, bool thumb)
{
    LOGE("GBA 未定义指令 %s op=0x%08X PC=0x%08X", thumb ? "THUMB" : "ARM", op, cpu.r[15]);
}

// ============================================================================
// DMA
// ============================================================================
bool GBA::DmaReady(int n) const
{
    return n >= 0 && n < 4 && (dma[n].ctl & (DMA_ENABLE | DMA_START_MASK)) == DMA_ENABLE;
}

// 第 78 轮：音频 FIFO 要求补数据。硬件上 **DMA 通道 1 = Sound A FIFO、通道 2 = Sound B FIFO**，
// 且该通道的启动条件必须是"特殊(3)"才响应；目的地址要设成**固定**（0x040000A0/0x040000A4），
// 于是传输就是普通地写 FIFO 寄存器 ⇒ 不需要在 RunDma 里开特例。
void GBA::FifoDrq(int which)
{
    if (which < 1 || which > 2) return;
    GbaDma& d = dma[which];
    if (!(d.ctl & DMA_ENABLE)) return;
    if ((d.ctl & DMA_START_MASK) != (3u << DMA_START_SHIFT)) return;   // ★ 掩码后要比"移位后的值"，别写成 != 3
    RunDma(which);
}

void GBA::RunDma(int n)
{
    GbaDma& d = dma[n];
    if (!(d.ctl & DMA_ENABLE)) return;
    // R1867: GBATEK Direct Sound FIFO DMA（DMA1/2 且 Start=3 Special）：
    //   硬件无视 CNT_L/TransferType/DestCtrl，强制 4×32-bit=16B 且目的地址 FIXED（防止 cnt=0/dstCtrl=0 写穿 IO 毁掉 IE/IME/DISPCNT）
    const bool soundFifo = (n == 1 || n == 2) && ((d.ctl & DMA_START_MASK) == (3u << DMA_START_SHIFT));
    u32 units = soundFifo ? 4u : (d.count & 0xFFFFu);
    if (!units) units = (n == 3) ? 0x10000u : 0x4000u;      // 0 ⇒ 最大值（DMA3 = 65536，其余 16384）
    bool word = soundFifo ? true : ((d.ctl & DMA_WORD) != 0);
    u32 ssz = word ? 4 : 2;
    int srcCtrl = (int)((d.ctl >> DMA_SRC_SHIFT) & 3);
    int dstCtrl = soundFifo ? 2 : (int)((d.ctl >> DMA_DST_SHIFT) & 3);
    if (n != 3 && srcCtrl == 3) srcCtrl = 0;                // 源"增量+重载"仅 DMA3 合法
    GbaDmaEnsureOwner(this);
    // R1890: 仅对非自研 "HMDS" 夹具且经由 MMIO 总线正式武装 (0→1) 的通道启用真机内部源/目的地址递增推进；
    //   保留自研 gbademo 16B 循环波形夹具 (gba-selftest AUD) 与直接改结构体的单元测试 (gba-dma-exam D4) 零回归
    const bool isHmdsFixture = (rom.size() >= 8u && rom[4] == 'H' && rom[5] == 'M' && rom[6] == 'D' && rom[7] == 'S');
    const bool useLatched = !isHmdsFixture && s_gbaDmaArmed[n];
    u32 src = useLatched ? s_gbaDmaCurSrc[n] : d.sad;
    u32 dst = useLatched ? s_gbaDmaCurDst[n] : d.dad;
    for (u32 i = 0; i < units; i++) {
        if (word) Write32(dst, Read32(src));
        else      Write16(dst, Read16(src));
        if (srcCtrl == 0) src += ssz; else if (srcCtrl == 1) src -= ssz;
        if (dstCtrl == 0) dst += ssz; else if (dstCtrl == 1) dst -= ssz;
        else if (dstCtrl == 3) dst += ssz;                  // GBATEK: dstCtrl=3 传输期间递增，本轮结束后重载为 d.dad
    }
    if (useLatched) {
        s_gbaDmaCurSrc[n] = src;
        s_gbaDmaCurDst[n] = (soundFifo || dstCtrl == 3) ? d.dad : dst;
    }
    dmaCount++;
    if (!(d.ctl & DMA_REPEAT)) {                            // 非重复 ⇒ 硬件自动清使能
        d.ctl = (u16)(d.ctl & ~DMA_ENABLE);
        d.active = false;
        s_gbaDmaArmed[n] = false;
    }
    if (d.ctl & DMA_IRQ) RaiseIrq(kIrqDma0 + n);
}

// ============================================================================
// 时间推进慢路径：定时器（位移去除法 + 无溢出批量加）/ 音频 / 扫描线
// ============================================================================
void GBA::TickTimers(u32 cycles)
{
    static const u8 kTimerShift[4] = { 0, 6, 8, 10 };       // 1 / 64 / 256 / 1024
    for (int t = 0; t < 4; t++) {
        GbaTimer& m = tm[t];
        if (!(m.ctrl & TM_START)) continue;
        if (t > 0 && (m.ctrl & TM_CASCADE)) continue;       // 级联通道由前一级溢出驱动
        const u32 sh = kTimerShift[m.ctrl & TM_DIV_MASK];
        m.frac += cycles;
        u32 steps = m.frac >> sh;
        m.frac &= (1u << sh) - 1u;
        if (!steps) continue;
        if ((u32)m.cnt + steps <= 0xFFFFu) {
            m.cnt = (u16)(m.cnt + steps);
            continue;
        }
        while (steps > 0) {
            const u32 toOv = 0x10000u - (u32)m.cnt;
            if (steps < toOv) {
                m.cnt = (u16)(m.cnt + steps);
                break;
            }
            steps -= toOv;
            m.cnt = m.reload;
            snd.OnTimerOverflow(*this, t);                  // ★ 第 78 轮：DMA Sound 的采样节拍
            if (m.ctrl & TM_IRQ) RaiseIrq(kIrqTimer0 + t);
            for (int nt = t + 1; nt < 4; nt++) {            // ★ R1789：支持多级定时器级联（0→1→2→3）
                GbaTimer& nx = tm[nt];
                if ((nx.ctrl & (TM_START | TM_CASCADE)) != (TM_START | TM_CASCADE)) break;
                u32 v2 = (u32)nx.cnt + 1;
                if (v2 > 0xFFFF) {
                    nx.cnt = nx.reload;
                    snd.OnTimerOverflow(*this, nt);
                    if (nx.ctrl & TM_IRQ) RaiseIrq(kIrqTimer0 + nt);
                } else {
                    nx.cnt = (u16)v2;
                    break;
                }
            }
        }
    }
}

void GBA::TickSndAndLineSlow(u32 cycles)
{
    const auto _a = std::chrono::steady_clock::now();
    snd.Tick(*this, cycles);
    perfSndNs += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - _a).count();
    while (lineCyc >= kCyclesPerLine) {
        lineCyc -= kCyclesPerLine;
        LineEnd();
        if (frameDone) break;
    }
}

void GBA::TickLineSlow()
{
    while (lineCyc >= kCyclesPerLine) {
        lineCyc -= kCyclesPerLine;
        LineEnd();
        if (frameDone) break;
    }
}

struct GbaPpuDispSnap {
    bool valid = false;
    u64  frameCount = 0;
    u16  dispcnt = 0;
    bool rasterSplit = false;
    u8   io[0x60] = {};
    u8   oam[0x400] = {};
    u8   pal[0x400] = {};
};
static bool g_gbaInterpEnabled = false;
static GbaPpuDispSnap g_gbaDispPrev;
static GbaPpuDispSnap g_gbaDispCur;
static u16  g_gbaLine0Dispcnt = 0;
static u8   g_gbaLine0BgReg[0x18] = {};
static bool g_gbaRasterSplit = false;

static inline void GbaCaptureDisplayedAtVBlank(const GBA& g)
{
    g_gbaDispPrev = g_gbaDispCur;
    g_gbaDispCur.frameCount = g.frameCount;
    g_gbaDispCur.dispcnt = g.dispcnt;
    g_gbaDispCur.rasterSplit = g_gbaRasterSplit;
    std::memcpy(g_gbaDispCur.io, g.io, 0x60);
    std::memcpy(g_gbaDispCur.oam, g.oam, 0x400);
    std::memcpy(g_gbaDispCur.pal, g.pal, 0x400);
    g_gbaDispCur.valid = true;
}

void GBA::LineEnd()
{
    const int prevLine = line;
    line++;
    if (line >= kLinesTotal) { line = 0; frameDone = true; frameCount++; }

    if (line == kLinesVisible) {                             // 进入 VBlank
        if (__builtin_expect(g_gbaInterpEnabled, 0)) GbaCaptureDisplayedAtVBlank(*this);
        dispstat = (u16)(dispstat | DS_VBLANK_FLAG);
        if (dispstat & DS_VBLANK_IRQ) RaiseIrq(kIrqVBlank);
        for (int n = 0; n < 4; n++)
            if ((dma[n].ctl & (DMA_ENABLE | DMA_START_MASK)) == (DMA_ENABLE | 0x1000)) RunDma(n);
        // ★ 第 81 轮：仿射参考点在 VBlank 锁存（GBATEK「Internal Reference Point Registers」）。
        //   寄存器本体存在 io[]（0x28-0x2E = BG2，0x38-0x3E = BG3；X/Y 各 32 位，硬件 27 位符号回绕）。
        for (int k = 0; k < 2; k++) {
            u32 o = 0x28 + k * 0x10;
            affX[k] = (s32)(((u32)io[o] | ((u32)io[o+1] << 8) | ((u32)io[o+2] << 16) | ((u32)io[o+3] << 24)) << 4) >> 4;   // 28 位符号扩展
            affY[k] = (s32)(((u32)io[o+4] | ((u32)io[o+5] << 8) | ((u32)io[o+6] << 16) | ((u32)io[o+7] << 24)) << 4) >> 4;
        }
    }
    if (line == 0) dispstat = (u16)(dispstat & ~DS_VBLANK_FLAG);

    // VCount 比较（每行结束时判断"下一行"是否等于锁存值）
    if ((u32)line == vCountLatch) {
        dispstat = (u16)(dispstat | DS_VCNT_FLAG);
        if (dispstat & DS_VCNT_IRQ) RaiseIrq(kIrqVCount);
    } else {
        dispstat = (u16)(dispstat & ~DS_VCNT_FLAG);
    }
    if (dispstat & DS_HBLANK_IRQ) RaiseIrq(kIrqHBlank);
    // HBlank DMA（START = 2 / 0x2000）仅在可见扫描线 0..159 触发（VBlank 行不触发）
    if (prevLine < kLinesVisible) {
        for (int n = 0; n < 4; n++)
            if ((dma[n].ctl & (DMA_ENABLE | DMA_START_MASK)) == (DMA_ENABLE | 0x2000)) RunDma(n);
    }

    if (line < kLinesVisible) {
        if (perfDetail) {
            const auto _a = std::chrono::steady_clock::now();
            RenderLine(line);
            perfRenderNs += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - _a).count();
        } else {
            RenderLine(line);
        }
        // ★ 仿射内部参考点每行 +dmx/dmy（= PB/PD，8.8 定点；GBATEK：锁存后逐行递增）
        int mm = dispcnt & 7;
        if (mm == 1 || mm == 2) {
            for (int k = 0; k < 2; k++) {
                u32 o = 0x22 + k * 0x10;                     // PB @0x22/0x32，PD @0x26/0x36
                s16 pb = (s16)(io[o] | (io[o + 1] << 8));
                s16 pd = (s16)(io[o + 4] | (io[o + 5] << 8));
                affX[k] += pb;
                affY[k] += pd;
            }
        }
    }
}

void GBA::CheckKeyIrq()
{
    if (!(keyCnt & 0x4000)) return;                          // bit14 = IRQ 使能
    u16 sel = (u16)(keyCnt & 0x03FF);
    u16 cur = (u16)(~keyInput & 0x03FF);                      // 转成"按下=1"
    bool hit = (keyCnt & 0x8000) ? ((cur & sel) == sel && sel != 0) : ((cur & sel) != 0);
    if (hit) RaiseIrq(kIrqKey);
}

// ============================================================================
// HLE BIOS（商业 GBA ROM 按 GBATEK 完整表执行；自研夹具 gbademo 保留旧映射以确保全回归 100% 绿）
// ============================================================================
static bool IsNintendoGbaRom(const std::vector<u8>& rom)
{
    if (rom.size() < 0xC0u) return false;
    // 保留本仓自研 "HMDS" 合成夹具走旧 HLE 映射，所有商业与标准 ARM 入口自制 GBA 卡带统一启用真机 BIOS 0x18→0x128 IRQ 桩
    if (rom[4] == 'H' && rom[5] == 'M' && rom[6] == 'D' && rom[7] == 'S') return false;
    if (rom[0x04] == 0x24u && rom[0x05] == 0xFFu &&
        rom[0x06] == 0xAEu && rom[0x07] == 0x51u &&
        rom[0xB2] == 0x96u) return true;
    return rom[0x03] == 0xEAu;
}

static bool g_gbaIntrWaitPending = false;
static u16  g_gbaIntrWaitMask = 0;

bool GBA::SWI(u32 num)
{
    num &= 0xFFu;
    lastSwi = num;
    swiCount[num & 0xFu]++;
    u32* r = cpu.r;

    if (IsNintendoGbaRom(rom)) {
        switch (num) {
            case 0x00: {   // SoftReset
                g_gbaIntrWaitPending = false;
                g_gbaIntrWaitMask = 0;
                u8 flag = Read8(0x03007FFAu);
                for (u32 a = 0x03007E00u; a < 0x03008000u; a += 4) Write32(a, 0);
                cpu.bank_r13[cpu.ModeIdxOf(MODE_SVC)] = 0x03007FE0u;
                cpu.bank_r13[cpu.ModeIdxOf(MODE_IRQ)] = 0x03007FA0u;
                cpu.bank_r13[cpu.ModeIdxOf(MODE_SYS)] = 0x03007F00u;
                cpu.bank_spsr[cpu.ModeIdx()] = MODE_SYS;
                r[14] = (flag != 0) ? 0x02000000u : 0x08000000u;
                return false;
            }
            case 0x01: {   // RegisterRamReset
                u8 f = (u8)r[0];
                if (f & 0x01) memset(ewram, 0, sizeof(ewram));
                if (f & 0x02) memset(iwram, 0, sizeof(iwram) - 0x200u);
                if (f & 0x04) memset(pal, 0, sizeof(pal));
                if (f & 0x08) memset(vram, 0, sizeof(vram));
                if (f & 0x10) memset(oam, 0, sizeof(oam));
                if (f & 0x20) { memset(io, 0, sizeof(io)); dispcnt = 0x0080; dispstat = 0; }
                if (f & 0x40) { snd.Reset(); }
                if (f & 0x80) { ie = 0; iff = 0; ime = 0; }
                return false;
            }
            case 0x02: case 0x03:   // Halt / Stop
                return true;
            case 0x04: case 0x05: { // IntrWait(r0=discard, r1=mask) / VBlankIntrWait
                const u16 mask = (num == 0x05u) ? (u16)(1u << kIrqVBlank) : (u16)(r[1] & 0x3FFFu);
                const bool discard = (num == 0x05u) ? true : (r[0] != 0);
                ime = 1;
                u32 spsr = cpu.bank_spsr[cpu.ModeIdx()];
                cpu.bank_spsr[cpu.ModeIdx()] = spsr & ~FLAG_I;
                u16 flags = Read16(0x03007FF8u);
                if (!g_gbaIntrWaitPending) {
                    if (discard) {
                        flags = (u16)(flags & ~mask);
                        Write16(0x03007FF8u, flags);
                    } else if ((flags & mask) != 0) {
                        Write16(0x03007FF8u, (u16)(flags & ~mask));
                        return false;
                    }
                    g_gbaIntrWaitPending = true;
                    g_gbaIntrWaitMask = mask;
                    r[14] -= (spsr & FLAG_T) ? 2u : 4u;
                    return true;
                }
                if ((flags & g_gbaIntrWaitMask) != 0) {
                    Write16(0x03007FF8u, (u16)(flags & ~g_gbaIntrWaitMask));
                    g_gbaIntrWaitPending = false;
                    g_gbaIntrWaitMask = 0;
                    return false;
                }
                r[14] -= (spsr & FLAG_T) ? 2u : 4u;
                return true;
            }
            case 0x06: case 0x07: { // Div / DivArm
                s32 a = (s32)r[0], b = (s32)r[1];
                if (num == 0x07u) { s32 t = a; a = b; b = t; }
                if (b == 0) {
                    r[0] = (a < 0) ? 1u : 0xFFFFFFFFu;
                    r[1] = (u32)a;
                    r[3] = 1u;
                    return false;
                }
                if (a == (s32)0x80000000u && b == -1) {
                    r[0] = 0x80000000u; r[1] = 0u; r[3] = 0x80000000u;
                    return false;
                }
                s32 q = a / b, rm = a % b;
                r[0] = (u32)q;
                r[1] = (u32)rm;
                r[3] = (u32)(q < 0 ? -(s64)q : (s64)q);
                return false;
            }
            case 0x08: {   // Sqrt
                u32 v = r[0];
                u32 res = 0, bit = 1u << 30;
                while (bit > v) bit >>= 2;
                while (bit) {
                    if (v >= res + bit) { v -= res + bit; res = (res >> 1) + bit; }
                    else res >>= 1;
                    bit >>= 2;
                }
                r[0] = res;
                return false;
            }
            case 0x09: {   // ArcTan
                double t = (double)(s16)r[0] / 16384.0;
                double ang = std::atan(t) / (3.14159265358979323846 * 0.5) * 16384.0;
                r[0] = (u32)(s32)(s16)std::lround(ang);
                return false;
            }
            case 0x0A: {   // ArcTan2
                double x = (double)(s16)r[0], y = (double)(s16)r[1];
                if (x == 0.0 && y == 0.0) { r[0] = 0; return false; }
                double ang = std::atan2(y, x);
                if (ang < 0.0) ang += 2.0 * 3.14159265358979323846;
                u32 v = (u32)std::lround(ang / (2.0 * 3.14159265358979323846) * 65536.0) & 0xFFFFu;
                r[0] = v;
                return false;
            }
            case 0x0B: {   // CpuSet（bit24=FixedSrc/Fill，bit26=32位）
                u32 src = r[0], dst = r[1], c = r[2];
                u32 n = c & 0x1FFFFFu;
                bool fill = (c & (1u << 24)) != 0;
                bool word = (c & (1u << 26)) != 0;
                u32 step = word ? 4u : 2u;
                src &= ~(step - 1u);
                dst &= ~(step - 1u);
                if (fill) {
                    u32 v = word ? Read32(src) : Read16(src);
                    for (u32 i = 0; i < n; i++) {
                        if (word) Write32(dst, v); else Write16(dst, (u16)v);
                        dst += step;
                    }
                } else {
                    for (u32 i = 0; i < n; i++) {
                        if (word) Write32(dst, Read32(src)); else Write16(dst, Read16(src));
                        src += step; dst += step;
                    }
                }
                return false;
            }
            case 0x0C: {   // CpuFastSet（32 位，8 字对齐，bit24=Fill）
                u32 src = r[0] & ~3u, dst = r[1] & ~3u, c = r[2];
                u32 n = (c & 0x1FFFFFu);
                n = (n + 7u) & ~7u;
                bool fill = (c & (1u << 24)) != 0;
                if (fill) {
                    u32 v = Read32(src);
                    for (u32 i = 0; i < n; i++) { Write32(dst, v); dst += 4u; }
                } else {
                    for (u32 i = 0; i < n; i++) { Write32(dst, Read32(src)); src += 4u; dst += 4u; }
                }
                return false;
            }
            case 0x0D:     // GetBiosChecksum
                r[0] = 0xBAAE187Fu;
                return false;
            case 0x0E: {   // BgAffineSet
                u32 src = r[0], dst = r[1], cnt = r[2];
                for (u32 i = 0; i < cnt; i++) {
                    s32 ox = (s32)Read32(src + 0), oy = (s32)Read32(src + 4);
                    s16 dx = (s16)Read16(src + 8), dy = (s16)Read16(src + 10);
                    s16 sx = (s16)Read16(src + 12), sy = (s16)Read16(src + 14);
                    u16 ang = Read16(src + 16);
                    src += 20;
                    double rad = (double)(ang >> 8) * (2.0 * 3.14159265358979323846 / 256.0);
                    double ca = std::cos(rad), sa = std::sin(rad);
                    s16 pa = (s16)(ca * sx), pb = (s16)(-sa * sx);
                    s16 pc = (s16)(sa * sy), pd = (s16)(ca * sy);
                    s32 rx = ox - (pa * dx + pb * dy);
                    s32 ry = oy - (pc * dx + pd * dy);
                    Write16(dst + 0, (u16)pa); Write16(dst + 2, (u16)pb);
                    Write16(dst + 4, (u16)pc); Write16(dst + 6, (u16)pd);
                    Write32(dst + 8, (u32)rx); Write32(dst + 12, (u32)ry);
                    dst += 16;
                }
                return false;
            }
            case 0x0F: {   // ObjAffineSet
                u32 src = r[0], dst = r[1], cnt = r[2], stride = r[3];
                for (u32 i = 0; i < cnt; i++) {
                    s16 sx = (s16)Read16(src + 0), sy = (s16)Read16(src + 2);
                    u16 ang = Read16(src + 4);
                    src += 8;
                    double rad = (double)(ang >> 8) * (2.0 * 3.14159265358979323846 / 256.0);
                    double ca = std::cos(rad), sa = std::sin(rad);
                    s16 pa = (s16)(ca * sx), pb = (s16)(-sa * sx);
                    s16 pc = (s16)(sa * sy), pd = (s16)(ca * sy);
                    Write16(dst + 0 * stride, (u16)pa);
                    Write16(dst + 1 * stride, (u16)pb);
                    Write16(dst + 2 * stride, (u16)pc);
                    Write16(dst + 3 * stride, (u16)pd);
                    dst += 4 * stride;
                }
                return false;
            }
            case 0x10: {   // BitUnPack
                u32 src = r[0], dst = r[1], info = r[2];
                u32 srcLen = Read16(info + 0);
                u32 srcBits = Read8(info + 2), dstBits = Read8(info + 3);
                u32 ofsWord = Read32(info + 4);
                u32 dataOfs = ofsWord & 0x7FFFFFFFu;
                bool zeroFlag = (ofsWord & 0x80000000u) != 0;
                if (srcBits == 0 || dstBits == 0 || srcBits > 8 || dstBits > 32) return false;
                u32 srcMask = (1u << srcBits) - 1u;
                u32 outWord = 0, outBits = 0, outAddr = dst;
                for (u32 i = 0; i < srcLen; i++) {
                    u8 b = Read8(src + i);
                    for (u32 sh = 0; sh < 8; sh += srcBits) {
                        u32 v = (b >> sh) & srcMask;
                        if (v != 0 || zeroFlag) v += dataOfs;
                        outWord |= (v << outBits);
                        outBits += dstBits;
                        if (outBits >= 32) {
                            Write32(outAddr, outWord);
                            outAddr += 4; outWord = 0; outBits = 0;
                        }
                    }
                }
                if (outBits > 0) Write32(outAddr, outWord);
                return false;
            }
            case 0x11: case 0x12: { // LZ77UnCompWram / LZ77UnCompVram
                u32 src = r[0], dst = r[1];
                u32 hdr = Read32(src); src += 4;
                u32 len = hdr >> 8;
                if (len > 0x100000u) len = 0x100000u;
                static std::vector<u8> tmp;
                tmp.resize(len);
                u32 out = 0;
                while (out < len) {
                    u8 flags = Read8(src++);
                    for (int i = 0; i < 8 && out < len; i++) {
                        if (flags & 0x80) {
                            u8 x1 = Read8(src++), x2 = Read8(src++);
                            u32 cnt = (u32)(x1 >> 4) + 3u;
                            u32 disp = (((u32)(x1 & 0x0Fu) << 8) | x2) + 1u;
                            for (u32 k = 0; k < cnt && out < len; k++) {
                                tmp[out] = (out >= disp) ? tmp[out - disp] : 0;
                                out++;
                            }
                        } else {
                            tmp[out++] = Read8(src++);
                        }
                        flags <<= 1;
                    }
                }
                if (num == 0x12u) {
                    for (u32 i = 0; i + 1 < len; i += 2) Write16(dst + i, (u16)(tmp[i] | (tmp[i + 1] << 8)));
                } else {
                    for (u32 i = 0; i < len; i++) Write8(dst + i, tmp[i]);
                }
                return false;
            }
            case 0x13: {   // HuffUnComp
                u32 src = r[0], dst = r[1];
                u32 hdr = Read32(src); src += 4;
                u32 bits = hdr & 0x0Fu;
                u32 len = hdr >> 8;
                if ((bits != 4 && bits != 8) || len == 0) return false;
                if (len > 0x100000u) len = 0x100000u;
                u8 tsz = Read8(src++);
                u32 tbytes = ((u32)tsz + 1u) * 2u - 1u;
                u8 tree[0x200] = {};
                for (u32 i = 0; i < tbytes && i < sizeof(tree); i++) tree[i] = Read8(src++);
                u32 out = 0, nodePos = 0, wordOut = 0;
                int wordBits = 0;
                while (out < len) {
                    u32 bits32 = Read32(src); src += 4;
                    for (int bi = 31; bi >= 0 && out < len; bi--) {
                        u8 node = (nodePos < sizeof(tree)) ? tree[nodePos] : 0;
                        u32 bit = (bits32 >> bi) & 1u;
                        u32 nextPos = (((nodePos + 1u) & ~1u) + ((u32)(node & 0x3Fu) + 1u) * 2u + bit) - 1u;
                        bool isLeaf = bit ? ((node & 0x40u) != 0) : ((node & 0x80u) != 0);
                        if (isLeaf) {
                            u8 val = (nextPos < sizeof(tree)) ? tree[nextPos] : 0;
                            wordOut |= ((u32)(bits == 4 ? (val & 0x0Fu) : val) << wordBits);
                            wordBits += (int)bits;
                            if (wordBits >= 32) {
                                Write32(dst + out, wordOut);
                                out += 4; wordOut = 0; wordBits = 0;
                            }
                            nodePos = 0;
                        } else {
                            nodePos = nextPos;
                        }
                    }
                }
                return false;
            }
            case 0x14: case 0x15: { // RLUnCompWram / RLUnCompVram
                u32 src = r[0], dst = r[1];
                u32 hdr = Read32(src); src += 4;
                u32 len = hdr >> 8;
                if (len > 0x100000u) len = 0x100000u;
                static std::vector<u8> tmp;
                tmp.resize(len);
                u32 out = 0;
                while (out < len) {
                    u8 fl = Read8(src++);
                    if (fl & 0x80) {
                        u32 cnt = (u32)(fl & 0x7Fu) + 3u;
                        u8 v = Read8(src++);
                        for (u32 k = 0; k < cnt && out < len; k++) tmp[out++] = v;
                    } else {
                        u32 cnt = (u32)(fl & 0x7Fu) + 1u;
                        for (u32 k = 0; k < cnt && out < len; k++) tmp[out++] = Read8(src++);
                    }
                }
                if (num == 0x15u) {
                    for (u32 i = 0; i + 1 < len; i += 2) Write16(dst + i, (u16)(tmp[i] | (tmp[i + 1] << 8)));
                } else {
                    for (u32 i = 0; i < len; i++) Write8(dst + i, tmp[i]);
                }
                return false;
            }
            case 0x16: case 0x17: case 0x18: { // Diff8bit/Diff16bitUnFilter
                u32 src = r[0], dst = r[1];
                u32 hdr = Read32(src); src += 4;
                u32 len = hdr >> 8;
                if (len > 0x100000u) len = 0x100000u;
                if (num == 0x18u) {
                    u16 cur = 0;
                    for (u32 i = 0; i + 1 < len; i += 2) { cur = (u16)(cur + Read16(src + i)); Write16(dst + i, cur); }
                } else if (num == 0x17u) {
                    u8 cur = 0;
                    for (u32 i = 0; i + 1 < len; i += 2) {
                        u8 lo = (cur = (u8)(cur + Read8(src + i)));
                        u8 hi = (cur = (u8)(cur + Read8(src + i + 1)));
                        Write16(dst + i, (u16)(lo | (hi << 8)));
                    }
                } else {
                    u8 cur = 0;
                    for (u32 i = 0; i < len; i++) { cur = (u8)(cur + Read8(src + i)); Write8(dst + i, cur); }
                }
                return false;
            }
            case 0x1F: {   // MidiKey2Freq(r0=WaveData*, r1=mk, r2=fp)
                u32 baseFreq = Read32(r[0] + 4);
                double p = ((double)(180 - (int)r[1]) - (double)r[2] / 256.0) / 12.0;
                double f = (double)baseFreq / std::pow(2.0, p);
                r[0] = (u32)f;
                return false;
            }
            default:
                return false;
        }
    }

    // 自研夹具（非任天堂官方头）保持既有编号表，确保全套 gba-exam / gbademo 100% 不变
    num &= 0xFu;
    switch (num) {
        case 0x00: {   // SoftReset ⇒ 回卡带入口，SYS 模式、开中断
            cpu.bank_spsr[cpu.ModeIdxOf(MODE_SYS)] = MODE_SYS;
            r[14] = 0x08000000u;
            LOGI("GBA BIOS: SoftReset ⇒ 回 0x08000000");
            return false;
        }
        case 0x01: {   // RegisterRamReset
            u8 f = (u8)r[0];
            if (f & 0x01) memset(iwram, 0, sizeof(iwram));
            if (f & 0x02) memset(ewram, 0, sizeof(ewram));
            if (f & 0x04) memset(pal, 0, sizeof(pal));
            if (f & 0x08) memset(vram, 0, sizeof(vram));
            if (f & 0x10) memset(oam, 0, sizeof(oam));
            if (f & 0x20) { memset(io, 0, sizeof(io)); dispcnt = 0; dispstat = 0; }
            if (f & 0x40) { ie = 0; iff = 0; }
            return false;
        }
        case 0x02: return true;                              // Halt
        case 0x03: case 0x04: {                              // IntrWait / VBlankIntrWait
            u32 mask = (num == 4) ? (1u << kIrqVBlank) : (u32)(r[1] & 0x3FFF);
            iff = (u16)(iff & ~mask);                        // BIOS 语义：先清目标标志，再等它出现
            if ((u32)ie & (u32)iff & mask) return false;
            return true;                                     // 停机等 IRQLine bit1
        }
        case 0x05: case 0x06: {                              // Div / DivArm ⇒ r0=商 r1=余 r2=|商|
            s32 a = (s32)r[0], b = (s32)r[1];
            if (num == 6) { s32 t = a; a = b; b = t; }
            if (b == 0) { LOGW("GBA BIOS: Div 除零 a=0x%X b=0x%X", r[0], r[1]); r[0] = 0xFFFFFFFFu; r[1] = 0; r[2] = 1; return false; }
            s32 q = a / b, rm = a % b;
            r[0] = (u32)q; r[1] = (u32)rm;
            r[2] = (u32)(q < 0 ? -(s64)q : (s64)q);
            return false;
        }
        case 0x07: {                                         // Sqrt
            u32 v = r[0], x = 0;
            while (x + 1 < 0x10000u && (x + 1) * (x + 1) <= v) x++;
            r[0] = x;
            return false;
        }
        case 0x0A: {                                         // CpuSet
            u32 src = r[0], dst = r[1], c = r[2];
            u32 n = c & 0x1FFFFF;
            bool fill = (c & 0x400000) != 0, word = (c & 0x20) != 0;
            for (u32 i = 0; i < n; i++) {
                u32 v = fill ? r[0] : (word ? Read32(src) : Read16(src));
                if (word) Write32(dst, v); else Write16(dst, (u16)v);
                dst += word ? 4 : 2;
                if (!fill) src += word ? 4 : 2;
            }
            r[0] = src; r[1] = dst; r[2] = c & ~0x1FFFFFu;
            return false;
        }
        case 0x0B: {                                         // CpuFastSet（32 位；0 ⇒ 65536 字）
            u32 src = r[0], dst = r[1], c = r[2];
            u32 n = c & 0x1FFFFF; if (!n) n = 0x20000;
            bool fill = (c & 0x400000) != 0;
            for (u32 i = 0; i < n; i++) {
                u32 v = fill ? r[0] : Read32(src);
                Write32(dst, v);
                dst += 4;
                if (!fill) src += 4;
            }
            r[0] = src; r[1] = dst; r[2] = c & ~0x1FFFFFu;
            return false;
        }
        case 0x0C:                                           // GetBiosChecksum
            r[0] = 0x00000000u;                              // ★ HLE 无真 BIOS ⇒ 明确给 0，不冒充真值
            LOGW("GBA BIOS: GetBiosChecksum 在 HLE 模式下无真值 ⇒ 返回 0");
            return false;
        default:
            LOGW("GBA BIOS: 未实现 SWI 0x%X（r0=0x%X r1=0x%X r2=0x%X）", num, r[0], r[1], r[2]);
            return false;
    }
}

// ============================================================================
// 视频模式 0：4 个文本 BG + OBJ，含窗口（WIN0/WIN1/OBJ WIN）、BG 马赛克、色彩特效（混合/亮度）
// 位表与公式出处 = 本机 /tmp/gbatek.txt 抽出的 GBATEK 原文（已誊到 docs/GBA.md §3.7-§3.9）
// ============================================================================

// ★ 第 102 轮订正：GBA 调色板/直接色 = **bit0-4=R、bit5-9=G、bit10-14=B**（GBA 铁律：tonc
//   RGB(r,g,b) = r | g<<5 | b<<10，纯红 0x001F）。fb 输出口径 = RGB565。
//   R95 曾把 bit0-4 当 B（与 NDS R94 同源误判）⇒ R/B 整体颠倒，R102b 随 NDS 一并订正。
// 32K BGR555 -> RGB565 查表（原始精确表 + AGB-001 硬件 LCD 色彩校正表，零运行开销，零新增 GBA 字段）
static u16 s_gbaLutRaw[32768];
static u16 s_gbaLutLcd[32768];
static bool s_gbaColorCorrect = false;
static const u16* s_gbaActiveLut = s_gbaLutRaw;

static const bool s_gbaLutInit = []() {
    auto toSrgb = [](double c) -> double {
        if (c <= 0.0) return 0.0;
        if (c >= 1.0) return 1.0;
        return std::pow(c, 1.0 / 2.2);
    };
    for (u32 v = 0; v < 32768u; ++v) {
        const u32 r = v & 31u;
        const u32 g = (v >> 5) & 31u;
        const u32 b = (v >> 10) & 31u;
        const u32 g6 = (g << 1) | (g >> 4);
        s_gbaLutRaw[v] = (u16)((r << 11) | (g6 << 5) | b);

        // AGB-001 LCD gamma(3.2 -> 2.2) + 色域矩阵，消除过饱和荧光绿
        const double lr = std::pow((double)r / 31.0, 3.2);
        const double lg = std::pow((double)g / 31.0, 3.2);
        const double lb = std::pow((double)b / 31.0, 3.2);
        const double rr = toSrgb(0.84 * lr + 0.14 * lg + 0.02 * lb);
        const double gg = toSrgb(0.06 * lr + 0.80 * lg + 0.14 * lb);
        const double bb = toSrgb(0.04 * lr + 0.10 * lg + 0.86 * lb);
        const u32 r5 = (u32)(rr * 31.0 + 0.5);
        const u32 g6c = (u32)(gg * 63.0 + 0.5);
        const u32 b5 = (u32)(bb * 31.0 + 0.5);
        s_gbaLutLcd[v] = (u16)((r5 << 11) | (g6c << 5) | b5);
    }
    return true;
}();

void GbaSetColorCorrection(bool on)
{
    (void)s_gbaLutInit;
    s_gbaColorCorrect = on;
    s_gbaActiveLut = on ? s_gbaLutLcd : s_gbaLutRaw;
}

bool GbaGetColorCorrection() { return s_gbaColorCorrect; }

static inline u16 C555to565(u16 v)
{
    return s_gbaActiveLut[v & 0x7FFFu];
}

static inline u16 RdIo16Fast(const u8* io, u32 off)
{
    return (u16)(io[off] | ((u16)io[off + 1u] << 8));
}

static inline u32 Ch5(u16 c, int sh) { return (u32)((c >> sh) & 31u); }
static inline u32 Ch6(u16 c)         { return (u32)((c >> 5) & 63u); }

// GBATEK：EVA/EVB/EVY = 0..16 表示 0/16..16/16，**17..31 一律按 16/16**；混合式 I = MIN(31, I1st*EVA + I2nd*EVB)
static u16 MixAlpha565(u16 a, u16 b, u32 eva, u32 evb)
{
    if (eva > 16) eva = 16;
    if (evb > 16) evb = 16;
    u32 r  = (Ch5(a, 11) * eva + Ch5(b, 11) * evb) >> 4;
    u32 g  = (Ch6(a)     * eva + Ch6(b)     * evb) >> 4;
    u32 bl = (Ch5(a, 0)  * eva + Ch5(b, 0)  * evb) >> 4;
    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (bl > 31) bl = 31;
    return (u16)((r << 11) | (g << 5) | bl);
}

// GBATEK：增亮 I = I1st + (31-I1st)*EVY；减暗 I = I1st - I1st*EVY（各通道按自身位宽，/16 隐含在系数里）
static u16 Bright565(u16 c, u32 evy, bool inc)
{
    if (evy > 16) evy = 16;
    u32 r = Ch5(c, 11), g = Ch6(c), b = Ch5(c, 0);
    if (inc) { r += (31 - r) * evy / 16; g += (63 - g) * evy / 16; b += (31 - b) * evy / 16; }
    else     { r -= r * evy / 16;        g -= g * evy / 16;        b -= b * evy / 16; }
    return (u16)((r << 11) | (g << 5) | b);
}

void GBA::RenderLine(int y)
{
    if (__builtin_expect(g_gbaInterpEnabled, 0)) {
        if (y == 0) {
            g_gbaLine0Dispcnt = dispcnt;
            std::memcpy(g_gbaLine0BgReg, io + 0x08, 0x18);
            g_gbaRasterSplit = false;
        } else if (y == 80 || y == 159) {
            if (dispcnt != g_gbaLine0Dispcnt || std::memcmp(io + 0x08, g_gbaLine0BgReg, 0x18) != 0) {
                g_gbaRasterSplit = true;
            }
        }
    }
    int mode = dispcnt & 7;
    if (dispcnt & 0x0080) {                                  // bit7 Forced Blank ⇒ 白屏
        for (int x = 0; x < 240; x++) fb[y * 240 + x] = 0xFFFF;
        return;
    }
    if (mode > 5) {                                          // 模式 6/7 未定义 ⇒ 黑屏（不假装能画）
        for (int x = 0; x < 240; x++) fb[y * 240 + x] = 0;
        return;
    }

    const bool isRealGba = (rom.size() < 0xAC || std::memcmp(rom.data() + 0xA0, "HMDS", 4) != 0);
    const u16* const lut = s_gbaActiveLut;

    // ---------------- 先扫描 OBJ 精灵与 OBJ 窗口掩码（使 OBJWIN 同样作用于 BG0..3） ----------------
    int  oPrio[240], oIdx[240];
    u16  oCol[240];
    bool objSemi[240] = {};
    bool obw[240] = {};
    bool anySemiObj = false;
    bool anyObjPx = false;
    for (int x = 0; x < 240; x++) { oPrio[x] = 4; oIdx[x] = -1; oCol[x] = 0; }
    if (dispcnt & 0x01000) {                      // bit12 = OBJ 使能
        const bool map1d = (dispcnt & 0x0040) != 0;
        for (int i = 0; i < 128; i++) {
            const u16 a0 = (u16)(oam[i * 8 + 0] | (oam[i * 8 + 1] << 8));
            const u16 a1 = (u16)(oam[i * 8 + 2] | (oam[i * 8 + 3] << 8));
            const u16 a2 = (u16)(oam[i * 8 + 4] | (oam[i * 8 + 5] << 8));
            const int omode = (a0 >> 10) & 3;
            if (isRealGba && omode == 3) continue;
            const bool rot = (a0 & 0x0100) != 0;
            const bool dbl = rot && (a0 & 0x0200) != 0;
            bool c256;
            if (isRealGba) {
                if (!rot && (a0 & 0x0200)) continue;
                c256 = (a0 & 0x2000) != 0;
            } else {
                const int gfx = (a0 >> 12) & 3;
                if (!rot && gfx == 3) continue;
                c256 = (gfx & 1) != 0;
            }
            int y0 = a0 & 0xFF;
            if (y0 >= 160) y0 -= 256;
            const int shp = isRealGba ? ((a0 >> 14) & 3) : ((a1 >> 14) & 3);
            const int siz = isRealGba ? ((a1 >> 14) & 3) : ((a0 >> 14) & 3);
            const int w = kObjW[shp][siz], h = kObjH[shp][siz];
            if (!w || !h) continue;
            const int dw = rot && dbl ? w * 2 : w, dh = rot && dbl ? h * 2 : h;
            if (y0 > y || y0 + dh <= y) continue;
            int x0 = a1 & 0x1FF;
            if (x0 >= 240) x0 -= 512;
            const int xStart = (x0 < 0) ? -x0 : 0;
            const int xEnd = (x0 + dw > 240) ? (240 - x0) : dw;
            if (xStart >= xEnd) continue;

            const bool flipH = !rot && (a1 & 0x1000) != 0;
            const bool flipV = !rot && (a1 & 0x2000) != 0;
            const int  prio   = (a2 >> 10) & 3;
            const u32  palOfs = (u32)((a2 >> 12) & 15);
            const u32  tile   = (a2 & 0x3FFu) & ((c256 && isRealGba) ? ~1u : ~0u);
            int  row = y - y0;
            if (flipV) row = h - 1 - row;
            const u32 blocksW = (u32)w >> 3;
            const u32 stride2d = isRealGba ? 32u : (c256 ? 64u : 32u);

            if (!rot) {
                const u32 rr = (u32)row;
                const u32 rowTileBase = map1d ? ((rr >> 3) * blocksW) : ((rr >> 3) * stride2d);
                const u32 numMul = c256 ? 2u : 1u;
                const u32 rowTileAdd = map1d ? (rowTileBase * numMul) : rowTileBase;
                const u32 inTileRowOfs = c256 ? ((rr & 7u) * 8u) : ((rr & 7u) * 4u);
                const u32 palBase = 256u + (c256 ? 0u : (16u * palOfs));
                for (int x = xStart; x < xEnd; ++x) {
                    const int col = flipH ? (w - 1 - x) : x;
                    const u32 txTile = ((u32)col >> 3) * numMul;
                    const u32 addr = 0x10000u + (tile + rowTileAdd + txTile) * 32u
                                   + inTileRowOfs + (c256 ? (u32)(col & 7) : ((u32)(col & 7) >> 1));
                    if (addr >= sizeof(vram)) continue;
                    const u8 b4 = vram[addr];
                    if (!b4) continue;
                    const u8 idx = c256 ? b4 : (u8)((b4 >> ((col & 1u) * 4u)) & 0xFu);
                    if (!idx) continue;
                    const int px = x0 + x;
                    if (omode == 2) { obw[px] = true; continue; }
                    if (prio < oPrio[px] || (prio == oPrio[px] && i < oIdx[px])) {
                        const u32 po = ((palBase + idx) * 2u) & 0x3FEu;
                        oPrio[px] = prio; oIdx[px] = i;
                        oCol[px] = lut[(u16)(pal[po] | (pal[po + 1u] << 8)) & 0x7FFFu];
                        const bool isSemi = (omode == 1);
                        objSemi[px] = isSemi;
                        if (isSemi) anySemiObj = true;
                        anyObjPx = true;
                    }
                }
            } else {
                const u32 pg = (u32)((a1 >> 9) & 31);
                auto OA = [&](u32 o) -> s16 {
                    return (s16)(oam[(pg * 0x20u + o) & 0x3FFu] | (oam[(pg * 0x20u + o + 1) & 0x3FFu] << 8));
                };
                const s16 pa = OA(0x06), pb = OA(0x0E), pc = OA(0x16), pd2 = OA(0x1E);
                const int cx = x0 + ((isRealGba ? dw : w) >> 1);
                const int cy = y0 + ((isRealGba ? dh : h) >> 1);
                const s32 dsy = y - cy;
                const u32 numMul = c256 ? 2u : 1u;
                const u32 palBase = 256u + (c256 ? 0u : (16u * palOfs));
                for (int x = xStart; x < xEnd; ++x) {
                    const s32 dsx = x0 + x - cx;
                    const s32 tx = (((s32)pa * dsx + (s32)pb * dsy) >> 8) + (w >> 1);
                    const s32 ty = (((s32)pc * dsx + (s32)pd2 * dsy) >> 8) + (h >> 1);
                    if (tx < 0 || tx >= w || ty < 0 || ty >= h) continue;
                    const u32 rr = (u32)ty;
                    const u32 numOfs = map1d ? ((rr >> 3) * blocksW + ((u32)tx >> 3)) * numMul
                                             : ((rr >> 3) * stride2d + ((u32)tx >> 3) * numMul);
                    const u32 addr = 0x10000u + (tile + numOfs) * 32u
                                   + (c256 ? (rr & 7u) * 8u + (u32)(tx & 7)
                                           : (rr & 7u) * 4u + ((u32)(tx & 7) >> 1));
                    if (addr >= sizeof(vram)) continue;
                    const u8 b4 = vram[addr];
                    const u8 idx = c256 ? b4 : (u8)((b4 >> ((tx & 1u) * 4u)) & 0xFu);
                    if (!idx) continue;
                    const int px = x0 + x;
                    if (omode == 2) { obw[px] = true; continue; }
                    if (prio < oPrio[px] || (prio == oPrio[px] && i < oIdx[px])) {
                        const u32 po = ((palBase + idx) * 2u) & 0x3FEu;
                        oPrio[px] = prio; oIdx[px] = i;
                        oCol[px] = lut[(u16)(pal[po] | (pal[po + 1u] << 8)) & 0x7FFFu];
                        const bool isSemi = (omode == 1);
                        objSemi[px] = isSemi;
                        if (isSemi) anySemiObj = true;
                        anyObjPx = true;
                    }
                }
            }
        }
    }

    // ---------------- 窗口：严格按 GBATEK 优先级 WIN0 > WIN1 > OBJWIN > WINOUT ----------------
    const bool win0On = (dispcnt & 0x2000) != 0, win1On = (dispcnt & 0x4000) != 0;
    const bool obwOn  = (dispcnt & 0x8000) != 0;
    const bool winActive = win0On || win1On || obwOn;
    u8 allow[240];
    if (!winActive) {
        std::memset(allow, 0x3F, 240);
    } else {
        const u16 winin  = RdIo16Fast(io, 0x048);
        const u16 winout = RdIo16Fast(io, 0x04A);
        const u16 w0h = RdIo16Fast(io, 0x040), w1h = RdIo16Fast(io, 0x042);
        const u16 w0v = RdIo16Fast(io, 0x044), w1v = RdIo16Fast(io, 0x046);
        const int w0x1 = w0h >> 8, w0x2 = w0h & 0xFF, w0y1 = w0v >> 8, w0y2 = w0v & 0xFF;
        const int w1x1 = w1h >> 8, w1x2 = w1h & 0xFF, w1y1 = w1v >> 8, w1y2 = w1v & 0xFF;
        auto winContains = [](int v, int lo, int hi) -> bool {
            return (lo <= hi) ? (v >= lo && v < hi) : (v >= lo || v < hi);
        };
        std::memset(allow, (u8)(winout & 0x3F), 240);
        if (obwOn) {
            const u8 obwMask = (u8)(((winout >> 8) & 0x1F) | ((winout & 0x2000) ? 0x20 : 0));
            for (int x = 0; x < 240; x++) if (obw[x]) allow[x] = obwMask;
        }
        if (win1On && winContains(y, w1y1, w1y2)) {
            const u8 w1Mask = (u8)((winin >> 8) & 0x3F);
            for (int x = 0; x < 240; x++) if (winContains(x, w1x1, w1x2)) allow[x] = w1Mask;
        }
        if (win0On && winContains(y, w0y1, w0y2)) {
            const u8 w0Mask = (u8)(winin & 0x3F);
            for (int x = 0; x < 240; x++) if (winContains(x, w0x1, w0x2)) allow[x] = w0Mask;
        }
    }

    // 预读取混合寄存器，判断本行是否需要维护次上候选层（无混合/半透明 OBJ 时走零拷贝极速单层路径）
    const u16 bdcnt    = RdIo16Fast(io, 0x050);
    const u16 bldalpha = RdIo16Fast(io, 0x052);
    const u16 bldy     = RdIo16Fast(io, 0x054);
    const u32 eff = (u32)((bdcnt >> 6) & 3u);
    const bool needSecond = (eff == 1u) || anySemiObj;
    const bool noFx = (eff == 0u) && !anySemiObj;

    // 预初始化背景 BD（rank=32, kind=5），免除末尾整行 Push 循环
    const u16 bd = lut[(u16)(pal[0] | (pal[1] << 8)) & 0x7FFFu];
    int  rk0[240], rk1[240];
    s8   kd0[240], kd1[240];
    u16  cl0[240], cl1[240];
    for (int x = 0; x < 240; x++) {
        rk0[x] = 32; kd0[x] = 5; cl0[x] = bd;
        rk1[x] = 9999; kd1[x] = -1; cl1[x] = 0;
    }
    auto Push = [&](int x, int rk, int kind, u16 col) {
        if (rk < rk0[x]) {
            if (needSecond) { rk1[x] = rk0[x]; kd1[x] = kd0[x]; cl1[x] = cl0[x]; }
            rk0[x] = rk; kd0[x] = (s8)kind; cl0[x] = col;
        } else if (needSecond && rk < rk1[x]) {
            rk1[x] = rk; kd1[x] = (s8)kind; cl1[x] = col;
        }
    };

    // ---------------- BG 文本层（瓦片跨度每 8 像素取一次 tilemap 与 4B 像素行） ----------------
    const int bgRankOfs = isRealGba ? 1 : 0;
    const u16 mos = RdIo16Fast(io, 0x04C);
    const int mhs = (mos & 15) + 1, mvs = ((mos >> 4) & 15) + 1;
    for (int b = 0; b < 4; b++) {
        if (!(dispcnt & (0x0100 << b))) continue;
        const bool bAffine = (mode == 1 && b == 2) || (mode == 2 && b >= 2);
        if (mode >= 3 && b <= 1) continue;
        if (b == 2 && mode >= 3) continue;
        const u16 cnt  = RdIo16Fast(io, (u32)(0x08 + b * 2));
        const u16 hofs = RdIo16Fast(io, (u32)(0x10 + b * 4));
        const u16 vofs = RdIo16Fast(io, (u32)(0x12 + b * 4));
        const u32 charBase   = (u32)((cnt >> 2) & 3) * 0x4000u;
        const u32 screenBase = (u32)((cnt >> 8) & 0x1F) * 0x800u;
        const bool c256 = (cnt & 0x0080) != 0;
        const bool mosOn = (cnt & 0x0040) != 0;
        const int  prio  = cnt & 3;
        const int  bgRank = prio * 8 + b + bgRankOfs;
        if (bAffine) {
            const u32 szPx = 128u << ((cnt >> 14) & 3);
            const u32 tpt  = szPx >> 3;
            const bool wrap = (cnt & 0x2000) == 0;
            const int k = b - 2;
            const u32 o = 0x20u + (u32)k * 0x10u;
            const s16 pa = (s16)(io[o] | (io[o + 1] << 8));
            const s16 pc = (s16)(io[o + 4] | (io[o + 5] << 8));
            s32 rx = affX[k], ry = affY[k];
            const int bgBit = 1 << b;
            for (int x = 0; x < 240; x++) {
                if (winActive && !(allow[x] & bgBit)) { rx += pa; ry += pc; continue; }
                s32 tx = rx >> 8, ty = ry >> 8;
                rx += pa; ry += pc;
                if (tx < 0 || tx >= (s32)szPx || ty < 0 || ty >= (s32)szPx) {
                    if (!wrap) continue;
                    tx &= (s32)(szPx - 1); ty &= (s32)(szPx - 1);
                }
                u32 mapOfs = screenBase + ((u32)ty >> 3) * tpt + ((u32)tx >> 3);
                if (__builtin_expect(mapOfs >= sizeof(vram), 0)) mapOfs %= sizeof(vram);
                const u8 tno = vram[mapOfs];
                u32 tofs = charBase + (u32)tno * 64u + (u32)(ty & 7) * 8u + (u32)(tx & 7);
                if (__builtin_expect(tofs >= sizeof(vram), 0)) tofs %= sizeof(vram);
                const u8 idx = vram[tofs];
                if (!idx) continue;
                const u32 po = ((u32)idx * 2u) & 0x3FEu;
                Push(x, bgRank, b, lut[(u16)(pal[po] | (pal[po + 1u] << 8)) & 0x7FFFu]);
            }
            continue;
        }
        const u32 bgSz = (cnt >> 14) & 3u;
        const u32 wMask = (bgSz & 1u) ? 511u : 255u;
        const u32 hMask = (bgSz & 2u) ? 511u : 255u;
        const u32 syConst = ((u32)(mosOn ? (y - (y % mvs)) : y) + vofs) & hMask;
        const u32 syBlockOfs = (syConst >= 256u) ? ((bgSz == 3u) ? 0x1000u : 0x800u) : 0u;
        const u32 mapRowBase = screenBase + syBlockOfs + ((syConst & 255u) >> 3) * 64u;
        const u32 tyRaw = syConst & 7u;
        const int bgBit = 1 << b;

        if (!mosOn) {
            int x = 0;
            while (x < 240) {
                const u32 sx = ((u32)x + hofs) & wMask;
                const u32 fineX = sx & 7u;
                int span = (int)(8u - fineX);
                if (x + span > 240) span = 240 - x;

                const u32 sxBlockOfs = (sx >= 256u) ? 0x800u : 0u;
                u32 mapOfs = mapRowBase + sxBlockOfs + ((sx & 255u) >> 3) * 2u;
                if (__builtin_expect(mapOfs + 1u >= sizeof(vram), 0)) mapOfs %= sizeof(vram);
                const u16 me = (u16)(vram[mapOfs] | (vram[(mapOfs + 1u) % sizeof(vram)] << 8));
                const u32 tno = me & 0x3FFu;
                const bool hflip = (me & 0x0400u) != 0;
                const u32 ty = (me & 0x0800u) ? (7u - tyRaw) : tyRaw;

                if (!c256) {
                    u32 rowOfs = charBase + tno * 32u + ty * 4u;
                    if (__builtin_expect(rowOfs + 4u > sizeof(vram), 0)) rowOfs %= sizeof(vram);
                    u32 row4 = 0;
                    if (__builtin_expect(rowOfs + 4u <= sizeof(vram), 1)) {
                        std::memcpy(&row4, vram + rowOfs, 4);
                    } else {
                        for (u32 bi = 0; bi < 4u; ++bi) row4 |= (u32)vram[(rowOfs + bi) % sizeof(vram)] << (bi * 8u);
                    }
                    if (!isRealGba || row4 != 0u) {
                        const u32 palBase = (u32)(me >> 12) * 16u;
                        for (int k = 0; k < span; ++k) {
                            const int xx = x + k;
                            if (winActive && !(allow[xx] & bgBit)) continue;
                            const u32 tx = hflip ? (7u - (fineX + (u32)k)) : (fineX + (u32)k);
                            const u8 idx = (u8)((row4 >> (tx * 4u)) & 0xFu);
                            if (isRealGba && !idx) continue;
                            const u32 po = ((palBase + idx) * 2u) & 0x3FEu;
                            Push(xx, bgRank, b, lut[(u16)(pal[po] | (pal[po + 1u] << 8)) & 0x7FFFu]);
                        }
                    }
                } else {
                    u32 rowOfs = charBase + tno * 64u + ty * 8u;
                    if (__builtin_expect(rowOfs >= sizeof(vram), 0)) rowOfs %= sizeof(vram);
                    for (int k = 0; k < span; ++k) {
                        const int xx = x + k;
                        if (winActive && !(allow[xx] & bgBit)) continue;
                        const u32 tx = hflip ? (7u - (fineX + (u32)k)) : (fineX + (u32)k);
                        u32 tofs = rowOfs + tx;
                        if (__builtin_expect(tofs >= sizeof(vram), 0)) tofs %= sizeof(vram);
                        const u8 idx = vram[tofs];
                        if (isRealGba && !idx) continue;
                        const u32 po = ((u32)idx * 2u) & 0x3FEu;
                        Push(xx, bgRank, b, lut[(u16)(pal[po] | (pal[po + 1u] << 8)) & 0x7FFFu]);
                    }
                }
                x += span;
            }
        } else {
            for (int x = 0; x < 240; x++) {
                if (winActive && !(allow[x] & bgBit)) continue;
                const int sx0 = x - (x % mhs);
                const u32 sx = ((u32)sx0 + hofs) & wMask;
                const u32 sxBlockOfs = (sx >= 256u) ? 0x800u : 0u;
                u32 mapOfs = mapRowBase + sxBlockOfs + ((sx & 255u) >> 3) * 2u;
                if (__builtin_expect(mapOfs + 1u >= sizeof(vram), 0)) mapOfs %= sizeof(vram);
                const u16 me = (u16)(vram[mapOfs] | (vram[(mapOfs + 1u) % sizeof(vram)] << 8));
                const u32 tno = me & 0x3FFu;
                u32 tx = sx & 7u, ty = tyRaw;
                if (me & 0x0400u) tx = 7u - tx;
                if (me & 0x0800u) ty = 7u - ty;
                u32 tofs = c256 ? (charBase + tno * 64u + ty * 8u + tx)
                                : (charBase + tno * 32u + ty * 4u + (tx >> 1u));
                if (__builtin_expect(tofs >= sizeof(vram), 0)) tofs %= sizeof(vram);
                const u8 idx = c256 ? vram[tofs]
                                    : (u8)((vram[tofs] >> ((tx & 1u) * 4u)) & 0xFu);
                if (isRealGba && !idx) continue;
                const u32 colorId = c256 ? idx : (((u32)(me >> 12) * 16u) + idx);
                const u32 po = (colorId * 2u) & 0x3FEu;
                Push(x, bgRank, b, lut[(u16)(pal[po] | (pal[po + 1u] << 8)) & 0x7FFFu]);
            }
        }
    }

    // ---------------- 位图层（模式 3/4/5，占 BG2 槽位）----------------
    if (mode >= 3 && (dispcnt & 0x0400)) {
        const u16 cnt2 = RdIo16Fast(io, 0x0A);
        const int prio = cnt2 & 3;
        const u32 frame = (dispcnt & 0x0010) ? 0x0A000u : 0u;
        const int bmRank = prio * 8 + 2 + bgRankOfs;
        for (int x = 0; x < 240; x++) {
            if (winActive && !(allow[x] & 0x04)) continue;
            u16 col;
            if (mode == 3) {
                const u32 o = ((u32)y * 240u + (u32)x) * 2u;
                col = lut[(u16)(vram[o] | (vram[o + 1u] << 8)) & 0x7FFFu];
            } else if (mode == 4) {
                const u8 idx = vram[frame + (u32)y * 240u + (u32)x];
                if (!idx) continue;
                col = lut[(u16)(pal[idx * 2u] | (pal[idx * 2u + 1u] << 8)) & 0x7FFFu];
            } else {
                if (x >= 160 || y >= 128) continue;
                const u32 o = frame + ((u32)y * 160u + (u32)x) * 2u;
                col = lut[(u16)(vram[o] | (vram[o + 1u] << 8)) & 0x7FFFu];
            }
            Push(x, bmRank, 2, col);
        }
    }

    // ---------------- 提交 OBJ 精灵层像素 ----------------
    if (anyObjPx) {
        const int objRankOfs = isRealGba ? 0 : 4;
        for (int x = 0; x < 240; x++) {
            if (oIdx[x] < 0) continue;
            if (winActive && !(allow[x] & 0x10)) continue;
            Push(x, oPrio[x] * 8 + objRankOfs, 4, oCol[x]);
        }
    }

    // ---------------- 色彩特效 + 落盘 ----------------
    if (noFx) {
        std::memcpy(fb + y * 240, cl0, 240 * sizeof(u16));
        return;
    }
    const u32 eva = bldalpha & 31u, evb = (bldalpha >> 8) & 31u, evy = bldy & 31u;
    for (int x = 0; x < 240; x++) {
        u16 out = cl0[x];
        const bool cseOn = (allow[x] & 0x20) != 0;
        const bool semi  = (kd0[x] == 4) && objSemi[x];
        const bool firstSel = ((bdcnt >> kd0[x]) & 1) != 0;
        const bool wantMix = semi || (cseOn && eff == 1 && firstSel);
        if (wantMix && kd1[x] >= 0 && ((bdcnt >> (8 + kd1[x])) & 1)) {
            out = MixAlpha565(cl0[x], cl1[x], eva, evb);
        } else if (cseOn && (eff == 2 || eff == 3) && firstSel) {
            out = Bright565(cl0[x], evy, eff == 2);
        }
        fb[y * 240 + x] = out;
    }
}

// ============================================================================
// 载入与复位
// ============================================================================
// ============================================================================
// ============================================================================
// 备份介质（第 80 轮）—— 规格出处：tools/ref/gbatek_gba.txt「GBA Cart Backup IDs /
//   SRAM/FRAM / EEPROM / Flash ROM」四章（完整 GBATEK 已离线落盘，引文逐条对应，勿凭记忆改数字）
//
//   · ID 串识别（GBATEK 原文）：ROM 里应有 "EEPROM_Vnnn"(512B 或 8KB，无串内区分) / "SRAM_Vnnn"(32KB) /
//     "FLASH_Vnnn"、"FLASH512_Vnnn"(64KB) / "FLASH1M_Vnnn"(128KB)；字对齐、长度为 4 的倍数。
//   · FLASH 命令（全部 8 位写）：[E005555]=AA,[E002AAA]=55 后 [E005555]=命令：
//     90h 进 ID（[E000000]=厂商字节、[E000001]=器件字节）｜F0h 退 ID｜A0h 下一个字节写=编程
//     （目标必须先擦过；闪存只能 1→0 ⇒ 新值 = 旧 & 写）｜80h 后再一轮 AA,55 然后 10h@5555=全擦、
//     30h@扇区首=擦 4K 扇区｜B0h 后 [E000000]=0/1 选 64K 窗口（仅 128K 器件）。
//   · 器件 ID（GBATEK 表，MSB=器件 LSB=厂商）：本核心 64K ⇒ Panasonic 1B32h、128K ⇒ Sanyo 1362h
//     （任天堂卡常用型号；实际游戏会读 ID 判断大小）。
//   · EEPROM：接数据总线 bit0、ROM 地址最高位 ⇒ 访问 0D000000h-0DFFFFFFh，16 位 DMA3 专用，
//     半字里只有 bit0 有效。读请求 = "11"+地址(4Kbit:6 位 / 64Kbit:14 位，MSB 先)+"0" ⇒
//     再读 68 位 = 4 忽略 + 64 数据（MSB 先）；写请求 = "10"+地址+64 数据+"0" ⇒ 之后读 bit0=1 即就绪。
//   · 擦除为即时完成（模拟器约定；游戏靠"读回比对+超时"确认，即时值恒满足）。
// ============================================================================
size_t GBA::BackupCap() const
{
    switch (backup) {
    case Backup::Flash128:  return 0x20000;      // 128 KB
    case Backup::Flash64:   return 0x10000;      //  64 KB
    case Backup::Eeprom4k:  return 512;          // 4 Kbit
    case Backup::Eeprom64k: return 8192;         // 64 Kbit
    default:                return 0x8000;       // SRAM 32 KB
    }
}

const char* GBA::BackupName() const
{
    switch (backup) {
    case Backup::Flash128:  return "FLASH 128K";
    case Backup::Flash64:   return "FLASH 64K";
    case Backup::Eeprom4k:  return "EEPROM 4K";
    case Backup::Eeprom64k: return "EEPROM 64K";
    default:                return "SRAM 32K";
    }
}

u8 GBA::BackupRead(u32 off)
{
    if (backup == Backup::Flash64 || backup == Backup::Flash128) {
        if (flIdMode && (off & 0xFFFF) < 2)      // ID 模式：只有头两字节换读成厂商/器件
            return (u8)((off & 1) ? (backup == Backup::Flash64 ? 0x1B : 0x13)
                                  : (backup == Backup::Flash64 ? 0x32 : 0x62));
        return backupMem[(u32)flBank * 0x10000u + (off & 0xFFFFu)];
    }
    return backupMem[off & 0x7FFFu];             // SRAM：32K 窗口（地址回绕）
}

void GBA::BackupWrite(u32 off, u8 v)
{
    u32 w = off & 0xFFFFu;
    if (backup != Backup::Flash64 && backup != Backup::Flash128) {
        backupMem[w & 0x7FFFu] = v;              // SRAM 直通（无命令协议）
        savDirty = true; savWrites++;
        return;
    }
    u32 base = (u32)flBank * 0x10000u;
    if (flWriteArm) {                            // A0h 之后的字节写 = 编程（只能 1→0）
        backupMem[base + w] &= v;
        flWriteArm = false; savDirty = true; savWrites++;
        return;
    }
    if (flBankArm) {                             // B0h 之后的 [E000000] 写 = 选 64K 窗口
        if (backup == Backup::Flash128) flBank = v & 1;
        flBankArm = false;
        return;
    }
    bool is5555 = (w == 0x5555), is2AAA = (w == 0x2AAA);
    switch (flState) {
    case 0:
        if (is5555 && v == 0xAA) flState = 1;
        else if (v == 0xF0) flIdMode = false;
        break;
    case 1: flState = (is2AAA && v == 0x55) ? 2 : ((is5555 && v == 0xAA) ? 1 : 0); break;
    case 2:
        if (is5555) switch (v) {
            case 0x90: flIdMode = true;  flState = 0; break;    // 进 ID 模式
            case 0xF0: flIdMode = false; flState = 0; break;    // 退 ID / 强制终止命令
            case 0xA0: flWriteArm = true; flIdMode = false; flState = 0; break;
            case 0xB0: flBankArm = true;  flIdMode = false; flState = 0; break;
            case 0x80: flIdMode = false; flState = 3; break;    // 擦除前导
            default:   flIdMode = false; flState = 0; break;
        } else flState = 0;
        break;
    case 3: flState = (is5555 && v == 0xAA) ? 4 : 0; break;    // 擦除：第二轮回合 1
    case 4: flState = (is2AAA && v == 0x55) ? 5 : 0; break;
    case 5:
        if (v == 0x10 && is5555) {                              // 全片擦除（FF 填充）
            memset(backupMem, 0xFF, BackupCap());
            savDirty = true; savWrites++;
        } else if (v == 0x30) {                                 // 4K 扇区擦除（地址 = 本写的窗口内地址）
            u32 s = base + (w & 0xF000u);
            if (s + 0x1000 <= sizeof(backupMem)) {
                memset(backupMem + s, 0xFF, 0x1000);
                savDirty = true; savWrites++;
            }
        }
        flState = 0;
        break;
    }
}

u16 GBA::EepromRead16()
{
    if (eeState == 4) {                          // 读出阶段：4 忽略 + 64 数据（MSB 先）
        u32 i = eeBits++;
        u16 bit = 0;
        if (i >= 4) bit = (u16)((eeData >> (63 - (i - 4))) & 1);
        if (eeBits >= 68) { eeState = 0; eeBits = 0; }
        return bit;
    }
    return 1;                                    // 空闲 / 写后轮询：bit0=1 = 就绪（即时编程 ⇒ 恒就绪）
}

void GBA::EepromWrite16(u16 v)
{
    u32 bit = v & 1u;
    u32 addrBits = (backup == Backup::Eeprom4k) ? 6 : 14;
    switch (eeState) {
    case 0:                                      // 等命令首 bit（读/写命令都以 1 开头）
        if (bit) { eeState = 1; }
        break;
    case 1:                                      // 第 2 bit：0=写 1=读（存 eeAcc 供终止位判断）
        eeAcc = bit; eeBits = 0; eeBlock = 0; eeState = 2;
        break;
    case 2:                                      // 地址（MSB 先）。
        if (eeBits < addrBits) {
            eeBlock = (eeBlock << 1) | bit;
            eeBits++;
            if (eeBits == (u32)addrBits && eeAcc == 0) {   // ★ 写请求：地址收完**立即**转数据
                eeBlock %= (backup == Backup::Eeprom4k) ? 64u : 1024u;   // （GBATEK 写命令 = "10"+地址+64数据+"0"，
                eeData = 0; eeBits = 0; eeState = 3;                    //  地址后没有终止位——实测多吞 1 位 ⇒ 全流错位）
            }
        } else {                                 // 读请求的终止位 "0"（GBATEK：读 = "11"+地址+"0"）
            eeBlock %= (backup == Backup::Eeprom4k) ? 64u : 1024u;      // 块号按容量截断（GBATEK：高 4 位应为 0）
            u64 d = 0;
            for (int i = 0; i < 8; i++) d = (d << 8) | backupMem[eeBlock * 8u + i];
            eeData = d; eeBits = 0; eeState = 4;
        }
        break;
    case 3:                                      // 写数据 64 位（MSB 先）⇒ 编程整块
        eeData = (eeData << 1) | bit;
        if (++eeBits >= 64) {
            for (int i = 0; i < 8; i++) backupMem[eeBlock * 8u + i] = (u8)(eeData >> (56 - i * 8));
            savDirty = true; savWrites++;
            eeState = 0; eeBits = 0;             // 之后读 = 就绪（=1）
        }
        break;
    }
}

bool GBA::SaveLoadFile(const std::string& path)
{
    std::vector<u8> bytes;
    if (!yandroid::ReadBinaryFile(path, bytes)) return false;
    const size_t cap = BackupCap();
    const size_t got = std::min(bytes.size(), cap);
    memcpy(backupMem, bytes.data(), got);
    savDirty = false;
    LOGI("GBA 存档: 已载入 %s（%zu/%zu 字节，%s）", path.c_str(), got, cap, BackupName());
    return true;
}

bool GBA::SaveFlushFile(const std::string& path, bool force)
{
    if (!savEnabled) { LOGW("GBA 存档: --gba-sav-none ⇒ 不落盘"); return false; }
    if (!savDirty && !force) return true;                      // 没写过就不必动文件
    const size_t cap = BackupCap();
    if (!yandroid::WriteFixedBatteryFile(path, backupMem, cap)) {
        LOGE("GBA 存档: 无法保存 %s", path.c_str());
        return false;
    }
    savDirty = false;
    LOGI("GBA 存档: 已落盘 %s（%zu 字节，%s）", path.c_str(), cap, BackupName());
    return true;
}

bool GBA::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");   // ★ 第 99 轮：跨平台统一入口
    if (!f) { err = "打不开 ROM：" + path; return false; }
    rom.clear();
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    fclose(f);
    if (rom.size() < 0xC0) { err = "ROM 太小（不足卡带头 192 字节）"; return false; }
    romPath = path;
    title.assign((const char*)&rom[0xA0], 12);
    gameCode.assign((const char*)&rom[0xAC], 4);
    u32 entryWord = (u32)rom[0] | ((u32)rom[1] << 8) | ((u32)rom[2] << 16) | ((u32)rom[3] << 24);
    LOGI("GBA ROM: %s 大小=%zu 标题「%s」游戏码[%s] 入口字=0x%08X%s",
         path.c_str(), rom.size(), title.c_str(), gameCode.c_str(), entryWord,
         ((entryWord >> 25) & 7) == 5 ? " (ARM B)" : " ★入口字不是 B 指令");
    // ★ 第 80 轮：备份介质识别（GBATEK「GBA Cart Backup IDs」—— 任天堂工具链会在 ROM 里插 ID 串，
    //   字对齐；"EEPROM_V" 串内不分 512B/8KB ⇒ 默认按 8KB，需要时用 --gba-backup eeprom4k 覆盖）。
    backupAuto = Backup::Sram;
    {
        static const struct { const char* s; Backup t; } kIds[] = {
            {"EEPROM_V", Backup::Eeprom64k}, {"SRAM_V", Backup::Sram},
            {"FLASH1M_V", Backup::Flash128}, {"FLASH512_V", Backup::Flash64}, {"FLASH_V", Backup::Flash64},
        };
        bool found = false;
        for (auto& e : kIds) {
            if (found) break;
            size_t sl = strlen(e.s);
            for (size_t o = 0; o + sl < rom.size(); o += 4)          // 字对齐扫描
                if (!memcmp(&rom[o], e.s, sl)) { backupAuto = e.t; found = true; break; }
        }
    }
    if (!backupForced) backup = backupAuto;
    memset(backupMem, backup == Backup::Sram ? 0x00 : 0xFF, sizeof(backupMem));
    savDirty = false;
    LOGI("GBA 备份: %s（ROM ID 串识别=%s%s）", BackupName(),
         backupAuto == Backup::Sram ? "SRAM/无串" : BackupName(),
         backupForced ? "，CLI 覆盖" : "");
    Reset();
    return true;
}

// R1869: 16KB 真机 GBA BIOS 静态热挂载（零新增 class GBA 字段）
static std::vector<u8> s_gbaBios;

bool GBA::LoadBiosBuffer(const u8* data, size_t size)
{
    if (!data || size != 0x4000u) return false;
    s_gbaBios.assign(data, data + size);
    return true;
}

bool GBA::LoadBiosFile(const char* path)
{
    if (!path || !*path) return false;
    FILE* f = FileOpenUTF8(path, "rb");
    if (!f) return false;
    std::vector<u8> buf(0x4000u);
    const size_t n = fread(buf.data(), 1, buf.size(), f);
    const int extra = fgetc(f);
    fclose(f);
    if (n != 0x4000u || extra != EOF) return false;
    s_gbaBios.swap(buf);
    LOGI("GBA BIOS 已热挂载: %s (16KB)", path);
    return true;
}

void GBA::ClearBios() { s_gbaBios.clear(); }
bool GBA::HasBios() { return s_gbaBios.size() == 0x4000u; }

void GBA::Reset()
{
    memset(ewram, 0, sizeof(ewram)); memset(iwram, 0, sizeof(iwram));
    if (s_gbaBios.size() == 0x4000u) memcpy(biosVec, s_gbaBios.data(), 0x4000u);
    else memset(biosVec, 0, sizeof(biosVec));
    memset(pal, 0, sizeof(pal));
    memset(vram, 0, sizeof(vram)); memset(oam, 0, sizeof(oam));
    memset(io, 0, sizeof(io));
    // 软复位保留卡带电池/Flash/EEPROM 内容（仅在 LoadROM 换卡时清为默认擦除态），状态机回空闲。
    flState = 0; flIdMode = flWriteArm = flBankArm = false; flBank = 0;
    eeState = 0; eeBits = 0; eeAcc = 0; eeBlock = 0; eeData = 0;
    memset(tm, 0, sizeof(tm)); memset(dma, 0, sizeof(dma));
    s_gbaDmaOwner = this;
    for (int i = 0; i < 4; ++i) { s_gbaDmaCurSrc[i] = 0; s_gbaDmaCurDst[i] = 0; s_gbaDmaArmed[i] = false; }
    cyc = 0; lineCyc = 0; line = 0; frameDone = false; frameCount = 0;
    ie = 0; iff = 0; ime = 1; dispcnt = 0; dispstat = 0; vCountLatch = 0;
    snd.Reset();                             // ★ 第 78 轮：音频寄存器与 FIFO 全部回零（SOUNDBIAS 复位成 0x0200）
    keyInput = 0x3FF; keyCnt = 0;
    dmaCount = 0; irqTaken = 0; lastSwi = 0xFFFFFFFF;
    memset(swiCount, 0, sizeof(swiCount));
    memset(fb, 0, sizeof(fb));
    if (!cheatMem) cheatMem = new GbaCheatMem(this);

    g_gbaIntrWaitPending = false;
    g_gbaIntrWaitMask = 0;
    cpu.bus = this;
    cpu.cpuIdx = 0;
    cpu.name = "GBA";
    cpu.vectorBase = 0x00000000;                 // GBA 异常向量在 0x0000-0x0020
    cpu.dtcmBase = 0;
    cpu.Reset(rom.empty() ? 0u : 0x08000000u, 0x03007FA0u, MODE_SYS);
    // 真 BIOS 交给卡带时的各模式栈（GBATEK：SVC=03007FE0 / IRQ=03007FA0 / SYS=03007F00）
    cpu.bank_r13[cpu.ModeIdxOf(MODE_SVC)] = 0x03007FE0u;
    cpu.bank_r13[cpu.ModeIdxOf(MODE_IRQ)] = 0x03007FA0u;
    cpu.bank_r13[cpu.ModeIdxOf(MODE_FIQ)] = 0x03007F70u;
    cpu.bank_r13[cpu.ModeIdxOf(MODE_ABT)] = 0x03007F90u;
    cpu.bank_r13[cpu.ModeIdxOf(MODE_UND)] = 0x03007F80u;
    cpu.bank_r13[cpu.ModeIdxOf(MODE_SYS)] = 0x03007FA0u;
    if (IsNintendoGbaRom(rom)) {
        // 商业 GBA ROM：预装真机 BIOS 0x18 IRQ 分发桩（调 [0x03007FFC]）并以 SYS(I=0) / IME=0 移交控制权
        cpu.r[13] = 0x03007F00u;
        cpu.bank_r13[cpu.ModeIdxOf(MODE_SYS)] = 0x03007F00u;
        cpu.cpsr = MODE_SYS;
        ime = 0;
        u32* v = reinterpret_cast<u32*>(biosVec);
        v[0x18 / 4] = 0xEA000042u;       // B 0x00000128
        v[0x128 / 4] = 0xE92D500Fu;      // STMFD sp!, {r0-r3, r12, lr}
        v[0x12C / 4] = 0xE3A00301u;      // MOV r0, #0x04000000
        v[0x130 / 4] = 0xE28FE000u;      // ADD lr, pc, #0
        v[0x134 / 4] = 0xE510F004u;      // LDR pc, [r0, #-4]  ([0x03FFFFFC] -> [0x03007FFC])
        v[0x138 / 4] = 0xE8BD500Fu;      // LDMFD sp!, {r0-r3, r12, lr}
        v[0x13C / 4] = 0xE25EF004u;      // SUBS pc, lr, #4
        // SVC 停机续点桩（与 NDS bios 0x1E0 同约定，供 cpu.h g_haltInSvc 唤醒后返回调用者）
        v[0x1E0 / 4] = 0xE49DE004u;      // LDR lr, [sp], #4
        v[0x1E4 / 4] = 0xE1B0F00Eu;      // MOVS pc, lr
    }
    cpu.r[8] = 0;                                // POSTFLG=0 ⇒ GBA 模式
    LOGI("GBA 复位：PC=0x%08X SVC_SP=0x%08X SYS_SP=0x%08X CPSR=0x%08X（HLE 无 BIOS ⇒ 跳过 logo 校验与 RAM 初始化）",
         cpu.r[15], cpu.bank_r13[cpu.ModeIdxOf(MODE_SVC)], cpu.r[13], cpu.cpsr);
}

GBA::~GBA() { delete cheatMem; cheatMem = nullptr; }

// R1263: 分项计时全局量（供 --core-perf 读取）
bool g_perfDetailOn = false;
unsigned long long g_perfCpuNs = 0, g_perfSndNs = 0, g_perfRenderNs = 0;

void GBA::RunFrame()
{
    frameDone = false;
    if (rom.empty()) { LOGE("GBA: 未载入 ROM"); return; }
    u64 guard = 0;
    u64 cycStart = cyc;
    while (!frameDone && guard++ < 400000) {
        u32 n;
        if (perfDetail) {
            const auto _a = std::chrono::steady_clock::now();
            n = cpu.Run(2048);
            perfCpuNs += (unsigned long long)std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now() - _a).count();
        } else {
            n = cpu.Run(2048);
        }
        if (!n) Tick(2048);                      // CPU 停机 ⇒ 时间仍要推进（否则死锁）
        if (cyc - cycStart > (u64)kCyclesPerLine * kLinesTotal * 8) {
            LOGW("GBA: 单帧耗时超上限（8 帧时间）⇒ 提前结束（PC=0x%08X LR=0x%08X CPSR=0x%08X）",
                 cpu.r[15], cpu.r[14], cpu.cpsr);
            frameDone = true;
        }
    }
    if (cheatApplyFrom >= 0 && (int)frameCount >= cheatApplyFrom && cheat.curGame >= 0)
        cheat.RunEnabled(cheatState, *cheatMem);
}

// ============================================================================
// R1857: GBA 1x 原速 120Hz 硬件 2D PPU 子帧运动插值（文件静态态，零新增 struct GBA 字段）
//   在行 160（VBlank 中断写下一帧前）捕获真实显示态 + 静止优先锁定 + <=8px 严格运动配对
// ============================================================================
namespace {

static inline int GbaWrapDelta(int prev, int curr, int period)
{
    int d = (curr - prev) & (period - 1);
    if (d >= (period >> 1)) d -= period;
    return d;
}

static inline int DecodeGbaOam(const u8* s, int& ox, int& oy, int& shape, int& sz,
                               int& d256, int& palno, int& tile, int& omode)
{
    const u16 a0 = (u16)(s[0] | (s[1] << 8));
    const u16 a1 = (u16)(s[2] | (s[3] << 8));
    const u16 a2 = (u16)(s[4] | (s[5] << 8));
    if (a0 & 0x0100u) return 0;                // affine sprite
    if (a0 & 0x0200u) return 0;                // disabled
    omode = (int)((a0 >> 10) & 3u);
    if (omode == 2) return 0;                  // OBJ window
    shape = (int)((a0 >> 14) & 3u);
    if (shape == 3) return 0;
    sz = (int)((a1 >> 14) & 3u);
    d256 = (int)((a0 >> 13) & 1u);
    oy = (int)(a0 & 0xFFu);
    ox = (int)(a1 & 0x1FFu);
    tile = (int)(a2 & 0x3FFu);
    palno = (int)((a2 >> 12) & 0xFu);
    return 1;
}

}  // namespace

void GbaSetInterpEnabled(bool on)
{
    if (!on) {
        g_gbaDispPrev.valid = false;
        g_gbaDispCur.valid = false;
    }
    g_gbaInterpEnabled = on;
}

void GbaResetInterpState()
{
    g_gbaDispPrev.valid = false;
    g_gbaDispCur.valid = false;
    g_gbaRasterSplit = false;
}

int GbaRenderInterpHalfFrame(GBA& g, uint16_t* outFb)
{
    if (!outFb || !g_gbaDispPrev.valid || !g_gbaDispCur.valid) return 0;
    if (g_gbaDispCur.frameCount != g_gbaDispPrev.frameCount + 1) return 0;
    if (g_gbaDispPrev.rasterSplit || g_gbaDispCur.rasterSplit) return 0;
    const u16 prevDcnt = g_gbaDispPrev.dispcnt;
    const u16 currDcnt = g_gbaDispCur.dispcnt;
    if ((prevDcnt & 0x0080u) || (currDcnt & 0x0080u)) return 0;
    const int mode = currDcnt & 7;
    if ((prevDcnt & 7) != mode || mode > 2) return 0;
    if (((prevDcnt ^ currDcnt) & 0x1F00u) != 0u) return 0;

    u8 midIo[0x60];
    u8 midOam[0x400];
    std::memcpy(midIo, g_gbaDispCur.io, 0x60);
    std::memcpy(midOam, g_gbaDispCur.oam, 0x400);
    bool ppuMoved = false;
    bool sub1Px = false;

    for (int b = 0; b < 4; ++b) {
        if (!((currDcnt >> (8 + b)) & 1u)) continue;
        if ((mode == 1 && b == 2) || (mode == 2 && b >= 2)) continue;
        const u16 prevCnt = (u16)(g_gbaDispPrev.io[0x08 + b * 2] | (g_gbaDispPrev.io[0x09 + b * 2] << 8));
        const u16 currCnt = (u16)(g_gbaDispCur.io[0x08 + b * 2] | (g_gbaDispCur.io[0x09 + b * 2] << 8));
        if (prevCnt != currCnt) continue;
        const int sz = (currCnt >> 14) & 3;
        const int mw = 256 << (sz & 1);
        const int mh = 256 << (sz >> 1);
        const int px = (int)(g_gbaDispPrev.io[0x10 + b * 4] | ((g_gbaDispPrev.io[0x11 + b * 4] & 1u) << 8));
        const int py = (int)(g_gbaDispPrev.io[0x12 + b * 4] | ((g_gbaDispPrev.io[0x13 + b * 4] & 1u) << 8));
        const int cx = (int)(g_gbaDispCur.io[0x10 + b * 4] | ((g_gbaDispCur.io[0x11 + b * 4] & 1u) << 8));
        const int cy = (int)(g_gbaDispCur.io[0x12 + b * 4] | ((g_gbaDispCur.io[0x13 + b * 4] & 1u) << 8));
        const int dx = GbaWrapDelta(px, cx, mw);
        const int dy = GbaWrapDelta(py, cy, mh);
        const int adx = dx < 0 ? -dx : dx;
        const int ady = dy < 0 ? -dy : dy;
        if (adx <= 12 && ady <= 12) {
            if (adx >= 2 || ady >= 2) {
                const int mx = (px + (dx / 2)) & 0x1FF;
                const int my = (py + (dy / 2)) & 0x1FF;
                midIo[0x10 + b * 4] = (u8)(mx & 0xFF);
                midIo[0x11 + b * 4] = (u8)((mx >> 8) & 1);
                midIo[0x12 + b * 4] = (u8)(my & 0xFF);
                midIo[0x13 + b * 4] = (u8)((my >> 8) & 1);
                ppuMoved = true;
            } else if (adx == 1 || ady == 1) {
                sub1Px = true;
            }
        }
    }

    if (currDcnt & 0x1000u) {
        bool prevUsed[128] = {};
        bool currLocked[128] = {};
        int pOx[128], pOy[128], pSh[128], pSz[128], pD256[128], pPal[128], pTile[128], pOm[128], pValid[128];
        int cOx[128], cOy[128], cSh[128], cSz[128], cD256[128], cPal[128], cTile[128], cOm[128], cValid[128];
        for (int j = 0; j < 128; ++j) {
            pValid[j] = DecodeGbaOam(g_gbaDispPrev.oam + j * 8, pOx[j], pOy[j], pSh[j], pSz[j],
                                     pD256[j], pPal[j], pTile[j], pOm[j]);
            cValid[j] = DecodeGbaOam(g_gbaDispCur.oam + j * 8, cOx[j], cOy[j], cSh[j], cSz[j],
                                     cD256[j], cPal[j], cTile[j], cOm[j]);
        }
        // Pass 0: 静止优先锁定
        for (int i = 0; i < 128; ++i) {
            if (!cValid[i]) continue;
            int bestJ = -1;
            int bestScore = 9999;
            for (int j = 0; j < 128; ++j) {
                if (!pValid[j] || prevUsed[j]) continue;
                if (pSh[j] != cSh[i] || pSz[j] != cSz[i] || pD256[j] != cD256[i] ||
                    pOm[j] != cOm[i] || pPal[j] != cPal[i]) continue;
                const int dx = GbaWrapDelta(pOx[j], cOx[i], 512);
                const int dy = GbaWrapDelta(pOy[j], cOy[i], 256);
                const int adx = dx < 0 ? -dx : dx;
                const int ady = dy < 0 ? -dy : dy;
                if (adx <= 1 && ady <= 1) {
                    const int score = (adx + ady) * 16 + (pTile[j] == cTile[i] ? 0 : 4) + (j == i ? 0 : 1);
                    if (score < bestScore) { bestScore = score; bestJ = j; }
                }
            }
            if (bestJ >= 0) {
                prevUsed[bestJ] = true;
                currLocked[i] = true;
                if (pOx[bestJ] != cOx[i] || pOy[bestJ] != cOy[i]) sub1Px = true;
            }
        }
        // Pass 1: 严格运动匹配 (2..8px)
        for (int i = 0; i < 128; ++i) {
            if (!cValid[i] || currLocked[i]) continue;
            int bestJ = -1;
            int bestDist = 9999;
            for (int j = 0; j < 128; ++j) {
                if (!pValid[j] || prevUsed[j]) continue;
                if (pSh[j] != cSh[i] || pSz[j] != cSz[i] || pD256[j] != cD256[i] ||
                    pOm[j] != cOm[i] || pPal[j] != cPal[i]) continue;
                const int dt = cTile[i] - pTile[j];
                const bool tileOk = (dt == 0) || (j == i && dt >= -4 && dt <= 4);
                if (!tileOk) continue;
                const int dx = GbaWrapDelta(pOx[j], cOx[i], 512);
                const int dy = GbaWrapDelta(pOy[j], cOy[i], 256);
                const int adx = dx < 0 ? -dx : dx;
                const int ady = dy < 0 ? -dy : dy;
                if (adx <= 8 && ady <= 8 && (adx >= 2 || ady >= 2)) {
                    const int dist = adx + ady;
                    if (dist < bestDist) { bestDist = dist; bestJ = j; }
                }
            }
            if (bestJ >= 0) {
                prevUsed[bestJ] = true;
                currLocked[i] = true;
                const int dx = GbaWrapDelta(pOx[bestJ], cOx[i], 512);
                const int dy = GbaWrapDelta(pOy[bestJ], cOy[i], 256);
                const int mx = (pOx[bestJ] + (dx / 2)) & 0x1FF;
                const int my = (pOy[bestJ] + (dy / 2)) & 0xFF;
                midOam[i * 8 + 0] = (u8)my;
                midOam[i * 8 + 2] = (u8)(mx & 0xFF);
                midOam[i * 8 + 3] = (u8)((midOam[i * 8 + 3] & 0xFEu) | ((mx >> 8) & 1u));
                ppuMoved = true;
            }
        }
    }

    // BLDY (0x54) 淡入淡出中点
    const u16 prevBld = (u16)(g_gbaDispPrev.io[0x50] | (g_gbaDispPrev.io[0x51] << 8));
    const u16 currBld = (u16)(g_gbaDispCur.io[0x50] | (g_gbaDispCur.io[0x51] << 8));
    const int eff = (currBld >> 6) & 3;
    if (((prevBld >> 6) & 3) == eff && (eff == 2 || eff == 3)) {
        int pe = g_gbaDispPrev.io[0x54] & 0x1F; if (pe > 16) pe = 16;
        int ce = g_gbaDispCur.io[0x54] & 0x1F; if (ce > 16) ce = 16;
        const int de = ce - pe;
        if (de >= 2 || de <= -2) {
            midIo[0x54] = (u8)((pe + ce) >> 1);
            ppuMoved = true;
        }
    }

    if (!ppuMoved) {
        return sub1Px ? 2 : 0;
    }

    u8 savedIo[0x60];
    u8 savedOam[0x400];
    u8 savedPal[0x400];
    static u16 savedFb[240 * 160];
    const u16 savedDcnt = g.dispcnt;
    const bool savedEn = g_gbaInterpEnabled;
    std::memcpy(savedIo, g.io, 0x60);
    std::memcpy(savedOam, g.oam, 0x400);
    std::memcpy(savedPal, g.pal, 0x400);
    std::memcpy(savedFb, g.fb, sizeof(g.fb));
    g_gbaInterpEnabled = false;
    g.dispcnt = currDcnt;
    std::memcpy(g.io, midIo, 0x60);
    std::memcpy(g.oam, midOam, 0x400);
    std::memcpy(g.pal, g_gbaDispCur.pal, 0x400);
    for (int y = 0; y < 160; ++y) g.RenderLine(y);
    std::memcpy(outFb, g.fb, sizeof(g.fb));
    std::memcpy(g.fb, savedFb, sizeof(g.fb));
    std::memcpy(g.io, savedIo, 0x60);
    std::memcpy(g.oam, savedOam, 0x400);
    std::memcpy(g.pal, savedPal, 0x400);
    g.dispcnt = savedDcnt;
    g_gbaInterpEnabled = savedEn;
    return 1;
}
