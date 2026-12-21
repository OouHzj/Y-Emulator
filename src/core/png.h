// ============================================================================
// png.h —— ★ 第 155 轮：PNG 解码（J2ME 的素材几乎都是 PNG）
//
//   范围（够用就好）：
//     · 只支持 **8 位** 位深、**非隔行**
//     · 颜色类型 0（灰度）、2（RGB）、6（RGBA）
//     · 五种行滤波（None/Sub/Up/Average/Paeth）全部实现
//     · 不做 CRC 校验（坏图由长度/结构检查拦），不做 tRNS/palette/16 位
//
//   alpha 暂**忽略**（按不透明画）—— MIDP 的透明精灵要靠 mask，留给以后。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct PngImage {
    int w = 0, h = 0;
    std::vector<uint32_t> argb;      // 0xAARRGGBB，按行
    bool ok = false;
    std::string err;
};

// 解一段 PNG 字节
bool PngDecode(const uint8_t* data, size_t n, PngImage& out);

// 从 JAR 里按名字取 PNG 并解码（名字可带或不带前导 '/'）
bool PngLoadFromJar(const std::vector<uint8_t>& jar, const std::string& name, PngImage& out);
