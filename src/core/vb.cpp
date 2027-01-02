// ============================================================================
// vb.cpp —— 自研 Nintendo Virtual Boy（VB）核心实现
//
// 包含：
//   1. NEC V810 32-bit RISC CPU 全格式（Format I–VII + FPU-S + 位串 + 异常处理）
//   2. VIP 384×224 双目渲染引擎（Normal BG / H-Bias / Affine / OBJ + 视差 + 3 种配色模式）
//   3. VSU 6 声道立体声合成（4 波形表 + 1 扫频调制 + 1 LFSR 噪声，44.1 kHz）
//   4. 硬件 16-bit 定时器、16-bit 双十字键手柄、64 KB SRAM 与确定性即时存档
// ============================================================================
#include "vb.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

// V810 PSW 标志位
constexpr u32 kPswZ  = 1u << 0;
constexpr u32 kPswS  = 1u << 1;
constexpr u32 kPswOV = 1u << 2;
constexpr u32 kPswCY = 1u << 3;
constexpr u32 kPswID = 1u << 12;
constexpr u32 kPswEP = 1u << 14;
constexpr u32 kPswNP = 1u << 15;

constexpr u32 kVbStateMagic = 0x31425659u; // 'YVB1'
constexpr u32 kVbStateVer   = 1u;

inline s32 SignExt(u32 v, int bits)
{
    const int sh = 32 - bits;
    return (s32)(v << sh) >> sh;
}

inline float U32ToF32(u32 u)
{
    float f = 0.0f;
    std::memcpy(&f, &u, sizeof(f));
    return f;
}

inline u32 F32ToU32(float f)
{
    u32 u = 0;
    std::memcpy(&u, &f, sizeof(u));
    return u;
}

inline u16 Rgb888To565(int r, int g, int b)
{
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

// VIP 字符地址（4 个 CHR 表分别位于 VIP RAM $06000 / $0E000 / $16000 / $1E000）
inline u32 VipCharAddr(int tile)
{
    tile &= 0x7FF;
    const u32 bank = (u32)(tile >> 9);
    const u32 idx  = (u32)(tile & 0x1FF);
    return 0x6000u + bank * 0x8000u + idx * 16u;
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
// 1. ROM 载入与复位
// ============================================================================
bool VB::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "VB: 无法打开 ROM 文件 " + path; return false; }
    std::vector<u8> data;
    u8 buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        data.insert(data.end(), buf, buf + n);
        if (data.size() > 16u * 1024u * 1024u) {
            std::fclose(f);
            err = "VB: ROM 体积超过 16 MB 上限";
            return false;
        }
    }
    std::fclose(f);
    if (data.size() < 0x220u) {
        err = "VB: ROM 体积过小（至少需要 544 字节含页尾中断向量）";
        return false;
    }

    // 向上取整至 2 的幂（Virtual Boy 卡带地址线按 2 的幂镜像）
    size_t pow2 = 1024u;
    while (pow2 < data.size() && pow2 < 16u * 1024u * 1024u) pow2 <<= 1;
    data.resize(pow2, 0xFFu);

    rom = std::move(data);
    romMeta.romMask = (u32)(rom.size() - 1u);
    romMeta.sramDirty = false;
    romPath = path;

    // Virtual Boy 标准卡带标题位于 ROM 尾部 -0x220 处（20 字节 ASCII）
    cartTitle.clear();
    if (rom.size() >= 0x220u) {
        char t[21] = {};
        std::memcpy(t, rom.data() + rom.size() - 0x220u, 20);
        for (int i = 0; i < 20; ++i) {
            if ((unsigned char)t[i] < 0x20u || (unsigned char)t[i] > 0x7Eu) t[i] = ' ';
        }
        cartTitle = t;
    }

    std::memset(sram, 0, sizeof(sram));
    Reset();
    return true;
}

void VB::Reset()
{
    cpu = Cpu{};
    cpu.pc = 0xFFFFFFF0u;          // NEC V810 硬件复位向量
    cpu.sreg[4] = 0x0000FFF0u;     // ECR = Reset
    cpu.sreg[5] = 0x00008000u;     // PSW: NP=1
    cpu.sreg[6] = 0x00005346u;     // PIR: V810

    std::memset(vipRam, 0, sizeof(vipRam));
    std::memset(vipReg, 0, sizeof(vipReg));
    std::memset(eyeL, 0, sizeof(eyeL));
    std::memset(eyeR, 0, sizeof(eyeR));
    std::memset(wram, 0, sizeof(wram));
    std::memset(hwReg, 0, sizeof(hwReg));
    std::memset(fb, 0, sizeof(fb));
    vsu = VsuState{};
    audio = AudioBuf{};

    // VIP 默认亮度寄存器（BRTA/BRTB/BRTC）与调色板（1/2/3 阶梯亮度）
    vipReg[0x12] = 32;   // BRTA ($24)
    vipReg[0x13] = 64;   // BRTB ($26)
    vipReg[0x14] = 32;   // BRTC ($28)
    for (int i = 0; i < 4; ++i) {
        vipReg[0x30 + i] = 0xE4u;  // GPLT0..3: c1=1, c2=2, c3=3
        vipReg[0x34 + i] = 0xE4u;  // JPLT0..3
    }
    vipReg[0x21] = 0x0002u;        // XPCTRL: XPEN=1

    timerReload = timerCounter = 0;
    timerPrescale = 0;
    padButtons = 0x0002u;
    frameCount = 0;
    vipIrqPending = false;
    timIrqPending = false;
}

// ============================================================================
// 2. NEC V810 27-bit 地址解码总线
// ============================================================================
u8 VB::Rd8(u32 a)
{
    const u32 seg = (a >> 24) & 7u;
    const u32 off = a & 0x00FFFFFFu;
    switch (seg) {
        case 0: { // VIP
            if (off < 0x40000u) return vipRam[off];
            if (off >= 0x78000u && off < 0x80000u) { // VIP 2048 字符线性镜像窗口 -> $06000/$0E000/$16000/$1E000
                const u32 rel  = off - 0x78000u;
                const u32 bank = rel >> 13;
                const u32 inB  = rel & 0x1FFFu;
                return vipRam[0x6000u + bank * 0x8000u + inB];
            }
            if (off >= 0x5F800u && off < 0x5F880u) {
                const u32 ri = (off - 0x5F800u) >> 1;
                u16 v = vipReg[ri];
                if (ri == 0x10u) { // DPSTTS ($20): 始终反映 SCANRDY + 同步 DPCTRL 显示/锁相状态
                    const u16 dpctrl = vipReg[0x11];
                    const u16 fbBit  = (frameCount & 1u) ? 0x0010u : 0x0004u; // L1/L0 交替
                    v = (u16)(0x0040u | (dpctrl & 0x0702u) | ((dpctrl & 0x0002u) ? fbBit : 0u));
                } else if (ri == 0x20u) { // XPSTTS ($40): 反映 XPEN 与当前绘图缓冲
                    const u16 xpctrl = vipReg[0x21];
                    v = (u16)((xpctrl & 0x0002u) ? (0x0002u | ((frameCount & 1u) ? 0x0004u : 0x0008u)) : 0u);
                }
                return (off & 1u) ? (u8)(v >> 8) : (u8)(v & 0xFFu);
            }
            return 0u;
        }
        case 1: { // VSU (只读返回 0)
            return 0u;
        }
        case 2: { // 硬件控制寄存器 ($02000000..$0200003F)
            const u32 reg = (off >> 2) & 0x0Fu;
            if (reg == 4) return (u8)(padButtons & 0xFFu);          // SDLR ($10)
            if (reg == 5) return (u8)((padButtons >> 8) & 0xFFu);   // SDHR ($14)
            if (reg == 6) return (u8)(timerCounter & 0xFFu);        // TLR ($18)
            if (reg == 7) return (u8)((timerCounter >> 8) & 0xFFu); // THR ($1C)
            if (reg == 8) return hwReg[8];                          // TCR ($20)
            if (reg == 10) return (u8)(hwReg[10] & ~0x02u);         // SCR ($28: SI_STAT=0 读取就绪)
            return hwReg[reg];
        }
        case 5: return wram[off & 0xFFFFu];
        case 6: return sram[off & 0xFFFFu];
        case 7: return rom.empty() ? 0xFFu : rom[off & romMeta.romMask];
        default: return 0u;
    }
}

