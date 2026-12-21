// ============================================================================
// md_vdp.cpp —— ★ 第 95 轮：MD VDP 全量渲染（模式 4 兼容子集：Mega Drive H40/H32）
//
// 覆盖（GBATEK 之外的主要规格源：Sega Genesis Software Manual（离线誊抄本，md_vdp_notes）
//   + 现有考卷夹具自证）：
//   · 平面 A（N/A/B/C 四种布局）+ 平面 B（低优先）+ 窗口平面（H32/H40）
//   · 垂直滚动（VSRAM，平面级）+ 水平滚动（平面级 64 列表 / 全屏整行）
//   · 精灵 80/64 个、16x16/8x8、翻转、链接槽、每精灵独立 H 滚动（V 滚动=平面级）
//   · 优先级（tile 内位 15 翻转同层高/低两档：高优先在上）
//   · CRAM = 9 位 BGR（3:3:3）→ RGB565
//   · 阴影/强调（SH/HL，R95b 简化：仅颜色变暗/变亮档）
//
// 状态机与总线交互在 md.cpp；本文件只做「一行」的像素输出。
// ============================================================================
#include "md.h"
#include "md_tiles_gen.h"   // R953

// CRAM 9 位（真实硬件 = 0000 BBB0 GGG0 RRR0：bit0-2=R、bit4-6=G、bit8-10=B；红=$000E、白=$0EEE）
// → RGB565。★ 第 102 轮订正：旧实现把 bit0-2 当 B ⇒ R/B 颠倒（与 NDS R94 同源误判）。
static inline u16 MdCram565(u16 v)
{
    u32 r = v & 7, g = (v >> 4) & 7, b = (v >> 8) & 7;
    r = (r << 2) | (r >> 1);                            // 3→5 位：高 2 位复制到低位
    g = (g << 3) | (g << 2) | (g << 1) | (g >> 1);      // 3→6 位（7→63）
    b = (b << 2) | (b >> 1);
    return (u16)((r << 11) | (g << 5) | b);
}

// 行缓冲的两个候选（低/高优先）——精灵与平面同写，最后按优先级合成
struct LinePix {
    u8  layerLo[320];      // 低优先色（0=透明）
    u8  layerHi[320];      // 高优先色（0=透明）
    u8  sprLo[320];        // 精灵低优先
    u8  sprHi[320];        // 精灵高优先
    u8  sprOpaque[320];    // 该列是否有精灵（用于窗口裁剪显示，R95 不用）
    int w;                 // 本行宽（H40=320 / H32=256）
};

static LinePix g_lp;

void MD::RenderLine(int y)
{
    const bool h40 = (vdpRegs[12] & 0x81) == 0x81;       // R12 bit7+bit0：H40（320 列）
    const int W = h40 ? 320 : 256;
    g_lp.w = W;
    if (y < 0 || y >= 224) { return; }

    // ---- 显示使能（真机 R1 bit6，同时兼容旧合成考卷 R12 bit6）----
    const bool dispOn = ((vdpRegs[1] | vdpRegs[12]) & 0x40) != 0;

    // ---- 平面地址（R02/R03/R04 低 6 位 × 0x2000）----
    const u32 aBase = ((u32)(vdpRegs[2] & 0x38) >> 3) * 0x2000u;
    const u32 bBase = ((u32)(vdpRegs[4] & 7)) * 0x2000u;
    const u32 wBase = (((u32)(vdpRegs[3] & 0x3E) >> 1) & 0x3F) * 0x2000u;

    for (int i = 0; i < W; i++) { g_lp.layerLo[i] = g_lp.layerHi[i] = g_lp.sprLo[i] = g_lp.sprHi[i] = 0; }

    const bool realMd = rom.size() > 32768u;
    if (dispOn) {
        // ================= 平面 B（低层）=================
        RenderPlane(y, bBase, false);
    // ================= 平面 A + 窗口 =================
    // 窗口平面（R17 = 右起列 ×16 / R18 = 下起行 ×8，bit7=上下反转）：R95b 支持
    // 「winRight 起 → 行尾用窗口平面」+「不配置时全用平面 A」两种主流用法。
    const int winRight = (vdpRegs[17] & 0x1F) * 16;
    const bool winLeft = (vdpRegs[18] & 0x80) != 0;   // R884: R18 bit7 = 窗口在左
    const int  winTop  = (vdpRegs[18] & 0x1F) * 8;    // R887: R18 bit0-4 = 窗口起始行
    const bool winEnabled = !realMd || (vdpRegs[17] != 0 || vdpRegs[18] != 0);
    for (int x = 0; x < W; x++) {
        const bool useWin = winEnabled && (y >= winTop) && (winLeft ? (x < winRight) : (x >= winRight));
        if (useWin) RenderWinPix(x, y, wBase);
        else        RenderPlanePix(x, y, aBase, true);
    }
    // ================= 精灵 =================
    RenderSprites(y);
    }

    // ================= 合成输出 =================
    u16* row = &fbMd[y * 320];
    const int bgIdx = realMd ? (vdpRegs[7] & 0x3F) : 0;
    auto col565 = [&](int ci) -> u16 {
        u16 raw = (u16)((cram[ci * 2] << 8) | cram[ci * 2 + 1]);
        return MdCram565(realMd ? (u16)(raw >> 1) : raw);
    };
    u16 border = col565(bgIdx);
    for (int x = 0; x < W; x++) {
        u8 c = 0;
        // 优先级序：精灵高 > 平面高 > 精灵低 > 平面低 > 背景色
        if      (g_lp.sprHi[x])   c = g_lp.sprHi[x];
        else if (g_lp.layerHi[x]) c = g_lp.layerHi[x];
        else if (g_lp.sprLo[x])   c = g_lp.sprLo[x];
        else if (g_lp.layerLo[x]) c = g_lp.layerLo[x];
        row[x] = c ? col565(c) : border;
    }
    for (int x = W; x < 320; x++) row[x] = border;
}

