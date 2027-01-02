// nds.cpp - NDS 系统实现（自研，精简但完整可运行）
#include <algorithm>
#include <chrono>
#include "nds_hd.h"
#include "nds.h"
#include "nds_hw3d.h"
#include <cstdlib>
#include <cstring>
#include <ctime>

// ARM9 ITCM（32KB 独立指令紧耦合内存，映射到 0x00000000..0x01FFFFFF 并每 32KB 镜像；
// 独立于 struct NDS 保持 save-field-probe 零变动）
alignas(4) u8 NDS::itcm9[0x8000] = {};
void NdsResetItcm() { memset(NDS::itcm9, 0, sizeof(NDS::itcm9)); }

// ============================ 基础读写 ============================
static inline u32 LoadN(const u8* base, u32 off, int size)
{
    switch (size) {
        case 1: return base[off];
        case 2: return *(const u16*)(base + (off & ~1u));
        default: return *(const u32*)(base + (off & ~3u));
    }
}
static inline void StoreN(u8* base, u32 off, u32 v, int size)
{
    switch (size) {
        case 1: base[off] = (u8)v; break;
        case 2: *(u16*)(base + (off & ~1u)) = (u16)v; break;
        default: *(u32*)(base + (off & ~3u)) = v; break;
    }
}

// ============================ 内存总线 ============================
u32 NDS::ReadMem(int cpu, u32 a, int size)
{
    // ★ 第 40 轮诊断：cpu==9 ⇒ **物理 VRAM 直访**（不看映射，a 即物理偏移 0..0xA3FFF）。
    //   用途：`--dumpmem 9 0x0 0xA4000 f.bin` 可完整转储 656KB 物理 VRAM。
    //   起因：修正 VRAM 映射后 VRAM 终值哈希逐次波动，而 CPU 可见窗口（A/B/C/D/E）逐字节
    //   相同 ⇒ 差异只可能落在 **已不可达的 bank F/G/H/I 物理区间**，必须直访物理层才能定位。
    //   （cpu==10 ⇒ 物理 OAM 直访，同理用于排查 OAM 哈希的非确定性来源。）
    if (__builtin_expect(cpu >= 9, 0)) {
        if (cpu == 9)  return (a < sizeof(vram)) ? vram[a] : 0u;
        if (cpu == 10) return (a < sizeof(oam))  ? oam[a]  : 0u;
        if (cpu == 11) return (a < sizeof(pal))  ? pal[a]  : 0u;
    }
    if (cpu == 0) {
        // ARM9 DTCM：独立 16KB RAM，遮蔽同地址主存（真机如此；NitroSDK 把基址迁到
        // 0x027C0000 存放内核数据/IRQ 栈与 IRQ 处理函数槽）。若不做隔离，ARM7 向
        // 0x027C0000 的主存拷贝会污染 ARM9 的 DTCM（曾导致 IRQ 处理函数槽被写坏）。
        u32 tb = cpu9.dtcmBase;
        if (tb && a >= tb && a < tb + 0x4000u) return LoadN(dtcm9, a - tb, size);
        if (a < 0x02000000u) return LoadN(itcm9, a & 0x7FFFu, size);
        if (a < 0x03000000u) return LoadN(mainRAM, a & 0x3FFFFF, size);
        if (a < 0x04000000u) {
            if (swram9) return LoadN(swram9, a & swramMask9, size);
            return 0;
        }
        if (a < 0x04001000u || (a >= 0x04100000u && a < 0x04101000u)) return ReadIO(0, a, size);
        if (a < 0x04002000u) return ReadIOB(a, size);      // ★ 第 25 轮：引擎 B I/O（此前返回 0）
        if (a < 0x05000000u) return 0;                    // 0x04002000-0x047FFFFF 未映射
        if (a < 0x06000000u) return LoadN(pal, a & 0x7FF, size);
        if (a < 0x07000000u) { int p = VramMapAddr(a); return p < 0 ? 0u : LoadN(vram, (u32)p, size); }
        if (a < 0x08000000u) return LoadN(oam, a & 0x7FF, size);
        if (a < 0x0A000000u) return ReadCart(0, a & 0x1FFFFFF, size);
        if (a >= 0xFFFF0000u) return LoadN(bios9, a & 0x1FFF, size);
        return 0;
    } else {
        if (a < 0x00004000u) return LoadN(bios7, a & 0x3FFF, size);
        if (a < 0x02000000u) return LoadN(mainRAM, a & 0x3FFFFF, size);
        if (a < 0x03000000u) return LoadN(mainRAM, a & 0x3FFFFF, size);
        if (a < 0x03800000u) {
            if (swram7) return LoadN(swram7, a & swramMask7, size);
            return LoadN(wram7, a & 0xFFFF, size);
        }
        if (a < 0x04000000u) return LoadN(wram7, a & 0xFFFF, size);
        if (a < 0x04001000u || (a >= 0x04100000u && a < 0x04101000u)) return ReadIO(1, a, size);
        if (a >= 0x04800000u && a < 0x04810000u) return LoadN(wifi, a & 0xFFFF, size);   // WiFi 窗口（RAM 化，游戏在此初始化 WiFi RAM）
        // 第 22 轮：补上 ARM7 对调色板/VRAM 的访问。真机 ARM7 通过 bank C/D 与 LCDC 窗口写显存
        // （此前整段 0x04001000-0x0A000000 除卡带外一律返回 0，ARM7 的显存写入全被吞掉）。
        if (a >= 0x05000000u && a < 0x06000000u) return LoadN(pal, a & 0x7FF, size);
        if (a >= 0x06000000u && a < 0x07000000u) { int p = VramMapAddr(a); return p < 0 ? 0u : LoadN(vram, (u32)p, size); }
        if (a < 0x0A000000u) return (a >= 0x08000000u) ? ReadCart(1, a & 0x1FFFFFF, size) : 0;
        return 0;
    }
}

void NDS::SetWRAMCnt(u32 val)
{
    // 与硬件一致：WRAMCNT 决定 32KB 共享 WRAM 如何分配给两个 CPU
    switch (val & 3) {
        case 0: swram9 = wramShared;          swramMask9 = 0x7FFF;   // ARM9 全 32KB
                swram7 = nullptr;             swramMask7 = 0;        break;
        case 1: swram9 = wramShared + 0x4000; swramMask9 = 0x3FFF;   // ARM9 高 16KB
                swram7 = wramShared;          swramMask7 = 0x3FFF;   // ARM7 低 16KB
                break;
        case 2: swram9 = wramShared;          swramMask9 = 0x3FFF;   // ARM9 低 16KB
                swram7 = wramShared + 0x4000; swramMask7 = 0x3FFF;   // ARM7 高 16KB
                break;
        default: swram9 = nullptr;            swramMask9 = 0;        // ARM7 全 32KB
                 swram7 = wramShared;         swramMask7 = 0x7FFF;   break;
    }
    wramCnt = val & 3;
    static int lg = 0;
    if (lg++ < 16)
        LOGI("WRAMCNT=%u (ARM9 窗口=%s ARM7 窗口=%s) PC9=0x%08X PC7=0x%08X",
             wramCnt, swram9 ? "有" : "无", swram7 ? "有" : "无", cpu9.r[15], cpu7.r[15]);
}

// ===================== VRAM bank 重映射（第 22 轮） =====================
// 真机 VRAM 不是线性映射：9 个物理 bank 由 VRAMCNT_A..I 的 MST/OFS 决定它们出现在
// 0x06000000（引擎A BG）、0x06200000（引擎B BG）、0x06400000（引擎A OBJ）、
// 0x06600000（引擎B OBJ）还是 0x06800000（LCDC，CPU 直接访问窗口）中的哪个位置。
// 在此之前本模拟器用 `a & 0x7FFFF` 线性折回，于是写 LCDC 窗口的 overlay 代码被折到
// 0x06000000，把主屏 BG VRAM 冲成了 ARM 指令 —— 这正是"字库区是代码、画面全黑"的根因。
static const u32 kVramBankOff[9]  = { 0x00000, 0x20000, 0x40000, 0x60000, 0x80000, 0x90000, 0x94000, 0x98000, 0xA0000 };
static const u32 kVramBankSize[9] = { 0x20000, 0x20000, 0x20000, 0x20000, 0x10000, 0x04000, 0x04000, 0x08000, 0x04000 };

void NDS::RemapVRAM()
{
    for (int i = 0; i < 0x200; i++) vramMap[i] = 0xFFFFFFFFu;
    vramAnyMapped = false;
    for (int b = 0; b < 9; b++) {
        u8 c = vramCnt[b];
        if (!(c & 0x80)) continue;                 // 未使能
        int mst = c & 7, ofs = (c >> 3) & 3;
        if (mst == 0) { vramAnyMapped = true; continue; }   // LCDC 窗口：地址固定，VramMapAddr 里查
        // ★ 第 40 轮：改用「逐 bank × 逐 MST」权威表（GBATEK ds.md "DS Memory Control - VRAM"）。
        //   此前按「MST 值统一」分派（case 1/2/4/5），结果对 E/F/G/H/I 全错：
        //   MST 语义是 **bank 相关**的 —— MST=4 对 C/D 是「引擎B BG/OBJ VRAM」，
        //   对 E/F/G 却是「引擎A BG 扩展调色板」（扩展调色板**不映射到 CPU 地址空间**）；
        //   H 的 MST=1 是「引擎B BG VRAM」而 **不是** 引擎A BG；H 的 MST=2 是引擎B BG 扩展调色板；
        //   F/G 的 MST=5 是「引擎A OBJ 扩展调色板」而 **不是** 引擎B OBJ VRAM；
        //   I 的 MST=1/2 分别是引擎B BG(6208000h)/引擎B OBJ(6600000h)。
        //   旧表把 bank F（16KB **扩展调色板数据**，本作 VRAMCNT_F=0x85=MST5）当成了
        //   引擎B OBJ 图块 VRAM 去解码 ⇒ 下屏右侧那一片「青绿散乱图块」；
        //   同时真正的引擎B OBJ VRAM（= bank D，128KB，本作 VRAMCNT_D=0x84=MST4）却从未被映射。
        u32 win = 0xFFFFFFFFu;                     // 该 bank 在 0x06000000 窗口中的起始地址
        switch (b) {
        case 0: case 1:                            // A B（128K）
            if      (mst == 1) win = 0x06000000u + (u32)ofs * 0x20000u;      // 引擎A BG VRAM
            else if (mst == 2) win = 0x06400000u + (u32)(ofs & 1) * 0x20000u;// 引擎A OBJ VRAM
            break;                                                          // MST3 纹理：不映射
        case 2: case 3:                            // C D（128K）
            if      (mst == 1) win = 0x06000000u + (u32)ofs * 0x20000u;      // 引擎A BG VRAM
            else if (mst == 2) win = 0x06000000u + (u32)(ofs & 1) * 0x20000u;// ARM7 直访窗口
            else if (b == 2 && mst == 4) win = 0x06200000u;                  // ★ C：引擎B BG VRAM
            else if (b == 3 && mst == 4) win = 0x06600000u;                  // ★ D：引擎B OBJ VRAM
            break;                                                          // MST3 纹理：不映射
        case 4:                                    // E（64K）
            if      (mst == 1) win = 0x06000000u;                            // 引擎A BG VRAM
            else if (mst == 2) win = 0x06400000u;                            // 引擎A OBJ VRAM
            break;   // MST3 纹理调色板 / MST4 引擎A BG 扩展调色板：不映射
        case 5: case 6:                            // F G（16K）
            if      (mst == 1) win = 0x06000000u + (u32)(ofs & 1) * 0x4000u + (u32)((ofs >> 1) & 1) * 0x10000u;
            else if (mst == 2) win = 0x06400000u + (u32)(ofs & 1) * 0x4000u + (u32)((ofs >> 1) & 1) * 0x10000u;
            break;   // MST3 纹理调色板 / MST4·MST5 扩展调色板：不映射
        case 7:                                    // H（32K）
            if (mst == 1) win = 0x06200000u;                                 // ★ 引擎B BG VRAM
            break;   // MST2 引擎B BG 扩展调色板：不映射
        case 8:                                    // I（16K）
            if      (mst == 1) win = 0x06208000u;                            // ★ 引擎B BG VRAM
            else if (mst == 2) win = 0x06600000u;                            // ★ 引擎B OBJ VRAM
            break;   // MST3 引擎B OBJ 扩展调色板：不映射
        }
        if (win == 0xFFFFFFFFu) continue;
        if (win < 0x06000000u || win >= 0x06800000u) continue;
        u32 idx = (win - 0x06000000u) >> 14;
        u32 pages = kVramBankSize[b] >> 14;
        for (u32 k = 0; k < pages && idx + k < 0x200; k++)
            vramMap[idx + k] = kVramBankOff[b] + k * 0x4000u;
        vramAnyMapped = true;
    }
}

int NDS::VramMapAddr(u32 a)
{
    // LCDC 窗口（MST=0）：每个 bank 有固定的 CPU 直访地址。
    // ⚠️ 第 39 轮订正：**只有 MST=0（LCDC）时**该 bank 才出现在此固定地址（GBATEK：LCDC mode is selected by MST=0）。
    //   曾试过"任何已使能 bank 都恒可访问"，**证伪并已回退**（会让 MST≠0 的 bank 也被误写）。
    if (a >= 0x06800000u && a < 0x06900000u) {
        static const u32 lb[9] = { 0x06800000, 0x06820000, 0x06840000, 0x06860000,
                                   0x06880000, 0x06890000, 0x06894000, 0x06898000, 0x068A0000 };
        for (int b = 0; b < 9; b++) {
            u8 c = vramCnt[b];
            if (!(c & 0x80) || (c & 7) != 0) continue;
            if (a >= lb[b] && a < lb[b] + kVramBankSize[b])
                return (int)(kVramBankOff[b] + (a - lb[b]));
        }
        return -1;
    }
    if (a < 0x06000000u || a >= 0x06800000u) return -1;
    if (!vramAnyMapped) return (int)(a & 0x7FFFFu);         // 尚未配置任何 bank：回退线性（保底）
    u32 m = vramMap[(a - 0x06000000u) >> 14];
    if (m == 0xFFFFFFFFu) return -1;
    return (int)(m + (a & 0x3FFFu));
}

// 显示内存写活动统计（第 25 轮）：记录 VRAM/调色板/OAM 写入次数与末次写入帧
void NDS::OnDispWrite(u32 a)
{
    u32 hi = a & 0xFF000000u;
    if (hi == 0x06000000u) {
        vramWrites++;
        if (vramLastFrame != frameCount) vramLastFrame = frameCount;
        u32 b = frameCount >> 6;
        if (b < 64) vramBucket[b]++;
    } else if (hi == 0x05000000u) {
        palWrites++; palLastFrame = frameCount;
    } else {
        oamWrites++; oamLastFrame = frameCount;
    }
}

void NDS::WriteMem(int cpu, u32 a, u32 v, int size)
{
    // R1817: 将三项极少启用的调试监视合并为单次冷分支
    if (__builtin_expect(scanWatchOn || g_watchVal || g_watchHi > g_watchLo, 0)) {
        if (scanWatchOn && scanHits.size() < 4096) {
            extern bool ScanWatchHit(uint32_t, int);
            if (ScanWatchHit(a, size)) {
                CPU<BusView>& c = (cpu == 0) ? cpu9 : cpu7;
                ScanHit h; h.frame = (uint32_t)frameCount; h.cpu = cpu; h.pc = c.r[15] - 4;
                h.addr = a; h.size = size; h.val = v;
                scanHits.push_back(h);
            }
        }
        if (g_watchVal && size == 4 && v == g_watchVal) {
            CPU<BusView>& c = (cpu == 0) ? cpu9 : cpu7;
            static int vcount = 0;
            if (vcount < 100) {
                vcount++;
                LOGI("值监视: cpu%d PC=0x%08X 写 0x%08X = 0x%08X", cpu, c.r[15] - 4, a, v);
            }
        }
        if (g_watchHi > g_watchLo && a < g_watchHi && (a + (u32)size) > g_watchLo) {
            CPU<BusView>& c = (cpu == 0) ? cpu9 : cpu7;
            static int wcount = 0;
            if (wcount < 3000) {
                wcount++;
                LOGI("监视写: cpu%d PC=0x%08X 写 0x%08X = 0x%X (size%d) 帧%llu", cpu, c.r[15] - 4, a, v, size,
                     (unsigned long long)frameCount);
            }
        }
    }
    if ((a & 0xFF000000u) == 0x06000000u || (a & 0xFF000000u) == 0x05000000u ||
        (a & 0xFF000000u) == 0x07000000u)
        OnDispWrite(a);
    if (cpu == 0) {
        u32 tb = cpu9.dtcmBase;                     // ARM9 DTCM（独立 16KB，遮蔽主存，见 ReadMem）
        if (tb && a >= tb && a < tb + 0x4000u) { StoreN(dtcm9, a - tb, v, size); return; }
        if (a < 0x02000000u) { StoreN(itcm9, a & 0x7FFFu, v, size); return; }
        if (a < 0x03000000u) { StoreN(mainRAM, a & 0x3FFFFF, v, size); return; }
        if (a < 0x04000000u) {
            if (swram9) StoreN(swram9, a & swramMask9, v, size);
            return;
        }
        if (a < 0x04001000u || (a >= 0x04100000u && a < 0x04101000u)) { WriteIO(0, a, v, size); return; }
        if (a < 0x04002000u) { WriteIOB(a, v, size); return; }   // ★ 第 25 轮：引擎 B I/O（此前丢弃）
        if (a < 0x05000000u) return;                      // 未映射区：丢弃写入
        if (a < 0x06000000u) { StoreN(pal, a & 0x7FF, v, size); return; }
        if (a < 0x07000000u) { int p = VramMapAddr(a); if (p >= 0) StoreN(vram, (u32)p, v, size); return; }
        if (a < 0x08000000u) { StoreN(oam, a & 0x7FF, v, size); return; }
        if (a >= 0xFFFF0000u) { /* BIOS 只读 */ return; }
        return;
    } else {
        if (a < 0x00004000u) return;
        if (a < 0x02000000u) { StoreN(mainRAM, a & 0x3FFFFF, v, size); return; }
        if (a < 0x03000000u) { StoreN(mainRAM, a & 0x3FFFFF, v, size); return; }
        if (a < 0x03800000u) {
            if (swram7) StoreN(swram7, a & swramMask7, v, size);
            else StoreN(wram7, a & 0xFFFF, v, size);
            return;
        }
        if (a < 0x04000000u) { StoreN(wram7, a & 0xFFFF, v, size); return; }
        if (a < 0x04001000u || (a >= 0x04100000u && a < 0x04101000u)) { WriteIO(1, a, v, size); return; }
        if (a >= 0x04800000u && a < 0x04810000u) { StoreN(wifi, a & 0xFFFF, v, size); return; }   // WiFi 窗口
        if (a >= 0x05000000u && a < 0x06000000u) { StoreN(pal, a & 0x7FF, v, size); return; }     // 第 22 轮：ARM7 写调色板
        if (a >= 0x06000000u && a < 0x07000000u) { int p = VramMapAddr(a); if (p >= 0) StoreN(vram, (u32)p, v, size); return; }
        return;
    }
}

