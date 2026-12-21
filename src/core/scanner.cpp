// ============================================================================
// scanner.cpp —— 内存扫描器实现（见 scanner.h 头注）
// ============================================================================
#include "scanner.h"
#include "common.h"
#include <cstdio>
#include <cstring>
#include <algorithm>

namespace {
constexpr uint32_t kMagic = 0x634D48;   // 'HMS'c
constexpr uint32_t kVer   = 1;

inline uint32_t Rd(const uint8_t* ram, uint32_t off, int size)
{
    if (size == 1) return ram[off];
    if (size == 2) return (uint32_t)(ram[off] | (ram[off + 1] << 8));
    return (uint32_t)(ram[off] | (ram[off + 1] << 8) | ((uint32_t)ram[off + 2] << 16) | ((uint32_t)ram[off + 3] << 24));
}
}

// ============================================================================
// ★ 第 73 轮：定位-验证 + AR 码生成
// ============================================================================
std::vector<ScanHit> g_scanHits;
static std::vector<uint32_t> g_watchSet;   // 排序后的候选地址

void ScanWatchSet(const ScanState& st)
{
    g_watchSet = st.addrs;
    std::sort(g_watchSet.begin(), g_watchSet.end());
    g_watchSet.erase(std::unique(g_watchSet.begin(), g_watchSet.end()), g_watchSet.end());
    g_scanHits.clear();
    LOGI("扫描验证: 已装载 %zu 个候选地址进写监视", g_watchSet.size());
}

void ScanWatchClear() { g_watchSet.clear(); g_scanHits.clear(); }

bool ScanWatchHit(uint32_t a, int size)
{
    if (g_watchSet.empty() || g_scanHits.size() >= 4096) return false;
    if (a < 0x02000000u || a >= 0x02400000u) return false;      // 仅主存范围
    for (int k = 0; k < size; k++) {
        uint32_t x = a + (uint32_t)k;
        if (std::binary_search(g_watchSet.begin(), g_watchSet.end(), x)) return true;
    }
    return false;
}

void ScanVerifyReport()
{
    LOGI("扫描验证: 命中 %zu 条（上限 4096）", g_scanHits.size());
    // 按地址聚合
    std::sort(g_scanHits.begin(), g_scanHits.end(),
              [](const ScanHit& x, const ScanHit& y){ return x.addr < y.addr; });
    size_t i = 0, shown = 0;
    while (i < g_scanHits.size() && shown < 32) {
        size_t j = i;
        uint32_t mn = g_scanHits[i].val, mx = g_scanHits[i].val;
        uint32_t f0 = g_scanHits[i].frame, f1 = g_scanHits[i].frame;
        uint32_t pc0 = g_scanHits[i].pc, pc1 = g_scanHits[i].pc;
        while (j < g_scanHits.size() && g_scanHits[j].addr == g_scanHits[i].addr) {
            if (g_scanHits[j].val < mn) mn = g_scanHits[j].val;
            if (g_scanHits[j].val > mx) mx = g_scanHits[j].val;
            f1 = g_scanHits[j].frame; pc1 = g_scanHits[j].pc;
            j++;
        }
        LOGI("    0x%08X: 写 %zu 次 帧[%u..%u] PC 首=0x%08X 末=0x%08X 值[0x%X..0x%X]%s",
             g_scanHits[i].addr, j - i, f0, f1, pc0, pc1, mn, mx,
             (j - i) > 30 ? "  ← 高频写（计数器/动画状态）" : ((j-i) <= 2 ? "  ← 极少写（配置/一次性）" : ""));
        i = j; shown++;
    }
    if (g_scanHits.size() >= 4096) LOGW("扫描验证: 命中已达上限（4096），结论可能不完整");
}

bool ScanToAr(const ScanState& st, const uint8_t* ram, const std::string& outPath,
              const std::string& cheatName)
{
    FILE* f = fopen(outPath.c_str(), "w");
    if (!f) return false;
    fprintf(f, "# %s（由内存扫描器生成 %zu 条）\n", cheatName.c_str(), st.addrs.size());
    for (size_t i = 0; i < st.addrs.size(); i++) {
        uint32_t off = st.addrs[i] - 0x02000000u;
        uint32_t v = Rd(ram, off, st.size);
        if (st.size == 4)      fprintf(f, "%08X %08X\n", st.addrs[i] & 0x0FFFFFFFu, v);
        else if (st.size == 2) fprintf(f, "1%07X %08X\n", st.addrs[i] & 0x0FFFFFFFu, v);
        else                   fprintf(f, "2%07X %08X\n", st.addrs[i] & 0x0FFFFFFFu, v);
    }
    fclose(f);
    LOGI("扫描: 已生成 AR 码 %s（%zu 条，名称「%s」）", outPath.c_str(), st.addrs.size(), cheatName.c_str());
    return true;
}

