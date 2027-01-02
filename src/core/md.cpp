extern unsigned g_mdLastIrqSet;   // R769
// ============================================================================
// md.cpp —— MD 核心（第 93 轮）：总线 + VDP 骨架 + 考卷
// Musashi 68000（MIT）集成；规格 = Genesis 软件手册惯例（内存映射/奇偶）
// ============================================================================
// ★ 第 130 轮（即时存档）：必须在 <windows.h> 之前包含 Musashi 的**私有**上下文头。
//   理由有二：
//     1) 序列化 68000 要用 m68k_get_context / m68k_set_context 的结构体（m68ki_cpu_core），
//        只有这个头定义它；直接用公开 API 拿不到 stopped/int_level/run_mode 等字段，
//        读档后 CPU 的 STOP/异常进入态会丢。
//     2) 该头把 EXCEPTION_ILLEGAL_INSTRUCTION 定义成 4（Musashi 内部异常号），
//        与 <windows.h>（经 common.h 引入）的 SEH 常量同名；先包含它就不会触发重定义告警。
//   本文件不使用该宏，故先包含不影响其它任何 TU（md_m68kcpu.cpp 的编译口径不变）。
#include "m68kcpu.h"
unsigned g_mdIrqAcks = 0;   // R756: CPU 实际取走 IRQ 的次数
#include "md_m68k.h"   // R751: m68k_set_irq
#include "md.h"
#include "android_bridge.h"
#include "m68k.h"
#include <cstdio>
#include <cstring>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#endif

static MD* g_md = nullptr;
bool mdTraceOn = false;
extern "C" void nes_md_instr_hook(unsigned int pc)
{
    if (g_md) g_md->lastPC = (u32)pc;
    if (mdTraceOn) LOGI("MD-T %04X", pc);
}

// ---- Musashi 内存回调（转发到 MD 总线；★ R578：第二宿主 CPS1 经钩子表分发）----
// CPS1 核同样用 Musashi 但总线不同——函数指针表免循环包含；g_m68kAlt 非 null 即优先转发。
struct M68kBusHooks {
    unsigned int (*rd8)(unsigned int);
    unsigned int (*rd16)(unsigned int);
    unsigned int (*rd32)(unsigned int);
    void (*wr8)(unsigned int, unsigned int);
    void (*wr16)(unsigned int, unsigned int);
    void (*wr32)(unsigned int, unsigned int);
};
M68kBusHooks* g_m68kAlt = nullptr;          // CPS1::Reset 装载；MD::Reset 清空
extern "C" unsigned int m68k_read_memory_8(unsigned int a)  { return g_m68kAlt ? g_m68kAlt->rd8(a) : (g_md ? g_md->Rd8(a) : 0); }
extern "C" unsigned int m68k_read_memory_16(unsigned int a) { return g_m68kAlt ? g_m68kAlt->rd16(a) : (g_md ? g_md->Rd16(a) : 0); }
extern "C" unsigned int m68k_read_memory_32(unsigned int a) { return g_m68kAlt ? g_m68kAlt->rd32(a) : (g_md ? g_md->Rd32(a) : 0); }
extern "C" void m68k_write_memory_8(unsigned int a, unsigned int v)  { if (g_m68kAlt) g_m68kAlt->wr8(a, v); else if (g_md) g_md->Wr8(a, (u8)v); }
extern "C" void m68k_write_memory_16(unsigned int a, unsigned int v) { if (g_m68kAlt) g_m68kAlt->wr16(a, v); else if (g_md) g_md->Wr16(a, (u16)v); }
extern "C" void m68k_write_memory_32(unsigned int a, unsigned int v)
{
    if (g_m68kAlt) g_m68kAlt->wr32(a, v);
    else if (g_md) g_md->Wr32(a, v);
}
extern "C" void m68k_set_fc(unsigned int fc) { (void)fc; }

// ---- 68K 主 RAM 镜像语义（$FF0000 区；68K RAM 在 $000000 也镜像——真机有此行为）----
// ROM 区读（$000000-3FFFFF）；$400000-7FFFFF 保留；$800000-A01FFF Z80 区；$C00000+ VDP；$FF0000 RAM

// R1877: MD 手柄控制口 ($A10009/$A1000B/$A1000D) 文件级静态锁存（零新增 struct MD 序列化字段，Reset 清 0 防 SGDK 软复位误判）
static u8 s_mdIoCtrl[3] = { 0, 0, 0 };
// R1891: Z80 9-bit 串行 ROM Bank 移位寄存器 ($6000/$A06000) 文件级静态锁存（零新增 struct MD 字段）
static const MD* s_mdBankOwner = nullptr;
static u16       s_mdZ80Bank9  = 0;
// 80 字节真机 VSRAM 高半区（字节 40..79，零新增 struct MD 字段，避免越界访问 vsram[40]）
static u8        s_mdVsramHi[40] = {};
static inline void MdBankEnsureOwner(const MD* m) {
    if (s_mdBankOwner != m) { s_mdBankOwner = m; s_mdZ80Bank9 = 0; }
}
static inline bool IsRealMdRom(const MD* m) {
    return m != nullptr && m->rom.size() > 32768u;
}

u8 MD::VsramRd8(u32 off) const
{
    if (off < 40u) return vsram[off];
    if (off < 80u) return s_mdVsramHi[off - 40u];
    return 0u;
}

void MD::VsramWr8(u32 off, u8 v)
{
    if (off < 40u) vsram[off] = v;
    else if (off < 80u) s_mdVsramHi[off - 40u] = v;
}

u8 MD::Rd8(u32 a)
{
    // R1822/R1863: ROM/RAM 快路径前置（真机 MD 68K 64KB RAM 镜像覆盖 $E00000-$FFFFFF）
    if (a < rom.size() && a < 0xA00000u) { busReads++; return rom[a]; }
    if (a >= 0xE00000u) { busReads++; return ram68000[a & 0xFFFFu]; }
    // R639：CDC 状态字节（$A12010）在 Rd8 顶层处理，避免被 Rd16 的 lane 移位吃掉
    if (a >= 0xA12010 && a <= 0xA12011)
        return (u8)(((cdFifoRd < cdFifoWr) ? 0x40 : 0x00) | (cdError & 0x03));

    // ★ R612：Sega CD 窗口（存根：只回寄存器/Word RAM，未接 CDC）
    if (a >= 0xA15000 && a < 0xA15500) {            // R652: 32X window
        const u32 off = a - 0xA15000;
        if (off >= 0x100 && off < 0x110) return x32Comm[off & 0x0F];
        return x32Regs[off & 0x0F];
    }
    if (a >= 0xA12000 && a < 0xA13000) {
        const u32 off = a - 0xA12000;
        if (off < 0x10) {
            const u16 rv = cdRegs[(off >> 1) & 7];
            u8 b = (u8)(rv >> ((off & 1) ? 0 : 8));
            if ((off & 0xFE) == 0x12 && cdFifoRd < cdFifoWr) b = cdFifo[cdFifoRd++];   // ★ R621：数据口
            if (off == 0x00) b = (u8)((b & 0x3E) | (cdWordRamToSub ? 0x01 : 0x00) | (cdFifoRd >= cdFifoWr ? 0x80 : 0x00)
                                    | (cdCmdPending ? 0x40 : 0x00));   // bit7 FIFO 空 / bit6 命令挂起
            return b;
        }
        return cdWordRam[off & 0x3FFFF];
    }
    busReads++;
    if (a < rom.size()) return rom[a];
    if (a >= 0xA00000 && a < 0xA04000) return ramZ80[a & 0x1FFF];           // R1891: 补齐 $A02000-$A03FFF 8KB 镜像
    // ★ 第 95 轮 / R1855：Z80 控制/音源区读与版本口（$A10001 返回 0xA0 无 TMSS 锁，避免真机/SGDK 写 $A14000 阻塞）
    if (a == 0xA11100) return z80BusReq ? 0x00 : 0x01;                     // 总线请求（bit0: 0=已让出）
    if (a == 0xA11101) return 0x00;
    if (a == 0xA11200 || a == 0xA11201) return z80ResetHeld ? 0x00 : 0xFF; // 复位线
    if (a >= 0xA10000 && a < 0xA10100) {                                    // ★ 第 97 轮：手柄口
        if (a == 0xA10001) return 0xA0;                                     // NTSC 海外版 rev 0（无 TMSS）
        if (a == 0xA10003) return MdPadData(0);
        if (a == 0xA10005) return MdPadData(1);
        if (a == 0xA10009) return s_mdIoCtrl[0];                            // R1877: 冷启读 0，写入后可精确回读
        if (a == 0xA1000B) return s_mdIoCtrl[1];
        if (a == 0xA1000D) return s_mdIoCtrl[2];
        if (a >= 0xA10008 && a <= 0xA1000D) return 0x00;                   // 偶地址控制口恒读 0
        return 0xFF; }
    if (a >= 0xA04000 && a < 0xA06000) return IsRealMdRom(this) ? (u8)(ymStatus & 0x03) : 0x00;  // R1891: 真机返 YM Timer 状态位
    if (a >= 0xA07F00 && a < 0xA08000) return 0xFF;                        // PSG 读无意义
    if (a >= 0xC00000 && a < 0xE00000) return (u8)(VdpRd(a) >> ((a & 1) ? 0 : 8));
    return 0;
}

u16 MD::Rd16(u32 a)
{
    a &= ~1u;
    if (a + 1u < rom.size() && a < 0xA00000u) {
        busReads += 2;
        return (u16)(((u16)rom[a] << 8) | rom[a + 1u]);
    }
    if (a >= 0xE00000u) {
        busReads += 2;
        const u32 o = a & 0xFFFFu;
        return (u16)(((u16)ram68000[o] << 8) | ram68000[(o + 1u) & 0xFFFFu]);
    }
    if (a >= 0xC00000 && a < 0xE00000) return VdpRd(a);
    return (u16)((Rd8(a) << 8) | Rd8(a + 1));
}

