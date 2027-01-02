// ============================================================================
// src/core/android_bridge.cpp —— R1803: Android 原生桥接纯 C++ 核心实现
// ============================================================================
#include "core/android_bridge.h"
#include "core/nds.h"
#include "core/zipfile.h"
#include "core/archive7z.h"
#include "core/psx.h"
#include "common.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>
#include <vector>

namespace yandroid {

namespace {

bool ExtractLowerExt(const char* path, char* out, size_t cap)
{
    if (!path || !out || cap < 2) return false;
    const char* slash1 = std::strrchr(path, '/');
    const char* slash2 = std::strrchr(path, '\\');
    const char* base = path;
    if (slash1 && slash1 + 1 > base) base = slash1 + 1;
    if (slash2 && slash2 + 1 > base) base = slash2 + 1;

    const char* dot = std::strrchr(base, '.');
    if (!dot || dot == base || dot[1] == '\0') return false;

    size_t len = 0;
    for (const char* p = dot; *p && *p != '?' && *p != '#'; ++p) {
        if (len + 1 >= cap) return false;
        char c = *p;
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        out[len++] = c;
    }
    out[len] = '\0';
    return len >= 2;
}

const char* MatchCoreByLowerExt(const char* ext)
{
    if (!ext || ext[0] != '.') return nullptr;
    if (!std::strcmp(ext, ".nds") || !std::strcmp(ext, ".srl") || !std::strcmp(ext, ".ids")) return "nds";
    if (!std::strcmp(ext, ".gba") || !std::strcmp(ext, ".agb") || !std::strcmp(ext, ".cia")) return "gba";
    if (!std::strcmp(ext, ".gb")  || !std::strcmp(ext, ".gbc") || !std::strcmp(ext, ".sgb")) return "gb";
    if (!std::strcmp(ext, ".nes") || !std::strcmp(ext, ".fds") || !std::strcmp(ext, ".nsf") || !std::strcmp(ext, ".unf")) return "nes";
    if (!std::strcmp(ext, ".md")  || !std::strcmp(ext, ".gen") || !std::strcmp(ext, ".smd") || !std::strcmp(ext, ".bin")) return "md";
    if (!std::strcmp(ext, ".pce") || !std::strcmp(ext, ".tg16") || !std::strcmp(ext, ".sgx")) return "pce";
    if (!std::strcmp(ext, ".ws")  || !std::strcmp(ext, ".wsc")) return "wsc";
    if (!std::strcmp(ext, ".ngp") || !std::strcmp(ext, ".ngc")) return "ngp";
    if (!std::strcmp(ext, ".vb")  || !std::strcmp(ext, ".vboy")) return "vb";
    if (!std::strcmp(ext, ".elf") || !std::strcmp(ext, ".prx") || !std::strcmp(ext, ".psp")) return "psp";
    if (!std::strcmp(ext, ".sfc") || !std::strcmp(ext, ".smc") || !std::strcmp(ext, ".swc") || !std::strcmp(ext, ".fig")) return "sfc";
    if (!std::strcmp(ext, ".n64") || !std::strcmp(ext, ".z64") || !std::strcmp(ext, ".v64")) return "n64";
    if (!std::strcmp(ext, ".com") || !std::strcmp(ext, ".exe") || !std::strcmp(ext, ".bat")) return "dos";
    if (!std::strcmp(ext, ".psx") || !std::strcmp(ext, ".psexe") || !std::strcmp(ext, ".ps-exe") ||
        !std::strcmp(ext, ".iso") || !std::strcmp(ext, ".cue")   || !std::strcmp(ext, ".pbp") ||
        !std::strcmp(ext, ".chd") || !std::strcmp(ext, ".m3u")) return "psx";
    if (!std::strcmp(ext, ".ss")  || !std::strcmp(ext, ".sat")) return "ss";
    if (!std::strcmp(ext, ".cps") || !std::strcmp(ext, ".cps1")) return "cps1";
    if (!std::strcmp(ext, ".cps2")) return "cps2";
    if (!std::strcmp(ext, ".sms") || !std::strcmp(ext, ".gg")  || !std::strcmp(ext, ".sg")) return "sms";
    if (!std::strcmp(ext, ".msx") || !std::strcmp(ext, ".rom") || !std::strcmp(ext, ".mx1") || !std::strcmp(ext, ".mx2")) return "msx";
    if (!std::strcmp(ext, ".z80") || !std::strcmp(ext, ".sna") || !std::strcmp(ext, ".tap") || !std::strcmp(ext, ".tzx")) return "zx";
    if (!std::strcmp(ext, ".neo") || !std::strcmp(ext, ".ng")) return "neogeo";
    if (!std::strcmp(ext, ".jar") || !std::strcmp(ext, ".jad")) return "java";
    if (!std::strcmp(ext, ".prg") || !std::strcmp(ext, ".d64")) return "c64";
    return nullptr;
}

}  // namespace

const char* CoreForPath(const char* path)
{
    char ext[32];
    if (!ExtractLowerExt(path, ext, sizeof(ext))) return "nds";
    const char* hit = MatchCoreByLowerExt(ext);
    return hit ? hit : "nds";
}

bool IsKnownRomExt(const char* path)
{
    char ext[32];
    if (!ExtractLowerExt(path, ext, sizeof(ext))) return false;
    return MatchCoreByLowerExt(ext) != nullptr;
}

bool IsZipPath(const char* path)
{
    char ext[32];
    if (!ExtractLowerExt(path, ext, sizeof(ext))) return false;
    return std::strcmp(ext, ".zip") == 0;
}

bool Is7zPath(const char* path)
{
    char ext[32];
    if (!ExtractLowerExt(path, ext, sizeof(ext))) return false;
    return std::strcmp(ext, ".7z") == 0;
}

bool IsCsoPath(const char* path)
{
    char ext[32];
    if (!ExtractLowerExt(path, ext, sizeof(ext))) return false;
    return std::strcmp(ext, ".cso") == 0;
}

bool IsChdPath(const char* path)
{
    char ext[32];
    if (!ExtractLowerExt(path, ext, sizeof(ext))) return false;
    return std::strcmp(ext, ".chd") == 0;
}

bool IsCiaPath(const char* path)
{
    char ext[32];
    if (!ExtractLowerExt(path, ext, sizeof(ext))) return false;
    return std::strcmp(ext, ".cia") == 0;
}

bool ExtractGbaFromCiaBuffer(const uint8_t* data, size_t size, std::vector<uint8_t>& outGba)
{
    outGba.clear();
    if (!data || size < 0xC0u) return false;

    // 3DS GBA Virtual Console .cia 内嵌原始未加密 GBA 卡带：扫描任天堂 GBA 官方 Logo 前 16 字节
    // 并校验入口 ARM 分支指令 + 固定值 0x96(@0xB2) + 官方头补码校验和(@0xBD)。
    static const uint8_t kGbaLogo16[16] = {
        0x24u, 0xFFu, 0xAEu, 0x51u, 0x69u, 0x9Au, 0xA2u, 0x21u,
        0x3Du, 0x84u, 0x82u, 0x0Au, 0x84u, 0xE4u, 0x09u, 0xADu
    };

    size_t scanPos = 4u;
    while (scanPos + 0xBCu <= size) {
        const size_t rem = (size - 0xBCu + 1u) - scanPos;
        const void* hit = std::memchr(data + scanPos, kGbaLogo16[0], rem);
        if (!hit) break;
        const size_t logoPos = (size_t)(static_cast<const uint8_t*>(hit) - data);
        scanPos = logoPos + 1u;

        if (logoPos + sizeof(kGbaLogo16) > size) break;
        if (std::memcmp(data + logoPos, kGbaLogo16, sizeof(kGbaLogo16)) != 0) continue;

        const size_t romStart = logoPos - 4u;
        if (romStart + 0xC0u > size) break;
        const uint8_t* hdr = data + romStart;
        // ARM B/BL 分支入口指令高字节 bits25-27 == 101b (0x0A/0x0B)
        if (((hdr[3] >> 1) & 0x07u) != 0x05u) continue;
        if (hdr[0xB2u] != 0x96u) continue;

        uint8_t chk = 0u;
        for (size_t k = 0xA0u; k <= 0xBCu; ++k) {
            chk = (uint8_t)(chk - hdr[k]);
        }
        chk = (uint8_t)(chk - 0x19u);
        if (chk != hdr[0xBDu]) continue;

        const size_t avail = size - romStart;
        static const size_t kPow2Sizes[] = {
            32u * 1024u * 1024u, 16u * 1024u * 1024u, 8u * 1024u * 1024u,
            4u * 1024u * 1024u,  2u * 1024u * 1024u,  1u * 1024u * 1024u
        };
        size_t romLen = avail;
        for (size_t ps : kPow2Sizes) {
            if (avail >= ps) { romLen = ps; break; }
        }
        if (romLen > 32u * 1024u * 1024u) romLen = 32u * 1024u * 1024u;
        outGba.assign(hdr, hdr + romLen);
        return true;
    }
    return false;
}

std::string SanitizeCacheBasename(const std::string& entryName)
{
    // 只保留最后一段文件名，剥离一切目录分隔与 ".." 路径穿越
    size_t pos = entryName.find_last_of("/\\");
    std::string base = (pos == std::string::npos) ? entryName : entryName.substr(pos + 1);
    std::string clean;
    clean.reserve(base.size());
    for (size_t i = 0; i < base.size(); ++i) {
        const unsigned char ch = (unsigned char)base[i];
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' || ch == '-') {
            clean.push_back((char)ch);
        } else if (ch == ' ') {
            clean.push_back('_');
        }
    }
    while (!clean.empty() && clean[0] == '.') clean.erase(clean.begin());
    // 防止连续 ".."
    for (size_t p = clean.find(".."); p != std::string::npos; p = clean.find("..")) {
        clean.replace(p, 2, "_");
    }
    if (clean.empty()) clean = "rom.bin";
    if (clean.size() > 96) {
        // 保留扩展名尾部，防止缓存文件名过长
        const size_t dot = clean.rfind('.');
        if (dot != std::string::npos && clean.size() - dot <= 12) {
            clean = clean.substr(0, 80) + clean.substr(dot);
        } else {
            clean.resize(96);
        }
    }
    return clean;
}

