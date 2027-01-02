// n64.cpp —— ★ 第 159 轮：N64 CPU 骨架（MIPS III 解释器）
//
//   地址口径：N64 的 RDRAM 在 KSEG0/KSEG1（0x80000000/0xA0000000）下是**物理 0x00000000**。
//   这里用高 3 位判断：0x8/0xA 开头都映射到同一块 RDRAM，其余地址当作"未实现"。
//   延迟槽按规范执行（分支指令之后那一条一定会先执行），这一点写错的话所有分支都会偏一条。
#include "n64.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

constexpr uint32_t kScreenW = 320;
constexpr uint32_t kScreenH = 240;

inline uint32_t SegOff(uint32_t a) { return a & 0x1FFFFFFFu; }   // KSEG0/KSEG1 → 物理偏移

// R1863: N64 真机扩展外设与 COP1 浮点运行时态（置于本文件静态区，保持 N64Core 成员布局与存档格式零变动）
struct N64ExtHw {
    bool     realRomBoot = false;
    bool     viTouched = false;
    uint32_t cp0[32] = {};
    uint64_t fpr[32] = {};
    uint32_t fcr31 = 0;
    uint32_t viStatus = 0, viOrigin = 0, viWidth = 320, viIntr = 0, viCurrent = 0;
    uint32_t viRegs[16] = {};
    uint32_t piDramAddr = 0, piCartAddr = 0, piStatus = 0;
    uint8_t  spMem[0x2000] = {};
    uint32_t spMemAddr = 0, spDramAddr = 0, spStatus = 0x0001u, spPc = 0;
    uint32_t dpStatus = 0;
    uint32_t siDramAddr = 0, siStatus = 0;
    uint8_t  pifRam[64] = {};
    // Step 3: RDP 深度缓冲 / 裁剪 / 3D 颜色状态（静态扩展，保持 N64Core SaveState 4,194,580 B 零改动）
    uint32_t zBufAddr = 0;
    bool     zCompareEn = false;
    bool     zUpdateEn = false;
    int      scisX0 = 0, scisY0 = 0, scisX1 = 320, scisY1 = 240;
    uint32_t envColor = 0xFFFFFFFFu, fogColor = 0u;

    void Clear() {
        realRomBoot = false;
        viTouched = false;
        memset(cp0, 0, sizeof(cp0));
        memset(fpr, 0, sizeof(fpr));
        fcr31 = 0;
        viStatus = viOrigin = viIntr = viCurrent = 0;
        viWidth = 320;
        memset(viRegs, 0, sizeof(viRegs));
        piDramAddr = piCartAddr = piStatus = 0;
        memset(spMem, 0, sizeof(spMem));
        spMemAddr = spDramAddr = spPc = 0;
        spStatus = 0x0001u;
        dpStatus = 0;
        siDramAddr = siStatus = 0;
        memset(pifRam, 0, sizeof(pifRam));
        zBufAddr = 0; zCompareEn = false; zUpdateEn = false;
        scisX0 = 0; scisY0 = 0; scisX1 = 320; scisY1 = 240;
        envColor = 0xFFFFFFFFu; fogColor = 0u;
        cp0[15] = 0x00000B22u;   // VR4300 PRId
        cp0[16] = 0x7006E463u;   // VR4300 Config
    }

    inline bool FrMode(uint32_t status) const { return (status & 0x04000000u) != 0; }
    inline float GetF32(uint32_t r) const {
        uint32_t bits = (uint32_t)(fpr[r & 31] & 0xFFFFFFFFu);
        float f = 0.0f; memcpy(&f, &bits, 4); return f;
    }
    inline void SetF32(uint32_t r, float f) {
        uint32_t bits = 0; memcpy(&bits, &f, 4);
        fpr[r & 31] = (fpr[r & 31] & 0xFFFFFFFF00000000ull) | (uint64_t)bits;
    }
    inline double GetF64(uint32_t r, uint32_t status) const {
        uint64_t bits = FrMode(status)
            ? fpr[r & 31]
            : ((fpr[r & 30] & 0xFFFFFFFFull) | ((fpr[(r & 30) + 1] & 0xFFFFFFFFull) << 32));
        double d = 0.0; memcpy(&d, &bits, 8); return d;
    }
    inline void SetF64(uint32_t r, double d, uint32_t status) {
        uint64_t bits = 0; memcpy(&bits, &d, 8);
        if (FrMode(status)) {
            fpr[r & 31] = bits;
        } else {
            fpr[r & 30] = bits & 0xFFFFFFFFull;
            fpr[(r & 30) + 1] = bits >> 32;
        }
    }
    inline int32_t GetW(uint32_t r) const { return (int32_t)(uint32_t)(fpr[r & 31] & 0xFFFFFFFFu); }
    inline void SetW(uint32_t r, int32_t w) {
        fpr[r & 31] = (fpr[r & 31] & 0xFFFFFFFF00000000ull) | (uint64_t)(uint32_t)w;
    }
    inline int64_t GetL(uint32_t r, uint32_t status) const {
        uint64_t bits = FrMode(status)
            ? fpr[r & 31]
            : ((fpr[r & 30] & 0xFFFFFFFFull) | ((fpr[(r & 30) + 1] & 0xFFFFFFFFull) << 32));
        return (int64_t)bits;
    }
    inline void SetL(uint32_t r, int64_t v, uint32_t status) {
        uint64_t bits = (uint64_t)v;
        if (FrMode(status)) fpr[r & 31] = bits;
        else { fpr[r & 30] = bits & 0xFFFFFFFFull; fpr[(r & 30) + 1] = bits >> 32; }
    }
    // 最小 Joybus 应答（允许 1P 标准手柄识别与按键读取，防止 libdragon 控制器探测阻塞）
    void ProcessPif(uint16_t pad) {
        if ((pifRam[63] & 0x01u) == 0) return;
        pifRam[63] &= (uint8_t)~0x01u;
        int ch = 0;
        for (int i = 0; i < 63; ) {
            uint8_t tx = pifRam[i];
            if (tx == 0xFE) break;
            if (tx == 0x00 || tx == 0xFD) { ch++; i++; continue; }
            if (tx == 0xFF) { i++; continue; }
            if (i + 1 >= 63) break;
            uint8_t rx = pifRam[i + 1];
            int tLen = tx & 0x3F, rLen = rx & 0x3F;
            if (i + 2 + tLen + rLen > 63) break;
            uint8_t cmd = (tLen > 0) ? pifRam[i + 2] : 0xFF;
            if (ch == 0) {
                if ((cmd == 0x00 || cmd == 0xFF) && rLen >= 3) {
                    pifRam[i + 2 + tLen + 0] = 0x05;   // 标准 N64 手柄
                    pifRam[i + 2 + tLen + 1] = 0x00;
                    pifRam[i + 2 + tLen + 2] = 0x02;   // 无外接包
                } else if (cmd == 0x01 && rLen >= 4) {
                    // 映射通用按键位到 N64 按键字（A/B/Start/方向）
                    uint16_t b = 0;
                    if (pad & 0x0001u) b |= 0x8000u;   // A
                    if (pad & 0x0002u) b |= 0x4000u;   // B
                    if (pad & 0x0008u) b |= 0x1000u;   // Start
                    if (pad & 0x0040u) b |= 0x0800u;   // D-Up
                    if (pad & 0x0080u) b |= 0x0400u;   // D-Down
                    if (pad & 0x0020u) b |= 0x0200u;   // D-Left
                    if (pad & 0x0010u) b |= 0x0100u;   // D-Right
                    pifRam[i + 2 + tLen + 0] = (uint8_t)(b >> 8);
                    pifRam[i + 2 + tLen + 1] = (uint8_t)(b & 0xFF);
                    pifRam[i + 2 + tLen + 2] = 0;
                    pifRam[i + 2 + tLen + 3] = 0;
                } else {
                    pifRam[i + 1] |= 0x80u;
                }
            } else {
                pifRam[i + 1] |= 0x80u;                // 2P-4P 未接入
            }
            ch++;
            i += 2 + tLen + rLen;
        }
    }
};

static N64ExtHw s_hw;

inline uint32_t Be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
inline void PutBe32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);  p[3] = (uint8_t)v;
}

}  // namespace

N64Core::N64Core()
{
    fb_.assign((size_t)kScreenW * kScreenH, 0);
    Reset();
}

void N64Core::Reset()
{
    memset(gpr_, 0, sizeof(gpr_));
    memset(rdram_, 0, sizeof(rdram_));
    hi_ = lo_ = 0;
    pc_ = 0x80000400;
    brTaken_ = false;
    brNullify_ = false;
    brDirect_ = false;
    brTarget_ = 0;
    cp0Status = 0;
    cp0Cause = 0;
    cp0Epc = 0;
    miIntr = 0;
    miIntrMask = 0;
    irqTaken = 0;
    steps_ = 0;
    badOps_ = 0;
    lastBad_.clear();
    rdpCmds_ = 0;
    rdpBad_ = 0;
    lastRdpBad_.clear();
    fbAddr_ = 0x00200000;
    fillColor_ = 0;
    fb_.assign((size_t)kScreenW * kScreenH, 0);
    s_hw.Clear();
    // R1863: 识别真机标准 N64 镜像头（80 37 12 40 且 entry 落在合法 KSEG0/KSEG1 RDRAM 区间）走真机 IPL3 引导；
    // 合成考卷/演示 ROM（hmds-n64demo / hmds-n64-audio）保持 0x1000 直铺路径零回归。
    if (romCopy_.size() > 0x1000u &&
        romCopy_[0] == 0x80u && romCopy_[1] == 0x37u && romCopy_[2] == 0x12u && romCopy_[3] == 0x40u) {
        const uint32_t entry = Be32(romCopy_.data() + 8);
        const uint32_t entryPhys = entry & 0x1FFFFFFFu;
        if ((entry & 0xC0000000u) == 0x80000000u && entryPhys < rdramSize_) {
            s_hw.realRomBoot = true;
            const size_t avail = romCopy_.size() - 0x1000u;
            const size_t cap = std::min<size_t>(0x100000u, rdramSize_ - entryPhys);
            const size_t copyLen = std::min(avail, cap);
            memcpy(rdram_ + entryPhys, romCopy_.data() + 0x1000u, copyLen);
            // 按真机 IPL3 写 osTvType / osRomType / osMemSize 等低地址引导区
            PutBe32(rdram_ + 0x300, 1u);                        // NTSC
            PutBe32(rdram_ + 0x304, 0u);                        // ROM
            PutBe32(rdram_ + 0x308, 0xB0000000u);               // ROM base
            PutBe32(rdram_ + 0x318, (uint32_t)rdramSize_);      // RDRAM size (4MB)
            cp0Status = 0x34000000u;                            // CU0 | CU1 | FR
            gpr_[29] = 0xFFFFFFFFA4001FF0ull;
            pc_ = entry;
            return;
        }
    }
    if (!romCopy_.empty() && romCopy_.size() <= rdramSize_) {
        memcpy(rdram_ + 0x1000, romCopy_.data(), romCopy_.size());
        pc_ = 0x80001000;
    }
}

void N64Core::Bad(const char* what, uint32_t instr)
{
    badOps_++;
    if (lastBad_.empty()) {
        char buf[128];
        snprintf(buf, sizeof(buf), "%s 指令=0x%08X pc=0x%08X", what, instr, pc_);
        lastBad_ = buf;
    }
}

