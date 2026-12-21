# -*- coding: utf-8 -*-
"""tools/dup_impl_probe.py —— 「同名域实现必须登记 live/reference」探针（R1433）

动机（一次真实的自我检查）
--------------------------
R1427–R1432 我写了六轮 `SfcDsp`（BRR/ADSR/回声/混音/插值/寄存器，111 条断言），
却**没有查过 SFC 核里是否已经有一个 DSP**。

查完发现：
  · `src/core/sdsp.h` / `sdsp.cpp` —— **R109 就有的 SDSP，而且已经接线**
    （`SPC700::dsp` 成员，`$F2/$F3` 写入直接转发 `dsp.Write()`）；
  · 我的 `SfcDsp` —— **没有任何地方调用**，是一套平行实现。

这不是"谁对谁错"，是**我先造了第二套再去测它**。所以这条闸门要保证：
任何"引擎组件级实现"（类名里带 Dsp/Sound/PSG/APU）都必须在
`tools/impl_registry.txt` 里写明**状态与理由**，不允许出现"没人知道它活着还是死了"的实现。

状态取值：
  live      —— 被核代码真正调用（必须给出调用点）
  reference —— 有考卷但未接线（参考模型）
  deprecated—— 已被取代（必须给出取代者）

用法
----
    python tools/dup_impl_probe.py
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
CORE = os.path.join(REPO, "src", "core")
REG = os.path.join(REPO, "tools", "impl_registry.txt")

KEYWORDS = ("Dsp", "DSP", "Sound", "PSG", "Apu", "APU")
CLASS_RE = re.compile(r"^\s*class\s+([A-Za-z_]\w*)\s*(?::[^/{]*)?\{", re.M)


def scan_classes():
    out = []
    for fn in sorted(os.listdir(CORE)):
        if not fn.endswith(".h"):
            continue
        text = io.open(os.path.join(CORE, fn), encoding="utf-8", errors="replace").read()
        for m in CLASS_RE.finditer(text):
            name = m.group(1)
            if any(k in name for k in KEYWORDS):
                out.append((name, fn))
    return out


def load_registry():
    reg = {}
    if not os.path.exists(REG):
        return reg
    for ln in io.open(REG, encoding="utf-8", errors="replace").read().split("\n"):
        ln = ln.strip()
        if not ln or ln.startswith("#"):
            continue
        parts = [p.strip() for p in ln.split("|")]
        if len(parts) >= 3:
            reg[parts[0]] = (parts[1], parts[2])
    return reg


def probe():
    classes = scan_classes()
    reg = load_registry()
    missing = [(n, f) for n, f in classes if n not in reg]
    badstatus = []
    for n, (status, why) in reg.items():
        if status not in ("live", "reference", "deprecated"):
            badstatus.append((n, status))
        if not why:
            badstatus.append((n, "empty reason"))
    ok = not missing and not badstatus
    detail = u"音频类实现 %d 个 · 已登记 %d · 未登记 %d · 状态非法 %d" % (
        len(classes), len(reg), len(missing), len(badstatus))
    return ok, detail, missing, badstatus


def run():
    ok, detail, _m, _b = probe()
    return (ok, detail)


def main():
    ok, detail, missing, badstatus = probe()
    print(detail)
    for n, f in missing:
        print(u"  [未登记] %s (%s)" % (n, f))
    for n, s in badstatus:
        print(u"  [状态非法] %s: %s" % (n, s))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
