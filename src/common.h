// common.h - 基础类型与日志
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include <functional>

// ---- ★ 第 99 轮：UTF-8 路径文件打开（跨平台统一入口）----
// Windows：中文路径必须转宽字符 _wfopen；其他平台直接 fopen。核心与外壳共用。
#ifdef _WIN32
#include <windows.h>
static inline FILE* FileOpenUTF8(const char* path, const char* mode)
{
    int len = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    if (len <= 0) return nullptr;
    std::wstring w((size_t)len, 0);
    MultiByteToWideChar(CP_UTF8, 0, path, -1, &w[0], len);
    wchar_t wm[8] = {0};
    for (int k = 0; mode[k] && k < 7; k++) wm[k] = (wchar_t)mode[k];
    return _wfopen(w.c_str(), wm);
}
#else
static inline FILE* FileOpenUTF8(const char* path, const char* mode)
{
    return fopen(path, mode);
}
// R1211c: 非 Windows 平台的控制台垫片 —— 多个核心只为这一句就 include <windows.h>，
// 而安卓端编的是同一套源。这里提供等价物，Windows 侧行为不变。
#ifndef CP_UTF8
#define CP_UTF8 65001u
#endif
static inline int SetConsoleOutputCP(unsigned) { return 1; }
#endif

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   s8;
typedef int16_t  s16;
typedef int32_t  s32;
typedef int64_t  s64;

// ---- 日志 ----
enum class LogLevel { Debug, Info, Warn, Error };
void LogInit(const char* path);
void LogWrite(LogLevel lv, const char* fmt, ...);
// ★ 第 256 轮：日志分级（低于该级别不落盘）。默认 Debug = 保持旧行为。
void     LogSetLevel(LogLevel lv);
LogLevel LogGetLevel();
bool     LogLevelFromName(const char* name, LogLevel* out);
// ★ 第 258 轮：按模块过滤（逗号分隔前缀；空 = 不过滤）
void     LogSetFilter(const char* prefixes);
const char* LogGetFilter();
// ★ 第 269 轮：日志脱敏（把绝对路径替换成 <path>，默认关；给"要把日志发出去"的用户）
void     LogSetRedact(bool on);
bool     LogGetRedact();

#define LOGD(...) LogWrite(LogLevel::Debug, __VA_ARGS__)
#define LOGI(...) LogWrite(LogLevel::Info,  __VA_ARGS__)
#define LOGW(...) LogWrite(LogLevel::Warn,  __VA_ARGS__)
#define LOGE(...) LogWrite(LogLevel::Error, __VA_ARGS__)

// ---- 位操作 ----
static inline u32 RotateRight(u32 v, u32 n) { n &= 31; return n ? ((v >> n) | (v << (32 - n))) : v; }
static inline u32 BitCount(u32 v) { v = v - ((v >> 1) & 0x55555555); v = (v & 0x33333333) + ((v >> 2) & 0x33333333); return (((v + (v >> 4)) & 0x0F0F0F0F) * 0x01010101) >> 24; }

