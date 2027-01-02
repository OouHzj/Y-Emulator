// ============================================================================
// ngp.cpp —— 自研 SNK Neo Geo Pocket / Color（NGP / NGPC）核心实现
//
// 包含：
//   1. Toshiba TLCS-900H 32/16/8 位 CPU 解码与执行器
//   2. 复用自研 Z80 副处理器 + T6W28 独立左右音量 PSG + 8-bit 立体声 DAC
//   3. K1GE / K2GE 160×152 PPU（4096 色查找表 · 双滚动平面 · 64 链式精灵 · 窗口裁切）
//   4. HLE BIOS 系统调用分发（VECT_SYSFONTSET / VECT_INTLVSET / VECT_RTCGET / FLASH 等）
//   5. 卡带 Flash 写/擦状态机与确定性即时存档
// ============================================================================
#include "ngp.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

// TLCS-900H 标志位（SR 低 8 位）
constexpr u8 kFlagC = 0x01u;
constexpr u8 kFlagN = 0x02u;
constexpr u8 kFlagV = 0x04u;
constexpr u8 kFlagH = 0x10u;
constexpr u8 kFlagZ = 0x40u;
constexpr u8 kFlagS = 0x80u;

// 确定性存档魔数
constexpr u32 kNgpStateMagic = 0x3250474Eu; // 'NGP2' (+microDMA)
constexpr u32 kNgpStateVer   = 2u;

// K2GE 12-bit BGR444 (bits 0..3 = R, 4..7 = G, 8..11 = B) -> RGB565 LUT
u16 s_ngpColorLut[4096];
bool s_ngpLutInit = false;

void EnsureNgpColorLut()
{
    if (s_ngpLutInit) return;
    for (u32 v = 0; v < 4096u; ++v) {
        const u32 r = v & 0xFu;
        const u32 g = (v >> 4) & 0xFu;
        const u32 b = (v >> 8) & 0xFu;
        const u32 r5 = (r << 1) | (r >> 3);
        const u32 g6 = (g << 2) | (g >> 2);
        const u32 b5 = (b << 1) | (b >> 3);
        s_ngpColorLut[v] = (u16)((r5 << 11) | (g6 << 5) | b5);
    }
    s_ngpLutInit = true;
}

// K1GE 单色 8 级灰度表（0=最亮白，7=最暗黑）
const u16 kNgpMonoLut[8] = {
    0xFFFFu, 0xDEFB, 0xBDF7u, 0x9CD3u, 0x738Eu, 0x528Au, 0x3186u, 0x0000u
};

// T6W28 16 级对数衰减表（每级 -2 dB，15 = 静音）
const int kT6w28Vol[16] = {
    2048, 1626, 1292, 1026, 815, 648, 514, 409,
    325, 258, 205, 163, 129, 103, 82, 0
};

// 内置 8×8 极简 BIOS 字体（供 VECT_SYSFONTSET 载入 VRAM $A000+，涵盖数字与大写字母）
struct MiniGlyph { char ch; u8 rows[8]; };
const MiniGlyph kSysFont[] = {
    { '0', {0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0x00} },
    { '1', {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00} },
    { '2', {0x3C,0x66,0x06,0x1C,0x30,0x60,0x7E,0x00} },
    { '3', {0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00} },
    { '4', {0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x00} },
    { '5', {0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00} },
    { '6', {0x3C,0x60,0x7C,0x66,0x66,0x66,0x3C,0x00} },
    { '7', {0x7E,0x06,0x0C,0x18,0x30,0x30,0x30,0x00} },
    { '8', {0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00} },
    { '9', {0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00} },
    { 'A', {0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x00} },
    { 'B', {0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0x00} },
    { 'C', {0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00} },
    { 'D', {0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00} },
    { 'E', {0x7E,0x60,0x60,0x78,0x60,0x60,0x7E,0x00} },
    { 'F', {0x7E,0x60,0x60,0x78,0x60,0x60,0x60,0x00} },
    { 'G', {0x3C,0x66,0x60,0x6E,0x66,0x66,0x3E,0x00} },
    { 'H', {0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00} },
    { 'I', {0x3C,0x18,0x18,0x18,0x18,0x18,0x3C,0x00} },
    { 'N', {0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x00} },
    { 'O', {0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00} },
    { 'P', {0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x00} },
    { 'S', {0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0x00} },
    { 'T', {0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x00} },
    { 'Y', {0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x00} },
};

inline bool ParityEven(u8 v)
{
    v ^= (u8)(v >> 4);
    v ^= (u8)(v >> 2);
    v ^= (u8)(v >> 1);
    return (v & 1u) == 0u;
}

inline u32 BitMask(int bits)
{
    return (bits == 8) ? 0xFFu : ((bits == 16) ? 0xFFFFu : 0xFFFFFFFFu);
}

inline u32 SignBit(int bits)
{
    return (bits == 8) ? 0x80u : ((bits == 16) ? 0x8000u : 0x80000000u);
}

static u8  NgpZ80RdCb(void* ctx, u16 a) { return static_cast<NGP*>(ctx)->Z80Rd(a); }
static void NgpZ80WrCb(void* ctx, u16 a, u8 v) { static_cast<NGP*>(ctx)->Z80Wr(a, v); }
static u8  NgpZ80InCb(void*, u8) { return 0xFFu; }
static void NgpZ80OutCb(void*, u8, u8) {}

static void NgpTriggerZ80Nmi(NGP& ngp)
{
    ngp.z80.halted = false;
    ngp.z80.iff2 = ngp.z80.iff1;
    ngp.z80.iff1 = false;
    ngp.z80.sp = (u16)(ngp.z80.sp - 2u);
    ngp.Z80Wr(ngp.z80.sp, (u8)(ngp.z80.pc & 0xFFu));
    ngp.Z80Wr((u16)(ngp.z80.sp + 1u), (u8)(ngp.z80.pc >> 8));
    ngp.z80.pc = 0x0066u;
}

template <typename T>
void PutPod(std::vector<u8>& out, const T& v)
{
    const auto* p = reinterpret_cast<const u8*>(&v);
    out.insert(out.end(), p, p + sizeof(T));
}

template <typename T>
bool GetPod(const std::vector<u8>& in, size_t& off, T& v)
{
    if (off + sizeof(T) > in.size()) return false;
    std::memcpy(&v, in.data() + off, sizeof(T));
    off += sizeof(T);
    return true;
}

}  // namespace

// ============================================================================
// 1. 生命周期与 ROM 载入
// ============================================================================
bool NGP::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "NGP: 无法打开 ROM 文件 " + path; return false; }
    std::vector<u8> data;
    u8 buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        data.insert(data.end(), buf, buf + n);
        if (data.size() > 8u * 1024u * 1024u) {
            std::fclose(f);
            err = "NGP: ROM 体积超过 8 MB 上限";
            return false;
        }
    }
    std::fclose(f);
    if (data.size() < 0x40u) {
        err = "NGP: ROM 体积过小（至少需要 64 字节卡带头）";
        return false;
    }

    rom = std::move(data);
    flash = rom;
    romPath = path;
    romMeta.flashDirty = false;

    // 解析标准 NGP/NGPC 卡带头（+0x1C=入口 PC, +0x23=色彩标志, +0x24..0x2F=12 字节标题）
    const u32 rawEntry = (u32)rom[0x1C] | ((u32)rom[0x1D] << 8) |
                         ((u32)rom[0x1E] << 16) | ((u32)rom[0x1F] << 24);
    if ((rawEntry >= 0x200000u && rawEntry < 0x400000u) ||
        (rawEntry >= 0x800000u && rawEntry < 0xA00000u)) {
        romMeta.entryPc = rawEntry & 0xFFFFFFu;
    } else {
        romMeta.entryPc = 0x200040u;
    }
    romMeta.colorCart = (rom[0x23] == 0x10u) || (rom[0x23] != 0x00u);
    char title[13] = {};
    std::memcpy(title, rom.data() + 0x24, 12);
    for (int i = 0; i < 12; ++i) {
        if ((unsigned char)title[i] < 0x20u || (unsigned char)title[i] > 0x7Eu) title[i] = ' ';
    }
    cartTitle = title;

    Reset();
    return true;
}

void NGP::InitBiosHle()
{
    std::memset(romMeta.bios, 0, sizeof(romMeta.bios));
    // $FFFE00 起存放 32 个 BIOS 矢量指针（均指向 $FFF000 + idx*4 的 SWI 1 + RET 存根）
    for (int i = 0; i < 32; ++i) {
        const u32 stubAddr = 0xFFF000u + (u32)i * 4u;
        const u32 vecOff   = 0xFE00u + (u32)i * 4u;
        romMeta.bios[vecOff + 0] = (u8)(stubAddr & 0xFFu);
        romMeta.bios[vecOff + 1] = (u8)((stubAddr >> 8) & 0xFFu);
        romMeta.bios[vecOff + 2] = (u8)((stubAddr >> 16) & 0xFFu);
        romMeta.bios[vecOff + 3] = 0x00u;
        // SWI 1 (0xF9) 触发 HLE 分发，后接 RET (0x0E)
        const u32 sOff = 0xF000u + (u32)i * 4u;
        romMeta.bios[sOff + 0] = 0xF9u; // SWI 1
        romMeta.bios[sOff + 1] = 0x0Eu; // RET
        romMeta.bios[sOff + 2] = 0x00u;
        romMeta.bios[sOff + 3] = 0x00u;
    }
    // 系统字模加载辅助：把内置 8×8 ASCII 字体写进 BIOS $FF8000 备用区
    for (const auto& g : kSysFont) {
        const u32 base = 0x8000u + (u32)(unsigned char)g.ch * 16u;
        for (int row = 0; row < 8; ++row) {
            u16 w = 0;
            for (int col = 0; col < 8; ++col) {
                const u16 pix = (g.rows[row] & (0x80u >> col)) ? 3u : 0u;
                w |= (u16)(pix << ((7 - col) * 2));
            }
            if (base + (u32)row * 2u + 1u < sizeof(romMeta.bios)) {
                romMeta.bios[base + (u32)row * 2u + 0u] = (u8)(w & 0xFFu);
                romMeta.bios[base + (u32)row * 2u + 1u] = (u8)(w >> 8);
            }
        }
    }
}

void NGP::Reset()
{
    EnsureNgpColorLut();
    cpu = Cpu{};
    cpu.pc = rom.empty() ? 0xFFF000u : romMeta.entryPc;
    cpu.xreg[3] = 0x006C00u;         // XSP 默认栈顶
    cpu.sr = 0xF800u;                // SYSM=1, IFF=7, MAX=1

    std::memset(sfr, 0, sizeof(sfr));
    std::memset(ram, 0, sizeof(ram));
    std::memset(z80Ram, 0, sizeof(z80Ram));
    std::memset(vram, 0, sizeof(vram));
    std::memset(fb, 0, sizeof(fb));
    audio = AudioBuf{};

    InitBiosHle();

    // 初始化 BIOS 系统 RAM 约定区域（$6F80..$6FFF 映射在 ram[$2F80..$2FFF]）
    ram[0x2F80] = 0xFFu; ram[0x2F81] = 0x3Fu;  // 主电池满电
    ram[0x2F82] = 0x00u;                       // 手柄状态
    ram[0x2F83] = 0x00u;                       // 关机/启动标志
    ram[0x2F87] = 0x01u;                       // 英文菜单
    ram[0x2F91] = romMeta.colorCart ? 0x10u : 0x00u;   // OS 版本（0x10 = NGPC Color）
    ram[0x2F95] = romMeta.colorCart ? 0x10u : 0x00u;   // 显示模式（0x10 = Color）

    // 默认 K2GE 窗口覆盖全屏 160×152
    vram[0x0000] = 0xC0u;            // VBlank + HBlank 中断允许
    vram[0x0002] = 0x00u;            // WINX = 0
    vram[0x0003] = 0x00u;            // WINY = 0
    vram[0x0004] = (u8)kScreenW;     // WINW = 160
    vram[0x0005] = (u8)kScreenH;     // WINH = 152
    vram[0x07E2] = romMeta.colorCart ? 0x00u : 0x80u;  // 0x00=K2GE 彩色 / 0x80=K1GE 单色
    // 默认 K1GE 单色查找表（0,2,5,7）
    for (int i = 0; i < 6; ++i) {
        vram[0x0100 + i * 4 + 0] = 0;
        vram[0x0100 + i * 4 + 1] = 2;
        vram[0x0100 + i * 4 + 2] = 5;
        vram[0x0100 + i * 4 + 3] = 7;
    }

    z80.ctx = this;
    z80.Rd  = NgpZ80RdCb;
    z80.Wr  = NgpZ80WrCb;
    z80.In  = NgpZ80InCb;
    z80.Out = NgpZ80OutCb;
    z80.Reset();
    z80Enabled = false;
    z80Reset = true;
    sndEnabled = false;
    commByte = 0;
    psg = T6w28{};

    dma = MicroDma{};
    std::memset(tReg, 0, sizeof(tReg));
    std::memset(tCnt, 0, sizeof(tCnt));
    tPrescale = 0;
    scanline = 0;
    frameCount = 0;
    irqPending = 0;
    flashState = 0;
    flashIdMode = false;
    if (flash.size() != rom.size()) flash = rom;
}