static uint64_t Fnv1a64(const void* data, size_t n, uint64_t seed = 14695981039346656037ull)
{
    const uint8_t* p = static_cast<const uint8_t*>(data);
    uint64_t h = seed;
    for (size_t i = 0; i < n; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static bool IsIgnoredArchiveEntry(const std::string& name)
{
    if (name.empty() || name.back() == '/' || name.back() == '\\') return true;
    if (name.rfind("__MACOSX/", 0) == 0 || name.find("/__MACOSX/") != std::string::npos) return true;
    const size_t pos = name.find_last_of("/\\");
    const std::string base = (pos == std::string::npos) ? name : name.substr(pos + 1);
    if (base.size() >= 2 && base[0] == '.' && base[1] == '_') return true;
    return false;
}

static bool EnsureZipCacheDir(const std::string& cacheDir, std::string& outSubDir, std::string& outErr)
{
    if (cacheDir.empty()) {
        outErr = "ZIP 解压缓存目录未初始化";
        return false;
    }
    outSubDir = cacheDir;
    if (!outSubDir.empty() && outSubDir.back() != '/' && outSubDir.back() != '\\') outSubDir.push_back('/');
    outSubDir += "zipcache";
    std::error_code ec;
    std::u8string u8dir(reinterpret_cast<const char8_t*>(outSubDir.data()), outSubDir.size());
    std::filesystem::create_directories(std::filesystem::path(u8dir), ec);
    if (ec) {
        outErr = "无法创建 ZIP 缓存目录";
        return false;
    }
    return true;
}

static std::string ReplaceExtWithGba(const std::string& safeName)
{
    const size_t dot = safeName.rfind('.');
    if (dot != std::string::npos && dot > 0u) {
        return safeName.substr(0u, dot) + ".gba";
    }
    return safeName + ".gba";
}

bool ResolveRomPath(const std::string& inputPath,
                    const std::string& cacheDir,
                    std::string& outRomPath,
                    std::string& outCoreId,
                    std::string& outErr)
{
    outRomPath.clear();
    outCoreId.clear();
    outErr.clear();

    if (inputPath.empty()) {
        outErr = "ROM 路径为空";
        return false;
    }

    // 明确拦截暂不支持的新世代/非 ZIP 压缩格式，避免将 GB 级大文件误送入 NDS/GBA 核心
    {
        char ext[32];
        if (ExtractLowerExt(inputPath.c_str(), ext, sizeof(ext))) {
            if (!std::strcmp(ext, ".3ds") || !std::strcmp(ext, ".cci")) {
                outErr = "暂不支持任天堂 3DS 游戏格式（.3ds/.cci），当前支持 NDS/GBA 等 18+ 复古主机";
                return false;
            }
            if (!std::strcmp(ext, ".nsp") || !std::strcmp(ext, ".xci")) {
                outErr = "暂不支持任天堂 Switch 游戏格式（.nsp/.xci），当前支持 NDS/GBA 等 18+ 复古主机";
                return false;
            }
            if (!std::strcmp(ext, ".rar")) {
                outErr = "暂不支持 .rar 压缩包，请先解压出真实 ROM 或改打包为 .zip/.7z";
                return false;
            }
        }
    }

    // R1861: 原生 .7z (LZMA / LZMA2 / Copy / Deflate / BCJ) 压缩包直读与缓存提取
    if (Is7zPath(inputPath.c_str())) {
        std::string subDir;
        if (!EnsureZipCacheDir(cacheDir, subDir, outErr)) return false;

        constexpr uint64_t kMax7zFileBytes = 256ull * 1024ull * 1024ull;
        std::error_code szEc;
        const std::u8string u8in(reinterpret_cast<const char8_t*>(inputPath.data()), inputPath.size());
        const uint64_t fileSz = std::filesystem::file_size(std::filesystem::path(u8in), szEc);
        if (!szEc && fileSz > kMax7zFileBytes) {
            outErr = ".7z 压缩包体积超过 256MB 安全上限，请先解压后再导入";
            return false;
        }

        std::vector<uint8_t> raw7z;
        if (!ReadWholeFileBytes(inputPath.c_str(), raw7z) || raw7z.empty()) {
            outErr = "读取 .7z 压缩包失败: " + inputPath;
            return false;
        }

        Archive7z arc;
        if (!Archive7zOpen(raw7z.data(), raw7z.size(), arc) || !arc.ok) {
            outErr = ".7z 解析失败: " + (arc.err.empty() ? "格式损坏" : arc.err);
            return false;
        }

        constexpr uint64_t kMaxRomBytes7z = 192ull * 1024ull * 1024ull;
        int bestDirect = -1;
        int bestCia = -1;
        bool saw3ds = false;
        bool sawSwitch = false;
        for (size_t i = 0; i < arc.entries.size(); ++i) {
            const Entry7z& e = arc.entries[i];
            if (e.isDir || IsIgnoredArchiveEntry(e.name)) continue;
            char eext[32] = {};
            if (ExtractLowerExt(e.name.c_str(), eext, sizeof(eext))) {
                if (!std::strcmp(eext, ".3ds") || !std::strcmp(eext, ".cci")) { saw3ds = true; continue; }
                if (!std::strcmp(eext, ".nsp") || !std::strcmp(eext, ".xci")) { sawSwitch = true; continue; }
            }
            if (e.size == 0 || e.size > kMaxRomBytes7z) continue;
            if (IsCiaPath(e.name.c_str())) {
                if (bestCia < 0 || e.size > arc.entries[(size_t)bestCia].size) bestCia = (int)i;
                continue;
            }
            if (!IsKnownRomExt(e.name.c_str())) continue;
            if (bestDirect < 0 || e.size > arc.entries[(size_t)bestDirect].size) bestDirect = (int)i;
        }
        const int bestIdx = (bestDirect >= 0) ? bestDirect : bestCia;
        if (bestIdx < 0) {
            if (saw3ds) {
                outErr = ".7z 压缩包内含任天堂 3DS 游戏（.3ds/.cci），当前模拟器暂不支持 3DS 核心";
            } else if (sawSwitch) {
                outErr = ".7z 压缩包内含任天堂 Switch 游戏（.nsp/.xci），当前模拟器暂不支持 Switch 核心";
            } else {
                outErr = ".7z 压缩包内未找到支持的 ROM 文件";
            }
            return false;
        }

        const Entry7z& best = arc.entries[(size_t)bestIdx];
        std::vector<uint8_t> romBytes;
        std::string aerr;
        if (!Archive7zExtract(raw7z.data(), raw7z.size(), arc, (size_t)bestIdx, romBytes, (size_t)kMaxRomBytes7z, &aerr) ||
            romBytes.empty()) {
            outErr = ".7z 解压失败: " + (aerr.empty() ? best.name : aerr);
            return false;
        }

        const bool fromCia = IsCiaPath(best.name.c_str());
        if (fromCia) {
            std::vector<uint8_t> gbaBytes;
            if (!ExtractGbaFromCiaBuffer(romBytes.data(), romBytes.size(), gbaBytes)) {
                outErr = ".7z 内的 .cia 为原生 3DS 游戏安装包（非 GBA 虚拟主机 VC），当前模拟器暂不支持 3DS 核心";
                return false;
            }
            romBytes.swap(gbaBytes);
        }

        uint64_t h = Fnv1a64(inputPath.data(), inputPath.size());
        h = Fnv1a64(best.name.data(), best.name.size(), h);
        h = Fnv1a64(&best.crc32, sizeof(best.crc32), h);
        h = Fnv1a64(&best.size, sizeof(best.size), h);
        char hex[20];
        std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);

        std::string safeName = SanitizeCacheBasename(best.name);
        if (fromCia) safeName = ReplaceExtWithGba(safeName);
        const std::string dstPath = subDir + "/" + hex + "_" + safeName;

        FILE* fp = FileOpenUTF8(dstPath.c_str(), "wb");
        if (!fp) {
            outErr = "无法写入 .7z 解压缓存文件";
            return false;
        }
        const size_t wr = std::fwrite(romBytes.data(), 1, romBytes.size(), fp);
        std::fclose(fp);
        if (wr != romBytes.size()) {
            outErr = ".7z 缓存写入不完整";
            return false;
        }
        outRomPath = dstPath;
        outCoreId = fromCia ? std::string("gba") : std::string(CoreForPath(best.name.c_str()));
        return true;
    }

    // R1861: 原生 .cso (CISO) 压缩 ISO 光盘镜像解压直读
    if (IsCsoPath(inputPath.c_str())) {
        std::string subDir;
        if (!EnsureZipCacheDir(cacheDir, subDir, outErr)) return false;

        std::vector<uint8_t> csoBytes;
        if (!ReadWholeFileBytes(inputPath.c_str(), csoBytes) || csoBytes.empty()) {
            outErr = "读取 .cso 镜像失败: " + inputPath;
            return false;
        }
        std::vector<uint8_t> isoBytes;
        std::string cerr;
        if (!DecompressCsoBuffer(csoBytes.data(), csoBytes.size(), isoBytes, 192u * 1024u * 1024u, &cerr) ||
            isoBytes.empty()) {
            outErr = ".cso 解压失败: " + (cerr.empty() ? "格式损坏" : cerr);
            return false;
        }

        uint64_t h = Fnv1a64(inputPath.data(), inputPath.size());
        const uint64_t isz = (uint64_t)isoBytes.size();
        h = Fnv1a64(&isz, sizeof(isz), h);
        h = Fnv1a64(isoBytes.data(), std::min<size_t>(isoBytes.size(), 512u), h);
        char hex[20];
        std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);

        std::string safeName = SanitizeCacheBasename(inputPath);
        const size_t dot = safeName.rfind('.');
        if (dot != std::string::npos) safeName = safeName.substr(0, dot) + ".iso";
        else safeName += ".iso";
        const std::string dstPath = subDir + "/" + hex + "_" + safeName;

        FILE* fp = FileOpenUTF8(dstPath.c_str(), "wb");
        if (!fp) {
            outErr = "无法写入 .cso 解压缓存文件";
            return false;
        }
        const size_t wr = std::fwrite(isoBytes.data(), 1, isoBytes.size(), fp);
        std::fclose(fp);
        if (wr != isoBytes.size()) {
            outErr = ".cso 缓存写入不完整";
            return false;
        }
        outRomPath = dstPath;
        outCoreId = DetectDiscCoreFromImage(isoBytes.data(), isoBytes.size());
        return true;
    }

    // R1864: 原生 .chd (MAME CHD v5) 压缩光盘容器解压直读与自动核心嗅探
    if (IsChdPath(inputPath.c_str())) {
        std::string subDir;
        if (!EnsureZipCacheDir(cacheDir, subDir, outErr)) return false;

        constexpr uint64_t kMaxChdFileBytes = 256ull * 1024ull * 1024ull;
        std::error_code szEc;
        const std::u8string u8in(reinterpret_cast<const char8_t*>(inputPath.data()), inputPath.size());
        const uint64_t fileSz = std::filesystem::file_size(std::filesystem::path(u8in), szEc);
        if (!szEc && fileSz > kMaxChdFileBytes) {
            outErr = ".chd 光盘镜像超过 256MB 单文件安全上限";
            return false;
        }
        std::vector<uint8_t> chdBytes;
        if (!ReadWholeFileBytes(inputPath.c_str(), chdBytes) || chdBytes.empty()) {
            outErr = "读取 .chd 镜像失败: " + inputPath;
            return false;
        }
        std::vector<uint8_t> isoBytes;
        std::string chdErr;
        if (!DecompressChdV5Buffer(chdBytes.data(), chdBytes.size(), isoBytes, true, 192u * 1024u * 1024u, &chdErr) ||
            isoBytes.empty()) {
            outErr = ".chd 解压失败: " + (chdErr.empty() ? "格式不支持或损坏" : chdErr);
            return false;
        }

        uint64_t h = Fnv1a64(inputPath.data(), inputPath.size());
        const uint64_t isz = (uint64_t)isoBytes.size();
        h = Fnv1a64(&isz, sizeof(isz), h);
        h = Fnv1a64(isoBytes.data(), std::min<size_t>(isoBytes.size(), 512u), h);
        char hex[20];
        std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);

        std::string safeName = SanitizeCacheBasename(inputPath);
        const size_t dot = safeName.rfind('.');
        if (dot != std::string::npos) safeName = safeName.substr(0, dot) + ".iso";
        else safeName += ".iso";
        const std::string dstPath = subDir + "/" + hex + "_" + safeName;

        FILE* fp = FileOpenUTF8(dstPath.c_str(), "wb");
        if (!fp) {
            outErr = "无法写入 .chd 解压缓存文件";
            return false;
        }
        const size_t wr = std::fwrite(isoBytes.data(), 1, isoBytes.size(), fp);
        std::fclose(fp);
        if (wr != isoBytes.size()) {
            outErr = ".chd 缓存写入不完整";
            return false;
        }
        outRomPath = dstPath;
        outCoreId = DetectDiscCoreFromImage(isoBytes.data(), isoBytes.size());
        return true;
    }

    // 直接 .cia：检测是否为 GBA 虚拟主机（VC）封装并自动剥壳提取内嵌 .gba；原生 3DS .cia 则明确拒绝
    if (IsCiaPath(inputPath.c_str())) {
        std::string subDir;
        if (!EnsureZipCacheDir(cacheDir, subDir, outErr)) return false;

        // GBA-VC .cia 上限 48 MB（GBA 卡带最大 32 MB）；超 64 MB 必为原生 3DS 包，直接快拒防手机 OOM
        constexpr uint64_t kMaxCiaVcBytes = 64ull * 1024ull * 1024ull;
        std::error_code szEc;
        const std::u8string u8in(reinterpret_cast<const char8_t*>(inputPath.data()), inputPath.size());
        const uint64_t fileSz = std::filesystem::file_size(std::filesystem::path(u8in), szEc);
        if (!szEc && fileSz > kMaxCiaVcBytes) {
            outErr = "该 .cia 为原生 3DS 游戏安装包（非 GBA 虚拟主机 VC），当前模拟器暂不支持 3DS 核心";
            return false;
        }

        std::vector<uint8_t> ciaBytes;
        if (!ReadWholeFileBytes(inputPath.c_str(), ciaBytes) || ciaBytes.empty()) {
            outErr = "无法打开 CIA 文件: " + inputPath;
            return false;
        }
        std::vector<uint8_t> gbaBytes;
        if (!ExtractGbaFromCiaBuffer(ciaBytes.data(), ciaBytes.size(), gbaBytes)) {
            outErr = "该 .cia 为原生 3DS 游戏安装包（非 GBA 虚拟主机 VC），当前模拟器暂不支持 3DS 核心";
            return false;
        }

        uint64_t h = Fnv1a64(inputPath.data(), inputPath.size());
        const uint64_t gsz = (uint64_t)gbaBytes.size();
        h = Fnv1a64(&gsz, sizeof(gsz), h);
        h = Fnv1a64(gbaBytes.data(), std::min<size_t>(gbaBytes.size(), 512u), h);
        char hex[20];
        std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);

        const std::string safeName = ReplaceExtWithGba(SanitizeCacheBasename(inputPath));
        const std::string dstPath = subDir + "/" + hex + "_" + safeName;

        FILE* fp = FileOpenUTF8(dstPath.c_str(), "wb");
        if (!fp) {
            outErr = "无法写入 GBA-VC 解包缓存文件";
            return false;
        }
        const size_t wr = std::fwrite(gbaBytes.data(), 1, gbaBytes.size(), fp);
        std::fclose(fp);
        if (wr != gbaBytes.size()) {
            outErr = "GBA-VC 缓存写入不完整";
            return false;
        }
        outRomPath = dstPath;
        outCoreId = "gba";
        return true;
    }

    if (!IsZipPath(inputPath.c_str())) {
        char loExt[24] = {};
        if (ExtractLowerExt(inputPath.c_str(), loExt, sizeof(loExt)) && std::strcmp(loExt, ".m3u") == 0) {
            std::vector<std::string> discs;
            if (!ParseM3uPlaylist(inputPath.c_str(), discs, outErr) || discs.empty()) return false;
            return ResolvePlaylistDisc(discs[0], cacheDir, outRomPath, outCoreId, outErr);
        }
        outRomPath = inputPath;
        outCoreId = CoreForPath(inputPath.c_str());
        // R1868: 光盘镜像（.cue / .iso）按头指纹自动嗅探 PS1 / Saturn / Mega-CD，避免土星 .cue/.iso 被一律误分至 psx
        if (loExt[0] &&
            (std::strcmp(loExt, ".cue") == 0 || std::strcmp(loExt, ".iso") == 0)) {
            std::string probePath = inputPath;
            if (std::strcmp(loExt, ".cue") == 0) {
                std::string binP, cueE;
                if (Psx::ParseCuePrimaryFile(inputPath.c_str(), binP, cueE)) probePath = binP;
            }
            if (FILE* pf = FileOpenUTF8(probePath.c_str(), "rb")) {
                std::vector<uint8_t> head(0x12000u);
                const size_t got = std::fread(head.data(), 1, head.size(), pf);
                std::fclose(pf);
                if (got >= 32u) outCoreId = DetectDiscCoreFromImage(head.data(), got);
            }
        }
        return true;
    }

    std::string subDir;
    if (!EnsureZipCacheDir(cacheDir, subDir, outErr)) return false;

    std::vector<uint8_t> zipBytes;
    if (!ReadWholeFileBytes(inputPath.c_str(), zipBytes) || zipBytes.empty()) {
        outErr = "无法读取 ZIP 文件: " + inputPath;
        return false;
    }

    ZipArchive arc;
    if (!ZipOpen(zipBytes.data(), zipBytes.size(), arc) || !arc.ok) {
        outErr = "ZIP 解析失败: " + (arc.err.empty() ? "格式损坏" : arc.err);
        return false;
    }

    // 挑选最佳已知 ROM 条目：优先直接卡带（非 .cia），其次内嵌 .cia（如 GBA-VC），同级取体积最大
    constexpr uint32_t kMaxRomBytes = 128u * 1024u * 1024u;
    const ZipEntry* bestDirect = nullptr;
    const ZipEntry* bestCia = nullptr;
    for (size_t i = 0; i < arc.entries.size(); ++i) {
        const ZipEntry& e = arc.entries[i];
        if (IsIgnoredArchiveEntry(e.name)) continue;
        if (e.uncompSize == 0 || e.uncompSize > kMaxRomBytes) continue;
        if (IsCiaPath(e.name.c_str())) {
            if (!bestCia || e.uncompSize > bestCia->uncompSize) bestCia = &e;
            continue;
        }
        if (!IsKnownRomExt(e.name.c_str())) continue;
        if (!bestDirect || e.uncompSize > bestDirect->uncompSize) bestDirect = &e;
    }
    const ZipEntry* best = bestDirect ? bestDirect : bestCia;

    if (!best) {
        outErr = "ZIP 内未找到支持的 ROM 文件";
        return false;
    }

    std::vector<uint8_t> romBytes;
    std::string zerr;
    if (!ZipExtract(zipBytes.data(), zipBytes.size(), *best, romBytes, &zerr) || romBytes.empty()) {
        outErr = "ZIP 解压失败: " + (zerr.empty() ? best->name : zerr);
        return false;
    }

    const bool fromCia = IsCiaPath(best->name.c_str());
    if (fromCia) {
        std::vector<uint8_t> gbaBytes;
        if (!ExtractGbaFromCiaBuffer(romBytes.data(), romBytes.size(), gbaBytes)) {
            outErr = "ZIP 内的 .cia 为原生 3DS 游戏安装包（非 GBA 虚拟主机 VC），当前模拟器暂不支持 3DS 核心";
            return false;
        }
        romBytes.swap(gbaBytes);
    }

    // 用源路径 + 条目名 + 大小 + CRC 生成唯一前缀，杜绝不同 ZIP 同名 ROM 互相覆盖
    uint64_t h = Fnv1a64(inputPath.data(), inputPath.size());
    h = Fnv1a64(best->name.data(), best->name.size(), h);
    h = Fnv1a64(&best->crc32, sizeof(best->crc32), h);
    h = Fnv1a64(&best->uncompSize, sizeof(best->uncompSize), h);
    char hex[20];
    std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);

    std::string safeName = SanitizeCacheBasename(best->name);
    if (fromCia) safeName = ReplaceExtWithGba(safeName);
    const std::string dstPath = subDir + "/" + hex + "_" + safeName;

    FILE* fp = FileOpenUTF8(dstPath.c_str(), "wb");
    if (!fp) {
        outErr = "无法写入解压缓存文件";
        return false;
    }
    const size_t wr = std::fwrite(romBytes.data(), 1, romBytes.size(), fp);
    std::fclose(fp);
    if (wr != romBytes.size()) {
        outErr = "ZIP 缓存写入不完整";
        return false;
    }

    outRomPath = dstPath;
    outCoreId = fromCia ? std::string("gba") : std::string(CoreForPath(best->name.c_str()));
    return true;
}