// ============================ 卡带读取 ============================
u32 NDS::ReadCart(int cpu, u32 addr, int size)
{
    (void)cpu;
    // 顺序传输中的数据端口
    return LoadN(rom.data(), addr % rom.size(), size);
}

u32 NDS::ReadRomData(int cpu)
{
    // 从 0x04100010 读取 4 字节并前进；数据读尽即完成传输（清忙位 bit31 / 数据就绪 bit23）
    u32 v = 0;
    static int lg = 0;
    if (lg++ < 20)
        LOGI("读卡带数据: active=%d zero=%d remain=%d cnt=0x%08X", romReadActive ? 1 : 0, romReadZero ? 1 : 0,
             romBlockRemaining, romCnt);
    if (romReadActive) {
        if (!romReadZero) {
            if (romReadPos + 4 <= rom.size()) v = *(u32*)&rom[romReadPos];
            romReadPos += 4;
        }
        romBlockRemaining -= 4;
        if (romBlockRemaining <= 0 || (!romReadZero && romReadPos >= rom.size())) {
            romReadActive = false;
            romReadZero = false;
            romCnt &= ~((1u << 31) | (1u << 23));
            // R1858: 卡带传输完成中断（GBATEK AUXSPICNT bit14 -> IRQ bit19），解锁 NitroSDK 异步读盘
            u8* base = (cpu == 0) ? io : io7;
            u16 spicnt = *(u16*)&base[0x1A0];
            if (spicnt & (1u << 14)) RaiseIRQ(cpu, 1u << 19);
        }
    }
    return v;
}

void NDS::HandleRomCnt(int cpu, u32 val)
{
    u32 old = romCnt;
    u32 cnt = val & 0xFF7F7FFF;
    // AUXSPICNT 必须取调用方自己的寄存器镜像：ARM7 的卡带例程写的是 io7（曾因误读 io 镜像导致传输不启动、卡带读挂死）
    u8* base = (cpu == 0) ? io : io7;
    u16 spicnt = *(u16*)&base[0x1A0];
    bool xferstart = (val & ~old) & (1u << 31);
    static int lgRc = 0;
    if (lgRc++ < 4000)
        LOGI("ROMCTRL写: cpu%d PC=0x%08X val=0x%08X old=0x%08X spicnt=0x%04X start=%d active=%d", cpu,
             (cpu ? cpu7.r[15] : cpu9.r[15]) - 4, val, old, spicnt,
             xferstart ? 1 : 0, romReadActive ? 1 : 0);
    // 只有 AUXSPICNT 使能且未 hold，且 bit31 0->1 时启动传输
    if (!(spicnt & (1 << 15))) { romCnt = cnt; return; }
    if (spicnt & (1 << 13)) { romCnt = cnt; return; }
    if (!xferstart) { romCnt = cnt; return; }

    u32 datasize = (cnt >> 24) & 0x7;
    if (datasize == 7) datasize = 4;                  // 7：单字 4 字节传输（常规卡带控制字 0x00586000 场景）
    else if (datasize > 0) datasize = 0x100u << datasize;
    if (datasize == 0) datasize = 4;

    // 命令格式（大端）：字节 0 = 命令，字节 1-4 = 地址，字节 5-7 = 0
    u32 cmdbyte = cardCmd[0];
    u32 addr = ((u32)cardCmd[1] << 24) | ((u32)cardCmd[2] << 16) | ((u32)cardCmd[3] << 8) | cardCmd[4];

    // 地址规范化：游戏通常传原始 ROM 偏移（有时带 0x0C 前缀）
    if (addr >= 0x0C000000u) addr &= 0x0FFFFFFF;

    static int logCount = 0;
    if (logCount < 4000) {
        LOGI("卡带命令: cpu%d cmd=%02X addr=0x%08X size=0x%X", cpu, cmdbyte, addr, datasize);
        logCount++;
    }
    cardCmdCount++;
    if (cardFirstAddr == 0 && addr) cardFirstAddr = addr;

    // 读类命令：0x00/0xB7 常规读；0xB8 = ARM7 引导校验读（以 addr=0 读卡带首个 dword 作“卡带身份”比对）
    // ★ 第 24 轮：删除旧的“首次 0xB8 读返回 0”特例。该特例让 1 次校验的两回读值必然不同
    //   （第一回 0、第二回 "BOKU"），直接把 ARM7 的比对判成“卡带被换”→ 发 cmd17(panic)。
    //   现在 0xB8 走常规读路径：同一命令+同一地址每回都取到同一份 ROM 数据，比对才可能相等。
    //   配套：Reset() 里按真机 BIOS 行为把卡带身份字预置到 0x027FF800/0x027FFC00（见 nds_boot.cpp）。
    if (cmdbyte == 0xB7 || cmdbyte == 0x00 || cmdbyte == 0xB8 || cmdbyte == 0x90) {
        romReadPos = (cmdbyte == 0x90) ? 0u : (addr % rom.size());
        romReadActive = true;
        romReadZero = false;                   // 常规读：清除 warm-up 的“无效数据”标志（否则后续读恒为 0）
        romBlockRemaining = (int)datasize;
        cardReadBlocks++;
        cardLastAddr = addr;
        if (addr > cardMaxAddr) cardMaxAddr = addr;
        cardBytes += datasize;
        // 忙位 bit31 必须保持到数据被全部取走（ReadRomData 取尽后清 bit31/bit23）：
        // 两核的块读例程（ARM9 0x02149F80 / ARM7 0x03803328）都是“bit31=1 期间逐字读数据端口”，
        // 若一开始就清 busy，则 512 字节传输只被读走 1 个字，其余是垃圾（曾致 FS 的 FNT/FAT 解析失败、
        // 文件打开失败 → map 初始化遍历垃圾记录 → ARM9 死循环）。发新命令前的“等 bit31 清零”也依赖此语义。
        romCnt = (cnt | (1u << 31)) | (1u << 23);
        DMATriggerCart(cpu);
    } else {
        // 未实现命令：按“无数据、立即完成”处理，避免游戏轮询 ROMCTRL 时挂死
        LOGW("卡带命令未实现: cmd=%02X addr=0x%08X（按立即完成、无数据返回）", cmdbyte, addr);
        romReadActive = false;
        romCnt = cnt & ~((1u << 31) | (1u << 23));
        if (spicnt & (1u << 14)) RaiseIRQ(cpu, 1u << 19);
    }
}

// ============================ IO 读写 ============================
// 第 25 轮：ReadIO 拆成 Raw + 包装，包装里做"读监视"（关键字「读监视」）。
// ==================== 引擎 B（下屏）I/O ★ 第 25 轮 ====================
// 0x04001000-0x04001FFF。此前 ARM9 对该区间的读写被整段丢弃，下屏配置全丢。
// 这里只实现 2D 引擎 B 用得到的寄存器，其余按字节落在 ioB[]（读回原值）。
u32 NDS::ReadIOB(u32 a, int size)
{
    u32 reg = a & 0xFFF;
    if (reg == 0x004) {                       // DISPSTAT（引擎 B，仅 ARM9 可访问）★ 第 34 轮：[cpu=0][eng=1]
        u16 en = dispstatEn[0][1];
        u16 v = (u16)(en & 0x0038u);
        if (vblankFlag) v |= 0x0001;
        if (hblankFlag) v |= 0x0002;
        if ((u16)scanline == (u16)((en >> 8) & 0xFF)) v |= 0x0004;
        v |= (u16)(en & 0xFF00u);             // 位8-15 回读写入的比较值（第 32 轮修正，同引擎 A）
        return v;
    }
    if (reg == 0x006) return (u32)scanline;
    if (reg >= 0x008 && reg < 0x020) return LoadN(ioB, reg, size);   // BGxCNT / HOFS / VOFS
    // ★ 第 33 轮：引擎 B 的 MASTER_BRIGHT 在 **0x0400106C**（reg 0x06C），不是 0x064。
    //   经 --watch 实测本作会写 0x0400106C（`0x0213F8D8` 帧 9/33-36、`0x0213F8CC` 帧 103-161），
    //   旧实现只认 0x064 ⇒ 引擎 B 的淡入淡出数值全被丢弃（渲染器永远读到 0）。
    if (reg == 0x050 || reg == 0x052 || reg == 0x054 || reg == 0x06C || reg == 0x064)
        return LoadN(ioB, reg, size);                                 // BLDCNT/BLDALPHA/BLDY/MASTER_BRIGHT
    if (reg == 0x000) return LoadN(ioB, reg, size);                   // DISPCNT
    // ★ 第 41 轮修复：**其余寄存器按已写入值回读**（此前一律 `return 0`）。
    //   旧实现只对「整寄存器起点」(`reg==0x000`) 返回 ioB，导致**字节/半字粒度的子偏移读**
    //   (如 0x04001001/0x04001002/0x04001003) 全部读回 0。
    //   后果：`--dumpmem` 是逐字节读 ⇒ 引擎 B DISPCNT 的高 16 位恒为 0，于是第 40 轮把它
    //   误判为 `0x00000050`（真值 `0xC0211F50`，与引擎 A 完全相同、bit30/31 扩展调色板均使能）。
    //   注：未处理寄存器因 WriteIOB 不落盘，ioB 仍为 0 ⇒ 回读行为与旧实现一致，无回归风险。
    if (reg < 0x1000) {
        int n = size; if (n > (int)(0x1000 - reg)) n = (int)(0x1000 - reg);
        return LoadN(ioB, reg, n);
    }
    return 0;
}

// 需要逐扫描线锁存的 PPU 寄存器集合（渲染器会读到的那些）
static inline bool IsLatchedPPUReg(u32 reg)
{
    return reg <= 0x003u || (reg >= 0x008u && reg <= 0x06Fu);
}

// ★ 第 56 轮：是否需要维护"逐行寄存器快照"。
//   · 默认（逐扫描线渲染）：**不需要** —— 渲染发生在扫描线推进时，直接读实时寄存器；
//   · `HMDS_NOLATCH=1`（帧末整体渲染 + 帧级寄存器）：不需要；
//   · `HMDS_NOLATCH=1 HMDS_LINELATCH=1`（帧末整体渲染 + 逐行寄存器快照 = 第 55 轮行为）：需要。
static inline bool LineLatchWanted()
{
    static int v = -1;
    if (v < 0) {
        const char* n = getenv("HMDS_NOLATCH");
        const char* l = getenv("HMDS_LINELATCH");
        v = ((n && *n) && (l && *l)) ? 1 : 0;
    }
    return v != 0;
}

void NDS::WriteIOB(u32 a, u32 v, int size)
{
    u32 reg = a & 0xFFF;
    // ★ 第 55 轮：引擎 B 同样做扫描线级锁存（写 0x04001000 段）
    if (LineLatchWanted() && IsLatchedPPUReg(reg)) LatchPPU(1, reg, v, size);
    if (reg == 0x004) { dispstatEn[0][1] = (u16)(v & 0xFF38u); return; }   // 引擎 B 仅 ARM9
    if (reg >= 0x008 && reg < 0x040) { StoreN(ioB, reg, v, size); return; }
    // ★ 第 54 轮：引擎 B 的**窗口块**（0x40-0x4D）此前被整块丢弃 ⇒ 渲染器读到的引擎 B 窗口参数恒 0
    //   （与第 41 轮 DISPCNT 被丢是同一类缺陷）。现在按已写值落盘，与引擎 A 一致。
    //   依据（本轮普查）：引擎 B 窗口使能位（DISPCNT 位13-15）恒 0 ⇒ **不影响本作画面**；
    //   此项只让"引擎 B 窗口"在窗口实现里具备可表达性（对标 melonDS），并供 --dumpmem 如实回读。
    if (reg >= 0x040 && reg <= 0x04D) {
        NoteWinWrite("引擎B 窗口/马赛克块", scanline);
        StoreN(ioB, reg, v, size);
        return;
    }
    if (reg == 0x050 || reg == 0x052 || reg == 0x054 || reg == 0x06C || reg == 0x064) { StoreN(ioB, reg, v, size); return; }  // 0x06C=引擎B MASTER_BRIGHT（第 33 轮）
    if (reg <= 0x003) {
        u32 old = (u32)ioB[0] | ((u32)ioB[1] << 8) | ((u32)ioB[2] << 16) | ((u32)ioB[3] << 24);
        u32 msk = (size >= 4) ? 0xFFFFFFFFu : (((size == 2) ? 0xFFFFu : 0xFFu) << (reg * 8));
        u32 nw = (old & ~msk) | ((v << (reg * 8)) & msk);
        if ((old ^ nw) & 0xF000u) NoteWinWrite("引擎B DISPCNT 位12-15", scanline);
        StoreN(ioB, reg, v, size);
        return;
    }
    return;                                                            // 其余忽略
}

