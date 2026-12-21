// ============================================================================
// reset_exam.cpp —— R1238/R1239：核的健壮性探针（不需要 ROM）
//
//   R1238 的 `--reset-probe`：未载 ROM 时 Reset/RunFrame/SaveState 不得崩。
//   R1239 的 `--save-probe` ：**存档往返自检** ——
//     SaveState → LoadState 同一块数据 → 再 SaveState → 比对字节。
//     一个核**拒绝自己刚写出的存档**，等于存档功能实际上不可用；
//     这类问题在真机上表现为"读档后游戏乱掉"，极难归因。
// ============================================================================
#include "core_api.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

int RunResetProbe(const char* id);
int RunSaveProbe(const char* id);

int RunResetProbe(const char* id)
{
    IEmulatorCore* c = CoreById(id);
    if (!c) {
        std::printf("reset-probe %s: 未知核\n", id);
        return 2;
    }

    const char* name = c->CoreName();
    std::printf("reset-probe %s:\n", id);
    std::printf("  名称      : %s\n", name ? name : "(null)");

    std::printf("  Reset()   : 进入…\n");
    std::fflush(stdout);
    c->Reset();                       // ★ R1238: 原本崩在这里（实为下一行的 RunFrame）
    std::printf("  Reset()   : 返回\n");
    std::fflush(stdout);

    std::printf("  RunFrame(): 进入…\n");
    std::fflush(stdout);
    c->RunFrame();
    std::printf("  RunFrame(): 返回\n");
    std::fflush(stdout);

    std::vector<u8> buf;
    const bool saved = c->SaveState(buf);
    std::printf("  SaveState(): %s（%d 字节）\n", saved ? "true" : "false", (int)buf.size());

    std::printf("reset-probe %s: OK\n", id);
    return 0;
}

// ---------------------------------------------------------------------------
// R1239: 存档往返自检
// ---------------------------------------------------------------------------
int RunSaveProbe(const char* id)
{
    IEmulatorCore* c = CoreById(id);
    if (!c) {
        std::printf("save-probe %s: 未知核\n", id);
        return 2;
    }
    std::printf("save-probe %s:\n", id);

    c->Reset();
    c->RunFrame();                    // 让状态非平凡

    std::vector<u8> s1;
    if (!c->SaveState(s1)) {
        std::printf("  SaveState : false（该核未实现或不支持无 ROM 存档）\n");
        std::printf("save-probe %s: SKIP\n", id);
        return 0;                     // 未实现不算失败，闸门另行统计
    }
    std::printf("  SaveState : true（%d 字节）\n", (int)s1.size());

    const bool ok = c->LoadState(s1);
    std::printf("  LoadState : %s\n", ok ? "true" : "false");
    if (!ok) {
        std::printf("save-probe %s: FAIL（拒绝自己产生的存档）\n", id);
        return 1;
    }

    std::vector<u8> s2;
    if (!c->SaveState(s2)) {
        std::printf("  SaveState2: false\n");
        std::printf("save-probe %s: FAIL（读档后无法再存档）\n", id);
        return 1;
    }
    if (s2.size() != s1.size()) {
        std::printf("  SaveState2: %d 字节（首轮 %d）\n", (int)s2.size(), (int)s1.size());
        std::printf("save-probe %s: FAIL（往返后长度变化）\n", id);
        return 1;
    }
    const bool same = (std::memcmp(s1.data(), s2.data(), s1.size()) == 0);
    std::printf("  SaveState2: %d 字节，与首轮%s\n", (int)s2.size(), same ? "逐字节相同" : "**不同**");
    if (!same) {
        // 找出第一处差异，便于定位
        size_t d = 0;
        while (d < s1.size() && s1[d] == s2[d]) d++;
        std::printf("  首处差异 : 偏移 %zu（%02X -> %02X）\n", d,
                    d < s1.size() ? s1[d] : 0, d < s2.size() ? s2[d] : 0);
        std::printf("save-probe %s: FAIL（往返后内容不一致）\n", id);
        return 1;
    }

    std::printf("save-probe %s: OK\n", id);
    return 0;
}