LayoutResult ComputeLayout(int viewW, int viewH,
                           int w0, int h0,
                           bool hasS1, int w1, int h1,
                           int layoutMode,
                           float padScale,
                           float zoom)
{
    LayoutResult res;
    if (viewW <= 0 || viewH <= 0 || w0 <= 0 || h0 <= 0) return res;

    const bool validS1 = hasS1 && (w1 > 0) && (h1 > 0);
    const bool showTop = (layoutMode != 2);
    const bool showBot = (layoutMode != 1) && validS1;
    // 若单屏核被切到"仅下屏"，回退显示主屏避免黑屏
    const bool effTop = showTop || !showBot;
    const bool effBot = showBot;

    // R1848: 当双屏同宽高比但内部分辨率不同（例如 NDS 2x/3x 高清 3D 屏 + 1x 2D 屏），
    //        按逻辑尺寸对齐，100% 保持 NDS 对称双屏几何与原位置零漂移，同时保留各自 srcW/srcH 供真高清纹理上传。
    const bool sameAspectDiffScale = validS1 && (w0 != w1 || h0 != h1) &&
                                     ((int64_t)w0 * (int64_t)h1 == (int64_t)w1 * (int64_t)h0);
    // 纹理倍率不能改变逻辑屏幕大小。两屏同为 6x 时若直接取纹理尺寸，
    // 最小缩放和整数缩放都会把画面裁出视口。单屏核继续用自身分辨率。
    const auto ndsSize = [](int w, int h) {
        return w >= 256 && w <= 256 * kNdsMaxHdScale && w % 256 == 0 && h == 192 * (w / 256);
    };
    res.ndsHd = validS1 && (w0 > 256 || w1 > 256) && ndsSize(w0, h0) && ndsSize(w1, h1);
    const int lw0 = res.ndsHd ? 256 : (sameAspectDiffScale ? std::min(w0, w1) : w0);
    const int lh0 = res.ndsHd ? 192 : (sameAspectDiffScale ? std::min(h0, h1) : h0);
    const int lw1 = (res.ndsHd || sameAspectDiffScale) ? lw0 : w1;
    const int lh1 = (res.ndsHd || sameAspectDiffScale) ? lh0 : h1;

    res.sideBySide = (effTop && effBot && viewW > viewH);
    if (res.sideBySide) {
        res.totalH = (lh0 > lh1) ? lh0 : lh1;
        res.totalW = lw0 + lw1;
    } else {
        res.totalH = (effTop ? lh0 : 0) + (effBot ? lh1 : 0);
        res.totalW = effTop ? lw0 : lw1;
    }
    if (res.totalW <= 0 || res.totalH <= 0) return res;

    if (padScale < 0.6f) padScale = 0.6f;
    if (padScale > 1.6f) padScale = 1.6f;

    const bool isLandscape = (viewW > viewH);
    int usableW = viewW;
    int usableH = viewH;
    int topSafe = 0;

    if (isLandscape) {
        // R1807/R1809: 现代横屏掌机满幅布局 —— 十字键与 ABXY 移至左右握持边栏，
        //   画面占据中央 ~69% 宽 × ~86% 高，左右给 D-Pad / Y 键留足零接触呼吸间隙。
        const float sideRatio = 0.140f + 0.015f * padScale;   // 14.9%..16.4% 每侧握持区
        usableW = (int)((float)viewW * (1.0f - 2.0f * sideRatio));
        if (usableW < viewW / 2) usableW = viewW / 2;
        topSafe = (int)((float)viewH * 0.055f);               // 顶部胶囊 HUD 安全留白
        const int botSafe = (int)((float)viewH * 0.085f);     // 底部 SEL/START + 手势条安全留白
        usableH = viewH - topSafe - botSafe;
        if (usableH < viewH / 2) usableH = viewH / 2;
    } else {
        // 竖屏经典掌机排布：上屏画面区 + 底部虚拟按键操作甲板
        const float padBandRatio = 0.26f + 0.12f * padScale;
        topSafe = (int)((float)viewH * 0.040f);
        usableH = (int)((float)viewH * (1.0f - padBandRatio)) - topSafe;
        if (usableH < viewH / 2) usableH = viewH / 2;
    }
    if (usableW < 1) usableW = 1;
    if (usableH < 1) usableH = 1;
    res.usableH = usableH;

    float sc = (float)usableW / (float)res.totalW;
    const float scY = (float)usableH / (float)res.totalH;
    if (scY < sc) sc = scY;
    if (sc < 0.5f) sc = 0.5f;

    if (zoom < 0.5f) zoom = 0.5f;
    if (zoom > 3.0f) zoom = 3.0f;
    sc *= zoom;
    res.scale = sc;

    const int drawH = (int)((float)res.totalH * sc);
    int oy = topSafe + (usableH - drawH) / 2;
    if (oy < 0) oy = 0;

    int oxCursor = 0;
    if (res.sideBySide) {
        const int totalDrawW = (int)((float)(lw0 + lw1) * sc);
        oxCursor = (viewW - totalDrawW) / 2;
    }

    auto place = [&](int idx, int lw, int lh, int sw, int sh) {
        const int cw = (int)((float)lw * sc);
        const int ch = (int)((float)lh * sc);
        int ox = 0;
        int by = 0;
        if (res.sideBySide) {
            ox = oxCursor;
            by = topSafe + (usableH - ch) / 2;
            if (by < 0) by = 0;
            oxCursor += cw;
        } else {
            ox = (viewW - cw) / 2;
            by = oy;
            oy += ch;
        }
        res.geom[idx].x = ox;
        res.geom[idx].y = by;
        res.geom[idx].w = cw;
        res.geom[idx].h = ch;
        res.geom[idx].srcW = sw;
        res.geom[idx].srcH = sh;
        res.geom[idx].visible = (cw > 0 && ch > 0);
    };

    if (effTop) place(0, lw0, lh0, w0, h0);
    if (effBot) place(1, lw1, lh1, w1, h1);
    return res;
}

LayoutResult ComputeLayoutEx(int viewW, int viewH,
                             int w0, int h0,
                             bool hasS1, int w1, int h1,
                             int layoutMode,
                             float padScale,
                             float zoom,
                             const CustomScreenConfig& custom)
{
    LayoutResult res = ComputeLayout(viewW, viewH, w0, h0, hasS1, w1, h1, layoutMode, padScale, zoom);
    if (viewW <= 0 || viewH <= 0) return res;

    // 0) R1840: 整数缩放（1x/2x/3x... 像素级无闪烁）或自定义屏幕宽高比（4:3 / 16:9 / 铺满），
    //    仅在未手动覆盖自由位置且开启对应选项时生效；默认 (integerScale=false, aspectMode=0) 零改动。
    const bool anyCustomSlot = (res.geom[0].visible && custom.slot[0].enabled) ||
                               (res.geom[1].visible && custom.slot[1].enabled);
    if (!anyCustomSlot && res.totalW > 0 && res.totalH > 0) {
        const bool isLandscape = (viewW > viewH);
        float ps = padScale;
        if (ps < 0.6f) ps = 0.6f;
        if (ps > 1.6f) ps = 1.6f;
        int usableW = viewW;
        int topSafe = 0;
        if (isLandscape) {
            const float sideRatio = 0.140f + 0.015f * ps;
            usableW = (int)((float)viewW * (1.0f - 2.0f * sideRatio));
            if (usableW < viewW / 2) usableW = viewW / 2;
            topSafe = (int)((float)viewH * 0.055f);
        } else {
            topSafe = (int)((float)viewH * 0.040f);
        }
        const int usableH = (res.usableH > 0) ? res.usableH : viewH;

        if (custom.integerScale) {
            const int kx = usableW / res.totalW;
            const int ky = usableH / res.totalH;
            int k = (kx < ky) ? kx : ky;
            if (k < 1) k = 1;
            res.scale = (float)k;
            const int drawW = res.totalW * k;
            const int drawH = res.totalH * k;
            int oy = topSafe + (usableH - drawH) / 2;
            if (oy < 0) oy = 0;
            int oxCur = (viewW - drawW) / 2;
            if (oxCur < 0) oxCur = 0;
            const bool sameAspectDiff = hasS1 && w1 > 0 && h1 > 0 && (w0 != w1 || h0 != h1) &&
                                        ((int64_t)w0 * (int64_t)h1 == (int64_t)w1 * (int64_t)h0);
            const int logW = sameAspectDiff ? (w0 < w1 ? w0 : w1) : 0;
            const int logH = sameAspectDiff ? (h0 < h1 ? h0 : h1) : 0;
            for (int i = 0; i < 2; ++i) {
                if (!res.geom[i].visible) continue;
                const int lw = res.ndsHd ? 256 : (sameAspectDiff ? logW : res.geom[i].srcW);
                const int lh = res.ndsHd ? 192 : (sameAspectDiff ? logH : res.geom[i].srcH);
                const int cw = lw * k;
                const int ch = lh * k;
                res.geom[i].w = cw;
                res.geom[i].h = ch;
                if (res.sideBySide) {
                    res.geom[i].x = oxCur;
                    res.geom[i].y = topSafe + (usableH - ch) / 2;
                    if (res.geom[i].y < 0) res.geom[i].y = 0;
                    oxCur += cw;
                } else {
                    res.geom[i].x = (viewW - cw) / 2;
                    if (res.geom[i].x < 0) res.geom[i].x = 0;
                    res.geom[i].y = oy;
                    oy += ch;
                }
            }
        } else if (custom.aspectMode >= 1 && custom.aspectMode <= 3) {
            const int visCnt = (res.geom[0].visible ? 1 : 0) + (res.geom[1].visible ? 1 : 0);
            const int boxW = (res.sideBySide && visCnt == 2) ? (usableW / 2) : usableW;
            const int boxH = (!res.sideBySide && visCnt == 2) ? (usableH / 2) : usableH;
            int cw = boxW;
            int ch = boxH;
            if (custom.aspectMode == 1 || custom.aspectMode == 2) {
                const float targetAr = (custom.aspectMode == 1) ? (4.0f / 3.0f) : (16.0f / 9.0f);
                if ((float)boxW / (float)std::max(1, boxH) > targetAr) {
                    ch = boxH;
                    cw = (int)std::lround((float)ch * targetAr);
                } else {
                    cw = boxW;
                    ch = (int)std::lround((float)cw / targetAr);
                }
            }
            if (cw > boxW) cw = boxW;
            if (ch > boxH) ch = boxH;
            if (cw < 48) cw = std::min(viewW, 48);
            if (ch < 36) ch = std::min(viewH, 36);
            int oxCur = (viewW - cw * (res.sideBySide && visCnt == 2 ? 2 : 1)) / 2;
            int oyCur = topSafe + (usableH - ch * (!res.sideBySide && visCnt == 2 ? 2 : 1)) / 2;
            if (oxCur < 0) oxCur = 0;
            if (oyCur < 0) oyCur = 0;
            for (int i = 0; i < 2; ++i) {
                if (!res.geom[i].visible) continue;
                res.geom[i].w = cw;
                res.geom[i].h = ch;
                if (res.sideBySide && visCnt == 2) {
                    res.geom[i].x = oxCur;
                    res.geom[i].y = topSafe + (usableH - ch) / 2;
                    if (res.geom[i].y < 0) res.geom[i].y = 0;
                    oxCur += cw;
                } else {
                    res.geom[i].x = (viewW - cw) / 2;
                    if (res.geom[i].x < 0) res.geom[i].x = 0;
                    res.geom[i].y = oyCur;
                    oyCur += ch;
                }
            }
        }
    }

    // 1) 应用各屏自由中心与相对「推荐大小」的倍率缩放（严格保持原宽高比平角直角矩形，防越界拖丢）
    for (int i = 0; i < 2; i++) {
        if (!res.geom[i].visible) continue;
        const CustomScreenSlot& cs = custom.slot[i];
        if (!cs.enabled) continue;

        float sc = cs.scale;
        if (sc < 0.35f) sc = 0.35f;
        if (sc > 2.20f) sc = 2.20f;

        const int srcW = res.geom[i].srcW;
        const int srcH = res.geom[i].srcH;
        if (srcW <= 0 || srcH <= 0) continue;

        // 基于推荐尺寸缩放，且严格限制不超过整个视口，保持原始比例绝不拉伸变形
        float newW = (float)res.geom[i].w * sc;
        float newH = (float)res.geom[i].h * sc;
        const float fitMax = std::min((float)viewW / std::max(1.0f, newW),
                                      (float)viewH / std::max(1.0f, newH));
        if (fitMax < 1.0f) {
            newW *= fitMax;
            newH *= fitMax;
        }
        // 按原始宽高比精确回算，防止多次舍入漂移
        const float effScale = std::min(newW / (float)srcW, newH / (float)srcH);
        int rw = (int)std::lround((float)srcW * effScale);
        int rh = (int)std::lround((float)srcH * effScale);
        if (rw < 48) rw = std::min(viewW, 48);
        if (rh < 36) rh = std::min(viewH, 36);

        float ncx = cs.cx;
        float ncy = cs.cy;
        if (ncx < 0.02f) ncx = 0.02f;
        if (ncx > 0.98f) ncx = 0.98f;
        if (ncy < 0.02f) ncy = 0.02f;
        if (ncy > 0.98f) ncy = 0.98f;

        int rx = (int)std::lround(ncx * (float)viewW - (float)rw * 0.5f);
        int ry = (int)std::lround(ncy * (float)viewH - (float)rh * 0.5f);
        if (rx < 0) rx = 0;
        if (ry < 0) ry = 0;
        if (rx + rw > viewW) rx = viewW - rw;
        if (ry + rh > viewH) ry = viewH - rh;
        if (rx < 0) rx = 0;
        if (ry < 0) ry = 0;

        res.geom[i].x = rx;
        res.geom[i].y = ry;
        res.geom[i].w = rw;
        res.geom[i].h = rh;
    }

    // 2) 一键交换上下屏：当双屏均可见时交换两者在屏幕上的矩形槽位（保留各自 srcW/srcH）
    if (custom.swapScreens && res.geom[0].visible && res.geom[1].visible) {
        std::swap(res.geom[0].x, res.geom[1].x);
        std::swap(res.geom[0].y, res.geom[1].y);
        std::swap(res.geom[0].w, res.geom[1].w);
        std::swap(res.geom[0].h, res.geom[1].h);
    }

    return res;
}

BlitClip ClipBlitRowSpan(int ox, int cw, int py0, int py1, int bufW, int bufH)
{
    BlitClip c;
    if (cw <= 0 || py1 <= py0 || bufW <= 0 || bufH <= 0) return c;
    int x0 = ox;
    int x1 = ox + cw;
    if (x0 < 0) x0 = 0;
    if (x1 > bufW) x1 = bufW;
    int y0 = py0;
    int y1 = py1;
    if (y0 < 0) y0 = 0;
    if (y1 > bufH) y1 = bufH;
    if (x0 >= x1 || y0 >= y1) return c;
    c.dstX0 = x0;
    c.dstX1 = x1;
    c.dstY0 = y0;
    c.dstY1 = y1;
    return c;
}

bool MapTouchToScreen(const LayoutResult& layout,
                      int vx, int vy,
                      float calScaleX, float calScaleY,
                      int calOfsX, int calOfsY,
                      int& outX, int& outY)
{
    const ScreenRect& g0 = layout.geom[0];
    const ScreenRect& g1 = layout.geom[1];
    if (!g0.visible && !g1.visible) return false;

    const float sx = (calScaleX > 0.1f) ? calScaleX : 1.0f;
    const float sy = (calScaleY > 0.1f) ? calScaleY : 1.0f;

    auto mapRect = [&](const ScreenRect& g, int px, int py, int& ox, int& oy) -> bool {
        if (!g.visible || g.w <= 0 || g.h <= 0 || g.srcW <= 0 || g.srcH <= 0) return false;
        if (px < g.x || px >= g.x + g.w || py < g.y || py >= g.y + g.h) return false;
        const float relX = (float)(px - g.x) * sx + (float)calOfsX;
        const float relY = (float)(py - g.y) * sy + (float)calOfsY;
        // 只在双屏 NDS 高清布局中折回逻辑坐标，含仅下屏、换屏和自由布局。
        const int touchW = layout.ndsHd ? 256 : g.srcW;
        const int touchH = layout.ndsHd ? 192 : g.srcH;
        int ex = (int)std::floor(relX * (float)touchW / (float)g.w);
        int ey = (int)std::floor(relY * (float)touchH / (float)g.h);
        if (ex < 0) ex = 0;
        if (ey < 0) ey = 0;
        if (ex >= touchW) ex = touchW - 1;
        if (ey >= touchH) ey = touchH - 1;
        ox = ex;
        oy = ey;
        return true;
    };

    // 优先命中下屏（无论竖屏、横屏左右并排或仅下屏模式）
    if (g1.visible) {
        if (mapRect(g1, vx, vy, outX, outY)) return true;
        // 竖屏上下叠放兼容（R213）：部分界面画在上半区但逻辑输入归下屏，落入上屏时镜像映射到底屏坐标系
        if (g0.visible && !layout.sideBySide) {
            if (mapRect(g0, vx, vy, outX, outY)) return true;
        }
        return false;
    }

    // 仅上屏可见（如仅上屏布局或单屏核）
    return mapRect(g0, vx, vy, outX, outY);
}

PacerStep FramePacer::Advance(int64_t nowUs, int64_t periodUs, int64_t maxLagUs)
{
    PacerStep step;
    if (periodUs <= 0) periodUs = 16683;
    if (maxLagUs < periodUs) maxLagUs = periodUs;

    if (!initialized) {
        initialized = true;
        nextUs = nowUs + periodUs;
        step.sleepUs = periodUs;
        return step;
    }

    nextUs += periodUs;
    if (nowUs <= nextUs) {
        step.sleepUs = nextUs - nowUs;
        return step;
    }

    step.late = true;
    if (nowUs - nextUs > maxLagUs) {
        nextUs = nowUs;
        step.resynced = true;
    }
    step.sleepUs = 0;
    return step;
}

void SaveCache::Store(std::string data, int64_t nowMs)
{
    bytes = std::move(data);
    stampMs = nowMs;
    valid = true;
}

bool SaveCache::Take(std::string& out, int64_t nowMs, int64_t ttlMs)
{
    if (!HasValid(nowMs, ttlMs)) {
        Invalidate();
        return false;
    }
    out = std::move(bytes);
    bytes.clear();
    valid = false;
    return true;
}

void SaveCache::Invalidate()
{
    bytes.clear();
    stampMs = 0;
    valid = false;
}

bool SaveCache::HasValid(int64_t nowMs, int64_t ttlMs) const
{
    if (!valid) return false;
    if (nowMs < stampMs) return false;
    return (nowMs - stampMs) <= ttlMs;
}

int ClampShaderMode(int mode)
{
    if (mode < 0) return SHADER_NEAREST;
    if (mode >= SHADER_COUNT) return SHADER_SOFTWARE;
    return mode;
}

bool ShaderUsesLinearFilter(int mode)
{
    const int m = ClampShaderMode(mode);
    return (m == SHADER_SHARP_BILINEAR || m == SHADER_CRT ||
            m == SHADER_VIBRANT || m == SHADER_GBA_COLOR);
}

const char* ShaderModeName(int mode)
{
    switch (ClampShaderMode(mode)) {
        case SHADER_NEAREST:        return "nearest";
        case SHADER_SHARP_BILINEAR: return "sharp-bilinear";
        case SHADER_CRT:            return "crt";
        case SHADER_LCD:            return "lcd";
        case SHADER_VIBRANT:        return "vibrant";
        case SHADER_XBRZ:           return "xbrz-smooth";
        case SHADER_GBA_COLOR:      return "gba-color";
        default:                    return "software";
    }
}

