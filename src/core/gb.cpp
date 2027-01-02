// ============================================================================
// gb.cpp —— GB/GBC 核心（第 83 轮）：SM83 解释器 + 总线 + MBC + 定时器 + 中断
// 规格出处：tools/ref/pandocs.txt（Pan Docs 全文）+ tools/ref/pastraiser.txt（全 opcode 表）
// ============================================================================
#include "gb.h"
#include "android_bridge.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <windows.h>     // MultiByteToWideChar（中文路径）—— 与 gba.cpp 同款约定
#endif
// 日志用 common.h 的 LOGI/LOGW/LOGE（与 gba.cpp 同款）

// ---- 标志位（F 寄存器只用高 4 位；低 4 位恒 0）----
static const u8 FZ = 0x80, FN = 0x40, FH = 0x20, FC = 0x10;

static inline u16 GB_BC(const GB& g) { return (u16)((g.b << 8) | g.c); }
static inline u16 GB_DE(const GB& g) { return (u16)((g.d << 8) | g.e); }
static inline u16 GB_HL(const GB& g) { return (u16)((g.h << 8) | g.l); }

// ============================================================================
// 卡带与总线
// ============================================================================
void GB::MapRomBank(u16 bank)
{
    int n = romBanks > 0 ? romBanks : 2;
    u32 idx = (bank % n) * 0x4000u;
    if (idx + 0x4000 <= rom.size()) memcpy(romN, &rom[idx], 0x4000);
    else if (!rom.empty()) memcpy(romN, &rom[rom.size() - 0x4000], 0x4000);   // 小 ROM 回卷
    romBank = bank;
}

bool GB::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");   // ★ 第 99 轮：跨平台统一入口
    if (!f) { err = "打不开 ROM：" + path; return false; }
    rom.clear();
    u8 buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + n);
    fclose(f);
    if (rom.size() < 0x150) { err = "ROM 太小（不足卡带头 336 字节）"; return false; }
    romPath = path;
    cgb = (rom.size() > 0x143) && (rom[0x143] & 0x80) != 0;   // 头 0x143 bit7 = CGB 专用/兼容
    title.assign((const char*)&rom[0x134], 15);
    while (!title.empty() && (title.back() == 0 || title.back() == ' ')) title.pop_back();

    // ---- MBC / 容量识别（Pan Docs「The Cartridge Header」）----
    u8 type = rom[0x147];
    mbc = 0;
    if (type == 1 || type == 2 || type == 3) mbc = 1;
    else if (type == 5 || type == 6) mbc = 2;
    else if (type >= 0x0F && type <= 0x13) mbc = 3;
    else if (type >= 0x19 && type <= 0x1E) mbc = 5;
    romBanks = rom.size() / 0x4000;
    ramBanks = (mbc == 2) ? 1 : 0;
    switch (rom[0x149]) {
        case 2: ramBanks = 1; break;    // 8 KB
        case 3: ramBanks = 4; break;    // 32 KB
        case 4: ramBanks = 16; break;   // 128 KB
        case 5: ramBanks = 4; break;
    }
    u8 sum = 0;                                          // 头校验和：sum(0x134..0x14C) 低 8 位 = 0
    for (int i = 0x134; i <= 0x14C; i++) sum = (u8)(sum - rom[i] - 1);
    LOGI("GB ROM: %s 大小=%zu 标题「%s」类型=0x%02X(MBC%d) ROM区=%d RAM区=%d %s 头校验%s",
         path.c_str(), rom.size(), title.c_str(), type, mbc, romBanks, ramBanks, cgb ? "CGB" : "DMG",
         sum == rom[0x14D] ? "OK" : "不符（仍继续）");
    memset(eram, 0, sizeof(eram));
    savDirty = false;
    Reset();
    return true;
}

void GB::Reset()
{
    memset(vram, 0, sizeof(vram));
    memset(wram, 0, sizeof(wram)); memset(oam, 0, sizeof(oam));
    memset(io, 0, sizeof(io)); memset(hram, 0, sizeof(hram));
    io[0x55] = 0xFFu;                         // CGB HDMA5 空闲读回 0xFF
    ie = 0; iff = 0xE1;                       // IF 高 3 位恒 1（Pan Docs）
    a = cgb ? 0x11 : 0x01; f = 0xB0; b = 0x00; c = 0x13; d = 0x00; e = 0xD8; h = 0x01; l = 0x4D;
    sp = 0xFFFE; pc = 0x100;
    ime = true; eiDelay = 0; halted = false; stoped = false;
    cyc = 0; instrCount = 0; divCnt = 0xABCC; // DIV 复位值 0xAB（Pan Docs「Power-up sequence」）
    tima = 0; tma = 0; tac = 0xF8;
    line = 0; lineT = 0; frameDone = false; frameCount = 0;
    lcdc = 0x91; stat = 0x85; scy = scx = 0; lyc = 0;         // ★ 第 84 轮：PPU 复位值（Pan Docs「Power-up sequence」）
    bgp = 0xFC; obp0 = 0x00; obp1 = 0x00; wy = 0; wx = 0; winLine = 0;
    memset(fb, 0, sizeof(fb)); memset(fbC, 0, sizeof(fbC));
    memset(bgPalRam, 0, sizeof(bgPalRam)); memset(obPalRam, 0, sizeof(obPalRam));
    bgPalIdx = obPalIdx = 0; vramHi = 0; wramHi = 0;
    memset(rtcLatch, 0, sizeof(rtcLatch)); rtcLatched = false; rtcT = 0;
    // CGB 复位调色板（pandocs「CGB Palettes」：BGP 默认 = 经典 4 灰度）
    static const u16 kCgbDef[8] = {0x7FFF, 0x56B5, 0x294A, 0x0000, 0x7FFF, 0x56B5, 0x294A, 0x0000};
    for (int i = 0; i < 8; i++) {
        bgPalRam[i * 2] = (u8)(kCgbDef[i] & 0xFF); bgPalRam[i * 2 + 1] = (u8)(kCgbDef[i] >> 8);
        obPalRam[i * 2] = (u8)(kCgbDef[i] & 0xFF); obPalRam[i * 2 + 1] = (u8)(kCgbDef[i] >> 8);
    }
    snd.Reset();
    romBank = 1; ramBank = 0; ramEnable = false; mbc1Mode = false;
    keys = 0x0F; btns = 0x0F; keySel = 0x10;
    if (!rom.empty()) {
        u32 n0 = rom.size() >= 0x4000 ? 0x4000 : (u32)rom.size();
        memcpy(rom0, rom.data(), n0);
        if (rom.size() > 0x4000) MapRomBank(1);
    }
}

