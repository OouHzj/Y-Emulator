// ============================================================================
// core_save_contract.cpp —— R1259：**存档格式契约考卷**（跨核）
//
//   为什么需要：`SaveState` 每个核各自实现，格式互不相同。上层（倒带、云存档、
//   录像）需要回答"这一块字节是哪个核的、能不能读"。没有契约时只能 try-catch。
//
//   考的契约（逐核）：
//     S1  `SaveState` 成功时**非空**，且长度稳定（同一状态存两次长度相同）
//     S2  `LoadState` 接受自己刚存的字节（往返）
//     S3  **拒绝垃圾数据**：喂一堆 0xA5 必须返回 false（不许"读进去了但内容乱掉"）
//     S4  **拒绝截断**：只给前长度一半必须返回 false（不许越界读）
//     S5  **拒绝空**：空 vector 必须返回 false
//     S6  存档长度**可复现**：Reset 后再存，长度与第一次相同（布局稳定，便于 diff/压缩）
//
//   **不做**的事：不要求各核统一魔数 —— 那是改格式，会让**旧存档全部失效**。
//   本考卷只钉"边界行为"，不改任何字节布局。
// ============================================================================
#include "core_api.h"
#include "core_registry.h"   // R1306

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int RunSaveContract();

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

int RunSaveContract()
{
    g_pass = g_fail = 0;
    SetConsoleOutputCP(CP_UTF8);
    std::printf("存档格式契约考卷（R1259）\n");

// R1306: 核 id 来自唯一数据源 core_registry.cpp（加核只需改那里）
static const char* const* kIds = kAllCoreIds;
static const int kIdsCount = 18;   // 由 kAllCoreCount 校验

    const int nCores = kAllCoreCount;   // R1306b: 不能用 sizeof(指针)
    int supported = 0;

    for (int ci = 0; ci < nCores; ci++) {
        const char* id = kIds[ci];
        g_cur = id;
        IEmulatorCore* c = CoreById(id);
        if (!c) { Chk("CoreById 非空", false); continue; }

        c->Reset();

        // S1 非空 + 长度稳定
        std::vector<u8> a, b;
        const bool ok1 = c->SaveState(a);
        const bool ok2 = c->SaveState(b);
        if (!ok1) {
            std::printf("    [%s] SaveState 未实现（跳过本核）\n", id);
            continue;
        }
        supported++;
        Chk("S1a SaveState 非空", !a.empty());
        Chk("S1b 两次存档长度相同", a.size() == b.size());

        // S2 往返
        {
            const bool loaded = c->LoadState(a);
            Chk("S2 LoadState 接受自己的存档", loaded);
        }

        // S3 拒绝垃圾
        {
            std::vector<u8> junk(a.size(), 0xA5);
            const bool loaded = c->LoadState(junk);
            Chk("S3 拒绝全 0xA5 垃圾数据", !loaded);
        }

        // S4 拒绝截断
        {
            std::vector<u8> half(a.begin(), a.begin() + (long)(a.size() / 2));
            const bool loaded = c->LoadState(half);
            Chk("S4 拒绝截断（半长）", !loaded);
        }

        // S5 拒绝空
        {
            std::vector<u8> empty;
            const bool loaded = c->LoadState(empty);
            Chk("S5 拒绝空数据", !loaded);
        }

        // S6 Reset 后长度可复现
        {
            c->Reset();
            std::vector<u8> c2;
            const bool ok3 = c->SaveState(c2);
            Chk("S6 Reset 后存档长度可复现", ok3 && c2.size() == a.size());
        }

        // S7 **存档确实捕获了状态** —— 这条才是有分量的：
        //   改内存 → 存档 → 再改 → 读档 → 原值必须回来。
        //   一个"始终返回固定字节"的假实现能通过 S1-S6，但过不了这条。
        if (c->MemAccessible()) {
            c->Reset();
            // 找一个可写地址：先写 A，存，再写 B，读档，应回到 A
            bool did = false;
            static const u32 kProbe[] = {
                0x02000000u,   // nds/gba EWRAM
                0xC000u,       // gb WRAM
                0x0010u,       // nes/md/pce RAM
                0xFF0010u,     // md 68K RAM
                0x1000u,       // 其它
            };
            for (int pi = 0; pi < (int)(sizeof(kProbe) / sizeof(kProbe[0])) && !did; pi++) {
                const u32 addr = kProbe[pi];
                const u8 before = (u8)(0x5A + pi);
                const u8 after = (u8)(0xA5 - pi);
                c->wr8(addr, before);
                if (c->rd8(addr) != before) continue;      // 该地址不可写，换下一个
                std::vector<u8> snap;
                if (!c->SaveState(snap)) continue;
                c->wr8(addr, after);
                if (c->rd8(addr) != after) continue;       // 写不进去，换地址
                c->LoadState(snap);
                const u8 got = c->rd8(addr);
                Chk("S7 读档后内存值恢复", got == before);
                if (got != before) {
                    std::printf("      地址 %08X：存前 %02X，改后 %02X，读档后 %02X\n",
                                addr, (unsigned)before, (unsigned)after, (unsigned)got);
                }
                did = true;
            }
            if (!did) {
                std::printf("    [%s] 找不到可写探针地址（S7 跳过）\n", id);
            }
        }

        std::printf("    [%s] 存档长度 %d 字节\n", id, (int)a.size());
    }

    std::printf("存档契约考卷: PASS %d / FAIL %d（%d 核，其中 %d 核支持存档）\n",
                g_pass, g_fail, nCores, supported);
    return g_fail == 0 ? 0 : 1;
}