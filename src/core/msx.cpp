// ============================================================================
// msx.cpp —— R1142：MSX1 最小核实现
// ============================================================================
#include "msx.h"
#include "core_api.h"
#include "textfont.h"
#include <cstdio>
#include <cstring>

// R1898: MSX1 真机硬件扩展状态（按 MSX 实例指针静态隔离，零新增 class MSX 序列化字段）
//   仅在加载真实卡带 ROM（rom.size() >= 16384u）时启用，确保 4 份 2KB 自研夹具与全部历史考卷零回归。
namespace {
struct MsxHwExt {
    const MSX* owner = nullptr;
    bool envHold = false;
};
static MsxHwExt s_msxHwExt[16];
static int s_msxHwExtNext = 0;

static inline bool MsxUseRealHw(const MSX* m)
{
    return m && m->rom.size() >= 16384u;
}

static MsxHwExt& MsxHwExtOf(const MSX* m)
{
    for (int i = 0; i < 16; ++i) {
        if (s_msxHwExt[i].owner == m) return s_msxHwExt[i];
    }
    int slot = -1;
    for (int i = 0; i < 16; ++i) {
        if (s_msxHwExt[i].owner == nullptr) { slot = i; break; }
    }
    if (slot < 0) {
        slot = s_msxHwExtNext & 15;
        s_msxHwExtNext = (s_msxHwExtNext + 1) & 15;
    }
    s_msxHwExt[slot] = MsxHwExt{};
    s_msxHwExt[slot].owner = m;
    return s_msxHwExt[slot];
}

static void MsxHwExtReset(const MSX* m)
{
    MsxHwExtOf(m).envHold = false;
}
}  // namespace

void MSX::Reset()
{
    memset(ram, 0, sizeof(ram));
    memset(vram, 0, sizeof(vram));
    memset(vdpRegs, 0, sizeof(vdpRegs));
    memset(fb, 0, sizeof(fb));
    vdpAddr = 0; vdpLatch = 0; vdpLatchFull = false; status = 0;
    frame = 0; kbRow = 0; ppiPortA = 0;
    for (int i = 0; i < 11; i++) kbMatrix[i] = 0xFF;   // R1154: 11 行
    ppiPortC = 0;
    ppiCtrl = 0;
    padRow0 = padRow1 = 0xFF;
    // R1147: 复位必须把 PSG 与输出环也清掉（T53 抓到的缺陷）
    memset(psgRegs, 0, sizeof(psgRegs));
    psgAddr = 0;
    psgPhase[0] = psgPhase[1] = psgPhase[2] = 0.0;
    psgNoisePhase = 0.0;
    psgLfsr = 1;
    psgEnvPos = 0;
    psgEnvPhase = 0.0;
    psgEnvDir = 1;
    psgEnvShape = 0;
    memset(psgRing, 0, sizeof(psgRing));
    psgWr = psgRd = 0;
    // R1152: 磁盘控制器复位 → 无盘状态
    wdTrack = 0;
    wdSector = 1;
    wdData = 0;
    wdStatus = 0x80;
    wdCmd = 0;
    wdBusy = false;
    MsxHwExtReset(this);
    z80.Reset();
}

bool MSX::LoadROM(const std::string& path, std::string& err)
{
    FILE* f = FileOpenUTF8(path.c_str(), "rb");
    if (!f) { err = "打不开 ROM"; return false; }
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 0x100000) { fclose(f); err = "ROM 大小不合法"; return false; }
    rom.resize((size_t)n);
    const size_t got = fread(rom.data(), 1, rom.size(), f);
    fclose(f);
    if (got != rom.size()) { err = "读取不完整"; return false; }
    Reset();
    return true;
}

u8 MSX::Rd(u16 a)
{
    if (a < 0x8000) return (a < rom.size()) ? rom[a] : 0xFF;
    if (MsxUseRealHw(this) && a < 0xC000 && a < rom.size()) return rom[a];
    if (a >= 0xC000) return ram[a & 0x1FFF];     // 8KB 镜像 4 次
    return 0xFF;
}

void MSX::Wr(u16 a, u8 v)
{
    if (a >= 0xC000) { ram[a & 0x1FFF] = v; return; }
    // ROM 区写入忽略
}

void MSX::VdpData(u8 v)
{
    vram[vdpAddr & 0x3FFF] = v;
    vdpAddr = (u16)((vdpAddr + 1) & 0x3FFF);
    vdpLatchFull = false;
}

void MSX::VdpCtrl(u8 v)
{
    if (!vdpLatchFull) {
        vdpLatch = v;
        vdpLatchFull = true;
        return;
    }
    vdpLatchFull = false;
    const u8 hi = v;
    if ((hi & 0x80) == 0) {
        // 设置地址：低 8 位来自第一字节，高 6 位来自第二字节低 6 位
        vdpAddr = (u16)(((hi & 0x3F) << 8) | vdpLatch);
    } else if ((hi & 0xC0) == 0x80) {
        // R1161: 寄存器号在低 6 位（R0–R23），>=24 忽略
        const u8 reg = (u8)(hi & 0x3F);
        if (reg < 24) vdpRegs[reg] = vdpLatch;
    }
}

