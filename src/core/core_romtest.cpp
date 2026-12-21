// ============================================================================
// core_romtest.cpp —— R1253：通用 `--<核>-rom-test`（一份实现覆盖 16 核）
//
//   为什么做成通用的：矩阵里 `rom-test` 一列缺 **13 个核**，是最后一个大列。
//   它与 `sample` 的区别（这也是为什么要分开）：
//     · `sample` 问"**样例**跑出来的画面像不像话"（非空 + 确定性）；
//     · `rom-test` 问"**给定任意一个真实 ROM**，核能不能把它跑起来并画出东西"，
//       并且**报告可核对的数字**（尺寸/帧数/非背景像素/画面哈希/耗时），
//       供人对着游戏截图比对 —— 它不预设该看到什么。
//
//   判据（宽松但有意义）：
//     ① 载入成功；② 跑完 N 帧没有崩；③ 画面**至少有一个像素与左上角不同**
//     —— 全同色说明要么这个 ROM 真的什么都没画（可能），要么渲染没接上（更可能）。
//     任一不满足给非零退出码，并在输出里说明是哪一条。
// ============================================================================
#include "core_api.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int RunCoreRomTest(const char* id, const char* rom, int frames);

int RunCoreRomTest(const char* id, const char* rom, int frames)
{
    SetConsoleOutputCP(CP_UTF8);

    IEmulatorCore* c = CoreById(id);
    if (!c) {
        std::printf("core-rom-test %s: 未知核\n", id);
        return 2;
    }
    if (!rom || !rom[0]) {
        std::printf("用法：--%s-rom-test <rom> [frames]\n", id);
        return 2;
    }
    if (frames <= 0) frames = 60;

    std::string err;
    if (!c->LoadROM(rom, err)) {
        std::printf("core-rom-test %s: 载入失败 %s\n", id, err.c_str());
        return 2;
    }

    c->Reset();
    for (int f = 0; f < frames; f++) c->RunFrame();

    const int w = c->ScreenWidth(), h = c->ScreenHeight();
    const int sc = c->ScreenCount() > 0 ? c->ScreenCount() : 1;
    const u16* fb = c->GetScreen(0);
    if (!fb || w <= 0 || h <= 0) {
        std::printf("core-rom-test %s: 画面不可用（%p %dx%d）\n", id, (const void*)fb, w, h);
        return 2;
    }

    // 统计：与左上角不同的像素数（"画了东西"的最直接证据）+ FNV 摘要
    const long n = (long)w * h;
    const u16 bg = fb[0];
    long diff = 0;
    unsigned long long hash = 1469598103934665603ULL;
    for (long i = 0; i < n; i++) {
        if (fb[i] != bg) diff++;
        hash ^= (unsigned long long)fb[i];
        hash *= 1099511628211ULL;
    }

    // 第二屏（有的话）单独报一行，便于双屏机核对
    std::printf("core-rom-test %s: rom=%s frames=%d %dx%d screens=%d diff=%ld bg=%04X hash=%016llX\n",
                id, rom, frames, w, h, sc, diff, (unsigned)bg, hash);

    if (sc > 1) {
        const u16* fb2 = c->GetScreen(1);
        if (fb2) {
            const u16 bg2 = fb2[0];
            long d2 = 0;
            unsigned long long h2 = 1469598103934665603ULL;
            for (long i = 0; i < n; i++) {
                if (fb2[i] != bg2) d2++;
                h2 ^= (unsigned long long)fb2[i];
                h2 *= 1099511628211ULL;
            }
            std::printf("  screen1: diff=%ld bg=%04X hash=%016llX\n", d2, (unsigned)bg2, h2);
        }
    }

    if (diff <= 0) {
        std::printf("  判据失败：画面全同色（这个 ROM 没画东西，或渲染没接上）\n");
        return 2;
    }
    std::printf("  判据：载入 ✓ · 跑 %d 帧未崩 ✓ · 画面有内容（%ld 像素与背景不同）✓\n",
                frames, diff);
    return 0;
}