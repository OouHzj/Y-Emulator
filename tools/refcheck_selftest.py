# -*- coding: utf-8 -*-
"""R1120c: 给 refcheck 加 --selftest（验证公共函数本身可用）。

  1) section_lines：在临时文本里取「### 未核实」段，必须只返回该段
  2) table_rows：必须跳过表头与分隔线
  3) blank_cell_selftest 已被三个校验器各自验证过
"""
import io
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import refcheck


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    text = (
        u"# T\n\n"
        u"### 可核实\n\n"
        u"| 项 | 内容 |\n|---|---|\n| a | b |\n\n"
        u"### 未核实（说明）\n\n"
        u"| 项 | 为什么 |\n|---|---|\n| x | 需要真机 |\n| y | 同上 |\n\n"
        u"### 处置\n\n"
        u"不做。\n"
    )
    seg = refcheck.section_lines(text, u"未核实")
    ok1 = (len(seg) > 0) and any(u"x" in ln for ln in seg) and not any(u"| a |" in ln for ln in seg)

    rows = refcheck.table_rows(seg)
    ok2 = (len(rows) == 2) and (rows[0][0] == u"x") and (rows[1][0] == u"y")

    # table_rows 必须跳过表头与分隔线
    hdr = refcheck.table_rows([u"| 项 | 为什么 |", u"|---|---|", u"| x | y |"])
    ok3 = (len(hdr) == 1) and (hdr[0][0] == u"x")

    problems = []
    if not ok1:
        problems.append(u"section_lines 没正确截取段落")
    if not ok2:
        problems.append(u"table_rows 行数或内容不对")
    if not ok3:
        problems.append(u"table_rows 没跳过表头")

    if problems:
        for p in problems:
            print(u"FAIL: " + p)
        return 1
    print(u"OK: 公共函数（分段 / 表格 / 跳表头）行为正确")
    return 0


if __name__ == "__main__":
    sys.exit(main())