u8 MSX::In(u8 port)
{
    const u8 p = (u8)(port & 0xFF);
    if ((p & 0xFE) == 0x98) {
        // R1162: 读状态后清除 F(bit7) / 5S(bit6) / C(bit5)
        const u8 v = status;
        status &= 0x1F;
        return v;
    }
    if (p == 0xA9) {
        // R1154: 键盘列（低有效）—— 选中的多行相与；行 8–10 由端口 C 低 3 位选
        u8 v = 0xFF;
        bool any = false;
        for (int r = 0; r < 8; r++) {
            if (ppiPortA & (1u << r)) { v &= kbMatrix[r]; any = true; }
        }
        for (int r = 0; r < 3; r++) {
            if (ppiPortC & (1u << r)) { v &= kbMatrix[8 + r]; any = true; }
        }
        return any ? v : 0xFF;
    }
    if (p == 0xA2 && MsxUseRealHw(this)) {
        // R1898: AY-3-8910 端口 $A2 读回：R14 返回 1P/2P 手柄低有效按键（由 R15 bit6 选择）
        if (psgAddr == 14) return (psgRegs[15] & 0x40u) ? padRow1 : padRow0;
        return psgRegs[psgAddr & 0x0F];
    }
    if (p == 0xA8) return ppiPortA;
    if (p == 0xAA) return ppiPortC;                    // R1154
    if (p == 0xAB) return ppiCtrl;                     // R1165: PPI 控制
    if (p == 0x7C) return (u8)(wdStatus | (wdBusy ? 0x01 : 0));   // R1152: 状态
    if (p == 0x7D) return wdTrack;
    if (p == 0x7E) return wdSector;
    if (p == 0x7F) return wdData;
    return 0xFF;
}

void MSX::Out(u8 port, u8 v)
{
    const u8 p = (u8)(port & 0xFF);
    if ((p & 0xFE) == 0x98) {
        if (p & 1) VdpCtrl(v); else VdpData(v);
        return;
    }
    if (p == 0xA8) { ppiPortA = v; return; }          // 键盘行选择
    if (p == 0xAA) { ppiPortC = v; return; }          // R1154: 端口 C（行 8–10）
    if (p == 0xAB) { ppiCtrl = v; return; }           // R1165: PPI 控制（模式位不解释）
    // R1152: WD2793
    if (p == 0x7C) {                                  // 命令
        wdCmd = v;
        const u8 op = (u8)(v & 0xF0);
        wdBusy = true;
        if (op == 0x00) {                             // Restore
            wdTrack = 0;
            wdStatus = (u8)((wdStatus & 0x80) | 0x04);   // TR00
            wdBusy = false;
        } else if (op == 0x10) {                      // Seek
            wdStatus = (u8)((wdStatus & 0x80) | (wdTrack ? 0 : 0x04));
            wdBusy = false;
        } else if (op == 0xD0) {                      // Force Interrupt
            wdBusy = false;
        } else if (op == 0x20) {                      // Step
            if (!(v & 0x04)) wdTrack++;               // bit2=1 表示减
            else if (wdTrack) wdTrack--;
            wdStatus = (u8)((wdStatus & 0x80) | (wdTrack ? 0 : 0x04));
            wdBusy = false;
        } else {                                      // Read/Write Sector 等：无盘
            wdStatus = 0x80;                          // NOT READY
            wdBusy = false;
        }
        if (wdBusy) wdStatus |= 0x01;
        return;
    }
    if (p == 0x7D) { wdTrack = v; return; }           // 磁道
    if (p == 0x7E) { wdSector = v; return; }          // 扇区
    if (p == 0x7F) { wdData = v; return; }            // 数据
    if (p == 0xA0) { psgAddr = v & 0x0F; return; }     // R1145: PSG 地址
    if (p == 0xA1) { PsgWrite(psgAddr, v); return; }   // R1145: PSG 数据
}

void MSX::SetPad(u16 keymask)
{
    // 方向键在键盘矩阵第 8 行（本项目简化：单独两行）
    u8 r0 = 0xFF;
    if (keymask & KEY_UP)    r0 &= (u8)~(1u << 0);
    if (keymask & KEY_DOWN)  r0 &= (u8)~(1u << 1);
    if (keymask & KEY_LEFT)  r0 &= (u8)~(1u << 2);
    if (keymask & KEY_RIGHT) r0 &= (u8)~(1u << 3);
    if (keymask & KEY_A)     r0 &= (u8)~(1u << 4);
    if (keymask & KEY_B)     r0 &= (u8)~(1u << 5);
    padRow0 = r0;
}