int ClampGbPaletteMode(int mode)
{
    if (mode < 0) return GB_PAL_OFF;
    if (mode >= GB_PAL_COUNT) return GB_PAL_OFF;
    return mode;
}

int ClampFrameSkipMode(int mode)
{
    if (mode < 0) return FSKIP_OFF;
    if (mode >= FSKIP_COUNT) return FSKIP_OFF;
    return mode;
}

bool FrameSkipper::ShouldPresent(int mode, bool lastFrameLate)
{
    const int m = ClampFrameSkipMode(mode);
    if (m == FSKIP_OFF) {
        autoSkipStreak = 0;
        return true;
    }
    if (m == FSKIP_AUTO) {
        if (lastFrameLate && autoSkipStreak < 2) {
            autoSkipStreak++;
            return false;
        }
        autoSkipStreak = 0;
        return true;
    }
    const int stride = (m == FSKIP_FIXED_1) ? 2 : 3;
    const bool show = (counter % stride) == 0;
    counter = (counter + 1) % stride;
    return show;
}

QuadNdc ComputeQuadNdc(const ScreenRect& r, int viewW, int viewH)
{
    QuadNdc q;
    if (!r.visible || r.w <= 0 || r.h <= 0 || viewW <= 0 || viewH <= 0) return q;
    const float fw = (float)viewW;
    const float fh = (float)viewH;
    q.x0 = 2.0f * (float)r.x / fw - 1.0f;
    q.x1 = 2.0f * (float)(r.x + r.w) / fw - 1.0f;
    // OpenGL Y 轴朝上：顶边 yTop > 底边 yBot
    q.y1 = 1.0f - 2.0f * (float)r.y / fh;
    q.y0 = 1.0f - 2.0f * (float)(r.y + r.h) / fh;
    q.valid = true;
    return q;
}

uint64_t BatteryHash64(const uint8_t* data, size_t size)
{
    if (!data || size == 0u) return 0u;
    return Fnv1a64(data, size);
}

bool IsAllSameByte(const uint8_t* data, size_t size)
{
    if (!data || size == 0u) return true;
    const uint8_t first = data[0];
    for (size_t i = 1u; i < size; i++) {
        if (data[i] != first) return false;
    }
    return true;
}

std::string BatterySavePath(const std::string& stateDir,
                            const std::string& coreId,
                            const std::string& romPath)
{
    if (stateDir.empty() || coreId.empty() || romPath.empty()) return std::string();
    std::string dir = stateDir;
    while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    if (dir.empty()) return std::string();

    // 结合核名 + 完整源路径计算 FNV-1a 64-bit 指纹，杜绝不同目录下同名 ROM 互覆 .sav
    uint64_t h = Fnv1a64(coreId.data(), coreId.size());
    h = Fnv1a64(romPath.data(), romPath.size(), h);
    char hex[20];
    std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);

    std::string base = SanitizeCacheBasename(romPath);
    const size_t dot = base.find_last_of('.');
    if (dot != std::string::npos && dot > 0) base.resize(dot);
    if (base.size() > 40u) base.resize(40u);
    if (base.empty()) base = "game";

    std::string safeCore;
    for (unsigned char ch : coreId) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) safeCore.push_back((char)ch);
        else if (ch >= 'A' && ch <= 'Z') safeCore.push_back((char)(ch - 'A' + 'a'));
    }
    if (safeCore.empty()) safeCore = "core";

    return dir + "/sram/" + safeCore + "_" + hex + "_" + base + ".sav";
}

bool IsMissingFile(const std::string& path)
{
    if (path.empty()) return false;
    std::error_code ec;
    const std::u8string name(reinterpret_cast<const char8_t*>(path.data()), path.size());
    return std::filesystem::symlink_status(std::filesystem::path(name), ec).type() ==
           std::filesystem::file_type::not_found;
}

bool AtomicWriteFile(const std::string& path, const uint8_t* data, size_t size)
{
    if (path.empty() || path.find('\0') != std::string::npos || (!data && size > 0u)) return false;

    std::error_code ec;
    const std::u8string u8path(reinterpret_cast<const char8_t*>(path.data()), path.size());
    const std::filesystem::path dst(u8path);
    const std::filesystem::path parent = dst.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) return false;
    }

    // Same directory for an atomic replacement. Exclusive creation keeps concurrent
    // writers and any leftover scratch files independent, even across processes.
    static std::atomic<unsigned> serial{0};
    FILE* fp = nullptr;
    std::string tmpPath;
    for (int attempt = 0; attempt < 64; ++attempt) {
        tmpPath = path + ".tmp." + std::to_string(serial.fetch_add(1, std::memory_order_relaxed));
        fp = FileOpenUTF8(tmpPath.c_str(), "wbx");
        if (fp || errno != EEXIST) break;
    }
    if (!fp) return false;
    const size_t wr = (size > 0u) ? std::fwrite(data, 1, size, fp) : 0u;
    const int flRc = std::fflush(fp);
    const int clRc = std::fclose(fp);
    const std::u8string u8tmp(reinterpret_cast<const char8_t*>(tmpPath.data()), tmpPath.size());
    const std::filesystem::path tmp(u8tmp);
    if (wr == size && flRc == 0 && clRc == 0) {
#ifdef _WIN32
        if (MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
#else
        std::filesystem::rename(tmp, dst, ec);
        if (!ec) return true;
#endif
    }
    // Never unlink the previous save to retry a failed rename.
    std::filesystem::remove(tmp, ec);
    return false;
}

bool ReadBinaryFile(const std::string& path, std::vector<uint8_t>& out, size_t maxBytes)
{
    out.clear();
    if (path.empty() || maxBytes == 0u) return false;
    FILE* fp = FileOpenUTF8(path.c_str(), "rb");
    if (!fp) return false;
    if (std::fseek(fp, 0, SEEK_END) != 0) { std::fclose(fp); return false; }
    const long sz = std::ftell(fp);
    if (sz <= 0 || (size_t)sz > maxBytes) { std::fclose(fp); return false; }
    if (std::fseek(fp, 0, SEEK_SET) != 0) { std::fclose(fp); return false; }
    out.resize((size_t)sz);
    const size_t rd = std::fread(out.data(), 1, (size_t)sz, fp);
    std::fclose(fp);
    if (rd != (size_t)sz) {
        out.clear();
        return false;
    }
    return true;
}

bool WriteFixedBatteryFile(const std::string& path, const uint8_t* data, size_t size)
{
    if (path.empty() || !data || !size) return false;
    std::error_code ec;
    const std::u8string name(reinterpret_cast<const char8_t*>(path.data()), path.size());
    const auto previousSize = std::filesystem::file_size(std::filesystem::path(name), ec);
    if (ec) {
        if (ec != std::errc::no_such_file_or_directory || !IsMissingFile(path)) return false;
    } else if (previousSize == 0) {
        return false;  // Existing but invalid. Don't replace it with a blank cartridge.
    } else if (previousSize > size) {
        std::vector<uint8_t> previous;
        if (!ReadBinaryFile(path, previous) || previous.size() != previousSize) return false;
        std::memcpy(previous.data(), data, size);
        return AtomicWriteFile(path, previous.data(), previous.size());
    }
    return AtomicWriteFile(path, data, size);
}

std::string SanitizeImportRomName(const std::string& rawName, const std::string& fallbackExt)
{
    std::string s = rawName;
    // 1) 去除 Android SAF URI 常见前缀（例如 "primary:Download/ROMs/game.nds" 或 "0000-0000:a/b.gba"）
    const size_t slash = s.find_last_of("/\\");
    if (slash != std::string::npos) s = s.substr(slash + 1u);
    const size_t colon = s.find_last_of(':');
    if (colon != std::string::npos) s = s.substr(colon + 1u);

    // 2) 过滤控制字符与文件系统非法字符，同时完整保留合法 UTF-8（含中文卡带名）
    std::string clean;
    clean.reserve(s.size());
    for (unsigned char ch : s) {
        if (ch < 0x20u || ch == 0x7Fu) continue;
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            clean.push_back('_');
        } else {
            clean.push_back((char)ch);
        }
    }

    // 去掉首尾空白与孤立点号（防 "." / ".." / 隐藏文件名穿越）
    while (!clean.empty() && (clean.front() == ' ' || clean.front() == '.')) clean.erase(clean.begin());
    while (!clean.empty() && (clean.back() == ' ' || clean.back() == '.')) clean.pop_back();
    while (clean.find("..") != std::string::npos) {
        const size_t pos = clean.find("..");
        clean.replace(pos, 2u, "_");
    }

    if (clean.empty()) {
        clean = "rom" + (fallbackExt.empty() ? std::string(".bin") : fallbackExt);
    } else if (clean.find('.') == std::string::npos && !fallbackExt.empty()) {
        clean += fallbackExt;
    }

    // 控制字节长度上限（<= 96 字节），保留扩展名避免切核路由失效
    constexpr size_t kMaxLen = 96u;
    if (clean.size() > kMaxLen) {
        const size_t dot = clean.find_last_of('.');
        std::string ext;
        std::string stem = clean;
        if (dot != std::string::npos && dot > 0u && clean.size() - dot <= 16u) {
            ext = clean.substr(dot);
            stem = clean.substr(0u, dot);
        }
        size_t keep = (kMaxLen > ext.size()) ? (kMaxLen - ext.size()) : 1u;
        if (keep > stem.size()) keep = stem.size();
        // 按 UTF-8 字符边界回退，避免截断多字节中文产生乱码
        while (keep > 0u && (((unsigned char)stem[keep] & 0xC0u) == 0x80u)) {
            --keep;
        }
        if (keep == 0u) stem = "rom";
        else stem.resize(keep);
        clean = stem + ext;
    }
    return clean;
}

static bool ContainsI(const std::string& hay, const char* needle)
{
    if (!needle || !*needle) return false;
    std::string h;
    h.reserve(hay.size());
    for (unsigned char c : hay) h.push_back((char)std::tolower(c));
    std::string n;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(needle); *p; ++p) {
        n.push_back((char)std::tolower(*p));
    }
    return h.find(n) != std::string::npos;
}

LoadDiagnosis DiagnoseLoadError(const std::string& rawErr, const std::string& romPath)
{
    LoadDiagnosis d;
    const bool isZip = IsZipPath(romPath.c_str());
    const bool knownExt = IsKnownRomExt(romPath.c_str());
    char ext[32] = {};
    const bool hasExt = ExtractLowerExt(romPath.c_str(), ext, sizeof(ext));

    if (ContainsI(rawErr, "找不到") || ContainsI(rawErr, "不存在") ||
        ContainsI(rawErr, "无法打开") || ContainsI(rawErr, "no such file") ||
        ContainsI(rawErr, "cannot open") || ContainsI(rawErr, "open failed") ||
        ContainsI(rawErr, "empty path")) {
        d.code = "NOT_FOUND";
        d.title = "卡带文件无法访问";
        d.detail = "文件可能已被移动、重命名、清理，或系统收回了旧路径的读取权限。";
        d.hint = "请点「选择文件」重新导入，或用「扫描 ROM 文件夹」一次授权长期免权限打开。";
        return d;
    }

    if ((hasExt && (!std::strcmp(ext, ".3ds") || !std::strcmp(ext, ".cci"))) ||
        ContainsI(rawErr, "3ds")) {
        d.code = "UNSUPPORTED_3DS";
        d.title = "暂不支持任天堂 3DS 游戏";
        d.detail = "检测到原生 3DS 格式（.3ds / .cci / 原生 3DS .cia），当前模拟器聚焦 NDS/GBA 等 18+ 经典主机，暂不含 3DS 核心。";
        d.hint = "说明：GBA 虚拟主机（VC）封装的 .cia 或 .zip 已支持自动解包直玩；原生 3DS 游戏请使用 Citra/Azahar 等专用 3DS 模拟器。";
        return d;
    }

    if ((hasExt && (!std::strcmp(ext, ".nsp") || !std::strcmp(ext, ".xci"))) ||
        ContainsI(rawErr, "switch")) {
        d.code = "UNSUPPORTED_SWITCH";
        d.title = "暂不支持任天堂 Switch 游戏";
        d.detail = "检测到任天堂 Switch 卡带/安装包（.nsp / .xci），当前模拟器暂不含 Switch 核心。";
        d.hint = "请选择 NDS/GBA/SFC/PS1/N64 等受支持的经典主机卡带；Switch 游戏请使用专用 Switch 模拟器。";
        return d;
    }

    if ((hasExt && (!std::strcmp(ext, ".7z") || !std::strcmp(ext, ".rar"))) ||
        ContainsI(rawErr, ".7z") || ContainsI(rawErr, ".rar")) {
        d.code = "ARCHIVE_7Z";
        d.title = ".7z / .rar 压缩包无法读取";
        d.detail = "现已原生支持未加密 LZMA/LZMA2/Copy/Deflate 格式的 .7z 压缩包直读；该文件可能为加密 .7z、不含受支持的卡带（如金手指包）或 .rar 格式。";
        d.hint = "请确认 .7z 未加密且内含真实卡带（如 .nds/.gba），或先在文件管理器解压后再导入。";
        return d;
    }

    if (isZip || ContainsI(rawErr, "zip") || ContainsI(rawErr, "压缩包") ||
        ContainsI(rawErr, "解压") || ContainsI(rawErr, "deflate")) {
        d.code = "ZIP_INVALID";
        d.title = "ZIP 压缩包无法读取";
        d.detail = "压缩包内未找到受支持的 ROM，或压缩包已加密 / 使用了不受支持的压缩算法（如 7z/RAR 改名或密码保护）。";
        d.hint = "请确认压缩包为标准未加密 .zip 且内含真实卡带文件，或在文件管理器解压后再打开。";
        return d;
    }

    if (!romPath.empty() && !knownExt && !isZip) {
        d.code = "UNSUPPORTED_EXT";
        d.title = "暂不支持该文件格式";
        d.detail = "文件缺少可识别的主机扩展名，当前无法自动匹配对应模拟器核心。";
        d.hint = "支持 NDS/GBA/GB/GBC/NES/SFC/MD/PCE/WSC/N64/PS1/SS/CPS/SMS/MSX/ZX/NeoGeo/DOS/J2ME/C64 及 .zip 压缩包。";
        return d;
    }

    if (ContainsI(rawErr, "too small") || ContainsI(rawErr, "corrupt") ||
        ContainsI(rawErr, "header") || ContainsI(rawErr, "invalid") ||
        ContainsI(rawErr, "损坏") || ContainsI(rawErr, "过小") ||
        ContainsI(rawErr, "为空") || ContainsI(rawErr, "bad rom")) {
        d.code = "ROM_CORRUPT";
        d.title = "ROM 文件损坏或不完整";
        d.detail = "核心读取时发现卡带文件头异常、体积不足或数据校验未通过。";
        d.hint = "请确认 ROM 已完整下载未截断，重新拷贝后再试。";
        return d;
    }

    d.code = "LOAD_FAILED";
    d.title = "卡带装载失败";
    d.detail = rawErr.empty() ? "模拟器核心未能装载该文件。" : ("核心返回：" + rawErr);
    d.hint = "可尝试重新选择该文件，或通过「扫描 ROM 文件夹」重新导入后再启动。";
    return d;
}

static int HexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static std::string PercentDecode(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (size_t i = 0u; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2u < in.size()) {
            const int hi = HexVal(in[i + 1u]);
            const int lo = HexVal(in[i + 2u]);
            if (hi >= 0 && lo >= 0) {
                const unsigned char b = (unsigned char)((hi << 4) | lo);
                if (b != 0u) out.push_back((char)b);
                i += 2u;
                continue;
            }
        }
        out.push_back(in[i]);
    }
    return out;
}

ParsedIntentUri ParseOpenIntentUri(const std::string& uriStr)
{
    ParsedIntentUri out;
    if (uriStr.empty()) return out;

    // 大小写无关前缀检测
    std::string lowPrefix;
    const size_t pLen = std::min<size_t>(uriStr.size(), 12u);
    lowPrefix.reserve(pLen);
    for (size_t i = 0u; i < pLen; ++i) {
        lowPrefix.push_back((char)std::tolower((unsigned char)uriStr[i]));
    }

    if (lowPrefix.rfind("content://", 0u) == 0u) {
        if (uriStr.size() > 10u) {
            out.kind = INTENT_URI_CONTENT;
            out.decodedPath = uriStr;
        }
        return out;
    }

    if (lowPrefix.rfind("file://", 0u) == 0u) {
        std::string rest = uriStr.substr(7u);
        const size_t q = rest.find_first_of("?#");
        if (q != std::string::npos) rest.resize(q);
        rest = PercentDecode(rest);
        if (!rest.empty() && rest[0] == '/') {
            out.kind = INTENT_URI_FILE;
            out.decodedPath = rest;
        }
        return out;
    }

    // 拒绝任何其它网络或未知 URI 协议（http/https/javascript/intent 等）
    if (uriStr.find("://") != std::string::npos || uriStr.find(':') != std::string::npos) {
        return out;
    }

    if (uriStr[0] == '/') {
        out.kind = INTENT_URI_FILE;
        out.decodedPath = uriStr;
    }
    return out;
}