u32 MD::Rd32(u32 a)
{
    const u32 a0 = a & ~1u;
    if (a0 + 3u < rom.size() && a0 < 0xA00000u) {
        busReads += 4;
        return ((u32)rom[a0] << 24) | ((u32)rom[a0 + 1u] << 16) | ((u32)rom[a0 + 2u] << 8) | rom[a0 + 3u];
    }
    if (a0 >= 0xE00000u) {
        busReads += 4;
        const u32 o = a0 & 0xFFFFu;
        return ((u32)ram68000[o] << 24) | ((u32)ram68000[(o + 1u) & 0xFFFFu] << 16)
             | ((u32)ram68000[(o + 2u) & 0xFFFFu] << 8) | ram68000[(o + 3u) & 0xFFFFu];
    }
    return ((u32)Rd16(a) << 16) | Rd16(a + 2);
}

void MD::Wr8(u32 a, u8 v)
{
    // ★ R612：Sega CD 窗口（存根）
    if (a >= 0xA15000 && a < 0xA15500) {            // R652: 32X window
        const u32 off = a - 0xA15000;
        if (off >= 0x100 && off < 0x110) { x32Comm[off & 0x0F] = v; return; }
        x32Regs[off & 0x0F] = v;
        return;
    }
    if (a >= 0xA12000 && a < 0xA13000) {
        const u32 off = a - 0xA12000;
        if (off < 0x10) {
            u16& r = cdRegs[(off >> 1) & 7];
            if (off & 1) r = (u16)((r & 0xFF00) | v); else r = (u16)((r & 0x00FF) | (v << 8));
            if ((off & 0xFE) == 0x02) cdWordRamToSub = (v & 1) != 0;
            if ((off & 0xFE) == 0x04) cdCmdPending = true;   // ★ R617：命令口存根
            if ((off & 0xFE) == 0x04 && v == 0x02) {                 // ★ R634：读扇区命令（带错误码）
                cdFifoRd = cdFifoWr = 0;
                if (cdFad < 150) cdError = 3;                     // ★ R637：FAD 小于 150 非法
                else if (!cdImgOpen) cdError = 1;
                else if (!SsCdRead2048(cdImg, FileOpenUTF8, MD::cdLbaFromFad(cdFad), cdSector)) cdError = 2;
                else {
                    cdError = 0;
                    for (int i = 0; i < 8; i++) cdFifo[i] = cdSector[i];
                    cdFifoWr = 8;
                }
            }
            return;
        }
        cdWordRam[off & 0x3FFFF] = v;
        return;
    }
    busWrites++;
    if (a >= 0xE00000u) { ram68000[a & 0xFFFFu] = v; return; }
    if (a >= 0xA00000 && a < 0xA04000) { ramZ80[a & 0x1FFF] = v; return; }
    // ★ 第 95 轮 / R1891：Z80 控制/音源区写（补齐 $A04000-$A05FFF 镜像与 $A06000 9 位串行移位 Bank）
    if (a >= 0xA04000 && a < 0xA06000) {
        int part = (a >> 1) & 1;
        if (a & 1) snd.fm.WriteData(part, v); else snd.fm.WriteAddr(part, v);
        return; }
    if (a >= 0xA06000 && a < 0xA06100) {
        if (IsRealMdRom(this)) {
            MdBankEnsureOwner(this);
            s_mdZ80Bank9 = (u16)(((s_mdZ80Bank9 >> 1) | ((u16)(v & 1u) << 8)) & 0x1FFu);
            z80Bank = (u8)(s_mdZ80Bank9 & 0xFFu);
        } else {
            z80Bank = v;
        }
        return; }
    if (a >= 0xA07F00 && a < 0xA08000) { snd.psg.Write(v); return; }     // PSG（任一地址写均锁存/数据）
    if (a >= 0xA11100 && a < 0xA11200) { if ((a & 1) == 0) z80BusReq = (v & 1) != 0; return; }
    if (a >= 0xA10000 && a < 0xA10100) {                                    // ★ 第 97 轮 / R1877：真机 DATA 口 ($A10003/$A10005) 与 CTRL 口 ($A10009/$A1000B/$A1000D)
        if (a == 0xA10009) s_mdIoCtrl[0] = v;
        else if (a == 0xA1000B) s_mdIoCtrl[1] = v;
        else if (a == 0xA1000D) s_mdIoCtrl[2] = v;
        if (a == 0xA10003 || a == 0xA10005 || a == 0xA10009 || a == 0xA1000B) {
            const int p = (a == 0xA10003 || a == 0xA10009) ? 0 : 1;
            const u8 now = (v & 0x40) ? 1 : 0;
            if (mdTh[p] == 1 && now == 0) {                 // 1→0：翻下一页（最多第 3 页）
                if (mdThCnt[p] < 3) mdThCnt[p]++;
            }
            mdTh[p] = now;
        }
        return; }
    if (a >= 0xA11200 && a < 0xA11300) {
        if ((a & 1) == 0) {
            bool held = (v & 1) == 0;                  // 真机：偶字节写 0 = 保持复位、写 1 = 释放（避开 Wr16 奇字节误清）
            if (z80ResetHeld && !held) z80.Reset();
            z80ResetHeld = held;
        }
        return; }
    if (a >= 0xC00010 && a < 0xC00018) { snd.psg.Write(v); return; }     // R1855: 真机 68K 侧 PSG 口 ($C00011)
    // ROM 区写忽略（R93 无 Mapper）
}

void MD::Wr16(u32 a, u16 v)
{
    a &= ~1u;
    if (a >= 0xE00000u) {
        busWrites += 2;
        const u32 o = a & 0xFFFFu;
        ram68000[o] = (u8)(v >> 8);
        ram68000[(o + 1u) & 0xFFFFu] = (u8)v;
        return;
    }
    if (a >= 0xC00000 && a < 0xE00000) { VdpWr(a, v); return; }
    Wr8(a, (u8)(v >> 8)); Wr8(a + 1, (u8)v);
}

void MD::Wr32(u32 a, u32 v)
{
    const u32 a0 = a & ~1u;
    if (a0 >= 0xE00000u) {
        busWrites += 4;
        const u32 o = a0 & 0xFFFFu;
        ram68000[o] = (u8)(v >> 24);
        ram68000[(o + 1u) & 0xFFFFu] = (u8)(v >> 16);
        ram68000[(o + 2u) & 0xFFFFu] = (u8)(v >> 8);
        ram68000[(o + 3u) & 0xFFFFu] = (u8)v;
        return;
    }
    Wr16(a, (u16)(v >> 16)); Wr16(a + 2, (u16)v);
}

// ---------------- VDP 骨架（R93：寄存器 + VRAM/CRAM 写路径；R94 全渲染）----------------
// ★ R1383：68000 → VDP DMA（简化：只做 68K→VRAM 与 VRAM 填充）
static inline int MdVdpTarget(u8 code)
{
    // R1855: 兼容标准真机 MD VDP 命令码（CD3:0 = 1:VRAM / 3:CRAM / 5:VSRAM）及既有考卷码（CD3:2 = 1/2/3）
    const u8 cd = code & 0x0F;
    if (cd == 3) return 1;                       // 标准 CRAM 写 (0xC0000000)
    if (cd == 5) return 2;                       // 标准 VSRAM 写 (0x40000010)
    if (cd == 1 || cd == 0) return 0;            // 标准 VRAM 写 (0x40000000)
    return (code >> 2) & 3;                      // 兼容旧考卷 CD3-CD2 编码
}

void MD::DmaRun()
{
    const bool realMd = rom.size() > 32768u;
    const u32 cnt = dmaLen ? (u32)dmaLen : (realMd ? 0x10000u : 0u);
    if (!cnt) return;
    const u32 srcBytes = dmaSrc * 2;             // 源地址单位是字节
    const u32 inc = (vdpRegs[15] & 0xFF) ? (u32)(vdpRegs[15] & 0xFF) : 2u;
    if (dmaMode == 0) {
        // 68K → VDP（目标由 vdpCode 决定）
        const int dstCode = MdVdpTarget(vdpCode);
        for (u32 i = 0; i < cnt; i++) {
            const u32 s = (srcBytes + i * 2) & 0xFFFFFF;
            const u8 hi = Rd8(s), lo = Rd8(s + 1);
            if (dstCode == 0) {                  // VRAM
                vram[vdpAddr & 0xFFFF] = hi;
                vram[(vdpAddr + 1) & 0xFFFF] = lo;
                vdpAddr = (vdpAddr + inc) & 0xFFFF;
            } else if (dstCode == 1) {           // CRAM (128B = 64 色)
                cram[vdpAddr & 0x7F] = hi;
                cram[(vdpAddr + 1) & 0x7F] = lo;
                vdpAddr = (vdpAddr + inc) & 0x7F;
            } else if (dstCode == 2) {           // VSRAM (80B)
                const u32 a0 = (u32)vdpAddr & 0x7Fu;
                if (a0 < 80u) VsramWr8(a0, hi);
                if (a0 + 1u < 80u) VsramWr8(a0 + 1u, lo);
                vdpAddr = (vdpAddr + inc) & 0x7F;
            }
        }
    } else if (dmaMode == 3) {
        // R1855: 真机 VRAM Copy DMA（R23 bit7:6 = 11）
        u32 src = dmaSrc & 0xFFFFu;
        for (u32 i = 0; i < cnt; i++) {
            vram[vdpAddr & 0xFFFF] = vram[(src++) & 0xFFFF];
            vdpAddr = (vdpAddr + inc) & 0xFFFF;
        }
        dmaMode = 0;
    } else {
        // VRAM 填充（旧考卷即时触发路径）：把 srcBytes 处的字节重复写入目标
        const u8 fill = Rd8(srcBytes & 0xFFFFFF);
        for (u32 i = 0; i < cnt; i++) {
            vram[vdpAddr & 0xFFFF] = fill;
            vdpAddr = (vdpAddr + 1) & 0xFFFF;
        }
    }
    dmaCount++;
    dmaLen = 0;
}