uint32_t N64Core::Fetch(uint32_t addr) const
{
    const uint32_t off = SegOff(addr);
    if (off + 3 >= rdramSize_) return 0;
    const uint8_t* p = rdram_ + off;
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

uint8_t N64Core::Rd8(uint32_t a) const
{
    const uint32_t phys = SegOff(a);
    if (phys < rdramSize_) return rdram_[phys];
    if (phys >= 0x04000000u && phys < 0x04002000u) return s_hw.spMem[phys - 0x04000000u];
    if (phys >= 0x10000000u && phys < 0x1FC00000u) {
        const size_t o = (size_t)(phys - 0x10000000u);
        return (o < romCopy_.size()) ? romCopy_[o] : 0;
    }
    if (phys >= 0x1FC007C0u && phys < 0x1FC00800u) return s_hw.pifRam[phys - 0x1FC007C0u];
    return rdram_[phys & (rdramSize_ - 1)];
}

uint16_t N64Core::Rd16(uint32_t a) const
{
    const uint32_t phys = SegOff(a);
    if (phys + 1u < rdramSize_) {
        return (uint16_t)((rdram_[phys] << 8) | rdram_[phys + 1u]);
    }
    if (phys >= 0x04000000u && phys + 1u < 0x04002000u) {
        const uint32_t o = phys - 0x04000000u;
        return (uint16_t)((s_hw.spMem[o] << 8) | s_hw.spMem[o + 1u]);
    }
    if (phys >= 0x10000000u && phys < 0x1FC00000u) {
        const size_t o = (size_t)(phys - 0x10000000u);
        if (o + 1u < romCopy_.size()) return (uint16_t)((romCopy_[o] << 8) | romCopy_[o + 1u]);
        return 0;
    }
    const uint32_t o = phys & (uint32_t)(rdramSize_ - 2);
    return (uint16_t)((rdram_[o] << 8) | rdram_[o + 1]);
}

uint32_t N64Core::Rd32(uint32_t a) const
{
    const uint32_t phys = SegOff(a);
    // R1829: RDRAM 快速路径优先（MIPS 运行期 99%+ 访存落在 RDRAM 内）
    if (phys < rdramSize_) {
        const uint32_t o = phys & (uint32_t)(rdramSize_ - 4);
        return Be32(rdram_ + o);
    }
    // R1863: SP DMEM/IMEM (0x04000000..0x04001FFF) & SP 寄存器 (0x04040000 / 0x04080000)
    if (phys >= 0x04000000u && phys < 0x04002000u) return Be32(s_hw.spMem + ((phys - 0x04000000u) & 0x1FFCu));
    if ((phys & 0xFFF80000u) == 0x04000000u) {
        if ((phys & 0xFFFF0000u) == 0x04040000u) {
            switch (phys & 0xFFCu) {
            case 0x000: return s_hw.spMemAddr;
            case 0x004: return s_hw.spDramAddr;
            case 0x010: return s_hw.spStatus;
            case 0x014: return 0;   // SP_DMA_FULL
            case 0x018: return 0;   // SP_DMA_BUSY
            case 0x01C: return 0;   // SP_SEMAPHORE
            default: return 0;
            }
        }
        if ((phys & 0xFFFF0000u) == 0x04080000u) return s_hw.spPc;
        return 0;
    }
    // DPC / RDP 状态寄存器 (0x04100000)
    if ((phys & 0xFFF00000u) == 0x04100000u) {
        switch (phys & 0xFFCu) {
        case 0x000: return rdpStart_;
        case 0x004: return rdpEnd_;
        case 0x008: return rdpEnd_;
        case 0x00C: return s_hw.dpStatus;
        default: return 0;
        }
    }
    // R1795: MI 寄存器回读（0x04300000 / 0xA4300000）
    if ((phys & 0xFFF00000u) == 0x04300000u) {
        switch (phys & 0xFFCu) {
        case 0x004: return 0x02020102u;   // MI_VERSION
        case 0x008: return miIntr;
        case 0x00C: return miIntrMask;
        default: return 0;
        }
    }
    // R1863: VI 寄存器回读（0x04400000 / 0xA4400000）
    if ((phys & 0xFFF00000u) == 0x04400000u) {
        const uint32_t reg = phys & 0x3Cu;
        switch (reg) {
        case 0x00: return s_hw.viStatus;
        case 0x04: return s_hw.viOrigin;
        case 0x08: return s_hw.viWidth;
        case 0x0C: return s_hw.viIntr;
        case 0x10: return (uint32_t)(((steps_ / 400) % 262) * 2);   // VI_CURRENT 动态扫描线
        default: return s_hw.viRegs[(reg >> 2) & 15u];
        }
    }
    // R1248/R1795: AI 寄存器回读（同时支持物理 0x04500000 与 KSEG1 0xA4500000）
    if ((phys & 0xFFF00000u) == 0x04500000u) {
        switch (phys & 0xFFCu) {
        case 0x000: return aiDramAddr;
        case 0x004: return aiLen;
        case 0x008: return aiControl;
        case 0x00C: return aiStatus;
        case 0x010: return aiDacRate;
        case 0x014: return aiBitRate;
        default: return 0;
        }
    }
    // R1863: PI / RI / SI 寄存器回读
    if ((phys & 0xFFF00000u) == 0x04600000u) {
        switch (phys & 0xFFCu) {
        case 0x000: return s_hw.piDramAddr;
        case 0x004: return s_hw.piCartAddr;
        case 0x010: return 0;   // PI_STATUS: DMA/IO 空闲就绪
        default: return 0;
        }
    }
    if ((phys & 0xFFF00000u) == 0x04700000u) return 0;   // RI
    if ((phys & 0xFFF00000u) == 0x04800000u) {
        switch (phys & 0xFFCu) {
        case 0x000: return s_hw.siDramAddr;
        case 0x018: return 0;   // SI_STATUS: 空闲就绪
        default: return 0;
        }
    }
    // RDRAM 控制器寄存器 (0x03F00000)
    if ((phys & 0xFFF00000u) == 0x03F00000u) return 0;
    // 卡带 ROM 直接访问 (0x10000000..0x1FBFFFFF)
    if (phys >= 0x10000000u && phys < 0x1FC00000u) {
        const size_t o = (size_t)((phys - 0x10000000u) & ~3u);
        return (o + 3u < romCopy_.size()) ? Be32(romCopy_.data() + o) : 0;
    }
    // PIF RAM (0x1FC007C0..0x1FC007FF)
    if (phys >= 0x1FC007C0u && phys < 0x1FC00800u) {
        return Be32(s_hw.pifRam + ((phys - 0x1FC007C0u) & 0x3Cu));
    }
    if (phys >= 0x1FC00000u && phys < 0x1FC007C0u) return 0;
    const uint32_t o = phys & (uint32_t)(rdramSize_ - 4);
    return Be32(rdram_ + o);
}

uint64_t N64Core::Rd64(uint32_t a) const
{
    return ((uint64_t)Rd32(a) << 32) | Rd32(a + 4);
}

void N64Core::Wr8(uint32_t a, uint8_t v)
{
    const uint32_t phys = SegOff(a);
    if (phys < rdramSize_) { rdram_[phys] = v; return; }
    if (phys >= 0x04000000u && phys < 0x04002000u) { s_hw.spMem[phys - 0x04000000u] = v; return; }
    if (phys >= 0x1FC007C0u && phys < 0x1FC00800u) { s_hw.pifRam[phys - 0x1FC007C0u] = v; return; }
    if (phys >= 0x03F00000u) return;
    rdram_[phys & (rdramSize_ - 1)] = v;
}

void N64Core::Wr16(uint32_t a, uint16_t v)
{
    const uint32_t phys = SegOff(a);
    if (phys + 1u < rdramSize_) {
        rdram_[phys] = (uint8_t)(v >> 8);
        rdram_[phys + 1u] = (uint8_t)v;
        return;
    }
    if (phys >= 0x04000000u && phys + 1u < 0x04002000u) {
        const uint32_t o = phys - 0x04000000u;
        s_hw.spMem[o] = (uint8_t)(v >> 8);
        s_hw.spMem[o + 1u] = (uint8_t)v;
        return;
    }
    if (phys >= 0x03F00000u) return;
    const uint32_t o = phys & (uint32_t)(rdramSize_ - 2);
    rdram_[o] = (uint8_t)(v >> 8);
    rdram_[o + 1] = (uint8_t)v;
}

void N64Core::Wr32(uint32_t a, uint32_t v)
{
    const uint32_t phys = SegOff(a);
    // R1829: RDRAM 快速路径优先（phys < rdramSize_ 与 0x0430/0x0450/0xA410 互不相交）
    if (phys < rdramSize_) {
        PutBe32(rdram_ + (phys & (uint32_t)(rdramSize_ - 4)), v);
        return;
    }
    // R1863: SP DMEM/IMEM 与 SP DMA/控制寄存器
    if (phys >= 0x04000000u && phys < 0x04002000u) {
        PutBe32(s_hw.spMem + ((phys - 0x04000000u) & 0x1FFCu), v);
        return;
    }
    if ((phys & 0xFFF80000u) == 0x04000000u) {
        if ((phys & 0xFFFF0000u) == 0x04040000u) {
            switch (phys & 0xFFCu) {
            case 0x000: s_hw.spMemAddr = v & 0x1FFFu; return;
            case 0x004: s_hw.spDramAddr = v & 0x00FFFFFFu; return;
            case 0x008: { // SP_RD_LEN: RDRAM -> SP DMEM/IMEM
                const uint32_t len = (v & 0xFFFu) + 1u;
                const uint32_t cnt = ((v >> 12) & 0xFFu) + 1u;
                const uint32_t skip = (v >> 20) & 0xFFFu;
                uint32_t sm = s_hw.spMemAddr & 0x1FF8u, dm = s_hw.spDramAddr & 0x007FFFF8u;
                for (uint32_t r = 0; r < cnt; ++r) {
                    for (uint32_t i = 0; i < len; ++i) {
                        if (dm < rdramSize_) s_hw.spMem[sm & 0x1FFFu] = rdram_[dm];
                        sm++; dm++;
                    }
                    dm += skip;
                }
                return;
            }
            case 0x00C: { // SP_WR_LEN: SP DMEM/IMEM -> RDRAM
                const uint32_t len = (v & 0xFFFu) + 1u;
                const uint32_t cnt = ((v >> 12) & 0xFFu) + 1u;
                const uint32_t skip = (v >> 20) & 0xFFFu;
                uint32_t sm = s_hw.spMemAddr & 0x1FF8u, dm = s_hw.spDramAddr & 0x007FFFF8u;
                for (uint32_t r = 0; r < cnt; ++r) {
                    for (uint32_t i = 0; i < len; ++i) {
                        if (dm < rdramSize_) rdram_[dm] = s_hw.spMem[sm & 0x1FFFu];
                        sm++; dm++;
                    }
                    dm += skip;
                }
                return;
            }
            case 0x010: // SP_STATUS
                if (v & 0x0001u) s_hw.spStatus &= ~0x0001u;
                if (v & 0x0002u) s_hw.spStatus |= 0x0001u;
                if (v & 0x0004u) s_hw.spStatus &= ~0x0002u;
                if (v & 0x0008u) MiAck(0x01u);
                if (v & 0x0010u) MiRaise(0x01u);
                return;
            default: return;
            }
        }
        if ((phys & 0xFFFF0000u) == 0x04080000u) { s_hw.spPc = v & 0xFFCu; return; }
        return;
    }
    // ★ 第 160 轮：RDP/DPC 寄存器（0x04100000 / 0xA4100000）。写 DPC_END 就"提交"整条显示列表。
    if ((phys & 0xFFF00000u) == 0x04100000u) {
        switch (phys & 0xFFCu) {
        case 0x000: rdpStart_ = v & 0x00FFFFFFu; return;          // DPC_START
        case 0x004: rdpEnd_ = v & 0x00FFFFFFu; RdpProcess(); MiRaise(0x20u); return;   // DPC_END
        case 0x00C:
            if (v & 0x0001u) s_hw.dpStatus &= ~0x0001u;
            if (v & 0x0002u) s_hw.dpStatus |= 0x0001u;
            return;
        default: return;
        }
    }
    // R1795: MI 寄存器写（MI_INTR_MASK 0x0430000C 按真机奇偶位清/置掩码；MI_MODE bit11 清 DP 中断）
    if ((phys & 0xFFF00000u) == 0x04300000u) {
        if ((phys & 0xFFCu) == 0x000 && (v & 0x0800u)) MiAck(0x20u);
        if ((phys & 0xFFCu) == 0x00C) {
            for (int i = 0; i < 6; i++) {
                if (v & (1u << (i * 2)))     miIntrMask &= ~(1u << i);
                if (v & (1u << (i * 2 + 1))) miIntrMask |=  (1u << i);
            }
            SyncCauseFromMi();
        }
        return;
    }
    // R1863: VI 寄存器写（0x04400000 / 0xA4400000）—— 捕获真实帧缓冲地址、色深与行宽
    if ((phys & 0xFFF00000u) == 0x04400000u) {
        const uint32_t reg = phys & 0x3Cu;
        s_hw.viRegs[(reg >> 2) & 15u] = v;
        switch (reg) {
        case 0x00: s_hw.viStatus = v; s_hw.viTouched = true; return;
        case 0x04: s_hw.viOrigin = v & 0x00FFFFFFu; fbAddr_ = s_hw.viOrigin; s_hw.viTouched = true; return;
        case 0x08: s_hw.viWidth = v & 0x0FFFu; s_hw.viTouched = true; return;
        case 0x0C: s_hw.viIntr = v & 0x3FFu; return;
        case 0x10: MiAck(0x08u); return;   // 写 VI_CURRENT 清除 VI 中断
        default: return;
        }
    }
    // R1248/R1795: AI 寄存器区（0x04500000 / 0xA4500000）—— 写 AI_LEN 触发一次 DMA，写 AI_STATUS 清 AI 中断
    if ((phys & 0xFFF00000u) == 0x04500000u) {
        switch (phys & 0xFFCu) {
        case 0x000: aiDramAddr = v; return;
        case 0x004: aiLen = v; AiDma(); return;
        case 0x008: aiControl = v; return;
        case 0x00C: MiAck(0x04u); return;
        case 0x010: aiDacRate = v; return;
        case 0x014: aiBitRate = v; return;
        default: return;
        }
    }
    // R1863: PI DMA（Cart ROM -> RDRAM）
    if ((phys & 0xFFF00000u) == 0x04600000u) {
        switch (phys & 0xFFCu) {
        case 0x000: s_hw.piDramAddr = v & 0x00FFFFFFu; return;
        case 0x004: s_hw.piCartAddr = v; return;
        case 0x008: { // PI_RD_LEN: RDRAM -> Cart (通常忽略，仅清状态/拉中断)
            MiRaise(0x10u);
            return;
        }
        case 0x00C: { // PI_WR_LEN: Cart ROM -> RDRAM DMA
            const uint32_t len = (v & 0x00FFFFFFu) + 1u;
            const uint32_t dram = s_hw.piDramAddr & 0x007FFFFEu;
            const uint32_t cart = (s_hw.piCartAddr & 0x0FFFFFFEu);
            for (uint32_t i = 0; i < len; ++i) {
                if (dram + i >= rdramSize_) break;
                rdram_[dram + i] = (cart + i < romCopy_.size()) ? romCopy_[cart + i] : 0;
            }
            MiRaise(0x10u);
            return;
        }
        case 0x010:
            if (v & 0x02u) MiAck(0x10u);
            return;
        default: return;
        }
    }
    // R1863: RI / SI / RDRAM / PIF
    if ((phys & 0xFFF00000u) == 0x04700000u) return;
    if ((phys & 0xFFF00000u) == 0x04800000u) {
        switch (phys & 0xFFCu) {
        case 0x000: s_hw.siDramAddr = v & 0x00FFFFFFu; return;
        case 0x004: { // SI_PIF_ADDR_RD64B: PIF RAM -> RDRAM
            s_hw.ProcessPif(pad_);
            const uint32_t dram = s_hw.siDramAddr & 0x007FFFFEu;
            for (uint32_t i = 0; i < 64u && dram + i < rdramSize_; ++i) rdram_[dram + i] = s_hw.pifRam[i];
            MiRaise(0x02u);
            return;
        }
        case 0x010: { // SI_PIF_ADDR_WR64B: RDRAM -> PIF RAM
            const uint32_t dram = s_hw.siDramAddr & 0x007FFFFEu;
            for (uint32_t i = 0; i < 64u && dram + i < rdramSize_; ++i) s_hw.pifRam[i] = rdram_[dram + i];
            s_hw.ProcessPif(pad_);
            MiRaise(0x02u);
            return;
        }
        case 0x018: MiAck(0x02u); return;
        default: return;
        }
    }
    if ((phys & 0xFFF00000u) == 0x03F00000u) return;
    if (phys >= 0x1FC007C0u && phys < 0x1FC00800u) {
        PutBe32(s_hw.pifRam + ((phys - 0x1FC007C0u) & 0x3Cu), v);
        return;
    }
    if (phys >= 0x04000000u) return;
    PutBe32(rdram_ + (phys & (uint32_t)(rdramSize_ - 4)), v);
}

void N64Core::Wr64(uint32_t a, uint64_t v)
{
    Wr32(a, (uint32_t)(v >> 32));
    Wr32(a + 4, (uint32_t)v);
}

// 执行**一条**指令（不含延迟槽调度）；分支信息通过 brTaken_/brNullify_/brDirect_/brTarget_ 交回上层
void N64Core::ExecRaw(uint32_t instr, uint32_t curPc)
{
    brTaken_ = false;
    brNullify_ = false;
    brDirect_ = false;
    const uint32_t op = instr >> 26;
    const uint32_t rs = (instr >> 21) & 0x1F;
    const uint32_t rt = (instr >> 16) & 0x1F;
    const uint32_t rd = (instr >> 11) & 0x1F;
    const uint32_t sa = (instr >> 6) & 0x1F;
    const uint32_t funct = instr & 0x3F;
    const uint16_t imm = (uint16_t)(instr & 0xFFFF);
    const int32_t simm = (int16_t)imm;

    bool branch = false;
    bool likely = false;
    uint32_t target = 0;

    auto sext32 = [](uint32_t v) -> uint64_t { return (uint64_t)(int64_t)(int32_t)v; };

    const uint64_t rsv = gpr_[rs];
    const uint64_t rtv = gpr_[rt];

    switch (op) {
    case 0x00: {   // SPECIAL
        switch (funct) {
        case 0x00: gpr_[rd] = sext32((uint32_t)rtv << sa); break;                                  // sll
        case 0x02: gpr_[rd] = sext32((uint32_t)rtv >> sa); break;                                  // srl
        case 0x03: gpr_[rd] = (uint64_t)(int64_t)((int32_t)rtv >> sa); break;                      // sra
        case 0x04: gpr_[rd] = sext32((uint32_t)rtv << (rsv & 31)); break;                          // sllv
        case 0x06: gpr_[rd] = sext32((uint32_t)rtv >> (rsv & 31)); break;                          // srlv
        case 0x07: gpr_[rd] = (uint64_t)(int64_t)((int32_t)rtv >> (rsv & 31)); break;              // srav
        case 0x08: branch = true; target = (uint32_t)rsv; break;                                  // jr
        case 0x09: gpr_[rd] = sext32(curPc + 8); branch = true; target = (uint32_t)rsv; break;    // jalr
        case 0x0C: break;                                                                          // syscall
        case 0x0D: break;                                                                          // break
        case 0x0F: break;                                                                          // sync (R1863)
        case 0x10: gpr_[rd] = sext32(hi_); break;                                                  // mfhi
        case 0x11: hi_ = (uint32_t)rsv; break;                                                     // mthi
        case 0x12: gpr_[rd] = sext32(lo_); break;                                                  // mflo
        case 0x13: lo_ = (uint32_t)rsv; break;                                                     // mtlo
        case 0x14: gpr_[rd] = rtv << (rsv & 63); break;                                            // dsllv (R1863)
        case 0x16: gpr_[rd] = rtv >> (rsv & 63); break;                                            // dsrlv (R1863)
        case 0x17: gpr_[rd] = (uint64_t)((int64_t)rtv >> (rsv & 63)); break;                       // dsrav (R1863)
        case 0x18: {                                                                               // mult
            const int64_t v = (int64_t)(int32_t)rsv * (int64_t)(int32_t)rtv;
            lo_ = (uint32_t)v; hi_ = (uint32_t)((uint64_t)v >> 32);
            break; }
        case 0x19: {                                                                               // multu
            const uint64_t v = (uint64_t)(uint32_t)rsv * (uint64_t)(uint32_t)rtv;
            lo_ = (uint32_t)v; hi_ = (uint32_t)(v >> 32);
            break; }
        case 0x1A: {                                                                               // div
            const int32_t a = (int32_t)rsv, b = (int32_t)rtv;
            if (b == 0) { hi_ = (uint32_t)a; lo_ = (a >= 0) ? 0xFFFFFFFFu : 1u; }
            else if (a == (-2147483647 - 1) && b == -1) { lo_ = 0x80000000u; hi_ = 0u; }
            else { lo_ = (uint32_t)(a / b); hi_ = (uint32_t)(a % b); }
            break; }
        case 0x1B: {                                                                               // divu
            const uint32_t a = (uint32_t)rsv, b = (uint32_t)rtv;
            if (b == 0) { hi_ = a; lo_ = 0xFFFFFFFFu; }
            else { lo_ = a / b; hi_ = a % b; }
            break; }
        case 0x1C: {                                                                               // dmult (R1863 跨 32/64 位可移植)
            const bool neg = ((int64_t)rsv < 0) ^ ((int64_t)rtv < 0);
            const uint64_t a = ((int64_t)rsv < 0) ? (0ull - rsv) : rsv;
            const uint64_t b = ((int64_t)rtv < 0) ? (0ull - rtv) : rtv;
            const uint64_t a0 = a & 0xFFFFFFFFull, a1 = a >> 32;
            const uint64_t b0 = b & 0xFFFFFFFFull, b1 = b >> 32;
            const uint64_t p0 = a0 * b0, p1 = a0 * b1, p2 = a1 * b0, p3 = a1 * b1;
            const uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFull) + (p2 & 0xFFFFFFFFull);
            uint64_t lo64 = (p0 & 0xFFFFFFFFull) | (mid << 32);
            uint64_t hi64 = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
            if (neg) { lo64 = ~lo64 + 1ull; hi64 = ~hi64 + (lo64 == 0ull ? 1ull : 0ull); }
            lo_ = (uint32_t)lo64; hi_ = (uint32_t)hi64;
            break; }
        case 0x1D: {                                                                               // dmultu (R1863 跨 32/64 位可移植)
            const uint64_t a0 = rsv & 0xFFFFFFFFull, a1 = rsv >> 32;
            const uint64_t b0 = rtv & 0xFFFFFFFFull, b1 = rtv >> 32;
            const uint64_t p0 = a0 * b0, p1 = a0 * b1, p2 = a1 * b0, p3 = a1 * b1;
            const uint64_t mid = (p0 >> 32) + (p1 & 0xFFFFFFFFull) + (p2 & 0xFFFFFFFFull);
            const uint64_t lo64 = (p0 & 0xFFFFFFFFull) | (mid << 32);
            const uint64_t hi64 = p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
            lo_ = (uint32_t)lo64; hi_ = (uint32_t)hi64;
            break; }
        case 0x1E: {                                                                               // ddiv (R1863)
            const int64_t a = (int64_t)rsv, b = (int64_t)rtv;
            if (b == 0) { hi_ = (uint32_t)a; lo_ = (a >= 0) ? 0xFFFFFFFFu : 1u; }
            else if (a == (-9223372036854775807LL - 1LL) && b == -1) { lo_ = 0; hi_ = 0; }
            else { lo_ = (uint32_t)(a / b); hi_ = (uint32_t)(a % b); }
            break; }
        case 0x1F: {                                                                               // ddivu (R1863)
            if (rtv == 0) { hi_ = (uint32_t)rsv; lo_ = 0xFFFFFFFFu; }
            else { lo_ = (uint32_t)(rsv / rtv); hi_ = (uint32_t)(rsv % rtv); }
            break; }
        case 0x20: gpr_[rd] = sext32((uint32_t)rsv + (uint32_t)rtv); break;                        // add
        case 0x21: gpr_[rd] = sext32((uint32_t)rsv + (uint32_t)rtv); break;                        // addu
        case 0x22: gpr_[rd] = sext32((uint32_t)rsv - (uint32_t)rtv); break;                        // sub
        case 0x23: gpr_[rd] = sext32((uint32_t)rsv - (uint32_t)rtv); break;                        // subu
        case 0x24: gpr_[rd] = rsv & rtv; break;                                                    // and
        case 0x25: gpr_[rd] = rsv | rtv; break;                                                    // or
        case 0x26: gpr_[rd] = rsv ^ rtv; break;                                                    // xor
        case 0x27: gpr_[rd] = ~(rsv | rtv); break;                                                 // nor
        case 0x2A: gpr_[rd] = ((int64_t)rsv < (int64_t)rtv) ? 1 : 0; break;                        // slt
        case 0x2B: gpr_[rd] = ((uint64_t)rsv < (uint64_t)rtv) ? 1 : 0; break;                      // sltu
        case 0x2C: gpr_[rd] = rsv + rtv; break;                                                    // dadd
        case 0x2D: gpr_[rd] = rsv + rtv; break;                                                    // daddu
        case 0x2E: gpr_[rd] = rsv - rtv; break;                                                    // dsub
        case 0x2F: gpr_[rd] = rsv - rtv; break;                                                    // dsubu
        case 0x38: gpr_[rd] = rtv << sa; break;                                                    // dsll
        case 0x3A: gpr_[rd] = (uint64_t)(rtv >> sa); break;                                        // dsrl
        case 0x3B: gpr_[rd] = (uint64_t)((int64_t)rtv >> sa); break;                               // dsra
        case 0x3C: gpr_[rd] = rtv << (sa + 32); break;                                             // dsll32
        case 0x3E: gpr_[rd] = rtv >> (sa + 32); break;                                             // dsrl32
        case 0x3F: gpr_[rd] = (uint64_t)((int64_t)rtv >> (sa + 32)); break;                        // dsra32
        default: Bad("SPECIAL", instr); break;
        }
        break; }

    case 0x01: {   // REGIMM（R1795: 按 MIPS III 修正 0x02/0x03 为 BLTZL/BGEZL，0x10-0x13 为 *AL/*ALL）
        const uint32_t rel = curPc + 4 + ((uint32_t)(int32_t)simm << 2);
        switch (rt) {
        case 0x00: branch = (int64_t)rsv < 0;  target = rel; break;                                // bltz
        case 0x01: branch = (int64_t)rsv >= 0; target = rel; break;                                // bgez
        case 0x02: branch = (int64_t)rsv < 0;  target = rel; likely = true; break;                 // bltzl
        case 0x03: branch = (int64_t)rsv >= 0; target = rel; likely = true; break;                 // bgezl
        case 0x10: gpr_[31] = sext32(curPc + 8); branch = (int64_t)rsv < 0;  target = rel; break;  // bltzal
        case 0x11: gpr_[31] = sext32(curPc + 8); branch = (int64_t)rsv >= 0; target = rel; break;  // bgezal
        case 0x12: gpr_[31] = sext32(curPc + 8); branch = (int64_t)rsv < 0;  target = rel; likely = true; break;  // bltzall
        case 0x13: gpr_[31] = sext32(curPc + 8); branch = (int64_t)rsv >= 0; target = rel; likely = true; break;  // bgezall
        default: Bad("REGIMM", instr); break;
        }
        break; }

    case 0x02: branch = true; target = (curPc & 0xF0000000u) | ((instr & 0x03FFFFFFu) << 2); break;             // j
    case 0x03: gpr_[31] = sext32(curPc + 8); branch = true;
               target = (curPc & 0xF0000000u) | ((instr & 0x03FFFFFFu) << 2); break;                            // jal

    case 0x04: branch = (rsv == rtv); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); break;               // beq
    case 0x05: branch = (rsv != rtv); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); break;               // bne
    case 0x06: branch = ((int64_t)rsv <= 0); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); break;        // blez
    case 0x07: branch = ((int64_t)rsv > 0); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); break;         // bgtz

    case 0x08: gpr_[rt] = sext32((uint32_t)rsv + (uint32_t)simm); break;                                        // addi
    // ★ addiu 必须"32 位加完再符号扩展到 64 位"：直接 64 位无符号加会把 -5 变成 0xFFFFFFFB（正数），
    //   后果是 slt/sra 这类依赖符号的指令全错 —— 考卷 E12 就是这么抓到的。
    case 0x09: gpr_[rt] = sext32((uint32_t)rsv + (uint32_t)simm); break;                                        // addiu
    case 0x0A: gpr_[rt] = ((int64_t)rsv < (int64_t)simm) ? 1 : 0; break;                                        // slti
    case 0x0B: gpr_[rt] = ((uint64_t)rsv < (uint64_t)(int64_t)simm) ? 1 : 0; break;                             // sltiu
    case 0x0C: gpr_[rt] = rsv & (uint64_t)(uint32_t)imm; break;                                                 // andi
    case 0x0D: gpr_[rt] = rsv | (uint64_t)(uint32_t)imm; break;                                                 // ori
    case 0x0E: gpr_[rt] = rsv ^ (uint64_t)(uint32_t)imm; break;                                                 // xori
    case 0x0F: gpr_[rt] = sext32((uint32_t)imm << 16); break;                                                   // lui
    case 0x18: gpr_[rt] = rsv + (uint64_t)(int64_t)simm; break;                                                 // daddi
    case 0x19: gpr_[rt] = rsv + (uint64_t)(int64_t)simm; break;                                                 // daddiu

    case 0x14: branch = (rsv == rtv); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); likely = true; break;        // beql
    case 0x15: branch = (rsv != rtv); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); likely = true; break;        // bnel
    case 0x16: branch = ((int64_t)rsv <= 0); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); likely = true; break; // blezl
    case 0x17: branch = ((int64_t)rsv > 0); target = curPc + 4 + ((uint32_t)(int32_t)simm << 2); likely = true; break;  // bgtzl

    // ---- load/store（R1863: 补齐非对齐 LWL/LWR/SWL/SWR/LDL/LDR/SDL/SDR 与 CACHE）----
    case 0x20: gpr_[rt] = (uint64_t)(int64_t)(int8_t)Rd8((uint32_t)(rsv + (uint64_t)(int64_t)simm)); break;    // lb
    case 0x24: gpr_[rt] = Rd8((uint32_t)(rsv + (uint64_t)(int64_t)simm)); break;                                // lbu
    case 0x21: gpr_[rt] = (uint64_t)(int64_t)(int16_t)Rd16((uint32_t)(rsv + (uint64_t)(int64_t)simm)); break;  // lh
    case 0x25: gpr_[rt] = Rd16((uint32_t)(rsv + (uint64_t)(int64_t)simm)); break;                               // lhu
    case 0x22: {                                                                                                // lwl
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (addr & 3u) * 8u;
        const uint32_t w = Rd32(addr & ~3u);
        const uint32_t mask = (sh == 0) ? 0u : (0xFFFFFFFFu >> (32u - sh));
        gpr_[rt] = sext32(((uint32_t)rtv & mask) | (w << sh));
        break; }
    case 0x26: {                                                                                                // lwr
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (3u - (addr & 3u)) * 8u;
        const uint32_t w = Rd32(addr & ~3u);
        const uint32_t mask = (sh == 0) ? 0u : (0xFFFFFFFFu << (32u - sh));
        gpr_[rt] = sext32(((uint32_t)rtv & mask) | (w >> sh));
        break; }
    case 0x23: gpr_[rt] = sext32(Rd32((uint32_t)(rsv + (uint64_t)(int64_t)simm))); break;                       // lw
    case 0x27: gpr_[rt] = Rd32((uint32_t)(rsv + (uint64_t)(int64_t)simm)); break;                               // lwu
    case 0x1A: {                                                                                                // ldl
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (addr & 7u) * 8u;
        const uint64_t dw = Rd64(addr & ~7u);
        const uint64_t mask = (sh == 0) ? 0ull : (0xFFFFFFFFFFFFFFFFull >> (64u - sh));
        gpr_[rt] = (rtv & mask) | (dw << sh);
        break; }
    case 0x1B: {                                                                                                // ldr
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (7u - (addr & 7u)) * 8u;
        const uint64_t dw = Rd64(addr & ~7u);
        const uint64_t mask = (sh == 0) ? 0ull : (0xFFFFFFFFFFFFFFFFull << (64u - sh));
        gpr_[rt] = (rtv & mask) | (dw >> sh);
        break; }
    case 0x37: gpr_[rt] = Rd64((uint32_t)(rsv + (uint64_t)(int64_t)simm)); break;                               // ld
    case 0x28: Wr8((uint32_t)(rsv + (uint64_t)(int64_t)simm), (uint8_t)rtv); break;                             // sb
    case 0x29: Wr16((uint32_t)(rsv + (uint64_t)(int64_t)simm), (uint16_t)rtv); break;                           // sh
    case 0x2A: {                                                                                                // swl
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (addr & 3u) * 8u;
        const uint32_t cur = Rd32(addr & ~3u);
        const uint32_t mask = (sh == 0) ? 0u : (0xFFFFFFFFu << (32u - sh));
        Wr32(addr & ~3u, (cur & mask) | ((uint32_t)rtv >> sh));
        break; }
    case 0x2E: {                                                                                                // swr
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (3u - (addr & 3u)) * 8u;
        const uint32_t cur = Rd32(addr & ~3u);
        const uint32_t mask = (sh == 0) ? 0u : (0xFFFFFFFFu >> (32u - sh));
        Wr32(addr & ~3u, (cur & mask) | ((uint32_t)rtv << sh));
        break; }
    case 0x2B: Wr32((uint32_t)(rsv + (uint64_t)(int64_t)simm), (uint32_t)rtv); break;                           // sw
    case 0x2C: {                                                                                                // sdl
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (addr & 7u) * 8u;
        const uint64_t cur = Rd64(addr & ~7u);
        const uint64_t mask = (sh == 0) ? 0ull : (0xFFFFFFFFFFFFFFFFull << (64u - sh));
        Wr64(addr & ~7u, (cur & mask) | (rtv >> sh));
        break; }
    case 0x2D: {                                                                                                // sdr
        const uint32_t addr = (uint32_t)(rsv + (uint64_t)(int64_t)simm);
        const uint32_t sh = (7u - (addr & 7u)) * 8u;
        const uint64_t cur = Rd64(addr & ~7u);
        const uint64_t mask = (sh == 0) ? 0ull : (0xFFFFFFFFFFFFFFFFull >> (64u - sh));
        Wr64(addr & ~7u, (cur & mask) | (rtv << sh));
        break; }
    case 0x3F: Wr64((uint32_t)(rsv + (uint64_t)(int64_t)simm), rtv); break;                                     // sd
    case 0x2F: break;                                                                                           // cache

    case 0x10: {   // COP0（R1795/R1863: 完整 CP0 寄存器 + Count 递增 + ERET + TLB 指令）
        if (rs == 0x00 || rs == 0x01) {                          // mfc0 / dmfc0
            uint32_t v = s_hw.cp0[rd];
            if (rd == 9)       v = s_hw.cp0[9] + (uint32_t)(steps_ * 2);   // CP0 Count
            else if (rd == 12) v = cp0Status;
            else if (rd == 13) v = cp0Cause;
            else if (rd == 14) v = cp0Epc;
            gpr_[rt] = sext32(v);
        } else if (rs == 0x04 || rs == 0x05) {                   // mtc0 / dmtc0
            s_hw.cp0[rd] = (uint32_t)rtv;
            if (rd == 9)       s_hw.cp0[9] = (uint32_t)rtv - (uint32_t)(steps_ * 2);
            else if (rd == 11) cp0Cause &= ~0x00008000u;         // Compare 写清定时中断
            else if (rd == 12) cp0Status = (uint32_t)rtv;
            else if (rd == 13) cp0Cause = (cp0Cause & ~0x00000300u) | ((uint32_t)rtv & 0x00000300u);
            else if (rd == 14) cp0Epc = (uint32_t)rtv;
        } else if (rs == 0x10 && funct == 0x18) {                // eret（无延迟槽，直接返回 EPC 并恢复 IE）
            cp0Status = (cp0Status & ~2u) | 1u;
            brDirect_ = true;
            brTarget_ = cp0Epc;
        } else if (rs == 0x10 && (funct == 0x01 || funct == 0x02 || funct == 0x06 || funct == 0x08)) {
            break;                                               // tlbr / tlbwi / tlbwr / tlbp
        } else {
            Bad("COP0", instr);
        }
        break; }

    case 0x11: {   // R1863: COP1 FPU（IEEE-754 单/双精度运算、转换、比较与分支）
        const uint32_t fmt = rs;
        const uint32_t fs = rd;
        const uint32_t ft = rt;
        const uint32_t fd = sa;
        if (fmt == 0x00) { gpr_[rt] = sext32((uint32_t)(s_hw.fpr[fs] & 0xFFFFFFFFu)); }                  // mfc1
        else if (fmt == 0x01) { gpr_[rt] = s_hw.fpr[fs]; }                                               // dmfc1
        else if (fmt == 0x02) { gpr_[rt] = sext32(fs == 31 ? s_hw.fcr31 : 0x00000B00u); }                // cfc1
        else if (fmt == 0x04) { s_hw.fpr[fs] = (s_hw.fpr[fs] & 0xFFFFFFFF00000000ull) | (uint32_t)rtv; } // mtc1
        else if (fmt == 0x05) { s_hw.fpr[fs] = rtv; }                                                    // dmtc1
        else if (fmt == 0x06) { if (fs == 31) s_hw.fcr31 = (uint32_t)rtv; }                              // ctc1
        else if (fmt == 0x08) {                                                                          // bc1f/t/fl/tl
            const bool cond = (s_hw.fcr31 & 0x00800000u) != 0;
            const uint32_t rel = curPc + 4 + ((uint32_t)(int32_t)simm << 2);
            switch (rt & 3u) {
            case 0: branch = !cond; target = rel; break;
            case 1: branch =  cond; target = rel; break;
            case 2: branch = !cond; target = rel; likely = true; break;
            case 3: branch =  cond; target = rel; likely = true; break;
            }
        } else if (fmt == 0x10) {                                                                        // S (float32)
            const float a = s_hw.GetF32(fs), b = s_hw.GetF32(ft);
            if (funct >= 0x30) {
                const bool uo = std::isnan(a) || std::isnan(b);
                const bool eq = !uo && (a == b);
                const bool lt = !uo && (a < b);
                const bool res = ((funct & 1u) && uo) || ((funct & 2u) && eq) || ((funct & 4u) && lt);
                if (res) s_hw.fcr31 |= 0x00800000u; else s_hw.fcr31 &= ~0x00800000u;
            } else switch (funct) {
            case 0x00: s_hw.SetF32(fd, a + b); break;
            case 0x01: s_hw.SetF32(fd, a - b); break;
            case 0x02: s_hw.SetF32(fd, a * b); break;
            case 0x03: s_hw.SetF32(fd, a / b); break;
            case 0x04: s_hw.SetF32(fd, std::sqrt(a)); break;
            case 0x05: s_hw.SetF32(fd, std::fabs(a)); break;
            case 0x06: s_hw.SetF32(fd, a); break;
            case 0x07: s_hw.SetF32(fd, -a); break;
            case 0x08: s_hw.SetL(fd, (int64_t)std::llround(a), cp0Status); break;
            case 0x09: s_hw.SetL(fd, (int64_t)std::trunc(a), cp0Status); break;
            case 0x0A: s_hw.SetL(fd, (int64_t)std::ceil(a), cp0Status); break;
            case 0x0B: s_hw.SetL(fd, (int64_t)std::floor(a), cp0Status); break;
            case 0x0C: s_hw.SetW(fd, (int32_t)std::lround(a)); break;
            case 0x0D: s_hw.SetW(fd, (int32_t)std::trunc(a)); break;
            case 0x0E: s_hw.SetW(fd, (int32_t)std::ceil(a)); break;
            case 0x0F: s_hw.SetW(fd, (int32_t)std::floor(a)); break;
            case 0x21: s_hw.SetF64(fd, (double)a, cp0Status); break;
            case 0x24: s_hw.SetW(fd, (int32_t)std::nearbyint(a)); break;
            case 0x25: s_hw.SetL(fd, (int64_t)std::nearbyint(a), cp0Status); break;
            default: break;
            }
        } else if (fmt == 0x11) {                                                                        // D (float64)
            const double a = s_hw.GetF64(fs, cp0Status), b = s_hw.GetF64(ft, cp0Status);
            if (funct >= 0x30) {
                const bool uo = std::isnan(a) || std::isnan(b);
                const bool eq = !uo && (a == b);
                const bool lt = !uo && (a < b);
                const bool res = ((funct & 1u) && uo) || ((funct & 2u) && eq) || ((funct & 4u) && lt);
                if (res) s_hw.fcr31 |= 0x00800000u; else s_hw.fcr31 &= ~0x00800000u;
            } else switch (funct) {
            case 0x00: s_hw.SetF64(fd, a + b, cp0Status); break;
            case 0x01: s_hw.SetF64(fd, a - b, cp0Status); break;
            case 0x02: s_hw.SetF64(fd, a * b, cp0Status); break;
            case 0x03: s_hw.SetF64(fd, a / b, cp0Status); break;
            case 0x04: s_hw.SetF64(fd, std::sqrt(a), cp0Status); break;
            case 0x05: s_hw.SetF64(fd, std::fabs(a), cp0Status); break;
            case 0x06: s_hw.SetF64(fd, a, cp0Status); break;
            case 0x07: s_hw.SetF64(fd, -a, cp0Status); break;
            case 0x08: s_hw.SetL(fd, (int64_t)std::llround(a), cp0Status); break;
            case 0x09: s_hw.SetL(fd, (int64_t)std::trunc(a), cp0Status); break;
            case 0x0A: s_hw.SetL(fd, (int64_t)std::ceil(a), cp0Status); break;
            case 0x0B: s_hw.SetL(fd, (int64_t)std::floor(a), cp0Status); break;
            case 0x0C: s_hw.SetW(fd, (int32_t)std::lround(a)); break;
            case 0x0D: s_hw.SetW(fd, (int32_t)std::trunc(a)); break;
            case 0x0E: s_hw.SetW(fd, (int32_t)std::ceil(a)); break;
            case 0x0F: s_hw.SetW(fd, (int32_t)std::floor(a)); break;
            case 0x20: s_hw.SetF32(fd, (float)a); break;
            case 0x24: s_hw.SetW(fd, (int32_t)std::nearbyint(a)); break;
            case 0x25: s_hw.SetL(fd, (int64_t)std::nearbyint(a), cp0Status); break;
            default: break;
            }
        } else if (fmt == 0x14) {                                                                        // W (int32)
            const int32_t a = s_hw.GetW(fs);
            if (funct == 0x20) s_hw.SetF32(fd, (float)a);
            else if (funct == 0x21) s_hw.SetF64(fd, (double)a, cp0Status);
        } else if (fmt == 0x15) {                                                                        // L (int64)
            const int64_t a = s_hw.GetL(fs, cp0Status);
            if (funct == 0x20) s_hw.SetF32(fd, (float)a);
            else if (funct == 0x21) s_hw.SetF64(fd, (double)a, cp0Status);
        }
        break; }

    case 0x31: {                                                                                         // lwc1
        const uint32_t v = Rd32((uint32_t)(rsv + (uint64_t)(int64_t)simm));
        s_hw.fpr[rt] = (s_hw.fpr[rt] & 0xFFFFFFFF00000000ull) | (uint64_t)v;
        break; }
    case 0x35: {                                                                                         // ldc1
        const uint64_t v = Rd64((uint32_t)(rsv + (uint64_t)(int64_t)simm));
        if (s_hw.FrMode(cp0Status)) s_hw.fpr[rt] = v;
        else { s_hw.fpr[rt & 30] = v & 0xFFFFFFFFull; s_hw.fpr[(rt & 30) + 1] = v >> 32; }
        break; }
    case 0x39: {                                                                                         // swc1
        Wr32((uint32_t)(rsv + (uint64_t)(int64_t)simm), (uint32_t)(s_hw.fpr[rt] & 0xFFFFFFFFu));
        break; }
    case 0x3D: {                                                                                         // sdc1
        const uint64_t v = s_hw.FrMode(cp0Status)
            ? s_hw.fpr[rt]
            : ((s_hw.fpr[rt & 30] & 0xFFFFFFFFull) | ((s_hw.fpr[(rt & 30) + 1] & 0xFFFFFFFFull) << 32));
        Wr64((uint32_t)(rsv + (uint64_t)(int64_t)simm), v);
        break; }
    case 0x30: case 0x32: case 0x33:   // ll / lwc2 / pref
    case 0x34: case 0x36:              // lld / ldc2
    case 0x38: case 0x3C:              // sc / scd
        break;

    default:
        Bad("OPCODE", instr);
        break;
    }

    gpr_[0] = 0;                                   // R1795: MIPS $zero 硬连线为 0，不可改写
    if (branch) { brTaken_ = true; brTarget_ = target; }
    else if (likely) { brNullify_ = true; }
}

