# -*- coding: utf-8 -*-
"""R1454: `tools/state_claims.py` —— STATE.md 里的考卷条数必须可复算。

STATE 每轮都写「考卷 **190 条**」，这是手写的。本工具：
  1) 解析 `docs/STATE.md` 里的 `考卷 **N 条**`；
  2) 从 `tools/regress.py` 的考卷表统计 `psx-*` 考卷的 minPass 总和；
  3) 不一致就红。
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
STATE = os.path.join(REPO, "docs", "STATE.md")
REG = os.path.join(REPO, "tools", "regress.py")

ROW = re.compile(r'\(\s*"(psx-[a-z0-9-]+)"\s*,\s*\[[^\]]*\]\s*,\s*(\d+)\s*\)')


def claimed():
    t = io.open(STATE, encoding="utf-8", errors="replace").read()
    m = re.search(r"\u8003\u5377\s*\*\*(\d+)\s*\u6761\*\*", t)
    return int(m.group(1)) if m else None


def actual():
    s = io.open(REG, encoding="utf-8", errors="replace").read()
    rows = ROW.findall(s)
    return len(rows), sum(int(n) for _n, n in rows)


def probe():
    c = claimed()
    n, total = actual()
    if c is None:
        return False, u"STATE \u672a\u627e\u5230\u300c\u8003\u5377 **N \u6761**\u300d", n, total
    ok = c == total
    detail = u"PS1 \u8003\u5377 %d \u4e2a \u00b7 STATE \u58f0\u79f0 %d \u6761 \u00b7 \u5b9e\u6d4b %d \u6761 \u00b7 %s" % (
        n, c, total, u"\u4e00\u81f4" if ok else u"\u4e0d\u4e00\u81f4")
    return ok, detail, n, total


def run():
    ok, detail, _n, _t = probe()
    return (ok, detail)


def main():
    ok, detail, _n, _t = probe()
    print(detail)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
