#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""compile_one.py —— 单文件语法检查（R797，R798 修编码）

用法：
    python tools/compile_one.py src/main.cpp
"""
import os
import shutil
import subprocess
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def find_gxx():
    cand = shutil.which("g++")
    if cand:
        return cand
    base = os.path.expandvars(r"%LOCALAPPDATA%\Microsoft\WinGet\Packages")
    if os.path.isdir(base):
        for name in os.listdir(base):
            if "WinLibs" in name or "mingw" in name.lower():
                p = os.path.join(base, name, "mingw64", "bin", "g++.exe")
                if os.path.exists(p):
                    return p
    return None


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    src = sys.argv[1]
    gxx = find_gxx()
    if not gxx:
        print("g++ not found")
        return 2
    cmd = [gxx, "-std=c++17", "-fsyntax-only",
           "-I" + os.path.join(ROOT, "src"),
           "-I" + os.path.join(ROOT, "src", "core"),
           os.path.join(ROOT, src)]
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, errors="replace")
    out = (r.stdout or "") + (r.stderr or "")
    lines = [ln for ln in out.splitlines() if "error" in ln or "warning" in ln]
    print("source:", src)
    print("exit:", r.returncode, "| diagnostics:", len(lines))
    for ln in lines[:80]:
        print(ln)
    return 0 if r.returncode == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