// 执行一条指令 + 处理延迟槽：分支指令后面的那一条**一定**先执行，然后才跳到目标；
// Branch-Likely 未命中时取消延迟槽（pc = curPc + 8）；ERET 无延迟槽直接回 EPC。
void N64Core::ExecOne()
{
    const uint32_t curPc = pc_;
    const uint32_t instr = Fetch(curPc);
    ExecRaw(instr, curPc);
    if (brDirect_) {
        pc_ = brTarget_;
    } else if (brTaken_) {
        const uint32_t target = brTarget_;
        const uint32_t dsAddr = curPc + 4;
        const uint32_t dsInstr = Fetch(dsAddr);
        ExecRaw(dsInstr, dsAddr);      // 延迟槽里若还有分支，忽略（规范未定义）
        pc_ = target;
    } else if (brNullify_) {
        pc_ = curPc + 8;
    } else {
        pc_ = curPc + 4;
    }
    steps_++;
}
// ==================== ROM 装载 / 跑帧 / 存档 ====================

bool N64Core::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 " + path; return false; }
    std::vector<uint8_t> rom;
    uint8_t buf[65536];
    size_t got = 0;
    while ((got = fread(buf, 1, sizeof(buf), f)) > 0) rom.insert(rom.end(), buf, buf + got);
    fclose(f);
    if (rom.size() < 0x1000) { err = "ROM 太小（<4KB）"; return false; }
    // R1863: 自动识别并转正 .v64 (37 80 40 12 字节交换) 与 .n64 (40 12 37 80 小端) 为标准大端 .z64
    if (rom[0] == 0x37u && rom[1] == 0x80u && rom[2] == 0x40u && rom[3] == 0x12u) {
        for (size_t i = 0; i + 1u < rom.size(); i += 2u) std::swap(rom[i], rom[i + 1u]);
    } else if (rom[0] == 0x40u && rom[1] == 0x12u && rom[2] == 0x37u && rom[3] == 0x80u) {
        for (size_t i = 0; i + 3u < rom.size(); i += 4u) {
            std::swap(rom[i], rom[i + 3u]);
            std::swap(rom[i + 1u], rom[i + 2u]);
        }
    }
    const bool isStdN64 = (rom[0] == 0x80u && rom[1] == 0x37u && rom[2] == 0x12u && rom[3] == 0x40u);
    if (!isStdN64 && rom.size() > rdramSize_) { err = "ROM 超过 RDRAM 容量"; return false; }
    if (rom.size() > 64u * 1024u * 1024u) { err = "ROM 超过 64MB 上限"; return false; }

    romCopy_ = std::move(rom);
    Reset();
    romTitle_.assign((const char*)romCopy_.data() + 0x20, 20);
    while (!romTitle_.empty() && (romTitle_.back() == '\0' || romTitle_.back() == ' ')) romTitle_.pop_back();
    return true;
}