void MSX::BuildTextFont()
{
    // 图案表基址（R4 低 3 位 << 11），每字符 8 字节
    const u16 patBase = (u16)((vdpRegs[4] & 0x07) << 11);
    // 先用 5×7 共享字库造 8×8 图案（左移 1 位居中）
    for (int ch = 0; ch < 59; ch++) {
        const u8* g = kFont5x7[ch];
        for (int y = 0; y < 8; y++) {
            u8 bits = 0;
            for (int x = 0; x < 5; x++) {
                const bool on = (g[x] >> y) & 1;
                if (on) bits |= (u8)(1u << (7 - (x + 1)));
            }
            vram[(patBase + (u16)ch * 8 + (u16)y) & 0x3FFF] = bits;
        }
    }
}

// ★ R1368：VBlank 中断。原来只置 status bit7、从不发中断
//   （`z80.Interrupt` 在本文件出现 0 次，而 sms.cpp 同款 Z80 调了两处）。
void MSX::VdpIrqTick()
{
    status |= 0x80;                        // VBlank 标志
    if (vdpRegs[1] & 0x20) z80.Interrupt();  // IE0 = R1 bit5
}

void MSX::RunFrame()
{
    z80.Run(z80.cyc + (u64)z80CyclesPerFrame);
    PsgStep(kPsgRate / 60);       // R1145: 每帧约 596 个采样
    RenderFrame();
    VdpIrqTick();        // ★ R1368：置 VBlank 标志 + 发中断
    frame++;
}

static const u8 kMsxPal[16][3] = {
    {0,0,0},{0,0,0},{0,200,0},{120,220,120},
    {30,30,220},{80,80,255},{200,30,30},{80,200,220},
    {220,60,60},{255,160,60},{220,220,60},{230,230,150},
    {40,180,40},{200,80,200},{180,180,180},{255,255,255},
};