// ============================================================================
// 2. 总线与 Flash / K2GE / SFR / Z80 映射
// ============================================================================
u8 NGP::Rd8(u32 a)
{
    a &= 0xFFFFFFu;
    if (a < 0x0100u) {
        if (a == 0x00B0u) return padState;
        if (a == 0x00B1u) return 0x02u;        // 电源正常
        if (a == 0x00BCu) return commByte;
        return sfr[a];
    }
    if (a >= 0x4000u && a < 0x7000u) return ram[a - 0x4000u];
    if (a >= 0x7000u && a < 0x8000u) return z80Ram[a - 0x7000u];
    if (a >= 0x8000u && a < 0xC000u) {
        const u32 off = a - 0x8000u;
        if (off == 0x0009u) return (u8)scanline;
        if (off == 0x0010u) return (u8)((scanline >= kScreenH) ? 0x40u : 0x00u);
        return vram[off];
    }
    if (a >= 0x200000u && a < 0x400000u) {
        const u32 off = a - 0x200000u;
        if (flashIdMode) {
            if ((off & 3u) == 0u) return 0x98u; // Toshiba Manufacturer ID
            if ((off & 3u) == 1u) return 0x2Fu; // 16-Mbit Flash Device ID
            return 0x00u;
        }
        return (off < flash.size()) ? flash[off] : 0xFFu;
    }
    if (a >= 0x800000u && a < 0xA00000u) {
        const u32 off = 0x200000u + (a - 0x800000u);
        return (off < flash.size()) ? flash[off] : 0xFFu;
    }
    if (a >= 0xFF0000u) return romMeta.bios[a - 0xFF0000u];
    return 0xFFu;
}

void NGP::Wr8(u32 a, u8 v)
{
    a &= 0xFFFFFFu;
    if (a < 0x0100u) {
        sfr[a] = v;
        switch (a) {
            case 0x22u: tReg[0] = v; break;
            case 0x23u: tReg[1] = v; break;
            case 0x26u: tReg[2] = v; break;
            case 0x27u: tReg[3] = v; break;
            case 0xA0u: PsgWrite(false, v); break; // T6W28 Right
            case 0xA1u: PsgWrite(true, v); break;  // T6W28 Left
            case 0xA2u: psg.dacL = v; break;       // 8-bit DAC Left
            case 0xA3u: psg.dacR = v; break;       // 8-bit DAC Right
            case 0xB2u: if (v == 0x55u && z80Enabled && !z80Reset) NgpTriggerZ80Nmi(*this); break;
            case 0xB4u:
                if (v == 0x55u) { z80Reset = false; }
                else if (v == 0xAAu) { z80Reset = true; z80.Reset(); }
                break;
            case 0xB8u: sndEnabled = (v == 0x55u); break;
            case 0xB9u: z80Enabled = (v == 0x55u); if (z80Enabled) z80Reset = false; break;
            case 0xBAu: if (z80Enabled && !z80Reset) NgpTriggerZ80Nmi(*this); break;
            case 0xBCu: commByte = v; break;
            default: break;
        }
        return;
    }
    if (a >= 0x4000u && a < 0x7000u) { ram[a - 0x4000u] = v; return; }
    if (a >= 0x7000u && a < 0x8000u) { z80Ram[a - 0x7000u] = v; return; }
    if (a >= 0x8000u && a < 0xC000u) { vram[a - 0x8000u] = v; return; }

    // 卡带 Flash AMD/Toshiba 命令状态机（$200000-$3FFFFF）
    if (a >= 0x200000u && a < 0x400000u && !flash.empty()) {
        const u32 off = a - 0x200000u;
        if (v == 0xF0u && flashState != 3u) {
            flashState = 0; flashIdMode = false; return;
        }
        if (flashState == 3u) {
            // Byte Program
            if (off < flash.size()) {
                flash[off] &= v;
                romMeta.flashDirty = true;
            }
            flashState = 0;
            return;
        }
        if (flashState == 0u && (off & 0x7FFFu) == 0x5555u && v == 0xAAu) { flashState = 1u; return; }
        if (flashState == 1u && (off & 0x7FFFu) == 0x2AAAu && v == 0x55u) { flashState = 2u; return; }
        if (flashState == 2u && (off & 0x7FFFu) == 0x5555u) {
            if (v == 0x90u) { flashIdMode = true; flashState = 0; }
            else if (v == 0xA0u) { flashState = 3u; }
            else if (v == 0x80u) { flashState = 4u; }
            else { flashState = 0; flashIdMode = false; }
            return;
        }
        if (flashState == 4u && (off & 0x7FFFu) == 0x5555u && v == 0xAAu) { flashState = 5u; return; }
        if (flashState == 5u && (off & 0x7FFFu) == 0x2AAAu && v == 0x55u) { flashState = 6u; return; }
        if (flashState == 6u) {
            if (v == 0x30u) {
                // 64 KB 扇区擦除
                const u32 blkStart = off & ~0xFFFFu;
                const u32 blkEnd   = std::min<u32>((u32)flash.size(), blkStart + 0x10000u);
                if (blkStart < blkEnd) {
                    std::memset(flash.data() + blkStart, 0xFF, blkEnd - blkStart);
                    romMeta.flashDirty = true;
                }
            }
            flashState = 0;
            return;
        }
        flashState = 0;
    }
}

u16 NGP::Rd16(u32 a)
{
    return (u16)((u16)Rd8(a) | ((u16)Rd8(a + 1u) << 8));
}

u32 NGP::Rd32(u32 a)
{
    return (u32)Rd8(a) | ((u32)Rd8(a + 1u) << 8) |
           ((u32)Rd8(a + 2u) << 16) | ((u32)Rd8(a + 3u) << 24);
}

void NGP::Wr16(u32 a, u16 v)
{
    Wr8(a, (u8)(v & 0xFFu));
    Wr8(a + 1u, (u8)(v >> 8));
}

void NGP::Wr32(u32 a, u32 v)
{
    Wr8(a, (u8)(v & 0xFFu));
    Wr8(a + 1u, (u8)((v >> 8) & 0xFFu));
    Wr8(a + 2u, (u8)((v >> 16) & 0xFFu));
    Wr8(a + 3u, (u8)((v >> 24) & 0xFFu));
}

// ============================================================================
// 3. Z80 声卡总线与 T6W28 立体声 PSG
// ============================================================================
u8 NGP::Z80Rd(u16 a)
{
    if (a < 0x1000u) return z80Ram[a];
    if (a == 0x8000u) return commByte;
    return 0xFFu;
}

void NGP::Z80Wr(u16 a, u8 v)
{
    if (a < 0x1000u) { z80Ram[a] = v; return; }
    if (a == 0x4000u) { PsgWrite(false, v); return; }
    if (a == 0x4001u) { PsgWrite(true, v); return; }
    if (a == 0x4002u) { psg.dacL = v; return; }
    if (a == 0x4003u) { psg.dacR = v; return; }
    if (a == 0x8000u) { commByte = v; return; }
    if (a == 0xC000u) { irqPending |= (1u << 4); return; }
}

void NGP::PsgWrite(bool isLeft, u8 v)
{
    if (v & 0x80u) {
        psg.latchCh  = (u8)((v >> 5) & 3u);
        psg.latchVol = ((v & 0x10u) != 0u);
        const u8 d4 = (u8)(v & 0x0Fu);
        if (psg.latchVol) {
            if (isLeft) psg.attL[psg.latchCh] = d4;
            else        psg.attR[psg.latchCh] = d4;
        } else if (psg.latchCh < 3u) {
            psg.tonePeriod[psg.latchCh] = (u16)((psg.tonePeriod[psg.latchCh] & 0x3F0u) | d4);
        } else {
            psg.noiseCtrl = (u8)(d4 & 7u);
            psg.noiseShift = 0x4000u;
        }
    } else {
        if (psg.latchVol) {
            const u8 d4 = (u8)(v & 0x0Fu);
            if (isLeft) psg.attL[psg.latchCh] = d4;
            else        psg.attR[psg.latchCh] = d4;
        } else if (psg.latchCh < 3u) {
            psg.tonePeriod[psg.latchCh] = (u16)((psg.tonePeriod[psg.latchCh] & 0x00Fu) | (((u16)(v & 0x3Fu)) << 4));
        } else {
            psg.noiseCtrl = (u8)(v & 7u);
            psg.noiseShift = 0x4000u;
        }
    }
}

void NGP::AudioStep(int cpuCycles)
{
    // 6.144 MHz 主频 → 44100 Hz 采样率（每样本约 139.32 CPU 周期，T6W28 输入时钟 3.072 MHz / 16 = 192 kHz）
    constexpr double kCyclesPerSample = 6144000.0 / (double)kSndRate;
    constexpr int kPsgTicksPerSample = 4; // 192 kHz / 44.1 kHz ≈ 4.35
    psg.sampleAcc += (double)cpuCycles;
    while (psg.sampleAcc >= kCyclesPerSample) {
        psg.sampleAcc -= kCyclesPerSample;
        int outL = 0, outR = 0;
        if (sndEnabled) {
            for (int t = 0; t < kPsgTicksPerSample; ++t) {
                for (int ch = 0; ch < 3; ++ch) {
                    const int per = psg.tonePeriod[ch] ? (int)psg.tonePeriod[ch] : 1;
                    if (--psg.toneCnt[ch] <= 0) {
                        psg.toneCnt[ch] = per;
                        psg.toneOut[ch] = (s8)-psg.toneOut[ch];
                    }
                }
                const int nRate = psg.noiseCtrl & 3;
                const int nPer = (nRate == 0) ? 16 : ((nRate == 1) ? 32 : ((nRate == 2) ? 64 : (psg.tonePeriod[2] ? (int)psg.tonePeriod[2] : 16)));
                if (--psg.noiseCnt <= 0) {
                    psg.noiseCnt = nPer;
                    const u16 fbBit = (psg.noiseCtrl & 4)
                        ? (u16)((psg.noiseShift ^ (psg.noiseShift >> 1)) & 1u)
                        : (u16)(psg.noiseShift & 1u);
                    psg.noiseShift = (u16)((psg.noiseShift >> 1) | (fbBit << 14));
                    psg.noiseOut = (psg.noiseShift & 1u) ? 1 : -1;
                }
            }
            for (int ch = 0; ch < 3; ++ch) {
                outL += psg.toneOut[ch] * kT6w28Vol[psg.attL[ch] & 15];
                outR += psg.toneOut[ch] * kT6w28Vol[psg.attR[ch] & 15];
            }
            outL += psg.noiseOut * kT6w28Vol[psg.attL[3] & 15];
            outR += psg.noiseOut * kT6w28Vol[psg.attR[3] & 15];
            outL += ((int)psg.dacL - 128) * 32;
            outR += ((int)psg.dacR - 128) * 32;
        }
        if (outL > 32767) outL = 32767; else if (outL < -32768) outL = -32768;
        if (outR > 32767) outR = 32767; else if (outR < -32768) outR = -32768;
        audio.out[audio.wr * 2 + 0] = (short)outL;
        audio.out[audio.wr * 2 + 1] = (short)outR;
        audio.wr = (audio.wr + 1) & 8191;
        if (audio.wr == audio.rd) audio.rd = (audio.rd + 1) & 8191;
        audio.total++;
    }
}