void N64Core::RunSteps(int n)
{
    // R1829: 展开 ExecOne 热循环并对 MIPS NOP (0x00000000) 及空延迟槽走零开销直通
    const uint8_t* const rd = rdram_;
    const uint32_t rsz = rdramSize_;
    for (int i = 0; i < n; i++) {
        if (badOps_ > 8) break;      // 连续未知指令就别再烧 CPU 了
        const uint32_t curPc = pc_;
        const uint32_t off = SegOff(curPc);
        uint32_t instr = 0;
        if (off + 3 < rsz) {
            const uint8_t* p = rd + off;
            instr = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
                    ((uint32_t)p[2] << 8) | p[3];
        }
        if (instr == 0) {
            pc_ = curPc + 4;
            steps_++;
            continue;
        }
        ExecRaw(instr, curPc);
        if (brDirect_) {
            pc_ = brTarget_;
        } else if (brTaken_) {
            const uint32_t target = brTarget_;
            const uint32_t dsAddr = curPc + 4;
            const uint32_t dsOff = SegOff(dsAddr);
            uint32_t dsInstr = 0;
            if (dsOff + 3 < rsz) {
                const uint8_t* dp = rd + dsOff;
                dsInstr = ((uint32_t)dp[0] << 24) | ((uint32_t)dp[1] << 16) |
                          ((uint32_t)dp[2] << 8) | dp[3];
            }
            if (dsInstr != 0) ExecRaw(dsInstr, dsAddr);
            pc_ = target;
        } else if (brNullify_) {
            pc_ = curPc + 8;
        } else {
            pc_ = curPc + 4;
        }
        steps_++;
    }
}

