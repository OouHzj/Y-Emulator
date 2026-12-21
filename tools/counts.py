#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""counts.py —— 项目计数一览（R661 起，R667 加 --check）

用法：
  python tools/counts.py [--json]     # 只观测，主计数为 0 才返回 1
  python tools/counts.py --check      # 严格模式：与 docs/STATE.md 的「计数一览」表比对，不一致返回 1
"""
import glob
import json
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def read(rel):
    with open(os.path.join(REPO, rel), "r", encoding="utf-8", errors="replace") as f:
        return f.read()


def measure():
    regress = read("tools/regress.py")
    gates_md = read("docs/GATES.md")
    compat = read("docs/COMPAT.md")
    state = read("docs/STATE.md")
    entries = re.findall(r'\(\s*"([a-z0-9\-]+)"\s*,\s*\[\s*"--', regress)
    gates_rows = re.findall(r"^\|\s*`([a-z0-9_\-]+)`\s*\|", gates_md, re.M)
    flags = set()
    for txt in (compat, state, regress):
        flags.update(re.findall(r"--([a-z0-9\-]+)", txt))
    return {
        "regressEntries": len(entries),
        "gatesRows": len(gates_rows),
        "distinctFlags": len(flags),
        "summaries": len(glob.glob(os.path.join(REPO, "docs", "SUMMARY_*.md"))),
        "roundReports": len(glob.glob(os.path.join(REPO, "r[0-9][0-9][0-9]", "round*_report.md"))),
    }


def state_table():
    """从 STATE 的「计数一览」表里抽取 (label -> value)。"""
    txt = read("docs/STATE.md")
    out = {}
    pat = re.compile(r"^\|\s*([^|]+?)\s*\|\s*(\d+)\s*\|", re.M)
    for label, val in pat.findall(txt):
        out[label.strip()] = int(val)
    return out


def main():
    m = measure()
    if "--check" in sys.argv:
        tbl = state_table()
        pairs = [("regress 条目", "regressEntries"), ("GATES 行", "gatesRows")]
        fails = 0
        for label, key in pairs:
            want = tbl.get(label)
            got = m[key]
            ok = want == got
            print("%-14s STATE=%-5s measured=%-5s %s" % (label, want, got, "OK" if ok else "MISMATCH"))
            if not ok:
                fails += 1
        print("total %d, failed %d" % (len(pairs), fails))
        return 1 if fails else 0

    if "--json" in sys.argv:
        print(json.dumps(m, ensure_ascii=False, indent=2))
    else:
        print("regress entries : %d" % m["regressEntries"])
        print("GATES rows      : %d" % m["gatesRows"])
        print("distinct --flags: %d" % m["distinctFlags"])
        print("SUMMARY docs    : %d" % m["summaries"])
        print("round reports   : %d" % m["roundReports"])
    return 1 if any(m[k] == 0 for k in ("regressEntries", "gatesRows", "distinctFlags")) else 0


if __name__ == "__main__":
    sys.exit(main())