u32 NDS::ReadIORaw(int cpu, u32 a, int size)
{
    u32 reg = a & 0xFFF;
    // R1582: ARM9 0x04000400-0x040006FF = 3D 寄存器
    if (cpu == 0 && (a & 0xFFF0000u) == 0x04000000u && reg >= 0x400 && reg < 0x700) {
        return GeRead(reg, size);
    }
    if (ioHistOn && ((a & 0xFFF0000u) == 0x04000000u)) ioReadHist[cpu][reg]++;
    // 0x04100000-0x04100FFF：IPC 接收 / 卡带数据
    // 注意：常量必须是 0x04100000（8 位十六进制）；曾误写 0x0410000（7 位=0x00410000），
    // 导致该分支永不命中——读 0x04100010 落到"未实现 IO"默认分支返回 io7[0x10]=0（比对恒相等）、
    // 双核 FIFO 接收也全部失效。勿再改动此常量。(2026-10-01 实测)
    if ((a & 0xFFF0000u) == 0x04100000u) {
        static int lgW = 0;
        if (lgW++ < 60)
            LOGI("IPC窗口读: cpu%d a=0x%08X size%d PC=0x%08X", cpu, a, size,
                 (cpu ? cpu7.r[15] : cpu9.r[15]) - 8);
        if (reg == 0x000) {   // IPCFIFORECV：取对方发来的数据
            int other = 1 - cpu;
            if (g_ipcFifoLog)
                LOGI("FIFO 收: cpu%d PC=0x%08X (队列=%d)", cpu, (cpu ? cpu7.r[15] : cpu9.r[15]) - 4, fifoCount[other]);
            if (fifoCount[other] > 0) {
                u32 v = fifo[other][0];
                for (int i = 1; i < fifoCount[other]; i++) fifo[other][i-1] = fifo[other][i];
                fifoCount[other]--;
                fifoLast[other] = v;
                if (fifoCount[other] == 0 && (ipcFifoCtrl[other] & 0x0004))
                    RaiseIRQ(other, 1u << 17);      // 通知对方"发送完成"
                return v;
            }
            ipcFifoCtrl[cpu] |= 0x4000;             // 读取空队列 → 错误位
            ipcRxEmptyCnt[cpu]++;
            if (ipcRxEmptyCnt[cpu] <= 4)
                LOGI("IPC 空读置错误位: cpu%d PC=0x%08X (第%u次)", cpu,
                     (cpu ? cpu7.r[15] : cpu9.r[15]) - 4, ipcRxEmptyCnt[cpu]);
            return fifoLast[other];                 // 空读返回上次的值（硬件行为）
        }
        if (reg == 0x010) return ReadRomData(cpu);   // 卡带数据端口
        return 0;
    }

    // 定时器寄存器：低半字读"当前计数"（真机行为，不能返回写过的重载值），高半字读控制
    if (reg >= 0x100 && reg < 0x110) {
        u8* tbase = (cpu == 0) ? io : io7;
        if (reg & 2) return (u32)(*(u16*)&tbase[reg]);        // TMxCNT
        return (u32)timers[cpu][(reg - 0x100) / 4].counter;   // TMxCNT_L（实时计数）
    }

    // ARM9 数学单元（0x04000280-0x040002BF）★ 第 25 轮：此前未实现 ⇒ 结果恒 0
    if (reg >= 0x280 && reg <= 0x2BF) {
        u32 off = reg - 0x280;
        u32 half = (off & 2) ? 1u : 0u;                  // 16 位访问时选高/低半字
        auto R16 = [&](u32 v) { return half ? (v >> 16) : (v & 0xFFFF); };
        switch (off & ~3u) {
            case 0x000: return R16(divCnt);               // DIVCNT（0x280-0x28F 镜像）
            case 0x010: return (size == 2) ? R16(divNumer[0]) : divNumer[0];
            case 0x014: return (size == 2) ? R16(divNumer[1]) : divNumer[1];
            case 0x018: return (size == 2) ? R16(divDenom[0]) : divDenom[0];
            case 0x01C: return (size == 2) ? R16(divDenom[1]) : divDenom[1];
            case 0x020: return (size == 2) ? R16(divQuot[0])  : divQuot[0];
            case 0x024: return (size == 2) ? R16(divQuot[1])  : divQuot[1];
            case 0x028: return (size == 2) ? R16(divRem[0])   : divRem[0];
            case 0x02C: return (size == 2) ? R16(divRem[1])   : divRem[1];
            case 0x030: return R16(sqrtCnt);              // SQRTCNT（0x2B0-0x2B3）
            case 0x034: return (size == 2) ? R16(sqrtRes) : sqrtRes;
            case 0x038: return (size == 2) ? R16(sqrtVal[0]) : sqrtVal[0];
            case 0x03C: return (size == 2) ? R16(sqrtVal[1]) : sqrtVal[1];
        }
    }

    // SPU（0x04000400-0x040004FF）★ 第 26 轮：start 位(bit31)由忙计时决定，见 SpuRead。
    if (reg >= 0x400 && reg < 0x500) return SpuRead(reg, size);

    switch (reg) {
        case 0x004: {                                            // DISPSTAT
            // 引擎A=0x04000004、引擎B=0x04001004（reg 都被掩到 0x004，用 a 的 bit12 区分）
            bool engB = (a & 0x00001000u) != 0;
            u16 en = dispstatEn[cpu & 1][engB ? 1 : 0];   // ★ 第 34 轮：按 CPU 独立
            u16 v = (u16)(en & 0x0038u);                         // 位3-5：中断使能（读回）
            if (vblankFlag) v |= 0x0001;                         // 位0 VBlank 标志
            if (hblankFlag) v |= 0x0002;                         // 位1 HBlank 标志（第 21 轮新增）
            // 位2 VCount 匹配：当前扫描线 == DISPSTAT 位8-15 的比较值
            if ((u16)scanline == (u16)((en >> 8) & 0xFF)) v |= 0x0004;
            // ★ 第 32 轮修正：位8-15 必须**回读写入的比较值**（R/W），不是当前扫描线。
            // 旧实现返回扫描线，导致 ARM7 的 "写目标→回读→ORR bit5→再写回" 序列
            // （0x037FD850 @0x037FD884/0x037FD890）把 VCount 目标从 0x83 覆盖成当时扫描线（0x4B），
            // 使 VCount 中断在错误扫描线触发、实体调度器选错节点，ARM7 的 ch6 请求流在帧 82 断掉。
            v |= (u16)(en & 0xFF00u);                            // 位8-15：VCount 比较值（读写）
            return v;
        }
        case 0x006: return (u32)scanline;                        // VCOUNT
        case 0x130: return keyInput & 0x03FFu;                   // KEYINPUT（GBATEK: bits10-15 恒 0，避免掩盖 EXTKEYIN X/Y）
        // EXTKEYIN(0x04000136)：bit6=笔(0=按下)、bit7=合盖(0=开盖)。
        // ARM7 的发布代码（0x037FE420，镜像副本 0x037F6440，已反汇编确认）折算规则为：
        //   [0x027FFFA8] = ((EXTKEYIN & 0x0B) << 10) | (EXTKEYIN & 0x80 ? 0x8000 : 0)
        // 即共享字的 bit15 来自 EXTKEYIN 的 bit7 —— 那是**合盖标志**，不是按键标志。
        // ARM9 主循环 0x0214A5F8 只在 bit15=1 时才调用 0x021484F4；而 0x021484F4 实为
        // PXI 通道 14 接收（MOV r0,#0xE → BX 0x0214876C），并非"输入处理"。
        // ⇒ 真机开盖时 bit15 恒 0、该函数不被调用属正常；第 19 轮"要让 bit15 变 1"的方向有误。
        case 0x136: {
            u32 v = (u32)(extKeyInput & ~0xC0u);             // 先清 bit6/bit7，再按状态回填
            if (!touching) v |= 0x40u;                       // bit6：笔未按下 = 1
            if (lidClosed)  v |= 0x80u;                      // bit7：合盖 = 1
            return v;
        }
        // RTC（0x04000138，ARM7 专用串行位操作总线）：见 RtcWrite/RtcRead。
        // 第 25 轮：此前完全未实现，返回 0 ⇒ 游戏永远读不到有效日期（牧场物语强依赖时钟），
        // 表现为 ARM9 停在初始画面、VRAM 逐字节不变。读回 bit0 为当前移出的数据位。
        case 0x138: return (size == 1) ? (RtcRead() & 0xFF) : RtcRead();
        case 0x180: {                                            // IPCSYNC
            // 硬件语义：本机视角 8-11 位=自己发送的数据，0-3 位=对方发送的数据
            return (u32)ipcSync[cpu];
        }
        case 0x184: {                                            // IPCFIFOCNT
            int other = 1 - cpu;
            u32 v = ipcFifoCtrl[cpu] & 0x8404u;              // 位15 使能、位10 接收中断、位2 发送完成中断
            if (fifoCount[cpu] == 0) v |= 0x0001;            // 自己发送队列空
            else if (fifoCount[cpu] >= 16) v |= 0x0002;      // 自己发送队列满
            if (fifoCount[other] == 0) v |= 0x0100;          // 接收队列空
            else if (fifoCount[other] >= 16) v |= 0x0200;    // 接收队列满
            if (ipcFifoCtrl[cpu] & 0x4000) v |= 0x4000;      // 错误标志
            return v;
        }
        case 0x1A4: {                                            // ROMCTRL
            u32 v = romCnt;
            if (romReadActive && romBlockRemaining > 0) v |= (1u << 23);
            return v;
        }
        case 0x1A8: return (u32)cardCmd[0] | ((u32)cardCmd[1] << 8) | ((u32)cardCmd[2] << 16) | ((u32)cardCmd[3] << 24);
        case 0x1AC: return (u32)cardCmd[4] | ((u32)cardCmd[5] << 8) | ((u32)cardCmd[6] << 16) | ((u32)cardCmd[7] << 24);
        case 0x1C0: {                                            // SPICNT（忙位常读 0：本模拟器同步完成传输）
            u8* base = (cpu == 0) ? io : io7;
            return (u32)(*(u16*)&base[0x1C0] & 0xFF7Fu);
        }
        case 0x1C2: return spiOut & 0xFF;                        // SPIDATA
        case 0x208: return ime[cpu];
        // 32 位访问必须返回整字：内核的 IntrEnable/IntrDisable 用 LDR/STR 单字读写 IE/IF，
        // 若只返回低 16 位，位 16-23（IPC 接收 bit18 等）会在"读-改-写"中被抹掉（曾致 ARM7 收不到 IPC IRQ）。
        case 0x210: return (size == 4) ? ie[cpu] : (ie[cpu] & 0xFFFF);
        case 0x212: return (ie[cpu] >> 16) & 0xFFFF;
        case 0x214: return (size == 4) ? if_[cpu] : (if_[cpu] & 0xFFFF);
        case 0x216: return (if_[cpu] >> 16) & 0xFFFF;
        case 0x240: case 0x241: case 0x242: case 0x243:
        case 0x244: case 0x245: case 0x246: case 0x247:
            return io[reg];
        default: {
            u8* base = (cpu == 0) ? io : io7;
            static int logCount = 0;
            if (logCount < 40) { LOGI("读未实现 IO: cpu%d 0x%08X size%d PC=0x%08X", cpu, a, size,
                                      (cpu == 0) ? cpu9.r[15] - 4 : cpu7.r[15] - 4); logCount++; }
            return LoadN(base, reg, size);
        }
    }
}

// 读监视包装：命中 [g_rwatchLo,g_rwatchHi) 的 I/O 读记下 PC 与读回值（关键字「读监视」）。
u32 NDS::ReadIO(int cpu, u32 a, int size)
{
    u32 v = ReadIORaw(cpu, a, size);
    // ★ 第 45 轮：同上（与 --watch 同一缺陷）——按「区间重叠」判定，避免漏掉起始地址在区间前、
    //   但读取范围覆盖区间的访问（如 4 字节读 0x04000FFC 覆盖 0x04001000）。
    if (g_rwatchHi > g_rwatchLo && a < g_rwatchHi && (a + (u32)size) > g_rwatchLo && g_rwatchCount < g_rwatchLimit) {
        g_rwatchCount++;
        LOGI("读监视: cpu%d PC=0x%08X 读 0x%08X = 0x%X (size%d)", cpu,
             (cpu ? cpu7.r[15] : cpu9.r[15]) - 4, a, v, size);
    }
    return v;
}

// ★ 第 54 轮：记录一次「窗口/马赛克相关寄存器写入」（见 nds.h 说明）。
//   仅在**可见区**（scanline < 192）写入时标记 winMidFrame —— 那意味着窗口状态在帧内变化，
//   而本渲染器的帧末整体渲染无法表达它（会得到比"不实现窗口"更差的结果）。
void NDS::NoteWinWrite(const char* what, int line)
{
    winWrCnt++;
    if (winWrLine < 0) winWrLine = line;
    if (line < 192) winMidFrame = true;
    static const char* dbg = getenv("HMDS_WIN_DBG");
    if (dbg && *dbg)
        LOGI("窗口写入: 帧=%llu 扫描线=%d %s 首次=%d 本帧计数=%d 可见区改写=%d",
             (unsigned long long)frameCount, line, what, winWrLine, winWrCnt, winMidFrame ? 1 : 0);
}

// ================= ★ 第 55 轮：扫描线级 PPU 寄存器锁存（见 nds.h 说明）=================
// 每帧开头：把"当前（含 VBlank 期间写入的）PPU 寄存器窗口 0x000..0x06F"铺满 192 行。
void NDS::FillLineRegsAll()
{
    for (int y = 0; y < 192; y++) {
        memcpy(lineReg[0][y], io,  kLineRegLen);
        memcpy(lineReg[1][y], ioB, kLineRegLen);
    }
}

// 帧内写入：把本次写入的字节从**当前扫描线**起传播到第 191 行（其后行不变）。
// 说明：只复制 size 个字节（偏移 reg），其余字节保持各行已有值 ⇒ 多次写入可正确叠加。
//       VBlank（scanline>=192）期间写入**不传播** —— 那些值会在下一帧开头由 FillLineRegsAll 统一下发。
void NDS::LatchPPU(int eng, u32 reg, u32 v, int size)
{
    if (scanline < 0 || scanline >= 192) return;
    if (size <= 0 || size > 4) return;
    if (reg >= (u32)kLineRegLen) return;
    if (reg + (u32)size > (u32)kLineRegLen) size = (int)((u32)kLineRegLen - reg);
    u8 nv[4] = { (u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24) };
    u8 (*dst)[kLineRegLen] = lineReg[eng ? 1 : 0];
    for (int y = scanline; y < 192; y++) memcpy(dst[y] + reg, nv, (size_t)size);
}

// ============================ R1582: GE 命令 FIFO ============================
// 写入「打包命令」字。寄存器层只做两件事：
//   1) 0x04000440 区的 GXSTAT 可读位（FIFO 满/空）；
//   2) 其余地址全当命令字送进 FIFO。
// 真实硬件还有 0x04000400 下面的矩阵栈等分散寄存器，本实现统一走 FIFO。
// R1585: 把 geRender 里已累积的顶点全部刷成画面
// R1587: 3D 变换矩阵归一
// R1592: 矩阵栈 push/pop
// R1602: 两盏灯叠加的顶点光强（0..32）
int NDS::GeVertexLight()
{
    if (!geLightOn) return 32;
    s64 nl = 0;
    for (int ax = 0; ax < 3; ax++) nl += (s64)geNormal[ax] * geNormal[ax];
    if (nl == 0) return 32;
    s64 sn = 0;
    while ((sn + 1) * (sn + 1) <= nl) sn++;
    int total = 0;
    const s32* dirs[2] = { geLightDir, geLightDir2 };
    const int nlamp = (geLightCount >= 2) ? 2 : 1;
    for (int L = 0; L < nlamp; L++) {
        s64 dot = 0, ll = 0;
        for (int ax = 0; ax < 3; ax++) {
            dot += (s64)geNormal[ax] * dirs[L][ax];
            ll += (s64)dirs[L][ax] * dirs[L][ax];
        }
        if (ll == 0 || sn == 0) continue;
        s64 sl = 0;
        while ((sl + 1) * (sl + 1) <= ll) sl++;
        int part = 0;
        if (dot > 0) {
            part = (int)((dot * 32) / (sn * sl));
            if (part > 32) part = 32;
        }
        if (nlamp == 2) part /= 2;
        total += part;
    }
    if (total > 32) total = 32;
    if (total < 0) total = 0;
    return total;
}

void NDS::GeMtxPush()
{
    if (geMtxTop + 1 >= 8) return;          // 栈满则丢弃
    for (int i = 0; i < 16; i++) geMtxStack[geMtxTop + 1][i] = geMtx[i];
    geMtxTop++;
}

bool NDS::GeMtxPop()
{
    if (geMtxTop <= 0) return false;        // 基准层不能再弹
    geMtxTop--;
    for (int i = 0; i < 16; i++) geMtx[i] = geMtxStack[geMtxTop][i];
    return true;
}

void NDS::GeMtxIdentity()
{
    for (int i = 0; i < 16; i++) geMtx[i] = 0;
    geMtx[0] = geMtx[5] = geMtx[10] = geMtx[15] = 65536;
    for (int i = 0; i < 16; i++) geMtxStack[geMtxTop][i] = geMtx[i];   // R1592
}

// R1593: 把 geFrame 合成到 2D 屏幕
//   geFrame[i] == 0 ⇒ 透明，保留 dst；否则直接覆盖（alpha 已在光栅阶段处理）。
void NDS::GeComposite2D(unsigned short* dst, int dstW, int dstH)
{
    if (!geCompositeOn || !dst) return;
    const int w = (dstW < 256) ? dstW : 256;
    const int h = (dstH < 192) ? dstH : 192;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const unsigned short c = geFrame[y * 256 + x];
            if (c != 0) dst[y * dstW + x] = c;
        }
    }
}

// R1603: 3D 帧时间统计
void NDS::GeBenchReset()
{
    geBenchNs = 0;
    geBenchFrames = 0;
    geBenchPixels = 0;
}

void NDS::GeFlushAll()
{
    const auto _t0 = std::chrono::steady_clock::now();
    // R1627: \u6df1\u5ea6\u7f13\u51b2\u7684\u6e05\u7406\u5df2\u79fb\u5230 SWAP\uff08\u6bcf\u5e27\u4e00\u6b21\uff09\u3002
    //   \u4e4b\u524d\u6bcf\u6b21 flush \u90fd\u6e05\uff0c\u4e8e\u662f\u4e2d\u9014 flush \u4f1a\u62b9\u6389\u5df2\u753b\u4e09\u89d2\u5f62\u7684\u6df1\u5ea6\uff0c
    //   \u540e\u7eed\u4e09\u89d2\u5f62\u65e0\u6761\u4ef6\u8986\u76d6 \u21d2 **flush \u8fb9\u754c\u4f1a\u6539\u53d8\u753b\u9762**\u3002
    geTriDrawn = 0;
    const int hiScale = NdsGet3DScale();
    int start = 0;
    if (hiScale <= 1) {
        while (start + 3 <= geRender.vcount) {
            const int n = geRender.Flush(start, 256, 192, geFrame, geZbuf);
            if (n > 0) geTriDrawn++;
            start += 3;
        }
    } else {
        uint16_t* hiCol = nullptr;
        s32* hiZ = nullptr;
        int hw = 256 * hiScale;
        int hh = 192 * hiScale;
        extern void NdsAcquireHiRes3D(int scale, uint16_t*& outCol, s32*& outZ, bool clearBuf);
        extern void NdsMarkHiRes3DDirty();
        NdsAcquireHiRes3D(hiScale, hiCol, hiZ, false);
        while (start + 3 <= geRender.vcount) {
            const int n = geRender.Flush(start, hw, hh, hiCol, hiZ);
            if (n > 0) {
                geTriDrawn++;
                NdsMarkHiRes3DDirty();
            }
            start += 3;
        }
        if (hiCol) NdsDownsampleHiRes3D(hiCol, hiScale, geFrame);
    }
    // R1628: \u771f\u6d88\u8d39\u6389\u5df2\u5149\u6805\u5316\u7684\u9876\u70b9\u3002
    //   \u4e4b\u524d\u4e0d\u6e05 vcount\uff0c\u4e0b\u4e00\u6b21 flush \u4f1a\u4ece 0 \u91cd\u753b\u5168\u90e8\u4e09\u89d2\u5f62\uff0c
    //   alpha \u6df7\u5408\u53cd\u590d\u53e0\u52a0 \u21d2 \u753b\u9762\u4e0e flush \u6b21\u6570\u76f8\u5173\u3002
    // R1628: \u53ea\u6d88\u8d39\u5df2\u5149\u6805\u5316\u7684\u90a3 start \u4e2a\u9876\u70b9\uff0c
    //   \u4e0d\u8db3\u4e00\u4e2a\u4e09\u89d2\u5f62\u7684\u6b8b\u7559\u9876\u70b9\u642c\u5230\u961f\u9996\u4fdd\u7559\u3002
    {
        const int left = geRender.vcount - start;
        if (left > 0 && start > 0) {
            for (int i = 0; i < left; i++) {
                const int src = start + i;
                for (int k = 0; k < 4; k++) geRender.vx[i][k] = geRender.vx[src][k];
                geRender.vz[i] = geRender.vz[src];
                geRender.vcol[i] = geRender.vcol[src];
                geRender.vuv[i][0] = geRender.vuv[src][0];
                geRender.vuv[i][1] = geRender.vuv[src][1];
                geRender.vlight[i] = geRender.vlight[src];
                geRender.vfog[i] = geRender.vfog[src];
                geRender.vfogd[i] = geRender.vfogd[src];
                geRender.valpha[i] = geRender.valpha[src];
                geRender.vkey[i] = geRender.vkey[src];
                geRender.voutn[i] = geRender.voutn[src];
                geRender.voutc[i] = geRender.voutc[src];
                geRender.vflt[i] = geRender.vflt[src];
                geRender.vusetex[i] = geRender.vusetex[src];
            }
        }
        geRender.vcount = (left > 0) ? left : 0;
    }
    {
        const auto _t1 = std::chrono::steady_clock::now();
        geBenchNs += (long long)std::chrono::duration_cast<std::chrono::nanoseconds>(_t1 - _t0).count();
        geBenchFrames++;
        geBenchPixels += geTriDrawn;
    }
}

