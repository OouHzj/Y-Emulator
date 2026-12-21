// ============================================================================
// core_perf.cpp —— R1262：**各核 RunFrame 耗时基线**
//
//   为什么需要：`--perf-bench`（R306）测的是**呈现链路**（摆屏/放大/颜色转换），
//   **不含模拟器本身**。所以"哪个核最慢"这个问题一直没人回答过 ——
//   而它是后续优化的唯一入口：不测就不知道该往哪优化。
//
//   测什么：给定核 + ROM，跑 N 帧**纯模拟**，报告：
//     · 总耗时 / 每帧毫秒 / 等效 FPS
//     · 帧耗时**波动**（最大/最小）—— 只看平均会掩盖卡顿
//     · 首次载入耗时（不含在跑帧里，单独报）
//
//   **测法要点**（不做就会得到假数据）：
//     ① 先跑 WARMUP 帧再计时 —— 第一帧通常要建表/分配，混进去会虚高；
//     ② 用**单调时钟**（steady_clock），不用 system_clock；
//     ③ 计时区间**只包 RunFrame**，不含 SaveState/取画面。
// ============================================================================
#include "core_api.h"

#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <vector>

int RunCorePerf(const char* id, const char* rom, int frames);

int RunCorePerf(const char* id, const char* rom, int frames)
{
    SetConsoleOutputCP(CP_UTF8);

    IEmulatorCore* c = CoreById(id);
    if (!c) {
        std::printf("core-perf %s: 未知核\n", id);
        return 2;
    }
    if (!rom || !rom[0]) {
        std::printf("用法：--core-perf <核> <rom> [frames]\n");
        return 2;
    }
    if (frames <= 0) frames = 600;

    // R1263: 分项计时（环境变量开关，默认关）
    {
        extern bool g_perfDetailOn;
        extern unsigned long long g_perfCpuNs, g_perfSndNs, g_perfRenderNs;
        const char* d = std::getenv("HMDS_PERF_DETAIL");
        g_perfDetailOn = (d && d[0] == '1');
        g_perfCpuNs = g_perfSndNs = g_perfRenderNs = 0;
        // R1263d: 真正打开 GBA 的成员开关（否则计时器永远是 0）
        if (g_perfDetailOn) { g_gba.perfDetail = true; g_gba.PerfReset(); }
        // R1266: NDS 也支持分项
        {
            extern bool g_ndsPerfDetailOn;
            extern unsigned long long g_ndsPerfArm9Ns, g_ndsPerfArm7Ns;
            extern unsigned long long g_ndsPerfSpuNs, g_ndsPerfRenderNs;
            g_ndsPerfDetailOn = g_perfDetailOn;
            g_ndsPerfArm9Ns = g_ndsPerfArm7Ns = g_ndsPerfSpuNs = g_ndsPerfRenderNs = 0;
            if (g_perfDetailOn) { g_nds.perfDetail = true; g_nds.PerfReset(); }
        }
    }

    std::string err;
    const auto t0 = std::chrono::steady_clock::now();
    if (!c->LoadROM(rom, err)) {
        std::printf("core-perf %s: 载入失败 %s\n", id, err.c_str());
        return 2;
    }
    const auto t1 = std::chrono::steady_clock::now();
    const double loadMs =
        std::chrono::duration<double, std::milli>(t1 - t0).count();

    c->Reset();

    // ① 预热：不进计时
    const int kWarm = 90;   // R1264c: 30 帧不够 —— nds 的冷启动尖峰一直延到第 7 帧
    for (int i = 0; i < kWarm; i++) c->RunFrame();

    // ② 逐帧计时，记录波动
    std::vector<double> perFrame;
    perFrame.reserve((size_t)frames);
    const auto t2 = std::chrono::steady_clock::now();
    for (int i = 0; i < frames; i++) {
        const auto a = std::chrono::steady_clock::now();
        c->RunFrame();
        const auto b = std::chrono::steady_clock::now();
        perFrame.push_back(std::chrono::duration<double, std::milli>(b - a).count());
    }
    const auto t3 = std::chrono::steady_clock::now();
    const double totalMs = std::chrono::duration<double, std::milli>(t3 - t2).count();

    double mn = 1e18, mx = 0.0, sum = 0.0;
    size_t mxAt = 0;
    for (size_t i = 0; i < perFrame.size(); i++) {
        const double v = perFrame[i];
        if (v < mn) mn = v;
        if (v > mx) { mx = v; mxAt = i; }
        sum += v;
    }
    // R1264: 尖峰不止一处时只看 max 会漏 —— 统计"超过 2×avg"的帧
    const double avgTmp = perFrame.empty() ? 0.0 : sum / (double)perFrame.size();
    // R1264c: 分段统计（三等分）—— 同一 ROM 不同阶段负载可能差很多
    double segAvg[3] = { 0, 0, 0 };
    if (!perFrame.empty()) {
        const size_t n = perFrame.size();
        for (int seg = 0; seg < 3; seg++) {
            const size_t a = n * (size_t)seg / 3;
            const size_t b = n * (size_t)(seg + 1) / 3;
            double s2 = 0.0;
            size_t c = 0;
            for (size_t i = a; i < b; i++) { s2 += perFrame[i]; c++; }
            segAvg[seg] = c ? s2 / (double)c : 0.0;
        }
    }
    int spikes = 0;
    size_t firstSpike = 0;
    bool hasSpike = false;
    std::string spikeList;      // R1264b: 前 16 个尖峰帧号
    for (size_t i = 0; i < perFrame.size(); i++) {
        if (avgTmp > 0.0 && perFrame[i] > avgTmp * 2.0) {
            spikes++;
            if (!hasSpike) { firstSpike = i; hasSpike = true; }
            if (spikes <= 16) {
                char b[24];
                std::snprintf(b, sizeof(b), "%s%d", spikes > 1 ? "," : "", (int)i);
                spikeList += b;
            }
        }
    }
    // R1263d: 把成员累计值搬到全局量（分项报告读的是全局量）
    if (g_gba.perfDetail) {
        extern unsigned long long g_perfCpuNs, g_perfSndNs, g_perfRenderNs;
        g_perfCpuNs = g_gba.perfCpuNs;
        g_perfSndNs = g_gba.perfSndNs;
        g_perfRenderNs = g_gba.perfRenderNs;
        g_gba.perfDetail = false;   // 测完就关，别影响后续
    }
    // R1266: NDS 汇总（四项，各自的语义见 nds_boot.cpp 注释）
    if (g_nds.perfDetail) {
        extern unsigned long long g_ndsPerfArm9Ns, g_ndsPerfArm7Ns;
        extern unsigned long long g_ndsPerfSpuNs, g_ndsPerfRenderNs;
        g_ndsPerfArm9Ns = g_nds.perfArm9Ns;
        g_ndsPerfArm7Ns = g_nds.perfArm7Ns;
        g_ndsPerfSpuNs = g_nds.perfSpuNs;
        g_ndsPerfRenderNs = g_nds.perfRenderNs;
        g_nds.perfDetail = false;
    }

    const double avg = perFrame.empty() ? 0.0 : sum / (double)perFrame.size();
    const double fps = (avg > 0.0) ? (1000.0 / avg) : 0.0;

    // R1263: 分项（只有实现了分项计时的核才有非零值；其余核全 0 则不打印）
    extern bool g_perfDetailOn;
    extern unsigned long long g_perfCpuNs, g_perfSndNs, g_perfRenderNs;
    if (g_perfDetailOn && (g_perfCpuNs + g_perfSndNs + g_perfRenderNs) > 0) {
        const double cpuMs = g_perfCpuNs / 1e6;
        const double sndMs = g_perfSndNs / 1e6;
        const double renMs = g_perfRenderNs / 1e6;
        const double sum = cpuMs + sndMs + renMs;
        std::printf("  分项：CPU %.1fms（%.0f%%）· 音频 %.1fms（%.0f%%）· 渲染 %.1fms（%.0f%%）· 合计 %.1fms\n",
                    cpuMs, sum > 0 ? cpuMs * 100.0 / sum : 0.0,
                    sndMs, sum > 0 ? sndMs * 100.0 / sum : 0.0,
                    renMs, sum > 0 ? renMs * 100.0 / sum : 0.0, sum);
    }
    // R1266: NDS 四项（ARM9 含 PPU —— PpuClock 在 cpu9.Step 里，拆不开）
    {
        extern unsigned long long g_ndsPerfArm9Ns, g_ndsPerfArm7Ns;
        extern unsigned long long g_ndsPerfSpuNs, g_ndsPerfRenderNs;
        if ((g_ndsPerfArm9Ns + g_ndsPerfArm7Ns + g_ndsPerfSpuNs + g_ndsPerfRenderNs) > 0) {
            const double a9 = g_ndsPerfArm9Ns / 1e6, a7 = g_ndsPerfArm7Ns / 1e6;
            const double sp = g_ndsPerfSpuNs / 1e6, rd = g_ndsPerfRenderNs / 1e6;
            const double s4 = a9 + a7 + sp + rd;
            std::printf("  NDS 分项：ARM9(含PPU) %.1fms（%.0f%%）· ARM7 %.1fms（%.0f%%）· "
                        "SPU %.1fms（%.0f%%）· 渲染 %.1fms（%.0f%%）\n",
                        a9, s4 > 0 ? a9 * 100.0 / s4 : 0.0,
                        a7, s4 > 0 ? a7 * 100.0 / s4 : 0.0,
                        sp, s4 > 0 ? sp * 100.0 / s4 : 0.0,
                        rd, s4 > 0 ? rd * 100.0 / s4 : 0.0);
        }
    }


    // R1635: \u50cf\u7d20\u65ad\u8a00 \u2014\u2014 \u6ca1\u753b\u9762\u7684\u57fa\u51c6\u6ca1\u610f\u4e49
    long long pxNonUniform = 0;
    {
        IEmulatorCore* pc = CoreById(id);
        if (pc) {
            for (int sc = 0; sc < pc->ScreenCount(); sc++) {
                const u16* fb = pc->GetScreen(sc);
                if (!fb) continue;
                const int w = pc->ScreenWidth(), h = pc->ScreenHeight();
                const u16 base = fb[0];
                for (int i = 0; i < w * h; i++) if (fb[i] != base) pxNonUniform++;
            }
        }
    }

    std::printf("core-perf %s: rom=%s frames=%d load=%.1fms total=%.1fms avg=%.3fms "
                "min=%.3fms max=%.3fms fps=%.1f slowestAt=%d spikes=%d px=%lld",
                id, rom, frames, loadMs, totalMs, avg, mn, mx, fps,
                (int)mxAt, spikes, pxNonUniform);
    if (hasSpike) std::printf(" spikeFrames=[%s]", spikeList.c_str());
    std::printf("\n");
    // R1264c: 分段 —— 三段差得多说明负载在变，单看总 avg 会骗人
    if (!perFrame.empty()) {
        std::printf("  分段：前 %.3fms · 中 %.3fms · 后 %.3fms（差 %.0f%%）\n",
                    segAvg[0], segAvg[1], segAvg[2],
                    segAvg[0] > 0.0 ? (segAvg[2] - segAvg[0]) * 100.0 / segAvg[0] : 0.0);
    }

    // 等效 FPS < 60 说明这个核在这台机器上跑不满实时
    // R1635: \u753b\u9762\u4e3a\u7a7a \u21d2 \u8fd9\u6b21\u8ba1\u65f6\u6ca1\u610f\u4e49
    if (pxNonUniform == 0) {
        std::printf("  [BAD] \u753b\u9762\u4e3a\u7a7a\uff08px=0\uff09\uff0c\u672c\u6b21\u8ba1\u65f6\u4e0d\u4ee3\u8868\u771f\u5b9e\u6e32\u67d3\u6210\u672c\n");
        return 2;
    }

    if (fps < 60.0) {
        std::printf("  注意：等效 %.1f FPS < 60（该核单线程跑不满实时）\n", fps);
    }
    return 0;
}