void VB::Wr8(u32 a, u8 v)
{
    const u32 seg = (a >> 24) & 7u;
    const u32 off = a & 0x00FFFFFFu;
    switch (seg) {
        case 0: { // VIP
            if (off < 0x40000u) { vipRam[off] = v; return; }
            if (off >= 0x78000u && off < 0x80000u) { // VIP 2048 字符线性镜像窗口 -> $06000/$0E000/$16000/$1E000
                const u32 rel  = off - 0x78000u;
                const u32 bank = rel >> 13;
                const u32 inB  = rel & 0x1FFFu;
                vipRam[0x6000u + bank * 0x8000u + inB] = v;
                return;
            }
            if (off >= 0x5F800u && off < 0x5F880u) {
                const u32 ri = (off - 0x5F800u) >> 1;
                if (off & 1u) vipReg[ri] = (u16)((vipReg[ri] & 0x00FFu) | ((u16)v << 8));
                else          vipReg[ri] = (u16)((vipReg[ri] & 0xFF00u) | (u16)v);
                if (ri == 2) { // INTCLR ($04)
                    vipReg[0] &= (u16)~vipReg[2];
                    if ((vipReg[0] & vipReg[1]) == 0u) vipIrqPending = false;
                }
            }
            return;
        }
        case 1: { // VSU ($01000000..$010005FF)
            if (off < 0x280u) {
                const u32 wIdx = (off >> 7) & 7u;
                const u32 sIdx = (off >> 2) & 31u;
                if (wIdx < 5u) vsu.waveRam[wIdx][sIdx] = (u8)(v & 0x3Fu);
            } else if (off < 0x300u) {
                const u32 mIdx = ((off - 0x280u) >> 2) & 31u;
                vsu.modRam[mIdx] = (s8)v;
            } else if (off >= 0x400u && off < 0x580u) {
                const u32 chIdx = (off - 0x400u) >> 6;
                const u32 reg   = ((off - 0x400u) & 0x3Fu) >> 2;
                if (chIdx < 6u) {
                    VsuCh& c = vsu.ch[chIdx];
                    switch (reg) {
                        case 0: c.intl = v; if (v & 0x80u) { c.phase = 0; c.envVol = (u8)(c.ev0 >> 4); c.lfsr = 0x7FFFu; } break;
                        case 1: c.lrv = v; break;
                        case 2: c.freq = (u16)((c.freq & 0x700u) | v); break;
                        case 3: c.freq = (u16)((c.freq & 0x0FFu) | (((u16)(v & 7u)) << 8)); break;
                        case 4: c.ev0 = v; c.envVol = (u8)(v >> 4); break;
                        case 5: c.ev1 = v; break;
                        case 6: c.ramIdx = (u8)(v & 7u); break;
                        case 7: c.swp = v; break;
                        default: break;
                    }
                }
            } else if (off == 0x580u && (v & 1u)) {
                for (int i = 0; i < 6; ++i) vsu.ch[i].intl &= (u8)~0x80u;
            }
            return;
        }
        case 2: { // 硬件控制寄存器
            const u32 reg = (off >> 2) & 0x0Fu;
            if (reg == 6) { timerReload = (u16)((timerReload & 0xFF00u) | v); timerCounter = timerReload; }
            else if (reg == 7) { timerReload = (u16)((timerReload & 0x00FFu) | ((u16)v << 8)); timerCounter = timerReload; }
            else if (reg == 8) {
                if (v & 0x04u) { hwReg[8] &= (u8)~0x02u; timIrqPending = false; } // ZStatClr
                hwReg[8] = (u8)((hwReg[8] & 0x02u) | (v & 0x19u));
            } else {
                hwReg[reg] = v;
            }
            return;
        }
        case 5: wram[off & 0xFFFFu] = v; return;
        case 6: sram[off & 0xFFFFu] = v; romMeta.sramDirty = true; return;
        default: return;
    }
}

u16 VB::Rd16(u32 a)
{
    a &= ~1u;
    const u32 seg = (a >> 24) & 7u;
    const u32 off = a & 0x00FFFFFFu;
    if (seg == 7u && !rom.empty()) {
        const u32 o = off & romMeta.romMask;
        return (u16)((u16)rom[o] | ((u16)rom[(o + 1u) & romMeta.romMask] << 8));
    }
    if (seg == 5u) {
        const u32 o = off & 0xFFFEu;
        return (u16)((u16)wram[o] | ((u16)wram[o + 1u] << 8));
    }
    return (u16)((u16)Rd8(a) | ((u16)Rd8(a + 1u) << 8));
}

u32 VB::Rd32(u32 a)
{
    a &= ~3u;
    return (u32)Rd16(a) | ((u32)Rd16(a + 2u) << 16);
}

void VB::Wr16(u32 a, u16 v)
{
    a &= ~1u;
    const u32 seg = (a >> 24) & 7u;
    const u32 off = a & 0x00FFFFFFu;
    if (seg == 0u && off >= 0x5F800u && off < 0x5F880u) {
        const u32 ri = (off - 0x5F800u) >> 1;
        vipReg[ri] = v;
        if (ri == 2) {
            vipReg[0] &= (u16)~v;
            if ((vipReg[0] & vipReg[1]) == 0u) vipIrqPending = false;
        }
        return;
    }
    Wr8(a, (u8)(v & 0xFFu));
    Wr8(a + 1u, (u8)(v >> 8));
}

void VB::Wr32(u32 a, u32 v)
{
    a &= ~3u;
    Wr16(a, (u16)(v & 0xFFFFu));
    Wr16(a + 2u, (u16)(v >> 16));
}

