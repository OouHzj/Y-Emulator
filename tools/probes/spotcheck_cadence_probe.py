# -*- coding: utf-8 -*-
"""R1661: \u56db\u53e3\u5f84\u5168\u8868\u590d\u6838\u7684\u8282\u594f\u68c0\u67e5\uff08\u6700\u8fd1 15 \u8f6e\u5185\u5fc5\u987b\u6709\u4e00\u6761\u8bb0\u5f55\uff09\u3002"""
import io
import os
import re
import sys

import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

DOC = os.path.join(paths.DOCS, "SPOTCHECK.md")
ROUNDS = os.path.join(paths.DOCS, "ROUNDS.md")


def main():
    if not os.path.exists(DOC):
        print("FAIL: \u7f3a docs/SPOTCHECK.md")
        return 1
    txt = io.open(DOC, encoding="utf-8", errors="replace").read()
    marks = [int(m) for m in re.findall(r"^###\s*R(\d+)", txt, re.M)]
    if not marks:
        print("FAIL: SPOTCHECK.md \u6ca1\u6709\u4efb\u4f55 ### R\u6570\u5b57 \u8bb0\u5f55")
        return 1
    latest = max(marks)
    # R1663: \u6807\u9898\u683c\u5f0f\u5fc5\u987b\u662f `### R<n> \u00b7 <a>/<b> \u4e00\u81f4`
    pat = re.compile(r"^###\s*R%d\s*\u00b7\s*(\d+)/(\d+)\s*\u4e00\u81f4\s*$" % latest, re.M)
    if not pat.search(txt):
        print("FAIL: \u6700\u65b0\u4e00\u6761\u8bb0\u5f55 R%d \u7684\u6807\u9898\u683c\u5f0f\u4e0d\u5bf9\uff08\u5e94\u4e3a `### R%d \u00b7 a/b \u4e00\u81f4`\uff09" % (latest, latest))
        return 1
    rt = io.open(ROUNDS, encoding="utf-8", errors="replace").read()
    cur = max(int(x) for x in re.findall(r"^## R(\d+)", rt, re.M))
    gap = cur - latest
    if gap > 15:
        print("FAIL: \u6700\u8fd1\u4e00\u6b21\u5168\u8868\u590d\u6838 R%d\uff0c\u8ddd\u5f53\u524d R%d \u5df2 %d \u8f6e\uff08>15\uff09" % (latest, cur, gap))
        return 1
    print("OK: \u6700\u8fd1\u4e00\u6b21\u5168\u8868\u590d\u6838 R%d\uff0c\u5f53\u524d R%d\uff08\u5dee %d \u8f6e\uff09" % (latest, cur, gap))
    # R1724: CADENCE.md \u5fc5\u987b\u540c\u65f6\u5199\u5230\u56db\u5c42\u8282\u62cd\u4e0e jitter-cadence
    _cd = io.open(os.path.join(paths.DOCS, "CADENCE.md"), encoding="utf-8", errors="replace").read()
    for _w in (u"node-cadence", u"spotcheck-cadence", u"summary15-cadence", u"summary-cadence", u"jitter-cadence", u"render-determinism", u"\u6539\u5feb\u7167\u5b57\u6bb5", u"\u89c4\u5219\u94fe"):
        if _w not in _cd:
            print("FAIL: CADENCE.md \u7f3a\u5c11 " + _w)
            return 1

    # R1739: README \u5fc5\u987b\u6709\u89c4\u5219\u94fe\u5165\u53e3
    _rm = io.open(os.path.join(paths.DOCS, "README.md"), encoding="utf-8", errors="replace").read()
    if u"\u5feb\u7167\u91cd\u5efa\u89c4\u5219\u94fe" not in _rm:
        print("FAIL: README.md \u7f3a\u5c11\u300c\u5feb\u7167\u91cd\u5efa\u89c4\u5219\u94fe\u300d\u5165\u53e3")
        return 1

    return 0




if __name__ == "__main__":
    sys.exit(main())