// ★ R1369：CP0 中断（此前完全没有 —— n64.cpp 里 irq/cp0/cause 计数全 0）
void N64Core::SyncCauseFromMi()
{
    // MI 的挂起位与掩码都置位的源 → Cause.IP2-IP7（bit10-15）
    const u32 active = miIntr & miIntrMask;
    u32 ip = 0;
    if (active & 0x01u) ip |= (1u << 10);   // SP
    if (active & 0x02u) ip |= (1u << 11);   // SI
    if (active & 0x04u) ip |= (1u << 12);   // AI
    if (active & 0x08u) ip |= (1u << 13);   // VI（VBlank）
    if (active & 0x10u) ip |= (1u << 14);   // PI
    if (active & 0x20u) ip |= (1u << 15);   // DP
    if (s_hw.realRomBoot && active != 0) ip |= (1u << 10);   // R1863: 真机所有 MI 源汇聚到 CPU IP2 (IM2)
    cp0Cause = (cp0Cause & ~0x0000FF00u) | ip;
}

bool N64Core::CheckInterrupt()
{
    if (!IrqPending()) return false;
    cp0Epc = pc_;                                    // 保存返回地址
    // Cause.ExcCode（bit2-6）= 0 表示中断
    cp0Cause = (cp0Cause & ~0x0000007Cu);
    cp0Status &= ~1u;                                // 进异常清 IE（真机语义：EXL 置位后不再嵌套）
    pc_ = kExcVec;
    irqTaken++;
    return true;
}