// ============================================================================
// 3. VIP 384×224 双目立体渲染引擎
// ============================================================================
void VB::RenderWorld(int worldIdx, int eye)
{
    const u32 wb = 0x3D800u + (u32)worldIdx * 32u;
    auto rd16 = [&](u32 off) -> u16 {
        return (u16)(vipRam[off] | (vipRam[off + 1u] << 8));
    };

    const u16 hdr = rd16(wb + 0);
    const bool lon = (hdr & 0x8000u) != 0u;
    const bool ron = (hdr & 0x4000u) != 0u;
    if ((eye == 0 && !lon) || (eye == 1 && !ron)) return;

    const int bgm = (hdr >> 12) & 3;
    u8* const dst = (eye == 0) ? eyeL : eyeR;

    // OBJ 世界（bgm == 3）
    if (bgm == 3) {
        // 用 SPT3..0 选择对象组（简化按当前世界匹配的 OBJ 组或全扫描非零对象）
        const int sptStart = (int)(vipReg[0x24 + (worldIdx & 3)] & 0x3FFu);
        const int sptEnd   = (worldIdx & 3) ? (int)(vipReg[0x24 + ((worldIdx - 1) & 3)] & 0x3FFu) : 0;
        const int hiIdx = (sptStart > 0) ? sptStart : 1023;
        const int loIdx = (sptStart > sptEnd) ? sptEnd : 0;
        for (int oi = hiIdx; oi >= loIdx; --oi) {
            const u32 oa = 0x3E000u + (u32)oi * 8u;
            const s32 jx = SignExt(rd16(oa + 0), 10);
            const u16 jpRaw = rd16(oa + 2);
            const bool jlon = (jpRaw & 0x8000u) != 0u;
            const bool jron = (jpRaw & 0x4000u) != 0u;
            if ((eye == 0 && !jlon) || (eye == 1 && !jron)) continue;
            const s32 jp = SignExt(jpRaw & 0x3FFu, 10);
            const s32 jy = SignExt(rd16(oa + 4), 10);
            const u16 jca = rd16(oa + 6);
            const int tile = jca & 0x7FF;
            const bool vf = (jca & 0x1000u) != 0u;
            const bool hf = (jca & 0x2000u) != 0u;
            const u16 jplt = vipReg[0x34 + ((jca >> 14) & 3)];
            const int sx0 = jx + (eye == 0 ? -jp : jp);
            const u32 chBase = VipCharAddr(tile);
            for (int py = 0; py < 8; ++py) {
                const int sy = jy + py;
                if (sy < 0 || sy >= kScreenH) continue;
                const int ty = vf ? (7 - py) : py;
                const u16 row = rd16(chBase + (u32)ty * 2u);
                if (row == 0u) continue;
                u8* const drow = &dst[sy * kScreenW];
                for (int px = 0; px < 8; ++px) {
                    const int sx = sx0 + px;
                    if (sx < 0 || sx >= kScreenW) continue;
                    const int tx = hf ? (7 - px) : px;
                    const int ci = (row >> (tx * 2)) & 3;
                    if (!ci) continue;
                    drow[sx] = (u8)((jplt >> (ci * 2)) & 3u);
                }
            }
        }
        return;
    }

    // Normal BG (0) / H-Bias (1) / Affine (2)
    const int bgBase = hdr & 0x0F;
    const int scx = 1 << ((hdr >> 10) & 3);
    const int scy = 1 << ((hdr >> 8) & 3);
    const bool over = (hdr & 0x0080u) != 0u;
    const s32 gx = SignExt(rd16(wb + 2), 10);
    const s32 gp = SignExt(rd16(wb + 4), 10);
    const s32 gy = SignExt(rd16(wb + 6), 10);
    const s32 mx = SignExt(rd16(wb + 8), 13);
    const s32 mp = SignExt(rd16(wb + 10), 15);
    const s32 my = SignExt(rd16(wb + 12), 13);
    const int w  = (int)(rd16(wb + 14) & 0x3FFu) + 1;
    const int h  = (int)(rd16(wb + 16) & 0x3FFu) + 1;
    const u32 paramBase = 0x20000u + (u32)rd16(wb + 18) * 2u;
    const u16 overTile  = rd16(wb + 20);

    const int dxStart = gx + (eye == 0 ? -gp : gp);
    const int mapWpx  = scx * 512;
    const int mapHpx  = scy * 512;
    const int xMin = std::max(0, dxStart);
    const int xMax = std::min(kScreenW, dxStart + w);
    const int yMin = std::max(0, (int)gy);
    const int yMax = std::min(kScreenH, (int)gy + h);
    if (xMin >= xMax || yMin >= yMax) return;

    auto SampleBg = [&](int bx, int by, u8& outLum) -> bool {
        u16 cell = 0;
        if (over && (bx < 0 || by < 0 || bx >= mapWpx || by >= mapHpx)) {
            cell = overTile;
            bx &= 7; by &= 7;
        } else {
            bx = ((bx % mapWpx) + mapWpx) % mapWpx;
            by = ((by % mapHpx) + mapHpx) % mapHpx;
            const int subX = bx >> 9;
            const int subY = by >> 9;
            const int mapIdx = (bgBase + subY * scx + subX) & 0x0F;
            if (mapIdx >= 14) return false;
            const int tx = (bx >> 3) & 63;
            const int ty = (by >> 3) & 63;
            const u32 ma = 0x20000u + (u32)mapIdx * 0x2000u + (u32)(ty * 64 + tx) * 2u;
            cell = rd16(ma);
        }
        const int tile = cell & 0x7FF;
        const bool vf = (cell & 0x1000u) != 0u;
        const bool hf = (cell & 0x2000u) != 0u;
        const int px = hf ? (7 - (bx & 7)) : (bx & 7);
        const int py = vf ? (7 - (by & 7)) : (by & 7);
        const u16 row = rd16(VipCharAddr(tile) + (u32)py * 2u);
        const int ci = (row >> (px * 2)) & 3;
        if (!ci) return false;
        const u16 gplt = vipReg[0x30 + ((cell >> 14) & 3)];
        outLum = (u8)((gplt >> (ci * 2)) & 3u);
        return true;
    };

    for (int sy = yMin; sy < yMax; ++sy) {
        const int wy = sy - (int)gy;
        u8* const drow = &dst[sy * kScreenW];
        if (bgm == 2) {
            // Affine 模式：每行 8 个 16-bit 参数 (mx, mp, my, dx, dy)
            const u32 pa = (paramBase + (u32)wy * 16u) & 0x3FFFEu;
            s32 ax = (s16)rd16(pa + 0) << 6;
            const s32 ap = (s16)rd16(pa + 2);
            s32 ay = (s16)rd16(pa + 4) << 6;
            const s32 adx = (s16)rd16(pa + 6);
            const s32 ady = (s16)rd16(pa + 8);
            ax += (eye == 0 ? -ap : ap) << 6;
            ax += adx * (xMin - dxStart);
            ay += ady * (xMin - dxStart);
            for (int sx = xMin; sx < xMax; ++sx) {
                u8 lum = 0;
                if (SampleBg(ax >> 9, ay >> 9, lum)) drow[sx] = lum;
                ax += adx;
                ay += ady;
            }
        } else {
            // Normal BG (0) 或 H-Bias (1)
            s32 hOff = 0;
            if (bgm == 1) {
                const u32 pa = (paramBase + (u32)wy * 4u + (u32)eye * 2u) & 0x3FFFEu;
                hOff = (s16)rd16(pa);
            }
            const int by = (int)my + wy;
            const int bxBase = (int)mx + (eye == 0 ? -(int)mp : (int)mp) + (int)hOff;
            for (int sx = xMin; sx < xMax; ++sx) {
                u8 lum = 0;
                if (SampleBg(bxBase + (sx - dxStart), by, lum)) drow[sx] = lum;
            }
        }
    }
}

