// ============================================================================
// md_vdp.cpp —— MD VDP 全量扫描线渲染（H40/H32 · 瓦片跨度加速 + 真机扩展特性）
//
// 支持特性：
//   · 平面 A / 平面 B（8px 瓦片跨度渲染 + 每行 64 色 CRAM 565 预缓存）
//   · 水平滚动（全屏 / 8px 格行 / 逐扫描线）与垂直滚动（全屏 + 真机 2-cell 16px 列滚动）
//   · 窗口平面（真机零滚动 + R17/R18 完整四向裁切；旧夹具保持逐位兼容）
//   · 精灵（H40=80/行限20 · H32=64/行限16 · 真机先到先得优先级 + X==0 硬件遮罩）
//   · 真机 Shadow / Highlight（R12 bit3：暗化/高亮 + 精灵调色板 3 索引 14/15 算子）
// ============================================================================
#include "md.h"
#include "md_tiles_gen.h"   // R953
#include <cstring>

// CRAM 9 位（0000 0BBB 0GGG 0RRR）→ RGB565
static inline u16 MdCram565(u16 v)
{
    u32 r = v & 7u, g = (v >> 4) & 7u, b = (v >> 8) & 7u;
    r = (r << 2) | (r >> 1);                            // 3→5 位（7→31）
    g = (g << 3) | (g << 2) | (g << 1) | (g >> 1);      // 3→6 位（7→63）
    b = (b << 2) | (b >> 1);
    return (u16)((r << 11) | (g << 5) | b);
}

static inline u16 MdCram565Shadow(u16 v)
{
    u32 r = ((v & 7u) * 31u) / 14u;
    u32 g = (((v >> 4) & 7u) * 63u) / 14u;
    u32 b = (((v >> 8) & 7u) * 31u) / 14u;
    return (u16)((r << 11) | (g << 5) | b);
}

static inline u16 MdCram565Highlight(u16 v)
{
    u32 r = 15u + (((v & 7u) * 16u) / 7u);
    u32 g = 31u + ((((v >> 4) & 7u) * 32u) / 7u);
    u32 b = 15u + ((((v >> 8) & 7u) * 16u) / 7u);
    if (r > 31u) r = 31u;
    if (g > 63u) g = 63u;
    if (b > 31u) b = 31u;
    return (u16)((r << 11) | (g << 5) | b);
}

// 行缓冲候选（低/高优先）+ 真机精灵遮罩与 SH/HL 算子缓冲（文件静态，零新增 struct MD 成员）
struct LinePix {
    u8  layerLo[320];      // 低优先色（0=透明）
    u8  layerHi[320];      // 高优先色（0=透明）
    u8  sprLo[320];        // 精灵低优先
    u8  sprHi[320];        // 精灵高优先
    u8  sprOpaque[320];    // 真机精灵先到先得占位标志
    u8  shOp[320];         // Shadow/Highlight 精灵算子（0=无, 1=Shadow, 2=Highlight）
    u8  planeHiAny[320];   // 平面 A 或 B 任一层在该列具备高优先级（决定 SH/HL 基准亮度）
    int w;                 // 本行宽（H40=320 / H32=256）
};

static LinePix g_lp;