CorePadSpec PadSpecForCore(const char* coreId)
{
    CorePadSpec s;
    if (!coreId || !*coreId) return s;

    std::string id;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(coreId); *p; ++p) {
        id.push_back((char)std::tolower(*p));
    }

    if (id == "nds") {
        // NDS 保持完整 9 实体与原默认键位标签
        return s;
    }
    if (id == "gba") {
        s.showX = false;
        s.showY = false;
        return s;
    }
    if (id == "gb" || id == "gbc" || id == "nes") {
        s.showX = false;
        s.showY = false;
        s.showL = false;
        s.showR = false;
        return s;
    }
    if (id == "pce") {
        s.showX = false;
        s.showY = false;
        s.showL = false;
        s.showR = false;
        s.labelA = "I";
        s.labelB = "II";
        s.labelSelect = "SEL";
        s.labelStart = "RUN";
        return s;
    }
    if (id == "sms" || id == "gg") {
        s.showX = false;
        s.showY = false;
        s.showL = false;
        s.showR = false;
        s.showSelect = false;
        s.labelA = "1";
        s.labelB = "2";
        return s;
    }
    if (id == "psx" || id == "ps1") {
        s.suggestStick = true;
        s.labelA = "O";
        s.labelB = "X";
        s.labelX = "T";
        s.labelY = "S";
        s.labelL = "L1";
        s.labelR = "R1";
        return s;
    }
    if (id == "n64") {
        s.suggestStick = true;
        s.showSelect = false;
        s.labelX = "C+";
        s.labelY = "C-";
        s.labelL = "Z";
        s.labelR = "R";
        return s;
    }
    if (id == "md") {
        // 世嘉 MD 6 键：A/B/C(X)/X(Y)/Y(L)/Z(R)
        s.showSelect = false;
        s.labelA = "B";
        s.labelB = "A";
        s.labelX = "C";
        s.labelY = "X";
        s.labelL = "Y";
        s.labelR = "Z";
        return s;
    }
    if (id == "cps1" || id == "cps2") {
        s.labelA = "LP";
        s.labelB = "LK";
        s.labelX = "HP";
        s.labelY = "HK";
        s.labelL = "MP";
        s.labelR = "MK";
        s.labelSelect = "COIN";
        return s;
    }
    if (id == "neogeo") {
        s.showL = false;
        s.showR = false;
        s.labelA = "A";
        s.labelB = "B";
        s.labelX = "C";
        s.labelY = "D";
        s.labelSelect = "COIN";
        return s;
    }
    if (id == "wsc") {
        s.showL = false;
        s.showR = false;
        s.showSelect = false;
        s.labelX = "Y1";
        s.labelY = "Y2";
        return s;
    }
    if (id == "ngp") {
        s.showX = false;
        s.showY = false;
        s.showL = false;
        s.showR = false;
        s.showSelect = false;
        s.labelA = "A";
        s.labelB = "B";
        s.labelStart = "OPTION";
        return s;
    }
    if (id == "vb") {
        s.labelA = "A";
        s.labelB = "B";
        s.labelX = "RU";
        s.labelY = "RR";
        s.labelL = "L";
        s.labelR = "R";
        return s;
    }
    if (id == "psp") {
        s.labelA = "X";
        s.labelB = "O";
        s.labelX = "T";
        s.labelY = "S";
        s.labelL = "L";
        s.labelR = "R";
        return s;
    }
    if (id == "dos" || id == "msx" || id == "zx" || id == "c64") {
        s.isMicroComputer = true;
        s.showX = false;
        s.showY = false;
        s.showL = false;
        s.showR = false;
        s.showSelect = false;
        s.labelA = "SPC";
        s.labelB = "ENT";
        return s;
    }
    if (id == "j2me") {
        s.showL = false;
        s.showR = false;
        s.labelA = "OK";
        s.labelB = "CLR";
        s.labelX = "LS";
        s.labelY = "RS";
        return s;
    }
    // sfc / ss / 其它未知核默认全键（兼容 4 键 + L/R + SEL/START）
    return s;
}

uint32_t ApplyTurboKeys(uint32_t heldMask, uint32_t turboMask,
                        uint64_t frameIdx, int halfPeriodFrames)
{
    const uint32_t activeTurbo = heldMask & turboMask;
    if (activeTurbo == 0u) return heldMask;
    int hp = halfPeriodFrames;
    if (hp < 1) hp = 1;
    if (hp > 15) hp = 15;
    const bool phaseOn = ((frameIdx / (uint64_t)hp) & 1ull) == 0ull;
    const uint32_t passThrough = heldMask & ~turboMask;
    return phaseOn ? (passThrough | activeTurbo) : passThrough;
}

uint32_t StickToDpadMask(float dx, float dy, float radius, float deadzone)
{
    if (radius <= 0.0f) return 0u;
    const float nx = dx / radius;
    const float ny = dy / radius;
    const float mag2 = nx * nx + ny * ny;
    const float dz = (deadzone < 0.05f) ? 0.05f : (deadzone > 0.85f ? 0.85f : deadzone);
    if (mag2 < dz * dz) return 0u;

    // 8 向斜角阈值：tan(22.5 deg) ~= 0.4142，主轴分量 >= 0.3827 * r 时触发对应方向
    const float mag = std::sqrt(mag2);
    const float ux = nx / mag;
    const float uy = ny / mag;
    constexpr float kAxisThresh = 0.3826834f;  // sin(22.5 deg)

    uint32_t m = 0u;
    if (ux > kAxisThresh) m |= PAD_KEY_RIGHT;
    else if (ux < -kAxisThresh) m |= PAD_KEY_LEFT;
    if (uy > kAxisThresh) m |= PAD_KEY_DOWN;
    else if (uy < -kAxisThresh) m |= PAD_KEY_UP;
    return m;
}

GamepadBrand DetectGamepadBrand(const char* deviceName)
{
    if (!deviceName || !*deviceName) return GP_GENERIC;
    std::string s;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(deviceName); *p; ++p) {
        s.push_back((char)std::tolower(*p));
    }
    if (s.find("8bitdo") != std::string::npos || s.find("sn30") != std::string::npos ||
        s.find("sf30") != std::string::npos || s.find("pro 2") != std::string::npos) {
        return GP_8BITDO;
    }
    if (s.find("nintendo") != std::string::npos || s.find("joy-con") != std::string::npos ||
        s.find("pro controller") != std::string::npos || s.find("switch") != std::string::npos) {
        return GP_SWITCH;
    }
    if (s.find("xbox") != std::string::npos || s.find("x-box") != std::string::npos ||
        s.find("microsoft") != std::string::npos || s.find("xinput") != std::string::npos) {
        return GP_XBOX;
    }
    if (s.find("dualsense") != std::string::npos || s.find("dualshock") != std::string::npos ||
        s.find("playstation") != std::string::npos || s.find("sony") != std::string::npos ||
        s.find("wireless controller") != std::string::npos) {
        return GP_PLAYSTATION;
    }
    return GP_GENERIC;
}

const char* GamepadBrandName(GamepadBrand brand)
{
    switch (brand) {
        case GP_XBOX:        return "Xbox";
        case GP_SWITCH:      return "Switch";
        case GP_PLAYSTATION: return "PlayStation";
        case GP_8BITDO:      return "8BitDo";
        default:             return "通用手柄";
    }
}

int RecommendedPresetForBrand(GamepadBrand brand)
{
    // Switch / 任天堂布局物理 A 在右、B 在下，建议 1=互换 AB/XY；其余建议 0=标准
    return (brand == GP_SWITCH) ? 1 : 0;
}

float ApplyAnalogDeadzone(float value, float deadzone)
{
    const float dz = (deadzone < 0.05f) ? 0.05f : (deadzone > 0.85f ? 0.85f : deadzone);
    const float av = std::fabs(value);
    if (av <= dz) return 0.0f;
    float scaled = (av - dz) / (1.0f - dz);
    if (scaled > 1.0f) scaled = 1.0f;
    return (value < 0.0f) ? -scaled : scaled;
}

uint16_t DosBiosKeyFromAscii(uint8_t keyCode)
{
    // 特殊方向键与功能键
    switch (keyCode) {
        case 0x0D: return 0x1C0Du;  // Enter
        case 0x1B: return 0x011Bu;  // Esc
        case 0x08: return 0x0E08u;  // Backspace
        case 0x09: return 0x0F09u;  // Tab
        case 0x20: return 0x3920u;  // Space
        case 0x81: return 0x4800u;  // Up
        case 0x82: return 0x5000u;  // Down
        case 0x83: return 0x4B00u;  // Left
        case 0x84: return 0x4D00u;  // Right
        case 0x91: return 0x3B00u;  // F1
        case 0x92: return 0x3C00u;  // F2
        case 0x93: return 0x3D00u;  // F3
        case 0x94: return 0x3E00u;  // F4
        default: break;
    }
    // 字母 A-Z / a-z（标准 IBM PC 扫描码表）
    static const uint8_t kAlphaScan[26] = {
        0x1E, 0x30, 0x2E, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24,
        0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1F, 0x14,
        0x16, 0x2F, 0x11, 0x2D, 0x15, 0x2C
    };
    if (keyCode >= 'a' && keyCode <= 'z') {
        return (uint16_t)(((uint16_t)kAlphaScan[keyCode - 'a'] << 8) | keyCode);
    }
    if (keyCode >= 'A' && keyCode <= 'Z') {
        return (uint16_t)(((uint16_t)kAlphaScan[keyCode - 'A'] << 8) | keyCode);
    }
    if (keyCode >= '1' && keyCode <= '9') {
        return (uint16_t)(((uint16_t)(0x02u + (keyCode - '1')) << 8) | keyCode);
    }
    if (keyCode == '0') return 0x0B30u;
    if (keyCode == '.') return 0x342Eu;
    if (keyCode == ',') return 0x332Cu;
    if (keyCode == '/') return 0x352Fu;
    if (keyCode == '-') return 0x0C2Du;
    if (keyCode == '=') return 0x0D3Du;
    return 0u;
}

// ----------------------------------------------------------------------------
// 13) R1837: 逐游戏独立配置（Per-Game Overrides）
// ----------------------------------------------------------------------------
static int ClampIntRange(int v, int lo, int hi)
{
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static bool ParseIntStrict(const std::string& s, int& out)
{
    if (s.empty()) return false;
    size_t i = 0u;
    bool neg = false;
    if (s[0] == '-') { neg = true; i = 1u; }
    else if (s[0] == '+') { i = 1u; }
    if (i >= s.size()) return false;
    long long acc = 0;
    for (; i < s.size(); ++i) {
        const char ch = s[i];
        if (ch < '0' || ch > '9') return false;
        acc = acc * 10 + (ch - '0');
        if (acc > 1000000LL) return false;
    }
    out = (int)(neg ? -acc : acc);
    return true;
}

std::string ComputeGameConfigKey(const std::string& coreId, const std::string& romPath)
{
    if (romPath.empty()) return "";
    std::string cleanCore;
    for (unsigned char ch : coreId) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            cleanCore.push_back((char)ch);
        } else if (ch >= 'A' && ch <= 'Z') {
            cleanCore.push_back((char)(ch - 'A' + 'a'));
        }
    }
    if (cleanCore.empty()) {
        cleanCore = CoreForPath(romPath.c_str());
    }
    if (cleanCore.empty()) cleanCore = "rom";

    // 统一分隔符为 '/' 计算 FNV-1a 64 位指纹，与目录名同名文件天然隔离且零路径穿越
    std::string norm = cleanCore + "|";
    norm.reserve(norm.size() + romPath.size());
    for (char ch : romPath) {
        norm.push_back(ch == '\\' ? '/' : ch);
    }
    const uint64_t h = BatteryHash64(reinterpret_cast<const uint8_t*>(norm.data()), norm.size());
    char hex[20];
    std::snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)h);
    return cleanCore + "_" + hex;
}

std::string PerGameConfigPath(const std::string& stateDir,
                              const std::string& coreId,
                              const std::string& romPath)
{
    if (stateDir.empty() || romPath.empty()) return "";
    const std::string key = ComputeGameConfigKey(coreId, romPath);
    if (key.empty()) return "";
    std::string dir = stateDir;
    while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    return dir + "/configs/" + key + ".cfg";
}

int ResolveOverrideInt(int globalVal, bool profileEnabled, int overrideVal, int minVal, int maxVal)
{
    if (minVal > maxVal) {
        const int tmp = minVal;
        minVal = maxVal;
        maxVal = tmp;
    }
    const int chosen = (profileEnabled && overrideVal >= 0) ? overrideVal : globalVal;
    return ClampIntRange(chosen, minVal, maxVal);
}

std::string SerializePerGameProfile(const PerGameProfile& p)
{
    char buf[512];
    std::snprintf(buf, sizeof(buf),
                  "version=1\n"
                  "enabled=%d\n"
                  "shader=%d\n"
                  "speedMilli=%d\n"
                  "layoutMode=%d\n"
                  "swapScreens=%d\n"
                  "stickMode=%d\n"
                  "turboMode=%d\n"
                  "turboHz=%d\n"
                  "audioVolPct=%d\n"
                  "aspectMode=%d\n"
                  "integerScale=%d\n"
                  "frameSkip=%d\n"
                  "nds3dScale=%d\n"
                  "gbPalette=%d\n"
                  "autoSaveOnPause=%d\n",
                  p.enabled ? 1 : 0,
                  p.shader < 0 ? -1 : ClampIntRange(p.shader, 0, 7),
                  p.speedMilli < 0 ? -1 : (p.speedMilli == 0 ? 0 : ClampIntRange(p.speedMilli, 250, 8000)),
                  p.layoutMode < 0 ? -1 : ClampIntRange(p.layoutMode, 0, 2),
                  p.swapScreens < 0 ? -1 : ClampIntRange(p.swapScreens, 0, 1),
                  p.stickMode < 0 ? -1 : ClampIntRange(p.stickMode, 0, 2),
                  p.turboMode < 0 ? -1 : ClampIntRange(p.turboMode, 0, 4),
                  p.turboHz < 0 ? -1 : ClampIntRange(p.turboHz, 5, 30),
                  p.audioVolPct < 0 ? -1 : ClampIntRange(p.audioVolPct, 0, 100),
                  p.aspectMode < 0 ? -1 : ClampIntRange(p.aspectMode, 0, 3),
                  p.integerScale < 0 ? -1 : ClampIntRange(p.integerScale, 0, 1),
                  p.frameSkip < 0 ? -1 : ClampIntRange(p.frameSkip, 0, 3),
                  p.nds3dScale < 0 ? -1 : ClampIntRange(p.nds3dScale, 1, kNdsMaxHdScale),
                  p.gbPalette < 0 ? -1 : ClampIntRange(p.gbPalette, 0, 4),
                  p.autoSaveOnPause < 0 ? -1 : ClampIntRange(p.autoSaveOnPause, 0, 1));
    return std::string(buf);
}

bool ParsePerGameProfile(const std::string& text, PerGameProfile& out)
{
    out = PerGameProfile();
    if (text.empty()) return false;
    bool anyKnown = false;
    size_t pos = 0u;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        pos = (nl < text.size()) ? (nl + 1u) : text.size();

        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.pop_back();
        }
        size_t lead = 0u;
        while (lead < line.size() && (line[lead] == ' ' || line[lead] == '\t')) ++lead;
        if (lead > 0u) line.erase(0u, lead);
        if (line.empty() || line[0] == '#') continue;

        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0u) continue;
        const std::string k = line.substr(0u, eq);
        const std::string vStr = line.substr(eq + 1u);
        int v = 0;
        if (!ParseIntStrict(vStr, v)) continue;

        if (k == "version") { anyKnown = true; }
        else if (k == "enabled") { out.enabled = (v != 0); anyKnown = true; }
        else if (k == "shader") { out.shader = (v < 0) ? -1 : ClampIntRange(v, 0, 7); anyKnown = true; }
        else if (k == "speedMilli") { out.speedMilli = (v < 0) ? -1 : (v == 0 ? 0 : ClampIntRange(v, 250, 8000)); anyKnown = true; }
        else if (k == "layoutMode") { out.layoutMode = (v < 0) ? -1 : ClampIntRange(v, 0, 2); anyKnown = true; }
        else if (k == "swapScreens") { out.swapScreens = (v < 0) ? -1 : ClampIntRange(v, 0, 1); anyKnown = true; }
        else if (k == "stickMode") { out.stickMode = (v < 0) ? -1 : ClampIntRange(v, 0, 2); anyKnown = true; }
        else if (k == "turboMode") { out.turboMode = (v < 0) ? -1 : ClampIntRange(v, 0, 4); anyKnown = true; }
        else if (k == "turboHz") { out.turboHz = (v < 0) ? -1 : ClampIntRange(v, 5, 30); anyKnown = true; }
        else if (k == "audioVolPct") { out.audioVolPct = (v < 0) ? -1 : ClampIntRange(v, 0, 100); anyKnown = true; }
        else if (k == "aspectMode") { out.aspectMode = (v < 0) ? -1 : ClampIntRange(v, 0, 3); anyKnown = true; }
        else if (k == "integerScale") { out.integerScale = (v < 0) ? -1 : ClampIntRange(v, 0, 1); anyKnown = true; }
        else if (k == "frameSkip") { out.frameSkip = (v < 0) ? -1 : ClampIntRange(v, 0, 3); anyKnown = true; }
        else if (k == "nds3dScale") { out.nds3dScale = (v < 0) ? -1 : ClampIntRange(v, 1, kNdsMaxHdScale); anyKnown = true; }
        else if (k == "gbPalette") { out.gbPalette = (v < 0) ? -1 : ClampIntRange(v, 0, 4); anyKnown = true; }
        else if (k == "autoSaveOnPause") { out.autoSaveOnPause = (v < 0) ? -1 : ClampIntRange(v, 0, 1); anyKnown = true; }
    }
    return anyKnown;
}