u8 GB::IoRd(u8 off)
{
    switch (off) {
        case 0x00: {                          // P1：4+4 矩阵，按下 = 0；bit4=0 选方向组、bit5=0 选按键组
            u8 lo = 0x0F;
            if (!(keySel & 0x10)) lo &= keys;         // 方向组 (Right/Left/Up/Down)
            if (!(keySel & 0x20)) lo &= btns;         // R1790: 按键组 (A/B/Select/Start)
            return (u8)((keySel & 0x30) | lo);
        }
        case 0x04: return (u8)(divCnt >> 8);
        case 0x05: return tima;
        case 0x06: return tma;
        case 0x07: return (u8)(0xF8 | (tac & 7));
        case 0x0F: return iff;
        case 0x40: return lcdc;
        case 0x41: {                                       // R1888: 真机 4 模式 STAT（含 CGB 双速缩放 + LCD 关时 mode=0/LYC=0）
            if (!(lcdc & 0x80)) return (u8)(0x80 | (stat & 0x78));
            const bool dbl = cgb && ((io[0x4D] & 0x80u) != 0);
            const u32 oamEnd  = dbl ? 160u : 80u;
            const u32 xferEnd = dbl ? 504u : 252u;
            u8 mode = 0;
            if (line >= 144) mode = 1;
            else if (lineT < oamEnd) mode = 2;
            else if (lineT < xferEnd) mode = 3;
            else mode = 0;
            return (u8)(0x80 | (stat & 0x78) | ((u8)line == lyc ? 4 : 0) | mode);
        }
        case 0x42: return scy;
        case 0x43: return scx;
        case 0x44: return (u8)line;                       // LY 只读
        case 0x45: return lyc;
        case 0x47: return bgp;
        case 0x48: return obp0;
        case 0x49: return obp1;
        case 0x4A: return wy;
        case 0x4B: return wx;
        case 0x4D: return cgb ? (u8)(io[0x4D] | 0x7Eu) : 0xFFu; // R1867: CGB KEY1 速度寄存器
        case 0x4F: return (u8)(0xFE | vramHi);                  // VBK（bit0 = bank）
        case 0x55: return cgb ? io[0x55] : 0xFFu;               // CGB HDMA5: bit7=1 空闲, bit7=0 剩余块数-1
        case 0x68: return (u8)(0x40 | (bgPalIdx & 0x3F) | (bgPalIdx & 0x80));
        case 0x69: return bgPalRam[bgPalIdx & 0x3F];
        case 0x6A: return (u8)(0x40 | (obPalIdx & 0x3F) | (obPalIdx & 0x80));
        case 0x6B: return obPalRam[obPalIdx & 0x3F];
        case 0x70: return (u8)(0xF8 | (wramHi & 7));           // R1790: SVBK (WRAM bank) 读回
        default:
            if (off >= 0x30 && off <= 0x3F) return snd.waveRam[off - 0x30]; // ★ R1790: 补 <=0x3F 上限，消除 0x40..0x7F 越界读 snd.out[]
            if (snd.Handles(off)) return snd.IoRd(off);
            return io[off & 0x7F];
    }
}

void GB::IoWr(u8 off, u8 v)
{
    switch (off) {
        case 0x00: keySel = v; io[0x00] = v; break;
        case 0x04: divCnt = 0; break;         // 写 DIV ⇒ 清零
        case 0x05: tima = v; break;
        case 0x06: tma = v; break;
        case 0x07: tac = v; break;
        case 0x0F: iff = (u8)(v | 0xE0); break;
        case 0x40:
            if (!(v & 0x80) && (lcdc & 0x80)) { line = 0; lineT = 0; winLine = 0; }   // 关 LCD ⇒ LY/lineT 清零
            lcdc = v; break;
        case 0x41: stat = (u8)((stat & 7) | (v & 0x78)); break;            // 模式位只读
        case 0x42: scy = v; break;
        case 0x43: scx = v; break;
        case 0x44: break;                                                  // LY 只读
        case 0x45:
            lyc = v;
            if ((lcdc & 0x80) && line == (int)lyc && (stat & 0x40)) RaiseIrq(1);
            break;
        case 0x46: {                                       // ★ R1386：OAM DMA（$FF46）
            const u16 pageBase = (u16)(v << 8);
            for (int i = 0; i < 0xA0; i++)
                oam[i] = Rd((u16)(pageBase + i));
            break;
        }
        case 0x47: bgp = v; break;
        case 0x48: obp0 = v; break;
        case 0x49: obp1 = v; break;
        case 0x4A: wy = v; break;
        case 0x4B: wx = v; break;
        case 0x4D: if (cgb) io[0x4D] = (u8)((io[0x4D] & 0x80u) | (v & 0x01u)); break; // R1867: CGB KEY1 准备双速切换
        case 0x4F: vramHi = v & 1; break;                   // VBK：VRAM bank
        case 0x55: {                                        // CGB GDMA / 逐行 HDMA ($FF51-$FF55) 与中止语义
            if (!cgb) { io[0x55] = 0xFFu; break; }
            auto copyBlocks = [&](int blocks) {
                u16 src = (u16)(((u16)io[0x51] << 8) | (io[0x52] & 0xF0u));
                u16 dst = (u16)((((u16)(io[0x53] & 0x1Fu)) << 8) | (io[0x54] & 0xF0u));
                const int len = blocks * 16;
                for (int i = 0; i < len; i++) {
                    vram[(u32)vramHi * 0x2000u + ((dst + (u16)i) & 0x1FFFu)] = Rd((u16)(src + (u16)i));
                }
                src = (u16)(src + (u16)len);
                dst = (u16)(dst + (u16)len);
                io[0x51] = (u8)(src >> 8); io[0x52] = (u8)(src & 0xF0u);
                io[0x53] = (u8)((dst >> 8) & 0x1Fu); io[0x54] = (u8)(dst & 0xF0u);
                return dst;
            };
            if (!(v & 0x80u)) {
                if (!(io[0x55] & 0x80u)) {
                    // 进行中的 HDMA 写 bit7=0 ⇒ 中止传输，不拷贝
                    io[0x55] |= 0x80u;
                } else {
                    // GDMA：立即拷贝全部块
                    copyBlocks((int)(v & 0x7Fu) + 1);
                    io[0x55] = 0xFFu;
                }
            } else {
                // 启动逐行 HDMA；剩余块数 - 1 存入 io[0x55] 低 7 位
                io[0x55] = (u8)(v & 0x7Fu);
                if (!(lcdc & 0x80u)) {
                    // LCD 关闭时启动 HDMA 按 Pan Docs 立即传 1 块
                    const u16 ndst = copyBlocks(1);
                    if ((io[0x55] & 0x7Fu) == 0 || ndst >= 0x2000u) io[0x55] = 0xFFu;
                    else io[0x55] = (u8)((io[0x55] & 0x7Fu) - 1u);
                }
            }
            break;
        }
        case 0x70: wramHi = v & 7; break;                   // SVBK：WRAM bank（0 视作 1）
        case 0x68: bgPalIdx = v; break;
        case 0x69:
            bgPalRam[bgPalIdx & 0x3F] = v;
            if (bgPalIdx & 0x80) bgPalIdx = (u8)((bgPalIdx + 1) & 0xBF);   // bit7 自动增量（bit6 恒 0）
            break;
        case 0x6A: obPalIdx = v; break;
        case 0x6B:
            obPalRam[obPalIdx & 0x3F] = v;
            if (obPalIdx & 0x80) obPalIdx = (u8)((obPalIdx + 1) & 0xBF);
            break;
        case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
        case 0x38: case 0x39: case 0x3A: case 0x3B: case 0x3C: case 0x3D: case 0x3E: case 0x3F:
            snd.waveRam[off - 0x30] = v; break;   // 波形 RAM（电源关也可写）
        default:
            if (snd.Handles(off)) { snd.IoWr(*this, off, v); return; }
            io[off & 0x7F] = v; break;
    }
}