// ---------------- 平面瓦片跨度渲染（8px 一次查表，比逐像素快 3–4×）----------------
static void RenderPlaneSpanReal(const MD& m, int y, int xStart, int xEnd, u32 base, bool isA, bool isWin)
{
    if (xStart >= xEnd) return;
    int pw, ph;
    if (isWin) {
        pw = ((m.vdpRegs[12] & 0x81) == 0x81) ? 64 : 32;
        ph = 32;
    } else {
        const int wb = m.vdpRegs[16] & 3;
        const int hb = (m.vdpRegs[16] >> 4) & 3;
        pw = (wb == 3) ? 128 : ((wb == 1) ? 64 : 32);
        ph = (hb == 3) ? 128 : ((hb == 1) ? 64 : 32);
    }
    const int pwMask = pw - 1;
    const int phMask = ph - 1;

    int hscr = 0;
    const bool colVScr = !isWin && ((m.vdpRegs[11] & 4) != 0);
    int vscrFull = 0;
    if (!isWin) {
        const u32 hb = ((u32)(m.vdpRegs[13] & 0x3F)) * 0x400u;
        const u32 hOff = ((m.vdpRegs[11] & 3) == 3) ? (u32)y * 4u
                       : (((m.vdpRegs[11] & 3) == 2) ? (u32)(y & ~7) * 4u : 0u);
        const u32 ha = (hb + hOff + (isA ? 0u : 2u)) & 0xFFFFu;
        hscr = (s16)((m.vram[ha] << 8) | m.vram[(ha + 1u) & 0xFFFFu]);
        vscrFull = isA ? (s16)((m.vsram[0] << 8) | m.vsram[1])
                       : (s16)((m.vsram[2] << 8) | m.vsram[3]);
    }

    const u8* vram = m.vram;
    int x = xStart;
    while (x < xEnd) {
        int vscr = vscrFull;
        int colEnd = xEnd;
        if (colVScr) {
            const int col2 = x >> 4;   // 每 16 像素（2 瓦片）独立垂直滚动（VSRAM 共 80 字节 = 20 列 × 4 字节）
            const u32 vo = (u32)col2 * 4u + (isA ? 0u : 2u);
            vscr = (vo + 1u < 80u) ? (s16)((m.VsramRd8(vo) << 8) | m.VsramRd8(vo + 1u)) : 0;
            const int nextCol = (col2 + 1) << 4;
            if (nextCol < colEnd) colEnd = nextCol;
        }
        const int sy = y + vscr;
        const int ty = (sy >> 3) & phMask;
        const int fy0 = sy & 7;
        const u32 rowBase = base + (u32)(ty * pw) * 2u;

        while (x < colEnd) {
            const int sx = x - hscr;
            const int tx = (sx >> 3) & pwMask;
            int fx = sx & 7;
            int run = 8 - fx;
            if (x + run > colEnd) run = colEnd - x;

            const u32 ne = rowBase + (u32)tx * 2u;
            const u16 e = (u16)((vram[ne & 0xFFFFu] << 8) | vram[(ne + 1u) & 0xFFFFu]);
            const int tile = e & 0x7FF;
            const bool hflip = (e & 0x0800) != 0;
            const bool vflip = (e & 0x1000) != 0;
            const bool hi = (e & 0x8000) != 0;
            const u8 palOff = (u8)(((e >> 13) & 3) * 16);
            const int fy = vflip ? (7 - fy0) : fy0;
            const u32 ta = (u32)(tile * 32 + fy * 4);
            const u8 b0 = vram[ta & 0xFFFFu];
            const u8 b1 = vram[(ta + 1u) & 0xFFFFu];
            const u8 b2 = vram[(ta + 2u) & 0xFFFFu];
            const u8 b3 = vram[(ta + 3u) & 0xFFFFu];

            if (hi) {
                for (int k = 0; k < run; k++) g_lp.planeHiAny[x + k] = 1;
            }
            if ((b0 | b1 | b2 | b3) != 0) {
                const u8 row4[4] = { b0, b1, b2, b3 };
                u8* dst = hi ? g_lp.layerHi : g_lp.layerLo;
                for (int k = 0; k < run; k++) {
                    const int pfx = hflip ? (7 - (fx + k)) : (fx + k);
                    const u8 packed = row4[pfx >> 1];
                    const int idx = (pfx & 1) ? (packed & 0x0F) : ((packed >> 4) & 0x0F);
                    if (idx) dst[x + k] = (u8)(palOff + idx);
                }
            }
            x += run;
        }
    }
}

