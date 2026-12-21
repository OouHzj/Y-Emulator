// memstat.cpp —— 内存统计实现（★ 第 143 轮）
#include "memstat.h"

#include <cstdio>
#include <cstring>

#ifdef _WIN32
#include <windows.h>
// PROCESS_MEMORY_COUNTERS 在 psapi.h 里；为了不引入 psapi.lib，这里按结构体布局自己声明，
// 并从 kernel32 动态取 K32GetProcessMemoryInfo（Win7+ 都在 kernel32 里）。
typedef struct {
    DWORD  cb;
    DWORD  PageFaultCount;
    SIZE_T PeakWorkingSetSize;
    SIZE_T WorkingSetSize;
    SIZE_T QuotaPeakPagedPoolUsage;
    SIZE_T QuotaPagedPoolUsage;
    SIZE_T QuotaPeakNonPagedPoolUsage;
    SIZE_T QuotaNonPagedPoolUsage;
    SIZE_T PagefileUsage;
    SIZE_T PeakPagefileUsage;
} PMC_LOCAL;
typedef BOOL (WINAPI *PFN_GetPMI)(HANDLE, PMC_LOCAL*, DWORD);
#endif

MemProcessInfo MemGetProcessInfo()
{
    MemProcessInfo r;
#ifdef _WIN32
    static PFN_GetPMI fn = nullptr;
    static bool tried = false;
    if (!tried) {
        tried = true;
        HMODULE k = GetModuleHandleA("kernel32.dll");
        if (k) {
            fn = (PFN_GetPMI)GetProcAddress(k, "K32GetProcessMemoryInfo");
            if (!fn) fn = (PFN_GetPMI)GetProcAddress(k, "GetProcessMemoryInfo");
        }
    }
    if (!fn) return r;
    PMC_LOCAL pmc = {};
    pmc.cb = sizeof(pmc);
    if (!fn(GetCurrentProcess(), &pmc, sizeof(pmc))) return r;
    r.workingSetBytes = (size_t)pmc.WorkingSetSize;
    r.privateBytes = (size_t)pmc.PagefileUsage;      // 私有提交
    r.peakWorkingSetBytes = (size_t)pmc.PeakWorkingSetSize;
    r.ok = true;
#endif
    return r;
}

std::string MemFormat(size_t bytes)
{
    char b[48];
    if (bytes < 1024) {
        snprintf(b, sizeof(b), "%zu B", bytes);
    } else if (bytes < 1024 * 1024) {
        // 小数一位，但 1024 的整数倍时省掉 ".0"
        const double kb = (double)bytes / 1024.0;
        if (kb < 10.0) snprintf(b, sizeof(b), "%.1f KB", kb);
        else           snprintf(b, sizeof(b), "%.0f KB", kb);
    } else {
        const double mb = (double)bytes / (1024.0 * 1024.0);
        snprintf(b, sizeof(b), "%.1f MB", mb);
    }
    return std::string(b);
}

void MemBudget::Add(const std::string& name, size_t bytes, const std::string& note)
{
    MemItem it;
    it.name = name;
    it.bytes = bytes;
    it.note = note;
    mItems.push_back(it);
}

size_t MemBudget::Total() const
{
    size_t t = 0;
    for (const auto& i : mItems) t += i.bytes;
    return t;
}

std::string MemBudget::Report(const MemProcessInfo& pi) const
{
    std::string s;
    char line[256];
    s += "=== 进程内存 ===\n";
    if (pi.ok) {
        snprintf(line, sizeof(line), "工作集: %s   私有提交: %s   峰值工作集: %s\n",
                 MemFormat(pi.workingSetBytes).c_str(), MemFormat(pi.privateBytes).c_str(),
                 MemFormat(pi.peakWorkingSetBytes).c_str());
    } else {
        snprintf(line, sizeof(line), "（系统未提供进程内存信息）\n");
    }
    s += line;
    s += "=== 子系统记账 ===\n";
    for (const auto& i : mItems) {
        if (i.note.empty())
            snprintf(line, sizeof(line), "  %-16s %10s\n", i.name.c_str(), MemFormat(i.bytes).c_str());
        else
            snprintf(line, sizeof(line), "  %-16s %10s  (%s)\n", i.name.c_str(), MemFormat(i.bytes).c_str(), i.note.c_str());
        s += line;
    }
    snprintf(line, sizeof(line), "  合计             %10s\n", MemFormat(Total()).c_str());
    s += line;
    return s;
}

bool MemOverBudget(size_t bytes, size_t limitBytes)
{
    return limitBytes > 0 && bytes > limitBytes;
}
