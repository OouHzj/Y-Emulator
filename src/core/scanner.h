// ============================================================================
// scanner.h —— ★ 第 72 轮：金手指自动化流水线 1/3「内存扫描器」
//   用法（测试模式，与 --test 组合；扫描发生在测试循环结束后）：
//     --scan-init  <状态文件>                    第一轮：全量 4MB 基线（size=4）
//     --scan-eq    <状态文件> <值> [size] [基线]  精确值（无基线 = 直接全扫）
//     --scan-gt    <状态文件> [基线]             比基线增大
//     --scan-lt    <状态文件> [基线]             比基线减小
//     --scan-same  <状态文件> [基线]             与基线相同（未变化）
//   状态文件（二进制）：`HMSc` + ver + size + count + count×(addr u32, val u32)。
//   ★ 扫描直接读 **物理主存**（金手指语义：patch 的就是这块；不经总线/DTCM 遮蔽）。
// ============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct ScanState {
    std::vector<uint32_t> addrs;   // 候选地址（完整 ARM9 地址，0x02000000 起）
    std::vector<uint32_t> vals;    // 上次扫描时的值（与 addrs 平行；基线用）
    int size = 4;
};

// 从物理主存建全量基线（size 步进对齐）
bool ScanInit(ScanState& st, const uint8_t* ram, uint32_t ramSize, int size);

// 过滤（就地）：mode 0=eq 1=gt 2=lt 3=same；rd = 物理主存读取（可直接传 ram 基址做转换）
int ScanFilter(ScanState& st, int mode, uint32_t val, const uint8_t* ram, uint32_t ramSize);

bool ScanSave(const ScanState& st, const std::string& path);
bool ScanLoad(ScanState& st, const std::string& path, std::string& err);

// 打印候选摘要（前 max 条 + 总数 + 按 64KB 分桶）
void ScanDump(const ScanState& st, int max);

// ★ 第 73 轮：定位-验证 —— 候选地址接写监视（谁写它、写什么、多频繁）
struct ScanHit { uint32_t frame; int cpu; uint32_t pc, addr; int size; uint32_t val; };
extern std::vector<ScanHit> g_scanHits;            // 命中记录（上限 4096，写满即止）
void ScanWatchSet(const ScanState& st);            // 装载候选（排序去重，仅主存范围）
void ScanWatchClear();
bool ScanWatchHit(uint32_t a, int size);           // 区间重叠命中判定（供 NDS::WriteMem 钩子）
void ScanVerifyReport();                           // 按地址聚合打印验证报告

// ★ 第 73 轮：一键生成 AR 码文本（候选地址 + 当前内存值）
bool ScanToAr(const ScanState& st, const uint8_t* ram, const std::string& outPath,
              const std::string& cheatName);
