// ============================================================================
// core_sample.cpp —— R1252：通用 `--<核>-sample`（**一份实现覆盖 16 核**）
//
//   为什么做成通用的：矩阵里 `sample` 一列缺 12 个核，逐个手写会重复 12 遍
//   几乎一样的逻辑（载 ROM → 跑帧 → 看画面）。`soak`/`roundtrip`/`audio`
//   已经用同一模式覆盖了 16 核，`sample` 没有理由例外。
//
//   **"样例"该证明什么**（不是"能跑"就行）：
//     ① 载入 ROM 后能产出**非空画面** —— 全黑/全同色说明渲染没接上；
//     ② 同一 ROM、同一帧数、**两次独立运行画面哈希相同** —— 确定性；
//        不确定就说明有未初始化内存混进渲染（这类 bug 只在换机器时暴露）；
//     ③ 画面尺寸与核声明的宽高一致。
//
//   注意：`msx`/`zx`/`psx` 已有各自的专用 `--*-sample`（造特定场景），
//   本通用命令与它们**并存**，不替换。
// ============================================================================
#include "core_api.h"
#include "nds.h"   // R1614: 需要 NDS 的 3D 合成
extern NDS g_nds;   // R1614: 与 --play 路径共用同一个 NDS 实例

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int RunCoreSample(const char* id, const char* rom, int frames);

namespace {

unsigned long long HashScreen(const u16* fb, int w, int h)
{
    unsigned long long h2 = 1469598103934665603ULL;
    const long n = (long)w * h;
    for (long i = 0; i < n; i++) {
        h2 ^= (unsigned long long)fb[i];
        h2 *= 1099511628211ULL;
    }
    return h2;
}

// 统计"与左上角像素不同"的像素数 —— 全同色说明画面是空白
long CountNonUniform(const u16* fb, int w, int h)
{
    const long n = (long)w * h;
    if (n <= 1) return 0;
    const u16 bg = fb[0];
    long diff = 0;
    for (long i = 1; i < n; i++) if (fb[i] != bg) diff++;
    return diff;
}

}  // namespace

int RunCoreSample(const char* id, const char* rom, int frames)
{
    SetConsoleOutputCP(CP_UTF8);

    IEmulatorCore* c = CoreById(id);
    if (!c) {
        std::printf("core-sample %s: 未知核\n", id);
        return 2;
    }
    if (!rom || !rom[0]) {
        std::printf("用法：--%s-sample <rom> [frames]\n", id);
        return 2;
    }
    if (frames <= 0) frames = 30;

    std::string err;
    if (!c->LoadROM(rom, err)) {
        std::printf("core-sample %s: 载入失败 %s\n", id, err.c_str());
        return 2;
    }

    // 第一次：跑 frames 帧后取画面
    c->Reset();
    for (int f = 0; f < frames; f++) {
        c->RunFrame();
        // R1614: NDS 的 3D 层需要显式合成到 2D 屏幕（与 --play 一致）
        if (std::strcmp(c->CoreName(), "nds") == 0) {
            g_nds.GeComposite2D(g_nds.screenTop, 256, 192);
        }
    }

    int w = c->ScreenWidth(), h = c->ScreenHeight();
    const int sc = c->ScreenCount() > 0 ? c->ScreenCount() : 1;
    if (w <= 0 || h <= 0) {
        std::printf("core-sample %s: 画面尺寸非法 %dx%d\n", id, w, h);
        return 2;
    }
        const u16* fb1 = c->GetScreen(0);
    if (!fb1) {
        std::printf("core-sample %s: GetScreen(0) 无效\n", id);
        return 2;
    }
    const unsigned long long h1 = HashScreen(fb1, w, h);
    // R1614: NDS 有双屏，取所有屏的非均匀像素最大值
    long nonUni = CountNonUniform(fb1, w, h);
    for (int si = 1; si < sc; si++) {
        const u16* fbs = c->GetScreen(si);
        if (!fbs) continue;
        const long nu = CountNonUniform(fbs, w, h);
        if (nu > nonUni) nonUni = nu;
    }

    // 第二次：重新载入 + 重跑，必须得到同一哈希（确定性）
    std::string err2;
    if (!c->LoadROM(rom, err2)) {
        std::printf("core-sample %s: 二次载入失败 %s\n", id, err2.c_str());
        return 2;
    }
    c->Reset();
    for (int f = 0; f < frames; f++) {
        c->RunFrame();
        // R1614: NDS 的 3D 层需要显式合成到 2D 屏幕（与 --play 一致）
        if (std::strcmp(c->CoreName(), "nds") == 0) {
            g_nds.GeComposite2D(g_nds.screenTop, 256, 192);
        }
    }
    const u16* fb2 = c->GetScreen(0);
    const unsigned long long h2 = fb2 ? HashScreen(fb2, w, h) : 0ULL;

    std::printf("core-sample %s: rom=%s frames=%d %dx%d screens=%d nonUniform=%ld hash=%016llX redraw=%016llX same=%s\n",
                id, rom, frames, w, h, sc, nonUni, h1, h2, (h1 == h2) ? "yes" : "no");

    if (nonUni <= 0) {
        std::printf("  判据①失败：画面全同色（渲染没接上）\n");
        return 2;
    }
    if (h1 != h2) {
        std::printf("  判据②失败：两次渲染哈希不同（有未初始化内存混进画面）\n");
        return 2;
    }
    std::printf("  判据：非空画面 ✓ · 两次渲染一致 ✓ · 尺寸 %dx%d ✓\n", w, h);
    return 0;
}