# -*- coding: utf-8 -*-
"""R1448: `impl_registry` 的 live 条目必须真的被 .cpp 调用（自动核验）。

现在 `dup_impl_probe` 只保证"登记了、状态合法"，不保证 **live 是真的 live**。
R1433 的教训是 SDSP 已接线而 SfcDsp 没接线 —— 那次的判断靠人工读代码。
本工具把它自动化：对每个 `live` 类，在 `src/core/*.cpp` 里找
`ClassName` 或 `ClassName&`/`ClassName*` 的**实例化/成员访问**，
且调用点不能只在它自己的实现文件里。
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
CORE = os.path.join(REPO, "src", "core")
REG = os.path.join(REPO, "tools", "impl_registry.txt")

# 类 -> 自己的实现文件（不算"被调用"）
SELF = {
    "GbApu": "gb_sound.cpp",
    "GbaSound": "gba_sound.cpp",
    "SDSP": "sdsp.cpp",
    "AudioDsp": "audio_dsp.cpp",
}


def load_live():
    """返回 [(cls, evidence)]；evidence 缺省为类名。"""
    out = []
    if not os.path.exists(REG):
        return out
    for ln in io.open(REG, encoding="utf-8", errors="replace").read().split("\n"):
        p = [x.strip() for x in ln.split("|")]
        if len(p) >= 2 and p[1] == "live":
            ev = p[3] if len(p) >= 4 and p[3] else p[0]
            out.append((p[0], ev))
    return out


def called(cls, ev):
    """在 src/core/*.cpp 与 android_src/jni/*.cpp 里找该类被使用（排除自己的实现文件）。ev = 调用证据字面串。"""
    hits = []
    scan_dirs = [CORE, os.path.join(REPO, "android_src", "jni")]
    for d in scan_dirs:
        if not os.path.isdir(d):
            continue
        for fn in sorted(os.listdir(d)):
            if not fn.endswith(".cpp"):
                continue
            if SELF.get(cls) == fn:
                continue
            text = io.open(os.path.join(d, fn), encoding="utf-8", errors="replace").read()
            if ev in text:
                hits.append(fn)
    return hits


def probe():
    live = load_live()
    problems = []
    rows = []
    for cls, ev in live:
        h = called(cls, ev)
        rows.append((cls, h))
        if not h:
            problems.append(cls)
    ok = not problems
    detail = u"live \u5b9e\u73b0 %d \u4e2a \u00b7 \u672a\u88ab\u8c03\u7528 %d \u4e2a" % (len(live), len(problems))
    return ok, detail, rows, problems


def run():
    ok, detail, _r, _p = probe()
    return (ok, detail)


def main():
    ok, detail, rows, problems = probe()
    print(detail)
    for cls, h in rows:
        print("  %-10s -> %s" % (cls, ", ".join(h) if h else "(none)"))
    for p in problems:
        print("  [NOT CALLED] %s" % p)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
