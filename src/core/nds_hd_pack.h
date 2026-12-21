// R1903 / R1908: 仅在用户选定的目录中读取 <ROM指纹>/tiles.txt + <图块键>.png，
// 以及可选的高性能图集 <ROM指纹>/atlas.txt + atlas_00..31.png。
// 所有文件名均由数值重新生成，清单不能指定任意路径；任一校验失败则原子回退。
#pragma once

#include "../common.h"
#include "archive7z.h"
#include "png.h"
#include "zipfile.h"

#include <charconv>
#include <filesystem>
#include <string_view>
#include <unordered_map>

namespace ndshd {

inline uint16_t Blend565(uint16_t base, uint32_t argb)
{
    const unsigned alpha = argb >> 24;
    if (!alpha) return base;
    const unsigned r = (argb >> 19) & 31, g = (argb >> 10) & 63, b = (argb >> 3) & 31;
    if (alpha == 255) return (uint16_t)((r << 11) | (g << 5) | b);
    const auto mix = [alpha](unsigned dst, unsigned src) {
        return (dst * (255 - alpha) + src * alpha + 127) / 255;
    };
    return (uint16_t)((mix(base >> 11, r) << 11) |
                      (mix((base >> 5) & 63, g) << 5) | mix(base & 31, b));
}

inline uint16_t Blend565Rgb(uint16_t base, uint16_t fg565, uint8_t alpha)
{
    if (!alpha) return base;
    if (alpha == 255) return fg565;
    const unsigned a = alpha;
    const unsigned ia = 255u - a;
    const unsigned r = ((base >> 11) * ia + (fg565 >> 11) * a + 127u) / 255u;
    const unsigned g = (((base >> 5) & 63u) * ia + ((fg565 >> 5) & 63u) * a + 127u) / 255u;
    const unsigned b = ((base & 31u) * ia + (fg565 & 31u) * a + 127u) / 255u;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

class Pack {
    static constexpr size_t kMaxTiles = 16384;
    static constexpr unsigned kMaxAtlases = 32;
    static constexpr uint32_t kMaxAtlasDim = 2048;
    static constexpr size_t kMaxAtlasBytes = 16u * 1024u * 1024u;
    std::unordered_map<uint64_t, PngImage> tiles;
    int maxTileW = 0;

    static std::string Name(uint64_t value)
    {
        char text[17];
        std::snprintf(text, sizeof(text), "%016llX", (unsigned long long)value);
        return text;
    }

    static std::string AtlasName(unsigned page)
    {
        char text[24];
        std::snprintf(text, sizeof(text), "atlas_%02u.png", page);
        return text;
    }

    static bool ParseKey(std::string_view text, uint64_t& key)
    {
        if (text.size() != 16) return false;
        key = 0;
        for (char c : text) {
            unsigned v;
            if (c >= '0' && c <= '9') v = (unsigned)(c - '0');
            else if (c >= 'a' && c <= 'f') v = (unsigned)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v = (unsigned)(c - 'A' + 10);
            else return false;
            key = (key << 4) | v;
        }
        return true;
    }

    static bool ParseUint(std::string_view text, unsigned& out)
    {
        if (text.empty() || text.size() > 6) return false;
        unsigned v = 0;
        for (char c : text) {
            if (c < '0' || c > '9') return false;
            v = v * 10u + (unsigned)(c - '0');
        }
        out = v;
        return true;
    }

    static bool PlainEntry(const std::string& path, bool directory)
    {
#ifdef _WIN32
        // symlink_status 未必将目录联接识别为符号链接，同时排除所有重解析点。
        const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
        if (n <= 0) return false;
        std::wstring wide((size_t)n, 0);
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, wide.data(), n)) return false;
        const DWORD attrs = GetFileAttributesW(wide.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE))
            && !!(attrs & FILE_ATTRIBUTE_DIRECTORY) == directory;
#else
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(path, ec);
        return !ec && (directory ? std::filesystem::is_directory(status) : std::filesystem::is_regular_file(status));
#endif
    }

    static bool Read(const std::string& path, size_t limit, std::vector<uint8_t>& data)
    {
        if (!PlainEntry(path, false)) return false;
        data.resize(limit + 1);
        FILE* file = FileOpenUTF8(path.c_str(), "rb");
        if (!file) return false;
        const size_t n = std::fread(data.data(), 1, data.size(), file);
        const bool ok = n && n <= limit && !std::ferror(file);
        std::fclose(file);
        data.resize(n);
        return ok;
    }

    static uint32_t Big32(const uint8_t* p)
    {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
    }

    // 通用 PngDecode 兼容宽松的 JAR 图片。外置资源另行约束尺寸、校验和和解压上限。
    static bool DecodePngStrict(const std::vector<uint8_t>& bytes, PngImage& image, bool squareTile)
    {
        if (bytes.size() < 33 || std::memcmp(bytes.data(), "\x89PNG\r\n\x1a\n", 8)) return false;
        std::vector<uint8_t> idat;
        uint32_t width = 0, height = 0;
        bool end = false, closed = false;
        for (size_t i = 8; i < bytes.size();) {
            if (bytes.size() - i < 12) return false;
            const size_t n = Big32(bytes.data() + i);
            if (n > bytes.size() - i - 12) return false;
            const uint8_t* type = bytes.data() + i + 4;
            const uint8_t* p = type + 4;
            if (CalcCrc32Bytes(type, n + 4) != Big32(p + n)) return false;
            const std::string_view chunk((const char*)type, 4);
            if (i == 8) {
                if (chunk != "IHDR" || n != 13) return false;
                width = Big32(p);
                height = Big32(p + 4);
                if (p[8] != 8 || p[9] != 6 || p[10] || p[11] || p[12]) return false;
                if (squareTile) {
                    if (width < 16 || width > 48 || width % 8 || height != width) return false;
                } else {
                    if (width < 16 || width > kMaxAtlasDim || height < 16 || height > kMaxAtlasDim) return false;
                }
            } else if (chunk == "IDAT") {
                if (closed) return false;
                idat.insert(idat.end(), p, p + n);
            } else if (chunk == "IEND") {
                end = n == 0 && i + 12 == bytes.size();
                break;
            } else {
                // 跳过普通附属块。拒绝未知关键块、额外透明信息及动画帧。
                if (!(type[0] & 32) || chunk == "tRNS" || chunk == "acTL" ||
                    chunk == "fcTL" || chunk == "fdAT") return false;
                if (!idat.empty()) closed = true;
            }
            i += 12 + n;
        }
        if (!end || idat.size() < 7 || (idat[0] & 15) != 8 || idat[0] > 0x78 ||
            (idat[1] & 32) || ((idat[0] << 8) + idat[1]) % 31) return false;
        const size_t expected = (size_t)height * ((size_t)4 * width + 1u);
        std::vector<uint8_t> raw;
        if (!InflateRaw(idat.data() + 2, idat.size() - 6, raw, expected) || raw.size() != expected) return false;
        uint32_t a = 1, b = 0;
        for (uint8_t v : raw) {
            a = (a + v) % 65521u;
            b = (b + a) % 65521u;
        }
        if (((b << 16) | a) != Big32(idat.data() + idat.size() - 4)) return false;
        return PngDecode(bytes.data(), bytes.size(), image);
    }

    struct AtlasEntry {
        uint64_t key = 0;
        unsigned page = 0, x = 0, y = 0, size = 0;
    };

    static bool ParseAtlasLine(std::string_view line, AtlasEntry& out)
    {
        auto nextTok = [&](std::string_view& tok) -> bool {
            if (line.empty()) return false;
            const size_t sp = line.find(' ');
            tok = line.substr(0, sp);
            if (sp == line.npos) line = {};
            else line.remove_prefix(sp + 1);
            return !tok.empty();
        };
        std::string_view tKey, tPage, tX, tY, tSize;
        if (!nextTok(tKey) || !nextTok(tPage) || !nextTok(tX) || !nextTok(tY) || !nextTok(tSize) || !line.empty())
            return false;
        if (!ParseKey(tKey, out.key) || !out.key) return false;
        if (!ParseUint(tPage, out.page) || !ParseUint(tX, out.x) ||
            !ParseUint(tY, out.y) || !ParseUint(tSize, out.size)) return false;
        if (out.page >= kMaxAtlases || out.size < 16 || out.size > 48 || (out.size % 8) != 0) return false;
        if (out.x > kMaxAtlasDim || out.y > kMaxAtlasDim) return false;
        return true;
    }