// ============================================================================
// 4. K1GE / K2GE 160×152 逐扫描线 PPU
// ============================================================================
void NGP::RenderScanline(int y)
{
    if (y < 0 || y >= kScreenH) return;
    u16* const dst = &fb[y * kScreenW];

    const bool mono = (vram[0x07E2] & 0x80u) != 0u;
    const bool invert = (vram[0x0012] & 0x80u) != 0u;

    auto ReadPalColor = [&](u32 byteOff) -> u16 {
        const u16 raw = (u16)((vram[byteOff] | (vram[byteOff + 1u] << 8)) & 0x0FFFu);
        return s_ngpColorLut[raw];
    };

    // 窗口裁切范围
    const int winX = (int)vram[0x0002];
    const int winY = (int)vram[0x0003];
    const int winW = (int)vram[0x0004];
    const int winH = (int)vram[0x0005];
    const u16 winColor = mono
        ? kNgpMonoLut[vram[0x0012] & 7u]
        : ReadPalColor(0x03F0u + (u32)(vram[0x0012] & 7u) * 2u);

    if (y < winY || y >= winY + winH) {
        for (int x = 0; x < kScreenW; ++x) dst[x] = winColor;
        return;
    }

    // 背景色（$8118 bit7..6 == 2 时使用 $83E0 背景色板）
    u16 bgColor = 0x0000u;
    if (mono) {
        bgColor = ((vram[0x0118] & 0xC0u) == 0x80u) ? kNgpMonoLut[vram[0x0118] & 7u] : kNgpMonoLut[0];
    } else if ((vram[0x0118] & 0xC0u) == 0x80u) {
        bgColor = ReadPalColor(0x03E0u + (u32)(vram[0x0118] & 7u) * 2u);
    } else {
        bgColor = ReadPalColor(0x03E0u);
    }

    const int x0 = std::max(0, winX);
    const int x1 = std::min(kScreenW, winX + winW);
    for (int x = 0; x < x0; ++x) dst[x] = winColor;
    for (int x = x0; x < x1; ++x) dst[x] = bgColor;
    for (int x = x1; x < kScreenW; ++x) dst[x] = winColor;
    if (x0 >= x1) return;

    // 滚动平面渲染（8px 瓦片跨度 + 2bpp 零行快跳）
    auto RenderPlane = [&](int planeIdx) {
        const u32 mapBase = (planeIdx == 0) ? 0x1000u : 0x1800u; // $9000 / $9800
        const u32 palBase = (planeIdx == 0) ? 0x0280u : 0x0300u; // $8280 / $8300
        const u32 monoLut = (planeIdx == 0) ? 0x0108u : 0x0110u;
        const int scx = (int)vram[planeIdx == 0 ? 0x0032u : 0x0034u];
        const int scy = (int)vram[planeIdx == 0 ? 0x0033u : 0x0035u];

        const int my = (y + scy) & 0xFF;
        const u32 rowBase = mapBase + (u32)(my >> 3) * 64u;
        const int py0 = my & 7;

        int x = x0;
        while (x < x1) {
            const int mx = (x + scx) & 0xFF;
            const int fx0 = mx & 7;
            int run = 8 - fx0;
            if (x + run > x1) run = x1 - x;

            const u32 ma = rowBase + (u32)(mx >> 3) * 2u;
            const u16 entry = (u16)(vram[ma] | (vram[ma + 1u] << 8));
            const int tile = entry & 0x1FF;
            const int pal  = (entry >> 9) & 0xF;
            const bool vf  = ((entry >> 14) & 1) != 0;
            const bool hf  = ((entry >> 15) & 1) != 0;
            const int py   = vf ? (7 - py0) : py0;
            const u32 ta   = 0x2000u + (u32)tile * 16u + (u32)py * 2u; // $A000 + tile*16
            const u16 rowBits = (u16)(vram[ta] | (vram[ta + 1u] << 8));
            if (rowBits != 0u) {
                for (int k = 0; k < run; ++k) {
                    const int px = hf ? (7 - (fx0 + k)) : (fx0 + k);
                    const int ci = (rowBits >> ((7 - px) * 2)) & 3;
                    if (!ci) continue;
                    dst[x + k] = mono
                        ? kNgpMonoLut[vram[monoLut + (u32)((pal & 1) * 4 + ci)] & 7u]
                        : ReadPalColor(palBase + (u32)(pal * 8 + ci * 2));
                }
            }
            x += run;
        }
    };

    // 精灵渲染（支持 HChain/VChain 相对链式偏移 + 3 档优先级；索引小优先覆盖）
    const int sprOffX = (int)vram[0x0020];
    const int sprOffY = (int)vram[0x0021];
    struct SprCache { int x, y, tile, pal, prio; bool hf, vf; };
    SprCache sprs[64];
    int sprCount = 0;
    int prevX = 0, prevY = 0;
    for (int i = 0; i < 64; ++i) {
        const u32 o = 0x0800u + (u32)i * 4u; // $8800
        const u8 tileLo = vram[o + 0];
        const u8 attr   = vram[o + 1];
        const u8 rawX   = vram[o + 2];
        const u8 rawY   = vram[o + 3];
        const bool hChain = (attr & 0x04u) != 0u;
        const bool vChain = (attr & 0x02u) != 0u;
        const int sx = hChain ? ((prevX + (int)(s8)rawX) & 0xFF) : (int)rawX;
        const int sy = vChain ? ((prevY + (int)(s8)rawY) & 0xFF) : (int)rawY;
        prevX = sx;
        prevY = sy;

        const int prio = (attr >> 3) & 3;
        if (prio == 0) continue; // prio == 0 隐藏
        const int drawY = (sy + sprOffY) & 0xFF;
        const int ty = (y - drawY) & 0xFF;
        if (ty >= 8) continue;

        sprs[sprCount++] = {
            (sx + sprOffX) & 0xFF,
            ty,
            (int)tileLo | ((int)(attr & 1u) << 8),
            vram[0x0C00u + (u32)i] & 0x0F,
            prio,
            (attr & 0x80u) != 0u,
            (attr & 0x40u) != 0u
        };
    }

    auto RenderSpritesPrio = [&](int targetPrio) {
        // 反向遍历使低索引精灵覆盖高索引精灵（与真机优先序一致）
        for (int i = sprCount - 1; i >= 0; --i) {
            const SprCache& sp = sprs[i];
            if (sp.prio != targetPrio) continue;
            const int py = sp.vf ? (7 - sp.y) : sp.y;
            const u32 ta = 0x2000u + (u32)sp.tile * 16u + (u32)py * 2u;
            const u16 rowBits = (u16)(vram[ta] | (vram[ta + 1u] << 8));
            if (rowBits == 0u) continue;
            for (int px = 0; px < 8; ++px) {
                const int drawX = (sp.x + px) & 0xFF;
                if (drawX < x0 || drawX >= x1) continue;
                const int tpx = sp.hf ? (7 - px) : px;
                const int ci = (rowBits >> ((7 - tpx) * 2)) & 3;
                if (!ci) continue;
                dst[drawX] = mono
                    ? kNgpMonoLut[vram[0x0100u + (u32)((sp.pal & 1) * 4 + ci)] & 7u]
                    : ReadPalColor(0x0200u + (u32)(sp.pal * 8 + ci * 2));
            }
        }
    };

    const bool plane2Front = (vram[0x0030] & 0x80u) != 0u;
    RenderSpritesPrio(1);
    RenderPlane(plane2Front ? 0 : 1);
    RenderSpritesPrio(2);
    RenderPlane(plane2Front ? 1 : 0);
    RenderSpritesPrio(3);

    if (invert) {
        for (int x = x0; x < x1; ++x) dst[x] = (u16)~dst[x];
    }
}

// ============================================================================
// 5. HLE BIOS 系统调用与定时/中断控制器
// ============================================================================
void NGP::HandleBiosSyscall()
{
    // 识别调用入口（从 PC-1 推算 stub 索引，或按寄存器 R3 中的向量号）
    int vec = -1;
    if (cpu.pc >= 0xFFF001u && cpu.pc < 0xFFF084u) {
        vec = (int)((cpu.pc - 0xFFF001u) >> 2);
    }
    switch (vec) {
        case 4: { // VECT_SYSFONTSET: 将 8×8 系统字体载入 VRAM $A000..$AFFF
            const u8 fg = (u8)(GetShortR8(1) & 3u); // A 低 2 位前景，高 2 位背景
            const u8 bg = (u8)((GetShortR8(1) >> 2) & 3u);
            for (const auto& g : kSysFont) {
                const u32 dstOff = 0x2000u + (u32)(unsigned char)g.ch * 16u;
                for (int r = 0; r < 8; ++r) {
                    u16 w = 0;
                    for (int c = 0; c < 8; ++c) {
                        const u16 px = (g.rows[r] & (0x80u >> c)) ? (u16)(fg ? fg : 3u) : (u16)bg;
                        w |= (u16)(px << ((7 - c) * 2));
                    }
                    if (dstOff + (u32)r * 2u + 1u < sizeof(vram)) {
                        vram[dstOff + (u32)r * 2u + 0u] = (u8)(w & 0xFFu);
                        vram[dstOff + (u32)r * 2u + 1u] = (u8)(w >> 8);
                    }
                }
            }
            break;
        }
        case 2: { // VECT_RTCGET: 向 XHL3 写入 7 字节 BCD 日历（2026-01-01 00:00:00）
            const u32 dstAddr = cpu.bank[3][3] & 0xFFFFFFu;
            const u8 rtc[7] = { 0x26, 0x01, 0x01, 0x00, 0x00, (u8)(frameCount % 60u), 0x04 };
            for (int i = 0; i < 7; ++i) Wr8(dstAddr + (u32)i, rtc[i]);
            break;
        }
        case 5: { // VECT_FLASHWRITE: 将 XHL3 指向数据写入 Flash 块
            const u32 dstOff = cpu.bank[3][2] & 0x1FFFFFu;
            const u32 srcAddr = cpu.bank[3][3] & 0xFFFFFFu;
            const u32 cntBytes = (u32)(cpu.bank[3][1] & 0xFFFFu) * 256u;
            for (u32 i = 0; i < cntBytes && dstOff + i < flash.size(); ++i) {
                flash[dstOff + i] = Rd8(srcAddr + i);
            }
            if (cntBytes > 0) romMeta.flashDirty = true;
            cpu.bank[3][0] = 0; // A3 = 0 (OK)
            break;
        }
        case 11: { // VECT_GEMODESET: B3 bit7 切换单色/彩色
            const u8 b3 = (u8)((cpu.bank[3][1] >> 8) & 0xFFu);
            vram[0x07E2] = (b3 & 0x80u) ? 0x80u : 0x00u;
            ram[0x2F95] = (b3 & 0x80u) ? 0x00u : 0x10u;
            break;
        }
        default:
            break;
    }
}

bool NGP::TriggerMicroDma(u8 vecCode)
{
    bool consumed = false;
    for (int ch = 0; ch < 4; ++ch) {
        if ((sfr[0x7C + ch] & 0x1Fu) != vecCode) continue;
        if (dma.dmac[ch] == 0u) continue;
        const u8 m = dma.dmam[ch];
        const u32 width = (m & 3u) == 0u ? 1u : ((m & 3u) == 1u ? 2u : 4u);
        const u32 mode  = (m >> 2) & 7u;
        const u32 sa = dma.dmas[ch] & 0xFFFFFFu;
        const u32 da = dma.dmad[ch] & 0xFFFFFFu;
        if (mode != 5u) {
            if (width == 1u) Wr8(da, Rd8(sa));
            else if (width == 2u) Wr16(da, Rd16(sa));
            else Wr32(da, Rd32(sa));
        }
        if (mode == 0u) dma.dmad[ch] = (dma.dmad[ch] + width) & 0xFFFFFFu;      // DstInc
        else if (mode == 1u) dma.dmad[ch] = (dma.dmad[ch] - width) & 0xFFFFFFu; // DstDec
        else if (mode == 2u) dma.dmas[ch] = (dma.dmas[ch] + width) & 0xFFFFFFu; // SrcInc
        else if (mode == 3u) dma.dmas[ch] = (dma.dmas[ch] - width) & 0xFFFFFFu; // SrcDec
        dma.dmac[ch]--;
        if (dma.dmac[ch] > 0u) consumed = true;
    }
    return consumed;
}

void NGP::StepTimers(int cyc)
{
    const u8 trun = sfr[0x20];
    if ((trun & 0x0Fu) == 0u) return;
    tPrescale += (u32)cyc;
    while (tPrescale >= 16u) {
        tPrescale -= 16u;
        for (int t = 0; t < 4; ++t) {
            if (!(trun & (1u << t))) continue;
            tCnt[t]++;
            if (tReg[t] != 0u && tCnt[t] >= tReg[t]) {
                tCnt[t] = 0;
                if (!TriggerMicroDma((u8)(0x10u + t))) {
                    if (t == 0) irqPending |= (1u << 2);
                    else if (t == 1) irqPending |= (1u << 3);
                    else if (t == 2) irqPending |= (1u << 5);
                    else if (t == 3) irqPending |= (1u << 6);
                }
            }
        }
    }
}

