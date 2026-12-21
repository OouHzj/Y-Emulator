# -*- coding: utf-8 -*-
"""R1756: \u8d35\u95f8\u95e8\u8017\u65f6\u9884\u7b97\u6821\u9a8c\u3002

    python tools/gate_budget.py
"""
import io
import json
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CUR = os.path.join(REPO, "build", "gate_times.json")
BASE = os.path.join(REPO, "docs", "GATE_TIMES_BASELINE.json")
LIMIT = 2.5


def main():
    for p in (CUR, BASE):
        if not os.path.exists(p):
            print("FAIL: \u7f3a %s" % os.path.basename(p))
            return 1
    cur = float(json.loads(io.open(CUR, encoding="utf-8").read())["total"])
    base = float(json.loads(io.open(BASE, encoding="utf-8").read())["total"])
    if base <= 0:
        print("FAIL: \u57fa\u7ebf\u975e\u6b63")
        return 1
    ratio = cur / base
    if ratio > LIMIT:
        print("FAIL: \u8017\u65f6\u9000\u5316 %.1fs / \u57fa\u7ebf %.1fs = %.2f\u00d7 > %.1f\u00d7" % (cur, base, ratio, LIMIT))
        return 1
    note = ""
    if ratio < 0.25:
        note = "\uff08\u5feb\u4e8e\u57fa\u7ebf 4 \u500d\uff0c\u5efa\u8bae\u91cd\u5efa\u57fa\u7ebf\uff09"
    print("OK: %.1fs / \u57fa\u7ebf %.1fs = %.2f\u00d7%s" % (cur, base, ratio, note))
    return 0


if __name__ == "__main__":
    sys.exit(main())