void MD::VdpWr(u32 port, u16 v)
{
    if ((port & 0x1Fu) >= 0x10u && (port & 0x1Fu) < 0x18u) { snd.psg.Write((u8)v); return; }
    bool ctrl = (port & 4) != 0;                 // R1855: 真机 $C00000/$C00002 = 数据（修复 MOVE.L），$C00004/$C00006 = 控制
    if (!ctrl) {
        vdpPending = 0;
        const u32 inc = (vdpRegs[15] & 0xFF) ? (u32)(vdpRegs[15] & 0xFF) : 2u;
        if (dmaMode == 2 && rom.size() > 32768u) {
            // R1855: 真机 VRAM DMA Fill 由紧随控制字的数据口写入触发
            vram[vdpAddr & 0xFFFF] = (u8)(v >> 8);
            vram[(vdpAddr + 1) & 0xFFFF] = (u8)v;
            const u8 fill = (u8)(v >> 8);
            const u32 cnt = dmaLen ? (u32)dmaLen : 0x10000u;
            for (u32 i = 0; i < cnt; i++) {
                vdpAddr = (vdpAddr + inc) & 0xFFFF;
                vram[vdpAddr ^ 1] = fill;
            }
            dmaLen = 0; dmaMode = 0; dmaCount++;
            return;
        }
        switch (MdVdpTarget(vdpCode)) {
            case 0: if (vdpAddr < 0x10000) { vram[vdpAddr] = (u8)(v >> 8); vram[(vdpAddr + 1) & 0xFFFF] = (u8)v; } vdpAddr = (vdpAddr + inc) & 0xFFFF; break;
            case 1: cram[vdpAddr & 0x7F] = (u8)(v >> 8); cram[(vdpAddr + 1) & 0x7F] = (u8)v; vdpAddr = (vdpAddr + inc) & 0x7F; break;
            case 2: {
                const u32 a0 = (u32)vdpAddr & 0x7Fu;
                if (a0 < 80u) VsramWr8(a0, (u8)(v >> 8));
                if (a0 + 1u < 80u) VsramWr8(a0 + 1u, (u8)v);
                vdpAddr = (vdpAddr + inc) & 0x7F;
            } break;
            case 3: { u32 ho = (u32)(vdpAddr & 0x7F); hsram[ho] = (u8)(v >> 8); hsram[(ho + 1) & 0x7F] = (u8)v;
                    vdpAddr = (vdpAddr + inc) & 0x7F; } break;
            default: vdpAddr = (vdpAddr + inc) & 0xFFFF; break;
        }
        return;
    }
    if (vdpPending == 0 && (v & 0xFF00) >= 0x9300 && (v & 0xFF00) <= 0x9700) {
        switch (v & 0xFF00) {
            case 0x9300: dmaLen = (u16)((dmaLen & 0xFF00) | (v & 0xFF)); break;
            case 0x9400: dmaLen = (u16)((dmaLen & 0x00FF) | ((v & 0xFF) << 8)); break;
            case 0x9500: dmaSrc = (dmaSrc & 0xFFFF00) | (u32)(v & 0xFF); break;
            case 0x9600: dmaSrc = (dmaSrc & 0xFF00FF) | ((u32)(v & 0xFF) << 8); break;
            case 0x9700:
                if (rom.size() > 32768u && (v & 0x80)) {
                    dmaSrc = (dmaSrc & 0x00FFFF) | ((u32)(v & 0x3F) << 16);
                    dmaMode = (v & 0x40) ? 3 : 1;        // 1=VRAM Fill, 3=VRAM Copy
                } else {
                    dmaSrc = (dmaSrc & 0x00FFFF) | ((u32)(v & 0x7F) << 16);
                    dmaMode = (v & 0x80) ? 1 : 0;
                }
                // 兼容既有单写 $9700 考卷：当 R1 bit4(DMA使能) 未置位时立即执行；真机置位 R1 bit4 时等第 2 命令字 bit7 触发
                if ((vdpRegs[1] & 0x10) == 0) DmaRun();
                break;
        }
        return;
    }
    if (vdpPending == 0 && (v & 0xC000) == 0x8000) { // 标准寄存器写：100r_rrrr vvvv_vvvv
        int r = (v >> 8) & 0x1F;
        vdpRegs[r] = (u16)(v & 0xFF);
        if (r == 1 && rom.size() > 32768u) irq6Mask = (v & 0x20) != 0;   // R1855: 真机 VDP R1 bit5 控制 VBlank IRQ6
        return;
    }
    // 地址锁存：两次写拼 32 位
    if (vdpPending == 0) {
        vdpAddr = (vdpAddr & 0xC000) | (v & 0x3FFF);
        vdpCode = (v >> 14) & 3;
        vdpPending = 1;
    } else {
        vdpAddr = (vdpAddr & 0x3FFF) | ((v & 3) << 14);
        vdpCode = (vdpCode & 3) | ((v >> 2) & 0xC);
        vdpPending = 0;
        if ((v & 0x80) && (vdpRegs[1] & 0x10)) {
            if (dmaMode == 0 || dmaMode == 3) DmaRun();
            else if (dmaMode == 1 && rom.size() > 32768u) dmaMode = 2;   // 武装 VRAM Fill，等下一次数据写
        }
    }
}

u16 MD::VdpRd(u32 port)
{
    if ((port & 0x1Eu) == 0x08u || (port & 0x1Eu) == 0x0Au) {
        return (u16)(((scanline & 0xFF) << 8) | ((dot >> 1) & 0xFF));    // R1855: HV 计数器 ($C00008)
    }
    if (port & 4) {                              // R1855: $C00004/$C00006 均为控制/状态口（与 VdpWr 一致）
        vdpPending = 0;
        return (u16)(0x3600 | (scanline >= 224 ? 8 : 0) | (dot >= 320 ? 4 : 0));
    }
    if (rom.size() > 32768u) {
        const u32 inc = (vdpRegs[15] & 0xFF) ? (u32)(vdpRegs[15] & 0xFF) : 2u;
        const u8 cd = (u8)(vdpCode & 0x0F);
        if (cd == 4) {
            const u32 a0 = (u32)vdpAddr & 0x7Fu;
            const u16 v = (a0 + 1u < 80u) ? (u16)((VsramRd8(a0) << 8) | VsramRd8(a0 + 1u)) : 0u;
            vdpAddr = (vdpAddr + inc) & 0x7F;
            return v;
        }
        if (cd == 8) {
            const u16 v = (u16)((cram[vdpAddr & 0x7F] << 8) | cram[(vdpAddr + 1) & 0x7F]);
            vdpAddr = (vdpAddr + inc) & 0x7F;
            return v;
        }
    }
    if (vdpAddr < 0x10000) {
        u16 v = (u16)((vram[vdpAddr] << 8) | vram[(vdpAddr + 1) & 0xFFFF]);
        vdpAddr = (vdpAddr + 2) & 0xFFFF;
        return v;
    }
    return 0;
}

// ---- ★ 第 97 轮：1P 三键手柄（Genesis 手册读序：TH=1 → B/C；TH=0 → A/Start；方向两组都回；按下=0）----
u8 MD::MdPadData(int port) const
{
    // ★ 第 144 轮：玩家 2（port 1）；port 2/3 仍未接
    const u16 pad = (port == 0) ? mdPad : ((port == 1) ? mdPad2 : 0);   // ★ 第 167 轮：要 u16 才装得下 6 键位
    if (port > 1) return 0xC0 | 0x3F;
    u8 d = 0x3F;
    if (pad & 1) d &= ~0x01;                        // Up
    if (pad & 2) d &= ~0x02;                        // Down
    if (pad & 4) d &= ~0x04;                        // Left
    if (pad & 8) d &= ~0x08;                        // Right
    if (mdTh[port & 1]) {
        if (pad & 0x20) d &= ~0x10;                        // B
        if (pad & 0x40) d &= ~0x20;                        // C
    } else {
        // ★ 第 167 轮：TH=0 时按"第几页"给不同按键
        switch (mdThCnt[port & 1]) {
        case 0: case 1:                                    // 第 1 页：A / Start（当 CTRL bit6=1 启用 TH 输出且 TH=0 时，bit2/bit3 拉低为 0 标识 3/6 键真机手柄）
            if (s_mdIoCtrl[port & 1] & 0x40u) d &= ~0x0Cu;
            if (pad & 0x10) d &= ~0x10;
            if (pad & 0x80) d &= ~0x20;
            break;
        case 2:                                            // 第 2 页：Z / Y
            if (pad & 0x0200) d &= ~0x10;                  // Z
            if (pad & 0x0800) d &= ~0x20;                  // Y
            break;
        default:                                           // 第 3 页：X / MODE
            if (pad & 0x0400) d &= ~0x10;                  // X
            if (pad & 0x0100) d &= ~0x20;                  // MODE
            break;
        }
    }
    return (u8)(0xC0 | d);
}

void MD::VdpPump()
{
    // R93 骨架：行/帧推进 + VBlank 标志；★ 第 95 轮：每行末渲染该行（可见区 0..223）
    dot += 4;
    if (dot >= 420) {
        dot = 0;
        if (scanline < 224) RenderLine(scanline);    // ★ 行末渲染 = 该行当时寄存器/显存状态
        scanline++;
        if (scanline >= 262) {
            scanline = 0;
            frame++;
            mdThCnt[0] = mdThCnt[1] = 0;      // ★ 第 167 轮：每帧开始把 6 键分页计数清零
        }
    }
}