static inline void GbRefreshRtcLatch(GB& g)
{
    const u64 sec = g.rtcT >> 22;   // 4194304 == 1<<22
    g.rtcLatch[0] = (u8)(sec % 60u);
    g.rtcLatch[1] = (u8)((sec / 60u) % 60u);
    g.rtcLatch[2] = (u8)((sec / 3600u) % 24u);
    const u64 days = sec / 86400u;
    const u16 day = (u16)(days & 0x1FFu);
    const u8 carry = (days >= 512u) ? 0x80u : 0u;
    g.rtcLatch[3] = (u8)(day & 0xFFu);
    g.rtcLatch[4] = (u8)((g.rtcLatch[4] & 0xC0u) | carry | ((day >> 8) & 1u));
}

u8 GB::Rd(u16 a)
{
    if (a < 0x4000) return rom0[a];
    if (a < 0x8000) return romN[a - 0x4000];
    if (a < 0xA000) return vram[(u32)vramHi * 0x2000u + (a - 0x8000)];
    if (a < 0xC000) {
        if (mbc == 3 && ramBank >= 8) {                     // RTC 寄存器读（严格限定 8..12 防越界）
            static const u8 kRtcMask[5] = {0x3F, 0x3F, 0x1F, 0xFF, 0xC1};
            int n = ramBank - 8;
            if (n < 0 || n >= 5 || !rtcLatched) return 0xFF;
            GbRefreshRtcLatch(*this);
            return (u8)(rtcLatch[n] & kRtcMask[n]);
        }
        if (!ramEnable) return 0xFF;
        if (mbc == 2) return (u8)(eram[(a - 0xA000) & 0x1FF] | 0xF0);   // MBC2：512x4 位
        const u32 rb = (mbc == 1 && !mbc1Mode) ? 0u
                     : (ramBanks > 0 ? (u32)(ramBank % ramBanks) : (u32)(ramBank & 3));
        return eram[(rb * 0x2000u + (a - 0xA000u)) % sizeof(eram)];
    }
    if (a < 0xFE00) {
        u32 o = (a >= 0xE000) ? (u32)(a - 0xE000) : (u32)(a - 0xC000); // ★ R1790: Echo RAM 0xE000..0xFDFF 精确镜像 0xC000..0xDDFF，消除 bank7 越界
        if (o < 0x1000) return wram[o];                        // bank0 固定
        u8 wb = wramHi ? wramHi : 1;                           // D000-DFFF / F000-FDFF = SVBK bank（0 视作 1）
        return wram[(u32)wb * 0x1000u + (o - 0x1000)];
    }
    if (a < 0xFEA0) return oam[a - 0xFE00];
    if (a < 0xFF00) return 0xFF;              // 未用区
    if (a < 0xFF80) return IoRd((u8)(a & 0xFF));
    if (a < 0xFFFF) return hram[a - 0xFF80];
    return ie;
}

void GB::Wr(u16 a, u8 v)
{
    if (a < 0x8000) {                         // ---- MBC 控制区（ROM 区写入被 MBC 吃掉）----
        if (mbc == 1) {
            if (a < 0x2000) ramEnable = (v & 0x0F) == 0x0A;
            else if (a < 0x4000) {
                const u8 lo = (u8)((v & 0x1F) ? (v & 0x1F) : 1);
                MapRomBank((u16)(((ramBank & 3u) << 5) | lo));
            } else if (a < 0x6000) {
                ramBank = v & 3;
                const u8 lo = (u8)((romBank & 0x1F) ? (romBank & 0x1F) : 1);
                MapRomBank((u16)(((ramBank & 3u) << 5) | lo));
            } else mbc1Mode = (v & 1) != 0;
        } else if (mbc == 2) {                                 // ★ R1790: MBC2（地址 bit8=0 开关 RAM，bit8=1 切 4 位 ROM bank）
            if (a < 0x4000) {
                if ((a & 0x0100) == 0) ramEnable = (v & 0x0F) == 0x0A;
                else MapRomBank((u16)((v & 0x0F) ? (v & 0x0F) : 1));
            }
        } else if (mbc == 3) {
            if (a < 0x2000) ramEnable = (v & 0x0F) == 0x0A;
            else if (a < 0x4000) MapRomBank((u8)((v & 0x7F) ? (v & 0x7F) : 1));
            else if (a < 0x6000) {
                if (v & 8) ramBank = (u8)(8 + (v & 7));     // ★ RTC 寄存器号 8-12（第 86 轮）
                else ramBank = v & 3;
            } else {
                rtcLatched = ((v & 1) != 0);                // 0x6000-0x7FFF：latch 开关
                if (rtcLatched) GbRefreshRtcLatch(*this);
            }
        } else if (mbc == 5) {
            if (a < 0x2000) ramEnable = (v & 0x0F) == 0x0A;
            else if (a < 0x3000) MapRomBank((u16)((romBank & 0x100) | v));   // R1340: 9 位，不能截断
            else if (a < 0x4000) MapRomBank((u16)(((v & 1) << 8) | (romBank & 0xFF)));   // R1340: 同上
            else if (a < 0x6000) ramBank = v & 0x0F;
        }
        return;
    }
    if (a < 0xA000) { vram[(u32)vramHi * 0x2000u + (a - 0x8000)] = v; return; }
    if (a < 0xC000) {
        if (!ramEnable) return;
        if (mbc == 3 && ramBank >= 8) {                     // MBC3 RTC 寄存器写入（S/M/H/DL/DH、Halt、Carry）
            const int n = ramBank - 8;
            if (n >= 0 && n < 5) {
                u64 totalSec = rtcT >> 22;
                u64 subT = rtcT & ((1ull << 22) - 1ull);
                u32 sec = (u32)(totalSec % 60u);
                u32 min = (u32)((totalSec / 60u) % 60u);
                u32 hr  = (u32)((totalSec / 3600u) % 24u);
                u32 day = (u32)((totalSec / 86400u) & 0x1FFu);
                if (n == 0) { sec = (u32)(v & 0x3Fu); subT = 0; }
                else if (n == 1) { min = (u32)(v & 0x3Fu); }
                else if (n == 2) { hr  = (u32)(v & 0x1Fu); }
                else if (n == 3) { day = (day & 0x100u) | (u32)v; }
                else if (n == 4) {
                    day = (day & 0xFFu) | (((u32)(v & 1u)) << 8);
                    rtcLatch[4] = (u8)((v & 0xC0u) | (v & 1u));
                }
                const u64 newSec = (u64)day * 86400ull + (u64)hr * 3600ull + (u64)min * 60ull + (u64)sec;
                rtcT = (newSec << 22) | subT;
                if (rtcLatched) GbRefreshRtcLatch(*this);
            }
            return;
        }
        if (mbc == 2) eram[(a - 0xA000) & 0x1FF] = (u8)(v & 0x0F);
        else {
            const u32 rb = (mbc == 1 && !mbc1Mode) ? 0u
                         : (ramBanks > 0 ? (u32)(ramBank % ramBanks) : (u32)(ramBank & 3));
            eram[(rb * 0x2000u + (a - 0xA000u)) % sizeof(eram)] = v;
        }
        savDirty = true; savWrites++;
        return;
    }
    if (a < 0xFE00) {
        u32 o = (a >= 0xE000) ? (u32)(a - 0xE000) : (u32)(a - 0xC000); // ★ R1790: 精确镜像 0xC000..0xDDFF，消除 bank7 越界写崩
        if (o < 0x1000) { wram[o] = v; return; }
        u8 wb = wramHi ? wramHi : 1;
        wram[(u32)wb * 0x1000u + (o - 0x1000)] = v;
        return;
    }
    if (a < 0xFEA0) { oam[a - 0xFE00] = v; return; }
    if (a < 0xFF00) return;
    if (a < 0xFF80) { IoWr((u8)(a & 0xFF), v); return; }
    if (a < 0xFFFF) { hram[a - 0xFF80] = v; return; }
    ie = v;
}