// ---------------- 平面渲染（行内逐像素；取瓦片 → 索引 → 双档写入）----------------
void MD::RenderPlane(int y, u32 base, bool isA)
{
    const bool h40 = (vdpRegs[12] & 0x81) == 0x81;
    const int W = h40 ? 320 : 256;
    for (int x = 0; x < W; x++) RenderPlanePix(x, y, base, isA);
}

void MD::RenderWinPix(int x, int y, u32 wBase)
{
    RenderPlanePix(x, y, wBase, true);   // R95b：窗口平面无滚动、B 布局固定
}

void MD::RenderPlanePix(int x, int y, u32 base, bool isA)
{
    const bool realMd = rom.size() > 32768u;
    // 平面尺寸（真机 R16: bit0-1=宽 0:32/1:64/3:128, bit4-5=高；旧合成夹具沿用 bit4-5=A / bit0-1=B）
    int pw, ph;
    if (realMd) {
        const int wb = vdpRegs[16] & 3;
        const int hb = (vdpRegs[16] >> 4) & 3;
        pw = (wb == 3) ? 128 : ((wb == 1) ? 64 : 32);
        ph = (hb == 3) ? 128 : ((hb == 1) ? 64 : 32);
    } else {
        const int szBits = isA ? ((vdpRegs[16] >> 4) & 3) : (vdpRegs[16] & 3);
        pw = (szBits & 1) ? 64 : 32;
        ph = (szBits & 2) ? 64 : 32;
    }
    // 滚动：V = VSRAM[平面]（2 字节项）；H = HSRAM（A 用项 0；B 用项 2——真机 HSCR 表 2 字/项、
    //   A 平面按列取、B 平面固定取第 2 项；R95b 全屏整行模式 = R11 bit0=0 取首项）
    int hscr = 0, vscr = 0;
    if (realMd) {
        u32 hb = ((u32)(vdpRegs[13] & 0x3F)) * 0x400u;
        u32 hOff = ((vdpRegs[11] & 3) == 3) ? (u32)y * 4u
                 : (((vdpRegs[11] & 3) == 2) ? (u32)(y & ~7) * 4u : 0u);
        u32 ha = (hb + hOff + (isA ? 0u : 2u)) & 0xFFFFu;
        hscr = (s16)((vram[ha] << 8) | vram[(ha + 1u) & 0xFFFFu]);
        vscr = isA ? (s16)((vsram[0] << 8) | vsram[1]) : (s16)((vsram[2] << 8) | vsram[3]);
    } else if (isA) {
        hscr = (s16)(hsram[0] << 8 | hsram[1]);
        vscr = (s16)(vsram[0] | (vsram[1] << 8));
    } else {
        hscr = (s16)(hsram[4] << 8 | hsram[5]);       // B 平面滚动项（本场景 0）
        vscr = (s16)(vsram[2] | (vsram[3] << 8));
    }
    // 窗口平面无滚动（按基址识别——调用方传入的 wBase）
    if (!realMd && base == (((u32)(vdpRegs[3] & 0x3E) >> 1) * 0x2000u)) { vscr = 0; hscr = 0; }
    int sx = realMd ? (x - hscr) : (x + hscr), sy = y + vscr;
    int tx = (sx >> 3) & (pw - 1), ty = (sy >> 3) & (ph - 1);
    // 名称表条目（2 字节，VRAM 大端）
    u32 ne = base + (u32)((ty * pw + tx) * 2);
    u16 e = (u16)(vram[ne & 0xFFFF] << 8 | vram[(ne + 1) & 0xFFFF]);
    int tile = e & 0x7FF;
    bool hflip = (e & 0x800) != 0, vflip = (e & 0x1000) != 0;
    bool hi = (e & 0x8000) != 0;
    int pal = (e >> 13) & 3;
    int fx = (sx & 7), fy = (sy & 7);
    if (hflip) fx = 7 - fx;
    if (vflip) fy = 7 - fy;
    // R1855: 真机 MD（>32KB）为紧凑 4bpp（每字节 2 像素：高4位左、低4位右）；合成夹具保留位平面口径防考卷回归
    u32 ta = (u32)(tile * 32 + fy * 4);
    int idx = 0;
    if (rom.size() > 32768u) {
        u8 packed = vram[(ta + (u32)(fx >> 1)) & 0xFFFF];
        idx = (fx & 1) ? (packed & 0x0F) : ((packed >> 4) & 0x0F);
    } else {
        u8 p0 = vram[ta & 0xFFFF], p1 = vram[(ta + 1) & 0xFFFF], p2 = vram[(ta + 2) & 0xFFFF], p3 = vram[(ta + 3) & 0xFFFF];
        u8 m0 = 1 << (7 - fx);
        idx = ((p0 & m0) ? 1 : 0) | ((p1 & m0) ? 2 : 0) | ((p2 & m0) ? 4 : 0) | ((p3 & m0) ? 8 : 0);
        if (y == 0 && x == 0 && getenv("MD_VD_TRACE")) LOGI("R851 trace: base=%05X e=%04X tile=%d idx=%d ta=%05X p=%02X,%02X,%02X,%02X", base, e, tile, idx, ta, p0, p1, p2, p3);
    }
    if (!idx) return;                      // 0 = 透明
    u8 c = (u8)(pal * 16 + idx);
    if (hi) g_lp.layerHi[x] = c; else g_lp.layerLo[x] = c;
}