void NDS::GeWrite(u32 off, u32 v, int size)
{
    const u32 reg = off & 0xFFFu;
    // R1585: 按写入宽度截断（寄存器宽度语义）
    if (size == 1) v &= 0xFFu;
    else if (size == 2) v &= 0xFFFFu;
    if (reg == 0x600) {                       // R1858: 真机 GXSTAT (0x04000600)
        geGxStat = (geGxStat & ~0xC0000000u) | (v & 0xC0000000u);
        const u32 irqMode = (geGxStat >> 30) & 3u;
        if (irqMode == 1u || irqMode == 2u) RaiseIRQ(0, 1u << 21);
        return;
    }
    // R1859: 商业 ROM(>256KB) 写 0x04000400..0x040005FC（含 0x440=真机 MTX_MODE！）全部交给真机硬件 3D 引擎；
    // 合成 3D 考卷与小体量样本夹具（≤256KB）继续走 0x440/0x444 既有验证路径。
    if (!rom.empty() && rom.size() > 0x40000u) {
        nds3d::WriteGe(reg, v, size);
        return;
    }
    // R1626: 每个 0x444 写入都记一次指纹（0x440/0x600 GXSTAT 不算）
    if (reg != 0x440 && reg != 0x600) {
        geTraceHash = (geTraceHash ^ (u32)v) * 16777619u;
        geTraceCount++;
    }
    if (reg == 0x440) {                       // 合成考卷 GXSTAT
        geGxStat = v;
        return;
    }
    if (reg != 0x444) return;
    // R1583: 0x444 = GXFIFO 命令推入端口（不能直接 return）
    // R1583: 顶点累积到 geRender
    {
        const u32 op = (v >> 16) & 0xFFu;
        const u32 cnt = v & 0xFFFFu;
        // R1594: 光照
        // R1602: 先看是不是在收参，再看命令字
        if (geLightVecStage >= 1 && geLightVecStage <= 3) {
            s32* dst = (geLightCount >= 1) ? geLightDir2 : geLightDir;
            dst[geLightVecStage - 1] = (s32)v;
            geLightVecStage++;
            if (geLightVecStage > 3) {
                geLightVecStage = 0;
                geLightOn = true;
                geLightCount++;
            }
            geFifo.Write(v);
            return;
        }
        if (cnt > 0 && op == (u32)GE_LIGHT_VECTOR) { geLightVecStage = 1; geFifo.Write(v); return; }
        if (cnt > 0 && op == (u32)GE_NORMAL) { geNormalStage = 1; geFifo.Write(v); return; }
        if (geNormalStage >= 1 && geNormalStage <= 3) {
            geNormal[geNormalStage - 1] = (s32)v;
            geNormalStage++;
            if (geNormalStage > 3) geNormalStage = 0;
            geFifo.Write(v);
            return;
        }
        // R1592: 矩阵栈
        if (op == (u32)GE_MTX_PUSH && cnt == 0) { GeMtxPush(); geFifo.Write(v); return; }
        if (cnt > 0 && op == (u32)GE_MTX_POP) { GeMtxPop(); geFifo.Write(v); return; }
        // R1601: 纹理过滤（0 = 最近邻，1 = 双线性）
        if (cnt > 0 && op == (u32)GE_TEXFILTER) { geTexFilterStage = 1; geFifo.Write(v); return; }
        if (geTexFilterStage == 1) {
            geTexFilter = (int)(v & 1u);
            geRender.texFilter = geTexFilter;
            geTexFilterStage = 0;
            geFifo.Write(v);
            return;
        }
        // R1600: 卡通描边（参数 = N，0 = 关）
        if (cnt > 0 && op == (u32)GE_OUTLINE) { geOutlineStage = 1; geFifo.Write(v); return; }
        if (geOutlineStage == 1) {
            geOutlineN = (int)(v & 0xFFu);
            geOutlineColor = (unsigned short)((v >> 16) & 0x7FFFu);
            geRender.outlineN = geOutlineN;
            geRender.outlineColor = geOutlineColor;
            geOutlineStage = 0;
            geFifo.Write(v);
            return;
        }
        // R1598: 色键
        if (cnt > 0 && op == (u32)GE_COLOR_KEY) { geColorKeyStage = 1; geFifo.Write(v); return; }
        if (geColorKeyStage == 1) {
            geColorKey = (unsigned short)(v & 0x7FFFu);
            geRender.colorKey = geColorKey;   // R1598: 必须同步（T66b 抓到）
            geColorKeyStage = 0;
            geFifo.Write(v);
            return;
        }
        // R1591: 多边形属性（bit0-4 = alpha）
        if (cnt > 0 && op == (u32)GE_POLYGON_ATTR) { gePolyStage = 1; geFifo.Write(v); return; }
        if (gePolyStage == 1) {
            gePolyAlpha = (int)(v & 0x1Fu);
            geRender.polyAlpha = gePolyAlpha;
            gePolyStage = 0;
            geFifo.Write(v);
            return;
        }
        // R1590: 雾
        if (cnt > 0 && op == (u32)GE_FOG_COLOR) { geFogStage = 1; geFifo.Write(v); return; }
        if (cnt > 0 && op == (u32)GE_FOG_OFFSET) { geFogStage = 2; geFifo.Write(v); return; }
        if (geFogStage == 1) {
            geFogColor = (unsigned short)(v & 0x7FFFu);
            geRender.fogColor = geFogColor;
            geFogStage = 0;
            geFifo.Write(v);
            return;
        }
        if (geFogStage == 2) {
            geFogDensity = (int)(v & 0x1Fu);
            geRender.fogDensity = geFogDensity;
            geFogStage = 0;
            geFifo.Write(v);
            return;
        }
        // R1588: 纹理
        if (cnt > 0 && op == (u32)GE_TEXIMAGE) {
            // R1588: 随后跟 16 个纹素字（4 字节/字 = 64 字节 = 8x8 8bpp）
            geTexLoading = true;
            geTexParams = 0;
            geFifo.Write(v);
            return;
        }
        if (geTexLoading) {
            const int base = geTexParams * 4;
            for (int b = 0; b < 4; b++) {
                if (base + b < 64) geTex[base + b] = (unsigned char)((v >> (b * 8)) & 0xFF);
            }
            geTexParams++;
            if (geTexParams >= 16) {
                geTexLoading = false;
                geTexParams = 0;
                geTexOn = true;
                geRender.useTex = true;
                geRender.tex = geTex;
                geRender.texPal = geTexPal;
            }
            geFifo.Write(v);
            return;
        }
        if (cnt > 0 && op == (u32)GE_TEXCOORD) {
            geTexCoordStage = 1;
            geFifo.Write(v);
            return;
        }
        if (geTexCoordStage == 1) { geTexU = (s32)v; geTexCoordStage = 2; geFifo.Write(v); return; }
        if (geTexCoordStage == 2) {
            geTexV = (s32)v; geTexCoordStage = 0;
            geVtxU = geTexU; geVtxV = geTexV;
            geFifo.Write(v);
            return;
        }
        // R1587: 矩阵相关
        if (cnt > 0 && op == (u32)GE_MTX_IDENTITY) { GeMtxIdentity(); geFifo.Write(v); return; }
        if (cnt > 0 && op == (u32)GE_MTX_LOAD_4x4) {
            geMtxLoading = true; geMtxParams = 0;
            geFifo.Write(v);
            return;
        }
        if (geMtxLoading) {
            if (geMtxParams < 16) geMtx[geMtxParams] = (s32)v;
            geMtxParams++;
            if (geMtxParams >= 16) {
                geMtxLoading = false;
                geMtxParams = 0;
                // R1592: 写完后同步到栈当前层，否则 pop 回来是旧值
                for (int i = 0; i < 16; i++) geMtxStack[geMtxTop][i] = geMtx[i];
            }
            geFifo.Write(v);
            return;
        }
        if (cnt > 0 && op == (u32)GE_COLOR) { geColorStage = 1; geFifo.Write(v); return; }
        if (geColorStage == 1) {
            geColorStage = 0;
            geRender.color = (unsigned short)(v & 0x7FFFu);
            geFifo.Write(v);
            return;
        }
        // R1586: VTX_16 的 paramCount 决定是 2 个（x,y）还是 3 个（x,y,z）参数
        if (cnt > 0 && op == (u32)GE_VTX_16) {
            geVtxStage = 1;
            geVtxWantZ = (cnt >= 3);
            geFifo.Write(v);
            return;
        }
        if (geVtxStage == 1) { geVtxX = (s32)v; geVtxStage = 2; geFifo.Write(v); return; }
        if (geVtxStage == 2) {
            geVtxY = (s32)v;
            if (geVtxWantZ) { geVtxStage = 3; geFifo.Write(v); return; }
            geVtxStage = 0;
            {
                // R1587: 用 geMtx 变换 (x,y,z,1)
                const s64 in[4] = { geVtxX, geVtxY, 0, 65536 };
                s64 out[4];
                for (int r = 0; r < 4; r++) {
                    s64 acc = 0;
                    for (int cc = 0; cc < 4; cc++) acc += (s64)geMtx[r * 4 + cc] * in[cc];
                    out[r] = acc >> 16;
                }
                geRender.AddVertex((s32)out[0], (s32)out[1], (s32)out[2]);
                if (geRender.vcount > 0) {
                    geRender.vuv[geRender.vcount - 1][0] = geVtxU;
                    geRender.vuv[geRender.vcount - 1][1] = geVtxV;
                    // R1594: 计算法线点积 ⇒ 光强
                    int li = GeVertexLight();   // R1602: 两盏灯
                    geRender.vlight[geRender.vcount - 1] = li;
                }
            }
            geFifo.Write(v);
            return;
        }
        if (geVtxStage == 3) {
            geVtxZ = (s32)v; geVtxStage = 0;
            {
                const s64 in[4] = { geVtxX, geVtxY, geVtxZ, 65536 };
                s64 out[4];
                for (int r = 0; r < 4; r++) {
                    s64 acc = 0;
                    for (int cc = 0; cc < 4; cc++) acc += (s64)geMtx[r * 4 + cc] * in[cc];
                    out[r] = acc >> 16;
                }
                geRender.AddVertex((s32)out[0], (s32)out[1], (s32)out[2]);
                if (geRender.vcount > 0) {
                    geRender.vuv[geRender.vcount - 1][0] = geVtxU;
                    geRender.vuv[geRender.vcount - 1][1] = geVtxV;
                    // R1594: 计算法线点积 ⇒ 光强
                    int li = GeVertexLight();   // R1602: 两盏灯
                    geRender.vlight[geRender.vcount - 1] = li;
                }
            }
            geFifo.Write(v);
            return;
        }
    }
    // R1639: \u4fdd\u7559\u6a21\u5f0f \u2014\u2014 END_VTXS \u65f6\u6309 primType \u4e00\u6b21\u6027\u63d0\u4ea4\uff08\u5f00\u5173\u9ed8\u8ba4\u5173\uff09
    if (geRender.retained && (((v >> 16) & 0xFFu) == (u32)GE_END_VTXS)) {
        const int hiScale = NdsGet3DScale();
        if (hiScale <= 1) {
            geRender.EndPrim(geFifo.primType, 256, 192, geFrame, geZbuf);
        } else {
            uint16_t* hiCol = nullptr;
            s32* hiZ = nullptr;
            extern void NdsAcquireHiRes3D(int scale, uint16_t*& outCol, s32*& outZ, bool clearBuf);
            extern void NdsMarkHiRes3DDirty();
            NdsAcquireHiRes3D(hiScale, hiCol, hiZ, false);
            if (geRender.EndPrim(geFifo.primType, 256 * hiScale, 192 * hiScale, hiCol, hiZ) > 0) {
                NdsMarkHiRes3DDirty();
            }
            if (hiCol) NdsDownsampleHiRes3D(hiCol, hiScale, geFrame);
        }
    }

    // R1585: SWAP_BUFFERS ⇒ 把顶点刷成画面
    {
        static int gePrevSwaps = 0;
        const int before = geFifo.swaps;
        geFifo.Write(v);
        if (geFifo.swaps != before) {
            // R1627: \u5e27\u7ea7\u6e05\u6df1\u5ea6\uff08\u4e0e\u771f\u5b9e\u786c\u4ef6\u4e00\u81f4\uff09
            for (int i = 0; i < 256 * 192; i++) geZbuf[i] = 1 << 30;
            const int hiScale = NdsGet3DScale();
            if (hiScale > 1) {
                uint16_t* hiCol = nullptr;
                s32* hiZ = nullptr;
                extern void NdsAcquireHiRes3D(int scale, uint16_t*& outCol, s32*& outZ, bool clearBuf);
                NdsAcquireHiRes3D(hiScale, hiCol, hiZ, true);
            }
            GeFlushAll();
            gePrevSwaps = geFifo.swaps;
        }
        return;
    }
}

u32 NDS::GeRead(u32 off, int size)
{
    const u32 reg = off & 0xFFFu;
    if (reg == 0x440) {
        // bit0 = 已启动，bit1 = FIFO 不空，bit2 = FIFO 不满（本实现总不满）
        const u32 st = 1u | (geFifo.pendingLeft > 0 ? 2u : 0u) | 4u;
        // R1582: 按实际读宽截断（寄存器宽度语义）
        if (size == 1) return st & 0xFFu;
        if (size == 2) return st & 0xFFFFu;
        return st;
    }
    if (reg >= 0x600 && reg < 0x700) {
        // R1859: 真机 GXSTAT / RAM_COUNT / POS_RESULT / VEC_RESULT / CLIPMTX_RESULT / VECMTX_RESULT
        return nds3d::ReadGe(reg, size, geGxStat);
    }
    return 0;
}

