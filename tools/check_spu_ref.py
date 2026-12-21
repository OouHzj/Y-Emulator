# -*- coding: utf-8 -*-
"""SPU 参考文档的自动校验（R1119，R1120 起用 refcheck 公共部分）。

三条规则：
  1) 每个「未核实」表格项必须给出**为什么没核实**
  2) 文档提到的 0x1Cx 偏移必须能在 RegWr 里找到 case，或该行明确标为未实现
  3) 文档必须写明「处置」
"""
import io, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refcheck

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(REPO, "tools", "ref", "psx_spu_ref.md")
SPU_C = os.path.join(REPO, "src", "core", "psx_spu.cpp")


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
            problems.append(u"未核实表只有 %d 行" % len(rows))
        for cols in rows:
            if len(cols) < 2 or not cols[1]:
                problems.append(u"未核实项没写理由: %s" % cols[0])

    src = io.open(SPU_C, encoding="utf-8").read().lower()
    for m in re.finditer(r"0x1(?:C[0-9A-Fa-f])", text):
        code = m.group(0).lower()
        if ("case %su" % code) in src:
            continue
        line_start = text.rfind("\n", 0, m.start()) + 1
        line_end = text.find("\n", m.end())
        if line_end < 0:
            line_end = len(text)
        ctx = text[line_start:line_end]
        if (u"未核实" in ctx) or (u"不实现" in ctx) or (u"未实现" in ctx):
            continue
        problems.append(u"文档提到 %s，源码里既没有 case 也没标未实现" % m.group(0))

    if u"处置" not in text:
        problems.append(u"缺少「处置」小节")
    return problems


def selftest():
    return refcheck.blank_cell_selftest(REF, scan, u"需要真机")


def main():
    if "--selftest" in sys.argv:
        return selftest()
    return refcheck.report(scan(), u"未核实项都有理由、寄存器可追溯、处置已写明", u"SPU 参考校验")


if __name__ == "__main__":
    sys.exit(main())
