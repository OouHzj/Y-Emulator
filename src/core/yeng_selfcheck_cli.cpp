// yeng_selfcheck_cli.cpp —— R1271: `--yeng-selfcheck` 桌面入口
//
//   为什么要这个入口：`yeng::SelfCheck()` 是**手机端安装包自检**的实现，
//   若没有桌面入口就**无法在开发机上验证它本身对不对** ——
//   "没测过的自检"不能算实现。
#include "engine.h"

#include <cstdio>
#include <string>

int RunYengSelfCheck()
{
    std::string rep;
    const int bad = yeng::SelfCheck(rep);
    std::printf("%s", rep.c_str());
    std::printf("yeng 自检: %s（失败 %d 条）\n", bad == 0 ? "PASS" : "FAIL", bad);
    return bad == 0 ? 0 : 1;
}
