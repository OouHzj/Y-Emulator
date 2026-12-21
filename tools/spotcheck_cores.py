# -*- coding: utf-8 -*-
"""R1657: 把手工抽查做成仓库工具 `tools/spotcheck_cores.py`。

用法：
    python tools/spotcheck_cores.py cps2 ss neogeo
    python tools/spotcheck_cores.py --all      # 抽默认 3 个

对每个核：跑 `--<core>-exam`（stdout + emu_log.txt）与 `--<core>-sample`，
与 `docs/CORE_VERDICTS.md` 里的「✅ N 条」与「✅ 指标 X」逐项对比。
不一致 ⇒ 打印差异并返回 1。
"""
import io
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(REPO, "tools")
sys.path.insert(0, TOOLS)
sys.path.insert(0, os.path.join(TOOLS, "probes"))

import paths
import core_verdicts_probe as cv

DOC = os.path.join(REPO, "docs", "CORE_VERDICTS.md")


def table_row(core):
    txt = io.open(DOC, encoding="utf-8", errors="replace").read()
    for ln in txt.splitlines():
        if ln.startswith("| %s |" % core):
            m_exam = re.search(r"\u2705 (\d+) \u6761", ln)
            m_px = re.search(r"\u2705 \u6307\u6807 (\d+)", ln)
            return (int(m_exam.group(1)) if m_exam else None,
                    int(m_px.group(1)) if m_px else None)
    return None, None


def run_one(core):
    want_exam, want_px = table_row(core)
    exam = cv._exam_pass(core)
    if core in ("msx", "zx", "psx"):          # R1660: \u5185\u7f6e\u573a\u666f\uff0c\u4e0d\u5403 ROM \u8def\u5f84
        good, px = cv._builtin_sample(core)
    else:
        rom, frames = cv._SAMPLE_OVERRIDE.get(core, (cv._sample_map().get(core), 60))
        good, px = cv._sample_pass(core, rom, frames)
    ok = (want_exam is not None and exam == want_exam and good and px == want_px)
    print("%-8s exam=%s (expect %s) px=%s (expect %s) %s" % (
        core, exam if exam is not None else "-", want_exam,
        px if good else "-", want_px, "OK" if ok else "MISMATCH"))
    return ok


def all_cores():
    txt = io.open(DOC, encoding="utf-8", errors="replace").read()
    out = []
    for ln in txt.splitlines():
        m = re.match(r"\| ([a-z0-9]+) \|", ln)
        if m:
            out.append(m.group(1))
    return out


def main(argv):
    if "--list" in argv:
        cs = all_cores()
        print(" ".join(cs))
        print("%d \u4e2a\u6838" % len(cs))
        return 0
    cores = [a for a in argv if not a.startswith("-")]
    if "--all" in argv:
        cores = all_cores()
    if not cores:
        cores = ["cps2", "ss", "neogeo"]
    bad = 0
    for c in cores:
        if not run_one(c):
            bad += 1
    print("%d/%d \u6838\u6838\u5bf9\u4e00\u81f4" % (len(cores) - bad, len(cores)))
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