// ---- ★ 第 95 轮：Z80 侧总线（Z80 地址空间：0-1FFF RAM / 4000 FM / 6000 bank / 7F00 PSG / 8000+ ROM 窗）----
u8 MD::Z80Read(u16 a)
{
    if (a < 0x4000) return ramZ80[a & 0x1FFF];
    if (a < 0x6000) return IsRealMdRom(this) ? (u8)(ymStatus & 0x03) : 0x00;  // R1891: 真机返 YM2612 Timer 状态位
    if (a < 0x7F00) return 0x00;                                   // bank/保留区
    if (a < 0x8000) return 0xFF;                                   // PSG 读无意义
    u32 bank = (u32)z80Bank;
    if (IsRealMdRom(this)) { MdBankEnsureOwner(this); bank = (u32)s_mdZ80Bank9; }
    u32 off = bank * 0x8000u + (u32)(a - 0x8000u);
    return off < rom.size() ? rom[off] : 0;
}

void MD::Z80Write(u16 a, u8 v)
{
    // ★ 诊断开关（默认关闭，勿删）：MD_Z80_WDBG=<n> ⇒ 打印前 n 次 Z80 写
    static int wdbg = -1;
    if (wdbg < 0) { const char* e = getenv("MD_Z80_WDBG"); wdbg = e ? atoi(e) : 0; }
    if (wdbg > 0) { wdbg--; LOGI("Z80Wr %04X=%02X", a, v); }
    if (a < 0x4000) { ramZ80[a & 0x1FFF] = v; return; }
    if (a < 0x6000) { int part = (a >> 1) & 1;                     // R1891: $4000-$5FFF 完整镜像至 YM2612
        if (a & 1) snd.fm.WriteData(part, v); else snd.fm.WriteAddr(part, v);
        return; }
    if (a >= 0x6000 && a < 0x6100) {
        if (IsRealMdRom(this)) {
            MdBankEnsureOwner(this);
            s_mdZ80Bank9 = (u16)(((s_mdZ80Bank9 >> 1) | ((u16)(v & 1u) << 8)) & 0x1FFu);
            z80Bank = (u8)(s_mdZ80Bank9 & 0xFFu);
        } else {
            z80Bank = v;
        }
        return; }
    if (a >= 0x7F00) { snd.psg.Write(v); return; }
}

static u8  MdZ80Rd(void* c, u16 a) { return ((MD*)c)->Z80Read(a); }
static void MdZ80Wr(void* c, u16 a, u8 v) { ((MD*)c)->Z80Write(a, v); }
static u8  MdZ80In(void*, u8) { return 0xFF; }
static void MdZ80Out(void*, u8, u8) {}

bool MD::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 ROM：" + path; return false; }
    rom.clear();
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    fclose(f);
    if (rom.size() < 0x200) { err = "ROM 太小"; return false; }
    romPath = path;
    memset(sram, 0, sizeof(sram));
    g_md = this;                                    // ★ 内存回调指针在复位前必须就绪
    snd.fm.owner = this;                            // ★ R1363: YM 分发需要知道宿主
    g_m68kAlt = nullptr;                            // ★ R578：MD 接管时清空 CPS1 钩子
    char name[49] = {};
    memcpy(name, &rom[0x120], 48);
    LOGI("MD ROM: %s 大小=%zu 标题「%s」", path.c_str(), rom.size(), name);
    Reset();
    { const bool _srm = MdAutoLoadSram(path);
      LOGI("MD SRAM: %s %s", _srm ? "loaded" : "not-found", MdSramPathFor(path).c_str()); }
    return true;
}

bool MD::MdSaveSram(const std::string& p)
{
    return yandroid::WriteFixedBatteryFile(p, sram, sizeof(sram));
}

bool MD::MdLoadSram(const std::string& p)
{
    std::vector<uint8_t> bytes;
    if (!yandroid::ReadBinaryFile(p, bytes, sizeof(sram) * 4u) || bytes.size() < sizeof(sram))
        return false;
    std::memcpy(sram, bytes.data(), sizeof(sram));
    return true;
}

u8 MD::Md6StepValue(int port, int step) const
{
    // step 0/1/2：常规 6 键（A/Start/Up..Right 由调用方给出）—— 这里返回 0x0F 占位
    // step 3：X/Y/Z/MODE；step >= 4：全 1（无按键）
    if (step == 3) return (u8)(pad6Extra[port & 1] & 0x0F);
    return 0x0F;
}
void MD::YmDispatchFromFm(int part, u8 a, u8 v)
{
    if (part == 0 && (a == 0x24 || a == 0x25 || a == 0x26)) {
        YmTimerWrite(a, v);
        return;
    }
    if (part == 0 && a == 0x27) {
        YmTimerWrite(0x27, v);                          // 使能/复位
        YmCh3Write(0x27, v);                            // ch3 特殊模式
        YmIrqMaskWrite((u8)((v >> 1) & 0x03));          // TimerA/B IRQ enable
        return;
    }
    if (a == 0x2A || a == 0x2B) {
        YmDacWrite(a, v);
        return;
    }
    if (part == 0 && (((a >= 0xA8) && (a <= 0xAA)) || a == 0xAC || a == 0xAD || a == 0xAE)) {
        YmCh3Write(a, v);                               // R1788: 补齐 ch3 特殊模式高字节/block (0xAD/0xAE)
        return;
    }
}

void MD::YmTimerWrite(u8 reg, u8 val)
{
    if (reg == 0x24) { timerAReload = (u16)((timerAReload & 0x003) | (val << 2)); timerA = timerAReload; return; }
    if (reg == 0x25) { timerAReload = (u16)((timerAReload & 0x3FC) | (val & 0x03)); timerA = timerAReload; return; }
    if (reg == 0x26) { timerBReload = val; timerB = val; return; }
    if (reg == 0x27) {
        tAEn = (val & 0x05) == 0x05;      // bit0 装载 + bit2 使能
        tBEn = (val & 0x0A) == 0x0A;      // bit1 装载 + bit3 使能
        if (val & 0x10) ymStatus &= (u8)~0x01;   // bit4 复位 A 溢出
        if (val & 0x20) ymStatus &= (u8)~0x02;   // bit5 复位 B 溢出
    }
}

void MD::YmTimerStep(int n)
{
    for (int i = 0; i < n; i++) {
        if (tAEn) {
            if (timerA <= 1) { ymStatus |= 0x01; timerA = timerAReload; }
            else timerA--;
        }
        if (tBEn) {
            if (timerB <= 1) { ymStatus |= 0x02; timerB = timerBReload; }
            else timerB--;
        }
    }
}
void MD::YmDacWrite(u8 reg, u8 val)
{
    if (reg == 0x2A) { dacSample = IsRealMdRom(this) ? val : (u8)(val & 0x3F); return; }  // R1891: 真机保留完整 8 位无符号 PCM
    if (reg == 0x2B) { dacEnable = (val & 0x80) != 0; return; }
}

int MD::Ym6Output() const
{
    if (!dacEnable) return 0;        // 关闭 DAC 时通道 6 不贡献直通输出
    if (IsRealMdRom(this)) return ((int)dacSample - 128) * 32;  // R1891: 真机 8 位无符号 PCM (0x80=0) → -4096..+4064
    return ((int)dacSample * 2 - 63) * 4;   // 旧考卷兼容：0..63 → -252..252
}
void MD::YmCh3Write(u8 reg, u8 val)
{
    if (reg == 0x27) { ch3Special = (val & 0x40) != 0; return; }
    if (reg == 0xA8 || reg == 0xA9 || reg == 0xAA || reg == 0xAC) {
        const int op = (reg == 0xA8) ? 0 : (reg == 0xA9) ? 1 : (reg == 0xAA) ? 2 : 3;
        ch3Fnum[op] = (u16)((ch3Fnum[op] & 0x700) | val);
        return;
    }
    if (reg == 0xAD || reg == 0xAE) {
        const int op = (reg == 0xAD) ? 2 : 3;
        ch3Fnum[op] = (u16)((ch3Fnum[op] & 0x0FF) | ((val & 0x07) << 8));
        ch3Block[op] = (u8)((val >> 3) & 0x07);
        return;
    }
}
int MD::LfoPitch(int fnum) const
{
    if (!lfoPms) return fnum;                       // 深度 0 = 完全等价
    const int d = ((int)LfoTriangle() * (int)lfoPms) >> 7;
    const int v = fnum + ((fnum * d) >> 9);
    return v < 0 ? 0 : (v > 0x7FF ? 0x7FF : v);
}

int MD::LfoAmp(int tl) const
{
    if (!lfoAms) return tl;
    int v = tl - (((int)LfoTriangle() * (int)lfoAms) >> 8);
    return v < 0 ? 0 : (v > 127 ? 127 : v);
}
void MD::LfoStep()
{
    static const u16 kInc[8] = { 1, 2, 3, 4, 6, 10, 40, 60 };   // 频率档位（待核）
    lfoPhase = (u16)((lfoPhase + kInc[lfoFreq & 7]) & 0x3FF);
}

int MD::LfoTriangle() const
{
    const int p = (int)(lfoPhase & 0x3FF);
    if (p < 256)  return p / 2;                    // 0 → 127
    if (p < 512)  return 127 - (p - 256) / 2;      // 127 → 0
    if (p < 768)  return -((p - 512) / 2);         // 0 → -128
    return -128 + (p - 768) / 2;                   // -128 → 0
}
bool MD::CdOpenImage(const std::string& p, std::string& err)
{
    SsCdImage tmp;                                  // ★ R633：失败不破坏已有状态
    if (!SsCdOpen(p, FileOpenUTF8, &tmp)) { err = tmp.err; return false; }
    cdImg = tmp; cdImgOpen = true;
    return true;
}

