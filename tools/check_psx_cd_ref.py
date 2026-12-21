# -*- coding: utf-8 -*-
"""PS1 CD-ROM 参考文档的自动校验（R1122 由 tools/new_ref.py 生成）。

三条规则：
  1) 每个「未核实」表格项必须给出**为什么没核实**（至少 2 行）
  2) 文档提到的 `0x` 偏移必须能在 psx_cd.cpp 里找到，或该行明确标为未实现
  3) 文档必须写明「处置」
"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refcheck

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(REPO, "tools", "ref", "psx_cd_ref.md")
SRCS = [os.path.join(REPO, p) for p in ['src/core/psx_cd.cpp', 'src/core/psx.cpp']]

OK_MSG = u"未核实项都有理由、偏移可追溯、处置已写明"


def scan(path=REF):
    problems = []
    if not os.path.exists(path):
        return [u"参考文档不存在"]
    text = io.open(path, encoding="utf-8").read()

    if u"未核实" not in text:
        problems.append(u"没有「未核实」小节")
    else:
        rows = refcheck.table_rows(refcheck.section_lines(text, u"未核实"))
        if len(rows) < 2:
            problems.append(u"未核实表只有 %d 行（至少 2 行）" % len(rows))
        for cols in rows:
            if len(cols) < 2 or not cols[1] or u"待填" in cols[1]:
                problems.append(u"未核实项没写理由: %s" % cols[0])

    missing = [p for p in SRCS if not os.path.exists(p)]
    for p in missing:
        problems.append(u"源码不存在: %s" % os.path.basename(p))
    src_all = u"".join(io.open(p, encoding="utf-8").read() for p in SRCS if os.path.exists(p))
    for m in re.finditer(r"0x[0-9A-Fa-f]{4,}", text):
        line_start = text.rfind(u"\n", 0, m.start()) + 1
        line_end = text.find(u"\n", m.end())
        if line_end < 0:
            line_end = len(text)
        ctx = text[line_start:line_end]
        if (u"未核实" in ctx) or (u"不实现" in ctx) or (u"未实现" in ctx):
            continue
        cov, _why = refcheck.covers_offset(src_all, m.group(0))
        if not cov:
            problems.append(u"文档提到 %s，源码里既没有也没标未实现" % m.group(0))

    if u"处置" not in text:
        problems.append(u"缺少「处置」小节")
    if u"待填" in text:
        problems.append(u"文档里还有「待填」占位")
    return problems


def selftest():
    return refcheck.blank_cell_selftest(REF, scan, u"需要真机") if u"需要真机" in io.open(
        REF, encoding="utf-8").read() else refcheck.blank_cell_selftest(REF, scan, u"")


def main():
    if "--selftest" in sys.argv:
        return selftest()
    return refcheck.report(scan(), OK_MSG, u"PS1 CD-ROM 参考校验")


if __name__ == "__main__":
    sys.exit(main())
