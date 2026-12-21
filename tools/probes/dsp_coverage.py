# -*- coding: utf-8 -*-
"""tools/dsp_coverage.py —— 音频实现能力矩阵 + 「不能弃用更强者」闸门（R1435）

用途
----
`dup_impl_probe` 只保证"每个实现都登记了状态"，不保证**状态填得对**。
本工具按关键词从源码里抽出各项能力，输出矩阵，并强制：

  · 任一 `deprecated` 实现的能力集必须是某个 `live` 实现的**子集**
    （否则就是"把更强的实现弃用了"，必须重新决策）；
  · `live` 实现必须至少覆盖 BRR / envelope / volume 三项核心能力。

能力关键词（在 .h/.cpp 全文里搜，命中即认为"有该能力的代码痕迹"）：
  brr      : "BRR" 或 "DecodeBlock"
  envelope : "ADSR" 或 "Envelope" 或 "StepEnvelope"
  volume   : "volL" 或 "VOLL" 或 "reg[(c << 4)"
  noise    : "noiseLevel" 或 "noiseLfsr" 或 "NON"
  pmon     : "PMON" 或 "pitch" 且 "0x2D"
  echo     : "FIR" 或 "echo" 或 "EFB"
  interp   : "Gauss" 或 "Interpolate"
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
CORE = os.path.join(REPO, "src", "core")
REG = os.path.join(REPO, "tools", "impl_registry.txt")

# 类名 -> (头文件, 实现文件)
IMPLS = {
    "SDSP":   ("sdsp.h", "sdsp.cpp"),
    "SfcDsp": ("sfc_dsp.h", "sfc_dsp.cpp"),
}

# 每项 = 若干「签名」，签名可以是：
#   字符串        → 单独出现即算
#   ("和", a, b)  → 必须同时出现（用于区分"只在注释里提过"和"真的实现了"）
CAPS = {
    "brr":      ["DecodeBlock", "BRR"],
    "envelope": ["StepEnvelope", "ADSR"],
    "volume":   ["(s8)reg[", "mixL +=", "volL"],
    "noise":    [("and", "noiseLevel", "noiseLfsr")],
    "pmon":     [("and", "PMON", "0x2D")],
    "echo":     ["FIR", "EFB", "echo"],
    "interp":   ["Gauss(", "Interpolate("],
}

CORE_REQUIRED = ("brr", "envelope", "volume")


def read_text(name):
    p = os.path.join(CORE, name)
    if not os.path.exists(p):
        return ""
    return io.open(p, encoding="utf-8", errors="replace").read()


def caps_of(cls):
    h, c = IMPLS[cls]
    text = read_text(h) + "\n" + read_text(c)
    got = set()
    for cap, sigs in CAPS.items():
        for sig in sigs:
            if isinstance(sig, tuple):
                if all(x in text for x in sig[1:]):
                    got.add(cap)
                    break
            elif sig in text:
                got.add(cap)
                break
    return got


def load_status():
    st = {}
    if os.path.exists(REG):
        for ln in io.open(REG, encoding="utf-8", errors="replace").read().split("\n"):
            ln = ln.strip()
            if not ln or ln.startswith("#"):
                continue
            parts = [p.strip() for p in ln.split("|")]
            if len(parts) >= 2:
                st[parts[0]] = parts[1]
    return st


def matrix():
    return {cls: caps_of(cls) for cls in IMPLS}


def run():
    st = load_status()
    m = matrix()
    problems = []

    live = [c for c in m if st.get(c) == "live"]
    sub = [c for c in m if st.get(c) in ("reference", "deprecated")]

    for c in live:
        miss = set(CORE_REQUIRED) - m[c]
        if miss:
            problems.append(u"live %s \u7f3a\u6838\u5fc3\u80fd\u529b %s" % (c, ",".join(sorted(miss))))

    if not live:
        problems.append(u"no live implementation")

    for d in sub:
        if not live:
            problems.append(u"deprecated %s \u4f46\u6ca1\u6709 live \u5b9e\u73b0" % d)
            continue
        best = max((m[l] for l in live), key=len)
        extra = m[d] - best
        if extra:
            problems.append(u"deprecated %s \u6709 live \u6ca1\u6709\u7684\u80fd\u529b: %s" % (d, ",".join(sorted(extra))))

    detail = u"DSP \u80fd\u529b\u77e9\u9635\uff1a" + u"\u3001".join(
        u"%s=%d\u9879" % (c, len(m[c])) for c in sorted(m))
    ok = not problems
    return ok, detail, problems


def main():
    ok, detail, problems = run()
    print(detail)
    m = matrix()
    allcaps = sorted(CAPS)
    print(u"%-10s %s" % (u"\u7c7b", u" ".join("%-8s" % c for c in allcaps)))
    for cls in sorted(m):
        row = " ".join("%-8s" % ("Y" if c in m[cls] else "-") for c in allcaps)
        print("%-10s %s" % (cls, row))
    for p in problems:
        print(u"  [问题] %s" % p)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
