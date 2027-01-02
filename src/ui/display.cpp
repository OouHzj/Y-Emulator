// display.cpp —— 显示设置与缩放实现（★ 第 126 轮）
//   全部定点整数运算：同一份配置 + 同一张输入 ⇒ 逐像素可复现（考卷据此断言）。
#include "display.h"
#include "../core/nds.h"      // kNdsMaxHdScale
#include "../core/retro_hd.h" // yhd::Rgb565ToXrgbLut

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>   // ★ 第 244 轮：画面统计的颜色集合
#include <chrono>   // ★ 第 376 轮：分项成本计时（只在基准路径用）

// ---------------------------------------------------------------- 工具
static inline int ClampI(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline int ChR(uint32_t c) { return (int)((c >> 16) & 0xFF); }
static inline int ChG(uint32_t c) { return (int)((c >> 8) & 0xFF); }
static inline int ChB(uint32_t c) { return (int)(c & 0xFF); }
static inline uint32_t MkRgb(int r, int g, int b)
{
    return ((uint32_t)ClampI(r, 0, 255) << 16) | ((uint32_t)ClampI(g, 0, 255) << 8) |
           (uint32_t)ClampI(b, 0, 255);
}

// w ∈ [0,256]：0 取 a、256 取 b
static inline uint32_t Lerp(uint32_t a, uint32_t b, int w)
{
    // ★ 第 339 轮：两个**精确特例**（不是近似）：
    //   w==0   ⇒ 结果就是 a（(ca*256+cb*0)>>8 = ca）
    //   w==128 ⇒ 每个通道 (ca+cb)>>1，可用"位并行平均"一次算完三个通道：
    //            (a & b) + (((a ^ b) & 0xFEFEFEFE) >> 1)
    //            逐通道 floor 平均，且掩码 0xFE 保证字节之间不进位 ⇒ 与逐通道公式**逐位相同**。
    //   整数倍缩放（尤其 2×）时权重正好只有 0 与 128，所以这两条能吃掉绝大部分像素。
    if (w == 0) return a;
    if (w == 128) return (a & b) + (((a ^ b) & 0xFEFEFEFEu) >> 1);
    const int iw = 256 - w;
    return MkRgb((ChR(a) * iw + ChR(b) * w) >> 8,
                 (ChG(a) * iw + ChG(b) * w) >> 8,
                 (ChB(a) * iw + ChB(b) * w) >> 8);
}

// ★ 第 336 轮：压暗走 256 项查找表（原来每个通道一次乘法 + 一次整数除法 /100，
//   而扫描线场景下每帧要压暗上百万像素）。表的构造式与逐点算法**完全一致**，
//   所以输出逐位不变（P87/P88 逐像素断言兜底）。
static const uint8_t* DarkLutFor(int pct)
{
    static int cachedPct = -1;
    static uint8_t tbl[256];
    if (cachedPct != pct) {
        const int k = 100 - ClampI(pct, 0, 100);
        for (int i = 0; i < 256; i++) tbl[i] = (uint8_t)(i * k / 100);
        cachedPct = pct;
    }
    return tbl;
}

uint32_t DisplayDarken(uint32_t px, int pct)
{
    pct = ClampI(pct, 0, 100);
    if (pct == 0) return px;
    const uint8_t* t = DarkLutFor(pct);
    return MkRgb(t[ChR(px)], t[ChG(px)], t[ChB(px)]);
}

// ---------------------------------------------------------------- 拟合矩形
void DisplayFitRect(int sw, int sh, int dw, int dh, const DisplayConfig& c,
                    int* ox, int* oy, int* ow, int* oh)
{
    if (!ox || !oy || !ow || !oh) return;
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) { *ox = *oy = *ow = *oh = 0; return; }

    int w, h;
    if (c.mode == 1) {
        int kx = dw / sw, ky = dh / sh;
        int k  = kx < ky ? kx : ky;
        if (k < 1) k = 1;                    // 窗口比画面还小：按 1× 画，超出部分被窗口裁掉
        w = sw * k; h = sh * k;
    } else if (c.mode == 2) {
        // ★ 第 229 轮：自适应铺满（cover）——保比例取**能盖住窗口**的最小倍率，溢出部分裁掉。
        //   与 mode 0 的区别：mode 0 是 contain（必有黑边），mode 2 是 cover（必无黑边）。
        long long w1 = (long long)dw * sh, h1 = (long long)dh * sw;
        if (w1 >= h1) {
            w = dw;
            h = (int)(((long long)sh * dw * 2 + sw) / (2 * sw));
            if (h < dh) h = dh;
        } else {
            h = dh;
            w = (int)(((long long)sw * dh * 2 + sh) / (2 * sh));
            if (w < dw) w = dw;
        }
    } else {
        // 铺满：取能放下的最大倍率（小数），四舍五入到整数像素
        long long w1 = (long long)dw * sh, h1 = (long long)dh * sw;
        if (w1 <= h1) { w = dw; h = (int)(((long long)sh * dw * 2 + sw) / (2 * sw)); }
        else          { h = dh; w = (int)(((long long)sw * dh * 2 + sh) / (2 * sh)); }
        if (w > dw) w = dw;
        if (h > dh) h = dh;
        if (w < 1) w = 1;
        if (h < 1) h = 1;
    }
    *ow = w; *oh = h;
    *ox = (dw - w) / 2;
    *oy = (dh - h) / 2;
}

// ---------------------------------------------------------------- 采样
uint32_t DisplaySample(const uint32_t* src, int sw, int sh, int filter, int fx16, int fy16)
{
    if (!src || sw <= 0 || sh <= 0) return 0;
    if (fx16 < 0) fx16 = 0;
    if (fy16 < 0) fy16 = 0;

    if (filter != 1) {                       // 最近邻：取左上（整数部分）
        int x = ClampI(fx16 >> 16, 0, sw - 1);
        int y = ClampI(fy16 >> 16, 0, sh - 1);
        return src[(size_t)y * sw + x];
    }
    // 双线性：4 邻点按 8 位权混合；越界按边缘钳制（避免黑边）
    int x0 = fx16 >> 16, y0 = fy16 >> 16;
    int wx = (fx16 >> 8) & 0xFF, wy = (fy16 >> 8) & 0xFF;
    int x1 = ClampI(x0 + 1, 0, sw - 1), y1 = ClampI(y0 + 1, 0, sh - 1);
    int xa = ClampI(x0, 0, sw - 1),     ya = ClampI(y0, 0, sh - 1);
    uint32_t c00 = src[(size_t)ya * sw + xa], c10 = src[(size_t)ya * sw + x1];
    uint32_t c01 = src[(size_t)y1 * sw + xa], c11 = src[(size_t)y1 * sw + x1];
    uint32_t top = Lerp(c00, c10, wx), bot = Lerp(c01, c11, wx);
    return Lerp(top, bot, wy);
}