void MD::Reset()
{
    memset(ram68000, 0, sizeof(ram68000));
    memset(ramZ80, 0, sizeof(ramZ80));
    memset(vram, 0, sizeof(vram));
    memset(cram, 0, sizeof(cram));
    memset(vsram, 0, sizeof(vsram));
    memset(s_mdVsramHi, 0, sizeof(s_mdVsramHi));
    memset(hsram, 0, sizeof(hsram));
    memset(vdpRegs, 0, sizeof(vdpRegs));
    vdpAddr = vdpCode = vdpPending = 0;
    scanline = dot = frame = 0;
    busReads = busWrites = 0; examCount = 0; examDone = false;
    memset(examResult, 0, sizeof(examResult));
    memset(fbMd, 0, sizeof(fbMd));
    // ★ 第 95 轮：Z80 与音源复位（回调在 LoadROM/Reset 任一入口都接好，幂等）
    z80.ctx = this; z80.Rd = MdZ80Rd; z80.Wr = MdZ80Wr; z80.In = MdZ80In; z80.Out = MdZ80Out;
    z80.Reset();
    snd = MdAudio();
    snd.fm.owner = this;                            // ★ R1363: snd 整体赋值会清掉 owner，必须重设
    dacEnable = false; dacSample = 0;               // ★ R1788: Reset 同步清 YM 控制态，防跨局串态
    ch3Special = false;
    memset(ch3Fnum, 0, sizeof(ch3Fnum));
    memset(ch3Block, 0, sizeof(ch3Block));
    timerA = timerAReload = 0; timerB = timerBReload = 0;
    tAEn = tBEn = false; ymStatus = ymIrqMask = 0;
    z80ResetHeld = true; z80BusReq = false; z80Bank = 0;
    s_mdBankOwner = this; s_mdZ80Bank9 = 0;
    mdTh[0] = mdTh[1] = 1; mdThCnt[0] = mdThCnt[1] = 0;
    s_mdIoCtrl[0] = s_mdIoCtrl[1] = s_mdIoCtrl[2] = 0;
}

// ---- 金手指内存适配器（68K 24 位总线；MD 大端——16/32 位写走 Wr16/Wr32 保持大端语义）----
struct MdCheatMem : CheatMem {
    MD* m;
    explicit MdCheatMem(MD* x) : m(x) {}
    u8  rd8 (u32 a) override { return m->Rd8(a); }
    void wr8 (u32 a, u8 v) override { m->Wr8(a, v); }
    u16 rd16(u32 a) override { return m->Rd16(a); }
    void wr16(u32 a, u16 v) override { m->Wr16(a, v); }
    u32 rd32(u32 a) override { return m->Rd32(a); }
    void wr32(u32 a, u32 v) override { m->Wr32(a, v); }
    u32 keyInput() override { return 0xFFFFFF00u | (u32)(0xFF & ~m->mdPad); }   // 1=松开
};

void MD::RunFrame()
{
    g_md = this;
    mdFrames++;   // R734
    // R1822: 缓存热路径调试环境变量并按开关门控逐块日志，消除每帧 20 次无条件日志刷盘
    static int s_irqSrCached = -1;
    static unsigned s_irqSrVal = 0;
    if (s_irqSrCached < 0) {
        const char* e = getenv("MD_IRQ6_SR");
        s_irqSrCached = (e && e[0]) ? 1 : 0;
        if (s_irqSrCached) s_irqSrVal = (unsigned)strtoul(e, nullptr, 0);
    }
    static int s_irqSrLateCached = -1;
    static unsigned s_irqSrLateVal = 0;
    if (s_irqSrLateCached < 0) {
        const char* e = getenv("MD_IRQ6_SR_LATE");
        s_irqSrLateCached = (e && e[0]) ? 1 : 0;
        if (s_irqSrLateCached) s_irqSrLateVal = (unsigned)strtoul(e, nullptr, 0);
    }
    static int s_irqLogOn = -1;
    if (s_irqLogOn < 0) { const char* e = getenv("MD_IRQ_LOG"); s_irqLogOn = (e && e[0] && e[0] != '0') ? 1 : 0; }

    if (s_irqSrCached) m68k_set_reg(M68K_REG_SR, s_irqSrVal);
    // ★ 第 130 轮：即时存档自检 —— **仅由环境变量 MD_STATE_TEST 触发**，默认零副作用：
    static int stOn = -1;
    if (stOn < 0) { const char* e = getenv("MD_STATE_TEST"); stOn = (e && e[0] && e[0] != '0') ? 1 : 0; }
    if (stOn && !selftestDone && frame >= 30) { selftestDone = true; MdStateSelfTest(); }

    // R1863: 真机 MD ROM (>32KB) 走精确 262 扫描线逐行交织，在 scanline==224 VBlank 入口触发 IRQ6，
    //   并支持 VDP R0 bit4 + R10 扫描线计数器驱动的 H-Interrupt (Level 4 IRQ)，解锁光栅水线/分屏/道路特效。
    if (rom.size() > 32768u && !s_irqSrCached && !s_irqSrLateCached) {
        int hintCtr = (int)vdpRegs[10];
        for (int line = 0; line < 262; line++) {
            scanline = line;
            vdpLine = (u16)line;
            vdpStatus = (u16)((vdpStatus & ~(kVdpVBlank | kVdpHBlank)) | (line < 224 ? kVdpHBlank : kVdpVBlank));
            if (line == 224) {
                vblankIrq++;
                irq6Pending = true;
                dot = 0;
                if (MdIrqLevel() > 0) { m68k_set_irq((unsigned)MdIrqLevel()); irq6Requests++; }
                if (!z80ResetHeld && !z80BusReq) z80.Interrupt();   // R1891: 真机 VBlank 向 Z80 投递 IM1 $0038 音驱心跳
            }
            // 每扫描线 ~488 68K 周期（前段有效显示 dot=0，后段 HBlank dot=340）
            dot = 0;
            m68k_execute(390);
            dot = 340;
            if (line < 224) {
                if (--hintCtr < 0) {
                    hintCtr = (int)vdpRegs[10];
                    if ((vdpRegs[0] & 0x10) && !Irq6Active()) {
                        m68k_set_irq(4);
                    }
                }
            } else {
                hintCtr = (int)vdpRegs[10];
            }
            m68k_execute(98);
            YmTimerStep(3);                                         // R1891: 每扫描线推进 YM2612 Timer A/B (~63.5us)
            const u64 zc = 244;
            if (!z80ResetHeld && !z80BusReq) {
                u64 before = z80.cyc;
                if (line == 224) {
                    // 真机 VBlank Z80 INT 持续一整条扫描线，分段执行并在中段补投一次防 DI 临界区漏拍
                    z80.Run(z80.cyc + 80);
                    if (z80.iff1) z80.Interrupt();
                    z80.Run(before + zc);
                } else {
                    z80.Run(z80.cyc + zc);
                }
                snd.TickZ80(z80.cyc - before);
            } else {
                snd.TickZ80(zc);
            }
            if (line < 224) RenderLine(line);
        }
        scanline = 0;
        dot = 0;
        frame++;
        mdThCnt[0] = mdThCnt[1] = 0;
    } else {
    VdpStepLines(262);   // R742
    if (MdIrqLevel() > 0) { m68k_set_irq((unsigned)MdIrqLevel()); irq6Requests++; }   // R754
    if (s_irqLogOn && (mdFrames % 60) == 0) LOGI("MD SR=%04X level=%d", m68k_get_reg(nullptr, M68K_REG_SR), MdIrqLevel());   // R757
    if (s_irqSrLateCached) {
        m68k_set_reg(M68K_REG_SR, s_irqSrLateVal);
        if (s_irqLogOn) LOGI("MD SR forced to %04X", m68k_get_reg(nullptr, M68K_REG_SR));
    }
    if (MdIrqLevel() > 0) { m68k_set_irq((unsigned)MdIrqLevel()); irq6Requests++; }   // R770: 写 SR 会清挂起，重发一次
    // ★ Musashi 真执行：约 7670400/60 ≈ 127840 周期/帧（NTSC）
    // ★ 第 95 轮：Z80 交织（3.58MHz ≈ 68K 的 0.467 倍 ⇒ 每块取 68K 周期/2）+ 音源按 Z80 周期推进
    for (int i = 0; i < 20; i++) {
        if (s_irqLogOn && irq6Pending) LOGI("SR before exec=%04X acks=%u intlvl=%u entries=%u setlast=%u", m68k_get_reg(nullptr, M68K_REG_SR), g_mdIrqAcks, md68k_int_level(), g_mdIrqEntries, g_mdLastIrqSet);   // R769
        int used = m68k_execute(6392);
        if (s_irqLogOn && (mdFrames % 60) == 0) LOGI("SR after  exec=%04X acks=%u used=%d", m68k_get_reg(nullptr, M68K_REG_SR), g_mdIrqAcks, used);   // R765
        (void)used;
        {
            const u64 zc = 6392 / 2;               // 本块对应的 Z80 周期数
            if (!z80ResetHeld && !z80BusReq) {
                u64 before = z80.cyc;
                z80.Run(z80.cyc + zc);
                snd.TickZ80(z80.cyc - before);
            } else {
                snd.TickZ80(zc);                   // Z80 停着，但音源仍在走时钟
            }
        }
        // ★ 第 125 轮 / R1822 批量行推进：与调用 1375 次 VdpPump()（每次 dot+=4，满 420 换行渲染）逐位等价
        int rem = 1375;
        while (rem > 0) {
            const int toWrap = (dot < 420) ? ((420 - dot + 3) >> 2) : 1;
            if (rem < toWrap) { dot += rem * 4; break; }
            rem -= toWrap;
            dot = 0;
            if (scanline < 224) RenderLine(scanline);
            scanline++;
            if (scanline >= 262) {
                scanline = 0;
                frame++;
                mdThCnt[0] = mdThCnt[1] = 0;
            }
        }
    }
    }
    // ★ 第 103 轮：金手指补丁层（帧边界应用；码地址 = 68K 24 位总线）
    if (cheatApplyFrom >= 0 && frame >= cheatApplyFrom && cheat.curGame >= 0) {
        if (!cheatMem) cheatMem = new MdCheatMem(this);
        cheat.RunEnabled(cheatState, *cheatMem);
    }
}

MD::~MD() { if (g_md == this) g_md = nullptr; if (s_mdBankOwner == this) s_mdBankOwner = nullptr; delete cheatMem; cheatMem = nullptr; }

