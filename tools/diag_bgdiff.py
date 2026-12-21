#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 25 轮排查：定位 C++ --shot 与 render24.py 的 BG 差异来自哪个调色板索引。"""
import struct, sys, zlib
sys.path.insert(0, 'tools')
from cmp_shot import decode_png

shot, png, palpath = sys.argv[1], sys.argv[2], sys.argv[3]
d = open(shot, 'rb').read()
off = struct.unpack_from('<I', d, 10)[0]
W = struct.unpack_from('<i', d, 18)[0]
rowsz = (W*3+3)//4*4
_, _, py = decode_png(png)
pal = open(palpath, 'rb').read()

# RGB -> 索引（BG 调色板 0..127）
rev = {}
for k in range(128):
    v = pal[k*2] | (pal[k*2+1] << 8)
    rev[((v & 31)*255//31, ((v >> 5) & 31)*255//31, ((v >> 10) & 31)*255//31)] = k
bgset = set(rev.keys())

from collections import Counter
pairs = Counter()
samples = []
for y in range(192):
    base = off + (192 + y)*rowsz
    for x in range(W):
        c = (d[base+x*3+2], d[base+x*3+1], d[base+x*3])
        p = (py[y][x*3], py[y][x*3+1], py[y][x*3+2])
        if abs(c[0]-p[0]) > 8 or abs(c[1]-p[1]) > 8 or abs(c[2]-p[2]) > 8:
            if c in bgset:
                pairs[(rev.get(c, -1), rev.get(p, -2))] += 1
                if len(samples) < 12:
                    samples.append((x, y, rev.get(c, -1), rev.get(p, -2), c, p))
print('最常见 (C++索引, Python索引) 组合：')
for k, n in pairs.most_common(12):
    print('   C++=%-4d PY=%-4d  次数=%d   %s' % (k[0], k[1], n,
          '(同子调色板不同像素)' if k[0] // 16 == k[1] // 16 else '(子调色板不同!)'))
print('样例坐标:')
for s in samples:
    print('   (%3d,%3d) C++idx=%-3d PYidx=%-3d' % s[:4])