// ============================================================================
// ERAM 存档：只读写当前核心可映射的范围，保留现有文件中超出的部分。
// ============================================================================
bool GB::SaveLoadFile(const std::string& path)
{
    if (ramBanks <= 0) { LOGI("GB 存档: 卡带无 RAM ⇒ 跳过"); return false; }
    std::vector<u8> bytes;
    if (!yandroid::ReadBinaryFile(path, bytes)) return false;
    const size_t cap = RamBytes();
    const size_t got = std::min(bytes.size(), cap);
    memcpy(eram, bytes.data(), got);
    savDirty = false;
    LOGI("GB 存档: 已载入 %s（%zu/%zu 字节）", path.c_str(), got, cap);
    return true;
}

bool GB::SaveFlushFile(const std::string& path, bool force)
{
    if (!savEnabled) return false;
    if (!ramBanks) return true;
    if (!savDirty && !force) return true;
    const size_t cap = RamBytes();
    if (!yandroid::WriteFixedBatteryFile(path, eram, cap)) {
        LOGE("GB 存档: 无法保存 %s", path.c_str());
        return false;
    }
    savDirty = false;
    LOGI("GB 存档: 已落盘 %s（%zu 字节）", path.c_str(), cap);
    return true;
}

// ============================================================================
// 定时器与行推进（Pan Docs「Timer and Divider」；456 T/行 × 154 行 = 70224 T/帧）
// ============================================================================
void GB::TickTimer(u32 t)
{
    const bool dblSpeed = cgb && ((io[0x4D] & 0x80u) != 0);
    const u32 baseT = dblSpeed ? (t >> 1) : t;              // R1867: CGB 双速下 APU/RTC/PPU 仍按 4MHz 基频推进
    const u32 lineLimit = dblSpeed ? 912u : 456u;
    const u32 hblankAt  = dblSpeed ? 504u : 252u;           // R1888: Mode 3 -> Mode 0 HBlank 渲染边沿
    snd.Tick(*this, baseT);                                 // ★ 第 85 轮：APU 随同推进（产样/帧序列/频率定时器）
    if (!(rtcLatch[4] & 0x40u)) {                           // MBC3 RTC Halt (bit6) 冻结计时
        const u64 prevSec = rtcT >> 22;
        rtcT += baseT;
        constexpr u64 kRtc512DaysT = 512ull * 86400ull << 22;
        if (rtcT >= kRtc512DaysT) {
            rtcT -= kRtc512DaysT;
            rtcLatch[4] |= 0x80u;
        }
        if (rtcLatched && (rtcT >> 22) != prevSec) {
            GbRefreshRtcLatch(*this);
        }
    }
    // R1822/R1888: 解析式批量推进 divCnt/TIMA/lineT，两阶段边沿切分（HBlank 渲染 + 换行 OAM/LYC）
    static const u8 kTimaShift[4] = { 10, 4, 6, 8 };
    const bool timaOn = (tac & 4) != 0;
    const u8 timaShift = kTimaShift[tac & 3];
    u32 rem = t;
    while (rem > 0) {
        u32 nextEdge = lineLimit;
        if (line < 144 && lineT < hblankAt) nextEdge = hblankAt;
        const u32 toEdge = (lineT < nextEdge) ? (nextEdge - lineT) : 1u;
        const u32 step = (rem < toEdge) ? rem : toEdge;
        const u32 oldDiv = divCnt;
        divCnt = (u16)(oldDiv + step);
        if (timaOn) {
            const u32 ticks = ((oldDiv + step) >> timaShift) - (oldDiv >> timaShift);
            if (ticks > 0) {
                const u32 nt = (u32)tima + ticks;
                if (nt < 256u) {
                    tima = (u8)nt;
                } else {
                    for (u32 k = 0; k < ticks; k++) {
                        tima++;
                        if (tima == 0) { tima = tma; RaiseIrq(2); }
                    }
                }
            }
        }
        rem -= step;
        const u32 prevLineT = lineT;
        lineT += step;
        // 边沿 1：跨过 Mode 3 -> Mode 0 (HBlank) 时渲染本行、触发 HBlank STAT IRQ 与 CGB 逐行 HDMA
        if (line < 144 && prevLineT < hblankAt && lineT >= hblankAt && (lcdc & 0x80)) {
            if (!stoped) RenderLine(line);
            if (stat & 0x08) RaiseIrq(1);
            if (cgb && !(io[0x55] & 0x80u)) {
                u16 src = (u16)(((u16)io[0x51] << 8) | (io[0x52] & 0xF0u));
                u16 dst = (u16)((((u16)(io[0x53] & 0x1Fu)) << 8) | (io[0x54] & 0xF0u));
                for (int i = 0; i < 16; i++) {
                    vram[(u32)vramHi * 0x2000u + ((dst + (u16)i) & 0x1FFFu)] = Rd((u16)(src + (u16)i));
                }
                src = (u16)(src + 16u);
                dst = (u16)(dst + 16u);
                io[0x51] = (u8)(src >> 8); io[0x52] = (u8)(src & 0xF0u);
                io[0x53] = (u8)((dst >> 8) & 0x1Fu); io[0x54] = (u8)(dst & 0xF0u);
                if ((io[0x55] & 0x7Fu) == 0 || dst >= 0x2000u) io[0x55] = 0xFFu;
                else io[0x55] = (u8)((io[0x55] & 0x7Fu) - 1u);
            }
        }
        // 边沿 2：换行（进入下一扫描线 Mode 2 OAM 或 VBlank）
        if (lineT >= lineLimit) {
            lineT = 0;
            line++;
            if (line >= frameLines) {
                line = 0; frameDone = true; frameCount++;
            }
            if (lcdc & 0x80) {
                if (line < 144) {
                    if (stat & 0x20) RaiseIrq(1);
                    if (line == (int)lyc && (stat & 0x40)) RaiseIrq(1);
                } else if (line == 144) {
                    RaiseIrq(0);
                    if (stat & 0x10) RaiseIrq(1);
                    winLine = 0;
                }
            }
        }
    }
}

