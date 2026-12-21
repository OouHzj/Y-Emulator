# -*- coding: utf-8 -*-
"""R1676: 5/10 \u8f6e\u8282\u70b9\u68c0\u67e5 \u2014\u2014 \u6700\u8fd1\u4e00\u4e2a 5 \u7684\u500d\u6570\u8f6e\u5fc5\u987b\u6709\u300c\u8f6e\u8282\u70b9\u300d\u8bb0\u5f55\u3002"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import re

ROUNDS = _os.path.join(paths.DOCS, "ROUNDS.md")


def main():
    txt = io.open(ROUNDS, encoding="utf-8", errors="replace").read()
    blocks = re.split(r"^## R(\d+)\s*$", txt, flags=re.M)
    entries = {}
    for i in range(1, len(blocks) - 1, 2):
        entries[int(blocks[i])] = blocks[i + 1]
    if not entries:
        print("FAIL: ROUNDS.md \u6ca1\u6709\u6761\u76ee")
        return 1
    cur = max(entries)
    lo = cur - 4
    hits = [n for n, b in entries.items() if lo <= n <= cur and u"\u8f6e\u8282\u70b9" in b]
    if not hits:
        print("FAIL: R%d..R%d \u4e94\u8f6e\u5185\u6ca1\u6709\u4efb\u4f55\u300c\u8f6e\u8282\u70b9\u300d\u8bb0\u5f55" % (lo, cur))
        return 1
    print("OK: R%d..R%d \u5185\u6709\u8f6e\u8282\u70b9\u8bb0\u5f55 %s\uff08\u5f53\u524d R%d\uff09" % (lo, cur, ",".join("R%d" % n for n in sorted(hits)), cur))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