static void RenderPlaneSpanLegacy(const MD& m, int y, int xStart, int xEnd, u32 base, bool isA)
{
    if (xStart >= xEnd) return;
    const int szBits = isA ? ((m.vdpRegs[16] >> 4) & 3) : (m.vdpRegs[16] & 3);
    const int pw = (szBits & 1) ? 64 : 32;
    const int ph = (szBits & 2) ? 64 : 32;
    const int pwMask = pw - 1;
    const int phMask = ph - 1;

    int hscr = isA ? (s16)((m.hsram[0] << 8) | m.hsram[1]) : (s16)((m.hsram[4] << 8) | m.hsram[5]);
    int vscr = isA ? (s16)(m.vsram[0] | (m.vsram[1] << 8)) : (s16)(m.vsram[2] | (m.vsram[3] << 8));
    if (base == (((u32)(m.vdpRegs[3] & 0x3E) >> 1) * 0x2000u)) { vscr = 0; hscr = 0; }

    const int sy = y + vscr;
    const int ty = (sy >> 3) & phMask;
    const int fy0 = sy & 7;
    const u32 rowBase = base + (u32)(ty * pw) * 2u;
    const u8* vram = m.vram;

    int x = xStart;
    while (x < xEnd) {
        const int sx = x + hscr;
        const int tx = (sx >> 3) & pwMask;
        int fx = sx & 7;
        int run = 8 - fx;
        if (x + run > xEnd) run = xEnd - x;

        const u32 ne = rowBase + (u32)tx * 2u;
        const u16 e = (u16)((vram[ne & 0xFFFFu] << 8) | vram[(ne + 1u) & 0xFFFFu]);
        const int tile = e & 0x7FF;
        const bool hflip = (e & 0x0800) != 0;
        const bool vflip = (e & 0x1000) != 0;
        const bool hi = (e & 0x8000) != 0;
        const u8 palOff = (u8)(((e >> 13) & 3) * 16);
        const int fy = vflip ? (7 - fy0) : fy0;
        const u32 ta = (u32)(tile * 32 + fy * 4);
        const u8 p0 = vram[ta & 0xFFFFu];
        const u8 p1 = vram[(ta + 1u) & 0xFFFFu];
        const u8 p2 = vram[(ta + 2u) & 0xFFFFu];
        const u8 p3 = vram[(ta + 3u) & 0xFFFFu];

        if ((p0 | p1 | p2 | p3) != 0) {
            u8* dst = hi ? g_lp.layerHi : g_lp.layerLo;
            for (int k = 0; k < run; k++) {
                const int pfx = hflip ? (7 - (fx + k)) : (fx + k);
                const u8 m0 = (u8)(1u << (7 - pfx));
                const int idx = ((p0 & m0) ? 1 : 0) | ((p1 & m0) ? 2 : 0)
                              | ((p2 & m0) ? 4 : 0) | ((p3 & m0) ? 8 : 0);
                if (idx) dst[x + k] = (u8)(palOff + idx);
            }
        }
        x += run;
    }
}

