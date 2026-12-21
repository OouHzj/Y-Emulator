// ============================================================================
// video_yuv.cpp —— R1232：RGB565 → NV12（BT.601 limited range）
//
//   BT.601 系数：
//     Y = 0.299R + 0.587G + 0.114B
//     U = -0.169R - 0.331G + 0.500B + 128
//     V = 0.500R - 0.419G - 0.081B + 128
//   limited range：Y 压到 16..235，U/V 压到 16..240（编码器期望的范围）。
//
//   全部用**定点整数**：乘 256 后移位。浮点在这里既慢又引入跨平台差异。
// ============================================================================
#include "video_yuv.h"

namespace yuv {

namespace {

inline void Expand5(uint16_t v5, int& out) { out = (int)v5 * 255 / 31; }
inline void Expand6(uint16_t v6, int& out) { out = (int)v6 * 255 / 63; }

inline int Clamp255(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

}  // namespace

void Rgb565ToYuv(uint16_t px, int& y, int& u, int& v)
{
    int r, g, b;
    Expand5((px >> 11) & 0x1F, r);
    Expand6((px >> 5) & 0x3F, g);
    Expand5(px & 0x1F, b);

    // 定点（×256）后右移；系数之和为 256*1.0 的近似
    const int yy = (77 * r + 150 * g + 29 * b) >> 8;                 // 0.299/0.587/0.114
    const int uu = ((-43 * r - 85 * g + 128 * b) >> 8) + 128;        // -0.169/-0.331/0.500
    const int vv = ((128 * r - 107 * g - 21 * b) >> 8) + 128;        // 0.500/-0.419/-0.081

    // limited range：Y 16..235，UV 16..240
    y = 16 + yy * 219 / 255;
    u = 16 + uu * 224 / 255;
    v = 16 + vv * 224 / 255;
    y = Clamp255(y);
    u = Clamp255(u);
    v = Clamp255(v);
}

void Rgb565ToNv12(const uint16_t* rgb565, int w, int h, uint8_t* dst, int stride)
{
    if (!rgb565 || !dst || w <= 0 || h <= 0) return;
    if (stride <= 0) stride = w;
    const int we = w & ~1;      // 向下取偶
    const int he = h & ~1;
    if (we <= 0 || he <= 0) return;

    uint8_t* yplane = dst;
    uint8_t* uv = dst + (size_t)we * he;

    // Y 平面：逐像素
    for (int row = 0; row < he; row++) {
        const uint16_t* src = rgb565 + (size_t)row * stride;
        uint8_t* yrow = yplane + (size_t)row * we;
        for (int col = 0; col < we; col++) {
            int yy, uu, vv;
            Rgb565ToYuv(src[col], yy, uu, vv);
            yrow[col] = (uint8_t)yy;
        }
    }

    // UV 平面：2x2 求平均后交错存放
    for (int row = 0; row < he; row += 2) {
        const uint16_t* s0 = rgb565 + (size_t)row * stride;
        const uint16_t* s1 = s0 + stride;
        uint8_t* uvrow = uv + (size_t)(row / 2) * we;
        for (int col = 0; col < we; col += 2) {
            int u0, v0, u1, v1, u2, v2, u3, v3, y;
            Rgb565ToYuv(s0[col], y, u0, v0);
            Rgb565ToYuv(s0[col + 1], y, u1, v1);
            Rgb565ToYuv(s1[col], y, u2, v2);
            Rgb565ToYuv(s1[col + 1], y, u3, v3);
            uvrow[col] = (uint8_t)((u0 + u1 + u2 + u3 + 2) / 4);
            uvrow[col + 1] = (uint8_t)((v0 + v1 + v2 + v3 + 2) / 4);
        }
    }
}

}  // namespace yuv