public:
    void Clear() { tiles.clear(); maxTileW = 0; }
    size_t Size() const { return tiles.size(); }
    int MaxTileWidth() const { return maxTileW; }
    static bool HasAnyPackDir(const std::string& dir)
    {
        if (dir.empty() || !PlainEntry(dir, true)) return false;
        std::error_code ec;
        const std::filesystem::path dirPath(
            std::u8string_view(reinterpret_cast<const char8_t*>(dir.data()), dir.size()));
        for (const auto& entry : std::filesystem::directory_iterator(dirPath, ec)) {
            if (ec) break;
            if (!entry.is_directory(ec)) continue;
            const auto u8n = entry.path().filename().u8string();
            const std::string name(reinterpret_cast<const char*>(u8n.data()), u8n.size());
            uint64_t dummy = 0;
            if (ParseKey(name, dummy)) return true;
        }
        return false;
    }
    static int ProbeCount(const std::string& dir, uint64_t rom, int* outTileW = nullptr)
    {
        if (outTileW) *outTileW = 0;
        if (dir.empty() || !rom) return 0;
        const std::string root = dir + "/" + Name(rom);
        if (!PlainEntry(root, true)) return 0;
        std::vector<uint8_t> manifest;
        if (PlainEntry(root + "/atlas.txt", false) && Read(root + "/atlas.txt", kMaxTiles * 48u, manifest)) {
            int count = 0, maxW = 0;
            std::string_view list((const char*)manifest.data(), manifest.size());
            while (!list.empty()) {
                const size_t eol = list.find('\n');
                auto line = list.substr(0, eol);
                list.remove_prefix(eol == list.npos ? list.size() : eol + 1);
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                if (line.empty()) continue;
                AtlasEntry ae;
                if (!ParseAtlasLine(line, ae)) return 0;
                if ((int)ae.size > maxW) maxW = (int)ae.size;
                ++count;
            }
            if (outTileW) *outTileW = maxW;
            return count;
        }
        if (PlainEntry(root + "/tiles.txt", false) && Read(root + "/tiles.txt", kMaxTiles * 18u, manifest)) {
            int count = 0;
            std::string_view list((const char*)manifest.data(), manifest.size());
            while (!list.empty()) {
                const size_t eol = list.find('\n');
                auto line = list.substr(0, eol);
                list.remove_prefix(eol == list.npos ? list.size() : eol + 1);
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                if (line.empty()) continue;
                uint64_t k = 0;
                if (!ParseKey(line, k) || !k) return 0;
                ++count;
            }
            if (outTileW) *outTileW = count > 0 ? 24 : 0;
            return count;
        }
        return 0;
    }
    const PngImage* Find(uint64_t key) const
    {
        const auto it = tiles.find(key);
        return it == tiles.end() ? nullptr : &it->second;
    }

    // 只在选择资源包或切换游戏时调用。失败后不能再命中上一个游戏的图块。
    bool Load(const std::string& dir, uint64_t rom, std::string& err)
    {
        Clear();
        err.clear();
        if (dir.empty() || dir.find('\0') != std::string::npos) {
            err = "Empty or invalid HD directory";
            return false;
        }
        const std::string root = dir + "/" + Name(rom);
        if (!PlainEntry(root, true)) {
            err = "Missing HD directory for " + Name(rom);
            return false;
        }
        const bool hasTiles = PlainEntry(root + "/tiles.txt", false);
        const bool hasAtlas = PlainEntry(root + "/atlas.txt", false);
        if (!hasTiles && !hasAtlas) {
            err = "Missing or invalid HD manifest for " + Name(rom);
            return false;
        }

        std::unordered_map<uint64_t, PngImage> ready;
        std::vector<uint8_t> bytes;

        if (hasTiles) {
            std::vector<uint8_t> manifest;
            if (!Read(root + "/tiles.txt", kMaxTiles * 18u, manifest)) {
                err = "Missing or invalid HD manifest for " + Name(rom);
                return false;
            }
            std::string_view list((const char*)manifest.data(), manifest.size());
            while (!list.empty()) {
                const size_t eol = list.find('\n');
                auto line = list.substr(0, eol);
                list.remove_prefix(eol == list.npos ? list.size() : eol + 1);
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                uint64_t key = 0;
                if (ready.size() >= kMaxTiles || !ParseKey(line, key) || !key || ready.count(key)) {
                    err = "Invalid, duplicate or excessive HD key at line " + std::to_string(ready.size() + 1);
                    return false;
                }
                PngImage image;
                if (!Read(root + "/" + Name(key) + ".png", 64u * 1024u, bytes) || !DecodePngStrict(bytes, image, true)) {
                    err = "Missing or invalid HD PNG for " + Name(key);
                    return false;
                }
                ready.emplace(key, std::move(image));
            }
        }

        if (hasAtlas) {
            std::vector<uint8_t> manifest;
            if (!Read(root + "/atlas.txt", kMaxTiles * 48u, manifest)) {
                err = "Missing or invalid HD atlas manifest for " + Name(rom);
                return false;
            }
            std::vector<AtlasEntry> entries;
            bool needPage[kMaxAtlases] = {};
            std::string_view list((const char*)manifest.data(), manifest.size());
            while (!list.empty()) {
                const size_t eol = list.find('\n');
                auto line = list.substr(0, eol);
                list.remove_prefix(eol == list.npos ? list.size() : eol + 1);
                if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
                AtlasEntry ae;
                if (ready.size() + entries.size() >= kMaxTiles || !ParseAtlasLine(line, ae) || ready.count(ae.key)) {
                    err = "Invalid or excessive HD atlas entry at line " + std::to_string(entries.size() + 1);
                    return false;
                }
                needPage[ae.page] = true;
                entries.push_back(ae);
            }
            if (entries.empty()) {
                err = "Empty HD atlas manifest";
                return false;
            }
            std::vector<PngImage> pages(kMaxAtlases);
            for (unsigned p = 0; p < kMaxAtlases; ++p) {
                if (!needPage[p]) continue;
                if (!Read(root + "/" + AtlasName(p), kMaxAtlasBytes, bytes) ||
                    !DecodePngStrict(bytes, pages[p], false)) {
                    err = "Missing or invalid HD atlas PNG " + AtlasName(p);
                    return false;
                }
            }
            for (const auto& ae : entries) {
                if (ready.count(ae.key)) {
                    err = "Duplicate HD atlas key " + Name(ae.key);
                    return false;
                }
                const PngImage& pg = pages[ae.page];
                if ((int)(ae.x + ae.size) > pg.w || (int)(ae.y + ae.size) > pg.h) {
                    err = "Out-of-bounds HD atlas rect for " + Name(ae.key);
                    return false;
                }
                PngImage sub;
                sub.w = sub.h = (int)ae.size;
                sub.argb.resize((size_t)ae.size * ae.size);
                for (unsigned row = 0; row < ae.size; ++row) {
                    std::memcpy(sub.argb.data() + (size_t)row * ae.size,
                                pg.argb.data() + (size_t)(ae.y + row) * (size_t)pg.w + ae.x,
                                (size_t)ae.size * sizeof(uint32_t));
                }
                ready.emplace(ae.key, std::move(sub));
            }
        }

        int maxW = 0;
        for (const auto& kv : ready)
            if (kv.second.w > maxW) maxW = kv.second.w;
        tiles.swap(ready);
        maxTileW = maxW;
        return true;
    }
};

}  // namespace ndshd