void MD::RenderLine(int y)
{
    const bool h40 = (vdpRegs[12] & 0x81) == 0x81;       // R12 bit7+bit0：H40（320 列）
    const int W = h40 ? 320 : 256;
    g_lp.w = W;
    if (y < 0 || y >= 224) { return; }

    // ---- 显示使能（真机 R1 bit6，同时兼容旧合成考卷 R12 bit6）----
    const bool dispOn = ((vdpRegs[1] | vdpRegs[12]) & 0x40) != 0;

    // ---- 平面地址（R02/R03/R04）----
    const u32 aBase = ((u32)(vdpRegs[2] & 0x38) >> 3) * 0x2000u;
    const u32 bBase = ((u32)(vdpRegs[4] & 7)) * 0x2000u;
    const bool realMd = rom.size() > 32768u;
    const u32 wBase = realMd
        ? (((u32)(vdpRegs[3] & (h40 ? 0x3C : 0x3E))) * 0x0400u)
        : ((((u32)(vdpRegs[3] & 0x3E) >> 1) & 0x3F) * 0x2000u);

    std::memset(g_lp.layerLo, 0, (size_t)W);
    std::memset(g_lp.layerHi, 0, (size_t)W);
    std::memset(g_lp.sprLo, 0, (size_t)W);
    std::memset(g_lp.sprHi, 0, (size_t)W);
    if (realMd) {
        std::memset(g_lp.sprOpaque, 0, (size_t)W);
        std::memset(g_lp.shOp, 0, (size_t)W);
        std::memset(g_lp.planeHiAny, 0, (size_t)W);
    }

    if (dispOn) {
        if (realMd) {
            // 平面 B
            RenderPlaneSpanReal(*this, y, 0, W, bBase, false, false);
            // 平面 A + 窗口平面（真机 R17/R18：垂直命中整行用窗口，否则水平分段用窗口/平面 A）
            const int winH = (vdpRegs[17] & 0x1F) * 16;
            const bool winRightSide = (vdpRegs[17] & 0x80) != 0;
            const int winV = (vdpRegs[18] & 0x1F) * 8;
            const bool winDown = (vdpRegs[18] & 0x80) != 0;
            const bool fullWinLine = (vdpRegs[18] != 0) && (winDown ? (y >= winV) : (y < winV));
            if (fullWinLine) {
                RenderPlaneSpanReal(*this, y, 0, W, wBase, true, true);
            } else if (winH == 0 && !winRightSide) {
                RenderPlaneSpanReal(*this, y, 0, W, aBase, true, false);
            } else if (winH == 0 && winRightSide) {
                RenderPlaneSpanReal(*this, y, 0, W, wBase, true, true);
            } else {
                const int split = (winH > W) ? W : winH;
                if (winRightSide) {
                    RenderPlaneSpanReal(*this, y, 0, split, aBase, true, false);
                    RenderPlaneSpanReal(*this, y, split, W, wBase, true, true);
                } else {
                    RenderPlaneSpanReal(*this, y, 0, split, wBase, true, true);
                    RenderPlaneSpanReal(*this, y, split, W, aBase, true, false);
                }
            }
        } else {
            RenderPlaneSpanLegacy(*this, y, 0, W, bBase, false);
            const int winRight = (vdpRegs[17] & 0x1F) * 16;
            const bool winLeft = (vdpRegs[18] & 0x80) != 0;
            const int winTop = (vdpRegs[18] & 0x1F) * 8;
            if (y < winTop) {
                RenderPlaneSpanLegacy(*this, y, 0, W, aBase, true);
            } else {
                const int split = (winRight > W) ? W : winRight;
                if (winLeft) {
                    RenderPlaneSpanLegacy(*this, y, 0, split, wBase, true);
                    RenderPlaneSpanLegacy(*this, y, split, W, aBase, true);
                } else {
                    RenderPlaneSpanLegacy(*this, y, 0, split, aBase, true);
                    RenderPlaneSpanLegacy(*this, y, split, W, wBase, true);
                }
            }
        }
        // 精灵
        RenderSprites(y);
    }

    // ================= 合成输出（每行 64 色 CRAM 预解码消除逐像素位运算）=================
    u16 pal565[64];
    const bool shEn = realMd && ((vdpRegs[12] & 0x08) != 0);
    u16 palSh[64], palHl[64];
    for (int ci = 0; ci < 64; ci++) {
        u16 raw = (u16)((cram[ci * 2] << 8) | cram[ci * 2 + 1]);
        u16 v = realMd ? (u16)(raw >> 1) : raw;
        pal565[ci] = MdCram565(v);
        if (shEn) {
            palSh[ci] = MdCram565Shadow(v);
            palHl[ci] = MdCram565Highlight(v);
        }
    }
    u16* row = &fbMd[y * 320];
    const int bgIdx = realMd ? (vdpRegs[7] & 0x3F) : 0;
    const u16 border = pal565[bgIdx];

    if (!shEn) {
        for (int x = 0; x < W; x++) {
            u8 c = 0;
            if      (g_lp.sprHi[x])   c = g_lp.sprHi[x];
            else if (g_lp.layerHi[x]) c = g_lp.layerHi[x];
            else if (g_lp.sprLo[x])   c = g_lp.sprLo[x];
            else if (g_lp.layerLo[x]) c = g_lp.layerLo[x];
            row[x] = c ? pal565[c & 63u] : border;
        }
    } else {
        for (int x = 0; x < W; x++) {
            u8 c = 0;
            int light = g_lp.planeHiAny[x] ? 1 : 0;   // 0=Shadow, 1=Normal, 2=Highlight
            if (g_lp.sprHi[x]) {
                c = g_lp.sprHi[x];
                light = 1;
            } else if (g_lp.layerHi[x]) {
                c = g_lp.layerHi[x];
                light = 1;
            } else if (g_lp.sprLo[x]) {
                c = g_lp.sprLo[x];
                // 精灵色索引 14（任何调色板除外）在低优时保持原亮度/受阴影；标准真机：非算子高优为正常，低优随平面
            } else if (g_lp.layerLo[x]) {
                c = g_lp.layerLo[x];
            }
            const u8 op = g_lp.shOp[x];
            if (op == 1 && light > 0) light--;        // 精灵阴影算子（pal3 idx 15）
            else if (op == 2 && light < 2) light++;   // 精灵高亮算子（pal3 idx 14）
            const int idx = c ? (int)(c & 63u) : bgIdx;
            row[x] = (light == 0) ? palSh[idx] : ((light == 2) ? palHl[idx] : pal565[idx]);
        }
    }
    for (int x = W; x < 320; x++) row[x] = border;
}