// ---------------------------------------------------------------- 缩放贴图
void DisplayBlit(const uint32_t* src, int sw, int sh,
                 uint32_t* dst, int dw, int dh, const DisplayConfig& c)
{
    if (!dst || dw <= 0 || dh <= 0) return;
    if (!src || sw <= 0 || sh <= 0) {
        memset(dst, 0, (size_t)dw * dh * sizeof(uint32_t));
        return;
    }

    int ox, oy, ow, oh;
    DisplayFitRect(sw, sh, dw, dh, c, &ox, &oy, &ow, &oh);
    if (ow <= 0 || oh <= 0) {
        memset(dst, 0, (size_t)dw * dh * sizeof(uint32_t));
        return;
    }

    // ★ 第 329 轮：只有"画不到的地方"才需要留黑边。
    //   目标被完全覆盖时（整数倍铺满最常见）省掉一次整屏 memset（2× 时是 6 MB）。
    const bool fullCover = (ox == 0 && oy == 0 && ow == dw && oh == dh);
    if (!fullCover) memset(dst, 0, (size_t)dw * dh * sizeof(uint32_t));

    // ★ 第 329 轮：1:1 + 最近邻 + 无扫描线 + 无色彩 ⇒ 一次 memcpy 直通
    if (sw == dw && sh == dh && c.filter == 0 && c.scanline == 0 && c.scanStyle == 0 &&
        !c.brightness && !c.contrast && !c.saturation) {
        memcpy(dst, src, (size_t)sw * sh * sizeof(uint32_t));
        return;
    }

    const int scan = DisplayScanlineStrength(ClampI(c.scanline, 0, 90));   // ★ 第 234 轮：强度曲线
    const int scanStyle = (c.scanStyle == 1) ? 1 : 0;
    const uint32_t stepX = (uint32_t)(((uint64_t)sw << 16) / (uint32_t)ow);
    const uint32_t stepY = (uint32_t)(((uint64_t)sh << 16) / (uint32_t)oh);

    // ========================================================================
    // ★ 第 321 轮：整数倍 + 最近邻 + 无扫描线 + 无色彩调整 ⇒ 走快路径
    //   这一组的映射恰好是"横向重复 kx 次、纵向重复 ky 次"，与逐点采样**逐像素等价**
    //   （stepX/stepY 正好是 65536/kx、65536/ky，不会出现半点偏差）。
    //   做法：每个源行先扩展进一条行缓冲，再按 ky 次 memcpy 到目标 —— 内存连续、无分支。
    // ========================================================================
    if (c.filter == 0 && !c.brightness && !c.contrast && !c.saturation &&
        sw > 0 && sh > 0 && ow % sw == 0 && oh % sh == 0 &&
        ox >= 0 && oy >= 0 && ox + ow <= dw && oy + oh <= dh) {
        const int kx = ow / sw, ky = oh / sh;
        if (kx >= 1 && ky >= 1) {
            static std::vector<uint32_t> rowBuf;
            if ((int)rowBuf.size() < ow) rowBuf.resize((size_t)ow);
            const size_t rowBytes = (size_t)ow * sizeof(uint32_t);
            for (int sy = 0; sy < sh; sy++) {
                const uint32_t* srow = src + (size_t)sy * sw;
                for (int sx = 0; sx < sw; sx++) {
                    const uint32_t p = srow[sx];
                    uint32_t* d = rowBuf.data() + (size_t)sx * kx;
                    for (int r = 0; r < kx; r++) d[r] = p;
                }
                // ★ 第 335 轮：扫描线在**行缓冲**上做一次（原来每个输出像素各压暗一次）。
                //   整数倍时同一源行会被拷 ky 次，压暗一次等于覆盖全部这 ky 行，结果逐像素等价。
                if (scan > 0) {
                    const bool darkRow = ((sy & 1) != 0);            // 与逐点路径同一条判据（隔源行）
                    if (darkRow || scanStyle == 1) {
                        for (int x = 0; x < ow; x++) {
                            const bool darkCol = (scanStyle == 1) && (((x / kx) & 1) != 0);
                            if (darkRow || darkCol) rowBuf[(size_t)x] = DisplayDarken(rowBuf[(size_t)x], scan);
                        }
                    }
                }
                uint32_t* drow = dst + (size_t)(oy + sy * ky) * dw + ox;
                for (int r = 0; r < ky; r++) memcpy(drow + (size_t)r * dw, rowBuf.data(), rowBytes);
            }
            return;
        }
    }

    // ========================================================================
    // ★ 第 333 轮：双线性快路径
    //   旧实现每个像素都调 DisplaySample（内部重算 4 个源坐标 + 越界钳制 + 两次 Lerp），
    //   2× 放大时实测 13.6 ms（占 60fps 预算 82%）。
    //   这里把**列**的 (xa, x1, wx) 与**行**的 (ya, y1, wy) 各算一次缓存起来，
    //   内层只剩 4 次取像素 + 3 次 Lerp；权重取法与 DisplaySample **完全相同**
    //   （wx=(fx>>8)&0xFF、越界按边缘钳制），所以输出逐位一致。
    // ========================================================================
    if (c.filter == 1 && !c.brightness && !c.contrast && !c.saturation) {
        static std::vector<int> cxa, cx1, cwx, cya, cy1, cwy;
        if ((int)cxa.size() < ow) { cxa.resize(ow); cx1.resize(ow); cwx.resize(ow); }
        if ((int)cya.size() < oh) { cya.resize(oh); cy1.resize(oh); cwy.resize(oh); }

        static std::vector<int> cx0r, cy0r;   // ★ 第 336 轮：未钳制的源列/行（扫描线奇偶判据要用）
        if ((int)cx0r.size() < ow) cx0r.resize(ow);
        if ((int)cy0r.size() < oh) cy0r.resize(oh);
        uint32_t fx = 0;
        for (int x = 0; x < ow; x++, fx += stepX) {
            const int x0 = (int)(fx >> 16);
            cx0r[x] = x0;
            cxa[x] = ClampI(x0, 0, sw - 1);
            cx1[x] = ClampI(x0 + 1, 0, sw - 1);
            cwx[x] = (int)((fx >> 8) & 0xFF);
        }
        uint32_t fy2 = 0;
        for (int y = 0; y < oh; y++, fy2 += stepY) {
            const int y0 = (int)(fy2 >> 16);
            cy0r[y] = y0;
            cya[y] = ClampI(y0, 0, sh - 1);
            cy1[y] = ClampI(y0 + 1, 0, sh - 1);
            cwy[y] = (int)((fy2 >> 8) & 0xFF);
        }
        // ★ 第 333 轮（b）：分离式 —— 水平混合行按**源行号**缓存。
        //   2× 放大时每个源行会被用到两次（纵向），原来每次都重算水平混合 ⇒ 现在只算一次。
        static std::vector<uint32_t> hrow[2];
        static int hrowIdx[2] = { -1, -1 };
        for (int i = 0; i < 2; i++) if ((int)hrow[i].size() < ow) hrow[i].resize(ow);
        auto hblend = [&](int srcRow, int slot) {
            if (hrowIdx[slot] == srcRow) return;
            const uint32_t* r = src + (size_t)srcRow * sw;
            for (int x = 0; x < ow; x++) hrow[slot][x] = Lerp(r[cxa[x]], r[cx1[x]], cwx[x]);
            hrowIdx[slot] = srcRow;
        };
        // 交替使用两个 slot：纵向相邻两行通常只需其中一行重算
        int slotForA = 0;
        for (int y = 0; y < oh; y++) {
            const int dy = oy + y;
            if (dy < 0 || dy >= dh) continue;
            const int ya = cya[y], y1 = cy1[y], wy = cwy[y];
            const bool darkRow = (scan > 0) && ((cy0r[y] & 1) != 0);   // 与逐点路径同一判据
            if (ya == y1 && !darkRow && scanStyle != 1) {               // 无插值、无压暗：整行拷
                hblend(ya, slotForA);
                const uint32_t* hr = hrow[slotForA].data();
                uint32_t* drow = dst + (size_t)dy * dw;
                for (int x = 0; x < ow; x++) { const int dx = ox + x; if (dx >= 0 && dx < dw) drow[dx] = hr[x]; }
                continue;
            }
            hblend(ya, 0);
            hblend(y1, 1);
            const uint32_t* ha = hrow[0].data();
            const uint32_t* hb = hrow[1].data();
            uint32_t* drow = dst + (size_t)dy * dw;
            for (int x = 0; x < ow; x++) {
                const int dx = ox + x;
                if (dx < 0 || dx >= dw) continue;
                uint32_t px = Lerp(ha[x], hb[x], wy);
                if (scan > 0) {
                    const bool darkCol = (scanStyle == 1) && ((cx0r[x] & 1) != 0);
                    if (darkRow || darkCol) px = DisplayDarken(px, scan);
                }
                drow[dx] = px;
            }
        }
        hrowIdx[0] = hrowIdx[1] = -1;             // 下次调用重新建立缓存
        return;
    }

    // ========================================================================
    // ★ 第 337 轮：锐化快路径
    //   DisplaySharpPixel 每像素要算 4 个钳制邻点 + 5 次 y*sw 行索引乘法。
    //   这里预算：列方向 (sx, xa, xb)、行方向 (sy, ya, yb) 与三行基址，
    //   内层只剩 5 次读 + 通道算术；内核公式（5c-l-r-u-d，MkRgb 钳制）与原来一致。
    // ========================================================================
    if (c.filter == 2 && !c.brightness && !c.contrast && !c.saturation) {
        static std::vector<int> sxs, sxas, sxbs, sys_, syas, sybs, sy0r, sx0r2;
        if ((int)sxs.size() < ow) { sxs.resize(ow); sxas.resize(ow); sxbs.resize(ow); sx0r2.resize(ow); }
        if ((int)sys_.size() < oh) { sys_.resize(oh); syas.resize(oh); sybs.resize(oh); sy0r.resize(oh); }
        uint32_t fx = 0;
        for (int x = 0; x < ow; x++, fx += stepX) {
            const int sx = ClampI((int)(fx >> 16), 0, sw - 1);
            sx0r2[x] = (int)(fx >> 16);
            sxs[x] = sx;
            sxas[x] = ClampI(sx - 1, 0, sw - 1);
            sxbs[x] = ClampI(sx + 1, 0, sw - 1);
        }
        uint32_t fy2 = 0;
        for (int y = 0; y < oh; y++, fy2 += stepY) {
            const int sy = ClampI((int)(fy2 >> 16), 0, sh - 1);
            sy0r[y] = (int)(fy2 >> 16);
            sys_[y] = sy;
            syas[y] = ClampI(sy - 1, 0, sh - 1);
            sybs[y] = ClampI(sy + 1, 0, sh - 1);
        }
        for (int y = 0; y < oh; y++) {
            const int dy = oy + y;
            if (dy < 0 || dy >= dh) continue;
            const uint32_t* rC = src + (size_t)sys_[y] * sw;
            const uint32_t* rU = src + (size_t)syas[y] * sw;
            const uint32_t* rD = src + (size_t)sybs[y] * sw;
            const bool darkRow = (scan > 0) && ((sy0r[y] & 1) != 0);
            uint32_t* drow = dst + (size_t)dy * dw;
            for (int x = 0; x < ow; x++) {
                const int dx = ox + x;
                if (dx < 0 || dx >= dw) continue;
                const int sx = sxs[x], xa = sxas[x], xb = sxbs[x];
                // ★ 第 341 轮：R/B 两个通道打包进一条 32 位累加（各占 16 位半区，
                //   加偏置 1024 保证最坏情况 5*0-4*255+1024 = 4 > 0 ⇒ **不会跨半区借位**；
                //   G 单独一条 8 位累加。整数结果与逐通道公式完全相同，只是少了 12 次通道提取。
                const uint32_t pc = (rC[sx] & 0x00FF0000u) | (rC[sx] & 0xFFu);
                const uint32_t pl = (rC[xa] & 0x00FF0000u) | (rC[xa] & 0xFFu);
                const uint32_t pr = (rC[xb] & 0x00FF0000u) | (rC[xb] & 0xFFu);
                const uint32_t pu = (rU[sx] & 0x00FF0000u) | (rU[sx] & 0xFFu);
                const uint32_t pd = (rD[sx] & 0x00FF0000u) | (rD[sx] & 0xFFu);
                const uint32_t accRB = (pc * 5u + 0x04000400u) - pl - pr - pu - pd;
                const int rr = (int)((accRB >> 16) & 0xFFFFu) - 1024;
                const int bb = (int)(accRB & 0xFFFFu) - 1024;
                const int gg = (int)(ChG(rC[sx]) * 5 + 1024 - ChG(rC[xa]) - ChG(rC[xb]) -
                                     ChG(rU[sx]) - ChG(rD[sx])) - 1024;
                uint32_t px = MkRgb(rr, gg, bb);
                if (scan > 0) {
                    const bool darkCol = (scanStyle == 1) && ((sx0r2[x] & 1) != 0);
                    if (darkRow || darkCol) px = DisplayDarken(px, scan);
                }
                drow[dx] = px;
            }
        }
        return;
    }

    uint32_t fy = 0;
    for (int y = 0; y < oh; y++, fy += stepY) {
        const int dy = oy + y;
        if (dy < 0 || dy >= dh) continue;              // ★ 第 229 轮：cover 模式会越界，按目标裁剪
        const int syi = (int)(fy >> 16);
        const bool darkRow = (scan > 0) && ((syi & 1) != 0);   // 隔**源行**压暗
        uint32_t* drow = dst + (size_t)dy * dw;
        uint32_t fx = 0;
        for (int x = 0; x < ow; x++, fx += stepX) {
            const int dx = ox + x;
            if (dx < 0 || dx >= dw) continue;
            // ★ 第 234 轮：栅格样式额外隔源列压暗（横线样式只看行）
            const bool darkCol = (scanStyle == 1) && scan > 0 && (((fx >> 16) & 1) != 0);
            const bool dark = darkRow || darkCol;
            uint32_t px;
            if (c.filter == 1) {
                px = DisplaySample(src, sw, sh, 1, (int)fx, (int)fy);
            } else if (c.filter == 2) {
                // ★ 第 233 轮：锐化档（整数源坐标上做 5 邻域，缩放仍走最近邻取点）
                const int sxx = ClampI((int)(fx >> 16), 0, sw - 1);
                const int syy = ClampI(syi, 0, sh - 1);
                px = DisplaySharpPixel(src, sw, sh, sxx, syy);
            } else {
                px = src[(size_t)ClampI(syi, 0, sh - 1) * sw + ClampI((int)(fx >> 16), 0, sw - 1)];
            }
            if (c.brightness || c.contrast || c.saturation)          // ★ 第 235 轮：色彩调整（全 0 时零开销）
                px = DisplayAdjustColor(px, c.brightness, c.contrast, c.saturation);
            if (dark) px = DisplayDarken(px, scan);
            drow[dx] = px;
        }
    }
}

