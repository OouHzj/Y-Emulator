// ============================================================================
// retro_hd_pack.cpp —— 通用跨平台非侵入式外置高清贴图替换引擎实现
//
// 文件格式（pack.yhdp，小端序）：
//   Header (16 bytes):
//     [0..3]   magic     = "YHDP" (0x50444859)
//     [4..7]   version   = 1
//     [8..11]  scale     = 2 | 3 | 4（单块高清尺寸 = (8*scale)×(8*scale)）
//     [12..15] tileCount = N (<= 65536)
//   Per Tile Entry (12 + (8*scale)*(8*scale)*4 bytes):
//     [0..7]   u64 hash      (8×8 RGB565 FNV-1a 内容指纹)
//     [8]      u8  hasAlpha  (0=不透明快速拷贝, 1=带 Alpha 平滑叠绘)
//     [9..11]  u8  reserved[3]
//     [12..]   RGBA8888 高清像素（行优先）
// ============================================================================
#include "retro_hd_pack.h"
#include "retro_hd.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unordered_map>

namespace retrohd {
namespace {

constexpr u32 kYhdpMagic = 0x50444859u; // "YHDP"
constexpr u32 kYhdpVer   = 1u;
constexpr u32 kMaxTiles  = 65536u;

struct HdTile {
    int  side     = 16; // 8 * scale
    bool hasAlpha = false;
    std::vector<u16> rgb565; // 预转换 RGB565（不透明快速路径）
    std::vector<u8>  alpha;  // 仅 hasAlpha=true 时填充（0..255）
};

struct CorePack {
    int scale = 2;
    std::unordered_map<u64, HdTile> tiles;
};

struct State {
    std::unordered_map<std::string, CorePack> packs;
    std::string dumpCore;
    bool dumpEnabled = false;
    std::unordered_map<u64, std::vector<u16>> dumpedTiles;
    int lastMatched = 0;
};

State& GetState()
{
    static State s;
    return s;
}

inline u16 Rd16Le(const u8* p) { return (u16)((u16)p[0] | ((u16)p[1] << 8)); }
inline u32 Rd32Le(const u8* p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}
inline u64 Rd64Le(const u8* p) { return (u64)Rd32Le(p) | ((u64)Rd32Le(p + 4) << 32); }

inline u16 Pack565(u8 r, u8 g, u8 b)
{
    return (u16)((((u32)r >> 3) << 11) | (((u32)g >> 2) << 5) | ((u32)b >> 3));
}

inline u16 Blend565(u16 dst, u16 src, u8 a)
{
    if (a >= 252u) return src;
    if (a <= 3u)   return dst;
    const int sr = (src >> 11) & 31, sg = (src >> 5) & 63, sb = src & 31;
    const int dr = (dst >> 11) & 31, dg = (dst >> 5) & 63, db = dst & 31;
    const int alpha = (int)a;
    const int inv   = 255 - alpha;
    const int r = (sr * alpha + dr * inv) / 255;
    const int g = (sg * alpha + dg * inv) / 255;
    const int b = (sb * alpha + db * inv) / 255;
    return (u16)((r << 11) | (g << 5) | b);
}

void BlitTileToDst(const HdTile& tile, bool flipH, bool flipV,
                   u16* dstHd, int dstW, int dstH, int ox, int oy, int dstSide)
{
    const int srcSide = tile.side;
    for (int y = 0; y < dstSide; ++y) {
        const int dy = oy + y;
        if (dy < 0 || dy >= dstH) continue;
        int sy = (srcSide == dstSide) ? y : ((y * srcSide) / dstSide);
        if (flipV) sy = srcSide - 1 - sy;
        u16* const drow = dstHd + (size_t)dy * (size_t)dstW + (size_t)ox;
        const size_t srowOff = (size_t)sy * (size_t)srcSide;
        if (!tile.hasAlpha) {
            if (!flipH && srcSide == dstSide && ox >= 0 && ox + dstSide <= dstW) {
                std::memcpy(drow, tile.rgb565.data() + srowOff, (size_t)dstSide * sizeof(u16));
            } else {
                for (int x = 0; x < dstSide; ++x) {
                    const int dx = ox + x;
                    if (dx < 0 || dx >= dstW) continue;
                    int sx = (srcSide == dstSide) ? x : ((x * srcSide) / dstSide);
                    if (flipH) sx = srcSide - 1 - sx;
                    drow[x] = tile.rgb565[srowOff + (size_t)sx];
                }
            }
        } else {
            for (int x = 0; x < dstSide; ++x) {
                const int dx = ox + x;
                if (dx < 0 || dx >= dstW) continue;
                int sx = (srcSide == dstSide) ? x : ((x * srcSide) / dstSide);
                if (flipH) sx = srcSide - 1 - sx;
                const size_t idx = srowOff + (size_t)sx;
                drow[x] = Blend565(drow[x], tile.rgb565[idx], tile.alpha[idx]);
            }
        }
    }
}

}  // namespace

u64 HashTile8x8(const u16* tile64, bool flipH, bool flipV)
{
    u64 h = 14695981039346656037ull;
    if (!tile64) return h;
    for (int y = 0; y < 8; ++y) {
        const int sy = flipV ? (7 - y) : y;
        for (int x = 0; x < 8; ++x) {
            const int sx = flipH ? (7 - x) : x;
            const u16 px = tile64[sy * 8 + sx];
            h ^= (u64)(px & 0xFFu);
            h *= 1099511628211ull;
            h ^= (u64)(px >> 8);
            h *= 1099511628211ull;
        }
    }
    return h;
}

bool RegisterTileRgba(const std::string& coreId, u64 tileHash, int scale,
                      const u8* rgba, size_t rgbaBytes)
{
    if (coreId.empty() || !rgba || scale < 2 || scale > 4) return false;
    const int side = 8 * scale;
    const size_t need = (size_t)side * (size_t)side * 4u;
    if (rgbaBytes < need) return false;

    HdTile t;
    t.side = side;
    t.rgb565.resize((size_t)side * (size_t)side);
    t.hasAlpha = false;
    for (size_t i = 0; i < (size_t)side * (size_t)side; ++i) {
        const u8 r = rgba[i * 4u + 0u];
        const u8 g = rgba[i * 4u + 1u];
        const u8 b = rgba[i * 4u + 2u];
        const u8 a = rgba[i * 4u + 3u];
        t.rgb565[i] = Pack565(r, g, b);
        if (a < 255u) t.hasAlpha = true;
    }
    if (t.hasAlpha) {
        t.alpha.resize((size_t)side * (size_t)side);
        for (size_t i = 0; i < (size_t)side * (size_t)side; ++i) t.alpha[i] = rgba[i * 4u + 3u];
    }

    auto& pack = GetState().packs[coreId];
    pack.scale = scale;
    pack.tiles[tileHash] = std::move(t);
    return true;
}

int LoadPackFile(const std::string& coreId, const std::string& yhdpPath)
{
    if (coreId.empty() || yhdpPath.empty()) return -1;
    FILE* f = FileOpenUTF8(yhdpPath.c_str(), "rb");
    if (!f) return -1;
    std::vector<u8> raw;
    u8 buf[65536];
    size_t n = 0;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) {
        raw.insert(raw.end(), buf, buf + n);
        if (raw.size() > 128u * 1024u * 1024u) { std::fclose(f); return -1; }
    }
    std::fclose(f);

