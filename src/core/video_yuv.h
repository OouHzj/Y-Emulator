// ============================================================================
// video_yuv.h —— R1232：RGB565 → NV12 转换（平台无关，可单独考）
//
//   为什么单独成文件：安卓录屏要喂 `MediaCodec`，而它只吃 YUV420。
//   转换本身是**纯算术**，不该埋进 JNI —— 埋在 JNI 里就只能上真机验证。
//   放到核心层后，桌面端一条命令就能逐值核对（`--yuv-exam`）。
//
//   约定：BT.601 limited range（视频编码的常规选择），
//   NV12 = Y 平面 + 交错 UV 平面，宽高均为偶数。
// ============================================================================
#pragma once
#include <cstdint>
#include <cstddef>

namespace yuv {

// 把 rgb565 图（w*h）转成 NV12。dst 需 >= w*h*3/2 字节。
// stride 为原图每行像素数（通常等于 w）；w/h 会被向下取偶。
void Rgb565ToNv12(const uint16_t* rgb565, int w, int h, uint8_t* dst, int stride);

// 单个像素的 Y/U/V（BT.601 limited range）。测试与调试用。
void Rgb565ToYuv(uint16_t px, int& y, int& u, int& v);

}  // namespace yuv