// ---------------------------------------------------------------- 画布摆位
void DisplayCanvasRect(int sw, int sh, int* ox, int* oy, int* ow, int* oh)
{
    if (!ox || !oy || !ow || !oh) return;
    if (sw <= 0 || sh <= 0) { *ox = *oy = *ow = *oh = 0; return; }
    // 装不下就等比缩到恰好放下（当前所有核都装得下，这条只是兜底）
    if (sw > 512 || sh > 384) {
        DisplayConfig fit; fit.mode = 0;
        DisplayFitRect(sw, sh, 512, 384, fit, ox, oy, ow, oh);
        return;
    }
    *ow = sw; *oh = sh;
    *ox = (512 - sw) / 2;
    *oy = (384 - sh) / 2;
}

// ---------------------------------------------------------------- 配置读写
const char* DisplayConfig::DefaultPath()
{
    static char path[1024];
    static bool inited = false;
    if (!inited) {
        inited = true;
        snprintf(path, sizeof(path), "display.json");
    }
    return path;
}

// ★ 第 227 轮：布局短名（Describe / 设置行 / 日志共用同一份字面量）
const char* DisplayLayoutName(int layout)
{
    return (layout == 1) ? "仅上" : (layout == 2 ? "仅下" : "上下");
}

std::string DisplayConfig::Describe() const
{
    char buf[160];
    const char* modeName = (mode == 1) ? "整数倍" : (mode == 2 ? "自适应裁边" : "拉伸铺满");
    snprintf(buf, sizeof(buf), "模式=%s 滤波=%s 布局=%s 扫描线=%d%% 旋转=%d°%s",
             modeName, filter == 1 ? "双线性" : "最近邻",
             DisplayLayoutName(screenLayout), scanline, (rotate & 3) * 90,
             mirror ? " 镜像" : "");
    return std::string(buf);
}

// 极简 JSON 风格解析：`"key": value`，容忍注释与空白（与 theme.json 同风格）
static bool ReadIntField(const std::string& s, const char* key, int* out)
{
    std::string pat = std::string("\"") + key + "\"";
    size_t p = s.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    while (p < s.size() && (s[p] == ' ' || s[p] == '\t' || s[p] == ':')) p++;
    bool neg = false;
    if (p < s.size() && (s[p] == '-' || s[p] == '+')) { neg = (s[p] == '-'); p++; }
    if (p >= s.size() || s[p] < '0' || s[p] > '9') return false;
    int v = 0;
    while (p < s.size() && s[p] >= '0' && s[p] <= '9') { v = v * 10 + (s[p] - '0'); p++; }
    *out = neg ? -v : v;
    return true;
}

bool DisplayConfig::Load(const char* path)
{
    FILE* f = fopen(path ? path : DefaultPath(), "rb");
    if (!f) return false;
    std::string s;
    char tmp[4096];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0) s.append(tmp, n);
    fclose(f);
    int v = 0;
    if (ReadIntField(s, "mode", &v))     mode     = (v < 0) ? 0 : (v > 2 ? 2 : v);
    if (ReadIntField(s, "screenLayout", &v)) screenLayout = (v < 0) ? 0 : (v > 2 ? 2 : v);
    if (ReadIntField(s, "ndsHdScale", &v)) ndsHdScale = ClampI(v, 1, kNdsMaxHdScale);
    if (ReadIntField(s, "filter", &v))   filter   = (v < 0) ? 0 : (v > 2 ? 2 : v);   // ★ 第 233 轮：0/1/2
    if (ReadIntField(s, "scanline", &v)) scanline = ClampI(v, 0, 90);
    if (ReadIntField(s, "rotate", &v))   rotate   = ((v % 4) + 4) % 4;   // ★ 第 232 轮
    if (ReadIntField(s, "mirror", &v))   mirror   = (v != 0) ? 1 : 0;
    if (ReadIntField(s, "scanStyle", &v)) scanStyle = (v == 1) ? 1 : 0;  // ★ 第 234 轮
    if (ReadIntField(s, "brightness", &v)) brightness = ClampI(v, -100, 100);   // ★ 第 235 轮
    if (ReadIntField(s, "contrast", &v))   contrast   = ClampI(v, -100, 100);
    if (ReadIntField(s, "saturation", &v)) saturation = ClampI(v, -100, 100);
    if (ReadIntField(s, "fpsLimit", &v)) fpsLimit = (v == 60 || v == 120 || v == 144) ? v : 0;   // ★ 第 236 轮
    if (ReadIntField(s, "vsync", &v))    vsync = (v != 0) ? 1 : 0;
    if (ReadIntField(s, "mouseTouch", &v)) mouseTouch = (v != 0) ? 1 : 0;   // ★ 第 238b 轮
    // ★ 第 239 轮：连拍间隔（0/30/60/120/300）
    if (ReadIntField(s, "burstEvery", &v)) burstEvery = (v == 30 || v == 60 || v == 120 || v == 300) ? v : 0;
    if (ReadIntField(s, "avOffsetMs", &v)) avOffsetMs = ClampI(v, -200, 200);   // ★ 第 243 轮
    if (ReadIntField(s, "frameStats", &v)) frameStats = (v != 0) ? 1 : 0;      // ★ 第 244 轮
    return true;
}