    if (raw.size() < 16u) return -1;
    if (Rd32Le(raw.data() + 0) != kYhdpMagic) return -1;
    if (Rd32Le(raw.data() + 4) != kYhdpVer) return -1;
    const u32 scale = Rd32Le(raw.data() + 8);
    const u32 count = Rd32Le(raw.data() + 12);
    if (scale < 2u || scale > 4u || count > kMaxTiles) return -1;

    const size_t side = (size_t)scale * 8u;
    const size_t pixBytes = side * side * 4u;
    const size_t entryBytes = 12u + pixBytes;
    if (16u + (size_t)count * entryBytes != raw.size()) return -1;

    CorePack nextPack;
    nextPack.scale = (int)scale;
    nextPack.tiles.reserve(count);

    size_t off = 16u;
    for (u32 i = 0; i < count; ++i) {
        const u64 hash = Rd64Le(raw.data() + off);
        const bool hasAlphaHint = raw[off + 8u] != 0u;
        const u8* rgba = raw.data() + off + 12u;
        off += entryBytes;

        HdTile t;
        t.side = (int)side;
        t.rgb565.resize(side * side);
        bool anyTrans = hasAlphaHint;
        for (size_t p = 0; p < side * side; ++p) {
            t.rgb565[p] = Pack565(rgba[p * 4u + 0u], rgba[p * 4u + 1u], rgba[p * 4u + 2u]);
            if (rgba[p * 4u + 3u] < 255u) anyTrans = true;
        }
        t.hasAlpha = anyTrans;
        if (anyTrans) {
            t.alpha.resize(side * side);
            for (size_t p = 0; p < side * side; ++p) t.alpha[p] = rgba[p * 4u + 3u];
        }
        nextPack.tiles[hash] = std::move(t);
    }

    GetState().packs[coreId] = std::move(nextPack);
    return (int)count;
}

