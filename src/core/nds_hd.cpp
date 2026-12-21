#include "nds_hd.h"
#include "nds.h"
#include "nds_hd_pack.h"
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <map>
#include <unordered_map>
#include <vector>

extern NDS g_nds;

namespace ndshd {
namespace {
constexpr int kPixels = 256 * 192;
constexpr uint64_t kSeed = 14695981039346656037ull;
constexpr size_t kMaxKeys = 65536;
constexpr size_t kKeyCacheSize = 4096;
constexpr size_t kKeyCacheMask = kKeyCacheSize - 1;

struct ScaledTile {
    int w = 0;
    bool allOpaque = false;
    std::vector<uint16_t> rgb565;
    std::vector<uint8_t> alpha;
};

struct KeyCacheSlot {
    uint64_t tag = 0;
    uint64_t key = 0;
    uint32_t epoch = 0;
};

struct Trace {
    bool scan = false;
    uint64_t rom = 0;
    size_t hashed = 0;
    unsigned overflow = 0, collisions = 0;
    std::vector<Pixel> pixels[2];
    std::unordered_map<uint64_t, uint64_t> checks;
};
Trace trace;
Pack pack;
// Cache only the current output size. Smaller displays integrate premultiplied
// coverage so a fine stroke between two pixel centres cannot disappear.
std::unordered_map<uint64_t, ScaledTile> scaledCache;
int cachedScale = 0;

KeyCacheSlot keyCache[kKeyCacheSize];
uint32_t keyCacheEpoch = 1;
uint64_t keyCacheVramWr = ~0ull;
uint64_t keyCachePalWr = ~0ull;
uint64_t keyCacheBankSig = ~0ull;
uint32_t packEpoch = 1;
uint32_t keyCachePackEpoch = 0;

inline void ResetKeyCache() {
    if (++keyCacheEpoch == 0) {
        std::memset(keyCache, 0, sizeof(keyCache));
        keyCacheEpoch = 1;
    }
}

inline uint16_t ArgbTo565(uint32_t argb) {
    const unsigned r = (argb >> 19) & 31u;
    const unsigned g = (argb >> 10) & 63u;
    const unsigned b = (argb >> 3) & 31u;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

const ScaledTile* AtScale(uint64_t key, int scale) {
    const PngImage* image = pack.Find(key);
    if (!image) return nullptr;
    const int width = 8 * scale;
    auto entry = scaledCache.try_emplace(key);
    ScaledTile& out = entry.first->second;
    if (!entry.second) return &out;

    out.w = width;
    const size_t total = (size_t)width * (size_t)width;
    out.rgb565.resize(total);
    out.alpha.resize(total);
    bool opaque = true;
    const int n = image->w;

    if (n == width) {
        for (size_t i = 0; i < total; ++i) {
            const uint32_t c = image->argb[i];
            const uint8_t a = (uint8_t)(c >> 24);
            out.rgb565[i] = ArgbTo565(c);
            out.alpha[i] = a;
            if (a != 255) opaque = false;
        }
        out.allOpaque = opaque;
        return &out;
    }

    for (int y = 0; y < width; ++y) for (int x = 0; x < width; ++x) {
        uint32_t target = 0;
        if (width > n) {
            const int sx = (2 * x + 1) * n / (2 * width);
            const int sy = (2 * y + 1) * n / (2 * width);
            target = image->argb[(size_t)sy * (size_t)n + (size_t)sx];
        } else {
            const int x0 = x * n, x1 = x0 + n, y0 = y * n, y1 = y0 + n;
            unsigned alpha = 0, red = 0, green = 0, blue = 0;
            for (int sy = y0 / width; sy * width < y1; ++sy) {
                const int wy = std::min(y1, (sy + 1) * width) - std::max(y0, sy * width);
                for (int sx = x0 / width; sx * width < x1; ++sx) {
                    const int wx = std::min(x1, (sx + 1) * width) - std::max(x0, sx * width);
                    const uint32_t c = image->argb[(size_t)sy * (size_t)n + (size_t)sx];
                    const unsigned weight = (unsigned)wx * (unsigned)wy * (c >> 24);
                    alpha += weight;
                    red += weight * ((c >> 16) & 255u);
                    green += weight * ((c >> 8) & 255u);
                    blue += weight * (c & 255u);
                }
            }
            auto avg = [alpha](unsigned v) { return (v + alpha / 2u) / alpha; };
            const unsigned denom = (unsigned)(n * n);
            target = alpha ? (((alpha + denom / 2u) / denom) << 24) | (avg(red) << 16) |
                             (avg(green) << 8) | avg(blue) : 0u;
        }
        const size_t idx = (size_t)y * (size_t)width + (size_t)x;
        const uint8_t a = (uint8_t)(target >> 24);
        out.rgb565[idx] = ArgbTo565(target);
        out.alpha[idx] = a;
        if (a != 255) opaque = false;
    }
    out.allOpaque = opaque;
    return &out;
}

int hits[2] = {};
std::string configuredRoot;
inline void Add(uint64_t& h, uint8_t byte) {
    h = (h ^ byte) * 1099511628211ull;
}
std::string Hex(uint64_t x) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llX", (unsigned long long)x);
    return buf;
}
bool Active() { return trace.scan || pack.Size() != 0; }

uint64_t IdentifyCore(uint8_t domain, const uint8_t* tile, const uint16_t* pal,
                      bool eight, bool engB, int layer) {
    uint64_t h = kSeed, check = 0x9e3779b97f4a7c15ull;
    auto byte = [&](uint8_t v) {
        Add(h, v);
        check = (check + v + 1) * 0x9ddfea08eb382d69ull;
        check ^= check >> 33;
    };
    byte(domain); byte(engB); byte((uint8_t)layer); byte(eight ? 8 : 4);
    for (int i = 0; i < 64; ++i) {
        const uint8_t idx = eight ? tile[i] : (uint8_t)((tile[i / 2] >> (4 * (i & 1))) & 15);
        const uint16_t rgb = idx ? pal[idx] : 0;
        byte(idx); byte((uint8_t)rgb); byte((uint8_t)(rgb >> 8));
    }
    if (!h || !check) return 0;
    // Unrelated tiles must never use up the collision budget during play.
    const bool requested = pack.Find(h) != nullptr;
    if (!trace.scan && !requested) return 0;
    const auto it = trace.checks.find(h);
    if (it != trace.checks.end()) {
        if (it->second == check) return h;
        if (it->second) ++trace.collisions;
        it->second = 0;
        return 0;
    }
    if (!requested && trace.checks.size() >= kMaxKeys) { ++trace.overflow; return 0; }
    trace.checks.emplace(h, check);
    return h;
}
}

void EnableScan() {
    trace.scan = true;
    ++packEpoch;
    ResetKeyCache();
}

void Invalidate(NDS& nds) {
    if (&nds != &g_nds) return;
    hits[0] = hits[1] = 0;
    for (auto& frame : trace.pixels) frame.clear();
    ResetKeyCache();
}

void Attach(NDS& nds) {
    if (&nds != &g_nds) return;
    Invalidate(nds);
    trace.hashed = 0;
    trace.rom = kSeed;
    trace.checks.clear();
    trace.collisions = trace.overflow = 0;
    scaledCache.clear();
    pack.Clear();
    ++packEpoch;
#if defined(_WIN32)
    if (!configuredRoot.empty()) LoadPack(configuredRoot);
#endif
}

void ConfigureRoot(const std::string& root) { configuredRoot = root; }
int PackSize() { return (int)pack.Size(); }
int PackTileWidth() { return pack.MaxTileWidth(); }
int MatchedPixels() { return hits[0] + hits[1]; }

int ProbeRomPack(const std::string& root, const std::string& romPath, int* outTileW) {
    if (outTileW) *outTileW = 0;
    if (root.empty() || romPath.empty() || !Pack::HasAnyPackDir(root)) return 0;
    struct ProbeCache { int count = 0, tileW = 0; };
    static std::unordered_map<std::string, ProbeCache> cache;
    const std::string key = root + "|" + romPath;
    if (const auto it = cache.find(key); it != cache.end()) {
        if (outTileW) *outTileW = it->second.tileW;
        return it->second.count;
    }
    FILE* f = FileOpenUTF8(romPath.c_str(), "rb");
    if (!f) { cache.emplace(key, ProbeCache{0, 0}); return 0; }
    uint64_t h = kSeed;
    std::vector<uint8_t> buf(256 * 1024);
    size_t total = 0;
    while (const size_t n = std::fread(buf.data(), 1, buf.size(), f)) {
        for (size_t i = 0; i < n; ++i) Add(h, buf[i]);
        total += n;
    }
    std::fclose(f);
    ProbeCache res{};
    if (total > 0) res.count = Pack::ProbeCount(root, h, &res.tileW);
    cache.emplace(key, res);
    if (outTileW) *outTileW = res.tileW;
    return res.count;
}

// Prepare does not touch the emulator or its locks. Install is called by the
// owner of the core only after revalidating the same ROM session.
std::shared_ptr<Pack> PreparePack(const std::string& root, const std::string& id) {
    if (id.size() != 16 || root.empty()) return {};
    auto next = std::make_shared<Pack>();
    std::string reason;
    if (!next->Load(root, std::strtoull(id.c_str(), nullptr, 16), reason)) {
        LOGW("NDS HD: %s", reason.c_str());
        return {};
    }
    return next;
}

int InstallPack(std::shared_ptr<Pack> prepared) {
    scaledCache.clear();
    ++packEpoch;
    Invalidate(g_nds);
    if (!trace.scan) trace.checks.clear();
    if (prepared) pack = std::move(*prepared);
    else pack.Clear();
    return prepared ? PackSize() : -1;
}

int LoadPack(const std::string& root) {
    if (root.empty()) { InstallPack({}); return 0; }
    return InstallPack(PreparePack(root, RomId()));
}

// Only touch already enlarged display buffers. The original frame, layer masks,
// VRAM and save fields must never contain external colours.
namespace {
inline const ScaledTile* ResolveVerifiedTile(uint64_t key, int scale,
                                             uint64_t& prevKey, const ScaledTile*& prevTile) {
    if (prevKey != key) {
        prevKey = key;
        prevTile = AtScale(key, scale);
        if (prevTile) {
            const auto it = trace.checks.find(key);
            if (it == trace.checks.end() || !it->second) prevTile = nullptr;
        }
    }
    return prevTile;
}
}

bool ApplyOpaque(int which, const uint16_t* base, int scale, uint16_t* dest,
                 uint8_t* opaqueMask, bool& hasTranslucent) {
    hasTranslucent = false;
    if ((unsigned)which > 1 || !opaqueMask) return false;
    hits[which] = 0;
    const auto& frame = trace.pixels[which];
    if (!pack.Size() || frame.empty() || scale < 2 || scale > 6) return false;
    if (cachedScale != scale) { cachedScale = scale; scaledCache.clear(); }

    const int stride = 256 * scale;
    uint64_t previous = 0;
    const ScaledTile* tile = nullptr;
    int screenHits = 0;

    for (int y = 0; y < 192; ++y) {
        const int rowIdx = y << 8;
        const Pixel* fRow = frame.data() + rowIdx;
        const uint16_t* bRow = base + rowIdx;
        uint8_t* mRow = opaqueMask + rowIdx;
        uint16_t* dRowBase = dest + (size_t)(y * scale) * (size_t)stride;

        for (int x = 0; x < 256; ++x) {
            const auto& p = fRow[x];
            if (!p.key || p.color != bRow[x]) {
                mRow[x] = 0;
                continue;
            }
            const ScaledTile* cur = ResolveVerifiedTile(p.key, scale, previous, tile);
            if (!cur) {
                mRow[x] = 0;
                continue;
            }
            if (!cur->allOpaque) {
                mRow[x] = 0;
                hasTranslucent = true;
                continue;
            }
            const int u0 = (p.uv & 7);
            const int v = (p.uv >> 3) * scale;
            const bool hf = (p.entry & 0x400) != 0;
            const bool vf = (p.entry & 0x800) != 0;
            const int tw = cur->w;
            uint16_t* out = dRowBase + x * scale;

            if (!hf) {
                int run = 1;
                const int maxRun = std::min(8 - u0, 256 - x);
                while (run < maxRun) {
                    const auto& np = fRow[x + run];
                    if (np.key != p.key || np.color != bRow[x + run] ||
                        np.entry != p.entry || np.uv != (uint8_t)(p.uv + run)) {
                        break;
                    }
                    ++run;
                }
                std::memset(mRow + x, 1, (size_t)run);
                screenHits += run;
                const int u = u0 * scale;
                const size_t copyBytes = (size_t)(run * scale) * sizeof(uint16_t);
                const uint16_t* srcBase = cur->rgb565.data() + (size_t)u;
                for (int dy = 0; dy < scale; ++dy) {
                    const int sy = vf ? scale - 1 - dy : dy;
                    std::memcpy(out, srcBase + (size_t)(v + sy) * (size_t)tw, copyBytes);
                    out += stride;
                }
                x += run - 1;
            } else {
                mRow[x] = 1;
                ++screenHits;
                const int u = u0 * scale;
                for (int dy = 0; dy < scale; ++dy) {
                    const int sy = vf ? scale - 1 - dy : dy;
                    const uint16_t* row = cur->rgb565.data() + (size_t)(v + sy) * (size_t)tw + (size_t)u;
                    for (int dx = 0; dx < scale; ++dx) out[dx] = row[scale - 1 - dx];
                    out += stride;
                }
            }
        }
    }
    hits[which] = screenHits;
    return true;
}

void ApplyTranslucent(int which, const uint16_t* base, int scale, uint16_t* dest,
                      const uint8_t* opaqueMask) {
    if ((unsigned)which > 1 || !opaqueMask) return;
    const auto& frame = trace.pixels[which];
    if (!pack.Size() || frame.empty() || scale < 2 || scale > 6) return;
    const int stride = 256 * scale;
    uint64_t previous = 0;
    const ScaledTile* tile = nullptr;
    int extraHits = 0;
    for (int i = 0; i < kPixels; ++i) {
        if (opaqueMask[i]) continue;
        const auto& p = frame[i];
        if (!p.key || p.color != base[i]) continue;
        const ScaledTile* cur = ResolveVerifiedTile(p.key, scale, previous, tile);
        if (!cur || cur->allOpaque) continue;
        ++extraHits;
        const int u = (p.uv & 7) * scale;
        const int v = (p.uv >> 3) * scale;
        const bool hf = (p.entry & 0x400) != 0;
        const bool vf = (p.entry & 0x800) != 0;
        uint16_t* out = dest + ((i >> 8) * stride + (i & 255)) * scale;
        const int tw = cur->w;
        for (int dy = 0; dy < scale; ++dy) {
            const int sy = vf ? scale - 1 - dy : dy;
            const size_t off = (size_t)(v + sy) * (size_t)tw + (size_t)u;
            const uint16_t* rowRgb = cur->rgb565.data() + off;
            const uint8_t* rowAlp = cur->alpha.data() + off;
            for (int dx = 0; dx < scale; ++dx) {
                const int sx = hf ? scale - 1 - dx : dx;
                out[dx] = Blend565Rgb(out[dx], rowRgb[sx], rowAlp[sx]);
            }
            out += stride;
        }
    }
    hits[which] += extraHits;
}

void Apply(int which, const uint16_t* base, int scale, uint16_t* dest) {
    if ((unsigned)which > 1) return;
    hits[which] = 0;
    const auto& frame = trace.pixels[which];
    if (!pack.Size() || frame.empty() || scale < 2 || scale > 6) return;
    if (cachedScale != scale) { cachedScale = scale; scaledCache.clear(); }
    const int stride = 256 * scale;
    uint64_t previous = 0;
    const ScaledTile* tile = nullptr;
    int screenHits = 0;
    for (int y = 0; y < 192; ++y) {
        const int rowIdx = y << 8;
        const Pixel* fRow = frame.data() + rowIdx;
        const uint16_t* bRow = base + rowIdx;
        uint16_t* dRowBase = dest + (size_t)(y * scale) * (size_t)stride;
        for (int x = 0; x < 256; ++x) {
            const auto& p = fRow[x];
            if (!p.key || p.color != bRow[x]) continue;
            const ScaledTile* cur = ResolveVerifiedTile(p.key, scale, previous, tile);
            if (!cur) continue;
            const int u0 = (p.uv & 7);
            const int v = (p.uv >> 3) * scale;
            const bool hf = (p.entry & 0x400) != 0;
            const bool vf = (p.entry & 0x800) != 0;
            uint16_t* out = dRowBase + x * scale;
            const int tw = cur->w;
            if (cur->allOpaque) {
                if (!hf) {
                    int run = 1;
                    const int maxRun = std::min(8 - u0, 256 - x);
                    while (run < maxRun) {
                        const auto& np = fRow[x + run];
                        if (np.key != p.key || np.color != bRow[x + run] ||
                            np.entry != p.entry || np.uv != (uint8_t)(p.uv + run)) {
                            break;
                        }
                        ++run;
                    }
                    screenHits += run;
                    const int u = u0 * scale;
                    const size_t copyBytes = (size_t)(run * scale) * sizeof(uint16_t);
                    const uint16_t* srcBase = cur->rgb565.data() + (size_t)u;
                    for (int dy = 0; dy < scale; ++dy) {
                        const int sy = vf ? scale - 1 - dy : dy;
                        std::memcpy(out, srcBase + (size_t)(v + sy) * (size_t)tw, copyBytes);
                        out += stride;
                    }
                    x += run - 1;
                } else {
                    ++screenHits;
                    const int u = u0 * scale;
                    for (int dy = 0; dy < scale; ++dy) {
                        const int sy = vf ? scale - 1 - dy : dy;
                        const uint16_t* row = cur->rgb565.data() + (size_t)(v + sy) * (size_t)tw + (size_t)u;
                        for (int dx = 0; dx < scale; ++dx) out[dx] = row[scale - 1 - dx];
                        out += stride;
                    }
                }
            } else {
                ++screenHits;
                const int u = u0 * scale;
                for (int dy = 0; dy < scale; ++dy) {
                    const int sy = vf ? scale - 1 - dy : dy;
                    const size_t off = (size_t)(v + sy) * (size_t)tw + (size_t)u;
                    const uint16_t* rowRgb = cur->rgb565.data() + off;
                    const uint8_t* rowAlp = cur->alpha.data() + off;
                    for (int dx = 0; dx < scale; ++dx) {
                        const int sx = hf ? scale - 1 - dx : dx;
                        out[dx] = Blend565Rgb(out[dx], rowRgb[sx], rowAlp[sx]);
                    }
                    out += stride;
                }
            }
        }
    }
    hits[which] = screenHits;
}

// Android can yield the core lock between chunks of a large cartridge.
bool AdvanceRomId() {
    if (!g_nds.loaded || g_nds.rom.empty()) return true;
    const size_t end = std::min(trace.hashed + 256 * 1024, g_nds.rom.size());
    while (trace.hashed < end) Add(trace.rom, g_nds.rom[trace.hashed++]);
    return trace.hashed == g_nds.rom.size();
}

std::string RomId() {
    if (!g_nds.loaded || g_nds.rom.empty()) return {};
    while (!AdvanceRomId()) {}
    return Hex(trace.rom);
}

Pixel* Begin(NDS& nds, uint16_t* out, int y0, int y1) {
    if (!Active() || &nds != &g_nds || (!trace.scan && NdsGet2DScale() <= 1)) return nullptr;
    const int which = out == nds.screenTop ? 0 : (out == nds.screenBot ? 1 : -1);
    if (which < 0) return nullptr;  // ignore interpolation and off-screen renders
    uint64_t bankSig = 0;
    for (int b = 0; b < 8; ++b) bankSig |= ((uint64_t)nds.vramCnt[b] << (b * 8));
    bankSig ^= (uint64_t)nds.vramCnt[8] * 0x9e3779b97f4a7c15ull;
    if (nds.vramWrites != keyCacheVramWr || nds.palWrites != keyCachePalWr ||
        bankSig != keyCacheBankSig || packEpoch != keyCachePackEpoch) {
        keyCacheVramWr = nds.vramWrites;
        keyCachePalWr = nds.palWrites;
        keyCacheBankSig = bankSig;
        keyCachePackEpoch = packEpoch;
        ResetKeyCache();
    }
    // R1911: 不在渲染扫描阶段提前清零 hits[which]；由 Apply/ApplyOpaque 呈递合成与 Invalidate 负责刷新，
    // 防止暂停打开工具面板或跳帧瞬间把“最近一帧命中像素”误闪为 0%。
    auto& frame = trace.pixels[which];
    frame.resize(kPixels);
    std::fill(frame.begin() + y0 * 256, frame.begin() + y1 * 256, Pixel{});
    return frame.data();
}

// Canonical (unflipped) indexed pixels plus only the RGB565 colours actually
// referenced. Transparent index zero never samples a backdrop palette entry.
uint64_t Identify(const uint8_t* tile, const uint16_t* pal, bool eight, bool engB, int layer) {
    return IdentifyCore(1, tile, pal, eight, engB, layer);
}

uint64_t IdentifyObj(const uint8_t* tile, const uint16_t* pal, bool eight, bool engB, int objTag) {
    return IdentifyCore(2, tile, pal, eight, engB, objTag);
}

bool LookupCached(uint64_t cacheTag, uint64_t& outKey) {
    const uint64_t mix = (cacheTag ^ (cacheTag >> 27)) * 0x94d049bb133111ebull;
    const size_t slotIdx = (size_t)(mix ^ (mix >> 31)) & kKeyCacheMask;
    const KeyCacheSlot& slot = keyCache[slotIdx];
    if (slot.epoch == keyCacheEpoch && slot.tag == cacheTag) {
        outKey = slot.key;
        return true;
    }
    return false;
}

uint64_t StoreCached(uint64_t cacheTag, uint64_t key) {
    const uint64_t mix = (cacheTag ^ (cacheTag >> 27)) * 0x94d049bb133111ebull;
    const size_t slotIdx = (size_t)(mix ^ (mix >> 31)) & kKeyCacheMask;
    KeyCacheSlot& slot = keyCache[slotIdx];
    slot.tag = cacheTag;
    slot.key = key;
    slot.epoch = keyCacheEpoch;
    return key;
}

uint64_t IdentifyCached(uint64_t cacheTag, const uint8_t* tile, const uint16_t* pal,
                        bool eight, bool engB, int layer, bool isObj) {
    uint64_t k = 0;
    if (LookupCached(cacheTag, k)) return k;
    k = isObj ? IdentifyObj(tile, pal, eight, engB, layer)
              : Identify(tile, pal, eight, engB, layer);
    return StoreCached(cacheTag, k);
}

void Finish(Pixel* pixels, const uint8_t* tags, const uint16_t* out, int y0, int y1) {
    for (int i = y0 * 256; i < y1 * 256; ++i) {
        Pixel& p = pixels[i];
        if (tags[i] != p.layer || p.color != out[i]) p.key = 0;
    }
}

bool WriteScan(const std::string& path) {
    if (!trace.scan || RomId().empty()) return false;
    // A row describes only visible, replaceable pixels on the last frame.
    struct Row { int count = 0, x = 0, y = 0; };
    using Id = std::pair<uint64_t, unsigned>;
    std::map<Id, Row> rows;
    for (int s = 0; s < 2; ++s) {
        const auto& frame = trace.pixels[s];
        for (size_t i = 0; i < frame.size(); ++i) {
            const Pixel& p = frame[i];
            if (!p.key) continue;
            const auto it = trace.checks.find(p.key);
            if (it == trace.checks.end() || !it->second) continue;
            const unsigned attrs = (unsigned)p.entry | (((unsigned)p.layer & 7u) << 16) |
                                   (((unsigned)p.engine & 1u) << 19) | ((unsigned)s << 20) |
                                   ((unsigned)p.depth << 21);
            auto& row = rows[{p.key, attrs}];
            if (row.count++ == 0) { row.x = (int)i % 256; row.y = (int)i / 256; }
        }
    }
    FILE* f = FileOpenUTF8(path.c_str(), "wbx");
    if (!f) return false;
    std::fprintf(f, "# ndshd-v1 rom=%s frame=%llu collisions=%u overflow=%u transparent=0\n",
                 RomId().c_str(), (unsigned long long)g_nds.frameCount, trace.collisions, trace.overflow);
    std::fprintf(f, "key,screen,engine,bg,bpp,tile,palette,hflip,vflip,x,y,pixels\n");
    for (const auto& item : rows) {
        const unsigned a = item.first.second;
        const auto& r = item.second;
        std::fprintf(f, "%s,%u,%c,%u,%u,%u,%u,%u,%u,%d,%d,%d\n", Hex(item.first.first).c_str(),
                     (a >> 20) & 1u, ((a >> 19) & 1u) ? 'B' : 'A', (a >> 16) & 7u,
                     a >> 21, a & 1023u, (a >> 12) & 15u, (a >> 10) & 1u, (a >> 11) & 1u,
                     r.x, r.y, r.count);
    }
    const bool ok = !std::ferror(f);
    if (std::fclose(f) != 0 || !ok) return false;

    // R1908: 可选像素级逆投影快照（供本地离线重绘切块流水线使用，未设环境变量时零开销）
    if (const char* dumpPath = std::getenv("HMDS_HD_DUMP_PIX"); dumpPath && *dumpPath) {
        FILE* df = FileOpenUTF8(dumpPath, "wb");
        if (df) {
            struct DumpHeader {
                char magic[4];
                uint32_t version;
                uint64_t rom;
                uint64_t frame;
                uint32_t width;
                uint32_t height;
            } hdr = { {'N','H','D','P'}, 1u, trace.rom, (uint64_t)g_nds.frameCount, 256u, 192u };
            std::fwrite(&hdr, sizeof(hdr), 1, df);
            for (int s = 0; s < 2; ++s) {
                std::vector<Pixel> clean(kPixels, Pixel{});
                const auto& frame = trace.pixels[s];
                if (frame.size() == (size_t)kPixels) {
                    for (int i = 0; i < kPixels; ++i) {
                        const Pixel& p = frame[(size_t)i];
                        if (p.key) {
                            const auto it = trace.checks.find(p.key);
                            if (it != trace.checks.end() && it->second) clean[(size_t)i] = p;
                        }
                    }
                }
                std::fwrite(clean.data(), sizeof(Pixel), (size_t)kPixels, df);
            }
            std::fclose(df);
        }
    }
    return true;
}
}
