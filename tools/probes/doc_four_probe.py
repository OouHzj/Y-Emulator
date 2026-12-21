# -*- coding: utf-8 -*-
"""R1665: \u6bcf\u4e2a\u6838\u7684\u6587\u6863\u5fc5\u987b\u5199\u51fa\u56db\u53e3\u5f84\uff08\u5b58\u5728 + \u975e\u7a7a + \u56db\u4e2a\u8bcd\uff09\u3002"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import re

import core_verdicts_probe as cv

DOC = _os.path.join(paths.DOCS, "CORE_VERDICTS.md")
WORDS = (u"\u80fd\u542f\u52a8", u"\u6709\u8003\u5377", u"\u6709\u6837\u4f8b", u"\u6709\u6587\u6863")


def main():
    txt = io.open(DOC, encoding="utf-8", errors="replace").read()
    cores = re.findall(r"^\| ([a-z0-9]+) \|", txt, re.M)
    bad = []
    for c in cores:
        name = cv._doc_for(c)
        if not name:
            bad.append("%s \u65e0\u6587\u6863" % c)
            continue
        p = _os.path.join(paths.DOCS, name)
        if not _os.path.exists(p):
            bad.append("%s \u6587\u6863\u4e0d\u5b58\u5728: %s" % (c, name))
            continue
        body = io.open(p, encoding="utf-8", errors="replace").read()
        if len(body.encode("utf-8")) < 500:
            bad.append("%s \u6587\u6863\u8fc7\u5c0f: %s" % (c, name))
        miss = [w for w in WORDS if w not in body]
        if miss:
            bad.append("%s \u7f3a\u8bcd: %s" % (c, ",".join(miss)))
    if bad:
        for b in bad:
            print("FAIL: " + b)
        return 1
    print("OK: %d \u4e2a\u6838\u7684\u6587\u6863\u90fd\u5199\u51fa\u4e86\u56db\u53e3\u5f84" % len(cores))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
