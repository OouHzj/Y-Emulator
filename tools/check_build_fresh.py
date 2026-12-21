#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""check_build_fresh.py —— 构建新鲜度自检（R976）

背景（R974/R975 实测）：有几次 `python tools/build.py` 只用 1.8 秒就"成功"，
但二进制大小一字未变，改动实际上没有进到 exe 里 —— 于是"改完没效果"的
结论全是假的。本工具把这条判据变成闸门：

  build/hmds.exe 的 mtime 必须**不早于** src/ 下任何源文件。

用法：python tools/check_build_fresh.py
"""
import os
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "hmds.exe")
SRC = os.path.join(ROOT, "src")


def main():
    if not os.path.exists(EXE):
        print("FAIL: 缺 build/hmds.exe，先跑 python tools/build.py")
        return 1

    exe_m = os.path.getmtime(EXE)
    newest = (0.0, "")
    count = 0
    for dirpath, _dirs, files in os.walk(SRC):
        for fn in files:
            if not fn.endswith((".cpp", ".h")):
                continue
            p = os.path.join(dirpath, fn)
            count += 1
            m = os.path.getmtime(p)
            if m > newest[0]:
                newest = (m, p)

    if not count:
        print("FAIL: src/ 下没有源文件")
        return 1

    rel = os.path.relpath(newest[1], ROOT)
    if newest[0] > exe_m:
        print("FAIL: 构建可能未生效 —— %s 比 build/hmds.exe 新 %.1f 秒"
              % (rel, newest[0] - exe_m))
        return 1

    print("OK: %d 个源文件均不晚于 build/hmds.exe（最新改动 %s，早 %.1f 秒）"
          % (count, rel, exe_m - newest[0]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
