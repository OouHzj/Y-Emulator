// ============================================================================
// yuv_exam.cpp —— R1232：RGB565 → NV12 的考卷（不需要 ROM、不需要设备）
//
//   考什么：
//     · 纯色（黑/白/红/绿/蓝）的 Y/U/V 落在 BT.601 limited range 的已知区间；
//     · 灰阶单调（0→白，Y 必须单调不减）；
//     · NV12 尺寸 = w*h*3/2，且 UV 平面是 2x2 平均（两块不同颜色 → UV 取中间）；
//     · 奇数宽高的向下取偶不越界。
// ============================================================================
#include "video_yuv.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <vector>

namespace {

int g_pass = 0, g_fail = 0;

void Chk(bool ok, const char* what)
{
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        std::printf("  [FAIL] %s\n", what);
    }
}

void ChkNear(int got, int want, int tol, const char* what)
{
    const bool ok = (got >= want - tol && got <= want + tol);
    if (!ok) {
        std::printf("  [FAIL] %s: got %d want %d(+-%d)\n", what, got, want, tol);
        g_fail++;
    } else {
        g_pass++;
    }
}

// RGB888 -> RGB565
uint16_t Pack(int r, int g, int b)
{
    return (uint16_t)((((r * 31 + 127) / 255) << 11) |
                      (((g * 63 + 127) / 255) << 5) |
                      (((b * 31 + 127) / 255)));
}

}  // namespace

// 返回 0 = 全过
int RunYuvExam();

int RunYuvExam()
{
    g_pass = g_fail = 0;
    std::printf("RGB565 -> NV12 考卷\n");

    // ---- 1) 纯色的 Y/U/V ----
    {
        int y, u, v;
        yuv::Rgb565ToYuv(Pack(0, 0, 0), y, u, v);
        Chk(y >= 16 && y <= 20, "黑色 Y 应接近 16");
        ChkNear(u, 128, 4, "黑色 U 应接近 128");
        ChkNear(v, 128, 4, "黑色 V 应接近 128");

        yuv::Rgb565ToYuv(Pack(255, 255, 255), y, u, v);
        Chk(y >= 232 && y <= 235, "白色 Y 应接近 235");
        ChkNear(u, 128, 6, "白色 U 应接近 128");
        ChkNear(v, 128, 6, "白色 V 应接近 128");

        yuv::Rgb565ToYuv(Pack(255, 0, 0), y, u, v);
        ChkNear(y, 81, 6, "红色 Y 约 81（limited range）");
        Chk(u < 110, "红色 U 应显著小于 128");
        Chk(v > 200, "红色 V 应显著大于 128");

        yuv::Rgb565ToYuv(Pack(0, 255, 0), y, u, v);
        ChkNear(y, 145, 10, "绿色 Y 约 145");
        Chk(u < 100, "绿色 U 应小于 128");
        Chk(v < 110, "绿色 V 应小于 128");

        yuv::Rgb565ToYuv(Pack(0, 0, 255), y, u, v);
        ChkNear(y, 41, 8, "蓝色 Y 约 41");
        Chk(u > 200, "蓝色 U 应大于 128");
        Chk(v < 120, "蓝色 V 应小于 128");
    }

    // ---- 2) 灰阶单调 ----
    {
        int prev = -1;
        bool mono = true;
        for (int g = 0; g <= 255; g += 15) {
            int y, u, v;
            yuv::Rgb565ToYuv(Pack(g, g, g), y, u, v);
            if (y < prev) mono = false;
            prev = y;
        }
        Chk(mono, "灰阶 Y 应单调不减");
    }

    // ---- 3) 缓冲与 UV 平均 ----
    {
        const int w = 8, h = 6;
        std::vector<uint16_t> img((size_t)w * h);
        // 左上 2x2 纯红，其余纯蓝
        for (int r = 0; r < h; r++) {
            for (int c = 0; c < w; c++) {
                const bool red = (r < 2 && c < 2);
                img[(size_t)r * w + c] = red ? Pack(255, 0, 0) : Pack(0, 0, 255);
            }
        }
        std::vector<uint8_t> nv12((size_t)w * h * 3 / 2, 0);
        yuv::Rgb565ToNv12(img.data(), w, h, nv12.data(), w);

        // Y 平面第一个像素 = 红
        int ry, ru, rv, by, bu, bv;
        yuv::Rgb565ToYuv(Pack(255, 0, 0), ry, ru, rv);
        yuv::Rgb565ToYuv(Pack(0, 0, 255), by, bu, bv);
        ChkNear(nv12[0], ry, 1, "NV12 Y[0] 应等于红色 Y");

        // UV 第一块 = 红的 UV 平均
        const size_t uv_off = (size_t)w * h;
        ChkNear(nv12[uv_off], ru, 2, "NV12 U[0] 应等于红色 U");
        ChkNear(nv12[uv_off + 1], rv, 2, "NV12 V[0] 应等于红色 V");

        // 落在蓝区的一块
        const size_t bu_idx = uv_off + (size_t)(2 / 2) * w + 2;   // 第 1 行块、第 2 个块
        ChkNear(nv12[bu_idx], bu, 2, "NV12 蓝区 U 应等于蓝色 U");

        // 一块红一块蓝的边界：取平均，应介于两者之间
        std::vector<uint16_t> img2((size_t)w * h);
        for (int r = 0; r < h; r++) {
            for (int c = 0; c < w; c++) {
                const bool red = (c < 1);        // R1232b: 左**一**列红 —— 让分界落在 2x2 块**内部**
                img2[(size_t)r * w + c] = red ? Pack(255, 0, 0) : Pack(0, 0, 255);
            }
        }
        std::vector<uint8_t> nv12b((size_t)w * h * 3 / 2, 0);
        yuv::Rgb565ToNv12(img2.data(), w, h, nv12b.data(), w);
        const int mixed_u = nv12b[uv_off];      // 第 0 个 2x2 块跨了两色
        // 红 U≈90、蓝 U≈240：混合值应落在两者**之间**
        Chk(mixed_u > ru && mixed_u < bu, "跨色 2x2 块的 U 应介于两色之间");
    }

    // ---- 4) 奇数尺寸不越界 ----
    {
        const int w = 7, h = 5;                 // 取偶后 6x4
        std::vector<uint16_t> img((size_t)w * h, Pack(128, 128, 128));
        std::vector<uint8_t> nv12((size_t)w * h * 3 / 2 + 64, 0xAB);
        yuv::Rgb565ToNv12(img.data(), w, h, nv12.data(), w);
        Chk(nv12[(size_t)6 * 4 * 3 / 2] == 0xAB, "奇数尺寸只写取偶区域，越界处保持原值");
    }

    // ---- 5) 空指针不崩 ----
    {
        yuv::Rgb565ToNv12(nullptr, 4, 4, nullptr, 4);
        g_pass++;
    }

    std::printf("考卷  : %d 项，通过 %d，失败 %d\n", g_pass + g_fail, g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}