void NGP::CheckInterrupts()
{
    if (irqPending == 0u) return;
    const int curIff = cpu.Iff();
    // 优先级与真机 NGPC BIOS RAM 用户中断向量槽（$6FC8..$6FFC，始于 SWI3=$6FB8）精确对应
    struct IrqDef { u32 mask; int level; u32 ramVec; };
    static const IrqDef kIrqs[] = {
        { 1u << 0, 4, 0x006FCCu }, // INT4: VBlank
        { 1u << 4, 3, 0x006FD0u }, // INT5: Z80 Com
        { 1u << 2, 3, 0x006FDCu }, // INTT0: Timer 0 / HBlank
        { 1u << 1, 2, 0x006FDCu }, // HBlank -> INTT0
        { 1u << 3, 3, 0x006FE0u }, // INTT1: Timer 1
        { 1u << 5, 2, 0x006FE4u }, // INTT2: Timer 2
        { 1u << 6, 2, 0x006FE8u }, // INTT3: Timer 3
    };
    for (const auto& q : kIrqs) {
        if (!(irqPending & q.mask)) continue;
        if (curIff > q.level) continue;
        const u32 target = Rd32(q.ramVec) & 0xFFFFFFu;
        irqPending &= ~q.mask;
        if (target == 0u || target == 0xFFFFFFu) continue;
        cpu.halted = false;
        Push32(cpu.pc);
        Push16(cpu.sr);
        const int nextIff = (q.level < 7) ? (q.level + 1) : 7;
        cpu.sr = (u16)((cpu.sr & ~0x7000u) | ((u16)nextIff << 12));
        cpu.pc = target;
        return;
    }
}

// ============================================================================
// 6. Toshiba TLCS-900H 寄存器与 ALU 辅助
// ============================================================================
u8 NGP::GetShortR8(int r3) const
{
    const int b = cpu.Rfp();
    const u32 x = cpu.bank[b][(r3 >> 1) & 3];
    // TLCS-900H 编码：0=W(hi), 1=A(lo), 2=B(hi), 3=C(lo), 4=D(hi), 5=E(lo), 6=H(hi), 7=L(lo)
    return (r3 & 1) ? (u8)(x & 0xFFu) : (u8)((x >> 8) & 0xFFu);
}

void NGP::SetShortR8(int r3, u8 v)
{
    const int b = cpu.Rfp();
    u32& x = cpu.bank[b][(r3 >> 1) & 3];
    if (r3 & 1) x = (x & 0xFFFFFF00u) | (u32)v;
    else        x = (x & 0xFFFF00FFu) | ((u32)v << 8);
}

u16 NGP::GetShortR16(int r3) const
{
    if (r3 < 4) return (u16)(cpu.bank[cpu.Rfp()][r3] & 0xFFFFu);
    return (u16)(cpu.xreg[r3 - 4] & 0xFFFFu);
}

void NGP::SetShortR16(int r3, u16 v)
{
    if (r3 < 4) {
        u32& x = cpu.bank[cpu.Rfp()][r3];
        x = (x & 0xFFFF0000u) | (u32)v;
    } else {
        u32& x = cpu.xreg[r3 - 4];
        x = (x & 0xFFFF0000u) | (u32)v;
    }
}

u32 NGP::GetShortR32(int r3) const
{
    return (r3 < 4) ? cpu.bank[cpu.Rfp()][r3] : cpu.xreg[r3 - 4];
}

void NGP::SetShortR32(int r3, u32 v)
{
    if (r3 < 4) cpu.bank[cpu.Rfp()][r3] = v;
    else        cpu.xreg[r3 - 4] = v;
}

u8 NGP::GetR8(u8 code) const
{
    // TLCS-900H 完整 8 位寄存器编码：
    //   $00-$3F: Bank 0..3 × Reg 0..3 × Byte 0..3 (lo..hi)
    //   $D0-$DF: XIX..XSP × Byte 0..3
    //   $E0-$FF: 当前 Bank XWA..XHL ($E0-$EF) 与 XIX..XSP ($F0-$FF)，每 4 字节步长，低 2 位为 Byte 0..3
    if (code >= 0xE0u) {
        const int r3  = (int)((code >> 2) & 7u);
        const int sub = (int)(code & 3u);
        return (u8)((GetShortR32(r3) >> (sub * 8)) & 0xFFu);
    }
    if (code < 0x40u) {
        const int b = (code >> 4) & 3;
        const int reg = (code >> 2) & 3;
        const int sub = code & 3;
        return (u8)((cpu.bank[b][reg] >> (sub * 8)) & 0xFFu);
    }
    if (code >= 0xD0u && code < 0xE0u) {
        const int reg = (code >> 2) & 3;
        const int sub = code & 3;
        return (u8)((cpu.xreg[reg] >> (sub * 8)) & 0xFFu);
    }
    return GetShortR8(code & 7);
}

void NGP::SetR8(u8 code, u8 v)
{
    if (code >= 0xE0u) {
        const int r3 = (int)((code >> 2) & 7u);
        const int sh = (int)(code & 3u) * 8;
        const u32 cur = GetShortR32(r3);
        SetShortR32(r3, (cur & ~(0xFFu << sh)) | ((u32)v << sh));
        return;
    }
    if (code < 0x40u) {
        const int b = (code >> 4) & 3;
        const int reg = (code >> 2) & 3;
        const int sh = (code & 3) * 8;
        cpu.bank[b][reg] = (cpu.bank[b][reg] & ~(0xFFu << sh)) | ((u32)v << sh);
        return;
    }
    if (code >= 0xD0u && code < 0xE0u) {
        const int reg = (code >> 2) & 3;
        const int sh = (code & 3) * 8;
        cpu.xreg[reg] = (cpu.xreg[reg] & ~(0xFFu << sh)) | ((u32)v << sh);
        return;
    }
    SetShortR8(code & 7, v);
}

u16 NGP::GetR16(u8 code) const
{
    // $E0-$FF: 每 4 字节步长（bit1=0 低 16 位 WA..SP，bit1=1 高 16 位 QWA..QSP）
    if (code >= 0xE0u) {
        const u32 x = GetShortR32((code >> 2) & 7);
        return (code & 2u) ? (u16)(x >> 16) : (u16)(x & 0xFFFFu);
    }
    if (code < 0x40u) {
        const int b = (code >> 4) & 3;
        const int reg = (code >> 2) & 3;
        return (code & 2) ? (u16)(cpu.bank[b][reg] >> 16) : (u16)(cpu.bank[b][reg] & 0xFFFFu);
    }
    if (code >= 0xD0u && code < 0xE0u) {
        const int reg = (code >> 2) & 3;
        return (code & 2) ? (u16)(cpu.xreg[reg] >> 16) : (u16)(cpu.xreg[reg] & 0xFFFFu);
    }
    return GetShortR16(code & 7);
}

void NGP::SetR16(u8 code, u16 v)
{
    if (code >= 0xE0u) {
        const int r3 = (code >> 2) & 7;
        u32 x = GetShortR32(r3);
        if (code & 2u) x = (x & 0x0000FFFFu) | ((u32)v << 16);
        else           x = (x & 0xFFFF0000u) | (u32)v;
        SetShortR32(r3, x);
        return;
    }
    if (code < 0x40u) {
        const int b = (code >> 4) & 3;
        const int reg = (code >> 2) & 3;
        u32& x = cpu.bank[b][reg];
        if (code & 2) x = (x & 0x0000FFFFu) | ((u32)v << 16);
        else          x = (x & 0xFFFF0000u) | (u32)v;
        return;
    }
    if (code >= 0xD0u && code < 0xE0u) {
        const int reg = (code >> 2) & 3;
        u32& x = cpu.xreg[reg];
        if (code & 2) x = (x & 0x0000FFFFu) | ((u32)v << 16);
        else          x = (x & 0xFFFF0000u) | (u32)v;
        return;
    }
    SetShortR16(code & 7, v);
}

u32 NGP::GetR32(u8 code) const
{
    if (code >= 0xE0u) return GetShortR32((code >> 2) & 7);
    if (code < 0x40u) return cpu.bank[(code >> 4) & 3][(code >> 2) & 3];
    if (code >= 0xD0u && code < 0xE0u) return cpu.xreg[(code >> 2) & 3];
    return GetShortR32(code & 7);
}

void NGP::SetR32(u8 code, u32 v)
{
    if (code >= 0xE0u) { SetShortR32((code >> 2) & 7, v); return; }
    if (code < 0x40u) { cpu.bank[(code >> 4) & 3][(code >> 2) & 3] = v; return; }
    if (code >= 0xD0u && code < 0xE0u) { cpu.xreg[(code >> 2) & 3] = v; return; }
    SetShortR32(code & 7, v);
}

bool NGP::EvalCond(int cc) const
{
    const u8 f = cpu.F();
    const bool C = (f & kFlagC) != 0;
    const bool V = (f & kFlagV) != 0;
    const bool Z = (f & kFlagZ) != 0;
    const bool S = (f & kFlagS) != 0;
    switch (cc & 15) {
        case 0x0: return false;              // F
        case 0x1: return S != V;             // LT
        case 0x2: return Z || (S != V);      // LE
        case 0x3: return C || Z;             // ULE
        case 0x4: return V;                  // OV / PE
        case 0x5: return S;                  // MI
        case 0x6: return Z;                  // EQ / Z
        case 0x7: return C;                  // ULT / C
        case 0x8: return true;               // T
        case 0x9: return S == V;             // GE
        case 0xA: return !Z && (S == V);     // GT
        case 0xB: return !C && !Z;           // UGT
        case 0xC: return !V;                 // NOV / PO
        case 0xD: return !S;                 // PL
        case 0xE: return !Z;                 // NE / NZ
        default:  return !C;                 // UGE / NC
    }
}

u8  NGP::Fetch8()  { const u8 v = Rd8(cpu.pc); cpu.pc = (cpu.pc + 1u) & 0xFFFFFFu; return v; }
u16 NGP::Fetch16() { const u16 lo = Fetch8(); const u16 hi = Fetch8(); return (u16)(lo | (hi << 8)); }
u32 NGP::Fetch24() { const u32 b0 = Fetch8(), b1 = Fetch8(), b2 = Fetch8(); return b0 | (b1 << 8) | (b2 << 16); }
u32 NGP::Fetch32() { const u32 lo = Fetch16(); const u32 hi = Fetch16(); return lo | (hi << 16); }

void NGP::Push16(u16 v) { cpu.xreg[3] = (cpu.xreg[3] - 2u) & 0xFFFFFFu; Wr16(cpu.xreg[3], v); }
void NGP::Push32(u32 v) { cpu.xreg[3] = (cpu.xreg[3] - 4u) & 0xFFFFFFu; Wr32(cpu.xreg[3], v); }
u16  NGP::Pop16() { const u16 v = Rd16(cpu.xreg[3]); cpu.xreg[3] = (cpu.xreg[3] + 2u) & 0xFFFFFFu; return v; }
u32  NGP::Pop32() { const u32 v = Rd32(cpu.xreg[3]); cpu.xreg[3] = (cpu.xreg[3] + 4u) & 0xFFFFFFu; return v; }

u32 NGP::AluAdd(u32 a, u32 b, u32 cin, int bits)
{
    const u32 mask = BitMask(bits);
    const u32 sbit = SignBit(bits);
    a &= mask; b &= mask;
    const u64 full = (u64)a + (u64)b + (u64)cin;
    const u32 res = (u32)full & mask;
    u8 f = 0;
    if (res & sbit) f |= kFlagS;
    if (res == 0u)  f |= kFlagZ;
    if (((a & 0x0Fu) + (b & 0x0Fu) + cin) > 0x0Fu) f |= kFlagH;
    if ((~(a ^ b) & (a ^ res) & sbit) != 0u) f |= kFlagV;
    if (full > (u64)mask) f |= kFlagC;
    cpu.SetF(f);
    return res;
}

u32 NGP::AluSub(u32 a, u32 b, u32 bin, int bits)
{
    const u32 mask = BitMask(bits);
    const u32 sbit = SignBit(bits);
    a &= mask; b &= mask;
    const u64 full = (u64)a - (u64)b - (u64)bin;
    const u32 res = (u32)full & mask;
    u8 f = kFlagN;
    if (res & sbit) f |= kFlagS;
    if (res == 0u)  f |= kFlagZ;
    if ((a & 0x0Fu) < ((b & 0x0Fu) + bin)) f |= kFlagH;
    if (((a ^ b) & (a ^ res) & sbit) != 0u) f |= kFlagV;
    if ((u64)a < (u64)b + (u64)bin) f |= kFlagC;
    cpu.SetF(f);
    return res;
}

u32 NGP::AluLogic(u32 res, int bits, bool setH)
{
    const u32 mask = BitMask(bits);
    const u32 sbit = SignBit(bits);
    res &= mask;
    u8 f = setH ? kFlagH : 0u;
    if (res & sbit) f |= kFlagS;
    if (res == 0u)  f |= kFlagZ;
    if (bits == 8 && ParityEven((u8)res)) f |= kFlagV;
    cpu.SetF(f);
    return res;
}