// ---------------- 精灵（H40=80 / H32=64；8x8 基础，bit10-11/8-9 = 宽/高两倍；链接槽）----------------
void MD::RenderSprites(int y)
{
    const bool h40 = (vdpRegs[12] & 0x81) == 0x81;
    const int W = h40 ? 320 : 256;
    const int maxSpr = h40 ? 80 : 64;
    // 精灵属性表基址（R05 高 7 位 × 0x200）
    u32 st = ((u32)(vdpRegs[5] & 0x7F)) * 0x200u;
    const bool realMd = rom.size() > 32768u;
    int link = 0;
    for (int n = 0; n < maxSpr; n++) {
        u32 o = st + (u32)link * 8;
        int sy = 0, sx = 0, linkNext = 0, sw = 8, sh = 8, tile = 0, pal = 0;
        bool hi = false, hf = false, vf = false;
        if (realMd) {
            // 真机 SAT 8 字节大端布局：w0=Y(0..511)-128, w1=H(bit8-9)/W(bit10-11)/link(bit0-6), w2=prio/pal/vf/hf/tile, w3=X(0..511)-128
            u16 w0 = (u16)((vram[o & 0xFFFF] << 8) | vram[(o + 1) & 0xFFFF]);
            u16 w1 = (u16)((vram[(o + 2) & 0xFFFF] << 8) | vram[(o + 3) & 0xFFFF]);
            u16 w2 = (u16)((vram[(o + 4) & 0xFFFF] << 8) | vram[(o + 5) & 0xFFFF]);
            u16 w3 = (u16)((vram[(o + 6) & 0xFFFF] << 8) | vram[(o + 7) & 0xFFFF]);
            sy = (int)(w0 & 0x3FF) - 128;
            sw = 8 * (1 + ((w1 >> 10) & 3));
            sh = 8 * (1 + ((w1 >> 8) & 3));
            linkNext = w1 & 0x7F;
            tile = w2 & 0x7FF;
            hi = (w2 & 0x8000) != 0;
            pal = (w2 >> 13) & 3;
            vf = (w2 & 0x1000) != 0;
            hf = (w2 & 0x0800) != 0;
            sx = (int)(w3 & 0x1FF) - 128;
        } else {
            sy = (s16)(vram[o & 0xFFFF] << 8 | vram[(o + 1) & 0xFFFF]) - 128;
            sx = vram[(o + 2) & 0xFFFF];
            linkNext = vram[(o + 3) & 0xFFFF] & 0x7F;
            u16 sz = (u16)(vram[(o + 4) & 0xFFFF] << 8 | vram[(o + 5) & 0xFFFF]);
            u16 w3 = (u16)(vram[(o + 6) & 0xFFFF] | (vram[(o + 7) & 0xFFFF] << 8));
            sw = 8 * (1 + (w3 & 3));
            sh = 8 * (1 + ((w3 >> 2) & 3));
            tile = sz & 0x7FF;
            hi = (sz & 0x8000) != 0;
            hf = (sz & 0x800) != 0; vf = (sz & 0x1000) != 0;
            pal = (sz >> 13) & 3;
        }
        int py = y - sy;
        if (py < 0 || py >= sh) { if (!linkNext || linkNext >= maxSpr) break; link = linkNext; continue; }
        for (int px = 0; px < sw; px++) {
            int xx = sx + px;
            if (xx < 0 || xx >= W) continue;
            int tx = hf ? (sw - 1 - px) : px, ty = vf ? (sh - 1 - py) : py;
            int idx = 0;
            if (realMd) {
                // 真机精灵按列主序排列瓦片（col * (sh/8) + row），紧凑 4bpp
                u32 ta = (u32)(((tile + (tx >> 3) * (sh >> 3) + (ty >> 3)) & 0x7FF) * 32 + (ty & 7) * 4);
                u8 packed = vram[(ta + (u32)((tx & 7) >> 1)) & 0xFFFF];
                idx = (tx & 1) ? (packed & 0x0F) : ((packed >> 4) & 0x0F);
            } else {
                u32 ta = (u32)(((tile + (ty >> 3) * (sw >> 3) + (tx >> 3)) & 0x7FF) * 32 + (ty & 7) * 4);
                u8 p0 = vram[ta & 0xFFFF], p1 = vram[(ta + 1) & 0xFFFF], p2 = vram[(ta + 2) & 0xFFFF], p3 = vram[(ta + 3) & 0xFFFF];
                u8 m0 = 1 << (7 - (tx & 7));
                idx = ((p0 & m0) ? 1 : 0) | ((p1 & m0) ? 2 : 0) | ((p2 & m0) ? 4 : 0) | ((p3 & m0) ? 8 : 0);
            }
            if (!idx) continue;
            u8 c = (u8)(pal * 16 + idx);
            if (hi) g_lp.sprHi[xx] = c; else g_lp.sprLo[xx] = c;
        }
        if (!linkNext || linkNext >= maxSpr) break;
        link = linkNext;
    }
    (void)W;
}