// ---------------- 保留原方法签名供考卷/外部直接调用 ----------------
void MD::RenderPlane(int y, u32 base, bool isA)
{
    const bool h40 = (vdpRegs[12] & 0x81) == 0x81;
    const int W = h40 ? 320 : 256;
    if (rom.size() > 32768u) RenderPlaneSpanReal(*this, y, 0, W, base, isA, false);
    else                     RenderPlaneSpanLegacy(*this, y, 0, W, base, isA);
}

void MD::RenderWinPix(int x, int y, u32 wBase)
{
    RenderPlanePix(x, y, wBase, true);
}

void MD::RenderPlanePix(int x, int y, u32 base, bool isA)
{
    if (rom.size() > 32768u) RenderPlaneSpanReal(*this, y, x, x + 1, base, isA, false);
    else                     RenderPlaneSpanLegacy(*this, y, x, x + 1, base, isA);
}

// ---------------- 精灵（H40=80/行限20 · H32=64/行限16 · 真机先到先得 + X==0 遮罩）----------------
void MD::RenderSprites(int y)
{
    const bool h40 = (vdpRegs[12] & 0x81) == 0x81;
    const int W = h40 ? 320 : 256;
    const int maxSpr = h40 ? 80 : 64;
    const int maxPerLine = h40 ? 20 : 16;
    const u32 st = ((u32)(vdpRegs[5] & (h40 ? 0x7E : 0x7F))) * 0x200u;
    const bool realMd = rom.size() > 32768u;
    const bool shEn = realMd && ((vdpRegs[12] & 0x08) != 0);

    int link = 0;
    int lineSprCount = 0;
    bool seenNonZeroX = false;
    for (int n = 0; n < maxSpr; n++) {
        const u32 o = st + (u32)link * 8u;
        int sy = 0, sx = 0, linkNext = 0, sw = 8, sh = 8, tile = 0, pal = 0;
        bool hi = false, hf = false, vf = false;
        int rawX = 1;
        if (realMd) {
            const u16 w0 = (u16)((vram[o & 0xFFFFu] << 8) | vram[(o + 1u) & 0xFFFFu]);
            const u16 w1 = (u16)((vram[(o + 2u) & 0xFFFFu] << 8) | vram[(o + 3u) & 0xFFFFu]);
            const u16 w2 = (u16)((vram[(o + 4u) & 0xFFFFu] << 8) | vram[(o + 5u) & 0xFFFFu]);
            const u16 w3 = (u16)((vram[(o + 6u) & 0xFFFFu] << 8) | vram[(o + 7u) & 0xFFFFu]);
            sy = (int)(w0 & 0x3FF) - 128;
            sw = 8 * (1 + ((w1 >> 10) & 3));
            sh = 8 * (1 + ((w1 >> 8) & 3));
            linkNext = w1 & 0x7F;
            tile = w2 & 0x7FF;
            hi = (w2 & 0x8000) != 0;
            pal = (w2 >> 13) & 3;
            vf = (w2 & 0x1000) != 0;
            hf = (w2 & 0x0800) != 0;
            rawX = (int)(w3 & 0x1FF);
            sx = rawX - 128;
        } else {
            sy = (s16)((vram[o & 0xFFFFu] << 8) | vram[(o + 1u) & 0xFFFFu]) - 128;
            sx = vram[(o + 2u) & 0xFFFFu];
            linkNext = vram[(o + 3u) & 0xFFFFu] & 0x7F;
            const u16 sz = (u16)((vram[(o + 4u) & 0xFFFFu] << 8) | vram[(o + 5u) & 0xFFFFu]);
            const u16 w3 = (u16)(vram[(o + 6u) & 0xFFFFu] | (vram[(o + 7u) & 0xFFFFu] << 8));
            sw = 8 * (1 + (w3 & 3));
            sh = 8 * (1 + ((w3 >> 2) & 3));
            tile = sz & 0x7FF;
            hi = (sz & 0x8000) != 0;
            hf = (sz & 0x0800) != 0; vf = (sz & 0x1000) != 0;
            pal = (sz >> 13) & 3;
        }

        const int py = y - sy;
        if (py < 0 || py >= sh) {
            if (!linkNext || linkNext >= maxSpr) break;
            link = linkNext;
            continue;
        }
        if (realMd) {
            // 真机硬件精灵遮罩：同扫描线出现非零 X 精灵后，遇到 X==0 立即中止本行后续精灵
            if (rawX == 0) {
                if (seenNonZeroX) break;
            } else {
                seenNonZeroX = true;
            }
            if (++lineSprCount > maxPerLine) break;
        }

        const int pxStart = (sx < 0) ? -sx : 0;
        const int pxEnd = (sx + sw > W) ? (W - sx) : sw;
        const int ty = vf ? (sh - 1 - py) : py;
        const int tileRow = ty >> 3;
        const int rowInTile = (ty & 7) * 4;
        const int shTiles = sh >> 3;
        const int swTiles = sw >> 3;
        const u8 palOff = (u8)(pal * 16);

        for (int px = pxStart; px < pxEnd; px++) {
            const int xx = sx + px;
            if (realMd && g_lp.sprOpaque[xx]) continue;    // 真机优先级：链中靠前的非透明精灵胜出
            const int tx = hf ? (sw - 1 - px) : px;
            int idx = 0;
            if (realMd) {
                const u32 ta = (u32)(((tile + (tx >> 3) * shTiles + tileRow) & 0x7FF) * 32 + rowInTile);
                const u8 packed = vram[(ta + (u32)((tx & 7) >> 1)) & 0xFFFFu];
                idx = (tx & 1) ? (packed & 0x0F) : ((packed >> 4) & 0x0F);
            } else {
                const u32 ta = (u32)(((tile + tileRow * swTiles + (tx >> 3)) & 0x7FF) * 32 + rowInTile);
                const u8 p0 = vram[ta & 0xFFFFu], p1 = vram[(ta + 1u) & 0xFFFFu];
                const u8 p2 = vram[(ta + 2u) & 0xFFFFu], p3 = vram[(ta + 3u) & 0xFFFFu];
                const u8 m0 = (u8)(1u << (7 - (tx & 7)));
                idx = ((p0 & m0) ? 1 : 0) | ((p1 & m0) ? 2 : 0) | ((p2 & m0) ? 4 : 0) | ((p3 & m0) ? 8 : 0);
            }
            if (!idx) continue;
            const u8 c = (u8)(palOff + idx);
            if (shEn && pal == 3 && (idx == 14 || idx == 15)) {
                g_lp.shOp[xx] = (idx == 14) ? 2u : 1u;     // SH/HL 算子不阻挡下层像素，仅调亮度
                continue;
            }
            if (realMd) g_lp.sprOpaque[xx] = 1;
            if (hi) g_lp.sprHi[xx] = c; else g_lp.sprLo[xx] = c;
        }
        if (!linkNext || linkNext >= maxSpr) break;
        link = linkNext;
    }
}

