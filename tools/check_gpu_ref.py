# -*- coding: utf-8 -*-
"""GPU 参考文档的自动校验（R1117，R1120 起用 refcheck 公共部分）。

三条规则：
  1) 每个「未核实」表格项必须给出**为什么没核实**
  2) 文档引用的 GP1 命令号必须能在源码里找到对应处理
  3) 文档必须写明「处置」
"""
import io, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refcheck

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REF = os.path.join(REPO, "tools", "ref", "psx_gpu_ref.md")
GPU_C = os.path.join(REPO, "src", "core", "psx_gpu.cpp")
PSX_C = os.path.join(REPO, "src", "core", "psx.cpp")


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

    src = (io.open(GPU_C, encoding="utf-8").read() +
           io.open(PSX_C, encoding="utf-8").read()).lower()
    for m in re.finditer(r"GP1\((0x[0-9A-Fa-f]{2})\)", text):
        code = m.group(1).lower().replace("0x", "")
        if code not in src:
            problems.append(u"文档提到 GP1(%s)，源码里找不到" % m.group(1))

    if u"处置" not in text:
        problems.append(u"缺少「处置」小节")
    return problems


def selftest():
    return refcheck.blank_cell_selftest(REF, scan, u"需要真机")


def main():
    if "--selftest" in sys.argv:
        return selftest()
    return refcheck.report(scan(), u"未核实项都有理由、命令号可追溯、处置已写明", u"GPU 参考校验")


if __name__ == "__main__":
    sys.exit(main())
