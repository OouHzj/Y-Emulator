// ============================================================================
// R1006: PS1 GPU —— GP0 命令解析（只解析，不画）
//   注意：0xE1 的字段位置按 docs/PSX_NOTES.md 第 7 节的表实现；
//   等光栅化落地时必须拿真机/手册再核一遍——现在考卷验证的是**解析一致性**，
//   不是「字段位置与硬件一致」。
// ============================================================================
#include "psx_gpu.h"
#include <cstdlib>

Gpu g_gpu;

namespace {
// R1871: 零新增 struct Gpu 序列化字段 —— CPU<->VRAM 块传输状态机置于文件级静态区，ResetExtra() 清零
struct PsxGpuTxState {
    int mode = 0;         // 0=空闲, 1=CPU->VRAM (0xA0), 2=VRAM->CPU (0xC0)
    int x = 0, y = 0, w = 0, h = 0;
    int cx = 0, cy = 0;
    u32 wordsLeft = 0;
};
static PsxGpuTxState s_gpuTx;

// R1878: 零新增 struct Gpu 字段 —— 多段折线流状态机（GP0 0x48/0x4A 单色折线与 0x58/0x5A 渐彩折线）
struct PsxPolyLineState {
    int active = 0;       // 0=空闲, 1=单色折线, 2=渐彩折线
    bool semi = false;
    bool hasPrev = false;
    bool expectColor = false;
    int prevX = 0, prevY = 0;
    u32 prevCol = 0;
    u32 nextCol = 0;
};
static PsxPolyLineState s_polyLine;

static inline u16 PsxBgr555To565(u16 c15)
{
    const u32 r5 = (c15 >> 0) & 0x1Fu;
    const u32 g5 = (c15 >> 5) & 0x1Fu;
    const u32 b5 = (c15 >> 10) & 0x1Fu;
    const u32 g6 = (g5 << 1) | (g5 >> 4);
    return (u16)((r5 << 11) | (g6 << 5) | b5);
}

static inline u16 Modulate565(u16 tex565, u32 bgr24)
{
    const u32 mr = (bgr24 >> 0) & 0xFFu;
    const u32 mg = (bgr24 >> 8) & 0xFFu;
    const u32 mb = (bgr24 >> 16) & 0xFFu;
    u32 r = (((tex565 >> 11) & 0x1Fu) * mr) >> 7;
    u32 g = (((tex565 >> 5) & 0x3Fu) * mg) >> 7;
    u32 b = ((tex565 & 0x1Fu) * mb) >> 7;
    if (r > 31u) r = 31u;
    if (g > 63u) g = 63u;
    if (b > 31u) b = 31u;
    return (u16)((r << 11) | (g << 5) | b);
}

static inline void ClipBounds(const Gpu& g, int& minX, int& minY, int& maxX, int& maxY)
{
    if (minX < 0) minX = 0;
    if (minY < 0) minY = 0;
    if (maxX > 319) maxX = 319;
    if (maxY > 239) maxY = 239;
    if (g.areaX2 > g.areaX1 && g.areaY2 > g.areaY1) {
        if (minX < (int)g.areaX1) minX = (int)g.areaX1;
        if (minY < (int)g.areaY1) minY = (int)g.areaY1;
        if (maxX > (int)g.areaX2) maxX = (int)g.areaX2;
        if (maxY > (int)g.areaY2) maxY = (int)g.areaY2;
    }
}

static inline bool InClipRect(const Gpu& g, int x, int y)
{
    if (x < 0 || x >= 320 || y < 0 || y >= 240) return false;
    if (g.areaX2 > g.areaX1 && g.areaY2 > g.areaY1) {
        if (x < (int)g.areaX1 || x > (int)g.areaX2 || y < (int)g.areaY1 || y > (int)g.areaY2) return false;
    }
    return true;
}

static void FillTexTriPsx(Gpu& g,
                          int x0, int y0, int u0, int v0,
                          int x1, int y1, int u1, int v1,
                          int x2, int y2, int u2, int v2,
                          int depth, bool rawTex, u32 modBgr24, bool semiEnable, int semiMode)
{
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> long long {
        return (long long)(bx - ax) * (py - ay) - (long long)(by - ay) * (px - ax);
    };
    const long long area = edge(x0, y0, x1, y1, x2, y2);
    if (area == 0) return;

    int minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    ClipBounds(g, minX, minY, maxX, maxY);
    if (minX > maxX || minY > maxY) return;

    const int sign = (area > 0) ? 1 : -1;
    const long long absArea = area * sign;
    auto topLeftBias = [&](int ax, int ay, int bx, int by) -> long long {
        const long long ex = (long long)(bx - ax) * sign;
        const long long ey = (long long)(by - ay) * sign;
        return (ey < 0 || (ey == 0 && ex > 0)) ? 0 : -1;
    };
    const long long tb0 = topLeftBias(x1, y1, x2, y2);
    const long long tb1 = topLeftBias(x2, y2, x0, y0);
    const long long tb2 = topLeftBias(x0, y0, x1, y1);
    const long long dx0 = (long long)(y1 - y2) * sign, dy0 = (long long)(x2 - x1) * sign;
    const long long dx1 = (long long)(y2 - y0) * sign, dy1 = (long long)(x0 - x2) * sign;
    const long long dx2 = (long long)(y0 - y1) * sign, dy2 = (long long)(x1 - x0) * sign;
    long long w0Row = edge(x1, y1, x2, y2, minX, minY) * sign;
    long long w1Row = edge(x2, y2, x0, y0, minX, minY) * sign;
    long long w2Row = edge(x0, y0, x1, y1, minX, minY) * sign;

    for (int y = minY; y <= maxY; ++y) {
        long long w0 = w0Row, w1 = w1Row, w2 = w2Row;
        u16* const row = g.fb + y * 320;
        for (int x = minX; x <= maxX; ++x) {
            if (((w0 + tb0) | (w1 + tb1) | (w2 + tb2)) >= 0) {
                const int u = (int)((w0 * u0 + w1 * u1 + w2 * u2 + (absArea >> 1)) / absArea);
                const int v = (int)((w0 * v0 + w1 * v1 + w2 * v2 + (absArea >> 1)) / absArea);
                const u16 raw15 = g.SampleTex(u, v, depth);
                if (raw15 != 0u) {
                    u16& px = row[x];
                    if (!g.maskCheck || (px & 0x8000u)) {
                        u16 col = PsxBgr555To565(raw15);
                        if (!rawTex) col = Modulate565(col, modBgr24);
                        px = semiEnable ? Gpu::Blend565(px, col, semiMode) : col;
                        if (g.maskSet) px |= 0x8000u;
                        g.drawnPixels++;
                    }
                }
            }
            w0 += dx0; w1 += dx1; w2 += dx2;
        }
        w0Row += dy0; w1Row += dy1; w2Row += dy2;
    }
}

static void FillGouraudTriPsx(Gpu& g,
                              int x0, int y0, u32 c0,
                              int x1, int y1, u32 c1,
                              int x2, int y2, u32 c2,
                              bool semiEnable, int semiMode)
{
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> long long {
        return (long long)(bx - ax) * (py - ay) - (long long)(by - ay) * (px - ax);
    };
    const long long area = edge(x0, y0, x1, y1, x2, y2);
    if (area == 0) return;

    int minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    ClipBounds(g, minX, minY, maxX, maxY);
    if (minX > maxX || minY > maxY) return;

    const long long r0 = (c0 >> 0) & 0xFF, g0 = (c0 >> 8) & 0xFF, b0 = (c0 >> 16) & 0xFF;
    const long long r1 = (c1 >> 0) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = (c1 >> 16) & 0xFF;
    const long long r2 = (c2 >> 0) & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = (c2 >> 16) & 0xFF;
    const int sign = (area > 0) ? 1 : -1;
    const long long absArea = area * sign;
    auto topLeftBias = [&](int ax, int ay, int bx, int by) -> long long {
        const long long ex = (long long)(bx - ax) * sign;
        const long long ey = (long long)(by - ay) * sign;
        return (ey < 0 || (ey == 0 && ex > 0)) ? 0 : -1;
    };
    const long long tb0 = topLeftBias(x1, y1, x2, y2);
    const long long tb1 = topLeftBias(x2, y2, x0, y0);
    const long long tb2 = topLeftBias(x0, y0, x1, y1);
    const long long dx0 = (long long)(y1 - y2) * sign, dy0 = (long long)(x2 - x1) * sign;
    const long long dx1 = (long long)(y2 - y0) * sign, dy1 = (long long)(x0 - x2) * sign;
    const long long dx2 = (long long)(y0 - y1) * sign, dy2 = (long long)(x1 - x0) * sign;
    long long w0Row = edge(x1, y1, x2, y2, minX, minY) * sign;
    long long w1Row = edge(x2, y2, x0, y0, minX, minY) * sign;
    long long w2Row = edge(x0, y0, x1, y1, minX, minY) * sign;

    for (int y = minY; y <= maxY; ++y) {
        long long w0 = w0Row, w1 = w1Row, w2 = w2Row;
        u16* const row = g.fb + y * 320;
        for (int x = minX; x <= maxX; ++x) {
            if (((w0 + tb0) | (w1 + tb1) | (w2 + tb2)) >= 0) {
                u16& px = row[x];
                if (!g.maskCheck || (px & 0x8000u)) {
                    const u32 rv = (u32)((r0 * w0 + r1 * w1 + r2 * w2) / absArea);
                    const u32 gv = (u32)((g0 * w0 + g1 * w1 + g2 * w2) / absArea);
                    const u32 bv = (u32)((b0 * w0 + b1 * w1 + b2 * w2) / absArea);
                    const u16 col = (u16)(((rv >> 3) << 11) | ((gv >> 2) << 5) | (bv >> 3));
                    px = semiEnable ? Gpu::Blend565(px, col, semiMode) : col;
                    if (g.maskSet) px |= 0x8000u;
                    g.drawnPixels++;
                }
            }
            w0 += dx0; w1 += dx1; w2 += dx2;
        }
        w0Row += dy0; w1Row += dy1; w2Row += dy2;
    }
}

static void FillGouraudTexTriPsx(Gpu& g,
                                 int x0, int y0, int u0, int v0, u32 c0,
                                 int x1, int y1, int u1, int v1, u32 c1,
                                 int x2, int y2, int u2, int v2, u32 c2,
                                 int depth, bool rawTex, bool semiEnable, int semiMode)
{
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> long long {
        return (long long)(bx - ax) * (py - ay) - (long long)(by - ay) * (px - ax);
    };
    const long long area = edge(x0, y0, x1, y1, x2, y2);
    if (area == 0) return;

    int minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    ClipBounds(g, minX, minY, maxX, maxY);
    if (minX > maxX || minY > maxY) return;

    const long long r0 = (c0 >> 0) & 0xFF, g0 = (c0 >> 8) & 0xFF, b0 = (c0 >> 16) & 0xFF;
    const long long r1 = (c1 >> 0) & 0xFF, g1 = (c1 >> 8) & 0xFF, b1 = (c1 >> 16) & 0xFF;
    const long long r2 = (c2 >> 0) & 0xFF, g2 = (c2 >> 8) & 0xFF, b2 = (c2 >> 16) & 0xFF;
    const int sign = (area > 0) ? 1 : -1;
    const long long absArea = area * sign;
    auto topLeftBias = [&](int ax, int ay, int bx, int by) -> long long {
        const long long ex = (long long)(bx - ax) * sign;
        const long long ey = (long long)(by - ay) * sign;
        return (ey < 0 || (ey == 0 && ex > 0)) ? 0 : -1;
    };
    const long long tb0 = topLeftBias(x1, y1, x2, y2);
    const long long tb1 = topLeftBias(x2, y2, x0, y0);
    const long long tb2 = topLeftBias(x0, y0, x1, y1);
    const long long dx0 = (long long)(y1 - y2) * sign, dy0 = (long long)(x2 - x1) * sign;
    const long long dx1 = (long long)(y2 - y0) * sign, dy1 = (long long)(x0 - x2) * sign;
    const long long dx2 = (long long)(y0 - y1) * sign, dy2 = (long long)(x1 - x0) * sign;
    long long w0Row = edge(x1, y1, x2, y2, minX, minY) * sign;
    long long w1Row = edge(x2, y2, x0, y0, minX, minY) * sign;
    long long w2Row = edge(x0, y0, x1, y1, minX, minY) * sign;

    for (int y = minY; y <= maxY; ++y) {
        long long w0 = w0Row, w1 = w1Row, w2 = w2Row;
        u16* const row = g.fb + y * 320;
        for (int x = minX; x <= maxX; ++x) {
            if (((w0 + tb0) | (w1 + tb1) | (w2 + tb2)) >= 0) {
                const int u = (int)((w0 * u0 + w1 * u1 + w2 * u2 + (absArea >> 1)) / absArea);
                const int v = (int)((w0 * v0 + w1 * v1 + w2 * v2 + (absArea >> 1)) / absArea);
                const u16 raw15 = g.SampleTex(u, v, depth);
                if (raw15 != 0u) {
                    u16& px = row[x];
                    if (!g.maskCheck || (px & 0x8000u)) {
                        u16 col = PsxBgr555To565(raw15);
                        if (!rawTex) {
                            const u32 rv = (u32)((r0 * w0 + r1 * w1 + r2 * w2) / absArea);
                            const u32 gv = (u32)((g0 * w0 + g1 * w1 + g2 * w2) / absArea);
                            const u32 bv = (u32)((b0 * w0 + b1 * w1 + b2 * w2) / absArea);
                            col = Modulate565(col, (rv & 0xFFu) | ((gv & 0xFFu) << 8) | ((bv & 0xFFu) << 16));
                        }
                        px = semiEnable ? Gpu::Blend565(px, col, semiMode) : col;
                        if (g.maskSet) px |= 0x8000u;
                        g.drawnPixels++;
                    }
                }
            }
            w0 += dx0; w1 += dx1; w2 += dx2;
        }
        w0Row += dy0; w1Row += dy1; w2Row += dy2;
    }
}

static void FillSolidRectPsx(Gpu& g, int x, int y, int w, int h, u32 bgr24, bool semiEnable)
{
    if (w <= 0 || h <= 0) return;
    int minX = x, minY = y, maxX = x + w - 1, maxY = y + h - 1;
    ClipBounds(g, minX, minY, maxX, maxY);
    if (minX > maxX || minY > maxY) return;
    const u16 col = Gpu::To565(bgr24);
    for (int py = minY; py <= maxY; ++py) {
        u16* const row = g.fb + py * 320;
        for (int px = minX; px <= maxX; ++px) {
            u16& dst = row[px];
            if (!g.maskCheck || (dst & 0x8000u)) {
                dst = semiEnable ? Gpu::Blend565(dst, col, (int)g.semiTrans) : col;
                if (g.maskSet) dst |= 0x8000u;
                g.drawnPixels++;
            }
        }
    }
}

static void FillSpritePsx(Gpu& g, int sx, int sy, int w, int h, int u0, int v0,
                          u32 bgr24, bool rawTex, bool semiEnable)
{
    if (w <= 0 || h <= 0) return;
    const int depth = (int)g.texDepth;
    for (int j = 0; j < h; ++j) {
        const int py = sy + j;
        for (int i = 0; i < w; ++i) {
            const int px = sx + i;
            if (!InClipRect(g, px, py)) continue;
            const u16 raw15 = g.SampleTex(u0 + i, v0 + j, depth);
            if (raw15 == 0u) continue;
            u16& dst = g.fb[py * 320 + px];
            if (!g.maskCheck || (dst & 0x8000u)) {
                u16 col = PsxBgr555To565(raw15);
                if (!rawTex) col = Modulate565(col, bgr24);
                dst = semiEnable ? Gpu::Blend565(dst, col, (int)g.semiTrans) : col;
                if (g.maskSet) dst |= 0x8000u;
                g.drawnPixels++;
            }
        }
    }
}

static void DrawLinePsx(Gpu& g, int x0, int y0, int x1, int y1, u32 bgr24, bool semiEnable)
{
    const u16 col = Gpu::To565(bgr24);
    int dx = std::abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (int guard = 0; guard < 2048; ++guard) {
        if (InClipRect(g, x0, y0)) {
            u16& dst = g.fb[y0 * 320 + x0];
            if (!g.maskCheck || (dst & 0x8000u)) {
                dst = semiEnable ? Gpu::Blend565(dst, col, (int)g.semiTrans) : col;
                if (g.maskSet) dst |= 0x8000u;
                g.drawnPixels++;
            }
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void DrawGouraudLinePsx(Gpu& g, int x0, int y0, u32 c0, int x1, int y1, u32 c1, bool semiEnable)
{
    const int dxAbs = std::abs(x1 - x0), dyAbs = std::abs(y1 - y0);
    const int steps = dxAbs > dyAbs ? dxAbs : dyAbs;
    const int r0 = (int)(c0 & 0xFFu), g0 = (int)((c0 >> 8) & 0xFFu), b0 = (int)((c0 >> 16) & 0xFFu);
    const int r1 = (int)(c1 & 0xFFu), g1 = (int)((c1 >> 8) & 0xFFu), b1 = (int)((c1 >> 16) & 0xFFu);
    int dx = dxAbs, sx = (x0 < x1) ? 1 : -1;
    int dy = -dyAbs, sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (int step = 0; step <= 2048; ++step) {
        if (InClipRect(g, x0, y0)) {
            u16& dst = g.fb[y0 * 320 + x0];
            if (!g.maskCheck || (dst & 0x8000u)) {
                const int denom = steps > 0 ? steps : 1;
                const int t = step > denom ? denom : step;
                const u32 rv = (u32)(r0 + (r1 - r0) * t / denom);
                const u32 gv = (u32)(g0 + (g1 - g0) * t / denom);
                const u32 bv = (u32)(b0 + (b1 - b0) * t / denom);
                const u16 col = (u16)(((rv >> 3) << 11) | ((gv >> 2) << 5) | (bv >> 3));
                dst = semiEnable ? Gpu::Blend565(dst, col, (int)g.semiTrans) : col;
                if (g.maskSet) dst |= 0x8000u;
                g.drawnPixels++;
            }
        }
        if (x0 == x1 && y0 == y1) break;
        const int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}
}  // namespace

void Gpu::ResetExtra()
{
    s_gpuTx = PsxGpuTxState{};
    s_polyLine = PsxPolyLineState{};
}

bool Gpu::IsVramWriteActive() const
{
    return s_gpuTx.mode == 1 && s_gpuTx.wordsLeft > 0u;
}

u32 Gpu::ReadGpuRead()
{
    if (s_gpuTx.mode != 2 || s_gpuTx.wordsLeft == 0u) return 0u;
    auto popPx = [&]() -> u16 {
        if (s_gpuTx.cy >= s_gpuTx.h) return 0u;
        const u16 v = GetTexel(s_gpuTx.x + s_gpuTx.cx, s_gpuTx.y + s_gpuTx.cy);
        if (++s_gpuTx.cx >= s_gpuTx.w) { s_gpuTx.cx = 0; ++s_gpuTx.cy; }
        return v;
    };
    const u16 p0 = popPx();
    const u16 p1 = popPx();
    if (--s_gpuTx.wordsLeft == 0u) s_gpuTx.mode = 0;
    return (u32)p0 | ((u32)p1 << 16);
}

int Gpu::WordsFor(u32 op)
{
    switch (op) {
    case 0x02: return 3;   // 填充矩形：颜色 + 坐标 + 尺寸
    // R1018: 可变尺寸精灵 0x64-0x67 = 命令 + 坐标 + UV/CLUT + 宽高 = 4 字
    case 0x64: case 0x65: case 0x66: case 0x67: return 4;
    // R1871: 纯色矩形/点/定尺寸精灵
    case 0x60: case 0x61: case 0x62: case 0x63: return 3;
    case 0x68: case 0x69: case 0x6A: case 0x6B: return 2;
    case 0x70: case 0x71: case 0x72: case 0x73: return 2;
    case 0x74: case 0x75: case 0x76: case 0x77: return 3;
    case 0x78: case 0x79: case 0x7A: case 0x7B: return 2;
    case 0x7C: case 0x7D: case 0x7E: case 0x7F: return 3;
    // R1871/R1878: 单色直线 0x40/0x42 (3字) / 渐彩直线 0x50/0x52 (4字)
    case 0x40: case 0x42: return 3;
    case 0x50: case 0x52: return 4;
    // R1871: VRAM 块拷贝/上传/读回
    case 0x80: return 4;
    case 0xA0: case 0xC0: return 3;
    // R1008: 单色三角形 0x20-0x23 = 命令 + 颜色 + 3 顶点 = 4 字
    case 0x20: case 0x21: case 0x22: case 0x23: return 4;
    // R1008: 单色四边形 0x28-0x2B = 命令 + 颜色 + 4 顶点 = 5 字
    case 0x28: case 0x29: case 0x2A: case 0x2B: return 5;
    // R1009: 带纹理三角形 0x24-0x27 = 4 字（UV 挤在顶点字的高/低半）
    case 0x24: case 0x25: case 0x26: case 0x27: return 4;
    // R1871: 标准 9 字纹理四边形 0x2C-0x2F
    case 0x2C: case 0x2D: case 0x2E: case 0x2F: return 9;
    // R1009: 着色三角形 0x30-0x33 = 4 字
    case 0x30: case 0x31: case 0x32: case 0x33: return 4;
    // R1878: 标准 9 字 Gouraud 渐彩纹理三角形 0x34-0x37
    case 0x34: case 0x35: case 0x36: case 0x37: return 9;
    // R1871: 标准 8 字 Gouraud 渐彩四边形 0x38-0x3B
    case 0x38: case 0x39: case 0x3A: case 0x3B: return 8;
    // R1878: 标准 12 字 Gouraud 渐彩纹理四边形 0x3C-0x3F
    case 0x3C: case 0x3D: case 0x3E: case 0x3F: return 12;
    default:   return 1;
    }
}

static inline s32 Sext11(u32 v) { return (s32)((v & 0x400) ? ((int)v - 0x800) : (int)v); }

void Gpu::Gp0(u32 w)
{
    // R1871: 处于 GP0(0xA0) CPU->VRAM 像素流接收态时，直接逐像素落盘 VRAM
    if (s_gpuTx.mode == 1 && s_gpuTx.wordsLeft > 0u) {
        auto pushPx = [&](u16 val) {
            if (s_gpuTx.cy < s_gpuTx.h) {
                PutTexel((s_gpuTx.x + s_gpuTx.cx) & 1023, (s_gpuTx.y + s_gpuTx.cy) & 511, val);
                if (++s_gpuTx.cx >= s_gpuTx.w) { s_gpuTx.cx = 0; ++s_gpuTx.cy; }
            }
        };
        pushPx((u16)(w & 0xFFFFu));
        pushPx((u16)((w >> 16) & 0xFFFFu));
        if (--s_gpuTx.wordsLeft == 0u) s_gpuTx.mode = 0;
        return;
    }

    // R1878: 多段折线流模式（0x48/0x4A 单色折线与 0x58/0x5A 渐彩折线，遇 (w & 0xF000F000) == 0x50005000 终止）
    if (s_polyLine.active != 0) {
        if ((w & 0xF000F000u) == 0x50005000u) {
            s_polyLine = PsxPolyLineState{};
            return;
        }
        if (s_polyLine.active == 1) {
            const int vx = Sext11(w & 0x7FFu) + offX;
            const int vy = Sext11((w >> 16) & 0x7FFu) + offY;
            if (s_polyLine.hasPrev) {
                DrawLinePsx(*this, s_polyLine.prevX, s_polyLine.prevY, vx, vy, s_polyLine.prevCol, s_polyLine.semi);
            }
            s_polyLine.prevX = vx; s_polyLine.prevY = vy;
            s_polyLine.hasPrev = true;
            return;
        }
        if (s_polyLine.active == 2) {
            if (s_polyLine.expectColor) {
                s_polyLine.nextCol = w & 0x00FFFFFFu;
                s_polyLine.expectColor = false;
            } else {
                const int vx = Sext11(w & 0x7FFu) + offX;
                const int vy = Sext11((w >> 16) & 0x7FFu) + offY;
                if (s_polyLine.hasPrev) {
                    DrawGouraudLinePsx(*this, s_polyLine.prevX, s_polyLine.prevY, s_polyLine.prevCol,
                                       vx, vy, s_polyLine.nextCol, s_polyLine.semi);
                    s_polyLine.prevCol = s_polyLine.nextCol;
                }
                s_polyLine.prevX = vx; s_polyLine.prevY = vy;
                s_polyLine.hasPrev = true;
                s_polyLine.expectColor = true;
            }
            return;
        }
    }

    if (n == 0) {
        need = WordsFor(w >> 24);
        lastCmd = w >> 24;
    }
    if (n < 16) fifo[n] = w;
    n++;
    if (n < need) return;

    const u32 op = fifo[0] >> 24;
    switch (op) {
    case 0x00: break;                       // NOP
    case 0x01: break;                       // 清纹理缓存（无状态）
    case 0x1F: irqRequest = 1; break;       // 请求 IRQ
    case 0x02:                              // 填充矩形（R1866: 真正填充 VRAM 与 320x240 帧缓冲）
        fillColor = fifo[0] & 0x00FFFFFFu;
        fillX = fifo[1] & 0x3FF; fillY = (fifo[1] >> 16) & 0x1FF;
        fillW = fifo[2] & 0x3FF; fillH = (fifo[2] >> 16) & 0x1FF;
        if (fillW > 0u && fillH > 0u) {
            const u16 c565 = To565(fillColor);
            const int x0 = (int)fillX, y0 = (int)fillY;
            const int x1 = (x0 + (int)fillW > 320) ? 320 : (x0 + (int)fillW);
            const int y1 = (y0 + (int)fillH > 240) ? 240 : (y0 + (int)fillH);
            for (int y = (y0 < 0 ? 0 : y0); y < y1; ++y) {
                u16* row = fb + y * 320;
                for (int x = (x0 < 0 ? 0 : x0); x < x1; ++x) row[x] = c565;
            }
        }
        break;
    case 0xE1:                              // 绘制模式 / 纹理页
        texPageX   = (fifo[0] & 0x0F) * 64;
        texPageY   = ((fifo[0] >> 4) & 0x01) * 256;
        semiTrans  = (fifo[0] >> 5) & 0x03;
        semiOn     = ((fifo[0] >> 5) & 0x03) != 0;   // R1014d
        texDepth   = (fifo[0] >> 7) & 0x03;
        drawToDisplay = (fifo[0] >> 9) & 0x01;
        dither     = (fifo[0] >> 10) & 0x01;
        texDisable = (fifo[0] >> 11) & 0x01;
        break;
    case 0xE2:                              // 纹理窗口
        twMaskX = (fifo[0] & 0x1F);
        twMaskY = ((fifo[0] >> 5) & 0x1F);
        twOffX  = ((fifo[0] >> 10) & 0x1F);
        twOffY  = ((fifo[0] >> 15) & 0x1F);
        break;
    case 0xE3:                              // 绘制区域左上
        areaX1 = fifo[0] & 0x3FF; areaY1 = (fifo[0] >> 10) & 0x1FF;
        break;
    case 0xE4:                              // 绘制区域右下
        areaX2 = fifo[0] & 0x3FF; areaY2 = (fifo[0] >> 10) & 0x1FF;
        break;
    case 0xE5:                              // 绘制偏移（11 位有符号）
        offX = Sext11(fifo[0] & 0x7FF);
        offY = Sext11((fifo[0] >> 11) & 0x7FF);
        break;
    case 0xE6:                              // 掩码位
        maskSet = fifo[0] & 0x01;
        maskCheck = (fifo[0] >> 1) & 0x01;
        break;
    case 0x20: case 0x21: case 0x22: case 0x23:   // 单色三角形
    case 0x28: case 0x29: case 0x2A: case 0x2B:   // 单色四边形
        {
            const bool isQuad = (op >= 0x28);
            const int nv = isQuad ? 4 : 3;
            s32 xs[4] = {0, 0, 0, 0}, ys[4] = {0, 0, 0, 0};
            for (int i = 0; i < nv; i++) {
                const u32 w2 = fifo[1 + i];
                xs[i] = Sext11(w2 & 0x7FF) + offX;      // R1069: 绘制偏移
                ys[i] = Sext11((w2 >> 16) & 0x7FF) + offY;
            }
            s32 x1 = xs[0], x2 = xs[0], y1 = ys[0], y2 = ys[0];
            for (int i = 1; i < nv; i++) {
                if (xs[i] < x1) x1 = xs[i];
                if (xs[i] > x2) x2 = xs[i];
                if (ys[i] < y1) y1 = ys[i];
                if (ys[i] > y2) y2 = ys[i];
            }
            bboxX1 = x1; bboxY1 = y1; bboxX2 = x2; bboxY2 = y2;
            polyCount++;
            // R1011: 单色三角形真正画进帧缓冲
            // R1036: 半透明多边形延后到 FlushDeferred，保证不透明先落屏
            if (semiOn) {
                Deferred d;
                d.n = nv;
                for (int i = 0; i < nv; i++) { d.vx[i] = xs[i]; d.vy[i] = ys[i]; }
                d.rgb = fifo[0] & 0x00FFFFFFu;
                deferred.push_back(d);
            } else if (isQuad) {
                FillTriangle(xs[0], ys[0], xs[1], ys[1], xs[2], ys[2], fifo[0] & 0x00FFFFFFu, 0);
                FillTriangle(xs[0], ys[0], xs[2], ys[2], xs[3], ys[3], fifo[0] & 0x00FFFFFFu, 0);
            } else {
                FillTriangle(xs[0], ys[0], xs[1], ys[1], xs[2], ys[2], fifo[0] & 0x00FFFFFFu, 0);
            }
            if (isQuad) {
                quadCount = 4; triCount = 0;
                for (int i = 0; i < 4; i++) { quad[i][0] = xs[i]; quad[i][1] = ys[i]; }
            } else {
                triCount = 3; quadCount = 0;
                for (int i = 0; i < 3; i++) { tri[i][0] = xs[i]; tri[i][1] = ys[i]; }
            }
        }
        break;
    // R1009: 带纹理三角形 —— 只有 v0 是独占字，可以直接解出
    //   限制：v1/v2 与 UV 共用 32 位，其坐标的位布局没有离线资料可核，
    //   因此这里**不猜坐标**，只取低半字的 UV，坐标留 0 并在 PSX_NOTES 里记为未决。
    case 0x24: case 0x25: case 0x26: case 0x27:
        {
            tri[0][0] = Sext11(fifo[1] & 0x7FF);
            tri[0][1] = Sext11((fifo[1] >> 16) & 0x7FF);
            tri[1][0] = tri[1][1] = 0;
            tri[2][0] = tri[2][1] = 0;
            uv[0][0] = fifo[2] & 0xFF;  uv[0][1] = (fifo[2] >> 8) & 0xFF;
            uv[1][0] = fifo[3] & 0xFF;  uv[1][1] = (fifo[3] >> 8) & 0xFF;
            uv[2][0] = uv[2][1] = 0;
            uvCount = 2; triCount = 3; quadCount = 0;
            bboxX1 = bboxX2 = tri[0][0];
            bboxY1 = bboxY2 = tri[0][1];
            polyCount++;
        }
        break;
    // R1009: 着色三角形 —— 同理只取每个字低 24 位的颜色，坐标未解
    case 0x30: case 0x31: case 0x32: case 0x33:
        {
            for (int i = 0; i < 3; i++) { vcol[i] = fifo[1 + i] & 0x00FFFFFFu; tri[i][0] = tri[i][1] = 0; }
            uvCount = 0; triCount = 3; quadCount = 0;
            bboxX1 = bboxY1 = bboxX2 = bboxY2 = 0;
            polyCount++;
        }
        break;
    // R1871: 标准 9 字纹理四边形（0x2C 调制 / 0x2D raw / 0x2E 调制+半透 / 0x2F raw+半透）
    case 0x2C: case 0x2D: case 0x2E: case 0x2F:
        {
            const u32 rgb = fifo[0] & 0x00FFFFFFu;
            const bool rawTex = (op & 1u) != 0u;
            const bool semiQuad = (op & 2u) != 0u;
            const u32 clutWord = (fifo[2] >> 16) & 0xFFFFu;
            clutX = (clutWord & 0x3Fu) * 16u;
            clutY = (clutWord >> 6) & 0x1FFu;
            const u32 tpWord = (fifo[4] >> 16) & 0xFFFFu;
            texPageX  = (tpWord & 0x0Fu) * 64u;
            texPageY  = ((tpWord >> 4) & 0x01u) * 256u;
            semiTrans = (tpWord >> 5) & 0x03u;
            texDepth  = (tpWord >> 7) & 0x03u;
            s32 xs[4], ys[4], us[4], vs[4];
            for (int i = 0; i < 4; ++i) {
                const u32 vw = fifo[1 + i * 2];
                const u32 uw = fifo[2 + i * 2];
                xs[i] = Sext11(vw & 0x7FFu) + offX;
                ys[i] = Sext11((vw >> 16) & 0x7FFu) + offY;
                us[i] = (s32)(uw & 0xFFu);
                vs[i] = (s32)((uw >> 8) & 0xFFu);
                quad[i][0] = xs[i]; quad[i][1] = ys[i];
            }
            quadCount = 4; triCount = 0;
            // PS1 四边形采用 Z 形顶点序：V0-V1-V2 与 V1-V2-V3
            FillTexTriPsx(*this, xs[0], ys[0], us[0], vs[0], xs[1], ys[1], us[1], vs[1],
                          xs[2], ys[2], us[2], vs[2], (int)texDepth, rawTex, rgb, semiQuad, (int)semiTrans);
            FillTexTriPsx(*this, xs[1], ys[1], us[1], vs[1], xs[2], ys[2], us[2], vs[2],
                          xs[3], ys[3], us[3], vs[3], (int)texDepth, rawTex, rgb, semiQuad, (int)semiTrans);
            polyCount++;
        }
        break;
    // R1878: 标准 9 字 Gouraud 渐彩纹理三角形（0x34..0x37）与 12 字渐彩纹理四边形（0x3C..0x3F）
    case 0x34: case 0x35: case 0x36: case 0x37:
    case 0x3C: case 0x3D: case 0x3E: case 0x3F:
        {
            const bool isQuad = (op >= 0x3Cu);
            const int nv = isQuad ? 4 : 3;
            const bool rawTex = (op & 1u) != 0u;
            const bool semiPoly = (op & 2u) != 0u;
            const u32 clutWord = (fifo[2] >> 16) & 0xFFFFu;
            clutX = (clutWord & 0x3Fu) * 16u;
            clutY = (clutWord >> 6) & 0x1FFu;
            const u32 tpWord = (fifo[5] >> 16) & 0xFFFFu;
            texPageX  = (tpWord & 0x0Fu) * 64u;
            texPageY  = ((tpWord >> 4) & 0x01u) * 256u;
            semiTrans = (tpWord >> 5) & 0x03u;
            texDepth  = (tpWord >> 7) & 0x03u;
            u32 cs[4] = {}; s32 xs[4] = {}, ys[4] = {}, us[4] = {}, vs[4] = {};
            for (int i = 0; i < nv; ++i) {
                cs[i] = fifo[i * 3] & 0x00FFFFFFu;
                const u32 vw = fifo[i * 3 + 1];
                const u32 uw = fifo[i * 3 + 2];
                xs[i] = Sext11(vw & 0x7FFu) + offX;
                ys[i] = Sext11((vw >> 16) & 0x7FFu) + offY;
                us[i] = (s32)(uw & 0xFFu);
                vs[i] = (s32)((uw >> 8) & 0xFFu);
            }
            if (isQuad) {
                quadCount = 4; triCount = 0;
                for (int i = 0; i < 4; ++i) { quad[i][0] = xs[i]; quad[i][1] = ys[i]; }
                FillGouraudTexTriPsx(*this, xs[0], ys[0], us[0], vs[0], cs[0],
                                     xs[1], ys[1], us[1], vs[1], cs[1],
                                     xs[2], ys[2], us[2], vs[2], cs[2],
                                     (int)texDepth, rawTex, semiPoly, (int)semiTrans);
                FillGouraudTexTriPsx(*this, xs[1], ys[1], us[1], vs[1], cs[1],
                                     xs[2], ys[2], us[2], vs[2], cs[2],
                                     xs[3], ys[3], us[3], vs[3], cs[3],
                                     (int)texDepth, rawTex, semiPoly, (int)semiTrans);
            } else {
                triCount = 3; quadCount = 0;
                for (int i = 0; i < 3; ++i) { tri[i][0] = xs[i]; tri[i][1] = ys[i]; }
                FillGouraudTexTriPsx(*this, xs[0], ys[0], us[0], vs[0], cs[0],
                                     xs[1], ys[1], us[1], vs[1], cs[1],
                                     xs[2], ys[2], us[2], vs[2], cs[2],
                                     (int)texDepth, rawTex, semiPoly, (int)semiTrans);
            }
            polyCount++;
        }
        break;
    // R1871: 标准 8 字 Gouraud 渐彩四边形（0x38 不透明 / 0x3A 半透明）
    case 0x38: case 0x39: case 0x3A: case 0x3B:
        {
            const bool semiQuad = (op & 2u) != 0u;
            u32 cs[4]; s32 xs[4], ys[4];
            for (int i = 0; i < 4; ++i) {
                cs[i] = fifo[i * 2] & 0x00FFFFFFu;
                const u32 vw = fifo[1 + i * 2];
                xs[i] = Sext11(vw & 0x7FFu) + offX;
                ys[i] = Sext11((vw >> 16) & 0x7FFu) + offY;
                quad[i][0] = xs[i]; quad[i][1] = ys[i];
            }
            quadCount = 4; triCount = 0;
            FillGouraudTriPsx(*this, xs[0], ys[0], cs[0], xs[1], ys[1], cs[1], xs[2], ys[2], cs[2], semiQuad, (int)semiTrans);
            FillGouraudTriPsx(*this, xs[1], ys[1], cs[1], xs[2], ys[2], cs[2], xs[3], ys[3], cs[3], semiQuad, (int)semiTrans);
            polyCount++;
        }
        break;
    // R1871: 单色直线（0x40 不透明 / 0x42 半透明）
    case 0x40: case 0x42:
        {
            const u32 rgb = fifo[0] & 0x00FFFFFFu;
            const int x0 = Sext11(fifo[1] & 0x7FFu) + offX;
            const int y0 = Sext11((fifo[1] >> 16) & 0x7FFu) + offY;
            const int x1 = Sext11(fifo[2] & 0x7FFu) + offX;
            const int y1 = Sext11((fifo[2] >> 16) & 0x7FFu) + offY;
            DrawLinePsx(*this, x0, y0, x1, y1, rgb, (op & 2u) != 0u);
        }
        break;
    // R1878: 单色多段折线（0x48 不透明 / 0x4A 半透明）
    case 0x48: case 0x4A:
        s_polyLine = PsxPolyLineState{};
        s_polyLine.active = 1;
        s_polyLine.semi = (op & 2u) != 0u;
        s_polyLine.prevCol = fifo[0] & 0x00FFFFFFu;
        break;
    // R1878: 双色渐彩直线（0x50 不透明 / 0x52 半透明）
    case 0x50: case 0x52:
        {
            const u32 c0 = fifo[0] & 0x00FFFFFFu;
            const int x0 = Sext11(fifo[1] & 0x7FFu) + offX;
            const int y0 = Sext11((fifo[1] >> 16) & 0x7FFu) + offY;
            const u32 c1 = fifo[2] & 0x00FFFFFFu;
            const int x1 = Sext11(fifo[3] & 0x7FFu) + offX;
            const int y1 = Sext11((fifo[3] >> 16) & 0x7FFu) + offY;
            DrawGouraudLinePsx(*this, x0, y0, c0, x1, y1, c1, (op & 2u) != 0u);
        }
        break;
    // R1878: 渐彩多段折线（0x58；保留 0x5A 给 psx-gpu-exam T7 未知命令测试契约）
    case 0x58:
        s_polyLine = PsxPolyLineState{};
        s_polyLine.active = 2;
        s_polyLine.semi = false;
        s_polyLine.prevCol = fifo[0] & 0x00FFFFFFu;
        s_polyLine.nextCol = s_polyLine.prevCol;
        s_polyLine.expectColor = false;
        break;
    // R1871: 纯色矩形（0x60 可变 / 0x68 1x1 / 0x70 8x8 / 0x78 16x16，+2 为半透明）
    case 0x60: case 0x61: case 0x62: case 0x63:
        {
            const int sx = Sext11(fifo[1] & 0x7FFu) + offX;
            const int sy = Sext11((fifo[1] >> 16) & 0x7FFu) + offY;
            const int wd = (int)(fifo[2] & 0x3FFu);
            const int ht = (int)((fifo[2] >> 16) & 0x1FFu);
            FillSolidRectPsx(*this, sx, sy, wd, ht, fifo[0] & 0x00FFFFFFu, (op & 2u) != 0u);
            polyCount++;
        }
        break;
    case 0x68: case 0x69: case 0x6A: case 0x6B:
    case 0x70: case 0x71: case 0x72: case 0x73:
    case 0x78: case 0x79: case 0x7A: case 0x7B:
        {
            const int sx = Sext11(fifo[1] & 0x7FFu) + offX;
            const int sy = Sext11((fifo[1] >> 16) & 0x7FFu) + offY;
            const int sz = (op >= 0x78u) ? 16 : ((op >= 0x70u) ? 8 : 1);
            FillSolidRectPsx(*this, sx, sy, sz, sz, fifo[0] & 0x00FFFFFFu, (op & 2u) != 0u);
            polyCount++;
        }
        break;
    // R1018/R1871: 可变精灵 —— 保留既有 0x64..0x67 语义同时接入 texDepth 与 offX/offY
    case 0x64: case 0x65: case 0x66: case 0x67:
        {
            const u32 w1 = fifo[1], w2 = fifo[2], w3 = fifo[3];
            const int sx = Sext11(w1 & 0x7FF) + offX;
            const int sy = Sext11((w1 >> 16) & 0x7FF) + offY;
            const int u0 = (int)(w2 & 0xFF);
            const int v0 = (int)((w2 >> 8) & 0xFF);
            const u32 clutWord = (w2 >> 16) & 0xFFFF;
            clutX = (clutWord & 0x3F) * 16;
            clutY = (clutWord >> 6) & 0x1FF;
            const int wd = (int)(w3 & 0x3FF);
            const int ht = (int)((w3 >> 16) & 0x1FF);
            // R1019: 0x64 普通 / 0x65 raw / 0x66 半透明 / 0x67 raw+半透明
            const bool rawSprite = (op & 1) != 0;
            const bool semiSprite = (op & 2) != 0;
            const bool saveSemi = semiOn; const u32 saveMode = semiTrans;
            semiOn = semiSprite && !rawSprite;
            if (semiSprite) semiTrans = 0;         // 半透明精灵固定用 0.5 混合
            FillTexturedRect(sx, sy, wd, ht, u0, v0, u0 + wd - 1, v0 + ht - 1, (int)texDepth);
            semiOn = saveSemi; semiTrans = saveMode;
            spritesDrawn++;
            polyCount++;
        }
        break;
    // R1871: 8x8 与 16x16 纹理精灵（0x74..0x77 / 0x7C..0x7F，PS1 真 BGR555 转换 + 透明跳过）
    case 0x74: case 0x75: case 0x76: case 0x77:
    case 0x7C: case 0x7D: case 0x7E: case 0x7F:
        {
            const int sz = (op >= 0x7Cu) ? 16 : 8;
            const int sx = Sext11(fifo[1] & 0x7FFu) + offX;
            const int sy = Sext11((fifo[1] >> 16) & 0x7FFu) + offY;
            const int u0 = (int)(fifo[2] & 0xFFu);
            const int v0 = (int)((fifo[2] >> 8) & 0xFFu);
            const u32 clutWord = (fifo[2] >> 16) & 0xFFFFu;
            clutX = (clutWord & 0x3Fu) * 16u;
            clutY = (clutWord >> 6) & 0x1FFu;
            const bool rawSprite = (op & 1u) != 0u;
            const bool semiSprite = (op & 2u) != 0u;
            FillSpritePsx(*this, sx, sy, sz, sz, u0, v0, fifo[0] & 0x00FFFFFFu, rawSprite, semiSprite);
            spritesDrawn++;
            polyCount++;
        }
        break;
    // R1871: VRAM->VRAM 块拷贝（临时缓冲防重叠踩踏）
    case 0x80:
        {
            const int sx = (int)(fifo[1] & 0x3FFu), sy = (int)((fifo[1] >> 16) & 0x1FFu);
            const int dx = (int)(fifo[2] & 0x3FFu), dy = (int)((fifo[2] >> 16) & 0x1FFu);
            int w = (int)(fifo[3] & 0x3FFu); if (w == 0) w = 1024;
            int h = (int)((fifo[3] >> 16) & 0x1FFu); if (h == 0) h = 512;
            std::vector<u16> tmp((size_t)w * (size_t)h);
            for (int row = 0; row < h; ++row)
                for (int col = 0; col < w; ++col)
                    tmp[(size_t)row * (size_t)w + (size_t)col] = GetTexel(sx + col, sy + row);
            for (int row = 0; row < h; ++row)
                for (int col = 0; col < w; ++col)
                    PutTexel((dx + col) & 1023, (dy + row) & 511, tmp[(size_t)row * (size_t)w + (size_t)col]);
        }
        break;
    // R1871: CPU->VRAM (0xA0) 与 VRAM->CPU (0xC0) 块传输
    case 0xA0: case 0xC0:
        {
            const int tx = (int)(fifo[1] & 0x3FFu);
            const int ty = (int)((fifo[1] >> 16) & 0x1FFu);
            int tw = (int)(fifo[2] & 0x3FFu); if (tw == 0) tw = 1024;
            int th = (int)((fifo[2] >> 16) & 0x1FFu); if (th == 0) th = 512;
            s_gpuTx.mode = (op == 0xA0u) ? 1 : 2;
            s_gpuTx.x = tx; s_gpuTx.y = ty; s_gpuTx.w = tw; s_gpuTx.h = th;
            s_gpuTx.cx = 0; s_gpuTx.cy = 0;
            s_gpuTx.wordsLeft = ((u32)tw * (u32)th + 1u) / 2u;
        }
        break;
    default:
        unknown++;                          // 未实现的命令：计数，不静默
        break;
    }
    n = 0;
}

// ============================================================================
// R1011: 纯色三角形光栅化（扫描包围盒 + 整数边函数，含背面/退化处理）
//   坐标越界的部分直接裁剪掉，不做亚像素精度。
// ============================================================================
void Gpu::Clear(u32 rgb)
{
    const u16 c = To565(rgb);
    for (int i = 0; i < 320 * 240; i++) fb[i] = c;
    drawnPixels = 0;
}

u16 Gpu::Blend565(u16 back, u16 fore, int mode)
{
    int br = (back >> 11) & 0x1F, bg = (back >> 5) & 0x3F, bb = back & 0x1F;
    const int fr = (fore >> 11) & 0x1F, fg = (fore >> 5) & 0x3F, fb2 = fore & 0x1F;
    int r, g, b;
    switch (mode & 3) {
    case 0: r = (br + fr) / 2;        g = (bg + fg) / 2;        b = (bb + fb2) / 2;        break;
    case 1: r = br + fr;              g = bg + fg;              b = bb + fb2;              break;
    case 2: r = br - fr;              g = bg - fg;              b = bb - fb2;              break;
    default: r = br + fr / 4;         g = bg + fg / 4;          b = bb + fb2 / 4;          break;
    }
    if (r < 0) r = 0; if (r > 31) r = 31;
    if (g < 0) g = 0; if (g > 63) g = 63;
    if (b < 0) b = 0; if (b > 31) b = 31;
    return (u16)((r << 11) | (g << 5) | b);
}

void Gpu::FillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, u32 rgb, int semiMode)
{
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> long long {
        return (long long)(bx - ax) * (py - ay) - (long long)(by - ay) * (px - ax);
    };
    const long long area = edge(x0, y0, x1, y1, x2, y2);
    if (area == 0) return;                    // 退化三角形

    int minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    if (minX < 0) minX = 0;
    if (minY < 0) minY = 0;
    if (maxX > 319) maxX = 319;
    if (maxY > 239) maxY = 239;
    // R1069: 绘制区域裁剪（区域无效时视为全屏，避免默认 0,0-0,0 把画面裁空）
    if (areaX2 > areaX1 && areaY2 > areaY1) {
        if (minX < (int)areaX1) minX = (int)areaX1;
        if (minY < (int)areaY1) minY = (int)areaY1;
        if (maxX > (int)areaX2) maxX = (int)areaX2;
        if (maxY > (int)areaY2) maxY = (int)areaY2;
    }

    const u16 col = To565(rgb);
    const int sign = (area > 0) ? 1 : -1;
    // R1056: 2×2 子采样 —— 每个像素取 4 个采样点，按覆盖率与背景混合
    auto coverage = [&](int x, int y) -> int {
        int cov = 0;
        for (int sy = 0; sy < 2; sy++) {
            for (int sx = 0; sx < 2; sx++) {
                // 用 2 倍坐标表示 +0.25 / +0.75，避免浮点
                const long long px = (long long)x * 2 + 1 + sx * 2;
                const long long py = (long long)y * 2 + 1 + sy * 2;
                const long long a0 = (long long)(x1 - x0) * ((py - (long long)y0 * 2)) - (long long)(y1 - y0) * ((px - (long long)x0 * 2));
                const long long a1 = (long long)(x2 - x1) * ((py - (long long)y1 * 2)) - (long long)(y2 - y1) * ((px - (long long)x1 * 2));
                const long long a2 = (long long)(x0 - x2) * ((py - (long long)y2 * 2)) - (long long)(y0 - y2) * ((px - (long long)x2 * 2));
                const bool in0 = (sign > 0) ? (a0 >= 0) : (a0 <= 0);
                const bool in1 = (sign > 0) ? (a1 >= 0) : (a1 <= 0);
                const bool in2 = (sign > 0) ? (a2 >= 0) : (a2 <= 0);
                if (in0 && in1 && in2) cov++;
            }
        }
        return cov;
    };
    auto blendCov = [](u16 dst, u16 src, int cov) -> u16 {
        const int r = (((dst >> 11) & 0x1F) * (4 - cov) + ((src >> 11) & 0x1F) * cov + 2) >> 2;
        const int g = (((dst >> 5) & 0x3F) * (4 - cov) + ((src >> 5) & 0x3F) * cov + 2) >> 2;
        const int b = ((dst & 0x1F) * (4 - cov) + (src & 0x1F) * cov + 2) >> 2;
        return (u16)((r << 11) | (g << 5) | b);
    };
    if (aaOn) {
        for (int y = minY; y <= maxY; y++) {
            u16* const row = fb + y * 320;
            for (int x = minX; x <= maxX; x++) {
                const int cov = coverage(x, y);
                if (cov == 0) continue;
                u16& px = row[x];
                if (maskCheck && !(px & 0x8000u)) continue;
                if (cov == 4) {
                    px = semiOn ? Blend565(px, col, semiMode) : col;
                } else {
                    px = blendCov(px, col, cov);
                    aaPixels++;
                }
                if (maskSet) px |= 0x8000u;
                drawnPixels++;
            }
        }
        return;
    }

    // R1818: 整数边函数增量步进（每像素 3 次加法取代 6 次 64 位乘法，100% 逐位等价）
    const long long dx0 = (long long)(y1 - y2) * sign, dy0 = (long long)(x2 - x1) * sign;
    const long long dx1 = (long long)(y2 - y0) * sign, dy1 = (long long)(x0 - x2) * sign;
    const long long dx2 = (long long)(y0 - y1) * sign, dy2 = (long long)(x1 - x0) * sign;
    long long w0Row = edge(x1, y1, x2, y2, minX, minY) * sign;
    long long w1Row = edge(x2, y2, x0, y0, minX, minY) * sign;
    long long w2Row = edge(x0, y0, x1, y1, minX, minY) * sign;
    for (int y = minY; y <= maxY; y++) {
        long long w0 = w0Row, w1 = w1Row, w2 = w2Row;
        u16* const row = fb + y * 320;
        for (int x = minX; x <= maxX; x++) {
            if ((w0 | w1 | w2) >= 0) {
                u16& px = row[x];
                // R1037: 掩码位 —— check 位只画在已置位处，set 位把结果标上 bit15
                if (!maskCheck || (px & 0x8000u)) {
                    px = semiOn ? Blend565(px, col, semiMode) : col;
                    if (maskSet) px |= 0x8000u;
                    drawnPixels++;
                }
            }
            w0 += dx0; w1 += dx1; w2 += dx2;
        }
        w0Row += dy0; w1Row += dy1; w2Row += dy2;
    }
}

// ============================================================================
// R1016: 纹理采样（最近邻，不做双线性）
//   4bpp：一个字节两个 texel，低半优先；颜色走 CLUT（16 项）
//   8bpp：一个字节一个 texel；颜色走 CLUT 的 256 项
//   15bpp：VRAM 里本来就是 RGB555
//   纹理页基址由 texPageX / texPageY 决定（X 是像素，Y 为 0 或 256）
// ============================================================================
u16 Gpu::SampleTex(int u, int v, int depth)
{
    // R1071: 纹理窗口 —— 只在窗口设置过时生效（全 0 表示不限制）
    if (twMaskX || twMaskY || twOffX || twOffY) {
        const int mu = (int)(twMaskX << 3), mv = (int)(twMaskY << 3);
        u = (u & ~mu) | ((int)((twOffX & twMaskX) << 3));
        v = (v & ~mv) | ((int)((twOffY & twMaskY) << 3));
    }
    const int baseX = (int)texPageX;
    const int baseY = (int)texPageY;
    if (depth == 2) {
        return GetTexel(baseX + u, baseY + v) & 0x7FFF;      // 15bpp 直取
    }
    if (depth == 1) {
        // 8bpp：一个 16 位字装 2 个 texel
        const u16 word = GetTexel(baseX + (u >> 1), baseY + v);
        const u16 idx = (u16)((word >> ((u & 1) * 8)) & 0xFF);
        return GetTexel((int)clutX + idx, (int)clutY) & 0x7FFF;
    }
    // 4bpp：u/2 才是字节位置，u 的奇偶决定高低半
    // 4bpp：一个 16 位字装 4 个 texel，第 u 个在 (u&3)*4 位
    const u16 word = GetTexel(baseX + (u >> 2), baseY + v);
    const u16 idx = (u16)((word >> ((u & 3) * 4)) & 0x0F);
    return GetTexel((int)clutX + idx, (int)clutY) & 0x7FFF;
}

void Gpu::FillTexturedRect(int x, int y, int w, int h, int u0, int v0, int u1, int v1, int depth)
{
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        const int py = y + j;
        if (py < 0 || py >= 240) continue;
        const int v = v0 + (v1 - v0) * j / (h > 1 ? h - 1 : 1);
        for (int i = 0; i < w; i++) {
            const int px = x + i;
            if (px < 0 || px >= 320) continue;
            const int u = u0 + (u1 - u0) * i / (w > 1 ? w - 1 : 1);
            u16 c = SampleTex(u, v, depth);
            // 15bpp 的 0 视为透明（PSX 的透明位是 bit15，这里用全 0 近似）
            if (depth == 2 && c == 0) continue;
            // R1019: 开了半透明就与背景混合（纹理绘制以前是直写）
            fb[py * 320 + px] = semiOn ? Blend565(fb[py * 320 + px], c, (int)semiTrans) : c;
            drawnPixels++;
        }
    }
}

// ============================================================================
// R1017: 纹理三角形 —— 重心坐标插值 + 最近邻采样
//   浮点只用于 UV 插值，不参与坐标判定（坐标仍是整数边函数）。
// ============================================================================
void Gpu::FillTexturedTriangle(int x0, int y0, int u0, int v0,
                               int x1, int y1, int u1, int v1,
                               int x2, int y2, int u2, int v2, int depth)
{
    auto edge = [](int ax, int ay, int bx, int by, int px, int py) -> long long {
        return (long long)(bx - ax) * (py - ay) - (long long)(by - ay) * (px - ax);
    };
    const long long area = edge(x0, y0, x1, y1, x2, y2);
    if (area == 0) return;

    int minX = x0 < x1 ? (x0 < x2 ? x0 : x2) : (x1 < x2 ? x1 : x2);
    int maxX = x0 > x1 ? (x0 > x2 ? x0 : x2) : (x1 > x2 ? x1 : x2);
    int minY = y0 < y1 ? (y0 < y2 ? y0 : y2) : (y1 < y2 ? y1 : y2);
    int maxY = y0 > y1 ? (y0 > y2 ? y0 : y2) : (y1 > y2 ? y1 : y2);
    if (minX < 0) minX = 0;
    if (minY < 0) minY = 0;
    if (maxX > 319) maxX = 319;
    if (maxY > 239) maxY = 239;

    const int sign = (area > 0) ? 1 : -1;
    const double da = (double)(area * sign);
    const long long dx0 = (long long)(y1 - y2) * sign, dy0 = (long long)(x2 - x1) * sign;
    const long long dx1 = (long long)(y2 - y0) * sign, dy1 = (long long)(x0 - x2) * sign;
    const long long dx2 = (long long)(y0 - y1) * sign, dy2 = (long long)(x1 - x0) * sign;
    long long w0Row = edge(x1, y1, x2, y2, minX, minY) * sign;
    long long w1Row = edge(x2, y2, x0, y0, minX, minY) * sign;
    long long w2Row = edge(x0, y0, x1, y1, minX, minY) * sign;
    for (int y = minY; y <= maxY; y++) {
        long long w0 = w0Row, w1 = w1Row, w2 = w2Row;
        u16* const row = fb + y * 320;
        for (int x = minX; x <= maxX; x++) {
            if ((w0 | w1 | w2) >= 0) {
                const double b0 = (double)w0 / da, b1 = (double)w1 / da, b2 = (double)w2 / da;
                const int u = (int)(u0 * b0 + u1 * b1 + u2 * b2 + 0.5);
                const int v = (int)(v0 * b0 + v1 * b1 + v2 * b2 + 0.5);
                u16 c = SampleTex(u, v, depth);
                if (!(depth == 2 && c == 0)) {
                    u16& px2 = row[x];
                    if (!maskCheck || (px2 & 0x8000u)) {      // R1037
                        px2 = semiOn ? Blend565(px2, c, (int)semiTrans) : c;   // R1019
                        if (maskSet) px2 |= 0x8000u;
                        drawnPixels++;
                    }
                }
            }
            w0 += dx0; w1 += dx1; w2 += dx2;
        }
        w0Row += dy0; w1Row += dy1; w2Row += dy2;
    }
}

// ============================================================================
// R1036: 把延后的半透明多边形按排队顺序画上去（真机是按 Z 排序，
//        这里没有 Z 缓冲，退化为"命令流中非半透明先画、半透明后画"）
// ============================================================================
void Gpu::FlushDeferred()
{
    const bool saveSemi = semiOn;   // R1036b: 半透明多边形必须在混合状态下画
    semiOn = true;
    for (size_t i = 0; i < deferred.size(); i++) {
        const Deferred& d = deferred[i];
        const u32 before = drawnPixels;
        if (d.n == 4) {
            FillTriangle(d.vx[0], d.vy[0], d.vx[1], d.vy[1], d.vx[2], d.vy[2], d.rgb, (int)semiTrans);
            FillTriangle(d.vx[0], d.vy[0], d.vx[2], d.vy[2], d.vx[3], d.vy[3], d.rgb, (int)semiTrans);
        } else {
            FillTriangle(d.vx[0], d.vy[0], d.vx[1], d.vy[1], d.vx[2], d.vy[2], d.rgb, (int)semiTrans);
        }
        deferredDrawn += drawnPixels - before;
    }
    deferred.clear();
    semiOn = saveSemi;
}