void N64Core::RunFrame()
{
    if (s_hw.realRomBoot) {
        // R1863: 真机 ROM 每帧分片执行 40 万条指令，期间周期性检查挂起中断，帧末触发 VI VBlank 中断
        for (int sl = 0; sl < 8; ++sl) {
            RunSteps(50000);
            CheckInterrupt();
        }
        MiRaise(0x08);
        CheckInterrupt();
    } else {
        RunSteps(200000);
        MiRaise(0x08);              // ★ R1369：VI（VBlank）中断挂起
        CheckInterrupt();           // 条件满足则取异常
    }
    if (s_hw.realRomBoot && s_hw.viTouched) {
        const uint32_t fmt = s_hw.viStatus & 3u;
        const uint32_t base = SegOff(s_hw.viOrigin ? s_hw.viOrigin : fbAddr_);
        const uint32_t srcW = (s_hw.viWidth >= 64u && s_hw.viWidth <= 1024u) ? s_hw.viWidth : kScreenW;
        const uint32_t srcH = (srcW >= 512u) ? 480u : 240u;
        if (fmt == 3u) {
            // 32bpp RGBA8888 → RGB565
            for (uint32_t y = 0; y < kScreenH; ++y) {
                const uint32_t sy = y * srcH / kScreenH;
                for (uint32_t x = 0; x < kScreenW; ++x) {
                    const uint32_t sx = x * srcW / kScreenW;
                    const uint32_t off = base + (sy * srcW + sx) * 4u;
                    if (off + 3u >= rdramSize_) { fb_[y * kScreenW + x] = 0; continue; }
                    const uint32_t r = rdram_[off + 0] >> 3;
                    const uint32_t g = rdram_[off + 1] >> 2;
                    const uint32_t b = rdram_[off + 2] >> 3;
                    fb_[y * kScreenW + x] = (uint16_t)((r << 11) | (g << 5) | b);
                }
            }
            return;
        }
        if (fmt == 2u) {
            // 16bpp RGBA5551 → RGB565
            for (uint32_t y = 0; y < kScreenH; ++y) {
                const uint32_t sy = y * srcH / kScreenH;
                for (uint32_t x = 0; x < kScreenW; ++x) {
                    const uint32_t sx = x * srcW / kScreenW;
                    const uint32_t off = base + (sy * srcW + sx) * 2u;
                    if (off + 1u >= rdramSize_) { fb_[y * kScreenW + x] = 0; continue; }
                    const uint16_t c = (uint16_t)((rdram_[off] << 8) | rdram_[off + 1u]);
                    const uint32_t r = (c >> 11) & 0x1F;
                    const uint32_t g = (c >> 6) & 0x1F;
                    const uint32_t b = (c >> 1) & 0x1F;
                    fb_[y * kScreenW + x] = (uint16_t)((r << 11) | (((g << 1) | (g >> 4)) << 5) | b);
                }
            }
            return;
        }
        if (fmt == 0u) {
            std::fill(fb_.begin(), fb_.end(), 0);
            return;
        }
    }
    // 颜色缓冲是 RGBA5551，显示用 RGB565
    // 注意字节序：RDRAM 是**大端**（PutPixel 也按大端写），所以这里必须手动拼，
    // 不能直接 reinterpret_cast<uint16_t*> 读（x86 是小端，读出来高低字节会反，
    // 现象是"颜色整体偏绿"——本轮就踩过）。
    const uint8_t* sp = rdram_ + SegOff(fbAddr_);
    for (uint32_t i = 0; i < kScreenW * kScreenH; i++) {
        const uint16_t c = (uint16_t)((sp[i * 2] << 8) | sp[i * 2 + 1]);
        const uint32_t r = (c >> 11) & 0x1F;
        const uint32_t g = (c >> 6) & 0x1F;
        const uint32_t b = (c >> 1) & 0x1F;
        fb_[i] = (uint16_t)((r << 11) | (((g << 1) | (g >> 4)) << 5) | b);
    }
}

// R1239: 存档头长度 = magic(4) + pc(4) + steps(4)。两边必须用同一个常量，
// 否则就会重演本轮修掉的 bug（写 12、读却要求 16）。
static const size_t kN64Hdr = 12;
static const size_t kN64Regs = 32 * 8;      // 32 个 GPR
static const size_t kN64Hilo = 8;           // hi_ + lo_

bool N64Core::SaveState(std::vector<u8>& out)
{
    out.clear();
    auto put32 = [&](uint32_t v) {
        out.push_back((u8)v); out.push_back((u8)(v >> 8));
        out.push_back((u8)(v >> 16)); out.push_back((u8)(v >> 24));
    };
    put32(0x4E363453u);                 // "N64S"
    put32(pc_);
    put32((uint32_t)steps_);
    for (int i = 0; i < 32; i++) {
        const uint64_t v = gpr_[i];
        put32((uint32_t)v);
        put32((uint32_t)(v >> 32));
    }
    put32(hi_);
    put32(lo_);
    out.insert(out.end(), rdram_, rdram_ + rdramSize_);
    return true;
}

bool N64Core::LoadState(const std::vector<u8>& in)
{
    // R1239: 精确匹配（原来写 16，比实际多 4 字节，导致拒绝自己的存档）
    const size_t need = kN64Hdr + kN64Regs + kN64Hilo + rdramSize_;
    if (in.size() != need) return false;
    size_t p = 0;
    auto get32 = [&]() -> uint32_t {
        const uint32_t v = (uint32_t)in[p] | ((uint32_t)in[p + 1] << 8) |
                           ((uint32_t)in[p + 2] << 16) | ((uint32_t)in[p + 3] << 24);
        p += 4;
        return v;
    };
    if (get32() != 0x4E363453u) return false;
    pc_ = get32();
    steps_ = (int64_t)get32();
    for (int i = 0; i < 32; i++) {
        const uint64_t lo = get32();
        const uint64_t hi = get32();
        gpr_[i] = lo | (hi << 32);
    }
    hi_ = get32();
    lo_ = get32();
    memcpy(rdram_, in.data() + p, rdramSize_);
    return true;
}
// ==================== ★ 第 160 轮：RDP 最小光栅化 ====================
//   口径（**必须如实说明**）：本轮只实现真 RDP 里最"可控"的三条命令
//     · 0xFF SET_COLOR_IMAGE（设颜色缓冲地址）
//     · 0xF7 SET_FILL_COLOR（设填充色，RGBA5551）
//     · 0xF6 FILL_RECT（填充矩形）
//   外加一条**本项目自定义**的三角形命令 0xD1（真 RDP 三角形是变长位域 +
//   多套 flags，本轮先做平坦着色三角形把"三角形能画出来"这件事立起来）。
//   未识别命令一律计数并停下（不猜长度 —— 猜错会整条显示列表错位）。

void N64Core::PutPixel(int x, int y, uint32_t c5551)
{
    if (x < 0 || y < 0 || x >= (int)kScreenW || y >= (int)kScreenH) return;
    const uint32_t off = SegOff(fbAddr_) + (uint32_t)((y * (int)kScreenW + x) * 2);
    if (off + 1 >= rdramSize_) return;
    rdram_[off] = (u8)(c5551 >> 8);
    rdram_[off + 1] = (u8)c5551;
}