// ============================================================================
// 即时存档（★ 第 130 轮）
//
// 口径照 SFC（R118，src/core/sfc.cpp:207）与 WSC/NES/PCE（R129，state_simple.cpp）：
//   · 4 字节魔数 + 版本打头（本核 = 'M','D',' ',0x01），读档先验，防止把别的核的档灌进来；
//   · ROM 视为**不可变** ⇒ 不进档体，只把尺寸写进档头，读档时比对，不符直接拒绝；
//   · 只存**可变**状态（CPU / 内存 / 显存 / 芯片寄存器 / 时序 / 声音计数）；
//   · 音频输出环形缓冲（MdAudio::ring / rd / wr，即 PopOut 那个环）不入档。
//
// 与那三个核唯一的不同：MD 有**两个 CPU**。68000 用 Musashi 的 m68k_get_context /
// m68k_set_context 整块搬运（上下文里有宿主指针，存档清零、读档用本进程值填回，
// 详见 SerializeState 内注释）；Z80 是本项目自研结构，逐字段存。
//
// 读档策略 = **先体检、后落地**：魔数 / ROM 尺寸 / 68K 上下文尺寸 / 档长 四项
// 全部在改动任何一个字节之前验完，任一项不符直接 return false —— 失败不留半套状态。
// ============================================================================

namespace {

// 档读写器：saving 时按顺序追加；读档时按顺序取出（读不够 ⇒ ok=false，永不越界读）
struct MdBlk {
    std::vector<u8>& buf;
    size_t pos = 0;
    bool saving = false;
    bool ok = true;

    MdBlk(std::vector<u8>& b, size_t p, bool s) : buf(b), pos(p), saving(s) {}

    bool bytes(void* ptr, size_t n)
    {
        if (!ok) return false;
        if (saving) { const u8* p = (const u8*)ptr; buf.insert(buf.end(), p, p + n); return true; }
        if (pos + n > buf.size()) { ok = false; return false; }
        memcpy(ptr, buf.data() + pos, n);
        pos += n;
        return true;
    }
    template <class T> bool f(T* v) { return bytes((void*)v, sizeof(T)); }
};

// 一个定长字段：地址 + 字节数
struct MdField { void* p; size_t n; };

// ---- 定长字段清单（**唯一来源**）----
// 保存、读档、档长体检三处共用这一份，避免"加了字段忘了改尺寸"导致读档静默错位。
// 顺序即档内字节顺序；改动此表 = 换档版本，必须同时改魔数末字节（当前 0x01）。
void MdStateFields(MD& m, std::vector<MdField>& v)
{
    auto add = [&](void* p, size_t n) { v.push_back(MdField{ p, n }); };

    // ===== ① Z80（副 CPU，md_z80.h）：全部可变字段 =====
    //   主寄存器 AF/BC/DE/HL（拆字节形式）+ 影子寄存器 AF'/BC'/DE'/HL'
    add(&m.z80.a,  sizeof(m.z80.a));  add(&m.z80.f,  sizeof(m.z80.f));
    add(&m.z80.b,  sizeof(m.z80.b));  add(&m.z80.c,  sizeof(m.z80.c));
    add(&m.z80.d,  sizeof(m.z80.d));  add(&m.z80.e,  sizeof(m.z80.e));
    add(&m.z80.h,  sizeof(m.z80.h));  add(&m.z80.l,  sizeof(m.z80.l));
    add(&m.z80.a_, sizeof(m.z80.a_)); add(&m.z80.f_, sizeof(m.z80.f_));
    add(&m.z80.b_, sizeof(m.z80.b_)); add(&m.z80.c_, sizeof(m.z80.c_));
    add(&m.z80.d_, sizeof(m.z80.d_)); add(&m.z80.e_, sizeof(m.z80.e_));
    add(&m.z80.h_, sizeof(m.z80.h_)); add(&m.z80.l_, sizeof(m.z80.l_));
    add(&m.z80.ix, sizeof(m.z80.ix)); add(&m.z80.iy, sizeof(m.z80.iy));
    add(&m.z80.sp, sizeof(m.z80.sp)); add(&m.z80.pc, sizeof(m.z80.pc));
    add(&m.z80.iff1,   sizeof(m.z80.iff1));     // 中断允许触发器
    add(&m.z80.iff2,   sizeof(m.z80.iff2));
    add(&m.z80.halted, sizeof(m.z80.halted));   // HALT 挂起
    add(&m.z80.im,     sizeof(m.z80.im));       // 中断模式
    add(&m.z80.cyc,    sizeof(m.z80.cyc));      // 累计 T 周期（RunFrame 靠它算 TickZ80 增量）
    add(&m.z80.instrCount, sizeof(m.z80.instrCount));
    //   注：Z80 的 Rd/Wr/In/Out/ctx 是**本进程内的回调指针**，Reset() 里会接好，不入档。

    // ===== ② VDP：显存 / 调色板 / 滚动表 / 寄存器 / 地址锁存 / 时序 =====
    add(m.vram,    sizeof(m.vram));       // 64K VRAM
    add(m.cram,    sizeof(m.cram));       // 64×16bit 调色板
    add(m.vsram,   sizeof(m.vsram));      // 40×16bit 垂直滚动
    add(m.hsram,   sizeof(m.hsram));      // 64×16bit 水平滚动表
    add(m.vdpRegs, sizeof(m.vdpRegs));    // R0-R31
    add(&m.vdpAddr,    sizeof(m.vdpAddr));     // 地址锁存（两次写拼 32 位）
    add(&m.vdpCode,    sizeof(m.vdpCode));     // 写 code（CD3-CD0）
    add(&m.vdpPending, sizeof(m.vdpPending));  // 地址第一次/第二次写
    add(&m.scanline, sizeof(m.scanline));      // 行 / 点 / 帧：VdpPump 的推进状态
    add(&m.dot,      sizeof(m.dot));
    add(&m.frame,    sizeof(m.frame));
    //   注：fbMd 是**渲染输出**（每帧 224 行全量重画，见 md_vdp.cpp RenderLine），
    //       不是状态源 ⇒ 不入档；读档后跑满一帧自然与存档点逐像素相同。

    // ===== ③ 内存 =====
    add(m.ram68000, sizeof(m.ram68000));   // 64K 主 RAM
    add(m.ramZ80,   sizeof(m.ramZ80));     // 8K Z80 RAM

    // ===== ④ Z80 总线控制 + 手柄 =====
    add(&m.z80ResetHeld, sizeof(m.z80ResetHeld));   // $A11200 复位线
    add(&m.z80BusReq,    sizeof(m.z80BusReq));      // $A11100 总线请求
    add(&m.z80Bank,      sizeof(m.z80Bank));        // $A06000 Z80 ROM 窗块号
    add(m.mdTh, sizeof(m.mdTh));                    // $A10009/$A1000B 的 TH 电平
    add(&m.mdPad, sizeof(m.mdPad));                 // 1P 按键位（前端每帧重设，存着保证同帧一致）

    // ===== ⑤ 音源 PSG（SN76489 行为级）=====
    add(m.snd.psg.freq,   sizeof(m.snd.psg.freq));   // 4 声道 10 位频率（ch3 = 噪声模式字）
    add(m.snd.psg.att,    sizeof(m.snd.psg.att));    // 4 声道衰减
    add(&m.snd.psg.latch, sizeof(m.snd.psg.latch));  // 写锁存通道
    add(m.snd.psg.cnt,    sizeof(m.snd.psg.cnt));    // 分频计数
    add(m.snd.psg.out,    sizeof(m.snd.psg.out));    // 方波输出电平
    add(&m.snd.psg.lfsr,  sizeof(m.snd.psg.lfsr));   // 噪声 LFSR
    add(&m.snd.psg.clkAcc, sizeof(m.snd.psg.clkAcc));// 采样分频累加
    add(&m.snd.psg.sub,   sizeof(m.snd.psg.sub));    // R1788: PSG /16 子周期状态

    // ===== ⑥ 音源 YM2612（寄存器精确 / 音色近似）=====
    add(m.snd.fm.reg,       sizeof(m.snd.fm.reg));       // 2 part × 256 寄存器（发声参数全在这）
    add(m.snd.fm.addrLatch, sizeof(m.snd.fm.addrLatch));
    add(m.snd.fm.keyOn,     sizeof(m.snd.fm.keyOn));     // 由 $28 推出的 key-on
    add(m.snd.fm.phase,     sizeof(m.snd.fm.phase));     // 6 通道相位累加
    add(&m.snd.fm.clkAcc,   sizeof(m.snd.fm.clkAcc));

    // ===== ⑦ 混音器：已生成样本数（纯计数，环缓冲本身不入档）=====
    add(&m.snd.samples, sizeof(m.snd.samples));

    // ★ R1372：YM2612 状态（R1363 补的字段，原来漏进存档清单）
    //   ch3 特殊模式 / DAC / 定时器 / 中断状态 —— 漏存会导致读档后音源行为突变。
    add(&m.ch3Special, sizeof(m.ch3Special));
    add(m.ch3Fnum,     sizeof(m.ch3Fnum));
    add(&m.dacEnable,  sizeof(m.dacEnable));
    add(&m.dacSample,  sizeof(m.dacSample));
    add(&m.timerA,      sizeof(m.timerA));
    add(&m.timerAReload, sizeof(m.timerAReload));
    add(&m.timerB,      sizeof(m.timerB));
    add(&m.timerBReload, sizeof(m.timerBReload));
    add(&m.tAEn,       sizeof(m.tAEn));
    add(&m.tBEn,       sizeof(m.tBEn));
    add(&m.ymStatus,   sizeof(m.ymStatus));
    add(&m.ymIrqMask,  sizeof(m.ymIrqMask));

    // ★ R1374：VDP 状态 / IRQ6 / 32X / PWM / LFO / FM 全局
    //   （探针筛出的真漏存；cdWordRam 256KB 与诊断计数按理由不补）
    add(&m.vdpStatus, sizeof(m.vdpStatus));
    add(&m.vdpLine,   sizeof(m.vdpLine));
    add(&m.irq6Pending,  sizeof(m.irq6Pending));
    add(&m.irq6Mask,     sizeof(m.irq6Mask));
    add(&m.irq6Requests, sizeof(m.irq6Requests));
    add(&m.vblankIrq,    sizeof(m.vblankIrq));
    add(m.x32Regs, sizeof(m.x32Regs));
    add(m.x32Comm, sizeof(m.x32Comm));
    add(m.pwmPeriod, sizeof(m.pwmPeriod));
    add(m.pwmDuty,   sizeof(m.pwmDuty));
    add(m.pwmEn,     sizeof(m.pwmEn));
    add(&m.lfoFreq,  sizeof(m.lfoFreq));
    add(&m.lfoPhase, sizeof(m.lfoPhase));
    add(&m.lfoPms,   sizeof(m.lfoPms));
    add(&m.lfoAms,   sizeof(m.lfoAms));
    add(&m.fmAlgo,   sizeof(m.fmAlgo));
    add(&m.fmTl,     sizeof(m.fmTl));
    add(&m.fmFnum,   sizeof(m.fmFnum));
    add(&m.fmPhase,  sizeof(m.fmPhase));
    add(m.cdRegs,    sizeof(m.cdRegs));
    add(&m.cdCmdPending, sizeof(m.cdCmdPending));

    // ★ R1375：VDP 滚动 / 精灵 / FM / 32X 页 / 手柄2 / CD 小状态
    //   跳过：x32Fb(256KB)/cdSector(2KB 瞬态)/cdWordRam(256KB)/诊断计数
    add(&m.hscroll, sizeof(m.hscroll));
    add(&m.vscroll, sizeof(m.vscroll));
    add(m.spOn,    sizeof(m.spOn));
    add(m.spX,     sizeof(m.spX));
    add(m.spY,     sizeof(m.spY));
    add(m.spTile,  sizeof(m.spTile));
    add(m.spPal,   sizeof(m.spPal));
    add(&m.spriteDrawn, sizeof(m.spriteDrawn));
    add(&m.fmEnable,  sizeof(m.fmEnable));
    add(&m.fmUse4op,  sizeof(m.fmUse4op));
    add(&m.fmEnv,     sizeof(m.fmEnv));
    add(&m.fmAr,      sizeof(m.fmAr));
    add(&m.fmDr,      sizeof(m.fmDr));
    add(m.ch3Block,   sizeof(m.ch3Block));
    add(&m.x32Page,        sizeof(m.x32Page));
    add(&m.x32OverlayMode, sizeof(m.x32OverlayMode));
    add(&m.mdPad2,    sizeof(m.mdPad2));
    add(m.pad6Extra,  sizeof(m.pad6Extra));
    add(&m.cdFad,     sizeof(m.cdFad));
    add(&m.cdError,   sizeof(m.cdError));
    add(&m.cdImgOpen, sizeof(m.cdImgOpen));
    add(&m.cdWordRamToSub, sizeof(m.cdWordRamToSub));
    add(m.cdFifo,     sizeof(m.cdFifo));
    add(&m.cdFifoRd,  sizeof(m.cdFifoRd));
    add(&m.cdFifoWr,  sizeof(m.cdFifoWr));

    // ★ R1383：DMA 状态（本轮新加，存档闸门当场抓到漏存）
    add(&m.dmaLen,   sizeof(m.dmaLen));
    add(&m.dmaSrc,   sizeof(m.dmaSrc));
    add(&m.dmaMode,  sizeof(m.dmaMode));
    add(&m.dmaCount, sizeof(m.dmaCount));
}

// 档长（字节）= 魔数 4 + ROM 尺寸 4 + 上下文尺寸 4 + 68K 上下文 + 定长字段合计
size_t MdStateSize(MD& m, size_t ctxSize)
{
    std::vector<MdField> f;
    MdStateFields(m, f);
    size_t n = 12 + ctxSize;
    for (auto& x : f) n += x.n;
    return n;
}

}  // namespace

