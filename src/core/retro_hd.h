// ============================================================================
// retro_hd.h -- Cross-platform header-only Retro HD pixel-art upscaler &
//               fused 64K RGB565 -> XRGB8888 color/LCD lookup table.
//
// Platform-independent (C++20 standard headers only; zero Win32 / SDL deps).
// Safe under -Wall -Wextra on GCC / Clang / MSVC and immune to <windows.h>
// min/max macros.
// ============================================================================
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace yhd {

namespace detail {

inline int ClampI(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

inline int AbsI(int v)
{
    return v < 0 ? -v : v;
}

// Bit-parallel RGB565 50/50 average (zero channel unpack, zero cross-channel carry).
inline uint16_t Blend50(uint16_t a, uint16_t b)
{
    return (uint16_t)((a & b) + (((a ^ b) & 0xF7DEu) >> 1));
}

// 75% a + 25% b
inline uint16_t Blend25(uint16_t a, uint16_t b)
{
    return Blend50(a, Blend50(a, b));
}

// 25% a + 75% b
inline uint16_t Blend75(uint16_t a, uint16_t b)
{
    return Blend50(b, Blend50(a, b));
}

// Weighted perceptual RGB565 distance (green-weighted, fast integer arithmetic).
inline bool Similar565(uint16_t a, uint16_t b)
{
    if (a == b) return true;
    const int dr = AbsI((int)((a >> 11) & 0x1Fu) - (int)((b >> 11) & 0x1Fu));
    const int dg = AbsI((int)((a >> 5)  & 0x3Fu) - (int)((b >> 5)  & 0x3Fu));
    const int db = AbsI((int)(a & 0x1Fu)         - (int)(b & 0x1Fu));
    return (dr * 6 + dg * 4 + db * 4) <= 28;
}

struct CornerSet {
    uint16_t tl;
    uint16_t tr;
    uint16_t bl;
    uint16_t br;
};

// Scale2x/EPX-inspired edge-adaptive corner classifier with 1px font protection:
//   A B C
//   D E F
//   G H I
// Returns true if at least one corner differs from center E.
inline bool ClassifyCorners(uint16_t A, uint16_t B, uint16_t C,
                            uint16_t D, uint16_t E, uint16_t F,
                            uint16_t G, uint16_t H, uint16_t I,
                            CornerSet& out)
{
    // Fast rejection: flat tiles, 1px horizontal/vertical strokes, checkerboards.
    if (B == H || D == F) return false;
    if (Similar565(B, H) || Similar565(D, F)) return false;

    out.tl = E;
    out.tr = E;
    out.bl = E;
    out.br = E;
    bool changed = false;

    // Top-left corner (D & B match and contrast with E)
    if (Similar565(D, B) && !Similar565(E, D)) {
        const bool fontOuter = Similar565(E, F) && Similar565(E, H) && !Similar565(E, I);
        const bool boxInner  = Similar565(A, D) && Similar565(C, B) && Similar565(G, D);
        if (!fontOuter && !boxInner) {
            out.tl = (D == B) ? D : Blend50(D, B);
            changed = true;
        }
    }
    // Top-right corner (B & F match and contrast with E)
    if (Similar565(B, F) && !Similar565(E, F)) {
        const bool fontOuter = Similar565(E, D) && Similar565(E, H) && !Similar565(E, G);
        const bool boxInner  = Similar565(C, F) && Similar565(A, B) && Similar565(I, F);
        if (!fontOuter && !boxInner) {
            out.tr = (B == F) ? F : Blend50(B, F);
            changed = true;
        }
    }
    // Bottom-left corner (D & H match and contrast with E)
    if (Similar565(D, H) && !Similar565(E, D)) {
        const bool fontOuter = Similar565(E, F) && Similar565(E, B) && !Similar565(E, C);
        const bool boxInner  = Similar565(G, D) && Similar565(A, D) && Similar565(I, H);
        if (!fontOuter && !boxInner) {
            out.bl = (D == H) ? D : Blend50(D, H);
            changed = true;
        }
    }
    // Bottom-right corner (H & F match and contrast with E)
    if (Similar565(H, F) && !Similar565(E, F)) {
        const bool fontOuter = Similar565(E, D) && Similar565(E, B) && !Similar565(E, A);
        const bool boxInner  = Similar565(I, F) && Similar565(C, F) && Similar565(G, H);
        if (!fontOuter && !boxInner) {
            out.br = (H == F) ? F : Blend50(H, F);
            changed = true;
        }
    }
    return changed;
}

template <int S>
inline void WriteFlatBlock(uint16_t* dst, int dstStride, uint16_t E)
{
    for (int ry = 0; ry < S; ++ry) {
        uint16_t* row = dst + (size_t)ry * (size_t)dstStride;
        for (int rx = 0; rx < S; ++rx) {
            row[rx] = E;
        }
    }
}

template <int S>
inline void WriteEdgeBlock(uint16_t* dst, int dstStride, uint16_t E, const CornerSet& cs)
{
    if constexpr (S == 2) {
        uint16_t* r0 = dst;
        uint16_t* r1 = dst + dstStride;
        r0[0] = cs.tl;
        r0[1] = cs.tr;
        r1[0] = cs.bl;
        r1[1] = cs.br;
    } else if constexpr (S == 3) {
        WriteFlatBlock<3>(dst, dstStride, E);
        uint16_t* r0 = dst;
        uint16_t* r1 = dst + dstStride;
        uint16_t* r2 = dst + (size_t)dstStride * 2u;
        if (cs.tl != E) {
            const uint16_t m = Blend25(E, cs.tl);
            r0[0] = cs.tl; r0[1] = m; r1[0] = m;
        }
        if (cs.tr != E) {
            const uint16_t m = Blend25(E, cs.tr);
            r0[2] = cs.tr; r0[1] = m; r1[2] = m;
        }
        if (cs.bl != E) {
            const uint16_t m = Blend25(E, cs.bl);
            r2[0] = cs.bl; r2[1] = m; r1[0] = m;
        }
        if (cs.br != E) {
            const uint16_t m = Blend25(E, cs.br);
            r2[2] = cs.br; r2[1] = m; r1[2] = m;
        }
    } else if constexpr (S == 4) {
        WriteFlatBlock<4>(dst, dstStride, E);
        uint16_t* r0 = dst;
        uint16_t* r1 = dst + dstStride;
        uint16_t* r2 = dst + (size_t)dstStride * 2u;
        uint16_t* r3 = dst + (size_t)dstStride * 3u;
        if (cs.tl != E) {
            const uint16_t m = Blend50(E, cs.tl);
            r0[0] = cs.tl; r0[1] = m; r1[0] = m;
        }
        if (cs.tr != E) {
            const uint16_t m = Blend50(E, cs.tr);
            r0[3] = cs.tr; r0[2] = m; r1[3] = m;
        }
        if (cs.bl != E) {
            const uint16_t m = Blend50(E, cs.bl);
            r3[0] = cs.bl; r3[1] = m; r2[0] = m;
        }
        if (cs.br != E) {
            const uint16_t m = Blend50(E, cs.br);
            r3[3] = cs.br; r3[2] = m; r2[3] = m;
        }
    } else if constexpr (S == 5) {
        WriteFlatBlock<5>(dst, dstStride, E);
        uint16_t* r0 = dst;
        uint16_t* r1 = dst + dstStride;
        uint16_t* r2 = dst + (size_t)dstStride * 2u;
        uint16_t* r3 = dst + (size_t)dstStride * 3u;
        uint16_t* r4 = dst + (size_t)dstStride * 4u;
        if (cs.tl != E) {
            const uint16_t m75 = Blend75(E, cs.tl);
            const uint16_t m25 = Blend25(E, cs.tl);
            r0[0] = cs.tl;
            r0[1] = m75; r1[0] = m75;
            r0[2] = m25; r1[1] = m25; r2[0] = m25;
        }
        if (cs.tr != E) {
            const uint16_t m75 = Blend75(E, cs.tr);
            const uint16_t m25 = Blend25(E, cs.tr);
            r0[4] = cs.tr;
            r0[3] = m75; r1[4] = m75;
            r0[2] = m25; r1[3] = m25; r2[4] = m25;
        }
        if (cs.bl != E) {
            const uint16_t m75 = Blend75(E, cs.bl);
            const uint16_t m25 = Blend25(E, cs.bl);
            r4[0] = cs.bl;
            r4[1] = m75; r3[0] = m75;
            r4[2] = m25; r3[1] = m25; r2[0] = m25;
        }
        if (cs.br != E) {
            const uint16_t m75 = Blend75(E, cs.br);
            const uint16_t m25 = Blend25(E, cs.br);
            r4[4] = cs.br;
            r4[3] = m75; r3[4] = m75;
            r4[2] = m25; r3[3] = m25; r2[4] = m25;
        }
    } else if constexpr (S == 6) {
        WriteFlatBlock<6>(dst, dstStride, E);
        uint16_t* r0 = dst;
        uint16_t* r1 = dst + dstStride;
        uint16_t* r2 = dst + (size_t)dstStride * 2u;
        uint16_t* r3 = dst + (size_t)dstStride * 3u;
        uint16_t* r4 = dst + (size_t)dstStride * 4u;
        uint16_t* r5 = dst + (size_t)dstStride * 5u;
        if (cs.tl != E) {
            const uint16_t m = Blend50(E, cs.tl);
            r0[0] = cs.tl; r0[1] = cs.tl; r1[0] = cs.tl;
            r0[2] = m;     r1[1] = m;     r2[0] = m;
        }
        if (cs.tr != E) {
            const uint16_t m = Blend50(E, cs.tr);
            r0[5] = cs.tr; r0[4] = cs.tr; r1[5] = cs.tr;
            r0[3] = m;     r1[4] = m;     r2[5] = m;
        }
        if (cs.bl != E) {
            const uint16_t m = Blend50(E, cs.bl);
            r5[0] = cs.bl; r5[1] = cs.bl; r4[0] = cs.bl;
            r5[2] = m;     r4[1] = m;     r3[0] = m;
        }
        if (cs.br != E) {
            const uint16_t m = Blend50(E, cs.br);
            r5[5] = cs.br; r5[4] = cs.br; r4[5] = cs.br;
            r5[3] = m;     r4[4] = m;     r3[5] = m;
        }
    }
}

template <int S>
inline void EmitBorderPixel(const uint16_t* src, int w, int h, int x, int y,
                            uint16_t* dst, int dstStride)
{
    const int ym = (y > 0) ? (y - 1) : 0;
    const int yp = (y + 1 < h) ? (y + 1) : (h - 1);
    const int xm = (x > 0) ? (x - 1) : 0;
    const int xp = (x + 1 < w) ? (x + 1) : (w - 1);
    const uint16_t* rU = src + (size_t)ym * (size_t)w;
    const uint16_t* rC = src + (size_t)y  * (size_t)w;
    const uint16_t* rD = src + (size_t)yp * (size_t)w;
    const uint16_t E = rC[x];
    CornerSet cs{};
    if (ClassifyCorners(rU[xm], rU[x], rU[xp],
                        rC[xm], E,     rC[xp],
                        rD[xm], rD[x], rD[xp], cs)) {
        WriteEdgeBlock<S>(dst, dstStride, E, cs);
    } else {
        WriteFlatBlock<S>(dst, dstStride, E);
    }
}

template <int S>
inline void Upscale565Fixed(const uint16_t* src, int w, int h, uint16_t* dst)
{
    const int dstStride = w * S;

    // Top border row (y == 0)
    {
        uint16_t* dRow = dst;
        for (int x = 0; x < w; ++x) {
            EmitBorderPixel<S>(src, w, h, x, 0, dRow + (size_t)x * (size_t)S, dstStride);
        }
    }

    // Fast interior rows (1 <= y < h - 1): zero bounds clamping on interior pixels
    for (int y = 1; y < h - 1; ++y) {
        const uint16_t* rU = src + (size_t)(y - 1) * (size_t)w;
        const uint16_t* rC = src + (size_t)y       * (size_t)w;
        const uint16_t* rD = src + (size_t)(y + 1) * (size_t)w;
        uint16_t* dRow = dst + (size_t)y * (size_t)S * (size_t)dstStride;

        EmitBorderPixel<S>(src, w, h, 0, y, dRow, dstStride);

        for (int x = 1; x < w - 1; ++x) {
            const uint16_t E = rC[x];
            const uint16_t B = rU[x];
            const uint16_t H = rD[x];
            const uint16_t D = rC[x - 1];
            const uint16_t F = rC[x + 1];
            uint16_t* block = dRow + (size_t)x * (size_t)S;
            CornerSet cs{};
            if (B != H && D != F &&
                ClassifyCorners(rU[x - 1], B, rU[x + 1],
                                D,         E, F,
                                rD[x - 1], H, rD[x + 1], cs)) {
                WriteEdgeBlock<S>(block, dstStride, E, cs);
            } else {
                WriteFlatBlock<S>(block, dstStride, E);
            }
        }

        if (w > 1) {
            EmitBorderPixel<S>(src, w, h, w - 1, y,
                               dRow + (size_t)(w - 1) * (size_t)S, dstStride);
        }
    }

    // Bottom border row (y == h - 1)
    if (h > 1) {
        const int y = h - 1;
        uint16_t* dRow = dst + (size_t)y * (size_t)S * (size_t)dstStride;
        for (int x = 0; x < w; ++x) {
            EmitBorderPixel<S>(src, w, h, x, y, dRow + (size_t)x * (size_t)S, dstStride);
        }
    }
}

inline void Upscale565Generic(const uint16_t* src, int w, int h, int scale, uint16_t* dst)
{
    const int dstStride = w * scale;
    const int r = scale / 2;
    for (int y = 0; y < h; ++y) {
        const int ym = (y > 0) ? (y - 1) : 0;
        const int yp = (y + 1 < h) ? (y + 1) : (h - 1);
        const uint16_t* rU = src + (size_t)ym * (size_t)w;
        const uint16_t* rC = src + (size_t)y  * (size_t)w;
        const uint16_t* rD = src + (size_t)yp * (size_t)w;
        uint16_t* dRow = dst + (size_t)y * (size_t)scale * (size_t)dstStride;
        for (int x = 0; x < w; ++x) {
            const int xm = (x > 0) ? (x - 1) : 0;
            const int xp = (x + 1 < w) ? (x + 1) : (w - 1);
            const uint16_t E = rC[x];
            uint16_t* block = dRow + (size_t)x * (size_t)scale;
            for (int ry = 0; ry < scale; ++ry) {
                uint16_t* row = block + (size_t)ry * (size_t)dstStride;
                for (int rx = 0; rx < scale; ++rx) row[rx] = E;
            }
            CornerSet cs{};
            if (ClassifyCorners(rU[xm], rU[x], rU[xp],
                                rC[xm], E,     rC[xp],
                                rD[xm], rD[x], rD[xp], cs)) {
                auto stamp = [&](uint16_t corner, int flipX, int flipY) {
                    if (corner == E) return;
                    const uint16_t mid = Blend50(E, corner);
                    for (int dy = 0; dy < r; ++dy) {
                        const int ry = flipY ? (scale - 1 - dy) : dy;
                        uint16_t* row = block + (size_t)ry * (size_t)dstStride;
                        for (int dx = 0; dx + dy < r; ++dx) {
                            const int rx = flipX ? (scale - 1 - dx) : dx;
                            row[rx] = (dx + dy + 1 < r) ? corner : mid;
                        }
                    }
                };
                stamp(cs.tl, 0, 0);
                stamp(cs.tr, 1, 0);
                stamp(cs.bl, 0, 1);
                stamp(cs.br, 1, 1);
            }
        }
    }
}

}  // namespace detail

// Cross-platform edge-adaptive 2x..6x RGB565 pixel-art upscaler.
// Keeps 1px crisp fonts and thin straight lines sharp while smoothly beveling
// diagonal sprite/tile contours. scale <= 1 performs a fast memcpy fallback.
inline void Upscale565(const uint16_t* src, int w, int h, int scale, uint16_t* dst)
{
    if (!src || !dst || w <= 0 || h <= 0) return;
    if (scale <= 1) {
        std::memcpy(dst, src, (size_t)w * (size_t)h * sizeof(uint16_t));
        return;
    }
    switch (scale) {
    case 2: detail::Upscale565Fixed<2>(src, w, h, dst); break;
    case 3: detail::Upscale565Fixed<3>(src, w, h, dst); break;
    case 4: detail::Upscale565Fixed<4>(src, w, h, dst); break;
    case 5: detail::Upscale565Fixed<5>(src, w, h, dst); break;
    case 6: detail::Upscale565Fixed<6>(src, w, h, dst); break;
    default: detail::Upscale565Generic(src, w, h, scale, dst); break;
    }
}

// Fused 64K RGB565 -> XRGB8888 lookup table baking brightness (-100..100),
// contrast (50..200), optional saturation (-100..100), and hardware LCD color
// correction (0=raw, 1=AGB-001 GBA LCD, 2=CGB-001 GBC LCD).
// Eliminates all per-pixel /100 divisions and floating-point gamma math in hot blit loops.
struct Rgb565ToXrgbLut {
    uint32_t lut[65536];
    int cachedBrightness = 9999;
    int cachedContrast   = 9999;
    int cachedLcdMode    = -1;
    int cachedSaturation = 9999;

    Rgb565ToXrgbLut()
    {
        Rebuild(0, 100, 0, 0);
    }

    inline void Rebuild(int brightness, int contrast = 100, int lcdMode = 0, int saturation = 0)
    {
        const int br  = detail::ClampI(brightness, -100, 100);
        const int ct  = detail::ClampI(contrast, 50, 200);
        const int lcd = (lcdMode == 1 || lcdMode == 2) ? lcdMode : 0;
        const int sat = detail::ClampI(saturation, -100, 100);

        cachedBrightness = br;
        cachedContrast   = ct;
        cachedLcdMode    = lcd;
        cachedSaturation = sat;

        // Ultra-fast bit-replication path for raw identity parameters.
        if (br == 0 && ct == 100 && lcd == 0 && sat == 0) {
            for (uint32_t c = 0; c < 65536u; ++c) {
                const uint32_t r5 = (c >> 11) & 0x1Fu;
                const uint32_t g6 = (c >> 5)  & 0x3Fu;
                const uint32_t b5 = c & 0x1Fu;
                const uint32_t r8 = (r5 << 3) | (r5 >> 2);
                const uint32_t g8 = (g6 << 2) | (g6 >> 4);
                const uint32_t b8 = (b5 << 3) | (b5 >> 2);
                lut[c] = 0xFF000000u | (r8 << 16) | (g8 << 8) | b8;
            }
            return;
        }

        // Precompute gamma curves once per Rebuild (only 32 + 64 + 4097 pow calls total).
        double lin5[32] = {};
        double lin6[64] = {};
        uint8_t srgbTbl[4097] = {};
        if (lcd != 0) {
            const double gammaIn = (lcd == 1) ? 3.2 : 2.6;
            for (int i = 0; i < 32; ++i) lin5[i] = std::pow((double)i / 31.0, gammaIn);
            for (int i = 0; i < 64; ++i) lin6[i] = std::pow((double)i / 63.0, gammaIn);
            for (int i = 0; i <= 4096; ++i) {
                const double v = std::pow((double)i / 4096.0, 1.0 / 2.2);
                srgbTbl[i] = (uint8_t)detail::ClampI((int)(v * 255.0 + 0.5), 0, 255);
            }
        }

        const int brAdd = br * 255 / 100;
        const int satK  = 100 + sat;

        for (uint32_t c = 0; c < 65536u; ++c) {
            const uint32_t r5 = (c >> 11) & 0x1Fu;
            const uint32_t g6 = (c >> 5)  & 0x3Fu;
            const uint32_t b5 = c & 0x1Fu;
            int r, g, b;
            if (lcd == 1) {
                // AGB-001 GBA LCD gamut matrix (gamma 3.2 -> sRGB 2.2)
                const double lr = lin5[r5], lg = lin6[g6], lb = lin5[b5];
                const int ir = detail::ClampI((int)((0.84 * lr + 0.14 * lg + 0.02 * lb) * 4096.0 + 0.5), 0, 4096);
                const int ig = detail::ClampI((int)((0.06 * lr + 0.80 * lg + 0.14 * lb) * 4096.0 + 0.5), 0, 4096);
                const int ib = detail::ClampI((int)((0.04 * lr + 0.10 * lg + 0.86 * lb) * 4096.0 + 0.5), 0, 4096);
                r = srgbTbl[ir];
                g = srgbTbl[ig];
                b = srgbTbl[ib];
            } else if (lcd == 2) {
                // CGB-001 GBC LCD gamut matrix (gamma 2.6 -> sRGB 2.2)
                const double lr = lin5[r5], lg = lin6[g6], lb = lin5[b5];
                const int ir = detail::ClampI((int)((0.82 * lr + 0.14 * lg + 0.04 * lb) * 4096.0 + 0.5), 0, 4096);
                const int ig = detail::ClampI((int)((0.08 * lr + 0.78 * lg + 0.14 * lb) * 4096.0 + 0.5), 0, 4096);
                const int ib = detail::ClampI((int)((0.02 * lr + 0.20 * lg + 0.78 * lb) * 4096.0 + 0.5), 0, 4096);
                r = srgbTbl[ir];
                g = srgbTbl[ig];
                b = srgbTbl[ib];
            } else {
                r = (int)((r5 << 3) | (r5 >> 2));
                g = (int)((g6 << 2) | (g6 >> 4));
                b = (int)((b5 << 3) | (b5 >> 2));
            }

            if (sat != 0) {
                const int gray = (r * 77 + g * 151 + b * 28) >> 8;
                r = gray + (r - gray) * satK / 100;
                g = gray + (g - gray) * satK / 100;
                b = gray + (b - gray) * satK / 100;
            }
            if (ct != 100) {
                r = 128 + (r - 128) * ct / 100;
                g = 128 + (g - 128) * ct / 100;
                b = 128 + (b - 128) * ct / 100;
            }
            if (br != 0) {
                r += brAdd;
                g += brAdd;
                b += brAdd;
            }
            r = detail::ClampI(r, 0, 255);
            g = detail::ClampI(g, 0, 255);
            b = detail::ClampI(b, 0, 255);
            lut[c] = 0xFF000000u | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }

    inline void Build(int brightness, int contrast = 100, int lcdMode = 0, int saturation = 0)
    {
        const int br  = detail::ClampI(brightness, -100, 100);
        const int ct  = detail::ClampI(contrast, 50, 200);
        const int lcd = (lcdMode == 1 || lcdMode == 2) ? lcdMode : 0;
        const int sat = detail::ClampI(saturation, -100, 100);
        if (br == cachedBrightness && ct == cachedContrast &&
            lcd == cachedLcdMode && sat == cachedSaturation) {
            return;
        }
        Rebuild(br, ct, lcd, sat);
    }

    inline void Ensure(int brightness, int contrast = 100, int lcdMode = 0, int saturation = 0)
    {
        Build(brightness, contrast, lcdMode, saturation);
    }

    inline uint32_t Map(uint16_t c) const { return lut[c]; }
    inline uint32_t operator[](uint16_t c) const { return lut[c]; }
};

}  // namespace yhd
