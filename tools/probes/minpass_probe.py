# -*- coding: utf-8 -*-
"""R1471: `minpass-mismatch` 闸门 —— 抽查考卷实际 PASS 数是否等于 regress 声明值。

R1469/R1470 的教训：`minPass` 只保证"至少 N 条通过"，防不了"声明的 N 条根本没跑"
（汇总行打在 return 前就属这种）。本闸门**实跑抽查**：
  - 从 regress.py 的考卷表里抽 `--nds-vram-exam`（最近出事的）+ `--sfc-sdsp-exam` 等若干部；
  - 实跑，解析 `PASS n / FAIL m`；
  - 要求 n == 声明 minPass 且 m == 0。
"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

REG = os.path.join(paths.TOOLS, "regress.py")
EXE = os.path.join(paths.BUILD, "hmds.exe")

SPOT = ["nds-vram-exam", "sfc-sdsp-exam", "psx-gte-mx-exam", "nds-dualscreen-exam"]


def declared():
    s = io.open(REG, encoding="utf-8", errors="replace").read()
    out = {}
    for m in re.finditer(r'\(\s*"([a-z0-9-]+)"\s*,\s*\[\s*"(--[a-z0-9-]+)"\s*\]\s*,\s*(\d+)\s*\)', s):
        out[m.group(1)] = (m.group(2), int(m.group(3)))
    return out


def run_one(flag):
    x = subprocess.run([EXE, flag], cwd=paths.REPO, capture_output=True, timeout=300)
    txt = (x.stdout or b"").decode("utf-8", "replace")
    best = None
    for ln in txt.split("\n"):
        mm = re.search(r"PASS (\d+) / FAIL (\d+)", ln)
        if mm:
            best = (int(mm.group(1)), int(mm.group(2)))
    return x.returncode, best


def probe():
    table = declared()
    problems = []
    checked = 0
    for name in SPOT:
        if name not in table:
            problems.append("%s \u4e0d\u5728 regress \u8868" % name)
            continue
        flag, want = table[name]
        code, counts = run_one(flag)
        if counts is None:
            problems.append("%s \u8f93\u51fa\u4e0d\u53ef\u89e3\u6790" % name)
            continue
        p, f = counts
        if f != 0:
            problems.append("%s \u6709 %d FAIL" % (name, f))
        if p != want:
            problems.append("%s \u5b9e\u6d4b PASS %d \u2260 \u58f0\u660e %d" % (name, p, want))
        checked += 1
    ok = not problems
    detail = u"\u62bd\u67e5 %d \u4e2a\u8003\u5377\u7684 PASS \u8ba1\u6570 \u00b7 \u95ee\u9898 %d" % (checked, len(problems))
    return ok, detail, problems


def run():
    ok, d, _p = probe()
    return (ok, d)


def main():
    ok, d, bad = probe()
    print(d)
    for b in bad:
        print("  [BAD] " + b)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