void NDS::WriteIO(int cpu, u32 a, u32 v, int size)
{
    u32 reg = a & 0xFFF;
    // R1582/1583: ARM9 0x04000400-0x040006FF = 3D 引擎寄存器
    if (cpu == 0 && (a & 0xFFF0000u) == 0x04000000u && reg >= 0x400 && reg < 0x700) {
        GeWrite(reg, v, size);
        return;
    }
    // R1859/R1862: 同步捕获 ARM9 3D 渲染控制寄存器（DISP3DCNT 0x060 / EDGE 0x330-0x33F / ALPHA 0x340 / CLEAR 0x350-0x354 / FOG 0x358-0x37F / TOON 0x380-0x3BF）
    if (cpu == 0 && (a & 0xFFF0000u) == 0x04000000u &&
        (reg == 0x060u || reg == 0x061u || (reg >= 0x330u && reg < 0x3C0u))) {
        nds3d::WriteRenderReg(reg, v, size);
    }
    if (ioHistOn && ((a & 0xFFF0000u) == 0x04000000u)) ioWriteHist[cpu][reg]++;
    // ★ R1852 修正：ARM9 POWCNT1 位于 0x04000304/05（此前误写 0x204=EXMEMCNT）—— bit15（显示交换）变化时记录（HMDS_POWCNT_DBG=1 门控）。
    if (cpu == 0 && (reg == 0x304 || reg == 0x305)) {
        static const char* pcDbgEv = getenv("HMDS_POWCNT_DBG");
        if (pcDbgEv && *pcDbgEv) {
            u8* pb = io;
            u16 cur16 = (u16)(pb[0x304] | (pb[0x305] << 8));      // 尚未落盘的旧值
            if (reg == 0x304) cur16 = (u16)((size >= 2) ? v : ((cur16 & 0xFF00u) | (v & 0xFF)));
            else            cur16 = (u16)((cur16 & 0x00FFu) | ((v & 0xFF) << 8));
            static int pcPrev15 = -1;
            int b15 = (int)((cur16 >> 15) & 1);
            if (b15 != pcPrev15) { pcPrev15 = b15;
                CPU<BusView>& c = cpu9;
                LOGI("DisplaySwap: bit15 → %d（值=0x%04X 帧=%llu PC=0x%08X cpu%d）", b15, cur16,
                     (unsigned long long)frameCount, c.r[15] - ((c.r[15] & 1) ? 2 : 4), cpu);
            }
        }
    }
    if ((a & 0xFFF0000u) == 0x04100000u) {       // 同上：窗口常量必须 8 位
        if (reg == 0x000) return;                 // 接收寄存器只读
        if (reg == 0x010) return;
        return;
    }
    // ★ 第 54 轮：窗口块（0x40-0x4D = WIN0H/V、WIN1H/V、WININ、WINOUT、MOSAIC）与
    //   DISPCNT 位12-15（OBJ 使能 + WIN0/WIN1/OBJ 窗口使能）的写入 ⇒ 交给帧内变化跟踪。
    if (cpu == 0 && (a & 0xFFF0000u) == 0x04000000u) {
        // ★ 第 55 轮：扫描线级 PPU 寄存器锁存（渲染器逐行取值用）
        if (LineLatchWanted() && IsLatchedPPUReg(reg)) LatchPPU(0, reg, v, size);
        if (reg >= 0x040 && reg <= 0x04D) {
            NoteWinWrite("窗口/马赛克块", scanline);
        } else if (reg < 0x004) {
            u32 old = (u32)io[0] | ((u32)io[1] << 8) | ((u32)io[2] << 16) | ((u32)io[3] << 24);
            u32 msk = (size >= 4) ? 0xFFFFFFFFu : (((size == 2) ? 0xFFFFu : 0xFFu) << (reg * 8));   // 本次写入覆盖的位
            u32 nw = (old & ~msk) | ((v << (reg * 8)) & msk);
            if ((old ^ nw) & 0xF000u) NoteWinWrite("DISPCNT 位12-15(窗口/OBJ 使能)", scanline);
        }
    }

    u8* base = (cpu == 0) ? io : io7;
    // SPU（0x04000400-0x040004FF）★ 第 26 轮：写 CNT 的 bit31 = 启动通道（见 SpuWrite）
    if (reg >= 0x400 && reg < 0x500) { SpuWrite(reg, v, size); return; }
    switch (reg) {
        // RTC（0x04000138，ARM7 专用）：位操作串行总线。第 25 轮新增。
        // bit0=数据、bit1=时钟、bit2=片选、bit4=方向；命令/数据字节 LSB 先行。
        case 0x138: RtcWrite(size == 1 ? (u16)((rtcIO & 0xFF00) | (v & 0xFF)) : (u16)v); return;
        // ---- ARM9 数学单元（0x04000280-0x040002BF）★ 第 25 轮新增 ----
        case 0x280: case 0x284: case 0x288: case 0x28C:
            divCnt = (u16)v; DivDone(); return;                       // DIVCNT
        case 0x290: divNumer[0] = v; DivDone(); return;
        case 0x294: divNumer[1] = v; DivDone(); return;
        case 0x298: divDenom[0] = v; DivDone(); return;
        case 0x29C: divDenom[1] = v; DivDone(); return;
        case 0x2B0: sqrtCnt = (u16)v; SqrtDone(); return;             // SQRTCNT
        case 0x2B8: sqrtVal[0] = v; SqrtDone(); return;
        case 0x2BC: sqrtVal[1] = v; SqrtDone(); return;
        // ---- 显示状态 ----
        case 0x004: {                       // DISPSTAT：位3-5=中断使能，位8-15=VCount 比较值可写
            // 第 21 轮：补上位8-15。旧实现只保留 0x0038，导致"VCount 匹配"永远不可能命中，
            // 且读回的位8-15 恒为 0（真机应回读游戏写入的比较值）。
            bool engB = (a & 0x00001000u) != 0;
            dispstatEn[cpu & 1][engB ? 1 : 0] = (u16)(v & 0xFF38u);   // ★ 第 34 轮：按 CPU 独立
            return;
        }
        // ---- VRAM bank 控制（第 22 轮：真正实现重映射）----
        // 寄存器 → bank 编号：0x240=A … 0x246=G，0x247 未使用，0x248=H，0x249=I（与 melonDS 一致）。
        // 写后必须重建 vramMap[]，否则 0x06000000 窗口读到的仍是上一份映射。
        case 0x240: case 0x241: case 0x242: case 0x243: case 0x244:
        case 0x245: case 0x246: case 0x248: case 0x249: {
            static const int bankOf[10] = { 0, 1, 2, 3, 4, 5, 6, -1, 7, 8 };
            int first = (int)reg - 0x240;
            for (int k = 0; k < (int)size && first + k < 10; k++) {
                int b = bankOf[first + k];
                if (b >= 0) vramCnt[b] = (u8)(v >> (k * 8));
            }
            StoreN(base, reg, v, size);
            RemapVRAM();
            return;
        }
        // ---- 定时器 ----
        case 0x100: case 0x102: case 0x104: case 0x106:
        case 0x108: case 0x10A: case 0x10C: case 0x10E: {
            int t = (reg - 0x100) / 4;
            bool hi = (reg & 2) != 0;
            Timer& tm = timers[cpu][t];
            if (!hi) {
                tm.reload = (u16)v;
                StoreN(base, reg, v, size);
                if (tm.enable) tm.counter = (u16)v;
            } else {
                u16 ctrl = (u16)v;
                tm.reload = *(u16*)&base[0x100 + t*4];
                if (ctrl & 0x80) {
                    tm.prescaler = (ctrl & 3) == 0 ? 1 : ((ctrl & 3) == 1 ? 64 : ((ctrl & 3) == 2 ? 256 : 1024));
                    tm.irq = (ctrl & 0x40) != 0;
                    tm.cascade = (t > 0) && ((ctrl & 0x04) != 0);      // ★ R1392：级联（定时器 0 无前驱）
                    if (!tm.enable) { tm.counter = tm.reload; tm.sub = 0; tm.enable = true; }
                } else {
                    tm.enable = false; tm.counter = tm.reload;
                }
                SyncTimerMask(cpu);
                StoreN(base, reg, v, size);
            }
            return;
        }
        // ---- IPC ----
        case 0x180: {                       // IPCSYNC
            // 位 0-3：对方发来的数据（只读）；位 8-11：本机发送数据；位 13：向对方发 IRQ；位 14：允许对方发来的 IRQ
            int other = 1 - cpu;
            u16 data = (u16)((v >> 8) & 0x000Fu);
            ipcSync[cpu]   = (u16)((ipcSync[cpu] & 0xB0FFu) | (data << 8) | (v & 0x4000u));
            ipcSync[other] = (u16)((ipcSync[other] & 0xFFF0u) | data);
            if ((v & 0x2000u) && (ipcSync[other] & 0x4000u))
                RaiseIRQ(other, 1u << 16);   // IPCSYNC 中断
            static int lgS = 0;
            static u16 lastLog[2] = {0xFFFF, 0xFFFF};
            if (lastLog[cpu] != (u16)v && lgS < 200) {
                lastLog[cpu] = (u16)v; lgS++;
                LOGI("IPCSYNC 写: cpu%d 值=0x%04X 数据=%X PC=0x%08X", cpu, v, data,
                     (cpu == 0) ? cpu9.r[15] - 4 : cpu7.r[15] - 4);
            }
            return;
        }
        case 0x184: {                       // IPCFIFOCNT
            int other = 1 - cpu;
            u16 old = ipcFifoCtrl[cpu];
            if (v & 0x4000) ipcFifoCtrl[cpu] &= ~0x4000u;       // 写 1 清错误标志
            if (v & 0x0008) fifoCount[cpu] = 0;                 // 清空发送队列
            ipcFifoCtrl[cpu] = (u16)((v & 0x8404u) | (ipcFifoCtrl[cpu] & 0x4000u));
            if ((v & 0x0004) && !(old & 0x0004) && fifoCount[cpu] == 0) RaiseIRQ(cpu, 1u << 17);
            if ((v & 0x0400) && !(old & 0x0400) && fifoCount[other] > 0) RaiseIRQ(cpu, 1u << 18);
            return;
        }
        case 0x188: {                       // IPCFIFOSEND
            int other = 1 - cpu;
            ipcSendCnt[cpu]++;
            if (g_ipcFifoLog)
                LOGI("FIFO 发: cpu%d 值=0x%08X PC=0x%08X (使能=%d 队列=%d)",
                     cpu, v, (cpu ? cpu7.r[15] : cpu9.r[15]) - 4, (ipcFifoCtrl[cpu] & 0x8000) ? 1 : 0, fifoCount[cpu]);
            if (!(ipcFifoCtrl[cpu] & 0x8000)) { ipcSendOffCnt[cpu]++; return; }
            if (fifoCount[cpu] >= 16) { ipcFifoCtrl[cpu] |= 0x4000; ipcSendErrCnt[cpu]++; return; }
            const bool wasEmpty = (fifoCount[cpu] == 0);
            fifo[cpu][fifoCount[cpu]++] = v;
            if (wasEmpty && (ipcFifoCtrl[other] & 0x0400)) RaiseIRQ(other, 1u << 18);
            // Send-empty IRQ is raised when the receiver drains the final word.
            return;
        }
        // ---- 卡带 AUXSPI / ROMCTRL / 命令缓冲 ----
        // ★ 第 66 轮：卡带 AUX SPI —— **与固件 SPI（0x1C0/0x1C2）是两条独立总线**。
        //   旧写法把 AUXSPIDATA 的字节送进 `SPITransfer()`（那条总线按 `SPICNT[0x1C0]` 的从设备号分发，
        //   即固件 Flash / 触摸屏 / 电源管理）⇒ 存档芯片**从未收到任何字节**。本轮分开处理。
        case 0x1A0: {                                    // AUXSPICNT：bit15 使能、bit13 保持片选
            StoreN(base, reg, v, size);
            const u16 cnt = *(u16*)&base[0x1A0];
            // 仅在总线禁用(bit15=0)时复位；清 bit13(hold=0) 后需等最后一次 AUXSPIDATA 传输完成再释放片选
            if (!(cnt & 0x8000)) SaveAuxSelect((int)cnt);
            return;
        }
        case 0x1A2: {                                    // AUXSPIDATA：每次写入 = 一次 8 位传输
            StoreN(base, reg, v, size);
            u16 cnt = *(u16*)&base[0x1A0];
            if (cnt & 0x8000) {
                u8 in = 0xFF;
                SaveAuxTransfer((u8)v, &in);
                base[0x1A2] = in;                        // 收到的字节从 AUXSPIDATA 读回
                if (!(cnt & 0x2000)) {                   // bit13=0 ⇒ 本次为最后一字节 ⇒ 传输完成后无条件释放片选
                    saveHoldPrev = true;
                    SaveAuxSelect((int)cnt);
                } else {
                    saveHoldPrev = true;
                }
            } else saveXferDisabled++;                   // 未使能（bit15=0）：字节被丢弃
            return;
        }
        case 0x1A4: case 0x1A6: {
            StoreN(base, reg, v, size);
            HandleRomCnt(cpu, *(u32*)&base[0x1A4]);
            return;
        }
        case 0x1A8: case 0x1A9: case 0x1AA: case 0x1AB:
        case 0x1AC: case 0x1AD: case 0x1AE: case 0x1AF: {
            // 命令缓冲存“内存镜像”：游戏用 STRB 按大端命令格式（命令字节 + 4 字节地址）逐字节写入
            int ofs = (int)reg - 0x1A8;
            for (int i = 0; i < size && ofs + i < 8; i++) cardCmd[ofs + i] = (u8)(v >> (8 * i));
            return;
        }
        // ---- 主 SPI（固件/触摸屏/电源）----
        case 0x1C0:
            StoreN(base, reg, v, size);
            {
                static int scLog = 0;
                if (scLog < 40) { scLog++; LOGI("SPICNT写: cpu%d 值=0x%04X PC=0x%08X",
                    cpu, (u16)v, (cpu ? cpu7.r[15] : cpu9.r[15]) - 4); }
            }
            // 位15=总线使能：清零才释放片选、复位从设备状态机。
            // 注意：**不能**在位11 清零时复位——游戏（模块 0x027D4AB8）的 flash 读事务
            // 顺序是：0x8900 → 命令+地址 → 循环读 len-1 字节 → 写 0x8100 → **再补一次
            // 传输读最后 1 字节**（该字节是 CRC 高字节！）。若在 0x8100 处复位，最后
            // 一字节会返回 0x00，导致设置条目 CRC 校验失败、ARM9 引导等待永远不满足。
            if (!((u16)v & 0x8000)) SPIReset(cpu);
            return;
        case 0x1C2: {
            u8 in = 0xFF;
            SPITransfer(cpu, (u8)v, &in);
            spiOut = in;
            base[0x1C2] = in;
            return;
        }
        case 0x208:
            ime[cpu] = v & 1;
            if (g_irqLog) LOGI("IME 写: cpu%d = %u PC=0x%08X", cpu, ime[cpu], (cpu ? cpu7.r[15] : cpu9.r[15]) - 4);
            UpdateIRQ(cpu);
            return;
        case 0x210: {
            // 32 位写必须整字存入（含位 16-23 的 IPC 接收 bit18 等；内核 IntrEnable 即如此写 IE）
            const u32 oldIe = ie[cpu];
            if (size == 4) ie[cpu] = v;
            else ie[cpu] = (ie[cpu] & 0xFFFF0000u) | (v & 0xFFFF);
            if (g_irqLog) LOGI("IE 写: cpu%d 低=0x%04X PC=0x%08X", cpu, v & 0xFFFF, (cpu ? cpu7.r[15] : cpu9.r[15]) - 4);
            // R1858: 仅在 IE bit21 0->1 上升沿触发一次 GXFIFO IRQ，防止 OS_IrqHandler 恢复 IE 时风暴递归
            if (cpu == 0 && !(oldIe & (1u << 21)) && (ie[0] & (1u << 21))) {
                const u32 gxm = (geGxStat >> 30) & 3u;
                if (gxm == 1u || gxm == 2u) RaiseIRQ(0, 1u << 21);
            }
            UpdateIRQ(cpu); return;
        }
        case 0x212: {
            const u32 oldIe = ie[cpu];
            ie[cpu] = (ie[cpu] & 0xFFFFu) | ((v & 0xFFFF) << 16);
            if (g_irqLog) LOGI("IE 写: cpu%d 高=0x%04X PC=0x%08X", cpu, v & 0xFFFF, (cpu ? cpu7.r[15] : cpu9.r[15]) - 4);
            if (cpu == 0 && !(oldIe & (1u << 21)) && (ie[0] & (1u << 21))) {
                const u32 gxm = (geGxStat >> 30) & 3u;
                if (gxm == 1u || gxm == 2u) RaiseIRQ(0, 1u << 21);
            }
            UpdateIRQ(cpu); return;
        }
        case 0x214: 
            // 32 位写整字清标志（内核清 IF bit18 即 STR 单字 0x40000）
            if (g_irqLog) LOGI("IF 清: cpu%d 值=0x%04X (旧IF=0x%04X) PC=0x%08X", cpu, v & 0xFFFF, if_[cpu] & 0xFFFF, (cpu ? cpu7.r[15] : cpu9.r[15]) - 4);
            if_[cpu] &= ~((size == 4) ? v : (v & 0xFFFF)); UpdateIRQ(cpu); return;
        case 0x216: if_[cpu] &= ~((v & 0xFFFF) << 16); UpdateIRQ(cpu); return;
        case 0x247:                          // WRAMCNT（注意：不是 VRAM bank，0x247 无对应 bank）
            StoreN(base, reg, v, size);
            SetWRAMCnt(v);
            return;
        default: {
            // DMA 通道（每通道 12 字节，从 0xB0 起）
            if (reg >= 0xB0 && reg < 0xE0) {
                StoreN(base, reg, v, size);
                int ch = (reg - 0xB0) / 12;
                u32 ctrl = *(u32*)&base[0xB0 + ch*12 + 8];
                if ((ctrl & (1u << 31)) && (reg == (u32)(0xB0 + ch*12 + 8) || reg == (u32)(0xB0 + ch*12 + 10))) {
                    // ARM9 启动时机为 bits 27..29（0=立即,1=VBlank,2=HBlank,5=Slot1卡带,7=GXFIFO）；ARM7 为 bits 28..29（0=立即,1=VBlank,2=卡带）
                    u32 mode = (cpu == 0) ? ((ctrl >> 27) & 7u) : ((ctrl >> 28) & 3u);
                    static int dmaCfgCnt = 0;
                    if (dmaCfgCnt < 40) {
                        LOGI("DMA配置 cpu%d ch%d 模式=%d 0x%08X->0x%08X cnt=%d位 词数=%u",
                             cpu, ch, (int)mode, *(u32*)&base[0xB0+ch*12], *(u32*)&base[0xB0+ch*12+4],
                             (ctrl & (1u<<26)) ? 32 : 16, ctrl & 0x1FFFFF);
                        dmaCfgCnt++;
                    }
                    if (mode == 0 || (cpu == 0 && mode == 7)) {
                        DMAStart(cpu, ch);
                        if (cpu == 0 && mode == 7) {
                            const u32 gxm = (geGxStat >> 30) & 3u;
                            if (gxm == 1u || gxm == 2u) RaiseIRQ(0, 1u << 21);
                        }
                    }
                    else if ((cpu == 0 && mode == 5) || (cpu == 1 && mode == 2)) DMATriggerCart(cpu);
                }
                return;
            }
            static int logCount = 0;
            if (logCount < 60) { LOGI("写未实现 IO: cpu%d 0x%08X = 0x%X size%d", cpu, a, v, size); logCount++; }
            StoreN(base, reg, v, size);
            return;
        }
    }
}

// ============================ SPU（0x04000400-0x040004FF）★ 第 26 轮 ============================
// 通道块 = 16 字节，ch = (reg - 0x400) >> 4（0x400-0x40F 就是 ch0 的块，忙位查询同样覆盖 ch=0）。
// 已实测的块内偏移：+0 = 32 位 CNT、+4 = 32 位源地址（指向主存）、+8/+A = 16 位定时/循环、+C = 32 位。
// ★ 核心语义（本函数存在的理由）：CNT 的 **bit31 = start/忙位**。
//   ARM7 忙位查询 `0x037FE7B0` = `LDRB r0,[0x04000400+ch*16+3]; ANDS r0,r0,#0x80`；
//   启动通道 = `STRB 0xC8` 到同一字节（bit7=1）。真机播放结束会自动清 0；
//   本模拟器原先落到默认分支"原样存回" ⇒ bit31 永远是 1 ⇒ 驱动认为 16 个通道永久忙。
//   这里：写 CNT 且 bit31 被置 1 时启动忙计时；读出时用忙计时回填 bit31；忙计时到期自动清 0。
// 忙时长默认 32768 个 ARM7 周期（约 1/17 帧），可用环境变量 HMDS_SPU_BUSY 覆盖（A/B 实验）。
static u32 SpuBusyDefault()
{
    static u32 v = 0;
    if (!v) {
        const char* e = getenv("HMDS_SPU_BUSY");
        v = (e && *e) ? (u32)strtoul(e, nullptr, 0) : 0x8000u;
        if (!v) v = 0x8000u;
    }
    return v;
}