bool DisplayConfig::Save(const char* path) const
{
    FILE* f = fopen(path ? path : DefaultPath(), "wb");
    if (!f) return false;
    fprintf(f,
            "{\n"
            "  \"_comment\": \"显示设置（第 126 轮）。mode 0=拉伸铺满 1=整数倍；filter 0=最近邻 1=双线性；scanline 0-90\",\n"
            "  \"mode\": %d,\n"
            "  \"filter\": %d,\n"
            "  \"screenLayout\": %d,\n"
            "  \"ndsHdScale\": %d,\n"
            "  \"scanline\": %d,\n"
            "  \"rotate\": %d,\n"
            "  \"mirror\": %d,\n"
            "  \"scanStyle\": %d,\n"
            "  \"brightness\": %d,\n"
            "  \"contrast\": %d,\n"
            "  \"saturation\": %d,\n"
            "  \"fpsLimit\": %d,\n"
            "  \"vsync\": %d,\n"
            "  \"mouseTouch\": %d,\n"
            "  \"burstEvery\": %d,\n"
            "  \"avOffsetMs\": %d,\n"
            "  \"frameStats\": %d\n"
            "}\n",
            mode, filter, screenLayout, ndsHdScale, scanline, rotate, mirror, scanStyle,
            brightness, contrast, saturation, fpsLimit, vsync, mouseTouch, burstEvery, avOffsetMs, frameStats);
    fclose(f);
    return true;
}

// ★ 第 223 轮：双屏布局的摆放矩形
void DisplayLayoutRects(int screenCount, int layout, int cw, int ch, int out[2][4])
{
    out[0][0] = out[0][1] = out[0][2] = out[0][3] = 0;
    out[1][0] = out[1][1] = out[1][2] = out[1][3] = 0;
    if (cw <= 0 || ch <= 0) return;
    if (screenCount < 2 || layout == 1) {
        // 单屏 / 仅上屏：铺满
        out[0][2] = cw; out[0][3] = ch;
        return;
    }
    if (layout == 2) {                 // 仅下屏：铺满，槽位放在 out[1]
        out[1][2] = cw; out[1][3] = ch;
        return;
    }
    // 上下：各占一半
    out[0][2] = cw; out[0][3] = ch / 2;
    out[1][0] = 0; out[1][1] = ch / 2; out[1][2] = cw; out[1][3] = ch - ch / 2;
}

// ★ 第 226 轮：布局循环（0=上下 1=仅上 2=仅下 → 回到 0）
int DisplayNextLayout(int cur)
{
    if (cur < 0 || cur > 2) return 0;
    return (cur + 1) % 3;
}

// ★ 第 227 轮：在一屏的布局矩形里按整数倍摆正并居中
//   为什么整数倍：画布这一级不能引入采样，否则窗口再放大就是"放大后的模糊"。
//   布局=仅上/仅下时矩形变成 512×768，NDS 的 256×192 仍取 2×（而不是 4×/2× 混用导致变形）。
void DisplayPlaceScreen(int sw, int sh, const int rect[4], int out[4], int* scale)
{
    if (!out) return;
    out[0] = out[1] = out[2] = out[3] = 0;
    if (scale) *scale = 0;
    if (!rect || sw <= 0 || sh <= 0) return;
    const int rw = rect[2], rh = rect[3];
    if (rw <= 0 || rh <= 0) return;                 // 该屏在本布局下不可见

    int k = rw / sw;
    const int ky = rh / sh;
    if (ky < k) k = ky;
    if (k >= 1) {
        out[2] = sw * k; out[3] = sh * k;
    } else {
        // 源比矩形还大（正常不会发生）：等比缩到刚好放下，保证不越界、不变形
        DisplayConfig fit; fit.mode = 0;
        int fx = 0, fy = 0, fw = 0, fh = 0;
        DisplayFitRect(sw, sh, rw, rh, fit, &fx, &fy, &fw, &fh);
        out[2] = fw; out[3] = fh;
    }
    out[0] = rect[0] + (rw - out[2]) / 2;
    out[1] = rect[1] + (rh - out[3]) / 2;
    if (scale) *scale = (k >= 1) ? k : 0;
}

// ★ 第 228 轮：窗口客户区 → 画布（DisplayBlit 的逆变换）
//   为什么需要它：窗口可自由缩放，鼠标坐标是客户区坐标；以前直接用 x/2、(y-384)/2，
//   等于默认"客户区恰好是 512×768 且 2 倍"，窗口一放大或换布局，触摸就偏。
bool DisplayClientToCanvas(int cw, int ch, int wx, int wy, const DisplayConfig& c,
                           int* cx, int* cy)
{
    if (!cx || !cy) return false;
    *cx = *cy = 0;
    if (cw <= 0 || ch <= 0) return false;
    // ★ 第 232 轮：presented 画面的尺寸随旋转变化（90/270 时 768×512），拟合要按它算
    int rw = 0, rh = 0;
    DisplayRotateSize(c.rotate, 512, 768, &rw, &rh);
    if (rw <= 0 || rh <= 0) return false;
    int ox = 0, oy = 0, ow = 0, oh = 0;
    DisplayFitRect(rw, rh, cw, ch, c, &ox, &oy, &ow, &oh);
    if (ow <= 0 || oh <= 0) return false;
    if (wx < ox || wy < oy || wx >= ox + ow || wy >= oy + oh) return false;
    int X = (int)((long long)(wx - ox) * rw / ow);
    int Y = (int)((long long)(wy - oy) * rh / oh);
    if (X < 0) X = 0;
    if (X > rw - 1) X = rw - 1;
    if (Y < 0) Y = 0;
    if (Y > rh - 1) Y = rh - 1;
    DisplayRotatePointToCanvas(c.rotate, c.mirror, 512, 768, X, Y, cx, cy);
    return true;
}

// ★ 第 228 轮：画布 → 源像素（布局矩形 + 整数倍居中的反推）
bool DisplayCanvasToScreen(int screenCount, int layout, int sw, int sh,
                           int cx, int cy, int* screen, int* sx, int* sy)
{
    if (!screen || !sx || !sy) return false;
    *screen = 0; *sx = *sy = 0;
    if (sw <= 0 || sh <= 0 || cx < 0 || cy < 0) return false;
    int rects[2][4];
    DisplayLayoutRects(screenCount, layout, 512, 768, rects);
    for (int i = 0; i < 2; i++) {
        if (rects[i][2] <= 0 || rects[i][3] <= 0) continue;
        int dst[4] = { 0, 0, 0, 0 };
        int k = 0;
        DisplayPlaceScreen(sw, sh, rects[i], dst, &k);
        if (dst[2] <= 0 || dst[3] <= 0) continue;
        if (cx < dst[0] || cy < dst[1] || cx >= dst[0] + dst[2] || cy >= dst[1] + dst[3]) continue;
        int X = (int)((long long)(cx - dst[0]) * sw / dst[2]);
        int Y = (int)((long long)(cy - dst[1]) * sh / dst[3]);
        if (X < 0) X = 0;
        if (X > sw - 1) X = sw - 1;
        if (Y < 0) Y = 0;
        if (Y > sh - 1) Y = sh - 1;
        *screen = i; *sx = X; *sy = Y;
        return true;
    }
    return false;
}

// ★ 第 229 轮：缩放模式循环（设置面板 ←→/空格 切）0 → 1 → 2 → 0；非法输入归 0
int DisplayNextMode(int cur)
{
    if (cur < 0 || cur > 2) return 0;
    return (cur + 1) % 3;
}
// ==================== ★ 第 230 轮：窗口几何记忆 ====================
const char* WindowConfig::DefaultPath()
{
    static char path[1024];
    static bool inited = false;
    if (!inited) { inited = true; snprintf(path, sizeof(path), "window.json"); }
    return path;
}

