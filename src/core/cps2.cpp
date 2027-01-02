// cps2.cpp —— R1296: 加密检测；R1299: 接 68K
#include "cps2.h"
#include "neogeo.h"   // R1303: 复用 NeoGeo::AdpcmDecode（纯函数）

#include <cstring>

#ifdef _WIN32
#include <windows.h>
#undef EXCEPTION_ILLEGAL_INSTRUCTION
#endif
extern "C" {
void m68k_init(void);
void m68k_pulse_reset(void);
int  m68k_execute(int num_cycles);
void m68k_set_cpu_type(unsigned int cpu_type);
void m68k_set_irq(unsigned int irq);
}

// Musashi 第四宿主钩子（与 md.cpp / cps1.cpp / neogeo.cpp 声明一致）
struct M68kBusHooks {
    unsigned int (*rd8)(unsigned int);
    unsigned int (*rd16)(unsigned int);
    unsigned int (*rd32)(unsigned int);
    void (*wr8)(unsigned int, unsigned int);
    void (*wr16)(unsigned int, unsigned int);
    void (*wr32)(unsigned int, unsigned int);
};
extern M68kBusHooks* g_m68kAlt;

static CPS2* g_cps2 = nullptr;
static unsigned int _c2rd8(unsigned int a)  { return g_cps2->Rd8(a); }
static unsigned int _c2rd16(unsigned int a) { return g_cps2->Rd16(a); }
static unsigned int _c2rd32(unsigned int a) { return g_cps2->Rd32(a); }
static void _c2wr8(unsigned int a, unsigned int v)  { g_cps2->Wr8(a, (u8)v); }
static void _c2wr16(unsigned int a, unsigned int v) { g_cps2->Wr16(a, (u16)v); }
static void _c2wr32(unsigned int a, unsigned int v) { g_cps2->Wr32(a, v); }
static M68kBusHooks s_cps2Hooks = { _c2rd8, _c2rd16, _c2rd32, _c2wr8, _c2wr16, _c2wr32 };

bool CPS2::LoadRom(const std::vector<u8>& data, std::string& err)
{
    err.clear();
    if (data.size() < 0x100) { err = "CPS2: ROM 过小（< 256 字节）"; return false; }
    rom = data;
    encrypted = IsEncrypted(data);
    if (encrypted) {
        // **明确拒绝，不猜密钥**
        err = "CPS2: ROM 仍是加密状态。本项目不做加密破解，请提供已解密的 ROM。";
        return false;
    }
    return true;
}

bool CPS2::IsEncrypted(const std::vector<u8>& data)
{
    if (data.size() < 0x100) return false;

    // 判据 1：复位向量（前 8 字节 = SP + PC，大端）
    const u32 sp = ((u32)data[0] << 24) | ((u32)data[1] << 16) | ((u32)data[2] << 8) | data[3];
    const u32 pc = ((u32)data[4] << 24) | ((u32)data[5] << 16) | ((u32)data[6] << 8) | data[7];

    // 已解密的 CPS2 ROM：SP 在 RAM 区（0xFF0000 附近）或合理栈区，PC 在 ROM 区（< 0x400000）
    const bool spSane = (sp >= 0x00010000u) && (sp <= 0xFFFFFF00u) && ((sp & 1u) == 0);
    const bool pcSane = (pc < 0x400000u) && ((pc & 1u) == 0);
    if (!spSane || !pcSane) return true;      // 复位向量不合法 ⇒ 几乎必然加密

    // 判据 2：PC 处的指令不应是 0x0000/0xFFFF 连续（合法 68K 代码极少如此）
    if (pc + 4 <= data.size()) {
        const u16 w0 = (u16)((data[pc] << 8) | data[pc + 1]);
        const u16 w1 = (u16)((data[pc + 2] << 8) | data[pc + 3]);
        if (w0 == 0x0000 && w1 == 0x0000) return true;
        if (w0 == 0xFFFF && w1 == 0xFFFF) return true;
    }
    return false;
}

bool CPS2::VerifyTable(const u8* table, int tableLen,
                       const u8* enc, const u8* plain, int pairs)
{
    if (!table || !enc || !plain || tableLen <= 0 || pairs <= 0) return false;
    for (int i = 0; i < pairs; i++) {
        const u8 e = enc[i];
        if ((int)e >= tableLen) return false;      // 索引越界 ⇒ 表不适用
        if (table[e] != plain[i]) return false;    // 映射不符 ⇒ 表错
    }
    return true;
}