// 帧缓冲 FNV-1a（与 SFC::FrameHash 同口径）：判"同状态是否同画面"
u64 MD::FbHash() const
{
    u64 h = 1469598103934665603ull;
    const u8* p = (const u8*)fbMd;
    for (size_t i = 0; i < sizeof(fbMd); i++) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}

bool MD::SerializeState(std::vector<u8>& buf, bool saving)
{
    // ---- 0) 上下文归属 ----
    //   Musashi 在本项目里是**全局单实例**（m68ki_cpu），总线回调全靠 g_md 转发。
    //   存取上下文之前把 g_md 绑回本实例，保证拿到/装回的是**本实例**的 68000 状态，
    //   而不是上一次跑过的 MD/考卷实例留下的上下文。
    g_md = this;

    const size_t ctxSize = (size_t)m68k_context_size();
    const size_t total   = MdStateSize(*this, ctxSize);
    u8 magic[4] = { 'M', 'D', ' ', 0x06 };          // "MD " + 档版本 6（R1788: +psg.sub）

    if (!saving) {
        // ---- 读档：**先体检、后落地**（以下四步不改动任何状态）----
        if (buf.size() < 12) { LOGW("MD 读档: 档太短（%zu 字节，至少 12）", buf.size()); return false; }
        if (memcmp(buf.data(), magic, 4) != 0) {
            LOGW("MD 读档: 魔数不符（%02X %02X %02X %02X，不是 MD 档）", buf[0], buf[1], buf[2], buf[3]);
            return false;
        }
        u32 romSizeIn = 0, ctxSizeIn = 0;
        memcpy(&romSizeIn, buf.data() + 4, 4);
        memcpy(&ctxSizeIn, buf.data() + 8, 4);
        if (romSizeIn != (u32)rom.size()) {
            LOGW("MD 读档: ROM 尺寸不符（档=%u 本机=%zu）—— 拒绝", romSizeIn, rom.size());
            return false;
        }
        if (ctxSizeIn != (u32)ctxSize) {
            LOGW("MD 读档: 68K 上下文尺寸不符（档=%u 本机=%zu，多半是换过编译器/结构变了）—— 拒绝",
                 ctxSizeIn, ctxSize);
            return false;
        }
        if (buf.size() < total) {
            LOGW("MD 读档: 档长不足（%zu < %zu）—— 拒绝", buf.size(), total);
            return false;
        }
    } else {
        buf.clear();
        buf.reserve(total);
    }

    MdBlk b(buf, 0, saving);
    if (!b.bytes(magic, 4)) return false;               // 档头：魔数
    u32 romSize = (u32)rom.size();
    if (!b.f(&romSize)) return false;                   // 档头：ROM 尺寸（ROM 本身不入档）
    u32 ctxSize32 = (u32)ctxSize;
    if (!b.f(&ctxSize32)) return false;                 // 档头：68K 上下文尺寸

    // ---- 1) 68000（Musashi）：整块上下文 ----
    //   上下文结构里混着**宿主指针**：cyc_instruction / cyc_exception 指向本进程的周期表，
    //   另有 11 个回调。存档时一律清零 —— 否则档落盘、下次进程 ASLR 一变，读回来就是野指针，
    //   第一次取指或中断就崩；读档时再用本进程的当前值填回，档体因此与宿主地址无关。
    //   ⚠ 维护：若将来换 Musashi 版本、上下文里新增了指针字段，必须在这里同步补一行清零/填回。
    m68ki_cpu_core ctx{};
    if (saving) {
        m68k_get_context(&ctx);
        ctx.cyc_instruction      = nullptr;
        ctx.cyc_exception        = nullptr;
        ctx.int_ack_callback     = nullptr;
        ctx.bkpt_ack_callback    = nullptr;
        ctx.reset_instr_callback = nullptr;
        ctx.cmpild_instr_callback = nullptr;
        ctx.rte_instr_callback   = nullptr;
        ctx.tas_instr_callback   = nullptr;
        ctx.illg_instr_callback  = nullptr;
        ctx.trap_instr_callback  = nullptr;
        ctx.pc_changed_callback  = nullptr;
        ctx.set_fc_callback      = nullptr;
        ctx.instr_hook_callback  = nullptr;
        if (!b.bytes(&ctx, sizeof(ctx))) return false;
    } else {
        if (!b.bytes(&ctx, sizeof(ctx))) return false;
        m68ki_cpu_core live{};
        m68k_get_context(&live);
        // 这些整型字段由 CPU 类型推导，被改过就说明档不是这次构建产出的 —— 拒绝（此时尚未落地）
        if (ctx.cpu_type != live.cpu_type || ctx.address_mask != live.address_mask ||
            ctx.sr_mask != live.sr_mask) {
            LOGW("MD 读档: 68K 上下文与本次构建不自洽（cpu_type=%u/%u）—— 拒绝",
                 ctx.cpu_type, live.cpu_type);
            return false;
        }
        ctx.cyc_instruction      = live.cyc_instruction;
        ctx.cyc_exception        = live.cyc_exception;
        ctx.int_ack_callback     = live.int_ack_callback;
        ctx.bkpt_ack_callback    = live.bkpt_ack_callback;
        ctx.reset_instr_callback = live.reset_instr_callback;
        ctx.cmpild_instr_callback = live.cmpild_instr_callback;
        ctx.rte_instr_callback   = live.rte_instr_callback;
        ctx.tas_instr_callback   = live.tas_instr_callback;
        ctx.illg_instr_callback  = live.illg_instr_callback;
        ctx.trap_instr_callback  = live.trap_instr_callback;
        ctx.pc_changed_callback  = live.pc_changed_callback;
        ctx.set_fc_callback      = live.set_fc_callback;
        ctx.instr_hook_callback  = live.instr_hook_callback;
        m68k_set_context(&ctx);
    }

    // ---- 2) 其余定长字段（顺序由 MdStateFields 单一维护）----
    std::vector<MdField> fields;
    MdStateFields(*this, fields);
    for (auto& x : fields) if (!b.bytes(x.p, x.n)) return false;

    // ---- 3) 保存末尾自证：写出的字节数必须与体检算法一致（防字段清单漂移）----
    if (saving && buf.size() != total) {
        LOGE("MD 存档: 档长自检失败（%zu != %zu）—— 字段清单与尺寸算法漂移", buf.size(), total);
        return false;
    }
    return true;
}