// ---- 指令追踪（调试用）----
inline bool g_traceOn = false;
inline int  g_traceCount = 0;
inline int  g_traceLimit = 0;
inline int  g_traceCPU = -1;   // -1 = 全部
inline bool g_guard = false;
inline bool g_guardFired = false;
inline bool g_irqLog = false;   // 记录 IME/IE 写入（调试）
inline bool g_noArm7Irq = false;
inline bool g_ipcFifoLog = false;   // 记录 IPC FIFO 收发   // 实验开关：屏蔽 ARM7 硬件中断投递
// 第 19 轮：停机/中断语义（**默认开启**，见本轮实测结论；用 --no-* 可关闭做 A/B）
//   依据：两核的空闲原语都是 `{关中断; Halt/WFI; 循环}`（ARM7 0x037FDC10、ARM9 0x02143660），
//   循环本身把 I 置 1 且从不恢复 ⇒ 若停机唤醒不取中断，循环永远无法退出（实测 99.8% 的
//   唤醒都被 I 屏蔽）。故：
//   g_haltWakeIrq (默认 true)：停机被中断事件唤醒时，若 IME&IE&IF 成立则立即取 IRQ。
//   g_haltSkipBx  (默认 true)：停机点前移 —— 若调用者下一条指令是 `BX LR`，就把停机点设为
//                  调用者的 LR 目标（等价于"先替它执行了那条 BX LR"），使续点不依赖 LR，
//                   避免唤醒时同模式嵌套中断覆盖 LR 后跳野地址（第 18/19 轮自环根因）。
//   g_haltInSvc   (默认 false)：保留为参考实验——SWI6 在 SVC/BIOS 上下文停机；实测会让
//                  RTOS 把"BIOS 地址"存进线程上下文（0x037FB470 写 +0x40=0x0C），恢复即跑飞。
inline bool g_haltWakeIrq = true;
inline bool g_haltSkipBx = true;
inline bool g_haltInSvc = false;
inline u32 g_pcLogAddrs[8] = {};   // 命中这些地址时记录寄存器（调试）
inline int g_pcLogN = 0;
inline int g_pcLogCount = 0;
inline bool g_ringFrozen = false;
inline bool g_spGuardFired = false;   // 命中 PC 后冻结环形缓冲，保留"事发前"指令流
inline u32 g_watchLo = 0, g_watchHi = 0;   // 监视写入的地址范围（调试）
inline u32 g_watchVal = 0;   // 监视写入的值（调试：任何地址写入该 32 位值时记录）
// 第 25 轮新增：读监视（此前只有写监视）。I/O 读（KEYINPUT/EXTKEYIN/DISPSTAT…）只有"谁在读、
// 读了多少次"才能判断游戏是否卡在等输入/等硬件，故补一个读探针。
inline u32 g_rwatchLo = 0, g_rwatchHi = 0;
inline int g_rwatchCount = 0;
inline int g_rwatchLimit = 3000;
inline bool g_poke7On = false;   // 调试实验：每 chunk 向 ARM7 写值（可多次指定 --poke7，最多 4 条）
inline int  g_poke7N = 0;
inline u32  g_poke7Addr[4] = {};
inline u32  g_poke7Val[4] = {};
inline int  g_poke7Size[4] = {2, 2, 2, 2};
inline bool g_io7Trap = false;   // 临时调试：io7 被 F7xx 递减序列污染时抓现场（一次性）
inline int  g_ringSize = 0;    // >0 时启用环形追踪（只保留最后 N 条）
struct TraceRec { int cpu; bool thumb; u32 pc, op, r[16]; u32 cpsr; };
inline TraceRec* g_ring = nullptr;
inline int g_ringPos = 0, g_ringFilled = 0;
inline u32 g_curCpsr[2] = {};      // 最近一次执行指令时的 CPSR（调试用）
inline void TraceInstr(int cpu, u32 pc, u32 op, bool thumb, const u32* regs)
{
    if (g_traceCPU >= 0 && cpu != g_traceCPU) return;
    if (g_ringFrozen) return;
    if (g_ringSize > 0) {
        TraceRec& t = g_ring[g_ringPos];
        t.cpu = cpu; t.thumb = thumb; t.pc = pc; t.op = op;
        t.cpsr = g_curCpsr[cpu];
        for (int i = 0; i < 16; i++) t.r[i] = regs[i];
        g_ringPos = (g_ringPos + 1) % g_ringSize;
        if (g_ringFilled < g_ringSize) g_ringFilled++;
        return;
    }
    if (!g_traceOn || g_traceCount >= g_traceLimit) return;
    g_traceCount++;
    static FILE* f = nullptr;
    if (!f) f = fopen("trace.txt", "w");
    if (f) fprintf(f, "cpu%d %s %08X op=%08X r0=%08X r1=%08X r2=%08X r3=%08X r12=%08X sp=%08X lr=%08X\n",
                   cpu, thumb ? "T" : "A", pc, op, regs[0], regs[1], regs[2], regs[3], regs[12], regs[13], regs[14]);
}

inline void DumpRing(const char* path)
{
    if (!g_ring || g_ringFilled == 0) return;
    FILE* f = fopen(path, "w");
    if (!f) return;
    int start = (g_ringFilled < g_ringSize) ? 0 : g_ringPos;
    for (int i = 0; i < g_ringFilled; i++) {
        TraceRec& t = g_ring[(start + i) % g_ringSize];
        fprintf(f, "%d\t%d\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\t%08X\n",
                t.cpu, t.thumb ? 1 : 0, t.pc, t.op, t.r[0], t.r[1], t.r[2], t.r[3], t.r[4], t.r[5], t.r[6], t.r[7],
                t.r[8], t.r[9], t.r[10], t.r[11], t.r[12], t.r[13], t.r[14], t.cpsr);
    }
    fclose(f);
}

// ---- 第 29 轮：精确 PC 执行计数（--pccount）----
// 与 --pclog 的区别：pclog 对同 (r0,r1,r2,r3,sp) 状态去重，无法当执行次数用；本表每次取指都 +1。
inline u32 g_pcCountAddr[8] = {};
inline u64 g_pcCountHit[2][8] = {};
inline int g_pcCountN = 0;

// ---- PC 直方图（调试：找出自旋热点）----
inline bool g_histOn = false;
struct HistEntry { u32 pc; u32 cnt; };
inline HistEntry* g_hist[2] = {nullptr, nullptr};
inline void HistAdd(int cpu, u32 pc)
{
    HistEntry* tb = g_hist[cpu];
    if (!tb) return;
    u32 h = (pc ^ (pc >> 12) ^ (pc >> 4)) & 0xFFFF;
    for (int i = 0; i < 8; i++) {
        HistEntry& e = tb[(h + i) & 0xFFFF];
        if (e.cnt == 0) { e.pc = pc; e.cnt = 1; return; }
        if (e.pc == pc) { e.cnt++; return; }
    }
}