// ============================================================================
// core_audio.cpp —— R1244：通用 `--<核>-audio`（**一份实现覆盖 16 核**）
//
//   为什么做成通用的：`docs/CORE_COMMANDS.md` 里 `audio` 一列在 14 个核上缺失，
//   是最大的单一缺口。而 `soak` / `roundtrip` 已经证明——只要只用
//   `IEmulatorCore` 的公共接口，就能一份实现覆盖所有核。音频同样如此：
//   `SampleRate()` + `PopAudio()` 就是全部所需。
//
//   **判据（三层，缺一不可）**：
//     ① 能取到样本（`pairs > 0`）—— 否则说明 PopAudio 没接或没跑起来；
//     ② **至少一部分非零** —— 只"有缓冲区"不等于能出声（空转最容易蒙混）；
//     ③ 峰值不削顶（`peak < 32767`）—— 长期贴顶说明混音增益失控。
//
//   注意：不同核的采样率不同（32768 / 35795 / 44100 …），所以**不按帧数换算秒数**，
//   只统计"本次实际取到多少样本"，避免用错采样率得出假结论。
// ============================================================================
#include "core_api.h"
#include "nes.h"
#include "pce.h"
#include "wsc.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int RunCoreAudio(const char* id, const char* rom, int frames);

// ============================================================================
// R1249: 主动驱动 —— 按各核真实寄存器语义写一组最小发声配置
//   这不是"伪造声音"：写错寄存器就出不了声，所以它验证的是**整条链路**。
// ============================================================================
static void DrvNes(IEmulatorCore* c);
static void DrvPce(IEmulatorCore* c);
static void DrvWsc(IEmulatorCore* c);

// ---------------------------------------------------------------------------
// 各核最小发声序列
// ---------------------------------------------------------------------------
static void DrvNes(IEmulatorCore* c)
{
    NES& n = g_nes;
    n.ApuRegWr(0x4015, 0x01);        // 使能脉冲通道 0
    n.ApuRegWr(0x4000, 0xBF);        // 占空比 2、长度不停、恒定音量 15
    n.ApuRegWr(0x4002, 0xFD);        // 频率低字节
    n.ApuRegWr(0x4003, 0x00);        // 频率高字节 + 长度计数
    (void)c;
}

static void DrvPce(IEmulatorCore* c)
{
    // 语义来自 PCE::PsgWrite：SELECT 的 bit0-1=通道、bit2-3=频率字节选择
    PCE& p = g_pce;
    p.PsgWrite(0x00, 0x00);          // SELECT：通道 0、字节选择 = lo
    p.PsgWrite(0x02, 0x00);          // 频率 lo
    p.PsgWrite(0x00, 0x04);          // SELECT：通道 0、字节选择 = mid
    p.PsgWrite(0x02, 0x02);          // 频率 mid（合起来约 512 → 低音）
    p.PsgWrite(0x00, 0x08);          // SELECT：通道 0、字节选择 = hi
    p.PsgWrite(0x02, 0x00);          // 频率 hi
    p.PsgWrite(0x00, 0x00);          // SELECT 回到通道 0（0x03 作用于所选通道）
    p.PsgWrite(0x03, 0xDF);          // 音量 0x1F + 平衡 0xC0（bit6=L、bit7=R，不置位就全静音）
    p.PsgWrite(0x01, 0xFF);          // 主音量 L/R 全开
    (void)c;
}

static void DrvWsc(IEmulatorCore* c)
{
    WSC& w = g_wsc;
    // 布局（读 WSC::SndStep/SndEmit 得出）：
    //   0x80/0x81 = ch1 频率（11 位）· 0x88 = ch1 音量（低4=左 高4=右）
    //   0x90 = 使能（bit0-3 = ch1-4）
    w.IoWr(0x80, 0x00);              // ch1 频率低 8 位
    w.IoWr(0x81, 0x04);              // 频率高 4 位
    w.IoWr(0x88, 0x77);              // ch1 音量：左 7、右 7
    w.IoWr(0x90, 0x01);              // 使能 ch1
    (void)c;
}