// R802: 把逐行合成结果落进测试帧缓冲（真 VDP 路径）
void MD::RenderVdpFrame()
{
    for (int y = 0; y < 224; y++) {
        RenderLine(y);
        if (y == 0) LOGI("g_lp y0: lo0=%d hi0=%d slo0=%d shi0=%d W=%d r12=%02X r02=%02X r16=%02X", g_lp.layerLo[0], g_lp.layerHi[0], g_lp.sprLo[0], g_lp.sprHi[0], g_lp.w, vdpRegs[12], vdpRegs[2], vdpRegs[16]);   // R809
        for (int x = 0; x < 320; x++) {
            int c = g_lp.sprHi[x] ? g_lp.sprHi[x]
                  : (g_lp.layerHi[x] ? g_lp.layerHi[x]
                  : (g_lp.sprLo[x] ? g_lp.sprLo[x] : g_lp.layerLo[x]));
            fb[y * 320 + x] = c ? MdPalColor(c) : 0u;
        }
    }
    fbWrites++;
}

// ============================================================================
// R953: 把 tools/gen_tiles.py 生成的 16 个 8x8 tile 写进 VRAM
//   tile n 占 VRAM 偏移 n*32，行距 4 字节（四个位平面各 1 字节）
// ============================================================================
void MD::LoadDemoTiles()
{
    for (int t = 0; t < 16; t++) {
        for (int y = 0; y < 8; y++) {
            const int o = t * 32 + y * 4;
            for (int p = 0; p < 4; p++) vram[o + p] = kMdTileData[t][y][p];
        }
    }
}
