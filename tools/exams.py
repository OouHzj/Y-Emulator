#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""exams.py —— 汇总各核考卷的实际通过条数（R921）

目的：文档里的「N 条考卷」经常过时（R919 就修过三处）。
本工具直接跑一遍各核考卷，解析 "PASS n / FAIL m"，输出真实数字，
并可写到 docs/EXAM_COUNTS.md 供对照。

用法：
    python tools/exams.py            # 只打印
    python tools/exams.py --write    # 同时写 docs/EXAM_COUNTS.md
"""
import io
import os
import re
import subprocess
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, "build", "hmds.exe")

FLAGS = [
    ("md", "--md-exam"),
    ("md-vdp", "--md-vdp-exam"),
    ("sfc-video", "--sfc-video-exam"),
    ("sfc-hdma", "--sfc-hdma-exam"),
    ("sfc-irq", "--sfc-irq-exam"),
    ("spc700", "--sfc-snd-exam"),
    ("nes-ppu", "--nes-ppu-exam"),
    ("pce-vdc", "--pce-vdc-exam"),
    ("wsc", "--wsc-exam"),
    ("n64", "--n64-exam"),
    ("dos", "--dos-exam"),
]
PAT = re.compile(r"PASS\s+(\d+)\s*/\s*FAIL\s+(\d+)")


def one(flag):
    try:
        out = subprocess.run([EXE, flag], cwd=ROOT, capture_output=True,
                             timeout=300).stdout.decode("utf-8", "replace")
    except Exception as exc:                     # 超时/缺文件
        return None, None, str(exc)
    m = PAT.search(out)
    if not m:
        # 多数考卷把结论写进 emu_log.txt（LOGI），stdout 里没有
        logp = os.path.join(ROOT, "emu_log.txt")
        if os.path.exists(logp):
            with open(logp, "r", encoding="utf-8", errors="replace") as fh:
                m = PAT.search(fh.read())
    if not m:
        return None, None, "no PASS/FAIL line"
    return int(m.group(1)), int(m.group(2)), ""


def main():
    rows = []
    for name, flag in FLAGS:
        p, f, err = one(flag)
        rows.append((name, flag, p, f, err))
        if p is None:
            print("%-10s %-18s  ?? %s" % (name, flag, err))
        else:
            print("%-10s %-18s  PASS %3d  FAIL %d" % (name, flag, p, f))

    total = sum(r[2] for r in rows if r[2] is not None)
    fails = sum(r[3] for r in rows if r[3] is not None)
    print("合计: PASS %d / FAIL %d" % (total, fails))

    if "--check" in sys.argv:
        # R1742: 校验 docs/EXAM_COUNTS.md 与实跑是否一致
        path = os.path.join(ROOT, "docs", "EXAM_COUNTS.md")
        if not os.path.exists(path):
            print("FAIL: 缺 docs/EXAM_COUNTS.md")
            return 1
        old = io.open(path, encoding="utf-8").read()
        buf = [u"| 核 | 旗标 | PASS | FAIL |", u"|---|---|---|---|"]
        for name, flag, p, f, err in rows:
            buf.append(u"| %s | `%s` | %s | %s |" % (name, flag, "-" if p is None else p,
                                                       "-" if f is None else f))
        buf.append(u"| **合计** | | **%d** | **%d** |" % (total, fails))
        # R1742: 只比数据行（表头文案不参与），避免格式微差假红
        old_rows = [ln.strip() for ln in old.splitlines() if ln.strip().startswith("|")][2:]
        new_rows = [ln.strip() for ln in buf[2:]]
        if new_rows != old_rows:
            print("FAIL: EXAM_COUNTS.md 与实跑不一致（请跑 --write）")
            return 1
        print("OK: %d 项考卷条数与实跑一致（合计 %d）" % (len(rows), total))
        return 0

    if "--write" in sys.argv:
        path = os.path.join(ROOT, "docs", "EXAM_COUNTS.md")
        with open(path, "w", encoding="utf-8", newline="") as fh:
            fh.write(u"# 考卷条数实测（由 tools/exams.py 生成）\n\n")
            fh.write(u"| 核 | 旗标 | PASS | FAIL |\n|---|---|---|---|\n")
            for name, flag, p, f, err in rows:
                fh.write(u"| %s | `%s` | %s | %s |\n" %
                         (name, flag, "-" if p is None else p,
                          "-" if f is None else f))
            fh.write(u"| **合计** | | **%d** | **%d** |\n" % (total, fails))
        print("已写出 docs/EXAM_COUNTS.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
