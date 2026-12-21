#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""progress.py —— 进度自检（R811）

统计：
  * docs/ROUNDS.md 里记录的轮次数
  * rNN 目录数量与其中的 roundNNN_report.md 数量
  * 缺失报告的轮次（有目录无报告）
  * docs/GATES.md 行数、regress.py 注册条目数

用法：
    python tools/progress.py
"""
import io
import os
import re
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def count_rounds():
    p = os.path.join(ROOT, "docs", "ROUNDS.md")
    if not os.path.exists(p):
        return 0
    s = io.open(p, encoding="utf-8", errors="replace").read()
    return len(re.findall(r"^## R(\d+)", s, flags=re.M))


def scan_reports():
    dirs = []
    for name in os.listdir(ROOT):
        if re.fullmatch(r"r\d{3}", name) and os.path.isdir(os.path.join(ROOT, name)):
            dirs.append(name)
    dirs.sort()
    have, missing = [], []
    naming_variants = []
    for d in dirs:
        files = os.listdir(os.path.join(ROOT, d))
        hit = [f for f in files if re.fullmatch(r"round\d{3}.*\.md", f)]
        for f in hit:
            if not re.fullmatch(r"round\d{3}_report\.md", f):
                naming_variants.append(d + "/" + f)
        (have if hit else missing).append(d)
    return dirs, have, missing, naming_variants


def count_coverage():
    p = os.path.join(ROOT, "docs", "COVERAGE.md")
    if not os.path.exists(p):
        return -1
    n = 0
    for ln in io.open(p, encoding="utf-8", errors="replace"):
        if ln.startswith("|") and u"不覆盖" not in ln:
            n += 1
    return n - 1


def count_gates():
    p = os.path.join(ROOT, "docs", "GATES.md")
    if not os.path.exists(p):
        return 0
    s = io.open(p, encoding="utf-8", errors="replace").read()
    return len([ln for ln in s.splitlines() if ln.startswith("|")]) - 2


def count_entries():
    p = os.path.join(ROOT, "tools", "regress.py")
    s = io.open(p, encoding="utf-8", errors="replace").read()
    return len(re.findall(r'\("[\w-]+",\s*\[', s))


def main():
    rounds = count_rounds()
    dirs, have, missing, naming_variants = scan_reports()
    print("ROUNDS.md 轮次条目 :", rounds)
    print("rNN 目录          :", len(dirs), (dirs[0] + " .. " + dirs[-1]) if dirs else "")
    print("有报告的目录      :", len(have))
    print("缺报告的目录      :", len(missing), missing[:10])
    print("命名不一致的报告  :", len(naming_variants), naming_variants[:8])
    print("COVERAGE.md 核心行 :", count_coverage())
    print("GATES.md 行数     :", count_gates())
    print("regress 考卷条目  :", count_entries())
    return 0


if __name__ == "__main__":
    sys.exit(main())