// ============================================================================
// PPU：一行 BG + 窗口 + OBJ ⇒ fb（每像素 = 灰度档 0-3，BGP/OBP 已映射）
// 规格出处：pandocs「VRAM Tiles/Tilemaps」「Window」「OAM」「PPU Rendering」
// ============================================================================
static inline u16 CgbCol(const u8* ram, int pal, int ci)
{
    int o = (pal * 8 + ci * 2) & 0x3F;
    return (u16)(ram[o] | (ram[o + 1] << 8));         // BGR555 原样（外壳负责换算显示）
}

void GB::RenderLine(int y)
{
    u8* dst = &fb[y * 160];
    bool lcdOn = (lcdc & 0x80) != 0;
    if (!lcdOn) { memset(dst, 0, 160); return; }

    // ---- BG（LCDC bit0；bit3 地图区；bit4 瓦片数据区 0=8800 有符号 / 1=8000 无符号）----
    u16 tileData = (lcdc & 0x10) ? 0x8000 : 0x8800;
    u16 bgMap    = (lcdc & 0x08) ? 0x9C00 : 0x9800;
    u16 winMap   = (lcdc & 0x40) ? 0x9C00 : 0x9800;
    const bool dmgBgOff = !cgb && !(lcdc & 0x01u);
    bool winOn   = !dmgBgOff && (lcdc & 0x20) && wy <= y && wx < 167;  // DMG LCDC.0=0 同时关闭 BG/Window
    u8  bgPix[160];
    bool bgNon0[160];
    bool bgPrio[160] = {};
    for (int x = 0; x < 160; x++) {
        static const u16 kGray[4] = {0x7FFF, 0x56B5, 0x294A, 0x0000};
        if (dmgBgOff) {
            bgPix[x] = 0; bgNon0[x] = false; bgPrio[x] = false;
            dst[x] = 0; fbC[y * 160 + x] = kGray[0];
            continue;
        }
        u16 map; int ty, tx;
        bool useWin = winOn && x >= (int)wx - 7;                 // 窗口左缘 = WX-7
        if (useWin) {
            map = winMap;
            ty = winLine;                                        // 窗口用自己的行计数
            tx = x - ((int)wx - 7);
        } else {
            map = bgMap;
            ty = (y + scy) & 255;
            tx = (x + scx) & 255;
        }
        u16 mo = (map - 0x8000) + ((ty >> 3) << 5) + (tx >> 3);
        u8 me = vram[mo];
        u8 attr = 0;
        if (cgb) attr = vram[0x2000u + mo];                      // CGB 属性在 VRAM bank1
        s8 ti8; u16 taddr;
        if (lcdc & 0x10) { taddr = (u16)(0x8000 + (u16)me * 16); }
        else { ti8 = (s8)me; taddr = (u16)(0x9000 + ti8 * 16); }
        if (cgb && (attr & 0x08)) taddr += 0x2000;               // attr bit3 = 瓦片在 bank1
        int ty7 = ty & 7, tx7 = tx & 7;
        if (cgb && (attr & 0x20)) tx7 = 7 - tx7;                 // attr bit5 水平翻转
        if (cgb && (attr & 0x40)) ty7 = 7 - ty7;                 // attr bit6 垂直翻转
        u16 to = (taddr - 0x8000) + ty7 * 2;
        u8 lo = vram[to], hi = vram[to + 1];
        int bit = 7 - tx7;                                  // 2bpp：高位面在 hi 字节
        u8 ci = (u8)((((lo >> bit) & 1) | (((hi >> bit) & 1) << 1)));
        bgPix[x] = (u8)((bgp >> (ci * 2)) & 3);
        bgNon0[x] = ci != 0;
        bgPrio[x] = cgb && ((attr & 0x80u) != 0);           // CGB BG-to-OAM 优先位
        dst[x] = bgPix[x];
        fbC[y * 160 + x] = cgb ? CgbCol(bgPalRam, attr & 7, ci) : kGray[bgPix[x]];
    }
    if (winOn) winLine++;

    // ---- OBJ（LCDC bit1；bit2 尺寸 8x8/8x16；每行最多 10 个，按 OAM 序取前 10 个含本行的）----
    if (lcdc & 0x02) {
        int drawn = 0;
        bool spriteHere[160] = {};
        u8  spriteCol[160];
        int spriteX[160];
        bool spritePrio[160];
        u8  objCi[160];
        u8  objPalOfs[160];
        for (int i = 0; i < 40 && drawn < 10; i++) {
            u8 oy = oam[i * 4], ox = oam[i * 4 + 1], t = oam[i * 4 + 2], at = oam[i * 4 + 3];
            int top = (int)oy - 16;
            int h = (lcdc & 0x04) ? 16 : 8;
            if (y < top || y >= top + h) continue;
            drawn++;
            int row = y - top;
            if (at & 0x40) row = h - 1 - row;                    // Y 翻转
            u8 tsel = (u8)((lcdc & 0x04) ? ((t & 0xFE) + (row >= 8 ? 1 : 0)) : t);
            int inRow = row & 7;
            u16 to = (u16)(tsel * 16 + inRow * 2);
            if (cgb && (at & 0x08u)) to = (u16)(to + 0x2000u);   // CGB OBJ VRAM Bank 1
            u8 lo = vram[to], hi = vram[to + 1];
            for (int px = 0; px < 8; px++) {
                int x = (int)ox - 8 + px;
                if (x < 0 || x >= 160) continue;
                int col = px;
                if (at & 0x20) col = 7 - px;                     // X 翻转
                int bit = 7 - col;
                u8 ci = (u8)((((lo >> bit) & 1) | (((hi >> bit) & 1) << 1)));
                if (!ci) continue;
                // CGB 默认按 OAM 下标小者优先；DMG 按小 X 优先（同 X 小 OAM 下标优先）
                if (spriteHere[x] && (cgb || ox >= spriteX[x])) continue;
                spriteHere[x] = true;
                objCi[x] = ci;
                objPalOfs[x] = (u8)(at & 7);
                spriteCol[x] = (u8)(((at & 0x10) ? obp1 : obp0) >> (ci * 2) & 3);
                spriteX[x] = ox;
                spritePrio[x] = (at & 0x80) != 0;
            }
        }
        for (int x = 0; x < 160; x++) {
            if (!spriteHere[x]) continue;
            // CGB LCDC.0=0 时 OBJ 始终压过 BG；否则 BG 色非 0 且 (OBJ.bit7 || BG.attr.bit7) 时 BG 在上
            const bool bgWins = (lcdc & 0x01u) && bgNon0[x] && (spritePrio[x] || bgPrio[x]);
            if (bgWins) continue;
            dst[x] = spriteCol[x];
            {
                static const u16 kGray[4] = {0x7FFF, 0x56B5, 0x294A, 0x0000};
                fbC[y * 160 + x] = cgb ? CgbCol(obPalRam, objPalOfs[x], objCi[x]) : kGray[spriteCol[x]];
            }
        }
    }
}