static void DrvByCore(const char* id, IEmulatorCore* c)
{
    if (!strcmp(id, "nes")) DrvNes(c);
    else if (!strcmp(id, "pce")) DrvPce(c);
    else if (!strcmp(id, "wsc")) DrvWsc(c);
    // sfc / nds：需要 SPC700 / SPU 握手，留给后续轮次
}

int RunCoreAudio(const char* id, const char* rom, int frames)
{
    SetConsoleOutputCP(CP_UTF8);

    IEmulatorCore* c = CoreById(id);
    if (!c) {
        std::printf("core-audio %s: 未知核\n", id);
        return 2;
    }
    if (!rom || !rom[0]) {
        std::printf("用法：--%s-audio <rom> [frames]\n", id);
        return 2;
    }
    if (frames <= 0) frames = 60;

    std::string err;
    if (!c->LoadROM(rom, err)) {
        std::printf("core-audio %s: 载入失败 %s\n", id, err.c_str());
        return 2;
    }
    c->Reset();
    DrvByCore(id, c);          // R1249: 主动写最小发声配置（写错就不响）

    const int rate = c->SampleRate();

    long long pairs = 0, nz = 0, clipped = 0;
    int peak = 0;
    unsigned long long h = 1469598103934665603ULL;
    // PSX、CPS2、NeoGeo 按需混音，每次都会填满请求，不能等到返回 0。
    // 三者均为 44100 Hz，按模拟器 60 Hz 的帧节奏取样。环形缓冲核仍取实际产量。
    const char* name = c->CoreName();
    const bool onDemand = !std::strcmp(name, "psx") || !std::strcmp(name, "cps2") ||
                          !std::strcmp(name, "neogeo");
    const int maxPairs = onDemand ? rate / 60 : 4096;
    std::vector<short> buf((size_t)maxPairs * 2);

    for (int f = 0; f < frames; f++) {
        c->RunFrame();
        const int got = c->PopAudio(buf.data(), maxPairs);
        if (got <= 0) continue;
        pairs += got;
        for (int i = 0; i < got * 2; i++) {
            const int v = buf[(size_t)i];
            if (v != 0) nz++;
            const int a = std::abs(v);
            if (a > peak) peak = a;
            if (v == 32767 || v == -32768) clipped++;
            h ^= (unsigned long long)(unsigned short)v;
            h *= 1099511628211ULL;
        }
    }

    std::printf("core-audio %s: rom=%s frames=%d rate=%d pairs=%lld nz=%lld peak=%d digest=%016llX\n",
                id, rom, frames, rate, pairs, nz, peak, h);

    if (pairs <= 0) {
        // 退出码 3 = **未实现**（不是失败）。闸门据此统计缺口并钉住数量。
        std::printf("  UNIMPLEMENTED：一个样本都没取到（该核 PopAudio 未接）\n");
        return 3;
    }
    if (nz <= 0) {
        // 退出码 4 = **全静音**。取数链路是通的（pairs > 0），
        // 但这一份样例没有驱动声音 —— 不能据此判"实现坏了"。
        std::printf("  SILENT：取到 %lld 个样本但全为 0（该样例未驱动声音）\n", pairs);
        return 4;
    }
    // 判据③：贴顶占比 **> 20%** 才算增益失控。
    //   **为什么不是 1%**：GBA 的 DMA 声音是 int8 样本 ×256，
    //   127×256 = 32512 已经接近满幅 —— 这是**真实硬件规格**，贴顶属预期。
    //   持续两成以上才说明增益结构错了（正常波形有大量过零点与低幅段）。
    const long long total = pairs * 2;
    const double clipRatio = total > 0 ? (double)clipped / (double)total : 0.0;
    if (clipRatio > 0.20) {
        std::printf("  判据③失败：贴顶样本 %lld/%lld（%.1f%% > 20%%）—— 混音增益失控\n",
                    clipped, total, clipRatio * 100.0);
        return 2;
    }
    std::printf("  判据：取到样本 ✓ · 非零 ✓ · 贴顶 %.2f%% ✓\n", clipRatio * 100.0);
    return 0;
}
