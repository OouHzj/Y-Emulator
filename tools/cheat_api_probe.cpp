// R1330c: 探针 —— 验证 IEmulatorCore 的金手指接口层真的通了
//   编译：g++ -std=c++17 -I src/core -I src tools/cheat_api_probe.cpp <核心源> -o probe
//   本文件由 tools/check_cheat_api.py 生成并编译
#include <cstdio>
#include <string>
#include "core_api.h"

int main(int argc, char** argv)
{
    const char* dat = (argc > 1) ? argv[1] : "r49/usrcheat.dat";
    IEmulatorCore* core = CoreById("nds");
    if (!core) { printf("FAIL: nds core not found\n"); return 1; }

    // ① 装载 usrcheat.dat
    //    IEmulatorCore 没有 LoadUsrCheat 接口 —— 直接走引擎（本探针专用）
    extern bool ProbeLoadCheatDat(const char* path, const char* game4);
    if (!ProbeLoadCheatDat(dat, "ABCJ")) {
        printf("FAIL: LoadUsrCheat/SelectGame failed\n");
        return 1;
    }
    printf("OK: loaded %s, selected ABCJ\n", dat);

    // ② 条目数
    int n = core->CheatCount();
    printf("CheatCount = %d\n", n);
    if (n <= 0) { printf("FAIL: count is 0 (bridge not wired)\n"); return 1; }

    // ③ 名字
    const char* nm = core->CheatName(0);
    printf("CheatName(0) = '%s'\n", nm ? nm : "(null)");
    if (!nm || !*nm) { printf("FAIL: name empty\n"); return 1; }

    // ④ 开关往返
    bool before = core->CheatEnabled(0);
    core->SetCheatEnabled(0, !before);
    bool after = core->CheatEnabled(0);
    printf("toggle: %d -> %d\n", (int)before, (int)after);
    if (after == before) { printf("FAIL: SetCheatEnabled no effect\n"); return 1; }
    core->SetCheatEnabled(0, before);   // 还原

    // ⑤ 越界挡板
    if (core->CheatName(-1) && *core->CheatName(-1)) { printf("FAIL: out-of-range not guarded\n"); return 1; }
    if (core->CheatName(n) && *core->CheatName(n))   { printf("FAIL: out-of-range not guarded\n"); return 1; }
    printf("OK: out-of-range guarded\n");

    printf("PASS: NDS cheat API layer OK\n");
    return 0;
}