bool SavePerGameProfileFile(const std::string& path, const PerGameProfile& p)
{
    if (path.empty()) return false;
    const std::string body = SerializePerGameProfile(p);
    return AtomicWriteFile(path, reinterpret_cast<const uint8_t*>(body.data()), body.size());
}

bool LoadPerGameProfileFile(const std::string& path, PerGameProfile& out)
{
    out = PerGameProfile();
    std::vector<uint8_t> raw;
    if (!ReadBinaryFile(path, raw, 64u * 1024u)) return false;
    const std::string text(reinterpret_cast<const char*>(raw.data()), raw.size());
    return ParsePerGameProfile(text, out);
}

// ----------------------------------------------------------------------------
// 14) R1838: 整机备份/恢复 ZIP 白名单校验与防误触读档撤销快照
// ----------------------------------------------------------------------------
static bool IsSafeSingleSegment(const std::string& seg)
{
    if (seg.empty() || seg.size() > 96u) return false;
    if (seg == "." || seg == "..") return false;
    if (seg.find("..") != std::string::npos) return false;
    for (unsigned char ch : seg) {
        if (ch < 0x20u || ch == 0x7Fu) return false;
        if (ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') {
            return false;
        }
    }
    return true;
}

static bool EndsWithCI(const std::string& s, const char* suf)
{
    if (!suf) return false;
    const size_t n = std::strlen(suf);
    if (s.size() < n) return false;
    for (size_t i = 0u; i < n; ++i) {
        const unsigned char a = (unsigned char)s[s.size() - n + i];
        const unsigned char b = (unsigned char)suf[i];
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

static bool IsValidSlotFilename(const std::string& name)
{
    if (!IsSafeSingleSegment(name)) return false;
    if (name == "slot_auto.sav" || name == "slot_auto.png") return true;
    // slot0.sav .. slot9.sav / slot0.png .. slot9.png
    if (name.size() == 9u && name.rfind("slot", 0) == 0 &&
        name[4] >= '0' && name[4] <= '9' &&
        (EndsWithCI(name, ".sav") || EndsWithCI(name, ".png"))) {
        return true;
    }
    // 逐游戏独立自动槽：slot_auto_<gameKey>.sav / .png（gameKey 为 1..56 位 [A-Za-z0-9_-]）
    if (name.rfind("slot_auto_", 0) == 0 &&
        (EndsWithCI(name, ".sav") || EndsWithCI(name, ".png")) &&
        name.size() > 14u) {
        const size_t keyLen = name.size() - 14u;
        if (keyLen >= 1u && keyLen <= 56u) {
            bool ok = true;
            for (size_t i = 0; i < keyLen; ++i) {
                const unsigned char c = (unsigned char)name[10u + i];
                if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-')) {
                    ok = false;
                    break;
                }
            }
            if (ok) return true;
        }
    }
    return false;
}

BackupEntryTarget ValidateBackupZipEntry(const std::string& entryName)
{
    BackupEntryTarget res;
    if (entryName.empty() || entryName.size() > 160u) return res;
    // 统一分隔符检查并拒绝绝对路径、盘符、空段或路径穿越
    std::string norm;
    norm.reserve(entryName.size());
    for (unsigned char ch : entryName) {
        if (ch < 0x20u || ch == 0x7Fu || ch == ':') return res;
        norm.push_back(ch == '\\' ? '/' : (char)ch);
    }
    if (norm.front() == '/' || norm.back() == '/') return res;
    if (norm.find("..") != std::string::npos) return res;
    if (norm.find("//") != std::string::npos) return res;

    const size_t slash = norm.find('/');
    if (slash == std::string::npos) {
        // 根目录合法文件：兼容旧版 exportAllSaves 的 slotN.sav/.png、library.json 与 manifest.txt
        if (IsValidSlotFilename(norm)) {
            res.kind = BACKUP_SAVES;
            res.safeRelPath = "saves/" + norm;
            return res;
        }
        if (norm == "library.json") {
            res.kind = BACKUP_META;
            res.safeRelPath = "library.json";
            return res;
        }
        if (norm == "manifest.txt") {
            res.kind = BACKUP_META;
            res.safeRelPath = "";  // 仅描述清单，恢复时不覆盖应用文件
            return res;
        }
        return res;
    }

    // 仅允许单层子目录：saves/、battery/、configs/
    if (norm.find('/', slash + 1u) != std::string::npos) return res;
    const std::string dir = norm.substr(0u, slash);
    const std::string base = norm.substr(slash + 1u);
    if (!IsSafeSingleSegment(base)) return res;

    if (dir == "saves" && IsValidSlotFilename(base)) {
        res.kind = BACKUP_SAVES;
        res.safeRelPath = "saves/" + base;
        return res;
    }
    if (dir == "battery" && (EndsWithCI(base, ".sav") || EndsWithCI(base, ".srm") || EndsWithCI(base, ".mcr"))) {
        res.kind = BACKUP_BATTERY;
        res.safeRelPath = "sram/" + base;
        return res;
    }
    if (dir == "configs" && EndsWithCI(base, ".cfg")) {
        res.kind = BACKUP_CONFIGS;
        res.safeRelPath = "configs/" + base;
        return res;
    }
    return res;
}

bool UndoStateSlot::Capture(const uint8_t* data, size_t size, const std::string& label,
                            int64_t nowMs, size_t maxBytes)
{
    if (!data || size == 0u || size > maxBytes) return false;
    bytes.assign(data, data + size);
    tag = label;
    stampMs = nowMs;
    return true;
}

// ----------------------------------------------------------------------------
// 15) R1842: 跨 16 核游戏内实时内存搜索器与帧边界锁定冻结引擎
// ----------------------------------------------------------------------------
std::vector<RamRegion> RamRegionsForCore(const char* coreId)
{
    std::vector<RamRegion> r;
    if (!coreId || !*coreId) return r;
    std::string id;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(coreId); *p; ++p) {
        id.push_back((char)std::tolower(*p));
    }
    if (id == "nds") {
        r.push_back({ 0x02000000u, 0x00400000u }); // 4 MB Main RAM
    } else if (id == "gba") {
        r.push_back({ 0x02000000u, 0x00040000u }); // 256 KB EWRAM
        r.push_back({ 0x03000000u, 0x00008000u }); // 32 KB IWRAM
    } else if (id == "gb") {
        r.push_back({ 0x0000C000u, 0x00002000u }); // 8 KB WRAM
        r.push_back({ 0x0000FF80u, 0x0000007Fu }); // 127 B HRAM
    } else if (id == "nes") {
        r.push_back({ 0x00000000u, 0x00000800u }); // 2 KB Internal RAM
        r.push_back({ 0x00006000u, 0x00002000u }); // 8 KB WRAM/SRAM
    } else if (id == "sfc") {
        r.push_back({ 0x007E0000u, 0x00020000u }); // 128 KB WRAM
    } else if (id == "md" || id == "cps1" || id == "cps2") {
        r.push_back({ 0x00FF0000u, 0x00010000u }); // 64 KB 68K Work RAM
    } else if (id == "psx") {
        r.push_back({ 0x80000000u, 0x00200000u }); // 2 MB Main RAM
    } else if (id == "pce") {
        r.push_back({ 0x00002000u, 0x00002000u }); // 8 KB Work RAM
    } else if (id == "wsc") {
        r.push_back({ 0x00000000u, 0x00010000u }); // 64 KB Internal RAM
    } else if (id == "ngp") {
        r.push_back({ 0x00004000u, 0x00003000u }); // 12 KB Main Work RAM
    } else if (id == "vb") {
        r.push_back({ 0x05000000u, 0x00010000u }); // 64 KB Work RAM
    } else if (id == "psp") {
        r.push_back({ 0x08800000u, 0x01800000u }); // 24 MB User Main RAM
    } else if (id == "ss") {
        r.push_back({ 0x06000000u, 0x00100000u }); // 1 MB Work RAM High
    } else if (id == "sms") {
        r.push_back({ 0x0000C000u, 0x00002000u }); // 8 KB Work RAM
    } else if (id == "zx") {
        r.push_back({ 0x00004000u, 0x0000C000u }); // 48 KB RAM
    } else if (id == "msx") {
        r.push_back({ 0x0000C000u, 0x00004000u }); // 16 KB RAM
    } else if (id == "neogeo") {
        r.push_back({ 0x00100000u, 0x00010000u }); // 64 KB Work RAM
    } else if (id == "n64") {
        r.push_back({ 0x80000000u, 0x00400000u }); // 4 MB RDRAM
    } else if (id == "dos") {
        r.push_back({ 0x00000000u, 0x000A0000u }); // 640 KB Conventional RAM
    }
    return r;
}

int SanitizeMemWidth(int width)
{
    if (width == 1 || width == 2 || width == 4) return width;
    return 2;
}

uint32_t MaskMemValue(uint32_t val, int width)
{
    if (width == 1) return val & 0xFFu;
    if (width == 2) return val & 0xFFFFu;
    return val;
}

void MemSearchEngine::ResetSearch()
{
    initialized_ = false;
    addrs_.clear();
    prevVals_.clear();
}

void MemSearchEngine::ClearAll()
{
    ResetSearch();
    freezes_.clear();
}

size_t MemSearchEngine::SnapshotBaseline(const std::vector<RamRegion>& regions, int width,
                                         ReadFn rd, void* ctx)
{
    ResetSearch();
    if (!rd || regions.empty()) return 0u;
    width_ = SanitizeMemWidth(width);
    const uint32_t step = (uint32_t)width_;
    size_t est = 0u;
    for (const auto& reg : regions) {
        if (reg.size >= step) est += reg.size / step;
    }
    if (est > kMaxCandidates) est = kMaxCandidates;
    addrs_.reserve(est);
    prevVals_.reserve(est);

    for (const auto& reg : regions) {
        if (reg.size < step) continue;
        for (uint32_t off = 0u; off + step <= reg.size; off += step) {
            if (addrs_.size() >= kMaxCandidates) break;
            const uint32_t a = reg.base + off;
            addrs_.push_back(a);
            prevVals_.push_back(MaskMemValue(rd(ctx, a, width_), width_));
        }
        if (addrs_.size() >= kMaxCandidates) break;
    }
    initialized_ = !addrs_.empty();
    return addrs_.size();
}

size_t MemSearchEngine::Filter(const std::vector<RamRegion>& regions, int width,
                               int op, uint32_t target, ReadFn rd, void* ctx)
{
    if (!rd) return 0u;
    const int w = SanitizeMemWidth(width);
    const uint32_t tv = MaskMemValue(target, w);

    // 首次筛选（或切换位宽）时直接扫描全区并只保留命中条目，避免大 RAM 占内存
    if (!initialized_ || w != width_) {
        if (op == MEM_CMP_EQ_PREV || op == MEM_CMP_NE_PREV) {
            return SnapshotBaseline(regions, w, rd, ctx);
        }
        ResetSearch();
        width_ = w;
        const uint32_t step = (uint32_t)w;
        for (const auto& reg : regions) {
            if (reg.size < step) continue;
            for (uint32_t off = 0u; off + step <= reg.size; off += step) {
                const uint32_t a = reg.base + off;
                const uint32_t cur = MaskMemValue(rd(ctx, a, w), w);
                bool hit = false;
                if (op == MEM_CMP_EXACT) hit = (cur == tv);
                else if (op == MEM_CMP_GT) hit = (cur > tv);
                else if (op == MEM_CMP_LT) hit = (cur < tv);
                if (hit) {
                    if (addrs_.size() >= kMaxCandidates) break;
                    addrs_.push_back(a);
                    prevVals_.push_back(cur);
                }
            }
            if (addrs_.size() >= kMaxCandidates) break;
        }
        initialized_ = true;
        return addrs_.size();
    }

    // 后续轮次：就地过滤候选集合并同步刷新 prevVals_
    size_t outIdx = 0u;
    for (size_t i = 0u; i < addrs_.size(); ++i) {
        const uint32_t a = addrs_[i];
        const uint32_t prev = prevVals_[i];
        const uint32_t cur = MaskMemValue(rd(ctx, a, width_), width_);
        bool ok = false;
        switch (op) {
            case MEM_CMP_EXACT:   ok = (cur == tv); break;
            case MEM_CMP_GT:      ok = (cur > prev); break;
            case MEM_CMP_LT:      ok = (cur < prev); break;
            case MEM_CMP_EQ_PREV: ok = (cur == prev); break;
            case MEM_CMP_NE_PREV: ok = (cur != prev); break;
            default:              ok = (cur == tv); break;
        }
        if (ok) {
            addrs_[outIdx] = a;
            prevVals_[outIdx] = cur;
            outIdx++;
        }
    }
    addrs_.resize(outIdx);
    prevVals_.resize(outIdx);
    return addrs_.size();
}

std::vector<MemSearchHit> MemSearchEngine::TopResults(size_t maxCount, ReadFn rd, void* ctx) const
{
    std::vector<MemSearchHit> out;
    if (!initialized_ || !rd || maxCount == 0u) return out;
    const size_t n = std::min(maxCount, addrs_.size());
    out.reserve(n);
    for (size_t i = 0u; i < n; ++i) {
        MemSearchHit h;
        h.addr = addrs_[i];
        h.prev = prevVals_[i];
        h.val = MaskMemValue(rd(ctx, h.addr, width_), width_);
        out.push_back(h);
    }
    return out;
}

bool MemSearchEngine::SetFreeze(uint32_t addr, int width, uint32_t val, bool enabled, const std::string& label)
{
    const int w = SanitizeMemWidth(width);
    const uint32_t mv = MaskMemValue(val, w);
    for (auto& e : freezes_) {
        if (e.addr == addr) {
            e.width = w;
            e.val = mv;
            e.enabled = enabled;
            if (!label.empty()) e.label = label;
            return true;
        }
    }
    if (freezes_.size() >= kMaxFreezes) return false;
    MemFreezeEntry ne;
    ne.addr = addr;
    ne.width = w;
    ne.val = mv;
    ne.enabled = enabled;
    ne.label = label;
    freezes_.push_back(std::move(ne));
    return true;
}

bool MemSearchEngine::RemoveFreeze(uint32_t addr)
{
    for (size_t i = 0u; i < freezes_.size(); ++i) {
        if (freezes_[i].addr == addr) {
            freezes_.erase(freezes_.begin() + (ptrdiff_t)i);
            return true;
        }
    }
    return false;
}

int MemSearchEngine::ApplyFreezes(WriteFn wr, void* ctx) const
{
    if (!wr || freezes_.empty()) return 0;
    int applied = 0;
    for (const auto& e : freezes_) {
        if (!e.enabled) continue;
        wr(ctx, e.addr, e.width, e.val);
        applied++;
    }
    return applied;
}

std::string ExtractRomGameCodeFromHeader(const char* coreId, const uint8_t* data, size_t len)
{
    if (!coreId || !data || len == 0u) return std::string();
    std::string id;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(coreId); *p; ++p) {
        id.push_back((char)std::tolower(*p));
    }
    size_t off = std::string::npos;
    if (id == "nds") off = 0x0Cu;
    else if (id == "gba") off = 0xACu;
    if (off == std::string::npos || off + 4u > len) return std::string();

    std::string code;
    code.reserve(4u);
    for (size_t i = 0u; i < 4u; ++i) {
        const unsigned char c = data[off + i];
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            code.push_back((char)c);
        } else if (c >= 'a' && c <= 'z') {
            code.push_back((char)(c - 'a' + 'A'));
        } else {
            return std::string();
        }
    }
    return code;
}

std::string ExtractRomGameCodeFromFile(const char* coreId, const std::string& romPath)
{
    if (!coreId || romPath.empty()) return std::string();
    FILE* f = FileOpenUTF8(romPath.c_str(), "rb");
    if (!f) return std::string();
    uint8_t hdr[256] = {};
    const size_t got = std::fread(hdr, 1u, sizeof(hdr), f);
    std::fclose(f);
    return ExtractRomGameCodeFromHeader(coreId, hdr, got);
}