void NDS::SpuWrite(u32 reg, u32 v, int size)
{
    int ch = (int)((reg - 0x400u) >> 4);
    int off = (int)(reg & 0xFu);
    if (ch < 0 || ch > 15) return;
    u8* b = spuChBlk[ch];
    StoreN(b, off, v, size);
    // start 位只可能出现在 CNT（+0..+3）内
    if (off <= 3 && off + size > 3) {
        u32 cnt = LoadN(b, 0, 4);
        if (cnt & 0x80000000u) {
            spuChBusy[ch] = SpuBusyDefault();     // ★ 启动（真机此处会自清）
            spuStartCnt++;
            memset(b, 0, 4);                      // 重存 CNT 低 31 位
            StoreN(b, 0, cnt & 0x7FFFFFFFu, 4);
            SpuChanInit(ch);                      // ★ 第 60 轮：同步启动采样播放（不影响忙位时序）
            return;
        }
        memset(b, 0, 4);                          // 重存 CNT 低 31 位
        StoreN(b, 0, cnt & 0x7FFFFFFFu, 4);
    }
}

// ================= ★★★ 第 60 轮：SPU 采样合成 + 混音 =================
// 采样数据读（主存 / 共享 WRAM / ARM7 WRAM；其它地址退回 CPU 读路径）
u8 NDS::SpuMemRead(u32 a)
{
    if (a >= 0x02000000u && a < 0x02400000u) return mainRAM[(a - 0x02000000u) & 0x3FFFFFu];
    if (a >= 0x03000000u && a < 0x03008000u) return wramShared[(a - 0x03000000u) & 0x7FFFu];
    if (a >= 0x03800000u && a < 0x03810000u) return wram7[(a - 0x03800000u) & 0xFFFFu];
    return (u8)(ReadMem(0, a, 1) & 0xFF);
}

static const int kImaStep[89] = {
    7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,
    130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,
    1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,
    5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,
    27086,29794,32767 };
static const int kImaIdx[16] = { -1,-1,-1,-1,2,4,6,8,-1,-1,-1,-1,2,4,6,8 };

// 按当前寄存器启动一个通道的播放（在 CNT 写入、位31=1 时调用；忙位时序不受影响）
void NDS::SpuChanInit(int ch)
{
    u8* b = spuChBlk[ch];
    u32 cnt = LoadN(b, 0, 4);
    SpuChan& c = spuChan[ch];
    c.pos = 0; c.acc = 0; c.last = 0; c.adpcmHigh = false;
    int fmt = (int)((cnt >> 24) & 7);
    c.isAdpcm = (fmt == 2);
    if (c.isAdpcm) {
        u32 sad = LoadN(b, 4, 4);
        c.adpcmHeader = SpuMemRead(sad) | (SpuMemRead(sad + 1) << 8) | (SpuMemRead(sad + 2) << 16) | (SpuMemRead(sad + 3) << 24);
        c.adpcmIndex = (c.adpcmHeader >> 4) & 0x7F;
        if (c.adpcmIndex > 0x30) c.adpcmIndex = 0x30;
        c.adpcmPred = (s16)((c.adpcmHeader >> 8) & 0xFFFF);
        c.pos = 4;
    }
    // 初始播放位置 PNT（若游戏写过；本作实测写过 +0xA）
    u32 pnt = LoadN(b, 0xA, 2);
    if (pnt && pnt < 0x10000u) c.pos = (pnt * 4u) + (c.isAdpcm ? 4u : 0u);
    c.active = true;
}

// 生成 32768 Hz 立体声样本（在 SpuTick 内按 ARM7 周期推进；ARM7 时钟 ≈ 16756991 Hz = 33513982/2）
void NDS::SpuMix(u32 cycles)
{
    // ⚠️ 本模拟器的 ARM7 周期按 **33.5 MHz** 记账（`budget7 = kCyPerFrame9/2 = 560190/帧`，实测 900 帧 560190*900 周期）
    //   ⇒ 每输出样本 = 33513982/32768 ≈ 1023 个 ARM7 周期；
    //   SPU 通道取样时钟 = 16756991 Hz（ARM7 记账的一半）⇒ 每样本 = 2*period 个 ARM7 周期。
    static const u32 kArm7PerOut = 33513982u / 32768u;      // ≈1023
    spuMixAcc += cycles;
    if (__builtin_expect(spuMixAcc < kArm7PerOut, 1)) return;
    u32 activeMask = 0;
    for (int ch = 0; ch < 16; ch++)
        if (spuChan[ch].active) activeMask |= (1u << ch);
    if (__builtin_expect(activeMask == 0, 0)) {
        while (spuMixAcc >= kArm7PerOut) {
            spuMixAcc -= kArm7PerOut;
            spuOut[spuOutWr * 2]     = 0;
            spuOut[spuOutWr * 2 + 1] = 0;
            spuOutWr = (spuOutWr + 1) % kSpuOutCap;
            if (spuOutWr == spuOutRd) spuOutRd = (spuOutRd + 1) % kSpuOutCap;
            spuSamples++;
        }
        return;
    }
    while (spuMixAcc >= kArm7PerOut) {
        spuMixAcc -= kArm7PerOut;
        int accL = 0, accR = 0, nact = 0;
        for (u32 m = activeMask; m; m &= m - 1u) {
            int ch = __builtin_ctz(m);
            SpuChan& c = spuChan[ch];
            if (!c.active) { activeMask &= ~(1u << ch); continue; }
            u8* b = spuChBlk[ch];
            u32 cnt = LoadN(b, 0, 4);
            u32 tmrv = LoadN(b, 8, 2) & 0xFFFFu;
            u32 period = 0x10000u - tmrv;                    // TMR 为负值 ⇒ 倒计数
            if (!period) period = 1;
            const u32 step = 2u * period;                    // ARM7 周期/样本（SPU 取样时钟 = 16756991 Hz = ARM7 记账的一半）
            u32 len = LoadN(b, 0xC, 4) * 4u;
            if (!len) len = 0x7FFFFFFFu;
            u32 sad = LoadN(b, 4, 4);
            int fmt = (int)((cnt >> 24) & 7);
            c.acc += kArm7PerOut;
            while (c.acc >= step) {
                c.acc -= step;
                if (fmt == 0) {                              // PCM8（无符号）
                    c.last = (int)SpuMemRead(sad + c.pos) - 128;
                    c.pos += 1;
                } else if (fmt == 1) {                       // PCM16（有符号）→ 归一到 8 位量级
                    int lo = SpuMemRead(sad + c.pos), hi = SpuMemRead(sad + c.pos + 1);
                    c.last = (int)(s16)(lo | (hi << 8)) >> 8;
                    c.pos += 2;
                } else if (fmt == 2) {                       // IMA-ADPCM（每字节 2 个 4 位样本，低半字节在前）
                    u8 by = SpuMemRead(sad + c.pos);
                    int nib = c.adpcmHigh ? (by >> 4) : (by & 0xF);
                    c.adpcmHigh = !c.adpcmHigh;
                    if (!c.adpcmHigh) c.pos += 1;
                    int st = kImaStep[c.adpcmIndex];
                    int diff = st >> 3;
                    if (nib & 1) diff += st >> 2;
                    if (nib & 2) diff += st >> 1;
                    if (nib & 4) diff += st;
                    if (nib & 8) c.adpcmPred -= diff; else c.adpcmPred += diff;
                    if (c.adpcmPred > 2047) c.adpcmPred = 2047;
                    if (c.adpcmPred < -2048) c.adpcmPred = -2048;
                    c.adpcmIndex += kImaIdx[nib];
                    if (c.adpcmIndex < 0) c.adpcmIndex = 0;
                    if (c.adpcmIndex > 88) c.adpcmIndex = 88;
                    c.last = c.adpcmPred >> 4;
                } else { c.last = 0; c.pos += 1; }
                if (c.pos >= len) {
                    int hold = (int)((cnt >> 10) & 3);
                    if (hold == 1) c.pos = c.isAdpcm ? 4u : 0u;   // 无限循环
                    else { c.active = false; break; }
                }
            }
            if (!c.active) continue;
            int vol = (int)(cnt & 0x7F);
            // ★ R1397：分频档 3 = /16（GBATEK），原 `1<<3` = /8 ⇒ 档 3 响一倍
            static const int kDiv[4] = { 1, 2, 4, 16 };
            int div = kDiv[(cnt >> 8) & 3];
            int s = c.last * vol / div;
            // ★ R1397：声像 = CNT bit16-22（0=最左、64=中央、127=最右）。
            //   原来两个声道都 += s ⇒ 全部居中，NDS 的立体声场塌成单声道。
            const int pan = (int)((cnt >> 16) & 0x7F);
            accL += s * (127 - pan) / 127;
            accR += s * pan / 127;
            nact++;
        }
        if (nact > spuChanActiveMax) spuChanActiveMax = nact;
        if (accL > 32767) accL = 32767; else if (accL < -32768) accL = -32768;
        if (accR > 32767) accR = 32767; else if (accR < -32768) accR = -32768;
        spuOut[spuOutWr * 2]     = (s16)accL;
        spuOut[spuOutWr * 2 + 1] = (s16)accR;
        spuOutWr = (spuOutWr + 1) % kSpuOutCap;
        if (spuOutWr == spuOutRd) spuOutRd = (spuOutRd + 1) % kSpuOutCap;   // 满则覆盖最旧
        spuSamples++;
    }
}

u32 NDS::SpuRead(u32 reg, int size)
{
    int ch = (int)((reg - 0x400u) >> 4);
    int off = (int)(reg & 0xFu);
    if (ch < 0 || ch > 15) return 0;
    u32 r = LoadN(spuChBlk[ch], off, size);
    if (spuChBusy[ch] && off <= 3 && off + size > 3) {
        u32 sh = (3u - (u32)off) * 8u;                // 忙位 = 字节 +3 的 bit7 = CNT bit31
        r |= (0x80u << sh);
    }
    return r;
}

void NDS::SpuTick(u32 cycles)
{
    for (int ch = 0; ch < 16; ch++) {
        if (!spuChBusy[ch]) continue;
        if (cycles >= spuChBusy[ch]) spuChBusy[ch] = 0;
        else spuChBusy[ch] -= cycles;
    }
    SpuMix(cycles);          // ★ 第 60 轮：采样合成 + 混音（与忙位时序互不影响）
}

// ============================ RTC（0x04000138）★ 第 25 轮 ============================
// 串行位操作总线，位定义（GBATEK/melonDS 4000138h）：
//   bit0=数据(DAT) bit1=时钟(CLK) bit2=片选(CS) bit4=方向(DIR, 1=写)
// 时序**严格照搬 melonDS RTC::Write/ByteIn**（本游戏 ARM7 约每帧 4 次访问该寄存器：
// 0x023D5EC0 发起、0x023D5F00 结束、0x023D5F34 写入）：
//   - CS=bit2 的上升沿开始一次传输（清空 Input/Output 计数）；
//   - ★ 位采样发生在"时钟拉低(bit1=0)且 CS 有效"的那次写入上（不是上升沿）；
//   - 命令字节 InputPos==0；命令 bit7=1 表示读（按 CurCmd&0x70 选寄存器并预填 Output），
//     否则为写（随后数据字节落到各寄存器；本模拟器只需状态寄存器）。
//   - 命令 0x60 系需位反转（melonDS 查表）。
static u8 ToBcd(u8 val) { return (u8)((val % 10) | ((val / 10) << 4)); }

// 取宿主机当前时间，填 BCD：[年,月,日,星期,时,分,秒]
// ★ 第 40 轮诊断：环境变量 `HMDS_RTCFIX=1` ⇒ 把时间钉死在 2026-01-01(周四) 06:00:00。
//   起因：修好 VRAM 映射后「VRAM 终值哈希」逐次波动，而 CPU 可见窗口逐字节相同 ⇒ 差异只落在
//   物理 bank D（=引擎B OBJ VRAM）。RTC 取主机时间是本模拟器**唯一**的非确定性来源 ⇒ 钉死后
//   若哈希恢复稳定，即证明波动来自"游戏把随秒变化的 RTC 数据写进 OBJ 层"，与映射修正无关。
//   默认关闭；开启后整机可复现，也便于回归比对。
// ============================================================================
// R1839: NDS 旗舰硬件外设控制（合盖/开盖 IRQ22、软件模拟吹麦、RTC 自定义偏移）
//   全静态原子量管理，零新增 struct NDS 成员（save-field-probe 零变动），
//   默认值 (lid=false, mic=false, useReal=false, offset=0) 与既有逻辑 100% 逐位一致。
// ============================================================================
#include <atomic>
extern NDS g_nds;

namespace {
std::atomic<bool>    g_ndsMicBlow{false};
std::atomic<uint32_t> g_ndsMicRng{0x5A17C39Du};
std::atomic<bool>    g_ndsRtcUseReal{false};
std::atomic<int64_t> g_ndsRtcOffsetSec{0};
constexpr int64_t    kMaxRtcOffsetSec = 315360000LL;  // ±10 年，防止 time_t/tm 溢出
}  // namespace

void NdsSetLidClosed(bool closed)
{
    const bool wasClosed = g_nds.lidClosed;
    g_nds.lidClosed = closed;
    if (wasClosed && !closed) {
        // 真机开盖触发 ARM7 IRQ 22（Screen Unfold / Hinge Open），唤醒睡眠态游戏
        g_nds.RaiseIRQ(1, 1u << 22);
    }
}

bool NdsGetLidClosed() { return g_nds.lidClosed; }

void NdsSetMicBlow(bool active) { g_ndsMicBlow.store(active, std::memory_order_relaxed); }
bool NdsGetMicBlow() { return g_ndsMicBlow.load(std::memory_order_relaxed); }

uint16_t NdsNextMicSample()
{
    // 高能交错 12 位吹气波形（0x0080..0x0F80，绕中心 0x0800 剧烈摆动，兼容峰峰值与能量双判据）
    uint32_t x = g_ndsMicRng.load(std::memory_order_relaxed);
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_ndsMicRng.store(x, std::memory_order_relaxed);
    const uint16_t amp = (uint16_t)(0x0480u + (x & 0x02FFu));  // 0x0480..0x077F
    return (x & 0x80000000u) ? (uint16_t)(0x0800u + amp) : (uint16_t)(0x0800u - amp);
}

void NdsSetRtcConfig(bool useRealClock, int64_t offsetSec)
{
    if (offsetSec < -kMaxRtcOffsetSec) offsetSec = -kMaxRtcOffsetSec;
    if (offsetSec >  kMaxRtcOffsetSec) offsetSec =  kMaxRtcOffsetSec;
    g_ndsRtcUseReal.store(useRealClock, std::memory_order_relaxed);
    g_ndsRtcOffsetSec.store(offsetSec, std::memory_order_relaxed);
}

bool NdsGetRtcUseReal() { return g_ndsRtcUseReal.load(std::memory_order_relaxed); }
int64_t NdsGetRtcOffsetSec() { return g_ndsRtcOffsetSec.load(std::memory_order_relaxed); }

