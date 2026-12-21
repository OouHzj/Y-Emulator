#pragma once
#include <cstdint>
#include <string>
#include <memory>
class NDS;

namespace ndshd {
// Scratch data only. Never stored in NDS, VRAM or save states.
struct Pixel {
    uint64_t key;
    uint16_t color, entry;
    uint8_t layer, uv, depth, engine;
};
void Attach(NDS& nds);
void Invalidate(NDS& nds);
std::string RomId();
bool AdvanceRomId();
class Pack;
std::shared_ptr<Pack> PreparePack(const std::string& root, const std::string& id);
int InstallPack(std::shared_ptr<Pack> prepared);
void EnableScan();
void ConfigureRoot(const std::string& root);
int LoadPack(const std::string& root);
int PackSize();
int PackTileWidth();
int MatchedPixels();
int ProbeRomPack(const std::string& root, const std::string& romPath, int* outTileW = nullptr);
void Apply(int which, const uint16_t* base, int scale, uint16_t* dest);
bool ApplyOpaque(int which, const uint16_t* base, int scale, uint16_t* dest,
                 uint8_t* opaqueMask, bool& hasTranslucent);
void ApplyTranslucent(int which, const uint16_t* base, int scale, uint16_t* dest,
                      const uint8_t* opaqueMask);
bool WriteScan(const std::string& path);
Pixel* Begin(NDS& nds, uint16_t* out, int y0, int y1);
uint64_t Identify(const uint8_t* tile, const uint16_t* palette, bool eightBit, bool engineB, int layer);
uint64_t IdentifyObj(const uint8_t* tile, const uint16_t* palette, bool eightBit, bool engineB, int objTag);
// 帧内按 VRAM/PAL 写代数缓存的极速查询入口（消除扫描线 8× 重复哈希与扩展色表展开开销）
bool LookupCached(uint64_t cacheTag, uint64_t& outKey);
uint64_t StoreCached(uint64_t cacheTag, uint64_t key);
uint64_t IdentifyCached(uint64_t cacheTag, const uint8_t* tile, const uint16_t* palette,
                        bool eightBit, bool engineB, int layer, bool isObj);
void Finish(Pixel* pixels, const uint8_t* tags, const uint16_t* out, int y0, int y1);
}