// ===== R1299: 总线 + 68K =====

u8 CPS2::Rd8(u32 a)
{
    reads++;
    a &= 0xFFFFFF;
    if (a < rom.size()) return rom[a];
    if (a >= 0x900000 && a < 0x910000) return mainRam[a & 0xFFFF];
    // R1310: CPS-B 寄存器区（真实地址，之前未映射 ⇒ 读回 0xFF）
    if (a >= 0x800100 && a < 0x800180) return cpsB[a - 0x800100];
    return 0xFF;
}

void CPS2::Wr8(u32 a, u8 v)
{
    writes++;
    a &= 0xFFFFFF;
    if (a < rom.size()) { romWritesIgnored++; return; }        // ROM 只读
    if (a >= 0x900000 && a < 0x910000) { mainRam[a & 0xFFFF] = v; return; }
    // R1310: CPS-B 寄存器区
    if (a >= 0x800100 && a < 0x800180) { cpsB[a - 0x800100] = v; return; }
}

u16 CPS2::Rd16(u32 a) { return (u16)((Rd8(a) << 8) | Rd8(a + 1)); }
void CPS2::Wr16(u32 a, u16 v) { Wr8(a, (u8)(v >> 8)); Wr8(a + 1, (u8)(v & 0xFF)); }
u32 CPS2::Rd32(u32 a) { return ((u32)Rd16(a) << 16) | Rd16(a + 2); }
void CPS2::Wr32(u32 a, u32 v) { Wr16(a, (u16)(v >> 16)); Wr16(a + 2, (u16)(v & 0xFFFF)); }

void CPS2::Reset()
{
    std::memset(mainRam, 0, sizeof(mainRam));
    reads = writes = romWritesIgnored = 0;
    spritesDrawn = spritesDropped = 0;   // R1302
    // R1303: QSound 通道复位
    for (int i = 0; i < 16; i++) {
        qsCh[i] = QsCh();
    }
    qsTotal = 0;
    keymask = 0;
    irqPending = 0;
    regVBlank = 0;
    irqVblankCount = irqAckCount = 0;
    usingBuiltinPattern = false;
    renderedFrames = 0;
    std::memset(cpsB, 0, sizeof(cpsB));   // R1310
    // **frameCount/cyclesRun 必须清** —— R1297 在 NeoGeo 上踩过这个坑
    frameCount = 0;
    cyclesRun = 0;
    // 复位不清 ROM（卡带内容不变）
}

void CPS2::AttachM68k()
{
    g_cps2 = this;
    g_m68kAlt = &s_cps2Hooks;      // 68K 回调切到 CPS2 总线
    m68k_init();
    m68k_set_cpu_type(1);
    m68k_pulse_reset();
}

void CPS2::DetachM68k()
{
    // **只在自己还占着时才清** —— 避免把别人的 hooks 抹掉
    if (g_m68kAlt == &s_cps2Hooks) g_m68kAlt = nullptr;
    if (g_cps2 == this) g_cps2 = nullptr;
}

void CPS2::RunFrame()
{
    cyclesRun += (u64)m68k_execute(200000);   // 10MHz / 60Hz ≈ 166667，取整
    frameCount++;
    // R1307: gfxRam 全空 ⇒ 填内置图案（明确标注，不是游戏画面）
    if (frameCount == 1) {
        bool empty = true;
        for (int i = 0x6000; i < 0x6000 + 64 * 64 * 4; i++) {
            if (gfxRam[i] != 0) { empty = false; break; }
        }
        if (empty) FillBuiltinPattern();
    }
    RenderFrame();                             // R1301
    IrqTick();                                 // R1304
}

// ===== R1301: 图形层 =====