// R1848: NDS 2x/3x 高清 3D 内部分辨率渲染实现（独立于 struct NDS，零新增存档字段，1x 零开销）
namespace {
std::atomic<int>      g_nds3dScale{1};
std::atomic<int>      g_nds2dScale{1};   // R1895: 2D 双屏高清倍率（默认 1x，零回归）
std::vector<uint16_t> g_nds3dHiColor;
std::vector<s32>      g_nds3dHiZ;
std::vector<uint16_t> g_nds2dHdScreen[2];
int                   g_nds3dHiScale = 1;
bool                  g_nds3dHiDirty = false;

// ---- R1895: 2D 边缘自适应整数倍放大（纯整数、无外部依赖）----
static inline int NdsR5(uint16_t c) { return (c >> 11) & 31; }
static inline int NdsG6(uint16_t c) { return (c >> 5) & 63; }
static inline int NdsB5(uint16_t c) { return c & 31; }
static inline int NdsAbsI(int v) { return v < 0 ? -v : v; }

// 0..约 160；用于判断两个邻点是否属于同一条色带（阈值约 24）
static inline int NdsColorDist565(uint16_t a, uint16_t b)
{
    return NdsAbsI(NdsR5(a) - NdsR5(b)) * 2
         + NdsAbsI(NdsG6(a) - NdsG6(b))
         + NdsAbsI(NdsB5(a) - NdsB5(b)) * 2;
}

// w=0 原样返回 a，w=256 返回 b；RGB565 三通道分别插值
static inline uint16_t NdsMix565(uint16_t a, uint16_t b, int w)
{
    if (w <= 0) return a;
    if (w >= 256) return b;
    const int iw = 256 - w;
    const int r = (NdsR5(a) * iw + NdsR5(b) * w + 128) >> 8;
    const int g = (NdsG6(a) * iw + NdsG6(b) * w + 128) >> 8;
    const int bl = (NdsB5(a) * iw + NdsB5(b) * w + 128) >> 8;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

static inline uint16_t NdsAvg565(uint16_t a, uint16_t b)
{
    return NdsMix565(a, b, 128);
}
static uint8_t g_ndsHdOpaqueMask[256 * 192];

// 4x–6x 的角权重只取决于到最近角的距离 d = dx + dy + 1。
// 先整块写中心色，再写 2d < Scale 的三角形。仅偶数倍率有 2d == Scale 的半色边。
template <int Scale>
static inline void NdsWriteHdBlock(uint16_t* dst, int stride, uint16_t center,
                                    uint16_t tl, uint16_t tr, uint16_t bl, uint16_t br)
{
    for (int y = 0; y < Scale; ++y)
        std::fill_n(dst + y * stride, Scale, center);
    if (tl == center && tr == center && bl == center && br == center) return;

    auto corner = [&](uint16_t* origin, int sx, int sy, uint16_t color) {
        if (color == center) return;
        const uint16_t half = NdsAvg565(center, color);
        for (int y = 0; y < Scale / 2; ++y) {
            uint16_t* row = origin + y * sy;
            const int count = (Scale - 1) / 2 - y;
            for (int x = 0; x < count; ++x) row[x * sx] = color;
            if constexpr (Scale % 2 == 0) row[count * sx] = half;
        }
    };
    uint16_t* bottom = dst + (Scale - 1) * stride;
    corner(dst,                 1,  stride, tl);
    corner(dst + Scale - 1,    -1,  stride, tr);
    corner(bottom,              1, -stride, bl);
    corner(bottom + Scale - 1, -1, -stride, br);
}

template <bool HasMask, int scale>
static void NdsUpscaleFixed(const uint16_t* src, int w, int h, uint16_t* dst, const uint8_t* skipMask)
{
    const int dw = w * scale;
    // R1895 / R1897 / R1911: 严格正交四邻 + 反串线 + 平坦区快速路径 + 2K全不透明块跳过零冗余写。
    for (int y = 0; y < h; ++y) {
        const uint16_t* rowC = src + (size_t)y * w;
        const uint16_t* rowU = src + (size_t)((y > 0) ? (y - 1) : y) * w;
        const uint16_t* rowD = src + (size_t)((y + 1 < h) ? (y + 1) : y) * w;
        const uint8_t* mRow = HasMask ? (skipMask + (size_t)y * w) : nullptr;
        for (int x = 0; x < w; ++x) {
            if constexpr (HasMask) {
                if (mRow[x]) continue;
            }
            const int xl = (x > 0) ? (x - 1) : x;
            const int xr = (x + 1 < w) ? (x + 1) : x;
            const uint16_t e  = rowC[x];
            const uint16_t n  = rowU[x];
            const uint16_t s  = rowD[x];
            const uint16_t ww = rowC[xl];
            const uint16_t ea = rowC[xr];

            uint16_t tl = e, tr = e, bl = e, br = e;
            // 仅在正交上下不等且左右不等时做斜角边缘自适应；纯水平/纯垂直边与 1px 笔画直通原色零毛刺。
            if (n != s && ww != ea) {
                if (n == ww && n != e) tl = n;
                else if (NdsColorDist565(n, ww) < 24 && NdsColorDist565(n, e) > 24
                         && NdsColorDist565(ww, s) > 24 && NdsColorDist565(n, ea) > 24)
                    tl = NdsAvg565(n, ww);

                if (n == ea && n != e) tr = n;
                else if (NdsColorDist565(n, ea) < 24 && NdsColorDist565(n, e) > 24
                         && NdsColorDist565(ea, s) > 24 && NdsColorDist565(n, ww) > 24)
                    tr = NdsAvg565(n, ea);

                if (s == ww && s != e) bl = s;
                else if (NdsColorDist565(s, ww) < 24 && NdsColorDist565(s, e) > 24
                         && NdsColorDist565(ww, n) > 24 && NdsColorDist565(s, ea) > 24)
                    bl = NdsAvg565(s, ww);

                if (s == ea && s != e) br = s;
                else if (NdsColorDist565(s, ea) < 24 && NdsColorDist565(s, e) > 24
                         && NdsColorDist565(ea, n) > 24 && NdsColorDist565(s, ww) > 24)
                    br = NdsAvg565(s, ea);
            }

            uint16_t* r0 = dst + (size_t)(y * scale) * dw + (size_t)(x * scale);
            uint16_t* r1 = r0 + dw;
            if constexpr (scale >= 4) {
                NdsWriteHdBlock<scale>(r0, dw, e, tl, tr, bl, br);
            } else if constexpr (scale == 2) {
                if (tl == e && tr == e && bl == e && br == e) {
                    r0[0] = e; r0[1] = e;
                    r1[0] = e; r1[1] = e;
                } else {
                    r0[0] = (tl != e) ? NdsMix565(e, tl, 192) : e;
                    r0[1] = (tr != e) ? NdsMix565(e, tr, 192) : e;
                    r1[0] = (bl != e) ? NdsMix565(e, bl, 192) : e;
                    r1[1] = (br != e) ? NdsMix565(e, br, 192) : e;
                }
            } else {
                uint16_t* r2 = r1 + dw;
                if (tl == e && tr == e && bl == e && br == e) {
                    r0[0] = e; r0[1] = e; r0[2] = e;
                    r1[0] = e; r1[1] = e; r1[2] = e;
                    r2[0] = e; r2[1] = e; r2[2] = e;
                } else {
                    r0[0] = (tl != e) ? NdsMix565(e, tl, 216) : e;
                    r0[2] = (tr != e) ? NdsMix565(e, tr, 216) : e;
                    r2[0] = (bl != e) ? NdsMix565(e, bl, 216) : e;
                    r2[2] = (br != e) ? NdsMix565(e, br, 216) : e;
                    r0[1] = (tl != e && tr != e) ? NdsMix565(e, NdsAvg565(tl, tr), 96) : e;
                    r2[1] = (bl != e && br != e) ? NdsMix565(e, NdsAvg565(bl, br), 96) : e;
                    r1[0] = (tl != e && bl != e) ? NdsMix565(e, NdsAvg565(tl, bl), 96) : e;
                    r1[2] = (tr != e && br != e) ? NdsMix565(e, NdsAvg565(tr, br), 96) : e;
                    r1[1] = e;
                }
            }
        }
    }
}

template <bool HasMask>
static void NdsUpscale2DHiResImpl(const uint16_t* src, int w, int h, int scale, uint16_t* dst,
                                  const uint8_t* skipMask)
{
    if (!src || !dst || w <= 0 || h <= 0) return;
    if (scale < 1) scale = 1;
    if (scale > kNdsMaxHdScale) scale = kNdsMaxHdScale;
    if (scale == 1) {
        if constexpr (!HasMask) {
            std::memcpy(dst, src, (size_t)w * h * sizeof(uint16_t));
        } else {
            for (int i = 0; i < w * h; ++i) {
                if (!skipMask[i]) dst[i] = src[i];
            }
        }
        return;
    }
    // Dispatch once per image so the inner loop has constant block dimensions.
    static_assert(kNdsMaxHdScale == 6);
    switch (scale) {
        case 2: NdsUpscaleFixed<HasMask, 2>(src, w, h, dst, skipMask); break;
        case 3: NdsUpscaleFixed<HasMask, 3>(src, w, h, dst, skipMask); break;
        case 4: NdsUpscaleFixed<HasMask, 4>(src, w, h, dst, skipMask); break;
        case 5: NdsUpscaleFixed<HasMask, 5>(src, w, h, dst, skipMask); break;
        case 6: NdsUpscaleFixed<HasMask, 6>(src, w, h, dst, skipMask); break;
    }
}
}  // namespace

void NdsUpscale2DHiRes(const uint16_t* src, int w, int h, int scale, uint16_t* dst)
{
    NdsUpscale2DHiResImpl<false>(src, w, h, scale, dst, nullptr);
}

void NdsAcquireHiRes3D(int scale, uint16_t*& outCol, s32*& outZ, bool clearBuf)
{
    if (scale < 2) scale = 2;
    if (scale > 3) scale = 3;
    const size_t need = (size_t)(256 * scale) * (size_t)(192 * scale);
    const bool reallocNeed = (g_nds3dHiScale != scale || g_nds3dHiColor.size() != need || g_nds3dHiZ.size() != need);
    if (reallocNeed) {
        g_nds3dHiColor.assign(need, 0u);
        g_nds3dHiZ.assign(need, 1 << 30);
        g_nds3dHiScale = scale;
        g_nds3dHiDirty = false;
    } else if (clearBuf) {
        std::memset(g_nds3dHiColor.data(), 0, need * sizeof(uint16_t));
        std::fill(g_nds3dHiZ.begin(), g_nds3dHiZ.end(), 1 << 30);
        g_nds3dHiDirty = false;
    }
    outCol = g_nds3dHiColor.data();
    outZ = g_nds3dHiZ.data();
}

void NdsMarkHiRes3DDirty()
{
    g_nds3dHiDirty = true;
}

void NdsSet3DScale(int scale)
{
    if (scale < 1) scale = 1;
    if (scale > 3) scale = 3;
    const int prev = g_nds3dScale.exchange(scale, std::memory_order_relaxed);
    if (prev != scale) {
        g_nds3dHiDirty = false;
    }
}

int NdsGet3DScale()
{
    return g_nds3dScale.load(std::memory_order_relaxed);
}

void NdsSet2DScale(int scale)
{
    if (scale < 1) scale = 1;
    if (scale > kNdsMaxHdScale) scale = kNdsMaxHdScale;
    g_nds2dScale.store(scale, std::memory_order_relaxed);
}

int NdsGet2DScale()
{
    return g_nds2dScale.load(std::memory_order_relaxed);
}

void NdsSetHdScale(int scale)
{
    NdsSet2DScale(scale);
    NdsSet3DScale(scale);
}

void NdsResetHiRes3D()
{
    if (g_nds3dHiDirty || !g_nds3dHiColor.empty()) {
        std::fill(g_nds3dHiColor.begin(), g_nds3dHiColor.end(), (uint16_t)0u);
        std::fill(g_nds3dHiZ.begin(), g_nds3dHiZ.end(), 1 << 30);
        g_nds3dHiDirty = false;
    }
}

bool NdsHasHiRes3DFrame()
{
    const int sc = NdsGet3DScale();
    return g_nds3dHiDirty && sc > 1 && g_nds3dHiScale == sc && !g_nds3dHiColor.empty();
}

const uint16_t* NdsGetHiRes3DBuf(int& outW, int& outH)
{
    if (!NdsHasHiRes3DFrame()) {
        outW = 0;
        outH = 0;
        return nullptr;
    }
    outW = 256 * g_nds3dHiScale;
    outH = 192 * g_nds3dHiScale;
    return g_nds3dHiColor.data();
}

bool NdsIsEngineAOnTop()
{
    return ((((u32)g_nds.io[0x304] | ((u32)g_nds.io[0x305] << 8)) >> 15) & 1u) != 0u;
}

void NdsDownsampleHiRes3D(const uint16_t* hiBuf, int scale, uint16_t* out256x192)
{
    if (!hiBuf || !out256x192 || scale < 1 || scale > 3) return;
    if (scale == 1) {
        std::memcpy(out256x192, hiBuf, 256u * 192u * sizeof(uint16_t));
        return;
    }
    const int hw = 256 * scale;
    for (int y = 0; y < 192; ++y) {
        const int hy0 = y * scale;
        uint16_t* dstRow = out256x192 + y * 256;
        for (int x = 0; x < 256; ++x) {
            const int hx0 = x * scale;
            int sr = 0, sg = 0, sb = 0, cnt = 0;
            for (int dy = 0; dy < scale; ++dy) {
                const uint16_t* row = hiBuf + (hy0 + dy) * hw + hx0;
                for (int dx = 0; dx < scale; ++dx) {
                    const uint16_t c = row[dx];
                    if (c != 0u) {
                        sr += (int)(c & 31u);
                        sg += (int)((c >> 5) & 31u);
                        sb += (int)((c >> 10) & 31u);
                        cnt++;
                    }
                }
            }
            if (cnt == 0) {
                dstRow[x] = 0u;
            } else {
                const uint16_t packed = (uint16_t)((sr / cnt) | ((sg / cnt) << 5) | ((sb / cnt) << 10));
                dstRow[x] = (packed != 0u) ? packed : 1u;
            }
        }
    }
}

void NdsBuildHiResComposite(const uint16_t* base2d, int baseW, int baseH,
                            int scale, const uint16_t* hi3dBgr555,
                            uint16_t* outRgb565)
{
    if (!base2d || !outRgb565 || baseW <= 0 || baseH <= 0 || scale < 1 || scale > kNdsMaxHdScale) return;
    const int hw = baseW * scale;
    const int hh = baseH * scale;
    if (scale == 1) {
        std::memcpy(outRgb565, base2d, (size_t)baseW * baseH * sizeof(uint16_t));
    } else {
        // 先放大 2D 底图，再叠合相同倍率的 3D 像素。
        NdsUpscale2DHiRes(base2d, baseW, baseH, scale, outRgb565);
    }
    // 4x 以上的底图已含合成后的 3D，不能用输出步幅读取最多 3x 的 3D 缓冲。
    if (!hi3dBgr555 || scale > 3) return;
    for (int y = 0; y < hh; ++y) {
        uint16_t* dstRow = outRgb565 + (size_t)y * hw;
        const uint16_t* hiRow = hi3dBgr555 + (size_t)y * hw;
        for (int x = 0; x < hw; ++x) {
            const uint16_t c = hiRow[x];
            if (c == 0u) continue;
            const uint32_t r = c & 31u;
            const uint32_t g = (c >> 5) & 31u;
            const uint32_t b = (c >> 10) & 31u;
            const uint32_t g6 = (g << 1) | (g >> 4);
            dstRow[x] = (uint16_t)((r << 11) | (g6 << 5) | b);
        }
    }
}

const uint16_t* NdsGetScreenHD(int which, int& w, int& h)
{
    if (which < 0 || which > 1) { w = h = 0; return nullptr; }
    const uint16_t* base = (which == 0) ? g_nds.screenTop : g_nds.screenBot;
    if (!base) { w = h = 0; return nullptr; }
    const int scale2d = NdsGet2DScale();
    const int scale3d = NdsGet3DScale();
    if (scale2d <= 1) {
        w = 256;
        h = 192;
        return base;
    }
    const int hw = 256 * scale2d;
    const int hh = 192 * scale2d;
    std::vector<uint16_t>& out = g_nds2dHdScreen[which];
    out.resize((size_t)hw * (size_t)hh);
    const bool engA = (which == 0) ? NdsIsEngineAOnTop() : !NdsIsEngineAOnTop();
    bool has3dHi = false;
    if (engA && scale3d >= 2) {
        int hwW = 0, hwH = 0, hwSc = 1;
        if (nds3d::HasHiResFrame(hwW, hwH, hwSc) && hwSc == scale3d &&
            hwW == 256 * hwSc && hwH == 192 * hwSc) {
            nds3d::BuildHiResComposite(base, out.data(), scale2d);
            has3dHi = true;
        } else if (scale2d <= 3) {
            int bufW = 0, bufH = 0;
            const uint16_t* hi3d = NdsGetHiRes3DBuf(bufW, bufH);
            if (hi3d && bufW == hw && bufH == hh) {
                NdsBuildHiResComposite(base, 256, 192, scale2d, hi3d, out.data());
                has3dHi = true;
            }
        }
    }
    if (has3dHi) {
        ndshd::Apply(which, base, scale2d, out.data());
    } else {
        // R1911: 纯 2D 高清路径先按扫描行合并写入全不透明 2K 块，再跳过已覆盖像素执行 2D 边缘自适应放大，
        // 避免整屏双倍写内存带宽开销；半透明精灵块在底图放大后按原语义叠合，输出逐位完全一致。
        bool hasTranslucent = false;
        if (ndshd::PackSize() > 0 &&
            ndshd::ApplyOpaque(which, base, scale2d, out.data(), g_ndsHdOpaqueMask, hasTranslucent)) {
            NdsUpscale2DHiResImpl<true>(base, 256, 192, scale2d, out.data(), g_ndsHdOpaqueMask);
            if (hasTranslucent) {
                ndshd::ApplyTranslucent(which, base, scale2d, out.data(), g_ndsHdOpaqueMask);
            }
        } else {
            NdsUpscale2DHiRes(base, 256, 192, scale2d, out.data());
        }
    }
    w = hw;
    h = hh;
    return out.data();
}

static void RtcFillTime(u8 out[7])
{
    // R1326 / R1839: 默认（未开真实时钟、偏移 0、未设 HMDS_RTCREAL）严格保持 2026-01-01 06:00:00，
    // 确保回归与 nds-guard 双哈希 100% 逐位可复现；开启真实时钟或自定义偏移时动态计算 BCD。
    static const bool envReal = (getenv("HMDS_RTCREAL") != nullptr);
    const bool useReal = envReal || g_ndsRtcUseReal.load(std::memory_order_relaxed);
    const int64_t ofs = g_ndsRtcOffsetSec.load(std::memory_order_relaxed);
    struct tm lt;
    if (!useReal && ofs == 0) {
        memset(&lt, 0, sizeof(lt));
        lt.tm_year = 2026 - 1900; lt.tm_mon = 0; lt.tm_mday = 1; lt.tm_wday = 4;
        lt.tm_hour = 6; lt.tm_min = 0; lt.tm_sec = 0;
    } else {
        time_t baseT;
        if (useReal) {
            baseT = time(nullptr);
        } else {
            struct tm baseTm;
            memset(&baseTm, 0, sizeof(baseTm));
            baseTm.tm_year = 2026 - 1900;
            baseTm.tm_mon = 0;
            baseTm.tm_mday = 1;
            baseTm.tm_hour = 6;
            baseTm.tm_min = 0;
            baseTm.tm_sec = 0;
            baseTm.tm_isdst = -1;
            baseT = mktime(&baseTm);
        }
        time_t adj = (time_t)((int64_t)baseT + ofs);
#ifdef _WIN32
        localtime_s(&lt, &adj);
#else
        localtime_r(&adj, &lt);
#endif
    }
    out[0] = ToBcd((u8)((lt.tm_year + 1900) % 100));
    out[1] = ToBcd((u8)(lt.tm_mon + 1));
    out[2] = ToBcd((u8)lt.tm_mday);
    out[3] = ToBcd((u8)lt.tm_wday);
    out[4] = ToBcd((u8)lt.tm_hour);
    out[5] = ToBcd((u8)lt.tm_min);
    out[6] = ToBcd((u8)lt.tm_sec);
}

void NDS::RtcReset()
{
    rtcIO = 0; rtcInput = 0; rtcInputBit = 0; rtcInputPos = 0;
    memset(rtcOutput, 0, sizeof(rtcOutput));
    rtcOutputBit = 0; rtcOutputPos = 0;
    rtcCurCmd = 0;
    rtcStatus1 = 0x02;             // 状态寄存器1：上电正常 / 24 小时制
    rtcStatus2 = 0x00;             // 状态寄存器2
    u8 d[7]; RtcFillTime(d);
    LOGI("RTC 复位: 日期 %02X-%02X-%02X 星期%02X 时间 %02X:%02X:%02X",
         d[0], d[1], d[2], d[3], d[4], d[5], d[6]);
}

// 收满一个字节（命令或数据）
void NDS::RtcByteIn(u8 val)
{
    if (rtcInputPos == 0) {                        // 命令字节
        if ((val & 0xF0) == 0x60) {
            static const u8 rev[16] = {0x06,0x86,0x46,0xC6,0x26,0xA6,0x66,0xE6,
                                       0x16,0x96,0x56,0xD6,0x36,0xB6,0x76,0xF6};
            rtcCurCmd = rev[val & 0x0F];
        } else rtcCurCmd = val;
        if (rtcCurCmd & 0x80) {                    // 读命令：按寄存器预填 Output（最多 7 字节）
            switch (rtcCurCmd & 0x70) {
                case 0x00: rtcOutput[0] = rtcStatus1; break;
                case 0x40: rtcOutput[0] = rtcStatus2; break;
                case 0x20: RtcFillTime(rtcOutput); break;          // 年月日星期时分秒
                case 0x60: { u8 d[7]; RtcFillTime(d);
                             rtcOutput[0]=d[4]; rtcOutput[1]=d[5]; rtcOutput[2]=d[6]; } break;
                default: break;
            }
        }
        static int logN = 0;
        if (logN++ < 40)
            LOGI("RTC 命令: 0x%02X → %s 寄存器0x%02X", rtcCurCmd,
                 (rtcCurCmd & 0x80) ? "读" : "写", rtcCurCmd & 0x70);
        rtcInputPos++;
        return;
    }
    switch (rtcCurCmd & 0x70) {                    // 数据字节（写命令）
        case 0x00: if (rtcInputPos == 1) rtcStatus1 = (u8)(val & 0x0E); break;
        case 0x40: if (rtcInputPos == 1) rtcStatus2 = val; break;
        default: break;                            // 时间/日期/闹钟写回本模拟器忽略
    }
    rtcInputPos++;
}

void NDS::RtcWrite(u16 val)
{
    if (val & 0x0004) {                            // CS 有效
        if (!(rtcIO & 0x0004)) {                   // CS 上升沿：开始一次传输
            rtcInput = 0; rtcInputBit = 0; rtcInputPos = 0;
            memset(rtcOutput, 0, sizeof(rtcOutput));
            rtcOutputBit = 0; rtcOutputPos = 0;
        } else if (!(val & 0x0002)) {              // ★ 时钟拉低 → 处理一位
            if (val & 0x0010) {                    // 写方向：采样 bit0
                if (val & 0x0001) rtcInput |= (u8)(1u << rtcInputBit);
                if (++rtcInputBit >= 8) {
                    rtcInputBit = 0;
                    RtcByteIn(rtcInput);
                    rtcInput = 0;
                    rtcInputPos++;
                }
            } else {                               // 读方向：把下一位摆到数据线
                if (rtcOutput[rtcOutputPos] & (1u << rtcOutputBit)) rtcIO |= 0x0001;
                else                                                rtcIO &= 0xFFFE;
                if (++rtcOutputBit >= 8) {
                    rtcOutputBit = 0;
                    if (rtcOutputPos < 7) rtcOutputPos++;
                }
            }
        }
    }
    // 影子值回写：写方向整体覆盖；读方向保留数据位（bit0）
    if (val & 0x0010) rtcIO = val;
    else              rtcIO = (u16)((rtcIO & 0x0001) | (val & 0xFFFE));
}


// ============================ ARM9 数学单元（除法/开方）★ 第 25 轮 ============================
// melonDS NDS::DivDone / SqrtDone 的同步版本（本模拟器写入即算完，故 busy 位恒 0）。
// DIVCNT 位：0-1=模式(0:32/32 1:64/32 2:64/64 3:64/32) 14=除零 15=忙。
void NDS::DivDone()
{
    divCnt &= (u16)~0xC000u;
    switch (divCnt & 0x0003) {
        case 0x0000: {                       // 32 位有符号 / 32 位有符号
            s32 num = (s32)divNumer[0];
            s32 den = (s32)divDenom[0];
            if (den == 0) {
                divQuot[0] = (num < 0) ? 1u : 0xFFFFFFFFu;
                divQuot[1] = (num < 0) ? 0xFFFFFFFFu : 0u;
                *(s64*)&divRem[0] = (s64)num;
            } else if (num == (s32)0x80000000 && den == -1) {
                *(u64*)&divQuot[0] = 0x80000000ull;
                *(u64*)&divRem[0] = 0;
            } else {
                *(s64*)&divQuot[0] = (s64)(num / den);
                *(s64*)&divRem[0]  = (s64)(num % den);
            }
        } break;
        case 0x0001:
        case 0x0003: {                       // 64 位有符号 / 32 位有符号
            s64 num = *(s64*)&divNumer[0];
            s32 den = (s32)divDenom[0];
            if (den == 0) {
                *(s64*)&divQuot[0] = (num < 0) ? 1 : -1;
                *(s64*)&divRem[0]  = num;
            } else if (num == (s64)0x8000000000000000ull && den == -1) {
                *(u64*)&divQuot[0] = 0x8000000000000000ull;
                *(u64*)&divRem[0]  = 0;
            } else {
                *(s64*)&divQuot[0] = num / den;
                *(s64*)&divRem[0]  = num % den;
            }
        } break;
        default: {                           // 0x0002：64 位 / 64 位
            s64 num = *(s64*)&divNumer[0];
            s64 den = *(s64*)&divDenom[0];
            if (den == 0) {
                *(s64*)&divQuot[0] = (num < 0) ? 1 : -1;
                *(s64*)&divRem[0]  = num;
            } else if (num == (s64)0x8000000000000000ull && den == -1) {
                *(u64*)&divQuot[0] = 0x8000000000000000ull;
                *(u64*)&divRem[0]  = 0;
            } else {
                *(s64*)&divQuot[0] = num / den;
                *(s64*)&divRem[0]  = num % den;
            }
        } break;
    }
    if ((divDenom[0] | divDenom[1]) == 0) divCnt |= 0x4000;   // 除零标志
}

void NDS::SqrtDone()
{
    sqrtCnt &= (u16)~0x8000u;
    u64 val = (sqrtCnt & 0x0001) ? (*(u64*)&sqrtVal[0]) : (u64)sqrtVal[0];
    // 整数平方根（floor），等价于 melonDS 的非恢复法（nbits=32/16）
    u64 x = val, res = 0, bit = 1ull << 62;
    while (bit > x) bit >>= 2;
    while (bit) {
        if (x >= res + bit) { x -= res + bit; res = (res >> 1) + bit; }
        else res >>= 1;
        bit >>= 2;
    }
    sqrtRes = (u32)res;
}

// ============================ 定时器 ============================
void NDS::RunTimerSlow(int cpu, int t)
{
    Timer& tm = timers[cpu][t];
    u32 ps = tm.prescaler ? tm.prescaler : 1u;
    while (tm.sub >= ps) {
        tm.sub -= ps;
        u32 c = (u32)tm.counter + 1u;
        if (c > 0xFFFFu) {
            tm.counter = tm.reload;
            if (tm.irq) RaiseIRQ(cpu, 1u << (3 + t));
            for (int n = t + 1; n < 4; n++) {
                Timer& nx = timers[cpu][n];
                if (!nx.enable || !nx.cascade) break;
                u32 c2 = (u32)nx.counter + 1u;
                if (c2 > 0xFFFFu) {
                    nx.counter = nx.reload;
                    if (nx.irq) RaiseIRQ(cpu, 1u << (3 + n));
                } else nx.counter = (u16)c2;
            }
        } else tm.counter = (u16)c;
    }
}

void NDS::RunTimers(int cpu, u32 cycles)
{
    // ★ R1392：按 t 升序单趟遍历 —— 级联通道在前驱溢出的同一趟里 +1
    for (int t = 0; t < 4; t++) {
        Timer& tm = timers[cpu][t];
        if (!tm.enable) continue;
        if (tm.cascade) continue;                        // 级联通道由前驱驱动（见下方 TickOne）
        tm.sub += cycles;
        u32 ps = tm.prescaler ? tm.prescaler : 1;
        while (tm.sub >= ps) {
            tm.sub -= ps;
            u32 c = (u32)tm.counter + 1;
            if (c > 0xFFFF) {
                tm.counter = tm.reload;
                if (tm.irq) RaiseIRQ(cpu, 1u << (3 + t));
                // ★ 前驱溢出 ⇒ 级联链上后续通道 +1（可连锁）
                for (int n = t + 1; n < 4; n++) {
                    Timer& nx = timers[cpu][n];
                    if (!nx.enable || !nx.cascade) break;
                    u32 c2 = (u32)nx.counter + 1;
                    if (c2 > 0xFFFF) {
                        nx.counter = nx.reload;
                        if (nx.irq) RaiseIRQ(cpu, 1u << (3 + n));
                    } else nx.counter = (u16)c2;
                }
            } else tm.counter = (u16)c;
        }
    }
}

// ============================ DMA ============================
void NDS::DMAStart(int cpu, int ch)
{
    u8* base = (cpu == 0) ? io : io7;
    u32 sad = *(u32*)&base[0xB0 + ch*12];
    u32 dad = *(u32*)&base[0xB0 + ch*12 + 4];
    u32 cnt = *(u32*)&base[0xB0 + ch*12 + 8];
    u32 words = (cpu == 0) ? (cnt & 0x1FFFFFu) : (cnt & ((ch == 3) ? 0xFFFFu : 0x3FFFu));
    bool is32 = (cnt & (1u << 26)) != 0;
    if (words == 0) words = (cpu == 0) ? 0x200000u : ((ch == 3) ? 0x10000u : 0x4000u);
    // ★★ 第 42 轮核心修复：DMAxCNT_H 的地址调整位域**取反了**。
    //   GBA/NDS 的 DMAxCNT_H 位序是「**bit5-6 = 目标(Dest) 调整、bit7-8 = 源(Source) 调整**」
    //   （Dest 在前！），映射到 32 位 CNT 字里就是 **destCtrl = bits21-22、srcCtrl = bits23-24**。
    //   旧实现写成 `srcAdj=(cnt>>21)&3, dstAdj=(cnt>>24)&3` ⇒ 两者互换（且 dst 还多吃了 bit25=Repeat 位）。
    //   而且调整值的语义也写反了：真机 **0=递增、1=递减、2=固定**，旧实现是 0=递增/1=固定/2=递减。
    //   两处叠加后的后果（本作每帧都在用）：
    //     **DMA 填充（DMA Fill）被模拟成「源逐字推进 I/O、目标原地不动」** ——
    //     例：本作每帧两次 `0x02143BA8(3, 0x022BD7A4, 0xC0, 0x400)` / `(3, 0x022BDBA4, …)`
    //     （CNT=0x85000000|256 ⇒ 真值 源固定(2)/目标递增(0)），意图是往 OAM 影子缓冲
    //     填 256 个 0x000000C0 的「离屏哨兵」清屏；旧实现却变成「从 I/O 0x040000EC 起
    //     逐字读出、往同一个地址写 256 次」⇒ 引擎 A/B 的 OAM 影子缓冲从未被正确清空。
    //   NDS「DMA 填充」正是机制化的结果：SAD 指向 `0x040000E0 + ch*4`（DMAx**Fill** 寄存器，
    //   melonDS `NDS.cpp` 亦作 `DMA9Fill[4]`）时，源固定 ⇒ 反复读出该 Fill 值 ⇒ 整块填充。
    //   本修复后无需特判，Fill 由「源固定 + 读 I/O 返回已写值」自然成立。
    int dstAdj = (cnt >> 21) & 3;      // CNT_H bit5-6 → 目标调整
    int srcAdj = (cnt >> 23) & 3;      // CNT_H bit7-8 → 源调整
    if (dstAdj == 3) dstAdj = 0;       // 11 = Prohibited，按递增处理
    if (srcAdj == 3) srcAdj = 0;
    u32 step0 = is32 ? 4u : 2u;
    u32 srcStep = (srcAdj == 0) ? step0 : (srcAdj == 1 ? (u32)-(s32)step0 : 0u);
    u32 dstStep = (dstAdj == 0) ? step0 : (dstAdj == 1 ? (u32)-(s32)step0 : 0u);

    static int logCount = 0;
    if (logCount < 10) {
        LOGI("DMA%d(cpu%d) 0x%08X -> 0x%08X, %d 字, %d位, srcAdj=%d dstAdj=%d", ch, cpu, sad, dad, words, is32 ? 32 : 16, srcAdj, dstAdj);
        logCount++;
    }

    u32 s = sad, d = dad;
    for (u32 i = 0; i < words; i++) {
        u32 v = ReadMem(cpu, s, is32 ? 4 : 2);
        WriteMem(cpu, d, v, is32 ? 4 : 2);
        s += srcStep;
        d += dstStep;
    }
    // ★ R1384：重复模式（bit25）保留使能位并回填源/目标地址（真机每行/每帧重来）
    const bool repeat = (cnt & (1u << 25)) != 0;
    u32 nc = repeat ? cnt : (cnt & ~(1u << 31));
    *(u32*)&base[0xB0 + ch*12]     = repeat ? sad : s;
    *(u32*)&base[0xB0 + ch*12 + 4] = repeat ? dad : d;
    *(u32*)&base[0xB0 + ch*12 + 8] = nc;
    if (cnt & (1u << 30)) RaiseIRQ(cpu, 1u << (8 + ch));
    // R1858: NitroSDK MI_SendGXCommandAsync 用立即 DMA(mode=0) 往 0x04000400 分块送 118 字；
    // 传完后 FIFO 已空，若 GXSTAT bit30..31 使能 IRQ 则立即再发 IRQ21 以驱动下一块直至回调完成。
    if (cpu == 0 && dad >= 0x04000400u && dad < 0x04000600u) {
        const u32 gxm = (geGxStat >> 30) & 3u;
        if (gxm == 1u || gxm == 2u) RaiseIRQ(0, 1u << 21);
    }
}

// ============================ 中断 ============================
// ★ R1384：按启动时机触发 DMA（原来只有「立即」模式会跑）
//   mode: 1=VBlank, 2=HBlank（ARM9 才有）, 3=专用（无对应硬件，不触发）
void NDS::DMATriggerMode(int cpu, int mode)
{
    if (mode != 1 && mode != 2) return;
    u8* base = (cpu == 0) ? io : io7;
    for (int ch = 0; ch < 4; ch++) {
        u32 cnt = *(u32*)&base[0xB0 + ch*12 + 8];
        if (!(cnt & (1u << 31))) continue;                 // 未使能
        int m = (cpu == 0) ? (int)((cnt >> 27) & 7u) : (int)((cnt >> 28) & 3u);
        if (m != mode) continue;                           // 时机不匹配
        DMAStart(cpu, ch);
    }
}

void NDS::DMATriggerCart(int cpu)
{
    if (!romReadActive || romBlockRemaining <= 0) return;
    u8* base = (cpu == 0) ? io : io7;
    const int wantMode = (cpu == 0) ? 5 : 2;
    for (int ch = 0; ch < 4; ch++) {
        u32 cnt = *(u32*)&base[0xB0 + ch*12 + 8];
        if (!(cnt & (1u << 31))) continue;
        int m = (cpu == 0) ? (int)((cnt >> 27) & 7u) : (int)((cnt >> 28) & 3u);
        if (m != wantMode) continue;
        u32 sad = *(u32*)&base[0xB0 + ch*12];
        u32 dad = *(u32*)&base[0xB0 + ch*12 + 4];
        u32 words = cnt & 0x1FFFFFu;
        if (words == 0) words = 0x200000u;
        int dstAdj = (cnt >> 21) & 3;
        u32 dstStep = (dstAdj == 0 || dstAdj == 3) ? 4u : (dstAdj == 1 ? (u32)-4 : 0u);
        const bool repeat = (cnt & (1u << 25)) != 0;
        u32 d = dad;
        while (romReadActive && romBlockRemaining > 0) {
            u32 chunkW = words;
            for (u32 i = 0; i < chunkW && romReadActive && romBlockRemaining > 0; i++) {
                u32 v = ReadRomData(cpu);
                WriteMem(cpu, d, v, 4);
                d += dstStep;
            }
            if (cnt & (1u << 30)) RaiseIRQ(cpu, 1u << (8 + ch));
            if (!repeat) {
                cnt &= ~(1u << 31);
                break;
            }
            if (dstAdj == 3) d = dad;
        }
        *(u32*)&base[0xB0 + ch*12]     = sad;
        *(u32*)&base[0xB0 + ch*12 + 4] = (repeat && dstAdj == 3) ? dad : d;
        *(u32*)&base[0xB0 + ch*12 + 8] = cnt;
        if (!romReadActive) break;
    }
}

void NDS::RaiseIRQ(int cpu, u32 flags)
{
    for (int b = 0; b < 32; b++)          // 第 20 轮：按位统计中断源
        if (flags & (1u << b)) irqBySrc[cpu][b]++;
    if_[cpu] |= flags;
    UpdateIRQ(cpu);
}

void NDS::UpdateIRQ(int cpu)
{
    // 中断投递由 BusView::IRQLine() 按需查询（IME/IE/IF），此处仅在被唤醒时留有日志钩子
    (void)cpu;
}

// ============================ 通过总线视图 ============================
// R1817: Tick / Read8..32 / Write8..32 / IRQLine 已内联至 nds.h 热路径

void BusView::OnUndefined(u32 op, bool thumb)
{
    static int cnt = 0;
    if (cnt < 25) {
        CPU<BusView>& c = (cpu == 0) ? s->cpu9 : s->cpu7;
        LOGW("未定义指令: cpu%d %s PC=0x%08X op=0x%08X", cpu, thumb ? "Thumb" : "ARM",
             c.r[15] - (thumb ? 2 : 4), op);
        cnt++;
    }
}

bool BusView::SWI(u32 num) { return s->HleSWI(cpu, num); }
