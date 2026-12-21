// ============================================================================
// core_soak.cpp —— R1210：通用 soak / roundtrip（只用 IEmulatorCore 的公共接口）
//
// 不依赖任何核的内部结构，所以 16 个核共用一份实现。
// ============================================================================
#include "core_api.h"
#include "../common.h"   // R1211d: CP_UTF8 / SetConsoleOutputCP 垫片
#include <cstdio>
#include <vector>
#include <string>

namespace {

static unsigned long long FnvScreen(IEmulatorCore* c)
{
    unsigned long long h = 1469598103934665603ULL;
    const u16* fb = c->GetScreen(0);
    if (!fb) return 0;
    const int n = c->ScreenWidth() * c->ScreenHeight();
    for (int i = 0; i < n; i++) {
        const u16 p = fb[i];
        h ^= (unsigned long long)(p & 0xFF);
        h *= 1099511628211ULL;
        h ^= (unsigned long long)(p >> 8);
        h *= 1099511628211ULL;
    }
    return h;
}

static unsigned long long FnvBytes(const std::vector<u8>& v)
{
    unsigned long long h = 1469598103934665603ULL;
    for (size_t i = 0; i < v.size(); i++) {
        h ^= (unsigned long long)v[i];
        h *= 1099511628211ULL;
    }
    return h;
}

}  // namespace

// ---- soak：跑 N 帧，按间隔采样屏幕摘要 ----
int RunCoreSoak(const char* id, const char* rom, int frames)
{
    SetConsoleOutputCP(CP_UTF8);
    IEmulatorCore* c = CoreById(id);
    if (!c) { printf("%s soak: 核未注册\n", id); return 2; }
    // R1210c: 必须带 ROM —— 部分核在未载入 ROM 时 Reset() 会崩（已知缺陷，见 CORE_COMMANDS.md）
    if (!rom || !rom[0]) {
        printf("%s soak: 需要 ROM 路径（用法：--%s-soak <rom> [frames]）\n", id, id);
        return 2;
    }
    {
        std::string err;
        if (!c->LoadROM(rom, err)) {
            printf("%s soak: 载入失败 %s\n", id, err.c_str());
            return 2;
        }
    }
    if (frames <= 0) frames = 60;
    const int step = (frames / 12 > 0) ? frames / 12 : 1;

    unsigned long long first = 0, last = 0;
    int samples = 0, unstable = 0;
    unsigned long long prev = 0;
    for (int f = 0; f < frames; f++) {
        c->RunFrame();
        if (f % step == 0 || f == frames - 1) {
            const unsigned long long h = FnvScreen(c);
            if (samples == 0) { first = h; }
            else if (h != prev) { unstable++; }
            prev = h; last = h; samples++;
        }
    }
    printf("%s soak: rom=%s frames=%d samples=%d fb=%016llX first=%016llX unstable=%d\n",
           id, (rom && rom[0]) ? rom : "(无)", frames, samples, last, first, unstable);
    return (samples >= 2) ? 0 : 2;
}

// ---- roundtrip：存盘 → 复位 → 读盘 → 再存 → 两次字节必须相等 ----
int RunCoreRoundtrip(const char* id, const char* rom, int frames)
{
    SetConsoleOutputCP(CP_UTF8);
    IEmulatorCore* c = CoreById(id);
    if (!c) { printf("%s roundtrip: 核未注册\n", id); return 2; }
    // R1210c: 同上，必须带 ROM
    if (!rom || !rom[0]) {
        printf("%s roundtrip: 需要 ROM 路径（用法：--%s-roundtrip <rom> [frames]）\n", id, id);
        return 2;
    }
    {
        std::string err;
        if (!c->LoadROM(rom, err)) {
            printf("%s roundtrip: 载入失败 %s\n", id, err.c_str());
            return 2;
        }
    }
    if (frames <= 0) frames = 8;
    for (int f = 0; f < frames; f++) c->RunFrame();

    std::vector<u8> s1;
    if (!c->SaveState(s1)) {
        printf("%s roundtrip: 该核未实现 SaveState\n", id);
        return 2;
    }
    c->Reset();
    std::vector<u8> after;
    if (!c->SaveState(after)) {
        printf("%s roundtrip: 复位后 SaveState 失败\n", id);
        return 2;
    }
    if (!c->LoadState(s1)) {
        printf("%s roundtrip: LoadState 被拒（%u 字节）\n", id, (unsigned)s1.size());
        return 2;
    }
    std::vector<u8> s2;
    if (!c->SaveState(s2)) {
        printf("%s roundtrip: 读盘后 SaveState 失败\n", id);
        return 2;
    }
    const bool eq = (s1.size() == s2.size()) &&
                    (s1.empty() || memcmp(&s1[0], &s2[0], s1.size()) == 0);
    printf("%s roundtrip: bytes=%u digest=%016llX digest2=%016llX equal=%d\n",
           id, (unsigned)s1.size(), FnvBytes(s1), FnvBytes(s2), eq ? 1 : 0);
    return eq ? 0 : 2;
}
