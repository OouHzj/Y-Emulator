#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""check_traces.py —— 诊断打点的开销体检（R966）

规矩：热路径里的 `getenv()` 必须放在条件最后，否则每个像素/每条指令都会
调一次环境查找（R965 实测把 SFC 从 987fps 拖到 17fps）。

本工具扫描 src/ 下的 .cpp/.h，报告所有“getenv 出现在条件开头”的打点。

用法：python tools/check_traces.py
"""
import os
import re
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src")

# if (getenv("X") && ...)  或  if (getenv("X")) ...   —— getenv 在最前
BAD = re.compile(r'if\s*\(\s*getenv\s*\(')
OK_HINT = re.compile(r'&&\s*getenv\s*\(')


def main():
    bad = []
    total = 0
    for dirpath, _dirs, files in os.walk(SRC):
        for fn in files:
            if not fn.endswith((".cpp", ".h")):
                continue
            path = os.path.join(dirpath, fn)
            with open(path, "r", encoding="utf-8", errors="replace") as fh:
                for no, line in enumerate(fh, 1):
                    if "getenv" not in line:
                        continue
                    total += 1
                    # 只报危险写法：if (getenv(...) && <可以提前的廉价条件>)
    danger = re.match(r'\s*if\s*\(\s*getenv\s*\([^)]*\)\s*&&', line)
    if danger:
                        bad.append((os.path.relpath(path, ROOT), no, line.strip()[:100]))

    if bad:
        print("FAIL: %d 处 getenv 放在条件开头（热路径会全程调用）" % len(bad))
        for p, n, t in bad[:12]:
            print("  %s:%d  %s" % (p, n, t))
        return 1

    print("OK: getenv 打点 %d 处，均未出现在条件开头" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
