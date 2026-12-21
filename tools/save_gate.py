# -*- coding: utf-8 -*-
"""R1373: 存档字段按核基线闸门（由 tools/save_field_probe.py 驱动）。

**为什么按核**：总量基线会掩盖单核变化 —— A 核减 5、B 核增 5，总量不变但问题转移了。

**基线来源**：R1372 结束实测。**收紧基线**只需改这里的数字。
"""
import io
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import save_field_probe as sfp          # noqa: E402

BASELINE = {
    "cps1": 0,
    "gb": 0,
    "gba": 0,
    "md": 0,
    "nes": 0,
    "pce": 0,
    "sfc": 0,
    "sms": 0,
    "ss": 0,
    "wsc": 0,
}


def run():
    over = []
    under = []
    for cid, base in sorted(BASELINE.items()):
        h, c = sfp.CORES[cid]
        r = sfp.probe_core(cid, h, c)
        if not r:
            continue
        n = len(r["missing"])
        if n > base:
            over.append((cid, n, base, r["missing"][:5]))
        elif n < base:
            under.append((cid, n, base))
    if over:
        for cid, n, base, sample in over:
            print("  %s: %d > 基线 %d（新增示例：%s）" %
                  (cid, n, base, ", ".join(sample)))
        return False, u"%d 个核超出基线" % len(over)
    msg = u"全部 %d 核 ≤ 基线" % len(BASELINE)
    if under:
        msg += u"（%d 个核可收紧：%s）" % (
            len(under), ", ".join("%s %d→%d" % (c, b, n) for c, n, b in under))
    return True, msg


if __name__ == "__main__":
    ok, detail = run()
    print(("[OK]   " if ok else "[FAIL] ") + detail)
    sys.exit(0 if ok else 1)