u32 NGP::AluShift(int op, u32 val, int cnt, int bits)
{
    const u32 mask = BitMask(bits);
    const u32 sbit = SignBit(bits);
    val &= mask;
    if (cnt <= 0) cnt = 16;
    u32 c = (cpu.F() & kFlagC) ? 1u : 0u;
    for (int i = 0; i < cnt; ++i) {
        switch (op & 7) {
            case 0: c = (val & sbit) ? 1u : 0u; val = ((val << 1) | c) & mask; break;       // RLC
            case 1: c = val & 1u; val = ((val >> 1) | (c ? sbit : 0u)) & mask; break;       // RRC
            case 2: { u32 nc = (val & sbit) ? 1u : 0u; val = ((val << 1) | c) & mask; c = nc; break; } // RL
            case 3: { u32 nc = val & 1u; val = ((val >> 1) | (c ? sbit : 0u)) & mask; c = nc; break; } // RR
            case 4: // SLA
            case 6: c = (val & sbit) ? 1u : 0u; val = (val << 1) & mask; break;             // SLL
            case 5: { u32 top = val & sbit; c = val & 1u; val = (val >> 1) | top; break; }  // SRA
            default: c = val & 1u; val = (val >> 1) & mask; break;                          // SRL
        }
    }
    u8 f = c ? kFlagC : 0u;
    if (val & sbit) f |= kFlagS;
    if (val == 0u)  f |= kFlagZ;
    if (bits == 8 && ParityEven((u8)val)) f |= kFlagV;
    cpu.SetF(f);
    return val;
}

// ============================================================================
// 7. TLCS-900H 指令前缀与执行器
// ============================================================================
u32 NGP::DecodeMemEA(u8 prefix, int& extraCyc)
{
    extraCyc = 2;
    const int mode = prefix & 0x07;
    const int grp  = (prefix >> 3) & 0x03;
    if (grp == 0) {
        // (Xrr)
        return GetShortR32(mode) & 0xFFFFFFu;
    }
    if (grp == 1) {
        // (Xrr + d8)
        const s8 d = (s8)Fetch8();
        extraCyc = 4;
        return (u32)((s32)GetShortR32(mode) + (s32)d) & 0xFFFFFFu;
    }
    // grp == 2/3: 扩展内存寻址（0xC0..0xC5 / 0xF0..0xF5）
    switch (mode) {
        case 0: return (u32)Fetch8();                             // (n8)
        case 1: return (u32)Fetch16();                            // (n16)
        case 2: return Fetch24();                                 // (n24)
        case 3: {                                                 // (r32 + d16) / (r32 + r8/r16)
            const u8 sub = Fetch8();
            if ((sub & 0x03u) == 0u) return GetR32(sub) & 0xFFFFFFu;
            if ((sub & 0x03u) == 1u) {
                const s16 d = (s16)Fetch16();
                return (u32)((s32)GetR32((u8)(sub & 0xFCu)) + (s32)d) & 0xFFFFFFu;
            }
            if (sub == 0x03u) {
                const u8 baseR = Fetch8(), idxR = Fetch8();
                return (GetR32(baseR) + (u32)(s32)(s8)GetR8(idxR)) & 0xFFFFFFu;
            }
            if (sub == 0x07u) {
                const u8 baseR = Fetch8(), idxR = Fetch8();
                return (GetR32(baseR) + (u32)(s32)(s16)GetR16(idxR)) & 0xFFFFFFu;
            }
            return GetR32((u8)(sub & 0xFCu)) & 0xFFFFFFu;
        }
        case 4: {                                                 // (-r32) 预减
            const u8 sub = Fetch8();
            const u32 step = 1u << (sub & 3u);
            const u32 nv = (GetR32((u8)(sub & 0xFCu)) - step) & 0xFFFFFFu;
            SetR32((u8)(sub & 0xFCu), nv);
            return nv;
        }
        case 5: {                                                 // (r32+) 后增
            const u8 sub = Fetch8();
            const u32 step = 1u << (sub & 3u);
            const u32 cur = GetR32((u8)(sub & 0xFCu)) & 0xFFFFFFu;
            SetR32((u8)(sub & 0xFCu), (cur + step) & 0xFFFFFFu);
            return cur;
        }
        default: return 0u;
    }
}

int NGP::ExecRegOp(int bits, u8 regCode)
{
    auto GetReg = [&]() -> u32 {
        return (bits == 8) ? (u32)GetR8(regCode) : ((bits == 16) ? (u32)GetR16(regCode) : GetR32(regCode));
    };
    auto SetReg = [&](u32 v) {
        if (bits == 8) SetR8(regCode, (u8)v);
        else if (bits == 16) SetR16(regCode, (u16)v);
        else SetR32(regCode, v);
    };
    auto GetSReg = [&](int r3) -> u32 {
        return (bits == 8) ? (u32)GetShortR8(r3) : ((bits == 16) ? (u32)GetShortR16(r3) : GetShortR32(r3));
    };
    auto SetSReg = [&](int r3, u32 v) {
        if (bits == 8) SetShortR8(r3, (u8)v);
        else if (bits == 16) SetShortR16(r3, (u16)v);
        else SetShortR32(r3, v);
    };
    auto FetchImm = [&]() -> u32 {
        return (bits == 8) ? (u32)Fetch8() : ((bits == 16) ? (u32)Fetch16() : Fetch32());
    };

    const u8 op2 = Fetch8();
    if (op2 == 0x03u) { SetReg(FetchImm()); return 4; }                       // LD r, #imm
    if (op2 == 0x04u) { if (bits == 8) Push16((u16)GetReg()); else if (bits == 16) Push16((u16)GetReg()); else Push32(GetReg()); return 4; }
    if (op2 == 0x05u) { if (bits == 16) SetReg(Pop16()); else if (bits == 32) SetReg(Pop32()); else SetReg(Pop16() & 0xFFu); return 4; }
    if (op2 == 0x06u) { SetReg(~GetReg()); cpu.SetF((u8)(cpu.F() | kFlagH | kFlagN)); return 2; } // CPL
    if (op2 == 0x07u) { SetReg(AluSub(0, GetReg(), 0, bits)); return 2; }     // NEG
    if (op2 == 0x0Cu) { // LINK r32, #d16
        const s16 d = (s16)Fetch16();
        Push32(GetR32(regCode));
        SetR32(regCode, cpu.xreg[3]);
        cpu.xreg[3] = (u32)((s32)cpu.xreg[3] + (s32)d) & 0xFFFFFFu;
        return 8;
    }
    if (op2 == 0x0Du) { // UNLK r32
        cpu.xreg[3] = GetR32(regCode);
        SetR32(regCode, Pop32());
        return 8;
    }
    if (op2 == 0x0Eu || op2 == 0x0Fu) { // BS1F / BS1B A, r16
        const u16 v = (u16)GetReg();
        u8 f = cpu.F() & ~kFlagV;
        if (v == 0u) {
            f |= kFlagV;
        } else if (op2 == 0x0Eu) {
            u8 pos = 0;
            while (pos < 16 && !((v >> pos) & 1u)) pos++;
            SetShortR8(1, pos);
        } else {
            u8 pos = 15;
            while (pos > 0 && !((v >> pos) & 1u)) pos--;
            SetShortR8(1, pos);
        }
        cpu.SetF(f);
        return 4;
    }
    if (op2 == 0x10u && bits == 8) { // DAA r8 (BCD 调整)
        u8 v = (u8)GetReg();
        const u8 oldF = cpu.F();
        const bool n = (oldF & kFlagN) != 0;
        const bool h = (oldF & kFlagH) != 0;
        const bool c = (oldF & kFlagC) != 0;
        u8 corr = 0;
        bool newC = c;
        if (!n) {
            if (h || (v & 0x0Fu) > 9u) corr |= 0x06u;
            if (c || v > 0x99u) { corr |= 0x60u; newC = true; }
            v = (u8)(v + corr);
        } else {
            if (h) corr |= 0x06u;
            if (c) corr |= 0x60u;
            v = (u8)(v - corr);
        }
        u8 nf = (u8)((oldF & kFlagN) | (newC ? kFlagC : 0u));
        if (v & 0x80u) nf |= kFlagS;
        if (v == 0u)   nf |= kFlagZ;
        if (ParityEven(v)) nf |= kFlagV;
        cpu.SetF(nf);
        SetReg(v);
        return 4;
    }
    if (op2 == 0x12u) { // EXTZ
        if (bits == 16) SetReg(GetReg() & 0xFFu);
        else if (bits == 32) SetReg(GetReg() & 0xFFFFu);
        return 2;
    }
    if (op2 == 0x13u) { // EXTS
        if (bits == 16) SetReg((u32)(u16)(s16)(s8)(GetReg() & 0xFFu));
        else if (bits == 32) SetReg((u32)(s32)(s16)(GetReg() & 0xFFFFu));
        return 2;
    }
    if (op2 == 0x14u) { // PAA
        u32 v = GetReg();
        if (v & 1u) v++;
        SetReg(v);
        return 2;
    }
    if (op2 == 0x16u && bits == 16) { // MIRR r16
        u16 v = (u16)GetReg(), out = 0;
        for (int i = 0; i < 16; ++i) out = (u16)((out << 1) | ((v >> i) & 1u));
        SetReg(out);
        return 4;
    }
    if (op2 == 0x2Eu || op2 == 0x2Fu) { // LDC cr, r (0x2E) / LDC r, cr (0x2F) — microDMA 控制寄存器
        const u8 cr = Fetch8();
        const int ch = (cr >> 2) & 3;
        if (op2 == 0x2Eu) {
            const u32 val = GetReg();
            if (cr < 0x10u) dma.dmas[ch] = val & 0xFFFFFFu;
            else if (cr < 0x20u) dma.dmad[ch] = val & 0xFFFFFFu;
            else if ((cr & 3u) == 0u) dma.dmac[ch] = (u16)val;
            else if ((cr & 3u) == 2u) dma.dmam[ch] = (u8)val;
        } else {
            u32 val = 0;
            if (cr < 0x10u) val = dma.dmas[ch];
            else if (cr < 0x20u) val = dma.dmad[ch];
            else if ((cr & 3u) == 0u) val = dma.dmac[ch];
            else if ((cr & 3u) == 2u) val = dma.dmam[ch];
            SetReg(val);
        }
        return 6;
    }
    if (op2 == 0x1Cu) { // DJNZ r, d8
        const s8 rel = (s8)Fetch8();
        const u32 nv = (GetReg() - 1u) & BitMask(bits);
        SetReg(nv);
        if (nv != 0u) cpu.pc = (u32)((s32)cpu.pc + (s32)rel) & 0xFFFFFFu;
        return 6;
    }
    // 0x30..0x37: BIT/RES/SET/CHG/TSET #imm, r
    if (op2 == 0x30u || op2 == 0x31u || op2 == 0x32u || op2 == 0x33u || op2 == 0x34u) {
        const u32 bit = (u32)Fetch8() & (u32)(bits - 1);
        u32 v = GetReg();
        const bool isSet = ((v >> bit) & 1u) != 0u;
        u8 f = (u8)((cpu.F() & kFlagC) | kFlagH | (isSet ? 0u : kFlagZ));
        if (op2 == 0x30u) v &= ~(1u << bit);        // RES
        else if (op2 == 0x31u) v |= (1u << bit);    // SET
        else if (op2 == 0x32u) v ^= (1u << bit);    // CHG
        else if (op2 == 0x34u) v |= (1u << bit);    // TSET
        SetReg(v);
        cpu.SetF(f);
        return 4;
    }
    // 0x40..0x7F: MUL/MULS/DIV/DIVS
    if (op2 == 0x08u || op2 == 0x09u) { // MUL / MULS #imm
        const u32 imm = FetchImm();
        if (bits == 8) {
            const u32 res = (op2 == 0x08u) ? ((GetReg() & 0xFFu) * (imm & 0xFFu))
                                           : (u32)(s32)((s8)GetReg() * (s8)imm);
            SetR16((u8)(regCode & ~1u), (u16)res);
        } else if (bits == 16) {
            const u32 res = (op2 == 0x08u) ? ((GetReg() & 0xFFFFu) * (imm & 0xFFFFu))
                                           : (u32)((s32)(s16)GetReg() * (s32)(s16)imm);
            SetR32((u8)(regCode & ~3u), res);
        }
        return 14;
    }
    if (op2 == 0x0Au || op2 == 0x0Bu) { // DIV / DIVS #imm
        const u32 imm = FetchImm();
        if (imm != 0u) {
            if (bits == 8) {
                const u16 a = GetR16((u8)(regCode & ~1u));
                const u16 q = (op2 == 0x0Au) ? (u16)(a / (imm & 0xFFu)) : (u16)((s16)a / (s8)imm);
                const u16 r = (op2 == 0x0Au) ? (u16)(a % (imm & 0xFFu)) : (u16)((s16)a % (s8)imm);
                SetR16((u8)(regCode & ~1u), (u16)((r << 8) | (q & 0xFFu)));
            } else if (bits == 16) {
                const u32 a = GetR32((u8)(regCode & ~3u));
                const u32 q = (op2 == 0x0Au) ? (a / (imm & 0xFFFFu)) : (u32)((s32)a / (s16)imm);
                const u32 r = (op2 == 0x0Au) ? (a % (imm & 0xFFFFu)) : (u32)((s32)a % (s16)imm);
                SetR32((u8)(regCode & ~3u), ((r & 0xFFFFu) << 16) | (q & 0xFFFFu));
            }
        }
        return 20;
    }
    // 0x40..0x5F: MUL / MULS / DIV / DIVS R, r
    if (op2 >= 0x40u && op2 <= 0x5Fu) {
        const int r3 = op2 & 7;
        const u32 rhs = GetReg();
        if (op2 < 0x50u) { // MUL (0x40..0x47) / MULS (0x48..0x4F)
            const bool isSigned = (op2 >= 0x48u);
            if (bits == 8) {
                const u8 a = GetShortR8(r3);
                const u16 res = isSigned ? (u16)((s16)(s8)a * (s16)(s8)rhs) : (u16)((u16)a * (u16)(rhs & 0xFFu));
                SetShortR16(r3 >> 1, res);
            } else if (bits == 16) {
                const u16 a = GetShortR16(r3);
                const u32 res = isSigned ? (u32)((s32)(s16)a * (s32)(s16)rhs) : ((u32)a * (rhs & 0xFFFFu));
                SetShortR32(r3, res);
            }
            return 14;
        }
        // DIV (0x50..0x57) / DIVS (0x58..0x5F)
        const bool isSigned = (op2 >= 0x58u);
        if (bits == 8 && (rhs & 0xFFu) != 0u) {
            const u16 a = GetShortR16(r3 >> 1);
            const u16 q = isSigned ? (u16)((s16)a / (s8)rhs) : (u16)(a / (rhs & 0xFFu));
            const u16 r = isSigned ? (u16)((s16)a % (s8)rhs) : (u16)(a % (rhs & 0xFFu));
            SetShortR16(r3 >> 1, (u16)((r << 8) | (q & 0xFFu)));
        } else if (bits == 16 && (rhs & 0xFFFFu) != 0u) {
            const u32 a = GetShortR32(r3);
            const u32 q = isSigned ? (u32)((s32)a / (s16)rhs) : (a / (rhs & 0xFFFFu));
            const u32 r = isSigned ? (u32)((s32)a % (s16)rhs) : (a % (rhs & 0xFFFFu));
            SetShortR32(r3, ((r & 0xFFFFu) << 16) | (q & 0xFFFFu));
        }
        return 20;
    }
    // 0x60..0x67 INC #3, r / 0x68..0x6F DEC #3, r
    if (op2 >= 0x60u && op2 <= 0x6Fu) {
        const u32 n = (op2 & 7u) ? (op2 & 7u) : 8u;
        const u8 oldC = cpu.F() & kFlagC;
        const u32 res = (op2 < 0x68u) ? AluAdd(GetReg(), n, 0, bits) : AluSub(GetReg(), n, 0, bits);
        if (bits != 32) cpu.SetF((u8)((cpu.F() & ~kFlagC) | oldC));
        SetReg(res);
        return 2;
    }
    // 0x70..0x7F: SCC cc, r
    if (op2 >= 0x70u && op2 <= 0x7Fu) {
        SetReg(EvalCond(op2 & 15) ? 1u : 0u);
        return 4;
    }
    // 0x88..0x8F: LD R, r / 0x98..0x9F: LD r, R
    if (op2 >= 0x88u && op2 <= 0x8Fu) { SetSReg(op2 & 7, GetReg()); return 2; }
    if (op2 >= 0x98u && op2 <= 0x9Fu) { SetReg(GetSReg(op2 & 7)); return 2; }
    // 0xA8..0xAF: LD r, #3
    if (op2 >= 0xA8u && op2 <= 0xAFu) { SetReg(op2 & 7u); return 2; }
    // 0xB8..0xBF: EX R, r
    if (op2 >= 0xB8u && op2 <= 0xBFu) {
        const u32 t = GetReg();
        SetReg(GetSReg(op2 & 7));
        SetSReg(op2 & 7, t);
        return 4;
    }
    // 0xC8..0xCF: ALU r, #imm
    if (op2 >= 0xC8u && op2 <= 0xCFu) {
        const u32 a = GetReg(), b = FetchImm();
        const u32 cin = (cpu.F() & kFlagC) ? 1u : 0u;
        switch (op2 & 7) {
            case 0: SetReg(AluAdd(a, b, 0, bits)); break;
            case 1: SetReg(AluAdd(a, b, cin, bits)); break;
            case 2: SetReg(AluSub(a, b, 0, bits)); break;
            case 3: SetReg(AluSub(a, b, cin, bits)); break;
            case 4: SetReg(AluLogic(a & b, bits, true)); break;
            case 5: SetReg(AluLogic(a ^ b, bits, false)); break;
            case 6: SetReg(AluLogic(a | b, bits, false)); break;
            case 7: (void)AluSub(a, b, 0, bits); break;
        }
        return 4;
    }
    // 0xD8..0xDF: CP r, #3
    if (op2 >= 0xD8u && op2 <= 0xDFu) { (void)AluSub(GetReg(), op2 & 7u, 0, bits); return 2; }
    // 0xE8..0xEF: Shift #imm, r / 0xF8..0xFF: Shift A, r
    if (op2 >= 0xE8u && op2 <= 0xEFu) {
        const int cnt = (int)(Fetch8() & 0x0Fu);
        SetReg(AluShift(op2 & 7, GetReg(), cnt, bits));
        return 4;
    }
    if (op2 >= 0xF8u && op2 <= 0xFFu) {
        const int cnt = (int)(GetShortR8(1) & 0x0Fu);
        SetReg(AluShift(op2 & 7, GetReg(), cnt, bits));
        return 4;
    }
    // 0x80..0xFF 低 3 位分组：ALU R, r (0x80..0x87 ADD, 0x90..0x97 ADC, 0xA0..0xA7 SUB, 0xB0..0xB7 SBC,
    //   0xC0..0xC7 AND, 0xD0..0xD7 XOR, 0xE0..0xE7 OR, 0xF0..0xF7 CP)
    if (op2 >= 0x80u && (op2 & 0x08u) == 0u) {
        const int r3 = op2 & 7;
        const u32 a = GetSReg(r3), b = GetReg();
        const u32 cin = (cpu.F() & kFlagC) ? 1u : 0u;
        switch ((op2 >> 4) & 7) {
            case 0: SetSReg(r3, AluAdd(a, b, 0, bits)); break;
            case 1: SetSReg(r3, AluAdd(a, b, cin, bits)); break;
            case 2: SetSReg(r3, AluSub(a, b, 0, bits)); break;
            case 3: SetSReg(r3, AluSub(a, b, cin, bits)); break;
            case 4: SetSReg(r3, AluLogic(a & b, bits, true)); break;
            case 5: SetSReg(r3, AluLogic(a ^ b, bits, false)); break;
            case 6: SetSReg(r3, AluLogic(a | b, bits, false)); break;
            case 7: (void)AluSub(a, b, 0, bits); break;
        }
        return 2;
    }
    return 2;
}