// ============================================================================
// SM83 指令集（家族划分照 pastraiser 全表；寄存器序 y/z=0..7：B C D E H L (HL) A）
// ============================================================================
static inline u8 RdHL(GB& g) { g.TickTimer(4); return g.Rd(GB_HL(g)); }     // (HL) 多 4T
static inline void WrHL(GB& g, u8 v) { g.TickTimer(4); g.Wr(GB_HL(g), v); }

void GB::InterruptCheck()
{
    if (eiDelay > 0 && --eiDelay == 0) ime = true;
    if (halted) {
        if (ie & iff & 0x1F) halted = false;                 // 唤醒与 IME 无关
        else return;
    }
    if (!ime) return;
    u8 pend = ie & iff & 0x1F;
    if (!pend) return;
    int bit = 0;
    while (!(pend & 1)) { pend >>= 1; bit++; }
    iff = (u8)(iff & ~(1 << bit));
    ime = false;
    TickTimer(20);                                           // 进栈 5 M 周期
    sp = (u16)(sp - 2);
    Wr((u16)(sp + 1), (u8)(pc >> 8)); Wr(sp, (u8)pc);
    pc = (u16)(0x40 + bit * 8);
}

void GB::Step()
{
    InterruptCheck();
    if (halted) { TickTimer(4); return; }
    u8 op = Rd(pc); pc++;
    TickTimer(4);
    instrCount++;
    u8 y = (op >> 3) & 7;

    auto imm8 = [&]() { u8 v = Rd(pc); pc++; TickTimer(4); return v; };
    auto imm16 = [&]() { u16 lo = Rd(pc), hi = Rd(pc + 1); pc = (u16)(pc + 2); TickTimer(8); return (u16)(lo | (hi << 8)); };
    auto getR = [&](int r) -> u8 {
        switch (r) {
            case 0: return b; case 1: return c; case 2: return d; case 3: return e;
            case 4: return h; case 5: return l; case 6: return RdHL(*this);
            default: return a;
        }
    };
    auto setR = [&](int r, u8 v) {
        switch (r) {
            case 0: b = v; break; case 1: c = v; break; case 2: d = v; break; case 3: e = v; break;
            case 4: h = v; break; case 5: l = v; break; case 6: WrHL(*this, v); break;
            default: a = v; break;
        }
    };
    auto addA = [&](u8 v, bool withCy) {
        u8 cIn = withCy && (f & FC) ? 1 : 0;
        u16 r = (u16)a + v + cIn;
        f = (u8)(((r & 0xFF) ? 0 : FZ) | ((((a & 0xF) + (v & 0xF) + cIn) > 0xF) ? FH : 0)
                 | ((r > 0xFF) ? FC : 0));
        a = (u8)r;
    };
    auto subA = [&](u8 v, bool withCy, bool onlyCmp) {
        u8 cIn = withCy && (f & FC) ? 1 : 0;
        u16 r = (u16)a - v - cIn;
        f = (u8)(((r & 0xFF) ? 0 : FZ) | FN | ((((a & 0xF) - (v & 0xF) - cIn) & 0x10) ? FH : 0)
                 | ((r & 0x100) ? FC : 0));
        if (!onlyCmp) a = (u8)r;
    };
    auto alu = [&](int code, u8 v) {
        switch (code) {
            case 0: addA(v, false); break;
            case 1: addA(v, true); break;
            case 2: subA(v, false, false); break;
            case 3: subA(v, true, false); break;
            case 4: a &= v; f = (u8)((a ? 0 : FZ) | FH); break;
            case 5: a ^= v; f = (u8)(a ? 0 : FZ); break;
            case 6: a |= v; f = (u8)(a ? 0 : FZ); break;
            default: subA(v, false, true); break;
        }
    };
    auto push16 = [&](u16 v) {
        TickTimer(4);
        sp = (u16)(sp - 2);
        Wr((u16)(sp + 1), (u8)(v >> 8)); Wr(sp, (u8)v);
        TickTimer(4);
    };

    // ---- 规则块 1：LD r,r'（0x40-0x7F；0x76=HALT）----
    if (op >= 0x40 && op <= 0x7F && op != 0x76) {
        setR(y, getR(op & 7));
        return;
    }
    // ---- 规则块 2：ALU A,r（0x80-0xBF）----
    if (op >= 0x80 && op <= 0xBF) {
        alu(y, getR(op & 7));
        return;
    }
    // ---- 规则块 3：CB 前缀 ----
    if (op == 0xCB) {
        u8 cb = Rd(pc); pc++; TickTimer(4);
        int cy2 = cb >> 6, ny = (cb >> 3) & 7, nz = cb & 7;
        u8 v = getR(nz);
        if (cy2 == 0) {                                       // RLC/RRC/RL/RR/SLA/SRA/SWAP/SRL
            u8 c;
            switch (ny) {
                case 0: c = (u8)(v >> 7); v = (u8)((v << 1) | c); break;
                case 1: c = (u8)(v & 1);  v = (u8)((v >> 1) | (c << 7)); break;
                case 2: c = (u8)(v >> 7); v = (u8)((v << 1) | (f & FC ? 1 : 0)); break;
                case 3: c = (u8)(v & 1);  v = (u8)((v >> 1) | (f & FC ? 0x80 : 0)); break;
                case 4: c = (u8)(v >> 7); v = (u8)(v << 1); break;
                case 5: c = (u8)(v & 1);  v = (u8)((v & 0x80) | (v >> 1)); break;
                case 6: c = 0;            v = (u8)((v >> 4) | (v << 4)); break;
                default:c = (u8)(v & 1);  v = (u8)(v >> 1); break;
            }
            f = (u8)((v ? 0 : FZ) | (c ? FC : 0));
            setR(nz, v);
            if (nz == 6) TickTimer(4);                        // CB (HL) 读改写共 16T
            return;
        }
        if (cy2 == 1) {                                       // BIT n,r
            f = (u8)((f & FC) | FH | ((v & (1 << ny)) ? 0 : FZ));
            if (nz == 6) TickTimer(4);
            return;
        }
        setR(nz, (u8)(cy2 == 2 ? (v & ~(1 << ny)) : (v | (1 << ny))));   // RES / SET
        if (nz == 6) TickTimer(8);
        return;
    }

    switch (op) {
        case 0x00: return;                                    // NOP
        case 0x10:                                            // STOP / R1867: CGB KEY1 双速切换不挂起
            if (cgb && (io[0x4D] & 0x01u)) {
                io[0x4D] = (u8)((io[0x4D] ^ 0x80u) & 0x80u);
                divCnt = 0;
                pc++;
                TickTimer(4);
                return;
            }
            stoped = true; halted = true; divCnt = 0; pc++; TickTimer(4); return;
        case 0x76: halted = true; return;                     // HALT（HALT bug 边沿未取证 ⇒ 暂不模拟）
        case 0x27: {                                          // DAA（Pan Docs 伪码）
            u8 off = 0;
            if (!(f & FN)) {
                if ((f & FC) || a > 0x99) off |= 0x60;
                if ((f & FH) || (a & 0x0F) > 9) off |= 0x06;
                a = (u8)(a + off);
            } else {
                if (f & FC) off |= 0x60;
                if (f & FH) off |= 0x06;
                a = (u8)(a - off);
            }
            f = (u8)((f & FN) | (a ? 0 : FZ) | ((off & 0x60) ? FC : 0));
            return;
        }
        case 0x2F: a = (u8)~a; f = (u8)((f & (FZ | FC)) | FN | FH); return;
        case 0x37: f = (u8)((f & FZ) | FC); return;
        case 0x3F: f = (u8)((f & FZ) | ((f & FC) ? 0 : FC)); return;
        case 0xF3: ime = false; eiDelay = 0; return;
        case 0xFB: if (!eiDelay) eiDelay = 2; return;         // EI 延迟一指令

        case 0x01: { u16 v = imm16(); b = (u8)(v >> 8); c = (u8)v; return; }
        case 0x11: {
            u16 v = imm16();
            d = (u8)(v >> 8); e = (u8)v;
            return;
        }
        case 0x21: { u16 v = imm16(); h = (u8)(v >> 8); l = (u8)v; return; }
        case 0x31: { u16 v = imm16(); sp = v; return; }
        case 0x09: case 0x19: case 0x29: case 0x39: {         // ADD HL,rr
            u16 rhs = op == 0x09 ? GB_BC(*this) : op == 0x19 ? GB_DE(*this)
                    : op == 0x29 ? GB_HL(*this) : sp;
            u32 before = GB_HL(*this);
            u32 r = before + rhs;
            f = (u8)((f & FZ) | ((((before & 0xFFF) + (rhs & 0xFFF)) > 0xFFF) ? FH : 0)
                     | ((r > 0xFFFF) ? FC : 0));
            h = (u8)(r >> 8); l = (u8)r;
            TickTimer(4);
            return;
        }
        case 0xE8: {                                          // ADD SP,r8（16T）
            s8 r8 = (s8)imm8();
            f = (u8)((((sp & 0xF) + (r8 & 0xF)) > 0xF ? FH : 0)
                     | ((((sp & 0xFF) + (r8 & 0xFF)) > 0xFF) ? FC : 0));
            sp = (u16)(sp + r8);
            TickTimer(8);
            return;
        }
        case 0xF8: {                                          // LD HL,SP+r8（12T）
            s8 r8 = (s8)imm8();
            u16 r = (u16)(sp + r8);
            f = (u8)((((sp & 0xF) + (r8 & 0xF)) > 0xF ? FH : 0)
                     | ((((sp & 0xFF) + (r8 & 0xFF)) > 0xFF) ? FC : 0));
            h = (u8)(r >> 8); l = (u8)r;
            TickTimer(4);
            return;
        }
        case 0xF9: sp = GB_HL(*this); TickTimer(4); return;
        case 0x08: {                                          // LD (a16),SP（20T）
            u16 ad = imm16();
            Wr((u16)(ad + 1), (u8)(sp >> 8)); Wr(ad, (u8)sp);
            TickTimer(8);
            return;
        }

        case 0x02: Wr(GB_BC(*this), a); TickTimer(4); return;
        case 0x12: Wr(GB_DE(*this), a); TickTimer(4); return;
        case 0x22: { u16 hl = GB_HL(*this); Wr(hl, a); hl++; h = (u8)(hl >> 8); l = (u8)hl; TickTimer(4); return; }
        case 0x32: { u16 hl = GB_HL(*this); Wr(hl, a); hl--; h = (u8)(hl >> 8); l = (u8)hl; TickTimer(4); return; }
        case 0x0A: a = Rd(GB_BC(*this)); TickTimer(4); return;
        case 0x1A: a = Rd(GB_DE(*this)); TickTimer(4); return;
        case 0x2A: { u16 hl = GB_HL(*this); a = Rd(hl); hl++; h = (u8)(hl >> 8); l = (u8)hl; TickTimer(4); return; }
        case 0x3A: { u16 hl = GB_HL(*this); a = Rd(hl); hl--; h = (u8)(hl >> 8); l = (u8)hl; TickTimer(4); return; }
        case 0xE0: { u8 ad = imm8(); Wr((u16)(0xFF00 + ad), a); TickTimer(4); return; }
        case 0xF0: { u8 ad = imm8(); a = Rd((u16)(0xFF00 + ad)); TickTimer(4); return; }
        case 0xE2: Wr((u16)(0xFF00 + c), a); TickTimer(4); return;
        case 0xF2: a = Rd((u16)(0xFF00 + c)); TickTimer(4); return;
        case 0xEA: { u16 ad = imm16(); Wr(ad, a); TickTimer(4); return; }
        case 0xFA: { u16 ad = imm16(); a = Rd(ad); TickTimer(4); return; }

        case 0x03: { u16 v = (u16)(GB_BC(*this) + 1); b = (u8)(v >> 8); c = (u8)v; TickTimer(4); return; }
        case 0x13: { u16 v = (u16)(GB_DE(*this) + 1); d = (u8)(v >> 8); e = (u8)v; TickTimer(4); return; }
        case 0x23: { u16 v = (u16)(GB_HL(*this) + 1); h = (u8)(v >> 8); l = (u8)v; TickTimer(4); return; }
        case 0x33: sp++; TickTimer(4); return;
        case 0x0B: { u16 v = (u16)(GB_BC(*this) - 1); b = (u8)(v >> 8); c = (u8)v; TickTimer(4); return; }
        case 0x1B: { u16 v = (u16)(GB_DE(*this) - 1); d = (u8)(v >> 8); e = (u8)v; TickTimer(4); return; }
        case 0x2B: { u16 v = (u16)(GB_HL(*this) - 1); h = (u8)(v >> 8); l = (u8)v; TickTimer(4); return; }
        case 0x3B: sp--; TickTimer(4); return;

        case 0x07: { u8 c = (u8)(a >> 7); a = (u8)((a << 1) | c); f = (u8)(c ? FC : 0); return; }
        case 0x0F: { u8 c = (u8)(a & 1);  a = (u8)((a >> 1) | (c << 7)); f = (u8)(c ? FC : 0); return; }
        case 0x17: { u8 c = (u8)(a >> 7); a = (u8)((a << 1) | (f & FC ? 1 : 0)); f = (u8)(c ? FC : 0); return; }
        case 0x1F: { u8 c = (u8)(a & 1);  a = (u8)((a >> 1) | (f & FC ? 0x80 : 0)); f = (u8)(c ? FC : 0); return; }

        case 0xC5: case 0xD5: case 0xE5: case 0xF5: {
            u16 v = op == 0xC5 ? GB_BC(*this) : op == 0xD5 ? GB_DE(*this)
                  : op == 0xE5 ? GB_HL(*this) : (u16)((a << 8) | f);
            push16(v);
            return;
        }
        case 0xC1: case 0xD1: case 0xE1: case 0xF1: {
            u16 v = Rd16(sp);
            sp = (u16)(sp + 2);
            TickTimer(8);
            if (op == 0xC1) { b = (u8)(v >> 8); c = (u8)v; }
            else if (op == 0xD1) { d = (u8)(v >> 8); e = (u8)v; }
            else if (op == 0xE1) { h = (u8)(v >> 8); l = (u8)v; }
            else { a = (u8)(v >> 8); f = (u8)(v & 0xF0); }
            return;
        }

        case 0x18: { s8 r = (s8)imm8(); pc = (u16)(pc + r); return; }
        case 0x20: case 0x28: case 0x30: case 0x38: {
            s8 r = (s8)imm8();
            bool t = (op == 0x20 && !(f & FZ)) || (op == 0x28 && (f & FZ))
                   || (op == 0x30 && !(f & FC)) || (op == 0x38 && (f & FC));
            if (t) { pc = (u16)(pc + r); TickTimer(4); }
            return;
        }
        case 0xC3: { u16 ad = imm16(); pc = ad; TickTimer(4); return; }
        case 0xC2: case 0xCA: case 0xD2: case 0xDA: {
            u16 ad = imm16();
            bool t = (op == 0xC2 && !(f & FZ)) || (op == 0xCA && (f & FZ))
                   || (op == 0xD2 && !(f & FC)) || (op == 0xDA && (f & FC));
            if (t) { pc = ad; TickTimer(4); }
            return;
        }
        case 0xE9: pc = GB_HL(*this); return;
        case 0xCD: { u16 ad = imm16(); push16(pc); pc = ad; return; }
        case 0xC4: case 0xCC: case 0xD4: case 0xDC: {
            u16 ad = imm16();
            bool t = (op == 0xC4 && !(f & FZ)) || (op == 0xCC && (f & FZ))
                   || (op == 0xD4 && !(f & FC)) || (op == 0xDC && (f & FC));
            if (t) { push16(pc); pc = ad; }
            return;
        }
        case 0xC9: case 0xD9: {
            u16 ad = Rd16(sp);
            sp = (u16)(sp + 2);
            pc = ad;
            if (op == 0xD9) ime = true;
            TickTimer(8);
            return;
        }
        case 0xC0: case 0xC8: case 0xD0: case 0xD8: {
            TickTimer(4);
            bool t = (op == 0xC0 && !(f & FZ)) || (op == 0xC8 && (f & FZ))
                   || (op == 0xD0 && !(f & FC)) || (op == 0xD8 && (f & FC));
            if (t) {
                u16 ad = Rd16(sp);
                sp = (u16)(sp + 2);
                pc = ad;
                TickTimer(8);
            }
            return;
        }
        default: break;
    }

    // ---- 规则块 4：INC/DEC r（0x04-0x3C，(op&0xC7)==4/5）----
    if ((op & 0xC7) == 0x04 || (op & 0xC7) == 0x05) {
        u8 v = getR(y);
        if ((op & 0xC7) == 0x04) {
            f = (u8)((f & FC) | ((v & 0xF) == 0xF ? FH : 0) | ((u8)(v + 1) ? 0 : FZ));
            setR(y, (u8)(v + 1));
        } else {
            f = (u8)((f & FC) | FN | ((v & 0xF) ? 0 : FH) | ((u8)(v - 1) ? 0 : FZ));
            setR(y, (u8)(v - 1));
        }
        if (y == 6) TickTimer(4);
        return;
    }
    // ---- 规则块 5：LD r,n ----
    if ((op & 0xC7) == 0x06) {
        setR(y, imm8());
        if (y == 6) TickTimer(4);
        return;
    }
    // ---- 规则块 6：ALU A,n ----
    if ((op & 0xC7) == 0xC6) {
        alu(y, imm8());
        return;
    }
    // ---- 规则块 7：RST ----
    if ((op & 0xC7) == 0xC7) {
        push16(pc);
        pc = (u16)(y * 8);
        return;
    }
    halted = true;                                            // 非法码（锁死）
    LOGW("GB: 非法 opcode 0x%02X @ PC=0x%04X ⇒ 停机", op, (u16)(pc - 1));
}