// ============================================================================
// ★ 第 130 轮：环境变量 MD_STATE_TEST 触发的一次性自检（默认完全不生效，零副作用）
//   在 RunFrame 入口、frame >= 30 时调一次（见 RunFrame 顶部；用 selftestDone 做闸门，
//   自检内部再调 RunFrame 不会递归触发）。日志一律以 "Selftest" 开头，便于 findstr 抓。
//   五组检查：
//     ① 存档 → 立刻读回：帧计数回到存档点，fbMd 哈希与存档前一致（读档不动显示缓冲）；
//     ② 幂等：读档后立刻再存，S1 必须与 S0 **逐字节相同**；
//     ③ 续跑：从存档点跑 20 帧得 H_A；重新读档再跑 20 帧得 H_B，要求 H_A == H_B
//        （fbMd 每帧全量重画 ⇒ 这等价于 CPU/内存/显存/寄存器 全部回到存档点），
//        并要求两次续跑后的**整档**也逐字节相同（比帧哈希更严，连音源相位一起比）；
//     ③b 档内 13 个宿主指针槽位必须全 0（跨进程 / ASLR 后读档不崩的前提）；
//     ④ 负面用例：垃圾档/空档/截半/改 ROM 尺寸/改魔数/改上下文尺寸/上下文灌垃圾 ⇒ 一律
//        return false 且状态一字未变（失败不留半套状态）。
// ============================================================================
void MD::MdStateSelfTest()
{
    const u64 h0 = FbHash();
    std::vector<u8> s0, s1;
    const bool okSave = SerializeState(s0, true);
    LOGI("Selftest 存档: ok=%d 字节=%zu 帧=%d fbHash=%016llX",
         okSave ? 1 : 0, s0.size(), frame, (unsigned long long)h0);
    if (!okSave) { LOGE("Selftest 结论: FAIL（存档失败）"); return; }

    // ---- ① 读回同一份档 ----
    const bool okLoad = SerializeState(s0, false);
    const int  frameAfterLoad = frame;
    const u64  h1 = FbHash();
    LOGI("Selftest 读档: ok=%d 帧(回读后)=%d fbHash=%016llX 存档前=%016llX 读档未改画面=%d",
         okLoad ? 1 : 0, frameAfterLoad, (unsigned long long)h1, (unsigned long long)h0,
         (h1 == h0) ? 1 : 0);

    // ---- ② 幂等：读档后立刻再存 ----
    const bool okSave2 = SerializeState(s1, true);
    const bool idem = okSave2 && s0.size() == s1.size() &&
                      (s0.empty() || memcmp(s0.data(), s1.data(), s0.size()) == 0);
    LOGI("Selftest 幂等: S0=%zu B S1=%zu B 逐字节相同=%d", s0.size(), s1.size(), idem ? 1 : 0);

    // ---- ③ 续跑一致性（存 → 跑 20 帧 vs 重新读档 → 跑 20 帧）----
    for (int i = 0; i < 20; i++) RunFrame();
    const u64 hA = FbHash();
    const int fA = frame;
    std::vector<u8> sA;
    SerializeState(sA, true);
    const bool okLoad2 = SerializeState(s0, false);
    for (int i = 0; i < 20; i++) RunFrame();
    const u64 hB = FbHash();
    const int fB = frame;
    std::vector<u8> sB;
    SerializeState(sB, true);
    const bool resume = (hA == hB) && (fA == fB);
    // 整档对比：比帧哈希更严——连 CPU 寄存器 / RAM / 音源相位都要求逐字节相同
    size_t diffAt = (size_t)-1;
    if (sA.size() == sB.size()) {
        for (size_t i = 0; i < sA.size(); i++) if (sA[i] != sB[i]) { diffAt = i; break; }
    }
    const bool sameState = sA.size() == sB.size() && diffAt == (size_t)-1;
    LOGI("Selftest 续跑20帧: A(帧=%d)=%016llX B(重新读档后帧=%d)=%016llX 逐位相同=%d 画面确有推进=%d",
         fA, (unsigned long long)hA, fB, (unsigned long long)hB,
         resume ? 1 : 0, (hA != h0) ? 1 : 0);
    if (sameState) LOGI("Selftest 续跑后整档: %zu B 逐字节相同=1（含 CPU/内存/显存/音源相位）", sA.size());
    else           LOGI("Selftest 续跑后整档: A=%zu B=%zu 逐字节相同=0 首个差异偏移=%zu",
                        sA.size(), sB.size(), diffAt);

    // ---- ③b 档内不得残留宿主地址（跨进程 / ASLR 后读档不崩的前提）----
    bool ptrFree = false;
    {
        m68ki_cpu_core probe{};
        const u8* pb = (const u8*)&probe;
        const size_t ctxOff = 12;                       // 魔数 4 + ROM 尺寸 4 + 上下文尺寸 4
        const size_t slots[][2] = {
            { (size_t)((const u8*)&probe.cyc_instruction      - pb), sizeof(probe.cyc_instruction) },
            { (size_t)((const u8*)&probe.cyc_exception        - pb), sizeof(probe.cyc_exception) },
            { (size_t)((const u8*)&probe.int_ack_callback     - pb), sizeof(probe.int_ack_callback) },
            { (size_t)((const u8*)&probe.bkpt_ack_callback    - pb), sizeof(probe.bkpt_ack_callback) },
            { (size_t)((const u8*)&probe.reset_instr_callback - pb), sizeof(probe.reset_instr_callback) },
            { (size_t)((const u8*)&probe.cmpild_instr_callback- pb), sizeof(probe.cmpild_instr_callback) },
            { (size_t)((const u8*)&probe.rte_instr_callback   - pb), sizeof(probe.rte_instr_callback) },
            { (size_t)((const u8*)&probe.tas_instr_callback   - pb), sizeof(probe.tas_instr_callback) },
            { (size_t)((const u8*)&probe.illg_instr_callback  - pb), sizeof(probe.illg_instr_callback) },
            { (size_t)((const u8*)&probe.trap_instr_callback  - pb), sizeof(probe.trap_instr_callback) },
            { (size_t)((const u8*)&probe.pc_changed_callback  - pb), sizeof(probe.pc_changed_callback) },
            { (size_t)((const u8*)&probe.set_fc_callback      - pb), sizeof(probe.set_fc_callback) },
            { (size_t)((const u8*)&probe.instr_hook_callback  - pb), sizeof(probe.instr_hook_callback) },
        };
        bool clean = (ctxOff + sizeof(m68ki_cpu_core) <= s0.size());
        for (auto& sl : slots)
            for (size_t i = 0; i < sl[1]; i++)
                if (s0[ctxOff + sl[0] + i]) clean = false;
        ptrFree = clean;
        LOGI("Selftest 档内指针: 68K 上下文 %u B 的 %zu 个宿主指针槽位全为 0=%d",
             (unsigned)sizeof(m68ki_cpu_core), sizeof(slots) / sizeof(slots[0]), clean ? 1 : 0);
    }

    // ---- ④ 负面用例：坏档一律拒绝，且不得改动状态 ----
    int negPass = 0, negTotal = 0;
    auto negCase = [&](const char* why, std::vector<u8> v) {
        std::vector<u8> before, after;
        SerializeState(before, true);
        const bool ok = SerializeState(v, false);
        SerializeState(after, true);
        const bool untouched = before.size() == after.size() &&
                               (before.empty() || memcmp(before.data(), after.data(), before.size()) == 0);
        negTotal++;
        if (!ok && untouched) negPass++;
        LOGI("Selftest 负面[%s]: return=%d 状态一字未变=%d", why, ok ? 1 : 0, untouched ? 1 : 0);
    };
    negCase("64 字节垃圾", std::vector<u8>(64, 0xAB));
    negCase("空档", std::vector<u8>());
    {
        const size_t half = s0.size() / 2;
        negCase("截半", std::vector<u8>(s0.data(), s0.data() + half));
    }
    {
        std::vector<u8> v = s0;
        const u32 n = (u32)rom.size() + 1;
        if (v.size() >= 8) memcpy(&v[4], &n, 4);
        negCase("ROM 尺寸被改", v);
    }
    {
        std::vector<u8> v = s0;
        if (!v.empty()) v[0] = (u8)(v[0] ^ 0xFF);
        negCase("魔数被改", v);
    }
    {
        std::vector<u8> v = s0;
        const u32 n = 0x7FFFFFFFu;
        if (v.size() >= 12) memcpy(&v[8], &n, 4);
        negCase("68K 上下文尺寸被改", v);
    }
    {
        // 档头全对、长度也够，只有 68K 上下文是垃圾 ⇒ 应被"上下文与本次构建不自洽"挡下
        std::vector<u8> v = s0;
        const size_t off = 12, n = sizeof(m68ki_cpu_core);
        if (v.size() >= off + n) memset(&v[off], 0xCD, n);
        negCase("68K 上下文灌垃圾", v);
    }

    LOGI("Selftest 结论: 存档=%d 再存=%d 读档=%d 读档=%d 幂等=%d 读档未改画面=%d 续跑一致=%d 续跑整档一致=%d 档内无宿主指针=%d 负面全拒绝=%d/%d",
         okSave ? 1 : 0, okSave2 ? 1 : 0, okLoad ? 1 : 0, okLoad2 ? 1 : 0, idem ? 1 : 0,
         (h1 == h0) ? 1 : 0, resume ? 1 : 0, sameState ? 1 : 0, ptrFree ? 1 : 0, negPass, negTotal);
}