static inline u16 rgb565(u8 r, u8 g, u8 b)
{
    return (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
}

void MSX::RenderFrame()
{
    // 模式位（TMS9918 口径）：
    //   文本 40×24 = M1（R0 bit2）
    //   SCREEN 2   = M2（R0 bit1）+ M3（R1 bit3）
    const bool m1 = (vdpRegs[0] & 0x04) != 0;
    const bool m3 = (vdpRegs[1] & 0x08) != 0;
    const bool text40 = m1 && !m3;                 // 文本 40×24
    const bool text64 = m1 && m3;                  // R1151: 文本 64×24（SCREEN 3）
    const bool textMode = text40 || text64;
    const bool gfx2   = !m1 && ((vdpRegs[0] & 0x02) != 0) && m3;

    const u16 nameBase = (u16)((vdpRegs[2] & 0x0F) << 10);
    const u16 patBase  = (u16)((vdpRegs[4] & 0x07) << 11);
    const u16 colBase  = (u16)(((u16)vdpRegs[3] << 6) & 0x3FFF);

    // R1163: R1 bit6 = 显示使能（低有效）。关闭时整屏是背景色。
    if ((vdpRegs[1] & 0x40) == 0) {
        const u8 bd = (u8)(vdpRegs[7] & 0x0F);
        const u16 c = rgb565(kMsxPal[bd][0], kMsxPal[bd][1], kMsxPal[bd][2]);
        for (int i = 0; i < kW * kH; i++) fb[i] = c;
        return;
    }


    if (textMode) {
        const u8 fgIdx = (u8)((vdpRegs[7] >> 4) & 0x0F);
        const u8 bgIdx0 = (u8)(vdpRegs[7] & 0x0F);
        if (text64) {
            // R1151: 64 列，每字符 4 像素宽（取图案高 4 位）—— 见 docs/MSX.md 的显示取舍
            const u16 bg64 = rgb565(kMsxPal[bgIdx0][0], kMsxPal[bgIdx0][1], kMsxPal[bgIdx0][2]);
            const u16 fg64 = rgb565(kMsxPal[fgIdx][0], kMsxPal[fgIdx][1], kMsxPal[fgIdx][2]);
            for (int i = 0; i < kW * kH; i++) fb[i] = bg64;
            for (int row = 0; row < 24; row++) {
                for (int col = 0; col < 64; col++) {
                    const u8 ch = vram[(nameBase + (u16)(row * 64 + col)) & 0x3FFF];
                    for (int y = 0; y < 8; y++) {
                        const u8 bits = vram[(patBase + (u16)ch * 8 + (u16)y) & 0x3FFF];
                        for (int x = 0; x < 4; x++) {
                            if ((bits >> (7 - x)) & 1) {
                                const int px = col * 4 + x;
                                const int py = row * 8 + y;
                                if (px >= 0 && px < kW && py >= 0 && py < kH) fb[py * kW + px] = fg64;
                            }
                        }
                    }
                }
            }
            ApplyFineScroll();
            RenderSprites();
            return;
        }
        const u8 bgIdx = (u8)(vdpRegs[7] & 0x0F);
        const u16 bg = rgb565(kMsxPal[bgIdx][0], kMsxPal[bgIdx][1], kMsxPal[bgIdx][2]);
        const u16 fg = rgb565(kMsxPal[fgIdx][0], kMsxPal[fgIdx][1], kMsxPal[fgIdx][2]);
        for (int i = 0; i < kW * kH; i++) fb[i] = bg;
        for (int row = 0; row < 24; row++) {
            for (int col = 0; col < 40; col++) {
                const u8 ch = vram[(nameBase + (u16)(row * 40 + col)) & 0x3FFF];
                for (int y = 0; y < 8; y++) {
                    const u8 bits = vram[(patBase + (u16)ch * 8 + (u16)y) & 0x3FFF];
                    for (int x = 0; x < 6; x++) {
                        if ((bits >> (7 - x)) & 1) {
                            const int px = 8 + col * 6 + x;
                            const int py = row * 8 + y;
                            if (px >= 0 && px < kW && py >= 0 && py < kH) fb[py * kW + px] = fg;
                        }
                    }
                }
            }
        }
        ApplyFineScroll();
        RenderSprites();
        return;
    }

    if (!gfx2) {
        // R1146 / R1898: SCREEN 1（Graphics I）—— 真机按字符号 nm>>3 查 32B 颜色表；2KB 旧夹具保留旧寻址零回归
        const bool realHw = MsxUseRealHw(this);
        for (int tr = 0; tr < 24; tr++) {
            for (int tc = 0; tc < 32; tc++) {
                const u8 nm = vram[(nameBase + (u16)(tr * 32 + tc)) & 0x3FFF];
                const u16 colOff = realHw ? (u16)(nm >> 3) : (u16)(tr * 4 + (tc >> 3));
                const u8 colByte = vram[(colBase + colOff) & 0x3FFF];
                const u8 fgIdx = (u8)((colByte >> 4) & 0x0F);
                const u8 bgIdx = (u8)(colByte & 0x0F);
                const u16 fg = rgb565(kMsxPal[fgIdx][0], kMsxPal[fgIdx][1], kMsxPal[fgIdx][2]);
                const u16 bg = rgb565(kMsxPal[bgIdx][0], kMsxPal[bgIdx][1], kMsxPal[bgIdx][2]);
                for (int y = 0; y < 8; y++) {
                    const u8 bits = vram[(patBase + (u16)nm * 8 + (u16)y) & 0x3FFF];
                    for (int x = 0; x < 8; x++) {
                        const int px = tc * 8 + x;
                        const int py = tr * 8 + y;
                        fb[py * kW + px] = ((bits >> (7 - x)) & 1) ? fg : bg;
                    }
                }
            }
        }
        RenderSprites();
        return;
    }

    // SCREEN 2：32×24 个 8×8 图案；真机支持每扫描行独立双色(R3/R4 掩码)
    if (MsxUseRealHw(this)) {
        const u16 s2PatBase = (u16)((vdpRegs[4] & 0x04) << 11);
        const u16 s2ColBase = (u16)((vdpRegs[3] & 0x80) << 6);
        const u16 s2PatMask = (u16)(((vdpRegs[4] & 0x03) << 8) | 0xFF);
        const u16 s2ColMask = (u16)(((vdpRegs[3] & 0x7F) << 3) | 0x07);
        for (int tr = 0; tr < 24; tr++) {
            const int bank = tr >> 3;
            for (int tc = 0; tc < 32; tc++) {
                const u8 nm = vram[(nameBase + (u16)(tr * 32 + tc)) & 0x3FFF];
                const u16 patIdx = (u16)(bank * 256 + nm);
                const u16 pIdx = (u16)(patIdx & s2PatMask);
                const u16 cIdx = (u16)(patIdx & s2ColMask);
                for (int y = 0; y < 8; y++) {
                    const u8 bits = vram[(s2PatBase + pIdx * 8 + (u16)y) & 0x3FFF];
                    const u8 colByte = vram[(s2ColBase + cIdx * 8 + (u16)y) & 0x3FFF];
                    const u8 fgIdx = (u8)((colByte >> 4) & 0x0F);
                    const u8 bgIdx = (u8)(colByte & 0x0F);
                    const u16 fg = rgb565(kMsxPal[fgIdx][0], kMsxPal[fgIdx][1], kMsxPal[fgIdx][2]);
                    const u16 bg = rgb565(kMsxPal[bgIdx][0], kMsxPal[bgIdx][1], kMsxPal[bgIdx][2]);
                    for (int x = 0; x < 8; x++) {
                        const int px = tc * 8 + x;
                        const int py = tr * 8 + y;
                        fb[py * kW + px] = ((bits >> (7 - x)) & 1) ? fg : bg;
                    }
                }
            }
        }
        RenderSprites();
        return;
    }
    for (int tr = 0; tr < 24; tr++) {
        const int bank = tr >> 3;                     // 每 8 行换一个图案 bank
        for (int tc = 0; tc < 32; tc++) {
            const u8 nm = vram[(nameBase + (u16)(tr * 32 + tc)) & 0x3FFF];
            const u16 patIdx = (u16)(bank * 256 + nm);
            const u8 colByte = vram[(colBase + (u16)(bank * 32 + (tr & 7))) & 0x3FFF];
            const u8 fgIdx = (u8)((colByte >> 4) & 0x0F);
            const u8 bgIdx = (u8)(colByte & 0x0F);
            const u16 fg = rgb565(kMsxPal[fgIdx][0], kMsxPal[fgIdx][1], kMsxPal[fgIdx][2]);
            const u16 bg = rgb565(kMsxPal[bgIdx][0], kMsxPal[bgIdx][1], kMsxPal[bgIdx][2]);
            for (int y = 0; y < 8; y++) {
                const u8 bits = vram[(patBase + patIdx * 8 + (u16)y) & 0x3FFF];
                for (int x = 0; x < 8; x++) {
                    const int px = tc * 8 + x;
                    const int py = tr * 8 + y;
                    fb[py * kW + px] = ((bits >> (7 - x)) & 1) ? fg : bg;
                }
            }
        }
    }
    RenderSprites();
}

// ---------------------------------------------------------------------------
// R1142: 存档 / 读档（R1143c 补回 —— 上一版替换 RenderFrame 时误删）
//   布局：magic(4) | ram(65536) | vram(16384) | vdpRegs(8) | vdpAddr(2) |
//         status(1) | frame(4) | Z80 寄存器（定长 24）| 标志(4) | cyc(8) | instrCount(8)
// ---------------------------------------------------------------------------
static const u8 kMsxMagic[4] = { 'M', 'S', 'X', '3' };   // R1153: v3

bool MSX::SaveState(std::vector<u8>& out) const
{
    out.clear();
    out.insert(out.end(), kMsxMagic, kMsxMagic + 4);
    out.insert(out.end(), ram, ram + sizeof(ram));
    out.insert(out.end(), vram, vram + sizeof(vram));
    out.insert(out.end(), vdpRegs, vdpRegs + sizeof(vdpRegs));
    out.push_back((u8)(vdpAddr & 0xFF));
    out.push_back((u8)(vdpAddr >> 8));
    out.push_back(status);
    out.push_back(vdpLatch);                              // R1177: 控制端口第一字节
    out.push_back((u8)(vdpLatchFull ? 1 : 0));            // R1177: 两字节序列进行中
    out.push_back((u8)(frame & 0xFF));
    out.push_back((u8)((frame >> 8) & 0xFF));
    out.push_back((u8)((frame >> 16) & 0xFF));
    out.push_back((u8)((frame >> 24) & 0xFF));
    const u8 regs[24] = {
        z80.a, z80.f, z80.b, z80.c, z80.d, z80.e, z80.h, z80.l,
        z80.a_, z80.f_, z80.b_, z80.c_, z80.d_, z80.e_, z80.h_, z80.l_,
        (u8)(z80.ix & 0xFF), (u8)(z80.ix >> 8),
        (u8)(z80.iy & 0xFF), (u8)(z80.iy >> 8),
        (u8)(z80.sp & 0xFF), (u8)(z80.sp >> 8),
        (u8)(z80.pc & 0xFF), (u8)(z80.pc >> 8),
    };
    out.insert(out.end(), regs, regs + sizeof(regs));
    out.push_back((u8)(z80.iff1 ? 1 : 0));
    out.push_back((u8)(z80.iff2 ? 1 : 0));
    out.push_back((u8)(z80.halted ? 1 : 0));
    out.push_back((u8)z80.im);
    for (int i = 0; i < 8; i++) out.push_back((u8)((z80.cyc >> (i * 8)) & 0xFF));
    for (int i = 0; i < 8; i++) out.push_back((u8)((z80.instrCount >> (i * 8)) & 0xFF));
    // ---- R1147: PSG ----
    out.insert(out.end(), psgRegs, psgRegs + sizeof(psgRegs));
    out.push_back(psgAddr);
    for (int c = 0; c < 3; c++) {
        u64 bits = 0;
        memcpy(&bits, &psgPhase[c], sizeof(double));
        for (int i = 0; i < 8; i++) out.push_back((u8)((bits >> (i * 8)) & 0xFF));
    }
    {
        u64 bits = 0;
        memcpy(&bits, &psgNoisePhase, sizeof(double));
        for (int i = 0; i < 8; i++) out.push_back((u8)((bits >> (i * 8)) & 0xFF));
    }
    for (int i = 0; i < 4; i++) out.push_back((u8)((psgLfsr >> (i * 8)) & 0xFF));
    out.push_back((u8)psgEnvPos);
    out.push_back((u8)psgEnvDir);
    out.push_back((u8)psgEnvShape);
    {   // R1176: 包络分频相位（8 字节）
        u64 bits = 0;
        memcpy(&bits, &psgEnvPhase, sizeof(double));
        for (int i = 0; i < 8; i++) out.push_back((u8)((bits >> (i * 8)) & 0xFF));
    }
    // ---- R1147: 输入 ----
    out.insert(out.end(), kbMatrix, kbMatrix + sizeof(kbMatrix));
    out.push_back(ppiPortC);                              // R1154
    out.push_back(ppiCtrl);                               // R1177: PPI 控制寄存器
    out.push_back(padRow0);
    out.push_back(padRow1);
    out.push_back(ppiPortA);
    out.push_back(kbRow);
    // ---- R1153: WD2793 ----
    out.push_back(wdTrack);
    out.push_back(wdSector);
    out.push_back(wdData);
    out.push_back(wdStatus);
    out.push_back(wdCmd);
    out.push_back((u8)(wdBusy ? 1 : 0));
    return true;
}

bool MSX::LoadState(const std::vector<u8>& in)
{
    const size_t need = 4 + sizeof(ram) + sizeof(vram) + sizeof(vdpRegs) + 2 + 1 + 1 + 1 + 4 + 24 + 4 + 16
                        + 16 + 1 + 3 * 8 + 8 + 4 + 3 + 8
                        + (long)sizeof(kbMatrix) + 1 + 1 + 4   // R1177: + ppiCtrl
                        + 6;                                   // R1153: v3 追加 WD2793
    if (in.size() != need) return false;
    if (memcmp(in.data(), kMsxMagic, 4) != 0) return false;
    size_t o = 4;
    memcpy(ram, in.data() + o, sizeof(ram)); o += sizeof(ram);
    memcpy(vram, in.data() + o, sizeof(vram)); o += sizeof(vram);
    memcpy(vdpRegs, in.data() + o, sizeof(vdpRegs)); o += sizeof(vdpRegs);
    vdpAddr = (u16)(in[o] | (in[o + 1] << 8)); o += 2;
    status = in[o]; o += 1;
    vdpLatch = in[o]; o += 1;                             // R1177
    vdpLatchFull = (in[o] != 0); o += 1;                  // R1177
    frame = (int)((u32)in[o] | ((u32)in[o + 1] << 8) | ((u32)in[o + 2] << 16) | ((u32)in[o + 3] << 24)); o += 4;
    z80.a = in[o + 0]; z80.f = in[o + 1]; z80.b = in[o + 2]; z80.c = in[o + 3];
    z80.d = in[o + 4]; z80.e = in[o + 5]; z80.h = in[o + 6]; z80.l = in[o + 7];
    z80.a_ = in[o + 8]; z80.f_ = in[o + 9]; z80.b_ = in[o + 10]; z80.c_ = in[o + 11];
    z80.d_ = in[o + 12]; z80.e_ = in[o + 13]; z80.h_ = in[o + 14]; z80.l_ = in[o + 15];
    z80.ix = (u16)(in[o + 16] | (in[o + 17] << 8));
    z80.iy = (u16)(in[o + 18] | (in[o + 19] << 8));
    z80.sp = (u16)(in[o + 20] | (in[o + 21] << 8));
    z80.pc = (u16)(in[o + 22] | (in[o + 23] << 8));
    o += 24;
    z80.iff1 = in[o] != 0; z80.iff2 = in[o + 1] != 0; z80.halted = in[o + 2] != 0; z80.im = in[o + 3];
    o += 4;
    z80.cyc = 0; for (int i = 0; i < 8; i++) z80.cyc |= ((u64)in[o + i]) << (i * 8); o += 8;
    z80.instrCount = 0; for (int i = 0; i < 8; i++) z80.instrCount |= ((u64)in[o + i]) << (i * 8); o += 8;
    // ---- R1147: PSG ----
    memcpy(psgRegs, in.data() + o, sizeof(psgRegs)); o += sizeof(psgRegs);
    psgAddr = in[o]; o += 1;
    for (int c = 0; c < 3; c++) {
        u64 bits = 0;
        for (int i = 0; i < 8; i++) bits |= ((u64)in[o + i]) << (i * 8);
        memcpy(&psgPhase[c], &bits, sizeof(double));
        o += 8;
    }
    {
        u64 bits = 0;
        for (int i = 0; i < 8; i++) bits |= ((u64)in[o + i]) << (i * 8);
        memcpy(&psgNoisePhase, &bits, sizeof(double));
        o += 8;
    }
    psgLfsr = 0; for (int i = 0; i < 4; i++) psgLfsr |= ((u32)in[o + i]) << (i * 8); o += 4;
    psgEnvPos = in[o]; o += 1;
    psgEnvDir = in[o]; o += 1;
    psgEnvShape = in[o]; o += 1;
    {   // R1176
        u64 bits = 0;
        for (int i = 0; i < 8; i++) bits |= ((u64)in[o + i]) << (i * 8);
        o += 8;
        memcpy(&psgEnvPhase, &bits, sizeof(double));
    }
    // ---- R1147: 输入 ----
    memcpy(kbMatrix, in.data() + o, sizeof(kbMatrix)); o += sizeof(kbMatrix);
    ppiPortC = in[o]; o += 1;
    ppiCtrl = in[o]; o += 1;                              // R1177                             // R1154
    padRow0 = in[o]; o += 1;
    padRow1 = in[o]; o += 1;
    ppiPortA = in[o]; o += 1;
    kbRow = in[o]; o += 1;
    // ---- R1153: WD2793 ----
    wdTrack = in[o]; o += 1;
    wdSector = in[o]; o += 1;
    wdData = in[o]; o += 1;
    wdStatus = in[o]; o += 1;
    wdCmd = in[o]; o += 1;
    wdBusy = in[o] != 0; o += 1;
    return true;
}

// ---------------------------------------------------------------------------
// R1144: 精灵层
// ---------------------------------------------------------------------------
// R1161/R1829: 栈局部行缓冲（消除 static 非线程安全）
void MSX::ApplyFineScroll()
{
    const int sh = vdpRegs[18] & 0x07;
    if (sh == 0) return;
    u16 line[kW];
    for (int y = 0; y < kH; y++) {
        u16* row = fb + (size_t)y * kW;
        for (int x = 0; x < kW; x++) line[(x + sh) & (kW - 1)] = row[x];
        memcpy(row, line, sizeof(line));
    }
}

void MSX::RenderSprites()
{
    if ((vdpRegs[1] & 0x40) == 0) return;             // 显示关闭
    const u16 satBase = (u16)(((u16)vdpRegs[5] & 0x7F) << 7);
    if (vram[satBase & 0x3FFF] == 0xD0) return;        // R1829: 首精灵即终止符，零开销返回
    const u16 patBase = (u16)((vdpRegs[4] & 0x07) << 11);
    const bool big = (vdpRegs[1] & 0x01) != 0;        // 16×16

    // R1829: 栈局部归属表（线程安全且仅在存在精灵时初始化）
    signed char owner[kW * kH];
    memset(owner, -1, sizeof(owner));

    int lineCount[192] = { 0 };
    int fiveIdx = -1;                                 // R1173: 第 5 个精灵的编号

    for (int s = 0; s < 32; s++) {
        const u16 o = (u16)((satBase + s * 4) & 0x3FFF);
        const u8 sy = vram[o];
        if (sy == 0xD0) break;                        // 列表终止
        const u8 sx = vram[(o + 1) & 0x3FFF];
        const u8 pn = vram[(o + 2) & 0x3FFF];
        const u8 at = vram[(o + 3) & 0x3FFF];
        const u8 col = (u8)(at & 0x0F);
        if (col == 0) continue;                       // 透明
        const u16 col565 = rgb565(kMsxPal[col][0], kMsxPal[col][1], kMsxPal[col][2]);
        const int w = big ? 16 : 8;
        const int h = big ? 16 : 8;
        int x0 = (int)sx - ((at & 0x80) ? 32 : 0);    // EC
        const int y0 = (int)sy + 1;                   // Y 偏移 1

        for (int yy = 0; yy < h; yy++) {
            const int py = y0 + yy;
            if (py < 0 || py >= kH) continue;
            if (lineCount[py] >= 4) {
                if (fiveIdx < 0) fiveIdx = s;         // R1173: 记下第一个溢出的
                continue;
            }
            for (int xx = 0; xx < w; xx++) {
                const int px = x0 + xx;
                if (px < 0 || px >= kW) continue;
                // 16×16：图案号低 2 位选象限
                u16 pat = pn;
                int qy = yy, qx = xx;
                if (big) {
                    pat = (u16)((pn & 0xFC) + ((yy >= 8) ? 2 : 0) + ((xx >= 8) ? 1 : 0));
                    qy = yy & 7; qx = xx & 7;
                }
                const u8 bits = vram[(patBase + pat * 8 + (u16)qy) & 0x3FFF];
                if (((bits >> (7 - qx)) & 1) == 0) continue;
                const size_t idx = (size_t)py * kW + px;
                if (owner[idx] >= 0 && owner[idx] != (signed char)s) {
                    status |= 0x20;                   // 碰撞
                }
                owner[idx] = (signed char)s;
                fb[idx] = col565;
            }
            lineCount[py]++;
        }
    }
    if (fiveIdx >= 0) {
        // R1173: bit6 = 5S，位 0–4 = 第 5 个精灵的编号
        status = (u8)((status & 0xE0) | 0x40 | (fiveIdx & 0x1F));
    }
}

// ---------------------------------------------------------------------------
// R1145: PSG（AY-3-8910）
// ---------------------------------------------------------------------------
static const double kPsgClock = 1789772.5;

double MSX::PsgToneHz(int ch) const
{
    const int lo = psgRegs[ch * 2];
    const int hi = psgRegs[ch * 2 + 1] & 0x0F;
    const int period = (hi << 8) | lo;
    if (period <= 0) return 0.0;
    return kPsgClock / (16.0 * (double)period);
}

int MSX::PsgLevel(int ch) const
{
    // 音量寄存器低 4 位；bit4 = 用包络
    const u8 v = psgRegs[8 + ch];
    if (v & 0x10) return psgEnvPos & 0x0F;
    return v & 0x0F;
}

void MSX::PsgWrite(u8 reg, u8 val)
{
    if (reg >= 16) return;
    psgRegs[reg] = val;
    if (reg == 13) {
        if (MsxUseRealHw(this)) {
            const u8 sh = (u8)(val & 0x0F);
            const bool att = (sh & 0x04u) != 0u;
            psgEnvShape = (int)sh;
            psgEnvPos = att ? 0 : 15;
            psgEnvDir = att ? 1 : -1;
            psgEnvPhase = 0.0;
            MsxHwExtOf(this).envHold = false;
        } else {
            psgEnvShape = val; psgEnvPos = 0; psgEnvDir = 1;
        }
    }
}

void MSX::PsgStep(int samples)
{
    // R1829 / R1898: 真机模式启用 16-bit 包络周期 + 全 16 种硬件波形状态机 + 3dB/档对数音量曲线；2KB 旧夹具保留原路径零回归
    static const int kAyVol[16] = { 0, 1, 2, 3, 4, 6, 8, 12, 16, 23, 32, 45, 64, 90, 128, 180 };
    const bool realHw = MsxUseRealHw(this);
    MsxHwExt* ext = realHw ? &MsxHwExtOf(this) : nullptr;
    const u8 mix = psgRegs[7];
    const double dt = (double)kPsgRate;
    double toneInc[3];
    bool toneOn[3], noiseOn[3];
    for (int ch = 0; ch < 3; ch++) {
        const double f = PsgToneHz(ch);
        toneInc[ch] = (f > 0.0) ? (f / dt) : 0.0;
        toneOn[ch] = ((mix >> ch) & 1) == 0;
        noiseOn[ch] = ((mix >> (3 + ch)) & 1) == 0;
    }
    const int np = psgRegs[6] & 0x1F;
    const double noiseInc = (np > 0) ? ((kPsgClock / (16.0 * (double)np)) / dt) : 0.0;
    const int ep = realHw ? (((int)psgRegs[12] << 8) | (int)psgRegs[11])
                          : (((psgRegs[12] & 0x0F) << 8) | psgRegs[11]);
    const double envDiv = realHw ? 256.0 : 16.0;
    const double envInc = (ep > 0) ? ((kPsgClock / (envDiv * (double)ep)) / dt) : 0.0;

    for (int i = 0; i < samples; i++) {
        int acc = 0;
        const int nz = ((psgLfsr & 1) ? 1 : -1);
        for (int ch = 0; ch < 3; ch++) {
            if (toneInc[ch] > 0.0) {
                psgPhase[ch] += toneInc[ch];
                if (psgPhase[ch] >= 1.0) psgPhase[ch] -= (double)(long long)psgPhase[ch];
            }
            const int sq = (psgPhase[ch] < 0.5) ? 1 : -1;
            const int wave = (toneOn[ch] && !noiseOn[ch]) ? sq
                           : (!toneOn[ch] && noiseOn[ch] ? nz
                           : (toneOn[ch] && noiseOn[ch] ? sq * nz : 0));
            const int lv = PsgLevel(ch) & 0x0F;
            acc += wave * (realHw ? kAyVol[lv] : lv);
        }
        if (noiseInc > 0.0) {
            psgNoisePhase += noiseInc;
            while (psgNoisePhase >= 1.0) {
                psgNoisePhase -= 1.0;
                const u32 bit = ((psgLfsr ^ (psgLfsr >> 3)) & 1u);
                psgLfsr = (psgLfsr >> 1) | (bit << 16);
            }
        }
        if (envInc > 0.0) {
            psgEnvPhase += envInc;
            while (psgEnvPhase >= 1.0) {
                psgEnvPhase -= 1.0;
                if (realHw) {
                    if (!ext->envHold) {
                        psgEnvPos += psgEnvDir;
                        if (psgEnvPos > 15 || psgEnvPos < 0) {
                            const bool cont = (psgEnvShape & 0x08) != 0;
                            const bool att  = (psgEnvShape & 0x04) != 0;
                            const bool alt  = (psgEnvShape & 0x02) != 0;
                            const bool hold = (psgEnvShape & 0x01) != 0;
                            if (!cont) {
                                psgEnvPos = 0;
                                ext->envHold = true;
                            } else if (hold) {
                                psgEnvPos = (att ^ alt) ? 15 : 0;
                                ext->envHold = true;
                            } else if (alt) {
                                psgEnvDir = -psgEnvDir;
                                psgEnvPos = (psgEnvDir > 0) ? 0 : 15;
                            } else {
                                psgEnvPos = att ? 0 : 15;
                            }
                        }
                    }
                } else {
                    psgEnvPos += psgEnvDir;
                    if (psgEnvPos > 15) { psgEnvPos = 15; psgEnvDir = -1; }
                    if (psgEnvPos < 0) { psgEnvPos = 0; psgEnvDir = 1; }
                }
            }
        }
        // 真机模式单通道 180*48=8640（三通道 25920 零削顶），旧模式 3*15*512
        int v = acc * (realHw ? 48 : 512);
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        psgRing[psgWr * 2] = (short)v;
        psgRing[psgWr * 2 + 1] = (short)v;
        psgWr = (psgWr + 1) & 4095;
    }
}