void N64Core::RdpFill(int x0, int y0, int x1, int y1, uint32_t c5551)
{
    if (x1 < x0) { const int t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { const int t = y0; y0 = y1; y1 = t; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= (int)kScreenW) x1 = (int)kScreenW - 1;
    if (y1 >= (int)kScreenH) y1 = (int)kScreenH - 1;
    if (x0 > x1 || y0 > y1) return;
    const uint32_t fbBase = SegOff(fbAddr_);
    const u8 hi = (u8)(c5551 >> 8), lo = (u8)c5551;
    for (int y = y0; y <= y1; y++) {
        const uint32_t rowOff = fbBase + (uint32_t)(y * (int)kScreenW + x0) * 2u;
        const int span = x1 - x0 + 1;
        if (rowOff + (uint32_t)span * 2u <= rdramSize_) {
            u8* dst = rdram_ + rowOff;
            for (int i = 0; i < span; i++) {
                dst[i * 2] = hi;
                dst[i * 2 + 1] = lo;
            }
        } else {
            for (int x = x0; x <= x1; x++) PutPixel(x, y, c5551);
        }
    }
}

// ★ 第 451 轮：TEXRECT —— 真 0xE4 的**字段布局**（X0/Y0/X1/Y1 + S0/T0/S1/T1 16.16），
//   但纹理源简化成"0xD3 给地址与行宽、16bpp 直取"，不含 tile/TMEM/调色板/滤波。
//   为什么这样拆：真机的 tile 状态（SETTILE 8 字 + 描述符在 DRAM）是另一个大件；
//   先把"矩形能贴图、UV 会对"这件事立起来，下一轮再做 CI4/CI8 调色板。
// ★ 第 457 轮：5551 调制（逐通道 a*b/31、a*b/63）—— 组合器最常用的那种"乘法"。
//   单独写成纯函数，考卷可以直接断言（不用画画）。
// ★ 第 461 轮：alpha 通道。5551 只有一个 alpha 位，所以"相乘"退化成**与运算**：
//   只有纹理与常量都"不透明"时结果才不透明。mul=false 时直接透传纹理 alpha。
uint16_t N64Core::CombineAlpha(uint16_t texel, uint16_t prim, bool mul)
{
    const uint16_t a = (uint16_t)(texel & 0x8000u);
    if (!mul) return a;
    return (uint16_t)((a && (prim & 0x8000u)) ? 0x8000u : 0u);
}

uint16_t N64Core::Modulate5551(uint16_t a, uint16_t b)
{
    const int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
    const int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
    const int r = ar * br / 31, g = ag * bg / 63, bl = ab * bb / 31;
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

void N64Core::RdpTexRect(int x0, int y0, int x1, int y1, int s0, int t0, int s1, int t1)
{
    if (x1 < x0) { const int t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { const int t = y0; y0 = y1; y1 = t; }
    const int w = x1 - x0, hgt = y1 - y0;
    // 注意：w/hgt 是**跨度**（1 像素宽的矩形 w=0），所以只能拒绝负数
    if (w < 0 || hgt < 0 || texW_ <= 0) return;
    const uint32_t base = SegOff(texAddr_);
    texRectCount_++;
    for (int y = 0; y <= hgt; y++) {
        const int v = hgt ? t0 + (t1 - t0) * y / hgt : t0;   // 整数最近邻（不做小数 UV）
        for (int x = 0; x <= w; x++) {
            const int u = w ? s0 + (s1 - s0) * x / w : s0;
            if (u < 0 || v < 0) continue;
            // ★ 第 452 轮：按 texFmt_ 取色 —— 0=16bpp 直取、1=CI4（每字节两个索引）、2=CI8
            uint32_t idxPos = 0, off = 0;
            int palIdx = 0;
            if (texFmt_ == 0) {
                off = base + (uint32_t)((v * texW_ + u) * 2);
                if (off + 1 >= rdramSize_) continue;
                uint16_t t16 = (uint16_t)(((uint32_t)rdram_[off] << 8) | rdram_[off + 1]);
                if (combMode_ == 1) t16 = Modulate5551(t16, (uint16_t)primColor_);
                t16 = (uint16_t)((t16 & 0x7FFFu) | CombineAlpha(t16, (uint16_t)primColor_, alphaMode_ == 1));
                PutPixel(x0 + x, y0 + y, t16);
                continue;
            }
            if (texFmt_ == 1) {                    // CI4：u/2 字节，偶数像素取高半字节
                idxPos = base + (uint32_t)(v * ((texW_ + 1) / 2) + (u >> 1));
                if (idxPos >= rdramSize_) continue;
                const uint8_t b8 = rdram_[idxPos];
                palIdx = ((u & 1) == 0) ? ((b8 >> 4) & 0xF) : (b8 & 0xF);
            } else {                               // CI8
                idxPos = base + (uint32_t)(v * texW_ + u);
                if (idxPos >= rdramSize_) continue;
                palIdx = rdram_[idxPos];
            }
            const uint32_t tOff = SegOff(tlutAddr_) + (uint32_t)(palIdx * 2);
            if (tOff + 1 >= rdramSize_) continue;
            uint16_t texel = (uint16_t)(((uint32_t)rdram_[tOff] << 8) | rdram_[tOff + 1]);
            // ★ 第 457/461 轮：组合器 —— RGB 调制 + alpha 通道
            if (combMode_ == 1) texel = Modulate5551(texel, (uint16_t)primColor_);
            texel = (uint16_t)((texel & 0x7FFFu) | CombineAlpha(texel, (uint16_t)primColor_, alphaMode_ == 1));
            PutPixel(x0 + x, y0 + y, texel);
        }
    }
}

void N64Core::RdpTri(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t c)
{
    // ========================================================================
    // R1343: 边界函数 + top-left 规则（替换原来的"扫描线 + 整数除法"）
    //   旧实现四个实测缺陷：退化三角形会画线、水平顶边画不出来、
    //   每行多 1px（RdpFill 两端都含）、共享对角线被画两次。
    // ========================================================================
    // 有向面积 ×2；为 0 ⇒ 退化，直接丢弃（真 RDP 也不画）
    const long long area = (long long)(x1 - x0) * (long long)(y2 - y0)
                         - (long long)(x2 - x0) * (long long)(y1 - y0);
    if (area == 0) return;
    if (area < 0) { std::swap(x1, x2); std::swap(y1, y2); }   // 统一成同一缠绕

    const int minX = std::max(s_hw.scisX0, std::min(x0, std::min(x1, x2)));
    const int maxX = std::min(std::min((int)kScreenW - 1, s_hw.scisX1 - 1), std::max(x0, std::max(x1, x2)));
    const int minY = std::max(s_hw.scisY0, std::min(y0, std::min(y1, y2)));
    const int maxY = std::min(std::min((int)kScreenH - 1, s_hw.scisY1 - 1), std::max(y0, std::max(y1, y2)));

    // 边界函数：采样点 = 像素中心 (x+0.5, y+0.5)，两边同乘 2 保持整数
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> long long {
        return (long long)(bx - ax) * (2LL * py + 1 - 2LL * ay)
             - (long long)(by - ay) * (2LL * px + 1 - 2LL * ax);
    };
    // top-left 规则：共享边只归一个三角形
    auto isTopLeft = [](int ax, int ay, int bx, int by) -> bool {
        const int dx = bx - ax, dy = by - ay;
        return (dy > 0) || (dy == 0 && dx < 0);
    };
    const bool tl0 = isTopLeft(x0, y0, x1, y1);
    const bool tl1 = isTopLeft(x1, y1, x2, y2);
    const bool tl2 = isTopLeft(x2, y2, x0, y0);

    // R1829: 增量边函数步进（逐位等价原 edge()）+ 直接行写 RDRAM
    const long long dx0 = -2LL * (y1 - y0), dy0 = 2LL * (x1 - x0);
    const long long dx1 = -2LL * (y2 - y1), dy1 = 2LL * (x2 - x1);
    const long long dx2 = -2LL * (y0 - y2), dy2 = 2LL * (x0 - x2);
    long long rowE0 = edge(x0, y0, x1, y1, minX, minY);
    long long rowE1 = edge(x1, y1, x2, y2, minX, minY);
    long long rowE2 = edge(x2, y2, x0, y0, minX, minY);
    const uint32_t fbBase = SegOff(fbAddr_);
    const u8 hi = (u8)(c >> 8), lo = (u8)c;

    for (int y = minY; y <= maxY; y++) {
        long long e0 = rowE0, e1 = rowE1, e2 = rowE2;
        const uint32_t rowBase = fbBase + (uint32_t)(y * (int)kScreenW) * 2u;
        for (int x = minX; x <= maxX; x++) {
            if (e0 >= 0 && e1 >= 0 && e2 >= 0 &&
                (e0 != 0 || tl0) && (e1 != 0 || tl1) && (e2 != 0 || tl2)) {
                const uint32_t off = rowBase + (uint32_t)x * 2u;
                if (off + 1 < rdramSize_) {
                    rdram_[off] = hi;
                    rdram_[off + 1] = lo;
                }
            }
            e0 += dx0; e1 += dx1; e2 += dx2;
        }
        rowE0 += dy0; rowE1 += dy1; rowE2 += dy2;
    }
}

// ============================================================================
// R1248: AI DMA —— 把 RDRAM 里的 PCM 搬进输出环
//   N64 的音频不做合成：程序自己算好 PCM 放进 RDRAM，再让 AI 取走。
//   所以"能取到样本"就等于"整条链路通"。
// ============================================================================
void N64Core::AiDma()
{
    if (aiLen == 0) return;
    const u32 addr = aiDramAddr & 0x00FFFFFEu;
    const u32 len = aiLen & 0x0003FFF0u;          // 16 字节对齐，上限 16KB
    if (len == 0) return;

    aiStatus |= 1u;                                // DMA 忙（真实硬件行为）
    const int pairs = (int)(len / 4);              // 16 位立体声 = 4 字节/对
    for (int i = 0; i < pairs; i++) {
        const u32 a = addr + (u32)(i * 4);
        if ((size_t)a + 3 >= sizeof(rdram_)) break;
        const short l = (short)(rdram_[a] | (rdram_[a + 1] << 8));
        const short r = (short)(rdram_[a + 2] | (rdram_[a + 3] << 8));
        aiOut[aiW * 2] = l;
        aiOut[aiW * 2 + 1] = r;
        aiW = (aiW + 1) & 8191;
        if (aiW == aiR) aiR = (aiR + 1) & 8191;    // 满则丢旧
    }
    aiStatus &= ~1u;                               // 搬完清忙
}

int N64Core::PopOut(int maxPairs, short* dst)
{
    if (!dst || maxPairs <= 0) return 0;
    int n = 0;
    while (aiR != aiW && n < maxPairs) {
        dst[n * 2] = aiOut[aiR * 2];
        dst[n * 2 + 1] = aiOut[aiR * 2 + 1];
        aiR = (aiR + 1) & 8191;
        n++;
    }
    return n;
}


void N64Core::RdpProcess()
{
    rdpCmds_ = 0;
    uint32_t p = rdpStart_ & ~7u;
    const uint32_t end = rdpEnd_;
    int guard = 0;
    while (p + 8 <= end && guard++ < 100000) {
        const uint32_t w0 = Rd32(0x80000000u | p);
        const uint32_t w1 = Rd32(0x80000000u | (p + 4));
        const uint32_t op = w0 >> 24;
        rdpCmds_++;
        switch (op) {
        case 0xFF:                        // SET_COLOR_IMAGE
            fbAddr_ = w1 & 0x00FFFFFFu;
            p += 8;
            break;
        case 0xFE:                        // SET_Z_IMAGE (16-bit 硬件 Z-Buffer 基址)
            s_hw.zBufAddr = w1 & 0x00FFFFFFu;
            p += 8;
            break;
        case 0xFD: {                      // SET_TEX_IMAGE (fmt[23:21], size[20:19], width[9:0]+1, addr=w1)
            const uint32_t fmt = (w0 >> 21) & 7u;
            const uint32_t siz = (w0 >> 19) & 3u;
            texAddr_ = w1 & 0x00FFFFFFu;
            texW_ = (int)(w0 & 0x3FFu) + 1;
            if (fmt == 2u) texFmt_ = (siz == 0u) ? 1 : 2; // CI4 / CI8
            else texFmt_ = 0;                              // RGBA5551
            p += 8;
            break; }
        case 0xF8:                        // SET_FOG_COLOR
            s_hw.fogColor = w1;
            p += 8;
            break;
        case 0xFB:                        // SET_ENV_COLOR
            s_hw.envColor = w1;
            p += 8;
            break;
        case 0xED: {                      // SET_SCISSOR (10.2 定点坐标)
            s_hw.scisX0 = std::clamp((int)((w0 >> 14) & 0x3FFu), 0, (int)kScreenW);
            s_hw.scisY0 = std::clamp((int)((w0 >> 2) & 0x3FFu), 0, (int)kScreenH);
            s_hw.scisX1 = std::clamp((int)((w1 >> 14) & 0x3FFu), 0, (int)kScreenW);
            s_hw.scisY1 = std::clamp((int)((w1 >> 2) & 0x3FFu), 0, (int)kScreenH);
            p += 8;
            break; }
        case 0xF5:                        // SET_TILE (记录无误)
        case 0xF2:                        // SET_TILE_SIZE
        case 0xF3:                        // LOAD_BLOCK
        case 0xF4:                        // LOAD_TILE
            p += 8;
            break;
        case 0xF0:                        // LOAD_TLUT
            tlutAddr_ = texAddr_;
            p += 8;
            break;
        case 0xD2: {                      // Step 3: 3D Gouraud + 16-bit Z-Buffer + 纹理三角形（10 字：3 顶点 × (xy, z_c5551, uv)）
            // 布局：w0=[0xD2, flags(bit0=texEn)], w1=v0.xy, w2=v0.z16<<16|c0, w3=v0.uv,
            //       w4=v1.xy, w5=v1.z16<<16|c1, w6=v1.uv, w7=v2.xy, w8=v2.z16<<16|c2, w9=v2.uv
            const bool texEn = (w0 & 1u) != 0u;
            const uint32_t w2 = Rd32(0x80000000u | (p + 8));
            const uint32_t w3 = Rd32(0x80000000u | (p + 12));
            const uint32_t w4 = Rd32(0x80000000u | (p + 16));
            const uint32_t w5 = Rd32(0x80000000u | (p + 20));
            const uint32_t w6 = Rd32(0x80000000u | (p + 24));
            const uint32_t w7 = Rd32(0x80000000u | (p + 28));
            const uint32_t w8 = Rd32(0x80000000u | (p + 32));
            const uint32_t w9 = Rd32(0x80000000u | (p + 36));
            struct V3 { float x, y, z, r, g, b, u, v; };
            auto unpackV = [](uint32_t xy, uint32_t zc, uint32_t uv) -> V3 {
                const uint16_t c = (uint16_t)(zc & 0xFFFFu);
                return { (float)(int16_t)(xy >> 16), (float)(int16_t)(xy & 0xFFFFu),
                         (float)((zc >> 16) & 0xFFFFu),
                         (float)((c >> 11) & 31u), (float)((c >> 6) & 31u), (float)((c >> 1) & 31u),
                         (float)(int16_t)(uv >> 16), (float)(int16_t)(uv & 0xFFFFu) };
            };
            V3 v0 = unpackV(w1, w2, w3), v1 = unpackV(w4, w5, w6), v2 = unpackV(w7, w8, w9);
            const float area = (v1.x - v0.x) * (v2.y - v0.y) - (v1.y - v0.y) * (v2.x - v0.x);
            if (std::fabs(area) >= 0.001f) {
                const float invA = 1.0f / area;
                const int xMin = std::max(s_hw.scisX0, (int)std::floor(std::min({ v0.x, v1.x, v2.x })));
                const int xMax = std::min(std::min((int)kScreenW - 1, s_hw.scisX1 - 1), (int)std::ceil(std::max({ v0.x, v1.x, v2.x })));
                const int yMin = std::max(s_hw.scisY0, (int)std::floor(std::min({ v0.y, v1.y, v2.y })));
                const int yMax = std::min(std::min((int)kScreenH - 1, s_hw.scisY1 - 1), (int)std::ceil(std::max({ v0.y, v1.y, v2.y })));
                const uint32_t fbBase = SegOff(fbAddr_);
                const uint32_t zBase  = SegOff(s_hw.zBufAddr);
                const uint32_t tBase  = SegOff(texAddr_);
                for (int y = yMin; y <= yMax; ++y) {
                    const float py = (float)y + 0.5f;
                    for (int x = xMin; x <= xMax; ++x) {
                        const float px = (float)x + 0.5f;
                        const float b0 = ((v1.x - px) * (v2.y - py) - (v1.y - py) * (v2.x - px)) * invA;
                        const float b1 = ((v2.x - px) * (v0.y - py) - (v2.y - py) * (v0.x - px)) * invA;
                        const float b2 = 1.0f - b0 - b1;
                        if (b0 < -0.0001f || b1 < -0.0001f || b2 < -0.0001f) continue;
                        const uint16_t z16 = (uint16_t)std::clamp((int)(v0.z * b0 + v1.z * b1 + v2.z * b2), 0, 65535);
                        if (s_hw.zCompareEn && zBase != 0u) {
                            const uint32_t zOff = zBase + (uint32_t)(y * (int)kScreenW + x) * 2u;
                            if (zOff + 1u < rdramSize_) {
                                const uint16_t curZ = (uint16_t)(((uint16_t)rdram_[zOff] << 8) | rdram_[zOff + 1u]);
                                if (z16 > curZ) continue;
                                if (s_hw.zUpdateEn) {
                                    rdram_[zOff] = (u8)(z16 >> 8);
                                    rdram_[zOff + 1u] = (u8)z16;
                                }
                            }
                        }
                        int r = std::clamp((int)(v0.r * b0 + v1.r * b1 + v2.r * b2 + 0.5f), 0, 31);
                        int g = std::clamp((int)(v0.g * b0 + v1.g * b1 + v2.g * b2 + 0.5f), 0, 31);
                        int b = std::clamp((int)(v0.b * b0 + v1.b * b1 + v2.b * b2 + 0.5f), 0, 31);
                        uint16_t outC = (uint16_t)((r << 11) | (g << 6) | (b << 1) | 1u);
                        if (texEn && texW_ > 0) {
                            const int tu = std::max(0, (int)(v0.u * b0 + v1.u * b1 + v2.u * b2));
                            const int tv = std::max(0, (int)(v0.v * b0 + v1.v * b1 + v2.v * b2));
                            uint16_t texel = 0xFFFFu;
                            if (texFmt_ == 0) {
                                const uint32_t to = tBase + (uint32_t)(tv * texW_ + tu) * 2u;
                                if (to + 1u < rdramSize_) texel = (uint16_t)(((uint16_t)rdram_[to] << 8) | rdram_[to + 1u]);
                            } else if (texFmt_ == 2) {
                                const uint32_t io = tBase + (uint32_t)(tv * texW_ + tu);
                                if (io < rdramSize_) {
                                    const uint32_t to = SegOff(tlutAddr_) + (uint32_t)rdram_[io] * 2u;
                                    if (to + 1u < rdramSize_) texel = (uint16_t)(((uint16_t)rdram_[to] << 8) | rdram_[to + 1u]);
                                }
                            }
                            if (combMode_ == 1) {
                                const int tr = (texel >> 11) & 31, tg = (texel >> 6) & 31, tb = (texel >> 1) & 31;
                                outC = (uint16_t)((((tr * r) / 31) << 11) | (((tg * g) / 31) << 6) | (((tb * b) / 31) << 1) | (texel & 1u));
                            } else {
                                outC = texel;
                            }
                        }
                        const uint32_t off = fbBase + (uint32_t)(y * (int)kScreenW + x) * 2u;
                        if (off + 1u < rdramSize_) {
                            rdram_[off] = (u8)(outC >> 8);
                            rdram_[off + 1u] = (u8)outC;
                        }
                    }
                }
            }
            p += 40;
            break; }
        case 0xF7:                        // SET_FILL_COLOR
            fillColor_ = (w1 >> 16) & 0xFFFFu;
            p += 8;
            break;
        case 0xF6: {                      // FILL_RECT
            const uint32_t w2 = Rd32(0x80000000u | (p + 8));
            const int x1 = (int)((w0 >> 14) & 0x3FF);
            const int y1 = (int)((w0 >> 2) & 0xFFF);
            const int x0 = (int)((w1 >> 14) & 0x3FF);
            const int y0 = (int)((w1 >> 2) & 0xFFF);
            RdpFill(x0, y0, x1, y1, fillColor_);
            p += 8;              // FILL_RECT 只有两个字（w0 坐标+尺寸、w1 原点）
            (void)w2;
            break; }
        case 0xD1: {                      // TRI（本项目自定义：5 个字）
            const uint32_t w2 = Rd32(0x80000000u | (p + 8));
            const uint32_t w3 = Rd32(0x80000000u | (p + 12));
            const uint32_t w4 = Rd32(0x80000000u | (p + 16));
            RdpTri((int)(w1 >> 16), (int)(w1 & 0xFFFF),
                   (int)(w2 >> 16), (int)(w2 & 0xFFFF),
                   (int)(w3 >> 16), (int)(w3 & 0xFFFF),
                   w4 & 0xFFFFu);
            p += 20;
            break; }
        case 0xD3: {                      // TEXSRC（本项目命令）：w1=纹理地址，w2=行宽（像素）
            texAddr_ = w1;
            const uint32_t w2t = Rd32(0x80000000u | (p + 8));
            texW_ = (int)(w2t & 0xFFFF);
            texFmt_ = (int)((w2t >> 16) & 0xFF);      // ★ 第 452 轮：0/1/2 = 16bpp/CI4/CI8
            p += 16;
            break; }
        case 0xE4: {                      // ★ 第 451 轮：TEXRECT（真字段布局，16bpp 直取）
            const uint32_t w2 = Rd32(0x80000000u | (p + 8));
            const uint32_t w3 = Rd32(0x80000000u | (p + 12));
            const int x0 = (int)((w0 >> 12) & 0x3FF), y0 = (int)(w0 & 0xFFF);
            const int x1 = (int)((w1 >> 12) & 0x3FF), y1 = (int)(w1 & 0xFFF);
            const int s0 = (int)((w2 >> 16) & 0xFFFF), t0 = (int)(w2 & 0xFFFF);
            const int s1 = (int)((w3 >> 16) & 0xFFFF), t1 = (int)(w3 & 0xFFFF);
            RdpTexRect(x0, y0, x1, y1, s0, t0, s1, t1);
            p += 16;
            break; }
        case 0xD4: {                      // ★ 第 452 轮：TLUT（本项目命令）w1=调色板地址
            tlutAddr_ = w1;
            p += 8;
            break; }
        case 0xFA: {                      // ★ 第 457 轮：SETPRIMCOLOR（w1 低 16 位 = 5551）
            primColor_ = (w1 & 0xFFFFu) | 0x00010000u;
            p += 8;
            break; }
        case 0xFC: {                      // ★ 第 457 轮：SETCOMBINE（只认 TEXEL0 × PRIMITIVE）
            const uint32_t w2 = Rd32(0x80000000u | (p + 8));
            const uint32_t muxA = (w1 >> 20) & 0xF, muxB = (w1 >> 16) & 0xF;
            const uint32_t muxC = (w1 >> 12) & 0xF, muxD = (w1 >> 8) & 0xF;
            const bool isMod = (muxA == 0 /*TEXEL0*/ && muxB == 6 /*PRIMITIVE*/ &&
                                muxC == 15 /*0（mux 字段只有 4 位，0xF 表示常量 0）*/ &&
                                muxD == 15);
            combMode_ = isMod ? 1 : 0;
            if (!isMod) combUnsupported_++;
            // ★ 第 461 轮：alpha mux（Aa/Ab/Ad 各 3 位，在低 8 位里）
            // alpha mux 布局：Aa=位5-7、Ab=位2-4（各 3 位）、Ad=位0-1（2 位，常量 0 = 3）
            const uint32_t aA = (w1 >> 5) & 0x7, aB = (w1 >> 2) & 0x7, aD = w1 & 0x3;
            alphaMode_ = (aA == 0 /*TEXEL0*/ && aB == 6 /*PRIMITIVE*/ && aD == 3 /*0*/) ? 1 : 0;
            if (w2 != 0) cycle1Count_++;          // 第二周期只计数（不做混色）
            p += 16;
            break; }
        case 0xEF:                        // SET_OTHER_MODES (bit4=Z_CMP, bit5=Z_UPD)
            s_hw.zCompareEn = (w1 & 0x0010u) != 0u;
            s_hw.zUpdateEn  = (w1 & 0x0020u) != 0u;
            p += 8;
            break;
        case 0xE7: case 0xE8: case 0xE9:  // 同步类，1 个字
            p += 8;
            break;
        default:
            rdpBad_++;
            if (lastRdpBad_.empty()) {
                char buf[96];
                snprintf(buf, sizeof(buf), "未知 RDP 命令 0x%02X（偏移 0x%X）", op, p);
                lastRdpBad_ = buf;
            }
            return;                       // 不再往下解（长度不可知）
        }
    }
}

uint16_t N64Core::FbPixel(int x, int y) const
{
    if (x < 0 || y < 0 || x >= (int)kScreenW || y >= (int)kScreenH) return 0;
    const size_t off = SegOff(fbAddr_) + (size_t)((y * (int)kScreenW + x) * 2);
    if (off + 1 >= rdramSize_) return 0;
    return (uint16_t)(((uint16_t)rdram_[off] << 8) | rdram_[off + 1]);
}

uint16_t* N64Core::FbPtr()
{
    return reinterpret_cast<uint16_t*>(rdram_ + SegOff(fbAddr_));
}