void VB::CompositeEyes()
{
    // 根据 BRTA / BRTB / BRTC 算 4 级亮度（0..255）
    const int brta = (int)(vipReg[0x12] & 0xFFu);
    const int brtb = (int)(vipReg[0x13] & 0xFFu);
    const int brtc = (int)(vipReg[0x14] & 0xFFu);
    int lvl[4] = {
        0,
        std::min(255, std::max(64, brta * 2)),
        std::min(255, std::max(148, (brta + brtb) * 2)),
        std::min(255, std::max(245, (brta + brtb + brtc) * 2)),
    };

    if (palMode == PAL_ANAGLYPH) {
        // 红青 3D 立体：左目→红通道，右目→青通道(G+B)
        for (int i = 0; i < kScreenW * kScreenH; ++i) {
            const int l = lvl[eyeL[i] & 3];
            const int r = lvl[eyeR[i] & 3];
            fb[i] = Rgb888To565(l, r, r);
        }
    } else if (palMode == PAL_GRAYSCALE) {
        // 护眼灰度：左右目均值
        for (int i = 0; i < kScreenW * kScreenH; ++i) {
            const int v = (lvl[eyeL[i] & 3] + lvl[eyeR[i] & 3]) >> 1;
            fb[i] = Rgb888To565(v, v, v);
        }
    } else {
        // 经典 Virtual Boy 猩红高亮配色（左目为主，右目补充极轻暖色差以呈现立体感）
        for (int i = 0; i < kScreenW * kScreenH; ++i) {
            const int l = lvl[eyeL[i] & 3];
            const int r = lvl[eyeR[i] & 3];
            const int red = std::max(l, r);
            const int grn = (l != r) ? (red >> 3) : (red >> 4);
            fb[i] = Rgb888To565(red, grn, 0);
        }
    }
}

void VB::RenderVip()
{
    const u8 bkCol = (u8)(vipReg[0x38] & 3u); // BKCOL ($70)
    std::memset(eyeL, bkCol, sizeof(eyeL));
    std::memset(eyeR, bkCol, sizeof(eyeR));

    // 从 World 31 向 World 0 找到 END 标记（bit6），再按底→顶顺序绘制
    int firstWorld = 0;
    for (int w = 31; w >= 0; --w) {
        const u32 wb = 0x3D800u + (u32)w * 32u;
        const u16 hdr = (u16)(vipRam[wb] | (vipRam[wb + 1u] << 8));
        if (hdr & 0x0040u) { firstWorld = w + 1; break; }
    }
    for (int w = firstWorld; w <= 31; ++w) {
        RenderWorld(w, 0);
        RenderWorld(w, 1);
    }

    // 也支持自制程序直接向 Left/Right 帧缓冲 ($00000..$05FFF / $10000..$15FFF) 写点阵时叠加显示
    const bool xpDisabled = (vipReg[0x21] & 0x0002u) == 0u;
    const bool directFbL  = ((vipReg[0x11] & 0x0002u) != 0u) && (firstWorld == 32 || xpDisabled);
    if (directFbL) {
        // 检查 FB0 与 FB1 哪一页有非零内容（默认 FB0）
        u32 fbPageOff = 0u;
        bool fb0Nz = false;
        for (u32 i = 0; i < 0x6000u; i += 64u) if (vipRam[i]) { fb0Nz = true; break; }
        if (!fb0Nz) {
            for (u32 i = 0x8000u; i < 0xE000u; i += 64u) if (vipRam[i]) { fbPageOff = 0x8000u; break; }
        }
        for (int x = 0; x < kScreenW; ++x) {
            const u32 colOff = fbPageOff + (u32)x * 64u;
            for (int y = 0; y < kScreenH; ++y) {
                const u8 bL = vipRam[colOff + (u32)(y >> 2)];
                const u8 bR = vipRam[0x10000u + colOff + (u32)(y >> 2)];
                eyeL[y * kScreenW + x] = (u8)((bL >> ((y & 3) * 2)) & 3u);
                eyeR[y * kScreenW + x] = (u8)((bR >> ((y & 3) * 2)) & 3u);
            }
        }
    }

    CompositeEyes();
}

