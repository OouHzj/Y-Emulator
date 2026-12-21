#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""core_coverage.py —— 考卷旗标清单（R817，数据驱动）

不再用「核名 == 旗标前缀」的猜测映射，而是直接从 tools/regress.py 抽出
**实际存在的考卷旗标**，按关键词归组打印。

用法：
    python tools/core_coverage.py
    python tools/core_coverage.py --grep md
"""
import io
import os
import re
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

GROUPS = [
    ("NDS(显示/视频/统计)", ["display", "graphics", "video", "hdma", "irq", "spc700", "stats", "theme", "audio", "selfcheck", "nds"]),
    ("GBA/GB/NES", ["gba", "gb", "nes", "gbc"]),
    ("MD", ["md-"]),
    ("PCE/WSC", ["pce", "wsc"]),
    ("SFC", ["sfc"]),
    ("N64", ["n64"]),
    ("DOS", ["dos"]),
    ("SMS/CPS1/SS", ["sms", "cps1", "ss-"]),
    ("Java", ["java", "jar", "jvm", "class"]),
]


def load_flags():
    p = os.path.join(ROOT, "tools", "regress.py")
    s = io.open(p, encoding="utf-8", errors="replace").read()
    return sorted(set(re.findall(r'\("([\w-]+)",\s*\[\s*"--([\w-]+)"', s)))


def main():
    pairs = load_flags()
    flags = sorted(set(f for _, f in pairs))
    print("考卷旗标总数:", len(flags))
    grep = None
    if "--grep" in sys.argv:
        grep = sys.argv[sys.argv.index("--grep") + 1].lower()
    for title, keys in GROUPS:
        hit = [f for f in flags if any(k in f for k in keys)]
        if grep:
            hit = [f for f in hit if grep in f]
        print("%-22s %2d  %s" % (title, len(hit), hit[:8]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
