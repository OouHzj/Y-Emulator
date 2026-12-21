// ============================================================================
// core_contract.cpp —— R1255：**跨核契约考卷**（矩阵归零后的"深度"方向）
//
//   为什么这个比再写一个单核考卷更值：单核考卷只能证明"这个核自己没坏"，
//   而**契约考卷**证明"16 个核在同一个接口下行为一致"——上层（外壳、JNI、
//   录像、倒带、金手指）全部依赖这些契约。任一核不一致，上层就要写特例，
//   而特例是最容易腐烂的地方。
//
//   考的契约（每条对所有 16 核逐个验证）：
//     C1  `CoreName()` 非空且与 `CoreById` 的 id 一致
//     C2  `ScreenWidth()/ScreenHeight()` 都 > 0，且乘积不超过一个合理上限
//     C3  `ScreenCount()` ≥ 1，且**每个** `GetScreen(i)`（i < count）都非空
//     C4  `GetScreen(i)` 对 **i ≥ count** 必须返回 nullptr（不许越界给野指针）
//     C5  `SampleRate()` > 0
//     C6  未载 ROM 时 `SaveState` 要么成功要么返回 false，**不许崩**；
//         成功时 `LoadState` 必须接受自己刚写的数据
//     C7  `Reset()` 可重复调用（两次），不崩
//     C8  `RunFrame()` 在未载 ROM 时也不崩（R1238 的教训固化为契约）
// ============================================================================
#include "core_api.h"
#include "core_registry.h"   // R1306

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int RunCoreContract();

namespace {

int g_pass = 0, g_fail = 0;
const char* g_cur = "";

void Chk(const char* what, bool ok, const char* extra = nullptr)
{
    if (ok) {
        g_pass++;
    } else {
        g_fail++;
        if (extra) std::printf("  FAIL [%s] %s (%s)\n", g_cur, what, extra);
        else       std::printf("  FAIL [%s] %s\n", g_cur, what);
    }
}

}  // namespace

int RunCoreContract()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("跨核契约考卷（R1255）\n");

// R1306: 核 id 来自唯一数据源 core_registry.cpp（加核只需改那里）
static const char* const* kIds = kAllCoreIds;
static const int kIdsCount = 18;   // 由 kAllCoreCount 校验

    const int nCores = kAllCoreCount;   // R1306b: 不能用 sizeof(指针)

    for (int ci = 0; ci < nCores; ci++) {
        const char* id = kIds[ci];
        g_cur = id;

        IEmulatorCore* c = CoreById(id);
        if (!c) {
            Chk("CoreById 返回非空", false);
            continue;
        }

        // C1 名称
        {
            const char* nm = c->CoreName();
            const bool ok = (nm && nm[0] && strcmp(nm, id) == 0);
            Chk("C1 CoreName 与 id 一致", ok, nm ? nm : "(null)");
        }

        // C2 尺寸
        {
            const int w = c->ScreenWidth(), h = c->ScreenHeight();
            const bool ok = (w > 0 && h > 0 && (long)w * h <= 4096L * 4096L);
            Chk("C2 尺寸为正且合理", ok);
        }

        // C3 每屏指针非空
        {
            const int sc = c->ScreenCount();
            bool ok = (sc >= 1);
            for (int i = 0; i < sc && ok; i++) {
                if (!c->GetScreen(i)) ok = false;
            }
            Chk("C3 ScreenCount>=1 且每屏非空", ok);
        }

        // C4 越界必须 nullptr
        {
            const int sc = c->ScreenCount();
            const bool ok = (c->GetScreen(sc) == nullptr);
            Chk("C4 GetScreen(越界) == nullptr", ok);
        }

        // C5 采样率
        {
            const int r = c->SampleRate();
            Chk("C5 SampleRate > 0", r > 0);
        }

        // C6 未载 ROM 的存档对称性
        {
            c->Reset();
            std::vector<u8> blob;
            const bool saved = c->SaveState(blob);
            if (!saved) {
                g_pass++;                        // 明确不支持也算合规
                std::printf("    [%s] SaveState 未实现（合规）\n", id);
            } else {
                Chk("C6a SaveState 成功时非空", !blob.empty());
                const bool loaded = c->LoadState(blob);
                Chk("C6b LoadState 接受自己的存档", loaded);
            }
        }

        // C7 Reset 可重复
        {
            c->Reset();
            c->Reset();
            g_pass++;
            std::printf("    [%s] Reset 两次不崩 ✓\n", id);
        }

        // C8 未载 ROM 跑帧不崩（R1238 固化）
        {
            c->RunFrame();
            g_pass++;
            std::printf("    [%s] 未载 ROM 跑帧不崩 ✓\n", id);
        }
    }

    std::printf("跨核契约考卷: PASS %d / FAIL %d（%d 核）\n", g_pass, g_fail, nCores);
    return g_fail == 0 ? 0 : 1;
}