// ===== 17) R1844: 高级操控自由度（5-30Hz 连发 / 组合宏 / 悬浮快捷钮 / 方案名规范化）=====
int TurboHalfPeriodFromHz(int hz)
{
    int clamped = hz;
    if (clamped < 5) clamped = 5;
    if (clamped > 30) clamped = 30;
    // 60fps 下 1 个完整亮灭周期 = 2 * halfPeriod 帧 => halfPeriod ≈ round(30 / hz)
    int hp = (int)std::lround(30.0 / (double)clamped);
    if (hp < 1) hp = 1;
    if (hp > 15) hp = 15;
    return hp;
}

uint32_t ApplyTurboKeysEx(uint32_t heldMask, uint32_t turboMask, uint32_t toggleActiveMask,
                          uint64_t frameIdx, int halfPeriodFrames)
{
    const uint32_t activeTurbo = (heldMask & turboMask) | toggleActiveMask;
    if (activeTurbo == 0u) return heldMask;
    int hp = halfPeriodFrames;
    if (hp < 1) hp = 1;
    if (hp > 15) hp = 15;
    const bool phaseOn = ((frameIdx / (uint64_t)hp) & 1ull) == 0ull;
    const uint32_t passThrough = heldMask & ~activeTurbo;
    return phaseOn ? (passThrough | activeTurbo) : passThrough;
}

std::string SanitizePresetName(const std::string& raw)
{
    std::string out;
    out.reserve(32u);
    for (unsigned char ch : raw) {
        if (ch < 0x20u || ch == '/' || ch == '\\' || ch == ':' || ch == '*' ||
            ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|' || ch == '.') {
            continue;
        }
        out.push_back((char)ch);
        if (out.size() >= 32u) break;
    }
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.empty()) return "preset";
    return out;
}

static float ClampFloatRange(float v, float lo, float hi)
{
    if (std::isnan(v) || std::isinf(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

std::string SerializeAdvancedControls(const AdvancedControlsConfig& cfg)
{
    char buf[256];
    std::string out;
    const int hz = (cfg.turboHz < 5) ? 5 : (cfg.turboHz > 30 ? 30 : cfg.turboHz);
    const float ba = ClampFloatRange(cfg.bezelAlpha, 0.15f, 1.0f);
    std::snprintf(buf, sizeof(buf),
                  "turbo_hz=%d\nturbo_toggle=%d\nskin_on=%d\nbezel_on=%d\nbezel_alpha=%.3f\n",
                  hz, cfg.turboToggleMode ? 1 : 0,
                  cfg.btnSkinEnabled ? 1 : 0, cfg.bezelEnabled ? 1 : 0, (double)ba);
    out += buf;
    for (int i = 0; i < AdvancedControlsConfig::kMaxExtraButtons; ++i) {
        const ExtraButtonSpec& e = cfg.extra[i];
        int act = e.action;
        if (act < 0 || act >= HOTKEY_ACTION_COUNT) act = HOTKEY_COMBO_KEYS;
        const float nx = ClampFloatRange(e.nx, 0.05f, 0.95f);
        const float ny = ClampFloatRange(e.ny, 0.05f, 0.95f);
        const float sc = ClampFloatRange(e.scale, 0.60f, 1.60f);
        std::string safeLbl;
        for (char c : e.label) {
            if (c != '\r' && c != '\n' && c != '|' && c != ',') safeLbl.push_back(c);
            if (safeLbl.size() >= 16u) break;
        }
        std::snprintf(buf, sizeof(buf), "btn%d=%d,%d,%u,%.4f,%.4f,%.3f,%s\n",
                      i, e.enabled ? 1 : 0, act, (unsigned)(e.keyMask & 0x0FFFu),
                      (double)nx, (double)ny, (double)sc, safeLbl.c_str());
        out += buf;
    }
    return out;
}

bool ParseAdvancedControls(const std::string& text, AdvancedControlsConfig& out)
{
    out = AdvancedControlsConfig();
    bool sawAny = false;
    size_t pos = 0u;
    while (pos < text.size()) {
        const size_t nl = text.find('\n', pos);
        std::string line = text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
        pos = (nl == std::string::npos) ? text.size() + 1u : nl + 1u;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0u, eq);
        const std::string v = line.substr(eq + 1u);
        if (k == "turbo_hz") {
            int hz = std::atoi(v.c_str());
            if (hz < 5) hz = 5;
            if (hz > 30) hz = 30;
            out.turboHz = hz;
            sawAny = true;
        } else if (k == "turbo_toggle") {
            out.turboToggleMode = (std::atoi(v.c_str()) != 0);
            sawAny = true;
        } else if (k == "skin_on") {
            out.btnSkinEnabled = (std::atoi(v.c_str()) != 0);
            sawAny = true;
        } else if (k == "bezel_on") {
            out.bezelEnabled = (std::atoi(v.c_str()) != 0);
            sawAny = true;
        } else if (k == "bezel_alpha") {
            out.bezelAlpha = ClampFloatRange((float)std::atof(v.c_str()), 0.15f, 1.0f);
            sawAny = true;
        } else if (k.size() == 4u && k.rfind("btn", 0) == 0 && k[3] >= '0' && k[3] < '0' + AdvancedControlsConfig::kMaxExtraButtons) {
            const int idx = k[3] - '0';
            std::vector<std::string> fs;
            size_t p = 0u;
            while (p <= v.size()) {
                const size_t cm = v.find(',', p);
                if (cm == std::string::npos) { fs.push_back(v.substr(p)); break; }
                fs.push_back(v.substr(p, cm - p));
                p = cm + 1u;
            }
            if (fs.size() >= 6u) {
                ExtraButtonSpec& e = out.extra[idx];
                e.enabled = (std::atoi(fs[0].c_str()) != 0);
                int act = std::atoi(fs[1].c_str());
                if (act < 0 || act >= HOTKEY_ACTION_COUNT) act = HOTKEY_COMBO_KEYS;
                e.action = act;
                e.keyMask = (uint32_t)(std::strtoul(fs[2].c_str(), nullptr, 10) & 0x0FFFu);
                e.nx = ClampFloatRange((float)std::atof(fs[3].c_str()), 0.05f, 0.95f);
                e.ny = ClampFloatRange((float)std::atof(fs[4].c_str()), 0.05f, 0.95f);
                e.scale = ClampFloatRange((float)std::atof(fs[5].c_str()), 0.60f, 1.60f);
                if (fs.size() >= 7u) e.label = fs[6].substr(0u, 16u);
                sawAny = true;
            }
        }
    }
    return sawAny;
}

// ===== 18) R1847: Switch / Eden 风格独立选游戏大厅与游戏库 2.0 辅助引擎 =====
CoreVisualTheme CoreVisualForId(const char* coreId)
{
    std::string id;
    if (coreId) {
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(coreId); *p; ++p) {
            id.push_back((char)std::tolower(*p));
        }
    }
    if (id == "nds")    return { "NDS",    0xFF0E2A47u, 0xFF1D4E89u, 0xFF38BDF8u };
    if (id == "gba")    return { "GBA",    0xFF2B1B54u, 0xFF5B379Fu, 0xFFA78BFAu };
    if (id == "gb")     return { "GB/GBC", 0xFF1B3A2Au, 0xFF2E6B4Eu, 0xFF4ADE80u };
    if (id == "nes")    return { "NES",    0xFF4A151Bu, 0xFF8B2635u, 0xFFF87171u };
    if (id == "sfc")    return { "SNES",   0xFF252452u, 0xFF46428Cu, 0xFF818CF8u };
    if (id == "md")     return { "MD",     0xFF102542u, 0xFF1E4D8Cu, 0xFF60A5FAu };
    if (id == "psx")    return { "PS1",    0xFF1B263Bu, 0xFF415A77u, 0xFF93C5FDu };
    if (id == "n64")    return { "N64",    0xFF183A2Fu, 0xFF2D6A4Fu, 0xFFFBBF24u };
    if (id == "pce")    return { "PCE",    0xFF4A2018u, 0xFF8A3B28u, 0xFFFB923Cu };
    if (id == "wsc")    return { "WSC",    0xFF3E2A14u, 0xFF78511Fu, 0xFFFACC15u };
    if (id == "ngp")    return { "NGPC",   0xFF0F2E3Bu, 0xFF155E75u, 0xFF22D3EEu };
    if (id == "vb")     return { "VB",     0xFF3F0A14u, 0xFF7F1D1Du, 0xFFF87171u };
    if (id == "psp")    return { "PSP",    0xFF1E1B4Bu, 0xFF312E81u, 0xFF60A5FAu };
    if (id == "ss")     return { "SATURN", 0xFF1E293Bu, 0xFF334155u, 0xFF38BDF8u };
    if (id == "sms")    return { "SMS",    0xFF172554u, 0xFF1E3A8Au, 0xFFF43F5Eu };
    if (id == "cps1")   return { "CPS1",   0xFF451A03u, 0xFF92400Eu, 0xFFF59E0Bu };
    if (id == "cps2")   return { "CPS2",   0xFF0C4A6Eu, 0xFF0369A1u, 0xFF34D399u };
    if (id == "neogeo") return { "NEOGEO", 0xFF3B2F0Bu, 0xFF785E12u, 0xFFFBBF24u };
    if (id == "dos")    return { "DOS",    0xFF132A2Eu, 0xFF1F4E54u, 0xFF2DD4BFu };
    if (id == "msx")    return { "MSX",    0xFF1E1B4Bu, 0xFF3730A3u, 0xFF67E8F9u };
    if (id == "zx")     return { "ZX",     0xFF1F2937u, 0xFF374151u, 0xFFF472B6u };
    if (id == "c64")    return { "C64",    0xFF1E2952u, 0xFF3B4D8Au, 0xFF93C5FDu };
    if (id == "j2me")   return { "JAVA",   0xFF3B1D36u, 0xFF6D2E61u, 0xFFE879F9u };
    return { "ROM", 0xFF1E293Bu, 0xFF334155u, 0xFF38BDF8u };
}

std::string CoverArtPath(const std::string& filesDir, const std::string& gameKey)
{
    if (filesDir.empty() || gameKey.empty()) return std::string();
    std::string dir = filesDir;
    while (!dir.empty() && (dir.back() == '/' || dir.back() == '\\')) dir.pop_back();
    if (dir.empty()) return std::string();
    std::string safe;
    safe.reserve(gameKey.size());
    for (unsigned char ch : gameKey) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            safe.push_back((char)ch);
            if (safe.size() >= 64u) break;
        }
    }
    if (safe.empty()) return std::string();
    return dir + "/covers/" + safe + ".png";
}

int ComputeHomeGridColumns(int viewW, int viewH, float density)
{
    if (viewW <= 0 || viewH <= 0) return 2;
    const float dens = (density > 0.5f && density < 8.0f) ? density : 2.0f;
    const float wDp = (float)viewW / dens;
    const bool landscape = (viewW > viewH);
    if (landscape) {
        if (wDp >= 840.0f) return 4;
        return 3;
    }
    if (wDp >= 600.0f) return 3;
    return 2;
}

std::string FormatPlayDuration(long long seconds)
{
    if (seconds <= 0) return "未游玩";
    if (seconds < 60) return "< 1 分钟";
    if (seconds < 3600) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%lld 分钟", seconds / 60);
        return buf;
    }
    char buf[48];
    const double hrs = (double)seconds / 3600.0;
    std::snprintf(buf, sizeof(buf), "%.1f 小时", hrs);
    return buf;
}

// ===== 19) R1849: 大厅手柄导航 + 平板/折叠屏大屏自适应 + 定时自动存档 + 大厅测试项整理 =====
int MoveHubFocusIndex(int curIdx, int count, int cols, int dir, bool horizontalCarousel)
{
    if (count <= 0) return -1;
    if (curIdx < 0) return 0;
    if (curIdx >= count) curIdx = count - 1;
    if (cols < 1) cols = 1;
    if (horizontalCarousel) {
        if (dir == HUB_DIR_LEFT)  return (curIdx > 0) ? (curIdx - 1) : 0;
        if (dir == HUB_DIR_RIGHT) return (curIdx + 1 < count) ? (curIdx + 1) : (count - 1);
        return curIdx;
    }
    if (dir == HUB_DIR_LEFT)  return (curIdx > 0) ? (curIdx - 1) : 0;
    if (dir == HUB_DIR_RIGHT) return (curIdx + 1 < count) ? (curIdx + 1) : (count - 1);
    if (dir == HUB_DIR_UP)    return (curIdx >= cols) ? (curIdx - cols) : curIdx;
    if (dir == HUB_DIR_DOWN) {
        if (curIdx + cols < count) return curIdx + cols;
        const int curRow = curIdx / cols;
        const int lastRow = (count - 1) / cols;
        if (curRow < lastRow) return count - 1;
        return curIdx;
    }
    return curIdx;
}

BigScreenMetrics ComputeBigScreenMetrics(int viewW, int viewH, float density, float padScale)
{
    BigScreenMetrics m;
    if (viewW <= 0 || viewH <= 0) return m;
    float ps = padScale;
    if (ps < 0.6f) ps = 0.6f;
    if (ps > 1.6f) ps = 1.6f;
    m.sideRatio = 0.140f + 0.015f * ps;
    m.padBandRatio = 0.26f + 0.12f * ps;
    const float dens = (density > 0.5f && density < 8.0f) ? density : 2.0f;
    const float minDimPx = (float)(viewW < viewH ? viewW : viewH);
    const float minDimDp = minDimPx / dens;
    if (minDimDp < 600.0f) return m;

    m.isLargeScreen = true;
    const float ar = (float)viewW / (float)viewH;
    m.isSquareFoldable = (ar >= 0.80f && ar <= 1.35f);
    m.sideRatio = 0.118f + 0.012f * ps;
    m.padBandRatio = m.isSquareFoldable ? (0.20f + 0.07f * ps) : (0.22f + 0.08f * ps);
    m.dpadMaxPx = 76.0f * dens * ps;
    m.actionMaxPx = 33.0f * dens * ps;
    return m;
}

int ClampAutoSaveIntervalMin(int minutes)
{
    if (minutes <= 0) return 0;
    if (minutes <= 1) return 1;
    if (minutes <= 3) return 3;
    if (minutes <= 5) return 5;
    return 10;
}

bool IsAutoTestRomName(const std::string& nameOrPath)
{
    if (nameOrPath.empty()) return false;
    const size_t pos = nameOrPath.find_last_of("/\\");
    const std::string base = (pos == std::string::npos) ? nameOrPath : nameOrPath.substr(pos + 1u);
    if (base.size() < 4u) return false;
    char pfx[4];
    for (int i = 0; i < 4; ++i) {
        pfx[i] = (char)std::tolower((unsigned char)base[(size_t)i]);
    }
    return pfx[0] == 'h' && pfx[1] == 'm' && pfx[2] == 'd' && pfx[3] == 's';
}

std::string PerGameAutoSlotBasename(const std::string& gameKey)
{
    std::string safe;
    safe.reserve(gameKey.size());
    for (unsigned char ch : gameKey) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '_' || ch == '-') {
            safe.push_back((char)ch);
            if (safe.size() >= 56u) break;
        }
    }
    if (safe.empty()) return "slot_auto";
    return "slot_auto_" + safe;
}

FpsWindowSample ComputeNormalizedFps(long long frames, long long elapsedUs, long long minWindowUs)
{
    FpsWindowSample r;
    if (frames < 0 || elapsedUs <= 0 || elapsedUs < minWindowUs) return r;
    r.valid = true;
    r.fps = (double)frames * 1000000.0 / (double)elapsedUs;
    return r;
}

FpsWindowSample HudFpsWindow::Update(long long totalFrames, long long nowUs, long long sessionGen,
                                     bool active, long long minWindowUs)
{
    FpsWindowSample out;
    if (!active) {
        anchored = false;
        prevFrames = totalFrames;
        prevUs = nowUs;
        prevGen = sessionGen;
        return out;
    }
    if (!anchored || sessionGen != prevGen || totalFrames < prevFrames || nowUs <= prevUs) {
        anchored = true;
        prevFrames = totalFrames;
        prevUs = nowUs;
        prevGen = sessionGen;
        return out;
    }
    const long long dtUs = nowUs - prevUs;
    if (dtUs < minWindowUs) {
        return out;
    }
    const long long dFrames = totalFrames - prevFrames;
    prevFrames = totalFrames;
    prevUs = nowUs;
    prevGen = sessionGen;
    out.valid = true;
    out.fps = (double)dFrames * 1000000.0 / (double)dtUs;
    return out;
}