void CPS2::BuildPalette()
{
    // R1829: 预建 8×16 亮度缩放表，消除每帧 12,288 次 / 0x2D 整数除法
    static bool s_lutReady = false;
    static u8 s_scale[8][16];
    if (!s_lutReady) {
        for (int b = 0; b < 8; b++) {
            const int bright = 0xF + b * 2;
            for (int c = 0; c < 16; c++) {
                int v = c * 0x11 * bright / 0x2D;
                if (v > 255) v = 255;
                s_scale[b][c] = (u8)v;
            }
        }
        s_lutReady = true;
    }
    // gfxRam[0..0x1FFF] = 4096 项 16 位调色板（大端）
    //   格式（与 CPS1 同）：bit15 不用，bit12-14 亮度，bit8-11 R，bit4-7 G，bit0-3 B
    for (int i = 0; i < 0x1000; i++) {
        const u16 v = (u16)((gfxRam[i * 2] << 8) | gfxRam[i * 2 + 1]);
        const u8* sc = s_scale[(v >> 12) & 7];
        const int r = sc[(v >> 8) & 0xF];
        const int g = sc[(v >> 4) & 0xF];
        const int b = sc[v & 0xF];
        pal565[i] = (u16)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
}

u8 CPS2::TilePix(int layer, u16 code, int px, int py) const
{
    // 简化布局：瓦片数据从 gfxRam[0x8000] 起，每瓦片 64 字节（8x8 4bpp，按层分开）
    //   层 0(8x8) 基 0x8000 / 层 1(16x16) 基 0x10000 / 层 2(32x32) 基 0x18000
    // R1311f: 瓦片区后移到 0x16000 起（层图占 0x6000-0x15FFF）
    static const u32 kBase[3] = { 0x16000, 0x17000, 0x18000 };
    if (layer < 0 || layer > 2) return 0;
    if (px < 0 || px > 31 || py < 0 || py > 31) return 0;
    const u32 tileBytes = 64;              // 每 8x8 瓦片 64 字节
    // 16x16 = 4 个 8x8；32x32 = 16 个 8x8
    const int subW = (layer == 0) ? 1 : (layer == 1 ? 2 : 4);
    const int sx = px / 8, sy = py / 8;
    if (sx >= subW || sy >= subW) return 0;
    const u32 idx = (u32)code * (u32)(subW * subW) + (u32)(sy * subW + sx);
    const u32 off = kBase[layer] + idx * tileBytes + (u32)((py & 7) * 8 + (px & 7)) / 2;
    if (off >= sizeof(gfxRam)) return 0;
    const u8 b = gfxRam[off];
    return ((px & 1) == 0) ? (u8)(b >> 4) : (u8)(b & 0x0F);
}

// ===== R1310: CPS-B 寄存器便捷访问 =====

int CPS2::CpsScrollX(int layer) const
{
    if (layer < 0 || layer > 2) return 0;
    const int o = layer * 4;
    return (int)((cpsB[o] << 8) | cpsB[o + 1]) & 0x3FF;
}

int CPS2::CpsScrollY(int layer) const
{
    if (layer < 0 || layer > 2) return 0;
    const int o = layer * 4 + 2;
    return (int)((cpsB[o] << 8) | cpsB[o + 1]) & 0x3FF;
}

u32 CPS2::CpsLayerBase(int layer) const
{
    if (layer < 0 || layer > 2) return 0;
    // R1312c: 16 位寄存器，低 4 位丢弃，高位 × 0x1000（0x4000 对齐）
    //   v=0x0040 → 0x4000 · v=0x004F → 0x4000 · v=0x0080 → 0x8000
    const int o = 0x40 + layer * 2;
    const u16 v = (u16)((cpsB[o] << 8) | cpsB[o + 1]);
    const u32 unit = ((u32)v >> 4) & 0xFFu;              // 低 4 位丢弃
    return (unit * 0x1000u) % 0x30000u;
}

int CPS2::CpsScrollMode(int layer) const
{
    if (layer < 0 || layer > 2) return 0;
    const int o = layer * 4;
    const u16 v = (u16)((cpsB[o] << 8) | cpsB[o + 1]);
    return (v >> 10) & 0x3F;              // bit10-15
}

int CPS2::CpsRowScroll(int layer, int sy) const
{
    if (layer < 0 || layer > 2 || sy < 0 || sy > 223) return 0;
    // 行滚动表指针：cpsB[0x60 + layer*2]（16 位），表在 gfxRam 里，每行 2 字节
    const int po = 0x60 + layer * 2;
    const u32 ptr = (u32)((cpsB[po] << 8) | cpsB[po + 1]) * 2u;
    const u32 off = ptr + (u32)sy * 2u;
    if (off + 1 >= sizeof(gfxRam)) return 0;      // 越界安全
    return (int)((gfxRam[off] << 8) | gfxRam[off + 1]) & 0x3FF;
}

// ===== R1311: 优先级 =====

int CPS2::CpsLayerPriority(int layer) const
{
    if (layer < 0 || layer > 2) return 3;
    return cpsB[0x50 + layer] & 0x03;
}

int CPS2::CpsSpritePriority() const
{
    return cpsB[0x54] & 0x03;
}

// ===== R1316b: 单扫描线渲染 =====

void CPS2::RenderLayerLine(int layer, int sy)
{
    if (layer < 0 || layer > 2 || sy < 0 || sy > 223) return;
    static const int kShift[3] = { 3, 4, 5 };
    static const int kMask[3]  = { 7, 15, 31 };
    static const u32 kTileBase[3] = { 0x16000u, 0x17000u, 0x18000u };
    const int sh = kShift[layer];
    const int mask = kMask[layer];
    const int subShift = layer;             // subW = 1, 2, 4 => 2^layer
    const u32 subSqShift = (u32)(layer * 2);
    const u32 tileBase = kTileBase[layer];
    const int scx = CpsScrollX(layer);
    const int scy = CpsScrollY(layer);
    const int mode = CpsScrollMode(layer);

    const int wy = sy + scy;
    const int ty = (wy >> sh) & 63;
    const int fy = wy & mask;
    const int rowAdd = mode ? CpsRowScroll(layer, sy) : 0;
    const u32 mapRowBase = 0x6000u + (u32)layer * 0x4000u + (u32)(ty * 64) * 4u;
    u16* const fbRow = fbCps2 + sy * 384;

    // 8px 子瓦片跨度 + 零块快跳，避免逐像素取址与翻转
    int sx = 0;
    while (sx < 384) {
        const int wx = sx + scx + rowAdd;
        const int tx = (wx >> sh) & 63;
        const int fx0 = wx & mask;
        const int subFx = fx0 & 7;
        int run = 8 - subFx;
        if (sx + run > 384) run = 384 - sx;

        const u32 e = mapRowBase + (u32)tx * 4u;
        const u16 code = (u16)((gfxRam[e] << 8) | gfxRam[e + 1]);
        const u16 attr = (u16)((gfxRam[e + 2] << 8) | gfxRam[e + 3]);
        const int palBase = (attr & 0x1F) * 16;
        const bool hfl = ((attr >> 5) & 1) != 0;
        const bool vfl = ((attr >> 6) & 1) != 0;
        const int pyf = vfl ? (mask - fy) : fy;
        const u32 subY = (u32)(pyf >> 3);
        const u32 tileRowSubBase = ((u32)code << subSqShift) + (subY << subShift);
        const u32 pySubOff = (u32)((pyf & 7) * 4);

        const int pxf0 = hfl ? (mask - fx0) : fx0;
        const u32 subBase = tileBase + (tileRowSubBase + (u32)(pxf0 >> 3)) * 64u + pySubOff;
        if (subBase + 3u < sizeof(gfxRam)) {
            const u8 b0 = gfxRam[subBase], b1 = gfxRam[subBase + 1u],
                     b2 = gfxRam[subBase + 2u], b3 = gfxRam[subBase + 3u];
            if ((b0 | b1 | b2 | b3) != 0) {
                const u8 row4[4] = { b0, b1, b2, b3 };
                for (int k = 0; k < run; k++) {
                    const int pxf = hfl ? ((pxf0 - k) & 7) : ((pxf0 + k) & 7);
                    const u8 b = row4[pxf >> 1];
                    const u8 ci = ((pxf & 1) == 0) ? (u8)(b >> 4) : (u8)(b & 0x0F);
                    if (ci) fbRow[sx + k] = pal565[(palBase + ci) & 0xFFF];
                }
            }
        }
        sx += run;
    }
}

void CPS2::RenderSpritesLine(int sy)
{
    if (sy < 0 || sy > 223) return;
    const u32 kObjBase = 0x5000;
    for (int i = 0; i < kMaxSprites; i++) {
        const u32 e = kObjBase + (u32)i * 8u;
        if (e + 7 >= sizeof(gfxRam)) break;
        const u16 x    = (u16)((gfxRam[e] << 8) | gfxRam[e + 1]);
        const u16 y    = (u16)((gfxRam[e + 2] << 8) | gfxRam[e + 3]);
        const u16 code = (u16)((gfxRam[e + 4] << 8) | gfxRam[e + 5]);
        const u16 attr = (u16)((gfxRam[e + 6] << 8) | gfxRam[e + 7]);
        if ((attr & 0xFF00) == 0xFF00) break;

        const int pal = attr & 0x1F;
        const bool hfl = (attr >> 5) & 1;
        const bool vfl = (attr >> 6) & 1;
        const int bw = 1 << ((attr >> 8) & 0x0F);
        const int bh = 1 << ((attr >> 12) & 0x0F);
        if (bw > 8 || bh > 8) continue;

        for (int by = 0; by < bh; by++) {
            const int py = sy - (int)y - by * 16;
            if (py < 0 || py > 15) continue;
            for (int bx = 0; bx < bw; bx++) {
                const u32 t = (u32)code + (u32)by * (u32)bw + (u32)bx;
                for (int px = 0; px < 16; px++) {
                    const int sx = (int)x + bx * 16 + px;
                    if (sx < 0 || sx >= 384) continue;
                    const int pxf = hfl ? 15 - px : px;
                    const int pyf = vfl ? 15 - py : py;
                    const u8 ci = SpriteTilePix((u16)t, pxf, pyf);
                    if (!ci) continue;
                    fbCps2[sy * 384 + sx] = pal565[(pal * 16 + ci) & 0xFFF];
                }
            }
        }
    }
}

bool CPS2::CpsRowSpriteOnTop(int layer, int sy) const
{
    if (layer < 0 || layer > 2 || sy < 0 || sy > 223) return false;
    // R1316: cpsB[0x70 + layer*2] = 逐行优先级表指针（16 位，×2 得字节偏移）
    const int po = 0x70 + layer * 2;
    const u32 ptr = (u32)((cpsB[po] << 8) | cpsB[po + 1]);
    if (ptr == 0) return false;                 // 无表 ⇒ 用整层优先级（见 RenderFrame）
    // R1316e: 指针单位 × 0x100（页）—— 若用 ×2，65535*2+223 = 131293 < 196608，
    //   越界分支**永远不可达** ⇒ 那条保护是死代码。改单位后越界可达。
    const u32 off = ptr * 0x100u + (u32)sy;
    if (off >= sizeof(gfxRam)) return false;    // 越界安全
    return (gfxRam[off] & 0x01) != 0;
}

void CPS2::RenderFrame()
{
    BuildPalette();
    // 背景 = 调色板第 0 项
    const u16 bg = pal565[0];
    for (int i = 0; i < 384 * 224; i++) fbCps2[i] = bg;

    // R1311: 按**优先级**从低到高绘制（0 最上 ⇒ 最后画）
    //   精灵也参与排序：同优先级时精灵在层之上（真机通常如此）
    struct Item { int pri; int kind; int layer; };   // kind: 0=层 1=精灵
    Item items[4];
    for (int l = 0; l < 3; l++) {
        items[l].pri = CpsLayerPriority(l);
        items[l].kind = 0;
        items[l].layer = l;
    }
    items[3].pri = CpsSpritePriority();
    items[3].kind = 1;
    items[3].layer = -1;

    // 稳定排序：pri 大（更靠下）先画；同 pri 时层先、精灵后
    for (int a = 0; a < 4; a++)
        for (int b = a + 1; b < 4; b++) {
            const bool swap = (items[b].pri > items[a].pri) ||
                              (items[b].pri == items[a].pri &&
                               items[a].kind == 1 && items[b].kind == 0);
            if (swap) { const Item t = items[a]; items[a] = items[b]; items[b] = t; }
        }

    // R1316: 若有任何一层配了逐行表，改用**按扫描线**渲染
    bool anyRowTable = false;
    for (int l = 0; l < 3; l++) {
        const int po = 0x70 + l * 2;
        if (((cpsB[po] << 8) | cpsB[po + 1]) != 0) { anyRowTable = true; break; }
    }
    if (anyRowTable) {
        // 逐行：每条扫描线独立决定精灵与各层的覆盖顺序
        //   优先级 0 = 最上。对每行：
        //     · 层的有效优先级 = 整层优先级，但若该行 CpsRowSpriteOnTop(layer,sy) 为真
        //       则该层**排到精灵之后**（即被精灵覆盖）
        for (int sy = 0; sy < 224; sy++) {
            for (int it = 0; it < 4; it++) {
                if (items[it].kind == 1) { RenderSpritesLine(sy); continue; }
                const int layer = items[it].layer;
                const bool sprOnTop = CpsRowSpriteOnTop(layer, sy);
                // R1316d: sprOnTop 为真 ⇒ 该行精灵在此层之上 ⇒ **无条件跳过本层**
                //   （优先级表已明确表态，不再用整层优先级去算）
                if (sprOnTop) continue;
                RenderLayerLine(layer, sy);
            }
        }
        renderedFrames++;
        return;
    }

    for (int it = 0; it < 4; it++) {
        if (items[it].kind == 1) { RenderSprites(); continue; }
        const int layer = items[it].layer;
        for (int sy = 0; sy < 224; sy++) {
            RenderLayerLine(layer, sy);
        }
    }
    renderedFrames++;
}

// ===== R1302: 精灵层 =====

u8 CPS2::SpriteTilePix(u16 code, int px, int py) const
{
    // 16x16 = 4 个 8x8，每 8x8 64 字节；基址 0x20000（**与层 1 的 0x10000 分开**）
    if (px < 0 || px > 15 || py < 0 || py > 15) return 0;
    const int sx = px >> 3, sy = py >> 3;
    const u32 idx = (u32)code * 4u + (u32)(sy * 2 + sx);
    const u32 off = 0x20000u + idx * 64u + (u32)((py & 7) * 8 + (px & 7)) / 2;
    if (off >= sizeof(gfxRam)) return 0;
    const u8 b = gfxRam[off];
    return ((px & 1) == 0) ? (u8)(b >> 4) : (u8)(b & 0x0F);
}

void CPS2::RenderSprites()
{
    // OBJ 表：gfxRam[0x5000] 起，每项 8 字节
    //   +0 x（16 位）  +2 y  +4 code  +6 attr
    //   attr bit0-4 调色板 / bit5 X 翻 / bit6 Y 翻 / bit8-11 X 块 / bit12-15 Y 块
    //   表尾：attr & 0xFF00 == 0xFF00
    const u32 kObjBase = 0x5000;
    for (int i = 0; i < kMaxSprites; i++) {
        const u32 e = kObjBase + (u32)i * 8u;
        if (e + 7 >= sizeof(gfxRam)) break;
        const u16 x    = (u16)((gfxRam[e] << 8) | gfxRam[e + 1]);
        const u16 y    = (u16)((gfxRam[e + 2] << 8) | gfxRam[e + 3]);
        const u16 code = (u16)((gfxRam[e + 4] << 8) | gfxRam[e + 5]);
        const u16 attr = (u16)((gfxRam[e + 6] << 8) | gfxRam[e + 7]);
        if ((attr & 0xFF00) == 0xFF00) break;              // 表尾

        const int pal = attr & 0x1F;
        const bool hfl = (attr >> 5) & 1;
        const bool vfl = (attr >> 6) & 1;
        const int bw = 1 << ((attr >> 8) & 0x0F);
        const int bh = 1 << ((attr >> 12) & 0x0F);
        // 尺寸上限保护（避免 2^15 块把 CPU 吃满）
        if (bw > 8 || bh > 8) { spritesDropped++; continue; }

        bool drew = false;
        const int sprX = (int)x, sprY = (int)y;
        const int palBase = pal * 16;
        for (int by = 0; by < bh; by++) {
            const int baseY = sprY + by * 16;
            if (baseY >= 224 || baseY + 16 <= 0) continue;
            const int py0 = (baseY < 0) ? -baseY : 0;
            const int py1 = (baseY + 16 > 224) ? (224 - baseY) : 16;
            for (int bx = 0; bx < bw; bx++) {
                const int baseX = sprX + bx * 16;
                if (baseX >= 384 || baseX + 16 <= 0) continue;
                const int px0 = (baseX < 0) ? -baseX : 0;
                const int px1 = (baseX + 16 > 384) ? (384 - baseX) : 16;
                const u32 t = ((u32)code + (u32)by * (u32)bw + (u32)bx) & 0xFFFFu;
                const u32 tileBase4 = 0x20000u + t * 256u;
                for (int py = py0; py < py1; py++) {
                    const int pyf = vfl ? (15 - py) : py;
                    const u32 rowBase = tileBase4 + (u32)(pyf >> 3) * 128u + (u32)((pyf & 7) * 4);
                    if (rowBase + 67u >= sizeof(gfxRam)) continue;
                    const u8* subL = &gfxRam[rowBase];
                    const u8* subR = &gfxRam[rowBase + 64u];
                    if ((subL[0] | subL[1] | subL[2] | subL[3] |
                         subR[0] | subR[1] | subR[2] | subR[3]) == 0) continue;
                    u16* const fbRow = &fbCps2[(baseY + py) * 384 + baseX];
                    for (int px = px0; px < px1; px++) {
                        const int pxf = hfl ? (15 - px) : px;
                        const u8 b = ((pxf & 8) ? subR : subL)[(pxf & 7) >> 1];
                        const u8 ci = ((pxf & 1) == 0) ? (u8)(b >> 4) : (u8)(b & 0x0F);
                        if (!ci) continue;
                        fbRow[px] = pal565[(palBase + ci) & 0xFFF];
                        drew = true;
                    }
                }
            }
        }
        if (drew) spritesDrawn++;
    }
}

// ===== R1303: QSound（16 通道 ADPCM）=====

bool CPS2::LoadQsRom(const std::vector<u8>& data)
{
    if (data.empty()) return false;
    qsRom = data;
    return true;
}

void CPS2::QsStart(int ch, u32 pos, u32 len, u32 rate, u8 volL, u8 volR)
{
    if (ch < 0 || ch >= 16) return;
    QsCh& c = qsCh[ch];
    c.prev = 0;
    c.step = 127;
    c.pos = pos;
    c.acc = 0;
    c.samples = 0;
    c.rate = (rate == 0) ? 1 : rate;
    c.volL = volL > 63 ? 63 : volL;
    c.volR = volR > 63 ? 63 : volR;
    // R1781: 防 len==0、pos 越界及 pos+len 32 位回绕
    if (len == 0 || pos >= qsRom.size()) {
        c.end = pos;
        c.playing = false;
        return;
    }
    const u64 end64 = (u64)pos + (u64)len;
    c.end = (end64 > (u64)qsRom.size()) ? (u32)qsRom.size() : (u32)end64;
    c.playing = true;
}

void CPS2::QsStop(int ch)
{
    if (ch < 0 || ch >= 16) return;
    qsCh[ch].playing = false;
}

s32 CPS2::QsNext(QsCh& c)
{
    if (!c.playing) return 0;
    if (c.pos >= c.end || c.pos >= qsRom.size()) { c.playing = false; return 0; }
    c.acc += 1;
    if (c.acc < c.rate) return 0;
    c.acc = 0;

    const u8 b = qsRom[c.pos];
    const u8 nib = (c.samples & 1) ? (b & 0x0F) : (b >> 4);
    // **复用 NeoGeo 的解码器** —— 同一套 4 位 ADPCM 算法
    const s32 s = NeoGeo::AdpcmDecode(c.prev, c.step, nib);
    c.samples++;
    if ((c.samples & 1) == 0) c.pos++;
    qsTotal++;
    return s;
}

void CPS2::QsMix(s32& outL, s32& outR)
{
    s32 l = 0, r = 0;
    for (int i = 0; i < 16; i++) {
        QsCh& c = qsCh[i];
        if (!c.playing) continue;
        const s32 s = QsNext(c);
        // 音量 0..63，按 64 归一
        l += (s * (s32)c.volL) / 64;
        r += (s * (s32)c.volR) / 64;
    }
    outL = l;
    outR = r;
}

// ===== R1304: 中断 + 存档 =====

void CPS2::IrqTick()
{
    regVBlank = gfxRam[0x2100];
    if (regVBlank & 0x01) {
        irqPending |= kIrqVblank;
        irqVblankCount++;
        m68k_set_irq((unsigned)kIrqVblank);
    }
}

void CPS2::IrqAck()
{
    if (irqPending) irqAckCount++;
    irqPending = 0;
    m68k_set_irq(0);
}

u32 CPS2::StateSize()
{
    // magic(4) + mainRam(64K) + gfxRam(192K) + irq(4) + keymask(4)
    return 4u + 0x10000u + 0x30000u + 8u;
}

bool CPS2::SaveState(std::vector<u8>& out) const
{
    out.clear();
    out.reserve(StateSize());
    const u32 mg = kStateMagic;
    out.push_back((u8)(mg & 0xFF)); out.push_back((u8)((mg >> 8) & 0xFF));
    out.push_back((u8)((mg >> 16) & 0xFF)); out.push_back((u8)((mg >> 24) & 0xFF));
    out.insert(out.end(), mainRam, mainRam + sizeof(mainRam));
    out.insert(out.end(), gfxRam, gfxRam + sizeof(gfxRam));
    out.push_back(irqPending);
    out.push_back(regVBlank);
    out.push_back(0); out.push_back(0);
    out.push_back((u8)(keymask & 0xFF)); out.push_back((u8)(keymask >> 8));
    out.push_back(0); out.push_back(0);
    return out.size() == StateSize();
}

bool CPS2::LoadState(const std::vector<u8>& in)
{
    // **长度必须精确相等** —— 垃圾/截断/空一律拒绝
    if (in.size() != StateSize()) return false;
    const u32 mg = (u32)in[0] | ((u32)in[1] << 8) | ((u32)in[2] << 16) | ((u32)in[3] << 24);
    if (mg != kStateMagic) return false;      // 魔数校验，防"长度对但内容是垃圾"
    size_t o = 4;
    std::memcpy(mainRam, in.data() + o, sizeof(mainRam)); o += sizeof(mainRam);
    std::memcpy(gfxRam, in.data() + o, sizeof(gfxRam)); o += sizeof(gfxRam);
    irqPending = in[o];
    regVBlank = in[o + 1];
    keymask = (u16)(in[o + 4] | (in[o + 5] << 8));
    return true;
}

// ===== R1307: 内置测试图案（gfxRam 全空时用）=====

void CPS2::FillBuiltinPattern()
{
    auto setPal = [&](int idx, u16 v) {
        gfxRam[idx * 2] = (u8)(v >> 8);
        gfxRam[idx * 2 + 1] = (u8)(v & 0xFF);
    };
    setPal(0, 0x0010);   // 深蓝底
    setPal(1, 0x0FFF);   // 青
    setPal(2, 0x0F00);   // 红
    setPal(3, 0x0FFF);   // 白

    // 层 0 瓦片 0：棋盘
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            const u8 v = ((x + y) & 1) ? 0x11 : 0x22;
            const u32 off = 0x16000u + (u32)(y * 8 + x) / 2;
            if (x & 1) gfxRam[off] = (u8)((gfxRam[off] & 0xF0) | v);
            else       gfxRam[off] = (u8)((gfxRam[off] & 0x0F) | (v << 4));
        }
    // 层 0 瓦片 1：对角线
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x++) {
            const u8 v = (x == y) ? 0x33 : 0x00;
            const u32 off = 0x16040u + (u32)(y * 8 + x) / 2;
            if (x & 1) gfxRam[off] = (u8)((gfxRam[off] & 0xF0) | v);
            else       gfxRam[off] = (u8)((gfxRam[off] & 0x0F) | (v << 4));
        }

    // 层 0 层图（R1311m: 64×64 条目，与 TilePix 的索引方式一致）
    //   边框用瓦片 1（对角线）、内部棋盘用瓦片 0
    for (int gy = 0; gy < 64; gy++) {
        for (int gx = 0; gx < 64; gx++) {
            const u32 e = 0x6000u + (u32)(gy * 64 + gx) * 4u;
            const u16 code = (gy == 0 || gy == 63 || gx == 0 || gx == 63) ? 1 : 0;
            gfxRam[e] = (u8)(code >> 8); gfxRam[e + 1] = (u8)(code & 0xFF);
            gfxRam[e + 2] = 0; gfxRam[e + 3] = 0;
        }
    }
    usingBuiltinPattern = true;
}
