#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 38 轮：比较两张 256x384 截图，输出上/下屏差异像素数与差异块的粗粒度分布。
用法: python tools/r38_diff.py a.bmp b.bmp
"""
import struct, sys

def read_bmp(path):
    d = open(path, 'rb').read()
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

w, h, A = read_bmp(sys.argv[1])
_, _, B = read_bmp(sys.argv[2])
def diff_region(y0, y1, label):
    n = 0; xmin = w; xmax = -1; ymin = 999; ymax = -1
    for y in range(y0, y1):
        for x in range(w):
            if A[y][x] != B[y][x]:
                n += 1
                if x < xmin: xmin = x
                if x > xmax: xmax = x
                if y < ymin: ymin = y
                if y > ymax: ymax = y
    bb = "(无差异)" if n == 0 else "bbox x[%d..%d] y[%d..%d](屏内y[%d..%d])" % (
        xmin, xmax, ymin, ymax, ymin - y0, ymax - y0)
    print("%s 差异像素=%d %s" % (label, n, bb))
    return n

diff_region(0, 192, "上屏")
diff_region(192, 384, "下屏")
# 下屏 8x8 块差异图
print("下屏 8x8 块差异图(每格=32x24 像素, 数字=差异像素数/64):")
for by in range(8):
    line = ""
    for bx in range(8):
        c = 0
        for y in range(192 + by*24, 192 + (by+1)*24):
            for x in range(bx*32, (bx+1)*32):
                if A[y][x] != B[y][x]: c += 1
        line += "%3d " % (c // 64 if c else 0)
    print("  " + line)