int NGP::ExecSrcMemOp(int bits, u32 ea, u8 srcPrefix)
{
    auto RdMem = [&]() -> u32 {
        return (bits == 8) ? (u32)Rd8(ea) : ((bits == 16) ? (u32)Rd16(ea) : Rd32(ea));
    };
    auto WrMem = [&](u32 v) {
        if (bits == 8) Wr8(ea, (u8)v);
        else if (bits == 16) Wr16(ea, (u16)v);
        else Wr32(ea, v);
    };
    auto GetSReg = [&](int r3) -> u32 {
        return (bits == 8) ? (u32)GetShortR8(r3) : ((bits == 16) ? (u32)GetShortR16(r3) : GetShortR32(r3));
    };
    auto SetSReg = [&](int r3, u32 v) {
        if (bits == 8) SetShortR8(r3, (u8)v);
        else if (bits == 16) SetShortR16(r3, (u16)v);
        else SetShortR32(r3, v);
    };
    auto FetchImm = [&]() -> u32 {
        return (bits == 8) ? (u32)Fetch8() : ((bits == 16) ? (u32)Fetch16() : Fetch32());
    };

    const u8 op2 = Fetch8();
    if (op2 == 0x04u) { // PUSH (mem)
        if (bits == 16) Push16((u16)RdMem());
        else if (bits == 32) Push32(RdMem());
        else Push16((u16)RdMem());
        return 6;
    }
    // 0x10..0x17: TLCS-900H 块传输与块比较 (LDI/LDIR/LDD/LDDR/CPI/CPIR/CPD/CPDR, 8/16-bit)
    if (op2 >= 0x10u && op2 <= 0x17u && (bits == 8 || bits == 16)) {
        const u32 step = (bits == 16) ? 2u : 1u;
        const bool isIxIy = ((srcPrefix & 7u) == 5u);
        const int srcIdx = isIxIy ? 5 : 3; // XIY or XHL
        const int dstIdx = isIxIy ? 4 : 2; // XIX or XDE
        const bool isCmp = (op2 >= 0x14u);
        const bool isDec = ((op2 & 2u) != 0u);
        const bool isRep = ((op2 & 1u) != 0u);
        u32 sa = GetShortR32(srcIdx) & 0xFFFFFFu;
        u32 da = GetShortR32(dstIdx) & 0xFFFFFFu;
        u16 bc = GetShortR16(1);
        int iters = 0;
        if (!isCmp) {
            do {
                if (bits == 8) Wr8(da, Rd8(sa));
                else Wr16(da, Rd16(sa));
                sa = (sa + (isDec ? (u32)-(s32)step : step)) & 0xFFFFFFu;
                da = (da + (isDec ? (u32)-(s32)step : step)) & 0xFFFFFFu;
                bc = (u16)(bc - 1u);
                iters++;
            } while (isRep && bc != 0u && iters < 65536);
            SetShortR32(srcIdx, sa);
            SetShortR32(dstIdx, da);
            SetShortR16(1, bc);
            u8 f = (u8)(cpu.F() & ~(kFlagH | kFlagV | kFlagN));
            if (bc != 0u) f |= kFlagV;
            cpu.SetF(f);
        } else {
            const u32 acc = (bits == 8) ? (u32)GetShortR8(1) : (u32)GetShortR16(0);
            bool eq = false;
            do {
                const u32 mv = (bits == 8) ? (u32)Rd8(sa) : (u32)Rd16(sa);
                const u8 oldC = cpu.F() & kFlagC;
                (void)AluSub(acc, mv, 0, bits);
                eq = (cpu.F() & kFlagZ) != 0;
                sa = (sa + (isDec ? (u32)-(s32)step : step)) & 0xFFFFFFu;
                bc = (u16)(bc - 1u);
                u8 f = (u8)((cpu.F() & ~(kFlagC | kFlagV)) | oldC | (bc != 0u ? kFlagV : 0u));
                cpu.SetF(f);
                iters++;
            } while (isRep && bc != 0u && !eq && iters < 65536);
            SetShortR32(srcIdx, sa);
            SetShortR16(1, bc);
        }
        return 6 + iters * 4;
    }
    if (op2 == 0x18u) { // LD (mem), (n16)
        const u32 src = Fetch16();
        if (bits == 8) Wr8(ea, Rd8(src));
        else if (bits == 16) Wr16(ea, Rd16(src));
        else Wr32(ea, Rd32(src));
        return 8;
    }
    if (op2 == 0x19u) { // LD (n16), (mem)
        const u32 dst = Fetch16();
        if (bits == 8) Wr8(dst, (u8)RdMem());
        else if (bits == 16) Wr16(dst, (u16)RdMem());
        else Wr32(dst, RdMem());
        return 8;
    }
    // 0x40..0x5F: MUL / MULS / DIV / DIVS R, (mem)
    if (op2 >= 0x40u && op2 <= 0x5Fu) {
        const int r3 = op2 & 7;
        const u32 rhs = RdMem();
        if (op2 < 0x50u) {
            const bool isSigned = (op2 >= 0x48u);
            if (bits == 8) {
                const u8 a = GetShortR8(r3);
                SetShortR16(r3 >> 1, isSigned ? (u16)((s16)(s8)a * (s16)(s8)rhs) : (u16)((u16)a * (u16)(rhs & 0xFFu)));
            } else if (bits == 16) {
                const u16 a = GetShortR16(r3);
                SetShortR32(r3, isSigned ? (u32)((s32)(s16)a * (s32)(s16)rhs) : ((u32)a * (rhs & 0xFFFFu)));
            }
            return 16;
        }
        const bool isSigned = (op2 >= 0x58u);
        if (bits == 8 && (rhs & 0xFFu) != 0u) {
            const u16 a = GetShortR16(r3 >> 1);
            const u16 q = isSigned ? (u16)((s16)a / (s8)rhs) : (u16)(a / (rhs & 0xFFu));
            const u16 r = isSigned ? (u16)((s16)a % (s8)rhs) : (u16)(a % (rhs & 0xFFu));
            SetShortR16(r3 >> 1, (u16)((r << 8) | (q & 0xFFu)));
        } else if (bits == 16 && (rhs & 0xFFFFu) != 0u) {
            const u32 a = GetShortR32(r3);
            const u32 q = isSigned ? (u32)((s32)a / (s16)rhs) : (a / (rhs & 0xFFFFu));
            const u32 r = isSigned ? (u32)((s32)a % (s16)rhs) : (a % (rhs & 0xFFFFu));
            SetShortR32(r3, ((r & 0xFFFFu) << 16) | (q & 0xFFFFu));
        }
        return 22;
    }
    // 0x20..0x27: LD R, (mem)
    if (op2 >= 0x20u && op2 <= 0x27u) { SetSReg(op2 & 7, RdMem()); return 4; }
    // 0x30..0x37: EX (mem), R
    if (op2 >= 0x30u && op2 <= 0x37u) {
        const u32 mv = RdMem();
        WrMem(GetSReg(op2 & 7));
        SetSReg(op2 & 7, mv);
        return 6;
    }
    // 0x38..0x3F: ALU (mem), #imm
    if (op2 >= 0x38u && op2 <= 0x3Fu) {
        const u32 a = RdMem(), b = FetchImm();
        const u32 cin = (cpu.F() & kFlagC) ? 1u : 0u;
        switch (op2 & 7) {
            case 0: WrMem(AluAdd(a, b, 0, bits)); break;
            case 1: WrMem(AluAdd(a, b, cin, bits)); break;
            case 2: WrMem(AluSub(a, b, 0, bits)); break;
            case 3: WrMem(AluSub(a, b, cin, bits)); break;
            case 4: WrMem(AluLogic(a & b, bits, true)); break;
            case 5: WrMem(AluLogic(a ^ b, bits, false)); break;
            case 6: WrMem(AluLogic(a | b, bits, false)); break;
            case 7: (void)AluSub(a, b, 0, bits); break;
        }
        return 6;
    }
    // 0x60..0x67 INC #3, (mem) / 0x68..0x6F DEC #3, (mem)
    if (op2 >= 0x60u && op2 <= 0x6Fu) {
        const u32 n = (op2 & 7u) ? (op2 & 7u) : 8u;
        const u8 oldC = cpu.F() & kFlagC;
        const u32 res = (op2 < 0x68u) ? AluAdd(RdMem(), n, 0, bits) : AluSub(RdMem(), n, 0, bits);
        if (bits != 32) cpu.SetF((u8)((cpu.F() & ~kFlagC) | oldC));
        WrMem(res);
        return 6;
    }
    // 0x78..0x7F: Shift (mem) by 1
    if (op2 >= 0x78u && op2 <= 0x7Fu) {
        WrMem(AluShift(op2 & 7, RdMem(), 1, bits));
        return 6;
    }
    // 0x80..0xFF: bit3==0 => ALU R, (mem); bit3==1 => ALU (mem), R
    if (op2 >= 0x80u) {
        const int r3 = op2 & 7;
        const bool memDst = (op2 & 0x08u) != 0u;
        const u32 a = memDst ? RdMem() : GetSReg(r3);
        const u32 b = memDst ? GetSReg(r3) : RdMem();
        const u32 cin = (cpu.F() & kFlagC) ? 1u : 0u;
        u32 res = a;
        bool writeBack = true;
        switch ((op2 >> 4) & 7) {
            case 0: res = AluAdd(a, b, 0, bits); break;
            case 1: res = AluAdd(a, b, cin, bits); break;
            case 2: res = AluSub(a, b, 0, bits); break;
            case 3: res = AluSub(a, b, cin, bits); break;
            case 4: res = AluLogic(a & b, bits, true); break;
            case 5: res = AluLogic(a ^ b, bits, false); break;
            case 6: res = AluLogic(a | b, bits, false); break;
            case 7: (void)AluSub(a, b, 0, bits); writeBack = false; break;
        }
        if (writeBack) {
            if (memDst) WrMem(res);
            else SetSReg(r3, res);
        }
        return 6;
    }
    return 4;
}

