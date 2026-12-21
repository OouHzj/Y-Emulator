# -*- coding: utf-8 -*-
"""分析 ring.txt 尾部：按 CPU 统计 PC 直方图、异常向量活动、最后状态
用法: python tools/ring_tail4.py [尾行数=200000]
"""
import sys
from collections import Counter

n = int(sys.argv[1]) if len(sys.argv) > 1 else 200000
with open("ring.txt", "r", encoding="utf-8", errors="ignore") as f:
    lines = f.read().splitlines()
tail = lines[-n:]
print("总行数 %d，分析尾部 %d 行" % (len(lines), len(tail)))

h = [Counter(), Counter()]
vec = [Counter(), Counter()]
last = [None, None]
for ln in tail:
    f = ln.split()
    if len(f) < 4:
        continue
    cpu = int(f[0]); pc = f[2].lower()
    h[cpu][pc] += 1
    p = int(pc, 16)
    if p < 0x1000 or (0xFFFF0000 <= p < 0xFFFF1000):
        vec[cpu][pc] += 1
    last[cpu] = ln

for c in (0, 1):
    print("\n== cpu%d 指令数 %d，向量区指令 %d ==" % (c, sum(h[c].values()), sum(vec[c].values())))
    for pc, cnt in h[c].most_common(12):
        print("   %s  %d" % (pc, cnt))
    print("   最后一条: %s" % last[c])