# -*- coding: utf-8 -*-
"""tools/probes/nds_open_items_probe.py —— NDS_RENDER.md §8.2 未验证项必须 ≤3 条（R1552）。

规则：
  1) 必须存在「### 8.2 仍未验证」小节；
  2) 该小节的表格数据行（以 `| ` 开头且不是表头/分隔行）**不得超过 3 条**；
  3) 每条必须有非空的「怎么算测过」列（最后一列）。
目的：R1553 起每做完一条要删一行，防止清单越堆越长、"永远做不完"。
"""
import io
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "NDS_RENDER.md")


def probe():
    if not os.path.exists(DOC):
        return False, u"NDS_RENDER.md \u4e0d\u5b58\u5728", []
    t = io.open(DOC, encoding="utf-8", errors="replace").read()
    i = t.find(u"### 8.2")
    if i < 0:
        return False, u"\u627e\u4e0d\u5230 \u00a78.2 \u5c0f\u8282", []
    j = t.find(u"\n### ", i + 5)
    seg = t[i: j if j > 0 else len(t)]
    rows = []
    for ln in seg.split("\n"):
        s = ln.strip()
        if not s.startswith("|"):
            continue
        cells = [c.strip() for c in s.strip("|").split("|")]
        if len(cells) < 2:
            continue
        if set(cells[0]) <= set("-: "):
            continue
        if cells[0].startswith(u"\u5e8f\u53f7") or cells[0].startswith("#"):
            continue
        rows.append(cells)
    bad = []
    if len(rows) > 3:
        bad.append(u"\u672a\u9a8c\u8bc1\u9879 %d \u6761\uff08\u4e0a\u9650 3\uff09" % len(rows))
    for r in rows:
        if len(r) < 3 or not r[-1]:
            bad.append(u"\u6761\u76ee\u7f3a\u300c\u600e\u4e48\u7b97\u6d4b\u8fc7\u300d\uff1a%s" % r[0][:20])
    ok = not bad
    return ok, u"\u00a78.2 \u672a\u9a8c\u8bc1\u9879\uff1a%d \u6761 \u00b7 \u95ee\u9898 %d" % (len(rows), len(bad)), bad


def run():
    ok, d, _b = probe()
    return (ok, d)


def main():
    ok, d, bad = probe()
    print(d)
    for b in bad:
        print("  [BAD] " + b)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