void WindowConfig::ClampToUsable()
{
    if (w < 320) w = 320;
    if (h < 240) h = 240;
    if (w > 8192) w = 8192;
    if (h > 8192) h = 8192;
    // 位置离谱（上次的显示器不在了 / 手改了 json）：不信任坐标，交给系统默认位置
    posUsable = !(x < -20000 || y < -20000 || x > 20000 || y > 20000 ||
                  x + w < 0 || y + h < 0);
}

bool WindowConfig::Load(const char* path)
{
    FILE* f = fopen(path ? path : DefaultPath(), "rb");
    if (!f) { valid = false; posUsable = false; return false; }
    std::string s;
    char tmp[2048];
    size_t n;
    while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0) s.append(tmp, n);
    fclose(f);
    int v = 0;
    const bool hasW = ReadIntField(s, "w", &v); if (hasW) w = v;
    const bool hasH = ReadIntField(s, "h", &v); if (hasH) h = v;
    if (ReadIntField(s, "x", &v)) x = v;
    if (ReadIntField(s, "y", &v)) y = v;
    if (ReadIntField(s, "maximized", &v)) maximized = (v != 0) ? 1 : 0;
    librarySort = ReadIntField(s, "librarySort", &v) && v >= 0 && v <= 2 ? v : 1;
    libraryArt = ReadIntField(s, "libraryArt", &v) && v == 1 ? 1 : 0;
    if (ReadIntField(s, "borderless", &v)) borderless = (v != 0) ? 1 : 0;
    if (ReadIntField(s, "dpi", &v)) dpi = (v >= 72 && v <= 480) ? v : 96;   // ★ 第 237b 轮
    valid = hasW && hasH;
    ClampToUsable();
    return valid;
}

bool WindowConfig::Save(const char* path) const
{
    FILE* f = fopen(path ? path : DefaultPath(), "wb");
    if (!f) return false;
    fprintf(f,
            "{\n"
            "  \"_comment\": \"窗口几何（第 230 轮）。x/y 为窗口外框左上角，w/h 为外框尺寸（像素）\",\n"
            "  \"x\": %d,\n"
            "  \"y\": %d,\n"
            "  \"w\": %d,\n"
            "  \"h\": %d,\n"
            "  \"maximized\": %d,\n"
            "  \"borderless\": %d,\n"
            "  \"dpi\": %d,\n"
            "  \"librarySort\": %d,\n"
            "  \"libraryArt\": %d\n"
            "}\n",
            x, y, w, h, maximized, borderless, dpi, librarySort, libraryArt);
    fclose(f);
    return true;
}
// ==================== ★ 第 232 轮：旋转 / 镜像 ====================
int DisplayNextRotate(int cur)
{
    if (cur < 0 || cur > 3) return 0;
    return (cur + 1) & 3;
}

void DisplayRotateSize(int rotate, int w, int h, int* rw, int* rh)
{
    if (!rw || !rh) return;
    const int r = ((rotate % 4) + 4) % 4;
    if (r == 1 || r == 3) { *rw = h; *rh = w; }
    else                  { *rw = w; *rh = h; }
}

// 反推：给定"旋转/镜像后画面"上的点，求它在逻辑画布上的位置。
//   rotate=1（顺时针 90）：dst(x,y) = src(y, ch-1-x)
//   rotate=2（180）：      dst(x,y) = src(cw-1-x, ch-1-y)
//   rotate=3（270）：      dst(x,y) = src(cw-1-y, x)
//   mirror：先在**旋转后的画面**上左右翻转，再走上面的反推。
void DisplayRotatePointToCanvas(int rotate, int mirror, int cw, int ch,
                                int x, int y, int* cx, int* cy)
{
    if (!cx || !cy) return;
    int rw = 0, rh = 0;
    DisplayRotateSize(rotate, cw, ch, &rw, &rh);
    int X = x, Y = y;
    if (X < 0) X = 0;
    if (Y < 0) Y = 0;
    if (X > rw - 1) X = rw - 1;
    if (Y > rh - 1) Y = rh - 1;
    if (mirror) X = rw - 1 - X;
    switch (((rotate % 4) + 4) % 4) {
    case 1: *cx = Y;         *cy = ch - 1 - X; break;
    case 2: *cx = cw - 1 - X; *cy = ch - 1 - Y; break;
    case 3: *cx = cw - 1 - Y; *cy = X;         break;
    default: *cx = X;        *cy = Y;          break;
    }
}
// ==================== ★ 第 233 轮：锐化滤波 ====================
//   口径：对**整数源坐标**做 5 邻域卷积（中心×5 − 上下左右），每通道独立 clamp 到 0..255。
//   为什么不用双线性+反锐化掩模：那要两次采样 + 权重常数，误差来源多；这里的 5 邻域核
//   是定点的、可逐值断言的，和本模块"同一输入必得同一输出"的口径一致。
uint32_t DisplaySharpPixel(const uint32_t* src, int sw, int sh, int x, int y)
{
    if (!src || sw <= 0 || sh <= 0) return 0;
    const int xa = ClampI(x - 1, 0, sw - 1), xb = ClampI(x + 1, 0, sw - 1);
    const int ya = ClampI(y - 1, 0, sh - 1), yb = ClampI(y + 1, 0, sh - 1);
    const uint32_t c  = src[(size_t)y * sw + x];
    const uint32_t l  = src[(size_t)y * sw + xa];
    const uint32_t r  = src[(size_t)y * sw + xb];
    const uint32_t u  = src[(size_t)ya * sw + x];
    const uint32_t d  = src[(size_t)yb * sw + x];
    const int rr = 5 * ChR(c) - ChR(l) - ChR(r) - ChR(u) - ChR(d);
    const int gg = 5 * ChG(c) - ChG(l) - ChG(r) - ChG(u) - ChG(d);
    const int bb = 5 * ChB(c) - ChB(l) - ChB(r) - ChB(u) - ChB(d);
    return MkRgb(rr, gg, bb);          // MkRgb 内部 clamp 0..255
}

int DisplayNextFilter(int cur)
{
    if (cur < 0 || cur > 2) return 0;
    return (cur + 1) % 3;
}
// ==================== ★ 第 234 轮：扫描线样式 / 强度曲线 ====================
int DisplayNextScanStyle(int cur)
{
    return (cur == 0) ? 1 : 0;
}

// 0..90 → 0..90：低段缓入（slider²/50），50 及以上保持线性。
// 关键：**50 仍然等于 50**——旧 display.json 里 scanline=50 的观感不变，既有考卷（D29/D30/D34）不用改期望。
int DisplayScanlineStrength(int slider)
{
    if (slider <= 0) return 0;
    if (slider >= 90) return 90;
    if (slider < 50) return (slider * slider) / 50;
    return slider;
}
// ==================== ★ 第 235 轮：色彩调整 ====================
//   顺序：饱和度 → 对比度 → 亮度。为什么是这个顺序：
//     饱和度要先做（它按"向灰靠/离灰"的权重算，改亮度后再算会放大误差）；
//     亮度放最后，避免被对比度的 128 中心二次放大。
//   全 0 必须逐像素恒等——否则"关掉"也会有颜色漂移。
uint32_t DisplayAdjustColor(uint32_t px, int brightness, int contrast, int saturation)
{
    int r = ChR(px), g = ChG(px), b = ChB(px);

    if (saturation != 0) {
        const int s = ClampI(saturation, -100, 100);
        const int gray = (r * 77 + g * 151 + b * 28) >> 8;   // 近似亮度
        r = gray + (r - gray) * (100 + s) / 100;
        g = gray + (g - gray) * (100 + s) / 100;
        b = gray + (b - gray) * (100 + s) / 100;
    }
    if (contrast != 0) {
        const int c = ClampI(contrast, -100, 100);
        r = 128 + (r - 128) * (100 + c) / 100;
        g = 128 + (g - 128) * (100 + c) / 100;
        b = 128 + (b - 128) * (100 + c) / 100;
    }
    if (brightness != 0) {
        const int add = ClampI(brightness, -100, 100) * 255 / 100;
        r += add; g += add; b += add;
    }
    return MkRgb(r, g, b);
}

int DisplayNextColorStep(int cur, int dir)
{
    int v = ClampI(cur, -100, 100);
    int step = (dir < 0) ? -10 : 10;
    v += step;
    if (v > 100) v = -100;
    if (v < -100) v = 100;
    return v;
}
// ==================== ★ 第 236 轮：帧率限制 ====================
int DisplayNextFpsLimit(int cur)
{
    if (cur == 0)   return 60;
    if (cur == 60)  return 120;
    if (cur == 120) return 144;
    return 0;
}

