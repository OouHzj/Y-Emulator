// ============================================================================
// memstat.h —— ★ 第 143 轮：内存 HUD / 预算
//
//   用户的原话是"内存占用尽可能小"。要让它可验收，得先能**说清占了多少、占在哪**：
//     · 进程级：工作集（Working Set）/ 私有提交（Private）—— 从系统取，不自己估
//     · 子系统级：各核的固定缓冲（帧缓冲/内存区）、倒带环、录像状态、金手指库
//   这里只做"取数 + 记账 + 格式化"，不碰绘制；HUD/面板/日志都读同一份数据。
//
//   ★ 分工：进程级的数只能从系统拿（GetProcessMemoryInfo）；子系统级的数由**各模块自己报**
//     （例如倒带环报 RewindBuffer::Bytes()），集中在这里汇总，避免"面板上写的和实际不一致"。
// ============================================================================
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct MemProcessInfo {
    size_t workingSetBytes = 0;   // 工作集（实际驻留）
    size_t privateBytes = 0;      // 私有提交
    size_t peakWorkingSetBytes = 0;
    bool   ok = false;            // 取不到就是 false（不编造数字）
};

// 进程内存（Win32 GetProcessMemoryInfo；取不到返回 ok=false）
MemProcessInfo MemGetProcessInfo();

// 把字节数格式化成 "512 B" / "1.5 KB" / "12.3 MB"（人类可读，考卷有精确断言）
std::string MemFormat(size_t bytes);

// ---- 子系统记账 ----
struct MemItem {
    std::string name;             // "帧缓冲"/"倒带环"/"录像状态"…
    size_t bytes = 0;
    std::string note;             // 可选补充（例如"16 份 / 上限 64MB"）
};

class MemBudget {
public:
    void Clear() { mItems.clear(); }
    void Add(const std::string& name, size_t bytes, const std::string& note = std::string());
    size_t Total() const;
    const std::vector<MemItem>& Items() const { return mItems; }
    // 生成多行文本（日志/导出用；面板只取数字自己排版）
    std::string Report(const MemProcessInfo& pi) const;

private:
    std::vector<MemItem> mItems;
};

// 预算判定：超过上限返回 true（用于日志告警；不是硬限制）
bool MemOverBudget(size_t bytes, size_t limitBytes);