void ClearAll()
{
    State& st = GetState();
    st.packs.clear();
    st.dumpedTiles.clear();
    st.dumpEnabled = false;
    st.dumpCore.clear();
    st.lastMatched = 0;
}

bool IsActiveFor(const char* coreId)
{
    if (!coreId || !coreId[0]) return false;
    const State& st = GetState();
    if (st.dumpEnabled && st.dumpCore == coreId) return true;
    const auto it = st.packs.find(coreId);
    return (it != st.packs.end() && !it->second.tiles.empty());
}

int PackTileCount(const char* coreId)
{
    if (!coreId || !coreId[0]) return 0;
    const auto& packs = GetState().packs;
    const auto it = packs.find(coreId);
    return (it != packs.end()) ? (int)it->second.tiles.size() : 0;
}

int PackScale(const char* coreId)
{
    if (!coreId || !coreId[0]) return 1;
    const auto& packs = GetState().packs;
    const auto it = packs.find(coreId);
    return (it != packs.end()) ? it->second.scale : 1;
}

int LastMatchedTiles()
{
    return GetState().lastMatched;
}

void EnableDump(const std::string& coreId, bool enable)
{
    State& st = GetState();
    st.dumpCore = coreId;
    st.dumpEnabled = enable;
    if (!enable) return;
    st.dumpedTiles.clear();
}

int GetDumpedTileCount()
{
    return (int)GetState().dumpedTiles.size();
}

bool WriteDumpCatalog(const std::string& outDir)
{
    const State& st = GetState();
    if (outDir.empty() || st.dumpedTiles.empty()) return false;
    const std::string catPath = outDir + "/tiles_dump.bin";
    FILE* f = FileOpenUTF8(catPath.c_str(), "wb");
    if (!f) return false;
    // 简洁原始转储格式："YHDT"(4) + count(4) + [u64 hash + 64*u16 rgb565]...
    const u32 hdr[2] = { 0x54444859u, (u32)st.dumpedTiles.size() };
    std::fwrite(hdr, sizeof(u32), 2, f);
    for (const auto& kv : st.dumpedTiles) {
        const u64 h = kv.first;
        std::fwrite(&h, sizeof(u64), 1, f);
        std::fwrite(kv.second.data(), sizeof(u16), 64, f);
    }
    std::fclose(f);
    return true;
}

bool ApplyTiledFrame(const char* coreId, const u16* baseFb, int w, int h,
                     int scale, u16* dstHd, int* outMatched)
{
    if (!coreId || !baseFb || !dstHd || w <= 0 || h <= 0 || scale < 2 || scale > 4) return false;
    State& st = GetState();
    const auto it = st.packs.find(coreId);
    const bool hasPack = (it != st.packs.end() && !it->second.tiles.empty());
    const bool doDump  = (st.dumpEnabled && st.dumpCore == coreId);
    if (!hasPack && !doDump) return false;

    // 1. 先以高质量 RetroHD 缩放铺底（保证未替换区域同样锐利干净）
    yhd::Upscale565(baseFb, w, h, scale, dstHd);

    const int dstW = w * scale;
    const int dstH = h * scale;
    const int dstSide = 8 * scale;
    int matched = 0;

    u16 tile[64];
    for (int ty = 0; ty + 8 <= h; ty += 8) {
        for (int tx = 0; tx + 8 <= w; tx += 8) {
            for (int r = 0; r < 8; ++r) {
                std::memcpy(tile + r * 8, baseFb + (size_t)(ty + r) * (size_t)w + (size_t)tx, 8u * sizeof(u16));
            }
            const u64 h0 = HashTile8x8(tile, false, false);
            if (doDump && st.dumpedTiles.size() < 16384u) {
                if (st.dumpedTiles.find(h0) == st.dumpedTiles.end()) {
                    st.dumpedTiles[h0].assign(tile, tile + 64);
                }
            }
            if (!hasPack) continue;

            const auto& map = it->second.tiles;
            auto found = map.find(h0);
            bool fh = false, fv = false;
            if (found == map.end()) {
                found = map.find(HashTile8x8(tile, true, false));
                if (found != map.end()) fh = true;
            }
            if (found == map.end()) {
                found = map.find(HashTile8x8(tile, false, true));
                if (found != map.end()) fv = true;
            }
            if (found == map.end()) {
                found = map.find(HashTile8x8(tile, true, true));
                if (found != map.end()) { fh = true; fv = true; }
            }
            if (found != map.end()) {
                BlitTileToDst(found->second, fh, fv, dstHd, dstW, dstH, tx * scale, ty * scale, dstSide);
                matched++;
            }
        }
    }

    st.lastMatched = matched;
    if (outMatched) *outMatched = matched;
    return true;
}

}  // namespace retrohd