// ---- 金手指内存适配器（GB 16 位总线；码地址即 GB 地址）----
struct GbCheatMem : CheatMem {
    GB* g;
    explicit GbCheatMem(GB* x) : g(x) {}
    u8  rd8 (u32 a) override { return g->Rd((u16)a); }
    void wr8 (u32 a, u8 v) override { g->Wr((u16)a, v); }
    u16 rd16(u32 a) override { return g->Rd16((u16)a); }
    void wr16(u32 a, u16 v) override { g->Wr16((u16)a, v); }
    u32 rd32(u32 a) override { return (u32)rd16(a) | ((u32)rd16(a + 2) << 16); }
    void wr32(u32 a, u32 v) override { wr16(a, (u16)v); wr16(a + 2, (u16)(v >> 16)); }
    u32 keyInput() override { return (u32)g->keys | 0xFFFFFF00u; }   // 1=松开（P1 按下=0）
};

void GB::RunFrame()
{
    frameDone = false;
    u64 guard = 0;
    while (!frameDone && guard++ < 300000) Step();
    // ★ 第 103 轮：金手指补丁层（帧边界应用；与 NDS/GBA 同型）
    if (cheatApplyFrom >= 0 && (s64)frameCount >= cheatApplyFrom && cheat.curGame >= 0) {
        if (!cheatMem) cheatMem = new GbCheatMem(this);
        cheat.RunEnabled(cheatState, *cheatMem);
    }
}

GB::~GB() { delete cheatMem; cheatMem = nullptr; }
