#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 38 轮：分析名字输入界面截图，量化汉字网格单元坐标。
用法: python tools/r38_grid.py shot.bmp
输出底屏(下屏, y 0..191) 的暗像素行/列直方图，用于定位网格行列。
"""
import struct, sys

def read_bmp(path):
    d = open(path, 'rb').read()
    assert d[:2] == b'BM'
    off = struct.unpack_from('<I', d, 10)[0]
    w = struct.unpack_from('<i', d, 18)[0]
    h = struct.unpack_from('<i', d, 22)[0]
    bpp = struct.unpack_from('<H', d, 28)[0]
    bypp = bpp // 8
    flip = h > 0
    h = abs(h)
    stride = ((w * bpp + 31) // 32) * 4
    rows = []
    for y in range(h):
        src = h - 1 - y if flip else y
        base = off + src * stride
        row = []
        for x in range(w):
            b, g, r = d[base + x*bypp], d[base + x*bypp+1], d[base + x*bypp+2]
            row.append((r, g, b))
        rows.append(row)
    return w, h, rows

w, h, rows = read_bmp(sys.argv[1])
print("图尺寸 %dx%d" % (w, h))
# 上屏 rows 0..191，下屏 rows 192..383
TOP = 192
def is_dark(px):
    r, g, b = px
    return r + g + b < 240   # 暗像素(字符/边框)

print("=== 下屏行直方图(暗像素数/行, 每2行合并) ===")
for y in range(0, 192, 4):
    yy = TOP + y
    cnt = sum(1 for x in range(w) if is_dark(rows[yy][x]))
    print("y=%3d %s %d" % (y, '#' * (cnt // 8), cnt))
print("=== 下屏列直方图(暗像素数/列, 每1列) ===")
for x in range(0, w, 2):
    cnt = sum(1 for y in range(192) if is_dark(rows[TOP + y][x]))
    if cnt > 0:
        print("x=%3d %s %d" % (x, '#' * (cnt // 4), cnt))