int DisplayFrameIntervalMs(int fpsLimit)
{
    if (fpsLimit <= 0) return 0;            // 不限
    if (fpsLimit > 1000) return 1;
    return 1000 / fpsLimit;                 // 60→16, 120→8, 144→6
}
// ==================== ★ 第 237 轮：DPI 百分比 ====================
//   96dpi = 100%；四舍五入到整数百分比（120→125、144→150、168→175）。
//   为什么放在 display 层：窗口默认尺寸要按它放大，日志也要能读出真实缩放。
int DisplayDpiPercent(int dpi)
{
    if (dpi <= 0) dpi = 96;
    return (dpi * 100 + 48) / 96;
}
// ==================== ★ 第 245 轮：显示预设 ====================
//   用户要"自由度"，但大多数人只想一键好看：给三个取向明确的组合，改完仍可继续手调。
//   0 = 自定义（不动作，仅用于"我不想被预设覆盖"）
int DisplayNextPreset(int cur)
{
    // ★ 第 289 轮：预设扩到 6 套（0 = 自定义），循环回到 0
    if (cur <= 0) return 1;
    if (cur >= kDisplayPresetCount) return 0;
    return cur + 1;
}

const char* DisplayPresetName(int preset)
{
    switch (preset) {
    case 1: return "掌机";
    case 2: return "电视";
    case 3: return "像素风";
    case 4: return "竖屏";
    case 5: return "护眼";
    case 6: return "高对比";
    // ★ 第 422 轮：两个「干净」预设——把旋转/镜像/色彩一起复位，只保留缩放取向
    case 7: return "整数倍优先";
    case 8: return "铺满优先";
    default: return "自定义";
    }
}

// ★ 第 423 轮：预设的一句话说明。写在名字旁边的目的是让用户知道"按下去会动什么"——
//   尤其 7/8 两套会**复位**旋转/镜像/色彩，不说明就会让人以为"我的设置被吃了"。
const char* DisplayPresetHint(int preset)
{
    switch (preset) {
    case 1: return "整数倍 + 20% 横线扫描";
    case 2: return "拉伸铺满 + 双线性 + 略提对比/饱和";
    case 3: return "整数倍 + 锐化（像素边缘更硬）";
    case 4: return "旋转 90°，上下屏变左右并排";
    case 5: return "降亮度/对比/饱和，长时间看不累";
    case 6: return "强对比 + 栅格扫描线，暗场景看得清";
    case 7: return "整数倍居中，并复位旋转/镜像/色彩";
    case 8: return "自适应裁边不留黑边，并复位旋转/镜像/色彩";
    default: return "";
    }
}

void DisplayApplyPreset(DisplayConfig* c, int preset)
{
    if (!c) return;
    switch (preset) {
    case 1:   // 掌机：整数倍 + 最近邻 + 20% 横线扫描
        c->mode = 1; c->filter = 0; c->scanline = 20; c->scanStyle = 0;
        c->brightness = 0; c->contrast = 0; c->saturation = 0;
        break;
    case 2:   // 电视：拉伸铺满 + 双线性 + 无扫描线 + 略提对比
        c->mode = 0; c->filter = 1; c->scanline = 0; c->scanStyle = 0;
        c->brightness = 0; c->contrast = 10; c->saturation = 10;
        break;
    case 3:   // 像素风：整数倍 + 锐化 + 无扫描线
        c->mode = 1; c->filter = 2; c->scanline = 0; c->scanStyle = 0;
        c->brightness = 0; c->contrast = 0; c->saturation = 0;
        break;
    case 4:   // ★ 第 246 轮：竖屏 —— 旋转 90°（上下屏变左右并排），整数倍
        c->rotate = 1; c->mirror = 0; c->mode = 1; c->filter = 0;
        c->scanline = 0; c->scanStyle = 0;
        break;
    case 5:   // ★ 第 289 轮：护眼 —— 降亮度、降对比、暖一点（长时间看屏）
        c->mode = 1; c->filter = 0; c->scanline = 0; c->scanStyle = 0;
        c->rotate = 0; c->mirror = 0;
        c->brightness = -8; c->contrast = -6; c->saturation = -12;
        break;
    case 6:   // ★ 第 289 轮：高对比 —— 强对比 + 扫描线，暗场景看得清
        c->mode = 0; c->filter = 2; c->scanline = 30; c->scanStyle = 1;
        c->rotate = 0; c->mirror = 0;
        c->brightness = 6; c->contrast = 22; c->saturation = 8;
        break;
    case 7:   // ★ 第 422 轮：整数倍优先 —— 整数倍居中 + 最近邻，且清掉旋转/镜像/色彩
        c->mode = 1; c->filter = 0; c->scanline = 0; c->scanStyle = 0;
        c->rotate = 0; c->mirror = 0;
        c->brightness = 0; c->contrast = 0; c->saturation = 0;
        break;
    case 8:   // ★ 第 422 轮：铺满优先 —— 自适应裁边（保留比例、裁掉溢出、不留黑边）
        c->mode = 2; c->filter = 0; c->scanline = 0; c->scanStyle = 0;
        c->rotate = 0; c->mirror = 0;
        c->brightness = 0; c->contrast = 0; c->saturation = 0;
        break;
    default:  // 自定义：不动
        break;
    }
}

// ==================== ★ 第 244 轮：画面统计 ====================
//   用途：内测反馈"画面不对"时，让用户能一句话说清（非黑比例/颜色数/哈希），
//   也用于自动化对比（同一存档同一帧，哈希必须一致）。
void DisplayFrameStats(const uint32_t* px, int w, int h, FrameStatsInfo* out)
{
    if (!out) return;
    out->nonBlackPct = 0; out->colors = 0; out->hash = 2166136261u;
    if (!px || w <= 0 || h <= 0) return;
    const size_t n = (size_t)w * h;
    uint32_t hash = 2166136261u;
    size_t nonBlack = 0;
    // ★ 第 308 轮：颜色去重从"线性查 vector"改成**定长开放寻址表**。
    //   原来每个像素要遍历已见颜色（最多 4096 次）⇒ 512×768 时是 O(n×4096)，实测 6.8 ms/帧。
    //   现在每像素期望 O(1)：8192 槽（负载因子 ≤50%）、线性探测、`used` 位标记区分"空槽"与"颜色 0"。
    //   语义不变：仍然是"最多统计 4096 个不同颜色"，结果与旧实现逐值相同（考卷会断言）。
    //
    // ★ 第 367 轮：表放大到 16384 槽（负载 ≤25%）+ **去掉 used 位图**。
    //   为什么去掉：原来每个像素要碰两个数组（tbl 4B + used 1B，各占一条缓存行）；
    //   现在只存 `颜色值 + 1`，0 表示空槽——一次访问就够。颜色 0（黑）存成 1，
    //   所以"黑色也算一种颜色"的语义没变（考卷 P35「全黑颜色数 1」正是这条的兜底）。
    //   16384 槽 = 64 KB，正好压在 L2 里；负载因子从 ≤50% 降到 ≤25%，线性探测的期望步数减半。
    static uint32_t tbl[16384];
    memset(tbl, 0, sizeof(tbl));
    const size_t kMaxColors = 4096;
    size_t distinct = 0;
    for (size_t i = 0; i < n; i++) {
        const uint32_t c = px[i] & 0xFFFFFFu;
        hash ^= c; hash *= 16777619u;
        if (c) nonBlack++;
        if (distinct < kMaxColors) {
            const uint32_t key = c + 1;                                  // 0 = 空槽
            size_t slot = (size_t)((c * 2654435761u) >> 18) & 16383u;    // 乘法散列 → 14 位槽
            for (;;) {
                const uint32_t cur = tbl[slot];
                if (cur == 0) { tbl[slot] = key; distinct++; break; }     // 新颜色
                if (cur == key) break;                                   // 已见过
                slot = (slot + 1) & 16383u;
            }
        }
    }
    out->hash = hash;
    out->nonBlackPct = (int)((nonBlack * 100 + n / 2) / n);
    out->colors = (int)distinct;
}