int NGP::ExecDstMemOp(u32 ea)
{
    const u8 op2 = Fetch8();
    if (op2 == 0x00u) { Wr8(ea, Fetch8()); return 4; }                        // LD (mem), #8
    if (op2 == 0x02u) { Wr16(ea, Fetch16()); return 6; }                      // LD (mem), #16
    if (op2 == 0x04u) { Wr8(ea, (u8)(Pop16() & 0xFFu)); return 6; }           // POPB (mem)
    if (op2 == 0x06u) { Wr16(ea, Pop16()); return 6; }                        // POPW (mem)
    if (op2 >= 0x20u && op2 <= 0x27u) { SetShortR16(op2 & 7, (u16)ea); return 4; } // LDA W, mem
    if (op2 >= 0x30u && op2 <= 0x37u) { SetShortR32(op2 & 7, ea); return 4; }      // LDA X, mem
    if (op2 >= 0x40u && op2 <= 0x47u) { Wr8(ea, GetShortR8(op2 & 7)); return 4; }  // LD (mem), r8
    if (op2 >= 0x50u && op2 <= 0x57u) { Wr16(ea, GetShortR16(op2 & 7)); return 4; }// LD (mem), r16
    if (op2 >= 0x60u && op2 <= 0x67u) { Wr32(ea, GetShortR32(op2 & 7)); return 6; }// LD (mem), r32
    // 0x80..0xCF: 官方 TLCS-900H 位/进位操作（ANDCF/ORCF/XORCF/LDCF/STCF/TSET/RES/SET/CHG/BIT）
    if (op2 >= 0x80u && op2 <= 0xCFu) {
        const u32 bit = op2 & 7u;
        u8 v = Rd8(ea);
        const bool isSet = ((v >> bit) & 1u) != 0u;
        const bool c = (cpu.F() & kFlagC) != 0u;
        if (op2 < 0xA8u) {
            if (op2 < 0x88u)      cpu.SetF((u8)((cpu.F() & ~kFlagC) | ((c && isSet) ? kFlagC : 0u))); // ANDCF
            else if (op2 < 0x90u) cpu.SetF((u8)((cpu.F() & ~kFlagC) | ((c || isSet) ? kFlagC : 0u))); // ORCF
            else if (op2 < 0x98u) cpu.SetF((u8)((cpu.F() & ~kFlagC) | ((c != isSet) ? kFlagC : 0u))); // XORCF
            else if (op2 < 0xA0u) cpu.SetF((u8)((cpu.F() & ~kFlagC) | (isSet ? kFlagC : 0u)));        // LDCF
            else {                                                                                     // STCF
                if (c) v |= (u8)(1u << bit); else v &= (u8)~(1u << bit);
                Wr8(ea, v);
            }
            return 6;
        }
        cpu.SetF((u8)((cpu.F() & kFlagC) | kFlagH | (isSet ? 0u : kFlagZ)));
        if (op2 < 0xB0u)      { v |= (u8)(1u << bit);  Wr8(ea, v); } // 0xA8..0xAF TSET
        else if (op2 < 0xB8u) { v &= (u8)~(1u << bit); Wr8(ea, v); } // 0xB0..0xB7 RES
        else if (op2 < 0xC0u) { v |= (u8)(1u << bit);  Wr8(ea, v); } // 0xB8..0xBF SET
        else if (op2 < 0xC8u) { v ^= (u8)(1u << bit);  Wr8(ea, v); } // 0xC0..0xC7 CHG
        // 0xC8..0xCF BIT (只读测试不写回)
        return 6;
    }
    if (op2 >= 0xD0u && op2 <= 0xDFu) { // JP cc, mem
        if (EvalCond(op2 & 15)) cpu.pc = ea & 0xFFFFFFu;
        return 6;
    }
    if (op2 >= 0xE0u && op2 <= 0xEFu) { // CALL cc, mem
        if (EvalCond(op2 & 15)) { Push32(cpu.pc); cpu.pc = ea & 0xFFFFFFu; }
        return 8;
    }
    if (op2 >= 0xF0u && op2 <= 0xFFu) { // RET cc
        if (EvalCond(op2 & 15)) cpu.pc = Pop32() & 0xFFFFFFu;
        return 8;
    }
    return 4;
}