bool ScanInit(ScanState& st, const uint8_t* ram, uint32_t ramSize, int size)
{
    if (!ram || (size != 1 && size != 2 && size != 4)) return false;
    st.size = size;
    st.addrs.clear(); st.vals.clear();
    uint32_t n = ramSize / (uint32_t)size;
    st.addrs.reserve(n);
    st.vals.reserve(n);
    for (uint32_t off = 0; off + (uint32_t)size <= ramSize; off += (uint32_t)size) {
        st.addrs.push_back(0x02000000u + off);
        st.vals.push_back(Rd(ram, off, size));
    }
    return true;
}

int ScanFilter(ScanState& st, int mode, uint32_t val, const uint8_t* ram, uint32_t ramSize)
{
    size_t w = 0;
    int kept = 0;
    for (size_t i = 0; i < st.addrs.size(); i++) {
        uint32_t off = st.addrs[i] - 0x02000000u;
        if (off + (uint32_t)st.size > ramSize) continue;          // 越界丢弃
        uint32_t cur = Rd(ram, off, st.size);
        bool ok;
        switch (mode) {
            case 0: ok = (cur == val); break;
            case 1: ok = (cur > st.vals[i]); break;
            case 2: ok = (cur < st.vals[i]); break;
            default: ok = (cur == st.vals[i]); break;             // 3 = same
        }
        if (ok) {
            st.addrs[w] = st.addrs[i];
            st.vals[w] = cur;                                      // 基线滚动更新
            w++; kept++;
        }
    }
    st.addrs.resize(w);
    st.vals.resize(w);
    return kept;
}

bool ScanSave(const ScanState& st, const std::string& path)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    uint32_t magic = kMagic, ver = kVer, size = (uint32_t)st.size, count = (uint32_t)st.addrs.size();
    fwrite(&magic, 4, 1, f); fwrite(&ver, 4, 1, f); fwrite(&size, 4, 1, f); fwrite(&count, 4, 1, f);
    for (size_t i = 0; i < st.addrs.size(); i++) {
        fwrite(&st.addrs[i], 4, 1, f);
        fwrite(&st.vals[i], 4, 1, f);
    }
    fclose(f);
    LOGI("扫描: 状态已写入 %s（size=%d 候选 %zu）", path.c_str(), st.size, st.addrs.size());
    return true;
}

bool ScanLoad(ScanState& st, const std::string& path, std::string& err)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { err = "无基线文件（先 --scan-init 或 --scan-eq 建状态）"; return false; }
    uint32_t magic, ver, size, count;
    if (fread(&magic, 4, 1, f) != 1 || magic != kMagic) { fclose(f); err = "不是扫描状态文件"; return false; }
    if (fread(&ver, 4, 1, f) != 1 || ver != kVer)       { fclose(f); err = "版本不兼容"; return false; }
    if (fread(&size, 4, 1, f) != 1 || fread(&count, 4, 1, f) != 1) { fclose(f); err = "头不完整"; return false; }
    if (size < 1 || size > 4 || count > 0x1000000u)     { fclose(f); err = "头字段异常"; return false; }
    st.size = (int)size;
    st.addrs.resize(count); st.vals.resize(count);
    for (uint32_t i = 0; i < count; i++) {
        if (fread(&st.addrs[i], 4, 1, f) != 1 || fread(&st.vals[i], 4, 1, f) != 1) {
            fclose(f); err = "数据不完整"; return false;
        }
    }
    fclose(f);
    return true;
}

void ScanDump(const ScanState& st, int max)
{
    if (max <= 0) max = 64;
    size_t n = st.addrs.size();
    LOGI("扫描: 候选 %zu 条（size=%d）", n, st.size);
    // 64KB 分桶
    uint32_t bucket[64] = {};
    for (size_t i = 0; i < n; i++) bucket[(st.addrs[i] - 0x02000000u) >> 16 & 63]++;
    LOGI("扫描: 64KB 分桶（前 8 个非零）:");
    int shown = 0;
    for (int i = 0; i < 64 && shown < 8; i++)
        if (bucket[i]) { LOGI("    0x%08X..  %u 条", 0x02000000u + ((uint32_t)i << 16), bucket[i]); shown++; }
    size_t show = n < (size_t)max ? n : (size_t)max;
    for (size_t i = 0; i < show; i++)
        LOGI("    [%3zu] 0x%08X = 0x%X", i, st.addrs[i], st.vals[i]);
    if (n > (size_t)max) LOGI("    …（其余 %zu 条见状态文件）", n - (size_t)max);
}