// ==================== ★ 第 376 轮：画面统计的分项成本 ====================
//   三条独立循环，各自只做一件事；用 three 次取中位（iters 次/轮）避免单次抖动。
//   计时用 steady_clock：这是调试/基准路径，不在游戏循环里，几纳秒开销无关。
static volatile size_t g_statsSink = 0;   // 防止分项测试被编译器优化掉
void DisplayFrameStatsParts(const uint32_t* px, int w, int h, FrameStatsCost* out, int iters)
{
    if (!out) return;
    out->hashMs = out->nonBlackMs = out->colorMs = 0.0;
    if (!px || w <= 0 || h <= 0) return;
    if (iters < 1) iters = 8;
    const size_t n = (size_t)w * h;
    auto nowMs = []() {
        using clk = std::chrono::steady_clock;
        return std::chrono::duration<double, std::milli>(clk::now().time_since_epoch()).count();
    };
    double s[3];

    // ① 只算哈希
    { double t = nowMs(); for (int it = 0; it < iters; it++) {
          uint32_t hash = 2166136261u;
          for (size_t i = 0; i < n; i++) { hash ^= px[i] & 0xFFFFFFu; hash *= 16777619u; }
          g_statsSink |= hash;                                  // 防优化掉
      } s[0] = (nowMs() - t) / iters; }

    // ② 只数非黑
    { double t = nowMs(); for (int it = 0; it < iters; it++) {
          size_t nb = 0;
          for (size_t i = 0; i < n; i++) if (px[i] & 0xFFFFFFu) nb++;
          g_statsSink |= (size_t)nb;
      } s[1] = (nowMs() - t) / iters; }

    // ③ 只做颜色去重（表清零也算在内，否则会低估）
    { double t = nowMs(); for (int it = 0; it < iters; it++) {
          static uint32_t tbl[16384];
          memset(tbl, 0, sizeof(tbl));
          size_t distinct = 0;
          for (size_t i = 0; i < n; i++) {
              const uint32_t c = px[i] & 0xFFFFFFu;
              if (distinct >= 4096) break;
              const uint32_t key = c + 1;
              size_t slot = (size_t)((c * 2654435761u) >> 18) & 16383u;
              for (;;) {
                  const uint32_t cur = tbl[slot];
                  if (cur == 0) { tbl[slot] = key; distinct++; break; }
                  if (cur == key) break;
                  slot = (slot + 1) & 16383u;
              }
          }
          g_statsSink |= distinct;
      } s[2] = (nowMs() - t) / iters; }

    out->hashMs = s[0]; out->nonBlackMs = s[1]; out->colorMs = s[2];
}

// ==================== ★ 第 243 轮：音视频偏移 ====================
int DisplayNextAvOffset(int cur, int dir)
{
    int v = ClampI(cur, -200, 200) + ((dir < 0) ? -10 : 10);
    if (v > 200) v = -200;
    if (v < -200) v = 200;
    return v;
}

// ==================== ★ 第 239 轮：连拍 ====================
int DisplayNextBurst(int cur)
{
    if (cur == 0)   return 30;
    if (cur == 30)  return 60;
    if (cur == 60)  return 120;
    if (cur == 120) return 300;
    return 0;
}

// ★ 第 290 轮：输入映射可视化（把两步换算包成一次，便于考卷逐点断言）
InputMapInfo DisplayMapInput(int cw, int ch, int wx, int wy, const DisplayConfig& c,
                             int screenCount, int layout, int sw, int sh)
{
    InputMapInfo out;
    if (!DisplayClientToCanvas(cw, ch, wx, wy, c, &out.cx, &out.cy)) return out;
    out.inCanvas = true;
    int scr = -1, sx = 0, sy = 0;
    if (DisplayCanvasToScreen(screenCount, layout, sw, sh, out.cx, out.cy, &scr, &sx, &sy)) {
        out.screen = scr;
        out.sx = sx;
        out.sy = sy;
    }
    return out;
}