// ============================================================================
// 4. VSU 6 通道立体声音频合成（44.1 kHz）
// ============================================================================
void VB::AudioStep(int cpuCycles)
{
    // 20 MHz 主频 → 44100 Hz（每样本 ≈ 453.51 周期）
    constexpr double kCyclesPerSample = 20000000.0 / (double)kSndRate;
    vsu.sampleAcc += (double)cpuCycles;
    while (vsu.sampleAcc >= kCyclesPerSample) {
        vsu.sampleAcc -= kCyclesPerSample;
        int outL = 0, outR = 0;
        for (int i = 0; i < 6; ++i) {
            VsuCh& c = vsu.ch[i];
            if (!(c.intl & 0x80u)) continue;
            const int per = std::max(1, (2048 - (int)(c.freq & 0x7FFu)) >> 2);
            c.cnt -= 12;
            while (c.cnt <= 0) {
                c.cnt += per;
                if (i < 5) {
                    c.phase = (c.phase + 1) & 31;
                } else {
                    const u16 bit = (u16)((c.lfsr ^ (c.lfsr >> 1)) & 1u);
                    c.lfsr = (u16)((c.lfsr >> 1) | (bit << 14));
                }
            }
            int sample = 0;
            if (i < 5) {
                const int wIdx = (c.ramIdx < 5) ? (int)c.ramIdx : 0;
                sample = (int)vsu.waveRam[wIdx][c.phase] - 32; // -32..+31
            } else {
                sample = (c.lfsr & 1u) ? 24 : -24;
            }
            const int env = (int)(c.envVol ? c.envVol : (c.ev0 >> 4));
            const int vL  = (int)(c.lrv >> 4);
            const int vR  = (int)(c.lrv & 0x0Fu);
            outL += sample * env * vL;
            outR += sample * env * vR;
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
// 5. NEC V810 32-bit RISC CPU 核心（Format I–VII + FPU-S）
// ============================================================================
bool VB::EvalCond(int cond) const
{
    const u32 psw = cpu.sreg[5];
    const bool Z  = (psw & kPswZ) != 0u;
    const bool S  = (psw & kPswS) != 0u;
    const bool OV = (psw & kPswOV) != 0u;
    const bool CY = (psw & kPswCY) != 0u;
    switch (cond & 15) {
        case 0x0: return OV;               // BV
        case 0x1: return CY;               // BL / BC
        case 0x2: return Z;                // BE / BZ
        case 0x3: return CY || Z;          // BNH
        case 0x4: return S;                // BN
        case 0x5: return true;             // BR
        case 0x6: return S != OV;          // BLT
        case 0x7: return Z || (S != OV);   // BLE
        case 0x8: return !OV;              // BNV
        case 0x9: return !CY;              // BNL / BNC
        case 0xA: return !Z;               // BNE / BNZ
        case 0xB: return !CY && !Z;        // BH
        case 0xC: return !S;               // BP
        case 0xD: return false;            // NOP
        case 0xE: return S == OV;          // BGE
        default:  return !Z && (S == OV);  // BGT
    }
}

u32 VB::AddFlags(u32 a, u32 b)
{
    const u64 full = (u64)a + (u64)b;
    const u32 res  = (u32)full;
    u32 psw = cpu.sreg[5] & ~(kPswZ | kPswS | kPswOV | kPswCY);
    if (res == 0u) psw |= kPswZ;
    if (res & 0x80000000u) psw |= kPswS;
    if ((~(a ^ b) & (a ^ res) & 0x80000000u) != 0u) psw |= kPswOV;
    if (full > 0xFFFFFFFFull) psw |= kPswCY;
    cpu.sreg[5] = psw;
    return res;
}

u32 VB::SubFlags(u32 a, u32 b)
{
    const u32 res = a - b;
    u32 psw = cpu.sreg[5] & ~(kPswZ | kPswS | kPswOV | kPswCY);
    if (res == 0u) psw |= kPswZ;
    if (res & 0x80000000u) psw |= kPswS;
    if (((a ^ b) & (a ^ res) & 0x80000000u) != 0u) psw |= kPswOV;
    if (a < b) psw |= kPswCY;
    cpu.sreg[5] = psw;
    return res;
}

void VB::SetLogicFlags(u32 v)
{
    u32 psw = cpu.sreg[5] & ~(kPswZ | kPswS | kPswOV);
    if (v == 0u) psw |= kPswZ;
    if (v & 0x80000000u) psw |= kPswS;
    cpu.sreg[5] = psw;
}

void VB::RaiseException(u32 vectorAddr, u32 code)
{
    cpu.halted = false;
    cpu.sreg[0] = cpu.pc;          // EIPC
    cpu.sreg[1] = cpu.sreg[5];     // EIPSW
    cpu.sreg[4] = (cpu.sreg[4] & 0xFFFF0000u) | (code & 0xFFFFu);
    cpu.sreg[5] |= kPswEP | kPswID;
    cpu.pc = vectorAddr;
}

void VB::ExecFpuExt(u16 hw1, u16 hw2)
{
    const int r1 = hw1 & 31;
    const int r2 = (hw1 >> 5) & 31;
    const int sub = (hw2 >> 10) & 0x3F;
    const float a = U32ToF32(cpu.r[r2]);
    const float b = U32ToF32(cpu.r[r1]);
    switch (sub) {
        case 0x00: { // CMPF.S
            u32 psw = cpu.sreg[5] & ~(kPswZ | kPswS | kPswOV | kPswCY);
            if (a == b) psw |= kPswZ;
            if (a < b)  psw |= kPswS | kPswCY;
            cpu.sreg[5] = psw;
            break;
        }
        case 0x02: { // CVT.WS (int -> float)
            const float f = (float)(s32)cpu.r[r1];
            if (r2) cpu.r[r2] = F32ToU32(f);
            SetLogicFlags(F32ToU32(f));
            break;
        }
        case 0x03: { // CVT.SW (float -> int round)
            const s32 iv = (s32)std::lrintf(b);
            if (r2) cpu.r[r2] = (u32)iv;
            SetLogicFlags((u32)iv);
            break;
        }
        case 0x04: { const u32 u = F32ToU32(a + b); if (r2) cpu.r[r2] = u; SetLogicFlags(u); break; } // ADDF.S
        case 0x05: { const u32 u = F32ToU32(a - b); if (r2) cpu.r[r2] = u; SetLogicFlags(u); break; } // SUBF.S
        case 0x06: { const u32 u = F32ToU32(a * b); if (r2) cpu.r[r2] = u; SetLogicFlags(u); break; } // MULF.S
        case 0x07: { const u32 u = F32ToU32(b != 0.0f ? (a / b) : 0.0f); if (r2) cpu.r[r2] = u; SetLogicFlags(u); break; } // DIVF.S
        case 0x08: { // XB (swap low 2 bytes)
            const u32 v = cpu.r[r2];
            if (r2) cpu.r[r2] = (v & 0xFFFF0000u) | ((v & 0xFFu) << 8) | ((v >> 8) & 0xFFu);
            break;
        }
        case 0x09: { // XH (swap halfwords)
            const u32 v = cpu.r[r2];
            if (r2) cpu.r[r2] = (v >> 16) | (v << 16);
            break;
        }
        case 0x0A: { // REV (bit reverse)
            u32 v = cpu.r[r1], out = 0;
            for (int i = 0; i < 32; ++i) out = (out << 1) | ((v >> i) & 1u);
            if (r2) cpu.r[r2] = out;
            break;
        }
        case 0x0B: { // TRNC.SW
            const s32 iv = (s32)b;
            if (r2) cpu.r[r2] = (u32)iv;
            SetLogicFlags((u32)iv);
            break;
        }
        case 0x0C: { // MPYHW
            const s32 res = (s32)(s16)cpu.r[r1] * (s32)(s16)cpu.r[r2];
            if (r2) cpu.r[r2] = (u32)res;
            break;
        }
        default: break;
    }
}

int VB::StepCpu()
{
    if (cpu.halted) return 8;
    cpu.r[0] = 0u;
    const u32 curPc = cpu.pc;
    const u16 hw1 = Rd16(curPc);
    const int op  = (hw1 >> 10) & 0x3F;
    const int r1  = hw1 & 31;
    const int r2  = (hw1 >> 5) & 31;

    // Format III: Bcond disp9 (op = 0x20..0x27, top 3 bits = 100)
    if ((op & 0x38) == 0x20) {
        const int cond = (hw1 >> 9) & 15;
        const s32 disp = SignExt((u32)(hw1 & 0x1FFu), 9) & ~1;
        cpu.pc = EvalCond(cond) ? (curPc + (u32)disp) : (curPc + 2u);
        return 3;
    }

    switch (op) {
        // ---- Format I (16-bit reg-reg) ----
        case 0x00: if (r2) cpu.r[r2] = cpu.r[r1]; cpu.pc = curPc + 2u; return 1;                      // MOV r1, r2
        case 0x01: { const u32 v = AddFlags(cpu.r[r2], cpu.r[r1]); if (r2) cpu.r[r2] = v; cpu.pc = curPc + 2u; return 1; } // ADD
        case 0x02: { const u32 v = SubFlags(cpu.r[r2], cpu.r[r1]); if (r2) cpu.r[r2] = v; cpu.pc = curPc + 2u; return 1; } // SUB
        case 0x03: (void)SubFlags(cpu.r[r2], cpu.r[r1]); cpu.pc = curPc + 2u; return 1;               // CMP
        case 0x04: { // SHL
            const u32 sh = cpu.r[r1] & 31u;
            const u32 v  = cpu.r[r2] << sh;
            u32 psw = cpu.sreg[5] & ~(kPswZ | kPswS | kPswOV | kPswCY);
            if (sh && ((cpu.r[r2] >> (32u - sh)) & 1u)) psw |= kPswCY;
            if (v == 0u) psw |= kPswZ;
            if (v & 0x80000000u) psw |= kPswS;
            cpu.sreg[5] = psw;
            if (r2) cpu.r[r2] = v;
            cpu.pc = curPc + 2u;
            return 1;
        }
        case 0x05: { // SHR
            const u32 sh = cpu.r[r1] & 31u;
            const u32 v  = cpu.r[r2] >> sh;
            u32 psw = cpu.sreg[5] & ~(kPswZ | kPswS | kPswOV | kPswCY);
            if (sh && ((cpu.r[r2] >> (sh - 1u)) & 1u)) psw |= kPswCY;
            if (v == 0u) psw |= kPswZ;
            if (v & 0x80000000u) psw |= kPswS;
            cpu.sreg[5] = psw;
            if (r2) cpu.r[r2] = v;
            cpu.pc = curPc + 2u;
            return 1;
        }
        case 0x06: cpu.pc = cpu.r[r1] & ~1u; return 3;                                                // JMP [r1]
        case 0x07: { // SAR
            const u32 sh = cpu.r[r1] & 31u;
            const u32 v  = (u32)((s32)cpu.r[r2] >> sh);
            u32 psw = cpu.sreg[5] & ~(kPswZ | kPswS | kPswOV | kPswCY);
            if (sh && ((cpu.r[r2] >> (sh - 1u)) & 1u)) psw |= kPswCY;
            if (v == 0u) psw |= kPswZ;
            if (v & 0x80000000u) psw |= kPswS;
            cpu.sreg[5] = psw;
            if (r2) cpu.r[r2] = v;
            cpu.pc = curPc + 2u;
            return 1;
        }
        case 0x08: { // MUL (signed 32×32 -> r30:r2)
            const s64 res = (s64)(s32)cpu.r[r2] * (s64)(s32)cpu.r[r1];
            cpu.r[30] = (u32)((u64)res >> 32);
            if (r2) cpu.r[r2] = (u32)res;
            SetLogicFlags((u32)res);
            cpu.pc = curPc + 2u;
            return 13;
        }
        case 0x09: { // DIV (signed 32/32 -> q=r2, rem=r30)
            const s32 den = (s32)cpu.r[r1];
            if (den != 0) {
                const s32 num = (s32)cpu.r[r2];
                if (num == (s32)0x80000000u && den == -1) {
                    if (r2) cpu.r[r2] = 0x80000000u;
                    cpu.r[30] = 0u;
                } else {
                    if (r2) cpu.r[r2] = (u32)(num / den);
                    cpu.r[30] = (u32)(num % den);
                }
                SetLogicFlags(cpu.r[r2]);
            }
            cpu.pc = curPc + 2u;
            return 38;
        }
        case 0x0A: { // MULU
            const u64 res = (u64)cpu.r[r2] * (u64)cpu.r[r1];
            cpu.r[30] = (u32)(res >> 32);
            if (r2) cpu.r[r2] = (u32)res;
            SetLogicFlags((u32)res);
            cpu.pc = curPc + 2u;
            return 13;
        }
        case 0x0B: { // DIVU
            const u32 den = cpu.r[r1];
            if (den != 0u) {
                const u32 num = cpu.r[r2];
                if (r2) cpu.r[r2] = num / den;
                cpu.r[30] = num % den;
                SetLogicFlags(cpu.r[r2]);
            }
            cpu.pc = curPc + 2u;
            return 36;
        }
        case 0x0C: { const u32 v = cpu.r[r2] | cpu.r[r1]; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 2u; return 1; }
        case 0x0D: { const u32 v = cpu.r[r2] & cpu.r[r1]; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 2u; return 1; }
        case 0x0E: { const u32 v = cpu.r[r2] ^ cpu.r[r1]; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 2u; return 1; }
        case 0x0F: { const u32 v = ~cpu.r[r1];            if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 2u; return 1; }

        // ---- Format II (16-bit imm5) ----
        case 0x10: if (r2) cpu.r[r2] = (u32)SignExt((u32)r1, 5); cpu.pc = curPc + 2u; return 1;       // MOV imm5, r2
        case 0x11: { const u32 v = AddFlags(cpu.r[r2], (u32)SignExt((u32)r1, 5)); if (r2) cpu.r[r2] = v; cpu.pc = curPc + 2u; return 1; }
        case 0x12: if (r2) cpu.r[r2] = EvalCond(r1 & 15) ? 1u : 0u; cpu.pc = curPc + 2u; return 1;    // SETF
        case 0x13: (void)SubFlags(cpu.r[r2], (u32)SignExt((u32)r1, 5)); cpu.pc = curPc + 2u; return 1;// CMP imm5
        case 0x14: { const u32 sh = (u32)r1; const u32 v = cpu.r[r2] << sh; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 2u; return 1; }
        case 0x15: { const u32 sh = (u32)r1; const u32 v = cpu.r[r2] >> sh; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 2u; return 1; }
        case 0x16: cpu.sreg[5] &= ~kPswID; cpu.pc = curPc + 2u; return 1;                             // CLI
        case 0x17: { const u32 sh = (u32)r1; const u32 v = (u32)((s32)cpu.r[r2] >> sh); if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 2u; return 1; }
        case 0x18: cpu.pc = curPc + 2u; RaiseException(0xFFFFFFA0u, 0xFFA0u | (u32)r1); return 10;    // TRAP
        case 0x19: { // RETI
            if (cpu.sreg[5] & kPswNP) { cpu.pc = cpu.sreg[2]; cpu.sreg[5] = cpu.sreg[3]; }
            else                      { cpu.pc = cpu.sreg[0]; cpu.sreg[5] = cpu.sreg[1]; }
            return 10;
        }
        case 0x1A: cpu.halted = true; cpu.pc = curPc + 2u; return 4;                                  // HALT
        case 0x1C: cpu.sreg[r1] = cpu.r[r2]; cpu.pc = curPc + 2u; return 8;                           // LDSR r2, regID
        case 0x1D: if (r2) cpu.r[r2] = cpu.sreg[r1]; cpu.pc = curPc + 2u; return 8;                   // STSR regID, r2
        case 0x1E: cpu.sreg[5] |= kPswID; cpu.pc = curPc + 2u; return 1;                              // SEI
        case 0x1F: { // NEC V810 位串指令组 (SCH0/1BSU/D, MOVBSU, OR/AND/XOR/NOT/ORN/ANDN/XORN BSU)
            const int sub = r1 & 0x1F;
            u32 srcBit = cpu.r[26] & 31u;
            u32 dstBit = cpu.r[27] & 31u;
            u32 len    = cpu.r[28];
            u32 dstA   = cpu.r[29] & ~3u;
            u32 srcA   = cpu.r[30] & ~3u;
            const bool isSearch = (sub <= 3);
            const int  dir      = (sub == 1 || sub == 3) ? -1 : 1; // BSD=-1, BSU=+1
            if (isSearch) {
                const u32 target = (sub >= 2) ? 1u : 0u;
                bool found = false;
                while (len > 0u) {
                    const u32 w = Rd32(srcA);
                    const u32 b = (w >> srcBit) & 1u;
                    if (b == target) { found = true; break; }
                    if (dir > 0) {
                        if (++srcBit >= 32u) { srcBit = 0u; srcA += 4u; }
                    } else {
                        if (srcBit == 0u) { srcBit = 31u; srcA -= 4u; } else srcBit--;
                    }
                    len--;
                }
                if (found) cpu.sreg[5] &= ~kPswZ; else cpu.sreg[5] |= kPswZ;
            } else {
                // 高速路径：MOVBSU 字对齐整块拷贝
                if (sub == 0x08 && srcBit == 0u && dstBit == 0u) {
                    while (len >= 32u) {
                        Wr32(dstA, Rd32(srcA));
                        srcA += 4u; dstA += 4u; len -= 32u;
                    }
                }
                while (len > 0u) {
                    const u32 sb = (Rd32(srcA) >> srcBit) & 1u;
                    u32 dw = Rd32(dstA);
                    const u32 db = (dw >> dstBit) & 1u;
                    u32 nb = sb;
                    switch (sub) {
                        case 0x08: nb = sb; break;           // MOVBSU
                        case 0x09: nb = db | sb; break;      // ORBSU
                        case 0x0A: nb = db & sb; break;      // ANDBSU
                        case 0x0B: nb = db ^ sb; break;      // XORBSU
                        case 0x0C: nb = sb ^ 1u; break;      // NOTBSU
                        case 0x0D: nb = db | (sb ^ 1u); break; // ORNBSU
                        case 0x0E: nb = db & (sb ^ 1u); break; // ANDNBSU
                        case 0x0F: nb = db ^ (sb ^ 1u); break; // XORNBSU
                        default: break;
                    }
                    dw = (dw & ~(1u << dstBit)) | (nb << dstBit);
                    Wr32(dstA, dw);
                    if (++srcBit >= 32u) { srcBit = 0u; srcA += 4u; }
                    if (++dstBit >= 32u) { dstBit = 0u; dstA += 4u; }
                    len--;
                }
            }
            cpu.r[26] = srcBit;
            cpu.r[27] = dstBit;
            cpu.r[28] = len;
            cpu.r[29] = dstA;
            cpu.r[30] = srcA;
            cpu.pc = curPc + 2u;
            return 16;
        }

        // ---- Format IV (32-bit JR / JAL disp26) ----
        case 0x2A: { // JR disp26
            const u16 hw2 = Rd16(curPc + 2u);
            const s32 disp = SignExt(((u32)(hw1 & 0x3FFu) << 16) | hw2, 26) & ~1;
            cpu.pc = curPc + (u32)disp;
            return 3;
        }
        case 0x2B: { // JAL disp26
            const u16 hw2 = Rd16(curPc + 2u);
            const s32 disp = SignExt(((u32)(hw1 & 0x3FFu) << 16) | hw2, 26) & ~1;
            cpu.r[31] = curPc + 4u;
            cpu.pc = curPc + (u32)disp;
            return 3;
        }

        // ---- Format V (32-bit imm16 ALU) ----
        case 0x28: { const u16 imm = Rd16(curPc + 2u); if (r2) cpu.r[r2] = cpu.r[r1] + (u32)(s32)(s16)imm; cpu.pc = curPc + 4u; return 1; } // MOVEA
        case 0x29: { const u16 imm = Rd16(curPc + 2u); const u32 v = AddFlags(cpu.r[r1], (u32)(s32)(s16)imm); if (r2) cpu.r[r2] = v; cpu.pc = curPc + 4u; return 1; } // ADDI
        case 0x2C: { const u16 imm = Rd16(curPc + 2u); const u32 v = cpu.r[r1] | (u32)imm; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 4u; return 1; } // ORI
        case 0x2D: { const u16 imm = Rd16(curPc + 2u); const u32 v = cpu.r[r1] & (u32)imm; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 4u; return 1; } // ANDI
        case 0x2E: { const u16 imm = Rd16(curPc + 2u); const u32 v = cpu.r[r1] ^ (u32)imm; if (r2) cpu.r[r2] = v; SetLogicFlags(v); cpu.pc = curPc + 4u; return 1; } // XORI
        case 0x2F: { const u16 imm = Rd16(curPc + 2u); if (r2) cpu.r[r2] = cpu.r[r1] + ((u32)imm << 16); cpu.pc = curPc + 4u; return 1; } // MOVHI

        // ---- Format VI (32-bit Load/Store & I/O) ----
        case 0x30: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); if (r2) cpu.r[r2] = (u32)(s32)(s8)Rd8(a);  cpu.pc = curPc + 4u; return 3; } // LD.B
        case 0x31: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); if (r2) cpu.r[r2] = (u32)(s32)(s16)Rd16(a); cpu.pc = curPc + 4u; return 3; } // LD.H
        case 0x33: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); if (r2) cpu.r[r2] = Rd32(a); cpu.pc = curPc + 4u; return 4; } // LD.W
        case 0x34: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); Wr8(a, (u8)cpu.r[r2]);  cpu.pc = curPc + 4u; return 2; } // ST.B
        case 0x35: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); Wr16(a, (u16)cpu.r[r2]); cpu.pc = curPc + 4u; return 2; } // ST.H
        case 0x37: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); Wr32(a, cpu.r[r2]);      cpu.pc = curPc + 4u; return 3; } // ST.W
        case 0x38: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); if (r2) cpu.r[r2] = (u32)Rd8(a);  cpu.pc = curPc + 4u; return 3; } // IN.B
        case 0x39: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); if (r2) cpu.r[r2] = (u32)Rd16(a); cpu.pc = curPc + 4u; return 3; } // IN.H
        case 0x3A: { // CAXI
            const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u);
            const u32 mem = Rd32(a);
            const u32 diff = SubFlags(cpu.r[r2], mem);
            if (diff == 0u) Wr32(a, cpu.r[30]);
            else            Wr32(a, mem);
            if (r2) cpu.r[r2] = mem;
            cpu.pc = curPc + 4u;
            return 26;
        }
        case 0x3B: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); if (r2) cpu.r[r2] = Rd32(a); cpu.pc = curPc + 4u; return 4; } // IN.W
        case 0x3C: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); Wr8(a, (u8)cpu.r[r2]);  cpu.pc = curPc + 4u; return 2; } // OUT.B
        case 0x3D: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); Wr16(a, (u16)cpu.r[r2]); cpu.pc = curPc + 4u; return 2; } // OUT.H
        case 0x3F: { const u32 a = cpu.r[r1] + (u32)(s32)(s16)Rd16(curPc + 2u); Wr32(a, cpu.r[r2]);      cpu.pc = curPc + 4u; return 3; } // OUT.W

        // ---- Format VII (32-bit FPU / 扩展运算) ----
        case 0x3E: {
            const u16 hw2 = Rd16(curPc + 2u);
            ExecFpuExt(hw1, hw2);
            cpu.pc = curPc + 4u;
            return 6;
        }

        default:
            cpu.pc = curPc + 2u;
            return 2;
    }
}