int NGP::StepCpu()
{
    if (cpu.halted) return 8;
    const u8 op = Fetch8();
    switch (op) {
        case 0x00u: return 2;                                        // NOP
        case 0x02u: Push16(cpu.sr); return 4;                        // PUSH SR
        case 0x03u: cpu.sr = Pop16(); return 4;                      // POP SR
        case 0x05u: cpu.halted = true; return 4;                     // HALT
        case 0x06u: {                                                // EI #imm3
            const u8 lv = Fetch8() & 7u;
            cpu.sr = (u16)((cpu.sr & ~0x7000u) | ((u16)lv << 12));
            return 4;
        }
        case 0x07u: {                                                // RETI
            cpu.sr = Pop16();
            cpu.pc = Pop32() & 0xFFFFFFu;
            return 10;
        }
        case 0x08u: { const u8 a = Fetch8(), v = Fetch8(); Wr8(a, v); return 4; }
        case 0x09u: { Push16(Fetch8()); return 4; }
        case 0x0Au: { const u8 a = Fetch8(); const u16 v = Fetch16(); Wr16(a, v); return 6; }
        case 0x0Bu: { Push16(Fetch16()); return 6; }
        case 0x0Cu: { const int r = (cpu.Rfp() + 1) & 3; cpu.sr = (u16)((cpu.sr & ~0x0300u) | (r << 8)); return 2; } // INCF
        case 0x0Du: { const int r = (cpu.Rfp() - 1) & 3; cpu.sr = (u16)((cpu.sr & ~0x0300u) | (r << 8)); return 2; } // DECF
        case 0x0Eu: cpu.pc = Pop32() & 0xFFFFFFu; return 8;          // RET
        case 0x0Fu: { const s16 d = (s16)Fetch16(); cpu.pc = Pop32() & 0xFFFFFFu; cpu.xreg[3] = (u32)((s32)cpu.xreg[3] + d) & 0xFFFFFFu; return 10; }
        case 0x10u: cpu.SetF((u8)(cpu.F() & ~(kFlagC | kFlagN | kFlagH))); return 2;           // RCF
        case 0x11u: cpu.SetF((u8)((cpu.F() & ~(kFlagN | kFlagH)) | kFlagC)); return 2;         // SCF
        case 0x12u: cpu.SetF((u8)((cpu.F() & ~kFlagN) ^ kFlagC)); return 2;                    // CCF
        case 0x13u: cpu.SetF((u8)((cpu.F() & ~(kFlagC | kFlagN)) | ((cpu.F() & kFlagZ) ? 0u : kFlagC))); return 2; // ZCF
        case 0x14u: Push16(GetShortR8(1)); return 4;                 // PUSH A
        case 0x15u: SetShortR8(1, (u8)(Pop16() & 0xFFu)); return 4;  // POP A
        case 0x16u: { const u8 t = cpu.F(); cpu.SetF(cpu.fPrime); cpu.fPrime = t; return 2; }  // EX F,F'
        case 0x17u: { const u8 r = Fetch8() & 3u; cpu.sr = (u16)((cpu.sr & ~0x0300u) | (r << 8)); return 2; } // LDF #imm
        case 0x18u: Push16(cpu.F()); return 4;                       // PUSH F
        case 0x19u: cpu.SetF((u8)(Pop16() & 0xFFu)); return 4;       // POP F
        case 0x1Au: cpu.pc = Fetch16(); return 6;                    // JP #16
        case 0x1Bu: cpu.pc = Fetch24(); return 8;                    // JP #24
        case 0x1Cu: { const u32 dst = Fetch16(); Push32(cpu.pc); cpu.pc = dst; return 10; } // CALL #16
        case 0x1Du: { const u32 dst = Fetch24(); Push32(cpu.pc); cpu.pc = dst; return 12; } // CALL #24
        case 0x1Eu: { const s16 rel = (s16)Fetch16(); Push32(cpu.pc); cpu.pc = (u32)((s32)cpu.pc + rel) & 0xFFFFFFu; return 10; } // CALR
        default: break;
    }

    if (op >= 0x20u && op <= 0x27u) { SetShortR8(op & 7, Fetch8()); return 3; }
    if (op >= 0x28u && op <= 0x2Fu) { Push16(GetShortR16(op & 7)); return 4; }
    if (op >= 0x30u && op <= 0x37u) { SetShortR16(op & 7, Fetch16()); return 4; }
    if (op >= 0x38u && op <= 0x3Fu) { Push32(GetShortR32(op & 7)); return 6; }
    if (op >= 0x40u && op <= 0x47u) { SetShortR32(op & 7, Fetch32()); return 6; }
    if (op >= 0x48u && op <= 0x4Fu) { SetShortR16(op & 7, Pop16()); return 4; }
    if (op >= 0x58u && op <= 0x5Fu) { SetShortR32(op & 7, Pop32()); return 6; }

    if (op >= 0x60u && op <= 0x6Fu) { // JR cc, rel8
        const s8 rel = (s8)Fetch8();
        if (EvalCond(op & 15)) { cpu.pc = (u32)((s32)cpu.pc + (s32)rel) & 0xFFFFFFu; return 6; }
        return 4;
    }
    if (op >= 0x70u && op <= 0x7Fu) { // JRL cc, rel16
        const s16 rel = (s16)Fetch16();
        if (EvalCond(op & 15)) { cpu.pc = (u32)((s32)cpu.pc + (s32)rel) & 0xFFFFFFu; return 8; }
        return 4;
    }

    // 源内存前缀：80-8F (8-bit), 90-9F (16-bit), A0-AF (32-bit), C0-C5 (8-bit ext), D0-D5 (16-bit ext), E0-E5 (32-bit ext)
    if (op >= 0x80u && op <= 0xAFu) {
        const int bits = (op < 0x90u) ? 8 : ((op < 0xA0u) ? 16 : 32);
        int extra = 0;
        const u32 ea = DecodeMemEA((u8)(op & 0x0Fu), extra);
        return extra + ExecSrcMemOp(bits, ea, op);
    }
    if ((op >= 0xC0u && op <= 0xC5u) || (op >= 0xD0u && op <= 0xD5u) || (op >= 0xE0u && op <= 0xE5u)) {
        const int bits = (op < 0xD0u) ? 8 : ((op < 0xE0u) ? 16 : 32);
        int extra = 0;
        const u32 ea = DecodeMemEA((u8)(0x10u | (op & 7u)), extra);
        return extra + ExecSrcMemOp(bits, ea, op);
    }

    // 寄存器前缀：C7 (ext r8), C8-CF (r8), D7 (ext r16), D8-DF (r16), E7 (ext r32), E8-EF (r32)
    // 注意短 8 位编码 0=W(byte1), 1=A(byte0), 2=B(byte1), 3=C(byte0)... -> 映射到 4 字节步长扩展码: ((r3>>1)<<2) | ((r3&1)^1)
    if (op == 0xC7u) return ExecRegOp(8, Fetch8());
    if (op >= 0xC8u && op <= 0xCFu) {
        const u8 r3 = op & 7u;
        return ExecRegOp(8, (u8)(0xE0u | ((r3 >> 1) << 2) | ((r3 & 1u) ^ 1u)));
    }
    if (op == 0xD7u) return ExecRegOp(16, Fetch8());
    if (op >= 0xD8u && op <= 0xDFu) return ExecRegOp(16, (u8)(0xE0u | ((op & 7u) << 2)));
    if (op == 0xE7u) return ExecRegOp(32, Fetch8());
    if (op >= 0xE8u && op <= 0xEFu) return ExecRegOp(32, (u8)(0xE0u | ((op & 7u) << 2)));

    // 目标内存前缀：B0-BF (short dst) / F0-F5 (ext dst)
    if (op >= 0xB0u && op <= 0xBFu) {
        int extra = 0;
        const u32 ea = DecodeMemEA((u8)(op & 0x0Fu), extra);
        return extra + ExecDstMemOp(ea);
    }
    if (op >= 0xF0u && op <= 0xF5u) {
        int extra = 0;
        const u32 ea = DecodeMemEA((u8)(0x10u | (op & 7u)), extra);
        return extra + ExecDstMemOp(ea);
    }

    // SWI 0..7（0xF8..0xFF）—— SWI 1 由内置 HLE BIOS 存根分发
    if (op >= 0xF8u) {
        const int swi = op & 7;
        if (swi == 1 && cpu.pc >= 0xFFF000u) {
            HandleBiosSyscall();
            return 12;
        }
        const u32 vecAddr = Rd32(0x006FB8u + (u32)swi * 4u) & 0xFFFFFFu;
        if (vecAddr != 0u && vecAddr != 0xFFFFFFu) {
            Push32(cpu.pc);
            Push16(cpu.sr);
            cpu.pc = vecAddr;
        }
        return 12;
    }

    return 2;
}

// ============================================================================
// 8. 主帧循环（199 扫描线 × 515 CPU 周期 ≈ 6.144 MHz / 59.95 Hz）
// ============================================================================
void NGP::RunFrame()
{
    if (rom.empty()) return;
    // 同步 BIOS 约定的手柄镜像（$6F82）
    ram[0x2F82] = padState;

    constexpr int kCyclesPerLine = 515;
    for (int line = 0; line < kTotalLines; ++line) {
        scanline = line;
        if (line == kScreenH) {
            if ((vram[0x0000] & 0x80u) && !TriggerMicroDma(0x0Bu)) irqPending |= (1u << 0); // VBlank IRQ
        } else if (line < kScreenH) {
            if ((vram[0x0000] & 0x40u) && !TriggerMicroDma(0x0Au)) irqPending |= (1u << 1); // HBlank IRQ
        }

        int ran = 0;
        while (ran < kCyclesPerLine) {
            CheckInterrupts();
            const int c = StepCpu();
            ran += c;
            cpu.cycles += (u64)c;
            StepTimers(c);
        }

        // Z80 副处理器按 3.072 MHz（主频一半）推进
        if (z80Enabled && !z80Reset) {
            z80.Run(z80.cyc + (u64)(ran / 2));
        }

        if (line < kScreenH) RenderScanline(line);
        AudioStep(ran);
    }
    frameCount++;
}

// ============================================================================
// 9. 确定性即时存档与电池 Flash 存档
// ============================================================================
bool NGP::SerializeState(std::vector<u8>& buf, bool saving)
{
    if (saving) {
        buf.clear();
        PutPod(buf, kNgpStateMagic);
        PutPod(buf, kNgpStateVer);
        const u32 romSz = (u32)rom.size();
        PutPod(buf, romSz);
        PutPod(buf, cpu);
        PutPod(buf, z80.a); PutPod(buf, z80.f); PutPod(buf, z80.b); PutPod(buf, z80.c);
        PutPod(buf, z80.d); PutPod(buf, z80.e); PutPod(buf, z80.h); PutPod(buf, z80.l);
        PutPod(buf, z80.ix); PutPod(buf, z80.iy); PutPod(buf, z80.sp); PutPod(buf, z80.pc);
        PutPod(buf, z80.i); PutPod(buf, z80.r); PutPod(buf, z80.iff1); PutPod(buf, z80.iff2);
        PutPod(buf, z80.im); PutPod(buf, z80.halted); PutPod(buf, z80.cyc);
        PutPod(buf, z80Enabled); PutPod(buf, z80Reset); PutPod(buf, sndEnabled);
        PutPod(buf, commByte);
        PutPod(buf, psg);
        buf.insert(buf.end(), sfr, sfr + sizeof(sfr));
        buf.insert(buf.end(), ram, ram + sizeof(ram));
        buf.insert(buf.end(), z80Ram, z80Ram + sizeof(z80Ram));
        buf.insert(buf.end(), vram, vram + sizeof(vram));
        PutPod(buf, dma);
        buf.insert(buf.end(), tReg, tReg + sizeof(tReg));
        buf.insert(buf.end(), tCnt, tCnt + sizeof(tCnt));
        PutPod(buf, tPrescale);
        PutPod(buf, scanline);
        PutPod(buf, frameCount);
        PutPod(buf, irqPending);
        PutPod(buf, flashState);
        PutPod(buf, flashIdMode);
        PutPod(buf, padState);
        const auto* fbBytes = reinterpret_cast<const u8*>(fb);
        buf.insert(buf.end(), fbBytes, fbBytes + sizeof(fb));
        return true;
    }

    size_t off = 0;
    u32 magic = 0, ver = 0, romSz = 0;
    if (!GetPod(buf, off, magic) || magic != kNgpStateMagic) return false;
    if (!GetPod(buf, off, ver) || ver != kNgpStateVer) return false;
    if (!GetPod(buf, off, romSz) || romSz != (u32)rom.size()) return false;

    const size_t expected =
        off + sizeof(cpu) + sizeof(z80.a) * 8 + sizeof(z80.ix) * 4 + sizeof(z80.i) * 2 +
        sizeof(z80.iff1) * 2 + sizeof(z80.im) + sizeof(z80.halted) + sizeof(z80.cyc) +
        sizeof(z80Enabled) + sizeof(z80Reset) + sizeof(sndEnabled) + sizeof(commByte) +
        sizeof(psg) + sizeof(sfr) + sizeof(ram) + sizeof(z80Ram) + sizeof(vram) + sizeof(dma) +
        sizeof(tReg) + sizeof(tCnt) + sizeof(tPrescale) + sizeof(scanline) +
        sizeof(frameCount) + sizeof(irqPending) + sizeof(flashState) + sizeof(flashIdMode) +
        sizeof(padState) + sizeof(fb);
    if (buf.size() != expected) return false;

    GetPod(buf, off, cpu);
    GetPod(buf, off, z80.a); GetPod(buf, off, z80.f); GetPod(buf, off, z80.b); GetPod(buf, off, z80.c);
    GetPod(buf, off, z80.d); GetPod(buf, off, z80.e); GetPod(buf, off, z80.h); GetPod(buf, off, z80.l);
    GetPod(buf, off, z80.ix); GetPod(buf, off, z80.iy); GetPod(buf, off, z80.sp); GetPod(buf, off, z80.pc);
    GetPod(buf, off, z80.i); GetPod(buf, off, z80.r); GetPod(buf, off, z80.iff1); GetPod(buf, off, z80.iff2);
    GetPod(buf, off, z80.im); GetPod(buf, off, z80.halted); GetPod(buf, off, z80.cyc);
    GetPod(buf, off, z80Enabled); GetPod(buf, off, z80Reset); GetPod(buf, off, sndEnabled);
    GetPod(buf, off, commByte);
    GetPod(buf, off, psg);
    std::memcpy(sfr, buf.data() + off, sizeof(sfr)); off += sizeof(sfr);
    std::memcpy(ram, buf.data() + off, sizeof(ram)); off += sizeof(ram);
    std::memcpy(z80Ram, buf.data() + off, sizeof(z80Ram)); off += sizeof(z80Ram);
    std::memcpy(vram, buf.data() + off, sizeof(vram)); off += sizeof(vram);
    GetPod(buf, off, dma);
    std::memcpy(tReg, buf.data() + off, sizeof(tReg)); off += sizeof(tReg);
    std::memcpy(tCnt, buf.data() + off, sizeof(tCnt)); off += sizeof(tCnt);
    GetPod(buf, off, tPrescale);
    GetPod(buf, off, scanline);
    GetPod(buf, off, frameCount);
    GetPod(buf, off, irqPending);
    GetPod(buf, off, flashState);
    GetPod(buf, off, flashIdMode);
    GetPod(buf, off, padState);
    std::memcpy(fb, buf.data() + off, sizeof(fb)); off += sizeof(fb);
    return off == buf.size();
}

bool NGP::ExportBattery(std::vector<u8>& out) const
{
    out.clear();
    if (flash.empty() || !romMeta.flashDirty) return false;
    // 保存自 ROM 尾部 64 KB Flash 用户区（NGPC 标准用户存档扇区）
    const size_t saveLen = std::min<size_t>(flash.size(), 65536u);
    const size_t start = flash.size() - saveLen;
    out.assign(flash.begin() + (ptrdiff_t)start, flash.end());
    return !out.empty();
}

bool NGP::ImportBattery(const std::vector<u8>& in)
{
    if (in.empty() || flash.empty()) return false;
    const size_t saveLen = std::min<size_t>(in.size(), std::min<size_t>(flash.size(), 65536u));
    const size_t start = flash.size() - saveLen;
    std::memcpy(flash.data() + start, in.data(), saveLen);
    romMeta.flashDirty = false;
    return true;
}
