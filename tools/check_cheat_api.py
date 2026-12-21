#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""check_cheat_api.py —— R1330: 验证 IEmulatorCore 金手指接口层。

背景：各核适配器里 CheatCount/CheatName/... 长期是空实现，
手机端金手指面板因此永远 0 条。R1330 用 CheatBridge 接了出来，
本脚本编译一个探针并运行，确认：
    1. usrcheat.dat 能装载并选中游戏
    2. CheatCount() > 0
    3. CheatName(0) 非空
    4. SetCheatEnabled 能往返
    5. 越界被挡住
"""
import os
import subprocess
import sys
try:
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
except Exception:
    pass

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
PROBE = os.path.join(HERE, "cheat_api_probe.cpp")
DAT = os.path.join(REPO, "r49", "usrcheat.dat")


def _p(*a):
    """安全打印 —— 编译错误里可能有非 GBK 字符。"""
    try:
        print(*a)
    except UnicodeEncodeError:
        txt = " ".join(str(x) for x in a)
        print(txt.encode("ascii", "replace").decode("ascii"))


def find_gxx():
    import shutil
    for n in ("g++", "g++.exe"):
        p = shutil.which(n)
        if p:
            return p
    base = os.path.join(os.environ.get("LOCALAPPDATA", ""),
                        "Microsoft", "WinGet", "Packages")
    if os.path.isdir(base):
        for d in sorted(os.listdir(base)):
            if d.startswith("BrechtSanders.WinLibs"):
                p = os.path.join(base, d, "mingw64", "bin", "g++.exe")
                if os.path.exists(p):
                    return p
    return None


def main():
    if not os.path.exists(PROBE):
        _p("FAIL: missing tools/cheat_api_probe.cpp")
        return 1
    if not os.path.exists(DAT):
        _p("SKIP: missing r49/usrcheat.dat")
        return 0

    gxx = find_gxx()
    if not gxx:
        _p("FAIL: g++ not found")
        return 1

    # 中文路径下 ld 写不出文件（本工程已知坑）⇒ 产物落 ASCII 临时目录
    import tempfile
    out = os.path.join(tempfile.gettempdir(), "hmds_probe", "cheat_api_probe.exe")
    os.makedirs(os.path.dirname(out), exist_ok=True)

    # 只链核心需要的源（core_api + 它引用的各核）
    srcs = ["src/core/core_api.cpp"]
    for extra in ("src/core/cheat.cpp", "src/core/cheat_text.cpp"):
        p = os.path.join(REPO, extra)
        if os.path.exists(p):
            srcs.append(extra)

    # core_api.cpp 引用所有核 —— 全链进来（编译慢但可靠）
    # 排除：自动生成的大表文件（含未转义字面量，需特殊选项；与金手指无关）
    SKIP = {"main.cpp", "md_m68k_in.cpp", "m68kops.cpp", "softfloat.cpp"}
    core_dir = os.path.join(REPO, "src", "core")
    for f in sorted(os.listdir(core_dir)):
        if f.endswith(".cpp") and f not in SKIP:
            rel = "src/core/" + f
            if rel not in srcs:
                srcs.append(rel)

    cmd = [gxx, "-std=c++17", "-O1", "-w",
           "-I" + os.path.join(REPO, "src"),
           "-I" + os.path.join(REPO, "src", "core"),
           "-I" + os.path.join(REPO, "src", "core", "md_m68k_cpu"),
           "-I" + os.path.join(REPO, "src", "core", "softfloat"),
           os.path.join("tools", "cheat_api_probe.cpp")] + srcs + ["-o", out]

    r = subprocess.run(cmd, cwd=REPO, capture_output=True, text=True,
                       encoding="utf-8", errors="replace")
    if r.returncode != 0:
        _p("FAIL: probe compile failed")
        for ln in (r.stderr or "").splitlines()[:8]:
            _p("   ", ln)
        return 1

    r2 = subprocess.run([out, os.path.join("r49", "usrcheat.dat")],
                        cwd=REPO, capture_output=True, text=True,
                        encoding="utf-8", errors="replace", timeout=180)
    for ln in (r2.stdout or "").splitlines():
        _p("   ", ln)
    ok = (r2.returncode == 0) and ("PASS" in (r2.stdout or ""))
    _p()
    _p("OK: cheat API layer passed" if ok else "FAIL: cheat API layer failed")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
