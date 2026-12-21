#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""probe_source.py —— 源码定位辅助（R727 工具轮）

用法：
    python tools/probe_source.py <文件> "<子串>" [--before N] [--after N]
    python tools/probe_source.py src/main.cpp "--test" --after 400

作用：打印第一个命中的位置与上下文，用来快速确认「某段代码到底长什么样」，
避免盲改（本项目 R631/R702/R713 都是盲改嵌套块导致的返工）。
"""
import io
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    path, needle = sys.argv[1], sys.argv[2]
    before, after = 200, 600
    if "--before" in sys.argv:
        before = int(sys.argv[sys.argv.index("--before") + 1])
    if "--after" in sys.argv:
        after = int(sys.argv[sys.argv.index("--after") + 1])

    text = io.open(path, "r", encoding="utf-8", errors="replace", newline="").read()
    i = text.find(needle)
    if i < 0:
        print("not found: %s in %s" % (needle, path))
        return 1
    lo = max(0, i - before)
    hi = min(len(text), i + len(needle) + after)
    line = text.count("\n", 0, i) + 1
    print("found at offset %d, line %d" % (i, line))
    print("-" * 60)
    print(text[lo:hi])
    print("-" * 60)
    return 0


if __name__ == "__main__":
    sys.exit(main())