void VB::StepTimer(int cyc)
{
    if (!(hwReg[8] & 0x01u)) return; // TEnable
    const u32 div = (hwReg[8] & 0x10u) ? 400u : 2000u; // 20 us / 100 us @ 20 MHz
    timerPrescale += (u32)cyc;
    while (timerPrescale >= div) {
        timerPrescale -= div;
        if (timerCounter == 0u) {
            timerCounter = timerReload;
            hwReg[8] |= 0x02u;       // ZStat
            if (hwReg[8] & 0x08u) timIrqPending = true;
        } else {
            timerCounter--;
        }
    }
}

void VB::CheckInterrupts()
{
    if (cpu.sreg[5] & (kPswID | kPswEP | kPswNP)) return;
    const int maskLvl = (int)((cpu.sreg[5] >> 16) & 15u);
    auto TakeIrq = [&](u32 vec, u32 code, u32 newLvl) {
        cpu.halted = false;
        cpu.sreg[0] = cpu.pc;
        cpu.sreg[1] = cpu.sreg[5];
        cpu.sreg[4] = (cpu.sreg[4] & 0xFFFF0000u) | (code & 0xFFFFu);
        cpu.sreg[5] = (cpu.sreg[5] & ~0x000F0000u) | ((newLvl & 15u) << 16) | kPswID;
        cpu.pc = vec;
    };
    if (vipIrqPending && maskLvl <= 4) {
        vipIrqPending = false;
        TakeIrq(0xFFFFFE40u, 0xFE40u, 5u); // VIP IRQ (Level 4)
        return;
    }
    if (timIrqPending && maskLvl <= 1) {
        timIrqPending = false;
        TakeIrq(0xFFFFFE10u, 0xFE10u, 2u); // Timer IRQ (Level 1)
        return;
    }
}