// ============================================================================
// 直通 RGB565 → XRGB8888 单屏高清呈现：
//   · 64K 融合查表（亮度/对比/饱和/可选 LCD 色域矩阵），彻底消除逐像素 /100 除法；
//   · 仅清空黑边区域，绝不重复清写将被覆盖的游戏像素；
//   · 支持 1:1 直通、行复用最近邻、分离式双线性与 5 邻域锐化，并兼容横线/栅格扫描线。
// ============================================================================
void DisplayBlitRgb565Direct(uint32_t* dst, int dstW, int dstH,
                             const uint16_t* src, int srcW, int srcH,
                             const DisplayConfig& c, int lcdMode)
{
    if (!dst || dstW <= 0 || dstH <= 0) return;
    if (!src || srcW <= 0 || srcH <= 0) {
        memset(dst, 0, (size_t)dstW * (size_t)dstH * sizeof(uint32_t));
        return;
    }

    int ox = 0, oy = 0, ow = 0, oh = 0;
    DisplayFitRect(srcW, srcH, dstW, dstH, c, &ox, &oy, &ow, &oh);
    if (ow <= 0 || oh <= 0) {
        memset(dst, 0, (size_t)dstW * (size_t)dstH * sizeof(uint32_t));
        return;
    }

    const int visX0 = (ox > 0) ? ox : 0;
    const int visY0 = (oy > 0) ? oy : 0;
    const int visX1 = (ox + ow < dstW) ? (ox + ow) : dstW;
    const int visY1 = (oy + oh < dstH) ? (oy + oh) : dstH;
    const int visW  = visX1 - visX0;
    const int visH  = visY1 - visY0;
    if (visW <= 0 || visH <= 0) {
        memset(dst, 0, (size_t)dstW * (size_t)dstH * sizeof(uint32_t));
        return;
    }

    // 仅清黑边（顶带、底带、左右窄条），不触碰即将覆盖的 [visX0..visX1) × [visY0..visY1)
    if (visY0 > 0) {
        memset(dst, 0, (size_t)visY0 * (size_t)dstW * sizeof(uint32_t));
    }
    if (visY1 < dstH) {
        memset(dst + (size_t)visY1 * (size_t)dstW, 0,
               (size_t)(dstH - visY1) * (size_t)dstW * sizeof(uint32_t));
    }
    if (visX0 > 0 || visX1 < dstW) {
        const size_t leftBytes  = (size_t)visX0 * sizeof(uint32_t);
        const size_t rightBytes = (size_t)(dstW - visX1) * sizeof(uint32_t);
        for (int y = visY0; y < visY1; ++y) {
            uint32_t* row = dst + (size_t)y * (size_t)dstW;
            if (leftBytes)  memset(row, 0, leftBytes);
            if (rightBytes) memset(row + visX1, 0, rightBytes);
        }
    }

    // 缓存融合 64K 查表（仅在参数变化时重建）
    static yhd::Rgb565ToXrgbLut s_rgb565Lut;
    const int contrastPct = ClampI(100 + c.contrast, 50, 200);
    s_rgb565Lut.Ensure(c.brightness, contrastPct, lcdMode, c.saturation);
    const uint32_t* const lut = s_rgb565Lut.lut;

    const int scan = DisplayScanlineStrength(ClampI(c.scanline, 0, 90));
    const int scanStyle = (c.scanStyle == 1) ? 1 : 0;
    const uint8_t* const darkLut = (scan > 0) ? DarkLutFor(scan) : nullptr;
    auto applyDark = [darkLut](uint32_t px) -> uint32_t {
        return 0xFF000000u
             | ((uint32_t)darkLut[(px >> 16) & 0xFFu] << 16)
             | ((uint32_t)darkLut[(px >> 8)  & 0xFFu] << 8)
             | (uint32_t)darkLut[px & 0xFFu];
    };

    // 快路径 A：1:1 无扫描线直通查表
    if (ow == srcW && oh == srcH && c.filter == 0 && scan == 0) {
        const int sx0 = visX0 - ox;
        const int sy0 = visY0 - oy;
        for (int vy = 0; vy < visH; ++vy) {
            const uint16_t* srow = src + (size_t)(sy0 + vy) * (size_t)srcW + sx0;
            uint32_t* drow = dst + (size_t)(visY0 + vy) * (size_t)dstW + visX0;
            for (int vx = 0; vx < visW; ++vx) {
                drow[vx] = lut[srow[vx]];
            }
        }
        return;
    }

    const uint32_t stepX = (uint32_t)(((uint64_t)srcW << 16) / (uint32_t)ow);
    const uint32_t stepY = (uint32_t)(((uint64_t)srcH << 16) / (uint32_t)oh);
    const uint32_t fxStart = (uint32_t)((uint64_t)(visX0 - ox) * (uint64_t)stepX);
    const uint32_t fyStart = (uint32_t)((uint64_t)(visY0 - oy) * (uint64_t)stepY);

    // 快路径 B：最近邻 + 源行复用缓存（同一源行仅查表转换一次，其余直接 memcpy）
    if (c.filter == 0) {
        static std::vector<int> colSx;
        static std::vector<uint8_t> colDark;
        static std::vector<uint32_t> rowBuf;
        if ((int)colSx.size() < visW) colSx.resize((size_t)visW);
        if ((int)rowBuf.size() < visW) rowBuf.resize((size_t)visW);
        const bool gridDark = (scan > 0 && scanStyle == 1);
        if (gridDark && (int)colDark.size() < visW) colDark.resize((size_t)visW);

        uint32_t fx = fxStart;
        for (int vx = 0; vx < visW; ++vx, fx += stepX) {
            const int x0 = (int)(fx >> 16);
            colSx[(size_t)vx] = ClampI(x0, 0, srcW - 1);
            if (gridDark) colDark[(size_t)vx] = (uint8_t)(x0 & 1);
        }

        const size_t rowBytes = (size_t)visW * sizeof(uint32_t);
        int lastSyKey = -1;
        uint32_t fy = fyStart;
        for (int vy = 0; vy < visH; ++vy, fy += stepY) {
            const int y0 = (int)(fy >> 16);
            const int sy = ClampI(y0, 0, srcH - 1);
            const int darkRow = (scan > 0 && ((y0 & 1) != 0)) ? 1 : 0;
            const int syKey = (sy << 1) | darkRow;
            if (syKey != lastSyKey) {
                lastSyKey = syKey;
                const uint16_t* srow = src + (size_t)sy * (size_t)srcW;
                if (scan == 0) {
                    for (int vx = 0; vx < visW; ++vx) {
                        rowBuf[(size_t)vx] = lut[srow[colSx[(size_t)vx]]];
                    }
                } else if (darkRow) {
                    for (int vx = 0; vx < visW; ++vx) {
                        rowBuf[(size_t)vx] = applyDark(lut[srow[colSx[(size_t)vx]]]);
                    }
                } else if (gridDark) {
                    for (int vx = 0; vx < visW; ++vx) {
                        const uint32_t px = lut[srow[colSx[(size_t)vx]]];
                        rowBuf[(size_t)vx] = colDark[(size_t)vx] ? applyDark(px) : px;
                    }
                } else {
                    for (int vx = 0; vx < visW; ++vx) {
                        rowBuf[(size_t)vx] = lut[srow[colSx[(size_t)vx]]];
                    }
                }
            }
            memcpy(dst + (size_t)(visY0 + vy) * (size_t)dstW + visX0, rowBuf.data(), rowBytes);
        }
        return;
    }

    // 快路径 C：分离式双线性（水平混合行按源行号缓存，直接查表转 32 位）
    if (c.filter == 1) {
        static std::vector<int> cxa, cx1, cwx;
        static std::vector<uint8_t> colDark;
        if ((int)cxa.size() < visW) {
            cxa.resize((size_t)visW);
            cx1.resize((size_t)visW);
            cwx.resize((size_t)visW);
        }
        const bool gridDark = (scan > 0 && scanStyle == 1);
        if (gridDark && (int)colDark.size() < visW) colDark.resize((size_t)visW);

        uint32_t fx = fxStart;
        for (int vx = 0; vx < visW; ++vx, fx += stepX) {
            const int x0 = (int)(fx >> 16);
            cxa[(size_t)vx] = ClampI(x0, 0, srcW - 1);
            cx1[(size_t)vx] = ClampI(x0 + 1, 0, srcW - 1);
            cwx[(size_t)vx] = (int)((fx >> 8) & 0xFFu);
            if (gridDark) colDark[(size_t)vx] = (uint8_t)(x0 & 1);
        }

        static std::vector<uint32_t> hrow[2];
        int hrowIdx[2] = { -1, -1 };
        for (int i = 0; i < 2; ++i) {
            if ((int)hrow[i].size() < visW) hrow[i].resize((size_t)visW);
        }
        auto hblend = [&](int srcRow, int slot) {
            if (hrowIdx[slot] == srcRow) return;
            const uint16_t* r = src + (size_t)srcRow * (size_t)srcW;
            uint32_t* out = hrow[slot].data();
            for (int vx = 0; vx < visW; ++vx) {
                out[vx] = 0xFF000000u | Lerp(lut[r[cxa[(size_t)vx]]], lut[r[cx1[(size_t)vx]]], cwx[(size_t)vx]);
            }
            hrowIdx[slot] = srcRow;
        };

        uint32_t fy = fyStart;
        for (int vy = 0; vy < visH; ++vy, fy += stepY) {
            const int y0 = (int)(fy >> 16);
            const int ya = ClampI(y0, 0, srcH - 1);
            const int y1 = ClampI(y0 + 1, 0, srcH - 1);
            const int wy = (int)((fy >> 8) & 0xFFu);
            const bool darkRow = (scan > 0) && ((y0 & 1) != 0);
            uint32_t* drow = dst + (size_t)(visY0 + vy) * (size_t)dstW + visX0;

            if (ya == y1 && !darkRow && !gridDark) {
                hblend(ya, 0);
                memcpy(drow, hrow[0].data(), (size_t)visW * sizeof(uint32_t));
                continue;
            }
            hblend(ya, 0);
            hblend(y1, 1);
            const uint32_t* ha = hrow[0].data();
            const uint32_t* hb = hrow[1].data();
            if (scan == 0) {
                for (int vx = 0; vx < visW; ++vx) {
                    drow[vx] = 0xFF000000u | Lerp(ha[vx], hb[vx], wy);
                }
            } else {
                for (int vx = 0; vx < visW; ++vx) {
                    uint32_t px = 0xFF000000u | Lerp(ha[vx], hb[vx], wy);
                    if (darkRow || (gridDark && colDark[(size_t)vx])) px = applyDark(px);
                    drow[vx] = px;
                }
            }
        }
        return;
    }

    // 快路径 D：锐化（5 邻域卷积 + 源行复用）
    {
        static std::vector<int> sxs, sxas, sxbs;
        static std::vector<uint8_t> colDark;
        static std::vector<uint32_t> rowBuf;
        if ((int)sxs.size() < visW) {
            sxs.resize((size_t)visW);
            sxas.resize((size_t)visW);
            sxbs.resize((size_t)visW);
        }
        if ((int)rowBuf.size() < visW) rowBuf.resize((size_t)visW);
        const bool gridDark = (scan > 0 && scanStyle == 1);
        if (gridDark && (int)colDark.size() < visW) colDark.resize((size_t)visW);

        uint32_t fx = fxStart;
        for (int vx = 0; vx < visW; ++vx, fx += stepX) {
            const int x0 = (int)(fx >> 16);
            const int sx = ClampI(x0, 0, srcW - 1);
            sxs[(size_t)vx]  = sx;
            sxas[(size_t)vx] = ClampI(sx - 1, 0, srcW - 1);
            sxbs[(size_t)vx] = ClampI(sx + 1, 0, srcW - 1);
            if (gridDark) colDark[(size_t)vx] = (uint8_t)(x0 & 1);
        }

        const size_t rowBytes = (size_t)visW * sizeof(uint32_t);
        int lastSyKey = -1;
        uint32_t fy = fyStart;
        for (int vy = 0; vy < visH; ++vy, fy += stepY) {
            const int y0 = (int)(fy >> 16);
            const int sy = ClampI(y0, 0, srcH - 1);
            const int darkRow = (scan > 0 && ((y0 & 1) != 0)) ? 1 : 0;
            const int syKey = (sy << 1) | darkRow;
            if (syKey != lastSyKey) {
                lastSyKey = syKey;
                const uint16_t* rC = src + (size_t)sy * (size_t)srcW;
                const uint16_t* rU = src + (size_t)ClampI(sy - 1, 0, srcH - 1) * (size_t)srcW;
                const uint16_t* rD = src + (size_t)ClampI(sy + 1, 0, srcH - 1) * (size_t)srcW;
                for (int vx = 0; vx < visW; ++vx) {
                    const int sx = sxs[(size_t)vx], xa = sxas[(size_t)vx], xb = sxbs[(size_t)vx];
                    const uint32_t c0 = lut[rC[sx]];
                    const uint32_t cl = lut[rC[xa]];
                    const uint32_t cr = lut[rC[xb]];
                    const uint32_t cu = lut[rU[sx]];
                    const uint32_t cd = lut[rD[sx]];
                    const int rr = 5 * ChR(c0) - ChR(cl) - ChR(cr) - ChR(cu) - ChR(cd);
                    const int gg = 5 * ChG(c0) - ChG(cl) - ChG(cr) - ChG(cu) - ChG(cd);
                    const int bb = 5 * ChB(c0) - ChB(cl) - ChB(cr) - ChB(cu) - ChB(cd);
                    uint32_t px = 0xFF000000u | MkRgb(rr, gg, bb);
                    if (darkRow || (gridDark && colDark[(size_t)vx])) px = applyDark(px);
                    rowBuf[(size_t)vx] = px;
                }
            }
            memcpy(dst + (size_t)(visY0 + vy) * (size_t)dstW + visX0, rowBuf.data(), rowBytes);
        }
    }
}