// ============================================================================
// R1864: 多机种 BIOS / 固件自动识别、CRC32 指纹校验与管理中心引擎
// ============================================================================
namespace {

constexpr BiosSlotSpec kBiosSlots[] = {
    { "psx_bios",  "psx", "scph1001.bin",    "PlayStation 1 主机 BIOS (512KB)", 524288u, 524288u, true  },
    { "gba_bios",  "gba", "gba_bios.bin",    "GBA 真机开机 BIOS (16KB)",        16384u,  16384u,  false },
    { "nds_bios7", "nds", "bios7.bin",       "NDS ARM7 BIOS (16KB)",            16384u,  16384u,  false },
    { "nds_bios9", "nds", "bios9.bin",       "NDS ARM9 BIOS (4KB)",              4096u,   4096u,  false },
    { "nds_fw",    "nds", "firmware.bin",    "NDS 主机固件 (128KB/256KB)",     131072u, 262144u,  false },
    { "ss_bios",   "ss",  "saturn_bios.bin", "Sega Saturn 主机 BIOS (512KB)",   524288u, 524288u, false },
};

bool BufContainsAscii(const uint8_t* data, size_t size, const char* needle)
{
    if (!data || !needle || !needle[0]) return false;
    const size_t nlen = std::strlen(needle);
    if (size < nlen) return false;
    for (size_t i = 0; i + nlen <= size; ++i) {
        if (std::memcmp(data + i, needle, nlen) == 0) return true;
    }
    return false;
}

std::string LowerAsciiStr(const std::string& s)
{
    std::string r;
    r.reserve(s.size());
    for (unsigned char c : s) {
        if (c >= 'A' && c <= 'Z') r.push_back((char)(c - 'A' + 'a'));
        else r.push_back((char)c);
    }
    return r;
}

std::string JoinBiosPath(const std::string& biosDir, const char* fileName)
{
    std::string p = biosDir;
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p.push_back('/');
    p += fileName;
    return p;
}

}  // namespace

int BiosSlotCount()
{
    return (int)(sizeof(kBiosSlots) / sizeof(kBiosSlots[0]));
}

BiosSlotSpec BiosSlotAt(int idx)
{
    if (idx < 0 || idx >= BiosSlotCount()) {
        return BiosSlotSpec{ "", "", "", "", 0u, 0u, false };
    }
    return kBiosSlots[idx];
}

BiosMatch IdentifyBiosBuffer(const uint8_t* data, size_t size, const std::string& hintName)
{
    BiosMatch m;
    m.sizeBytes = size;
    if (!data || size == 0) {
        m.reason = "文件为空";
        return m;
    }
    m.crc32 = CalcCrc32Bytes(data, size);
    const std::string hint = LowerAsciiStr(hintName);

    auto fillSlot = [&](int idx, const std::string& region, bool verified, const std::string& reason) -> BiosMatch {
        m.slotIndex = idx;
        m.slotId    = kBiosSlots[idx].slotId;
        m.coreId    = kBiosSlots[idx].coreId;
        m.fileName  = kBiosSlots[idx].fileName;
        m.labelCn   = kBiosSlots[idx].labelCn;
        m.region    = region;
        m.verified  = verified;
        m.reason    = reason;
        return m;
    };

    // 1) 512KB：PS1 BIOS 或 Sega Saturn BIOS
    if (size == 524288u) {
        // 常见官方 PS1 BIOS CRC32 / 内部版本字符串识别
        const bool knownPsxCrc =
            (m.crc32 == 0x37157331u) ||   // SCPH1001 (NTSC-U)
            (m.crc32 == 0x8D8CB7E4u) ||   // SCPH5501 (NTSC-U)
            (m.crc32 == 0x502224B6u) ||   // SCPH7001 (NTSC-U)
            (m.crc32 == 0xFF3EEB8Cu) ||   // SCPH5500 (NTSC-J)
            (m.crc32 == 0x4D9E7C86u) ||   // SCPH5502 (PAL)
            (m.crc32 == 0x8C93A399u) ||   // SCPH101  (PSone)
            (m.crc32 == 0x1E26792Fu);     // PSXONPSP660
        const bool hasPsxSig = BufContainsAscii(data, size, "Sony Computer Entertainment") ||
                               BufContainsAscii(data, size, "System ROM Version");
        const bool hasSaturnSig = BufContainsAscii(data, std::min<size_t>(size, 4096u), "SEGA SATURN") ||
                                  BufContainsAscii(data, std::min<size_t>(size, 4096u), "SEGA SEGASATURN") ||
                                  BufContainsAscii(data, std::min<size_t>(size, 4096u), "SEGA ENTERPRISES");
        if (hasSaturnSig || (!hasPsxSig && !knownPsxCrc && (hint.find("saturn") != std::string::npos || hint.find("sega") != std::string::npos))) {
            std::string reg = "Region";
            if (BufContainsAscii(data, std::min<size_t>(size, 4096u), "USA") || hint.find("us") != std::string::npos) reg = "NTSC-U";
            else if (BufContainsAscii(data, std::min<size_t>(size, 4096u), "JAPAN") || hint.find("jp") != std::string::npos) reg = "NTSC-J";
            else if (BufContainsAscii(data, std::min<size_t>(size, 4096u), "EUR") || hint.find("eu") != std::string::npos) reg = "PAL";
            return fillSlot(5, reg, hasSaturnSig, hasSaturnSig ? "匹配 Sega Saturn BIOS 头签名" : "按文件名与 512KB 尺寸归类");
        }
        if (knownPsxCrc || hasPsxSig || hint.find("scph") != std::string::npos || hint.find("psx") != std::string::npos || hint.find("ps1") != std::string::npos) {
            std::string reg = "Universal";
            if (m.crc32 == 0x37157331u || m.crc32 == 0x8D8CB7E4u || m.crc32 == 0x502224B6u || BufContainsAscii(data, size, "(A)")) reg = "NTSC-U";
            else if (m.crc32 == 0xFF3EEB8Cu || BufContainsAscii(data, size, "(J)")) reg = "NTSC-J";
            else if (m.crc32 == 0x4D9E7C86u || BufContainsAscii(data, size, "(E)")) reg = "PAL";
            return fillSlot(0, reg, knownPsxCrc || hasPsxSig,
                            knownPsxCrc ? "CRC32 官方 PS1 BIOS 验证通过" : (hasPsxSig ? "匹配 Sony PS1 BIOS 内部签名" : "按 512KB PS1 BIOS 归类"));
        }
        m.reason = "512KB 文件未检测到 PS1/Saturn BIOS 特征签名（请确认导入正确的主机 BIOS）";
        return m;
    }

    // 2) 16KB：GBA BIOS 或 NDS ARM7 BIOS
    if (size == 16384u) {
        const bool isGbaCrc = (m.crc32 == 0x81977335u);   // 官方 GBA BIOS
        const bool isNds7Crc = (m.crc32 == 0x1280F0D5u);  // 官方 NDS7 BIOS
        const uint32_t w0 = (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
        const bool looksArmVec = ((w0 & 0xFF000000u) == 0xEA000000u) || ((w0 & 0xFF000000u) == 0xE5000000u);
        if (isNds7Crc || (!isGbaCrc && (hint.find("bios7") != std::string::npos || hint.find("nds7") != std::string::npos))) {
            return fillSlot(2, "NDS", isNds7Crc || looksArmVec,
                            isNds7Crc ? "CRC32 官方 NDS ARM7 BIOS 验证通过" : "匹配 16KB NDS ARM7 BIOS");
        }
        if (isGbaCrc || looksArmVec || hint.find("gba") != std::string::npos) {
            return fillSlot(1, "GBA", isGbaCrc || looksArmVec,
                            isGbaCrc ? "CRC32 官方 GBA BIOS 验证通过" : "匹配 16KB GBA ARM 复位向量");
        }
        m.reason = "16KB 文件未匹配 GBA / NDS7 BIOS 特征";
        return m;
    }

    // 3) 4KB：NDS ARM9 BIOS
    if (size == 4096u) {
        const bool isNds9Crc = (m.crc32 == 0x2AB23573u);
        const uint32_t w0 = (uint32_t)data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
        const bool looksArm = ((w0 & 0xF0000000u) == 0xE0000000u);
        if (isNds9Crc || looksArm || hint.find("bios9") != std::string::npos || hint.find("nds9") != std::string::npos) {
            return fillSlot(3, "NDS", isNds9Crc || looksArm,
                            isNds9Crc ? "CRC32 官方 NDS ARM9 BIOS 验证通过" : "匹配 4KB NDS ARM9 BIOS");
        }
        m.reason = "4KB 文件未匹配 NDS ARM9 BIOS 特征";
        return m;
    }

    // 4) 128KB / 256KB：NDS 主机固件
    if (size == 131072u || size == 262144u) {
        const bool hasMacTag = (data[8] == 'M' && data[9] == 'A' && data[10] == 'C') ||
                               BufContainsAscii(data, std::min<size_t>(size, 64u), "MAC");
        if (hasMacTag || hint.find("firmware") != std::string::npos || hint.find("nds") != std::string::npos) {
            return fillSlot(4, size == 262144u ? "NDS-256K" : "NDS-128K", hasMacTag,
                            hasMacTag ? "匹配 NDS 固件头 MAC 标识" : "按 NDS 固件尺寸归类");
        }
        m.reason = "128KB/256KB 文件未匹配 NDS 固件头标识";
        return m;
    }

    char buf[160];
    std::snprintf(buf, sizeof(buf), "文件体积 %u 字节不匹配已知主机 BIOS（支持 4KB/16KB/128KB/256KB/512KB）", (unsigned)size);
    m.reason = buf;
    return m;
}

std::string FindBiosPathForSlot(const std::string& slotId, const std::string& biosDir)
{
    if (slotId.empty() || biosDir.empty()) return "";
    for (int i = 0; i < BiosSlotCount(); ++i) {
        if (slotId == kBiosSlots[i].slotId) {
            const std::string p = JoinBiosPath(biosDir, kBiosSlots[i].fileName);
            FILE* f = FileOpenUTF8(p.c_str(), "rb");
            if (f) { std::fclose(f); return p; }
            return "";
        }
    }
    return "";
}

void ScanBiosDirRows(const std::string& biosDir, std::vector<std::string>& outRows)
{
    outRows.clear();
    for (int i = 0; i < BiosSlotCount(); ++i) {
        const BiosSlotSpec& sp = kBiosSlots[i];
        int present = 0;
        size_t sz = 0;
        uint32_t crc = 0;
        std::string reg = "-";
        if (!biosDir.empty()) {
            const std::string p = JoinBiosPath(biosDir, sp.fileName);
            std::vector<uint8_t> bytes;
            if (ReadWholeFileBytes(p.c_str(), bytes) && (bytes.size() == sp.minBytes || bytes.size() == sp.maxBytes)) {
                present = 1;
                sz = bytes.size();
                BiosMatch m = IdentifyBiosBuffer(bytes.data(), bytes.size(), sp.fileName);
                crc = m.crc32;
                if (!m.region.empty()) reg = m.region;
            }
        }
        char line[320];
        std::snprintf(line, sizeof(line), "%s|%s|%s|%d|%u|%08X|%s|%s",
                      sp.slotId, sp.coreId, sp.fileName, present, (unsigned)sz, (unsigned)crc,
                      reg.c_str(), sp.labelCn);
        outRows.emplace_back(line);
    }
}

bool ImportBiosFile(const std::string& srcPath, const std::string& biosDir,
                    BiosMatch& outMatch, std::string& outErr)
{
    outMatch = BiosMatch{};
    outErr.clear();
    if (srcPath.empty() || biosDir.empty()) {
        outErr = "BIOS 源路径或目标目录为空";
        return false;
    }
    std::vector<uint8_t> bytes;
    if (!ReadWholeFileBytes(srcPath.c_str(), bytes) || bytes.empty()) {
        outErr = "读取 BIOS 文件失败";
        return false;
    }
    if (bytes.size() > 1024u * 1024u) {
        outErr = "文件超过 1MB，不是合法的复古主机 BIOS 文件";
        return false;
    }
    outMatch = IdentifyBiosBuffer(bytes.data(), bytes.size(), srcPath);
    if (outMatch.slotIndex < 0) {
        outErr = outMatch.reason.empty() ? "无法识别该 BIOS 固件类型" : outMatch.reason;
        return false;
    }
    std::error_code ec;
    std::u8string u8dir(reinterpret_cast<const char8_t*>(biosDir.data()), biosDir.size());
    std::filesystem::create_directories(std::filesystem::path(u8dir), ec);
    const std::string dstPath = JoinBiosPath(biosDir, outMatch.fileName.c_str());
    if (!AtomicWriteFile(dstPath, bytes.data(), bytes.size())) {
        outErr = "保存 BIOS 到应用固件目录失败";
        return false;
    }
    return true;
}

bool RemoveBiosSlot(const std::string& slotId, const std::string& biosDir)
{
    if (slotId.empty() || biosDir.empty()) return false;
    for (int i = 0; i < BiosSlotCount(); ++i) {
        if (slotId == kBiosSlots[i].slotId) {
            const std::string dstPath = JoinBiosPath(biosDir, kBiosSlots[i].fileName);
            std::error_code ec;
            std::u8string u8p(reinterpret_cast<const char8_t*>(dstPath.data()), dstPath.size());
            return std::filesystem::remove(std::filesystem::path(u8p), ec) && !ec;
        }
    }
    return false;
}

static bool IsPlaylistDisc(const char* path)
{
    char ext[16] = {};
    return ExtractLowerExt(path, ext, sizeof(ext)) &&
        (!std::strcmp(ext, ".bin") || !std::strcmp(ext, ".cue") || !std::strcmp(ext, ".iso") ||
         !std::strcmp(ext, ".chd") || !std::strcmp(ext, ".cso"));
}

bool ResolvePlaylistDisc(const std::string& path, const std::string& cacheDir,
                         std::string& resolved, std::string& core, std::string& err)
{
    if (!IsPlaylistDisc(path.c_str())) {
        err = "多碟列表只支持 CUE、BIN、ISO、CHD 和 CSO 光盘";
        return false;
    }
    if (!ResolveRomPath(path, cacheDir, resolved, core, err)) return false;
    char ext[16] = {};
    ExtractLowerExt(path.c_str(), ext, sizeof(ext));
    if (std::strcmp(ext, ".bin") == 0) {
        FILE* fp = FileOpenUTF8(path.c_str(), "rb");
        if (!fp) { err = "无法打开光盘轨道"; return false; }
        std::vector<uint8_t> head(0x12000u);
        const size_t size = std::fread(head.data(), 1, head.size(), fp);
        std::fclose(fp);
        core = DetectDiscCoreFromImage(head.data(), size);
    }
    return true;
}

bool ParseM3uPlaylist(const char* m3uPath, std::vector<std::string>& outDiscPaths, std::string& outErr)
{
    outDiscPaths.clear();
    outErr.clear();
    if (!m3uPath || !*m3uPath) { outErr = ".m3u 路径为空"; return false; }
    std::vector<uint8_t> bytes;
    if (!ReadWholeFileBytes(m3uPath, bytes) || bytes.empty()) {
        outErr = "无法读取 .m3u 播放列表";
        return false;
    }
    const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    std::string baseDir;
    const std::string pStr(m3uPath);
    const size_t sl = pStr.find_last_of("/\\");
    if (sl != std::string::npos) baseDir = pStr.substr(0, sl);

    size_t pos = 0;
    while (pos < text.size()) {
        size_t nl = text.find('\n', pos);
        std::string line = (nl == std::string::npos) ? text.substr(pos) : text.substr(pos, nl - pos);
        pos = (nl == std::string::npos) ? text.size() : nl + 1;
        // 去掉 UTF-8 BOM 与首尾空白/CR
        if (line.size() >= 3 && (unsigned char)line[0] == 0xEF && (unsigned char)line[1] == 0xBB && (unsigned char)line[2] == 0xBF)
            line.erase(0, 3);
        size_t b = 0, e = line.size();
        while (b < e && (unsigned char)line[b] <= ' ') ++b;
        while (e > b && (unsigned char)line[e - 1] <= ' ') --e;
        line = line.substr(b, e - b);
        if (line.empty() || line[0] == '#') continue;
        if (line.size() >= 2 && line.front() == '"' && line.back() == '"')
            line = line.substr(1, line.size() - 2);
        if (line.empty()) continue;

        if (!IsPlaylistDisc(line.c_str())) {
            outErr = "多碟列表中含有不支持的文件: " + line;
            outDiscPaths.clear();
            return false;
        }
        std::replace(line.begin(), line.end(), '\\', '/');
        const bool isAbs = (line[0] == '/' || line[0] == '\\' || (line.size() >= 2 && line[1] == ':'));
        std::string full = (!isAbs && !baseDir.empty()) ? (baseDir + "/" + line) : line;
        FILE* tf = FileOpenUTF8(full.c_str(), "rb");
        if (!tf) {
            outErr = "多碟列表指向的光盘文件不存在: " + line;
            outDiscPaths.clear();
            return false;
        }
        std::fclose(tf);
        outDiscPaths.push_back(full);
    }
    if (outDiscPaths.empty()) {
        outErr = ".m3u 多碟列表中没有有效光盘条目";
        return false;
    }
    return true;
}

}  // namespace yandroid
