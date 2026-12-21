# -*- coding: utf-8 -*-
"""tools/roadmap_claims.py —— 路线图里"某核有 3D 管线"这类断言必须能在源码里找到（R1456）

R1456 实测：阶段小结写了「NDS 3D 管线覆盖仍薄」，但 `src/core/nds.*` 里
`Matrix/matrix/GX/GX_/Frustum/clip` 全部 **0 次** —— NDS 核是**纯 2D**，根本没有 3D 管线。
这条路线图断言是假的，会把后面 50 轮引到不存在的代码上。

本工具：把路线图里涉核的"3D/矩阵"断言与源码符号对照。
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
CORE = os.path.join(REPO, "src", "core")
DOCS = [os.path.join(REPO, "docs", "SUMMARY_R1401_R1450.md")]

SYMS = ("Matrix", "matrix", "GX_", "Frustum", "clipPoly")


def has_3d(prefix):
    for fn in os.listdir(CORE):
        if fn.startswith(prefix) and fn.endswith((".h", ".cpp")):
            s = io.open(os.path.join(CORE, fn), encoding="utf-8", errors="replace").read()
            if any(x in s for x in SYMS):
                return True
    return False


def probe():
    problems = []
    for d in DOCS:
        if not os.path.exists(d):
            continue
        t = io.open(d, encoding="utf-8", errors="replace").read()
        for ln in t.split("\n"):
            if "3D" not in ln:
                continue
            # 形如 | **NDS 精度** | ... 3D 管线 ...
            if "NDS" in ln and u"3D" in ln:
                if not has_3d("nds"):
                    problems.append(u"NDS \u58f0\u79f0\u6709 3D \u7ba1\u7ebf\uff0c\u4f46 src/core/nds.* \u65e0\u77e9\u9635/GX \u7b26\u53f7")
    ok = not problems
    detail = u"\u8def\u7ebf\u56fe 3D \u65ad\u8a00\u6838\u5bf9\uff1a\u95ee\u9898 %d" % len(problems)
    return ok, detail, problems


def run():
    ok, detail, _p = probe()
    return (ok, detail)


def main():
    ok, detail, problems = probe()
    print(detail)
    for p in problems:
        print("  [BAD] " + p)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
