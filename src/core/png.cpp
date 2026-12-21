// png.cpp —— ★ 第 155 轮：PNG 解码实现
//   坑位提醒（都踩过或差点踩）：
//     · PNG 是**大端**
//     · IDAT 可能分成多块 → 必须按顺序拼起来再 inflate
//     · 滤波是**逐行**的，且 a/b/c 的"左侧/上方/左上"在行首/首行要当 0
//     · Paeth 是三选一，不是取平均
#include "png.h"
#include "zipfile.h"

#include <cstring>

namespace {

uint32_t Be32(const uint8_t* p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

int Paeth(int a, int b, int c)
{
    const int p = a + b - c;
    const int pa = (p > a) ? (p - a) : (a - p);
    const int pb = (p > b) ? (p - b) : (b - p);
    const int pc = (p > c) ? (p - c) : (c - p);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

}  // namespace

bool PngDecode(const uint8_t* data, size_t n, PngImage& out)
{
    out = PngImage();
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
    if (!data || n < 8 + 25) { out.err = "太短"; return false; }
    if (memcmp(data, sig, 8) != 0) { out.err = "不是 PNG（签名不符）"; return false; }

    int w = 0, h = 0, bitDepth = 0, colorType = 0, interlace = 0;
    bool gotIhdr = false;
    std::vector<uint8_t> idat;

    size_t p = 8;
    while (p + 8 <= n) {
        const uint32_t len = Be32(data + p);
        const char* type = (const char*)(data + p + 4);
        if (p + 12 + (size_t)len > n) { out.err = "块越界"; return false; }
        const uint8_t* body = data + p + 8;
        if (memcmp(type, "IHDR", 4) == 0) {
            if (len < 13) { out.err = "IHDR 太短"; return false; }
            w = (int)Be32(body);
            h = (int)Be32(body + 4);
            bitDepth = body[8];
            colorType = body[9];
            interlace = body[12];
            gotIhdr = true;
        } else if (memcmp(type, "IDAT", 4) == 0) {
            idat.insert(idat.end(), body, body + len);
        } else if (memcmp(type, "IEND", 4) == 0) {
            break;
        }
        p += 12 + (size_t)len;
    }

    if (!gotIhdr) { out.err = "缺少 IHDR"; return false; }
    if (bitDepth != 8) { out.err = "只支持 8 位位深"; return false; }
    if (interlace != 0) { out.err = "不支持隔行 PNG"; return false; }
    int channels = 0;
    switch (colorType) {
    case 0: channels = 1; break;
    case 2: channels = 3; break;
    case 6: channels = 4; break;
    default: out.err = "只支持灰度/RGB/RGBA"; return false;
    }
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) { out.err = "尺寸非法"; return false; }
    if (idat.empty()) { out.err = "没有 IDAT"; return false; }

    std::vector<uint8_t> raw;
    std::string zerr;
    // PNG 的 IDAT 是 **zlib 流**（2 字节头 + deflate + 4 字节 adler32），
    // 而 InflateRaw 只吃裸 deflate —— 所以先跳过 zlib 头（校验 CMF/FLG 合法性）。
    size_t skip = 0;
    if (idat.size() >= 2 && (idat[0] & 0x0F) == 8 && (((unsigned)idat[0] << 8) + idat[1]) % 31 == 0) skip = 2;
    if (!InflateRaw(idat.data() + skip, idat.size() - skip, raw, 64u << 20, &zerr)) {
        out.err = "IDAT 解压失败: " + zerr;
        return false;
    }

    const size_t stride = (size_t)w * channels;
    if (raw.size() < (stride + 1) * (size_t)h) { out.err = "解压后长度不足"; return false; }

    // 反滤波
    std::vector<uint8_t> img(stride * (size_t)h, 0);
    for (int y = 0; y < h; y++) {
        const uint8_t filter = raw[(stride + 1) * (size_t)y];
        const uint8_t* src = raw.data() + (stride + 1) * (size_t)y + 1;
        uint8_t* cur = img.data() + stride * (size_t)y;
        const uint8_t* up = (y > 0) ? (img.data() + stride * (size_t)(y - 1)) : nullptr;
        for (size_t x = 0; x < stride; x++) {
            const int a = (x >= (size_t)channels) ? cur[x - channels] : 0;
            const int b = up ? up[x] : 0;
            const int c = (up && x >= (size_t)channels) ? up[x - channels] : 0;
            const int v = src[x];
            switch (filter) {
            case 0: cur[x] = (uint8_t)v; break;
            case 1: cur[x] = (uint8_t)(v + a); break;
            case 2: cur[x] = (uint8_t)(v + b); break;
            case 3: cur[x] = (uint8_t)(v + ((a + b) >> 1)); break;
            case 4: cur[x] = (uint8_t)(v + Paeth(a, b, c)); break;
            default: out.err = "未知行滤波 " + std::to_string((int)filter); return false;
            }
        }
    }

    out.w = w;
    out.h = h;
    out.argb.assign((size_t)w * h, 0xFF000000u);
    for (int y = 0; y < h; y++) {
        const uint8_t* row = img.data() + stride * (size_t)y;
        for (int x = 0; x < w; x++) {
            uint32_t r = 0, g = 0, b = 0, a = 255;
            if (channels == 1) { r = g = b = row[x]; }
            else if (channels == 3) {
                r = row[(size_t)x * 3]; g = row[(size_t)x * 3 + 1]; b = row[(size_t)x * 3 + 2];
            } else {
                r = row[(size_t)x * 4]; g = row[(size_t)x * 4 + 1];
                b = row[(size_t)x * 4 + 2]; a = row[(size_t)x * 4 + 3];
            }
            out.argb[(size_t)y * w + x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }
    out.ok = true;
    return true;
}

bool PngLoadFromJar(const std::vector<uint8_t>& jar, const std::string& name, PngImage& out)
{
    ZipArchive za;
    if (!ZipOpen(jar.data(), jar.size(), za)) { out.err = "JAR 打不开"; return false; }
    std::string want = name;
    while (!want.empty() && want[0] == '/') want.erase(want.begin());
    for (const auto& e : za.entries) {
        if (e.name != want) continue;
        std::vector<uint8_t> body;
        std::string err;
        if (!ZipExtract(jar.data(), jar.size(), e, body, &err)) { out.err = "取条目失败: " + err; return false; }
        return PngDecode(body.data(), body.size(), out);
    }
    out.err = "JAR 里没有 " + want;
    return false;
}