// ============================================================================
// 6. 主帧循环（50 Hz 刷新：每帧 ~400,000 V810 周期，分片推进定时与音频）
// ============================================================================
void VB::RunFrame()
{
    if (rom.empty()) return;

    constexpr int kFrameCycles = 400000;
    constexpr int kSliceCycles = 4000;
    int total = 0;
    while (total < kFrameCycles) {
        int slice = 0;
        while (slice < kSliceCycles) {
            CheckInterrupts();
            const int c = StepCpu();
            slice += c;
            cpu.cycles += (u64)c;
        }
        StepTimer(slice);
        AudioStep(slice);
        total += slice;
    }

    // 帧尾 VIP XPEND + FRAMESTART 中断置位并光栅化双目帧缓冲
    vipReg[0] |= 0x4010u; // INTPND: XPEND (bit14) | FRAMESTART (bit4)
    if (vipReg[0] & vipReg[1]) vipIrqPending = true;
    RenderVip();
    frameCount++;
}

// ============================================================================
// 7. 确定性即时存档与 64 KB SRAM 电池存档
// ============================================================================
bool VB::SerializeState(std::vector<u8>& buf, bool saving)
{
    if (saving) {
        buf.clear();
        PutPod(buf, kVbStateMagic);
        PutPod(buf, kVbStateVer);
        const u32 romSz = (u32)rom.size();
        PutPod(buf, romSz);
        PutPod(buf, cpu);
        buf.insert(buf.end(), vipRam, vipRam + sizeof(vipRam));
        const auto* vr = reinterpret_cast<const u8*>(vipReg);
        buf.insert(buf.end(), vr, vr + sizeof(vipReg));
        buf.insert(buf.end(), eyeL, eyeL + sizeof(eyeL));
        buf.insert(buf.end(), eyeR, eyeR + sizeof(eyeR));
        PutPod(buf, palMode);
        PutPod(buf, vsu);
        buf.insert(buf.end(), wram, wram + sizeof(wram));
        buf.insert(buf.end(), sram, sram + sizeof(sram));
        buf.insert(buf.end(), hwReg, hwReg + sizeof(hwReg));
        PutPod(buf, timerReload);
        PutPod(buf, timerCounter);
        PutPod(buf, timerPrescale);
        PutPod(buf, padButtons);
        PutPod(buf, frameCount);
        PutPod(buf, vipIrqPending);
        PutPod(buf, timIrqPending);
        const auto* fbBytes = reinterpret_cast<const u8*>(fb);
        buf.insert(buf.end(), fbBytes, fbBytes + sizeof(fb));
        return true;
    }

    size_t off = 0;
    u32 magic = 0, ver = 0, romSz = 0;
    if (!GetPod(buf, off, magic) || magic != kVbStateMagic) return false;
    if (!GetPod(buf, off, ver) || ver != kVbStateVer) return false;
    if (!GetPod(buf, off, romSz) || romSz != (u32)rom.size()) return false;

    const size_t expected =
        off + sizeof(cpu) + sizeof(vipRam) + sizeof(vipReg) + sizeof(eyeL) + sizeof(eyeR) +
        sizeof(palMode) + sizeof(vsu) + sizeof(wram) + sizeof(sram) + sizeof(hwReg) +
        sizeof(timerReload) + sizeof(timerCounter) + sizeof(timerPrescale) +
        sizeof(padButtons) + sizeof(frameCount) + sizeof(vipIrqPending) + sizeof(timIrqPending) +
        sizeof(fb);
    if (buf.size() != expected) return false;

    GetPod(buf, off, cpu);
    std::memcpy(vipRam, buf.data() + off, sizeof(vipRam)); off += sizeof(vipRam);
    std::memcpy(vipReg, buf.data() + off, sizeof(vipReg)); off += sizeof(vipReg);
    std::memcpy(eyeL, buf.data() + off, sizeof(eyeL));     off += sizeof(eyeL);
    std::memcpy(eyeR, buf.data() + off, sizeof(eyeR));     off += sizeof(eyeR);
    GetPod(buf, off, palMode);
    GetPod(buf, off, vsu);
    std::memcpy(wram, buf.data() + off, sizeof(wram));     off += sizeof(wram);
    std::memcpy(sram, buf.data() + off, sizeof(sram));     off += sizeof(sram);
    std::memcpy(hwReg, buf.data() + off, sizeof(hwReg));   off += sizeof(hwReg);
    GetPod(buf, off, timerReload);
    GetPod(buf, off, timerCounter);
    GetPod(buf, off, timerPrescale);
    GetPod(buf, off, padButtons);
    GetPod(buf, off, frameCount);
    GetPod(buf, off, vipIrqPending);
    GetPod(buf, off, timIrqPending);
    std::memcpy(fb, buf.data() + off, sizeof(fb));         off += sizeof(fb);
    return off == buf.size();
}

bool VB::ExportBattery(std::vector<u8>& out) const
{
    out.clear();
    if (!romMeta.sramDirty) return false;
    out.assign(sram, sram + sizeof(sram));
    return true;
}

bool VB::ImportBattery(const std::vector<u8>& in)
{
    if (in.empty()) return false;
    const size_t n = std::min<size_t>(in.size(), sizeof(sram));
    std::memcpy(sram, in.data(), n);
    romMeta.sramDirty = false;
    return true;
}