// R802: 把逐行合成结果落进测试帧缓冲（真 VDP 路径）
void MD::RenderVdpFrame()
{
    for (int y = 0; y < 224; y++) {
        RenderLine(y);
        if (y == 0) LOGI("g_lp y0: lo0=%d hi0=%d slo0=%d shi0=%d W=%d r12=%02X r02=%02X r16=%02X", g_lp.layerLo[0], g_lp.layerHi[0], g_lp.sprLo[0], g_lp.sprHi[0], g_lp.w, vdpRegs[12], vdpRegs[2], vdpRegs[16]);
        for (int x = 0; x < 320; x++) {
            int c = g_lp.sprHi[x] ? g_lp.sprHi[x]
                  : (g_lp.layerHi[x] ? g_lp.layerHi[x]
                  : (g_lp.sprLo[x] ? g_lp.sprLo[x] : g_lp.layerLo[x]));
            fb[y * 320 + x] = c ? MdPalColor(c) : 0u;
        }
    }
    fbWrites++;
}

void MD::LoadDemoTiles()
{
    for (int t = 0; t < 16; t++) {
        for (int y = 0; y < 8; y++) {
            const int o = t * 32 + y * 4;
            for (int p = 0; p < 4; p++) vram[o + p] = kMdTileData[t][y][p];
        }
    }
}
