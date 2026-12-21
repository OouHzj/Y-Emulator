#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 44 轮：把若干 256x384 --shot BMP 的**下屏**同一子矩形裁出、放大、竖直拼成一张 BMP。
用途：一次性肉眼比对"不同触点→名字栏填入不同汉字"（无需 PIL）。

用法: python tools/r44_montage.py out.bmp <scale> <x0> <y0> <x1> <y1> <bmp1> <bmp2> ...
      下屏坐标 = 图像坐标（下屏 = 图像行 192..383）。
本脚本不画标签，拼图顺序 = 参数顺序。
"""
import struct, sys


def read_bmp(path):
    d = open(path, 'rb').read()
    assert d[:2] == b'BM', 'not BMP'
    off = struct.unpack_from('<I', d, 10)[0]
    w = struct.unpack_from('<i', d, 18)[0]
    h = struct.unpack_from('<i', d, 22)[0]
    bpp = struct.unpack_from('<H', d, 28)[0]
    bypp = bpp // 8
    flip = h > 0
    h = abs(h)
    stride = ((w * bpp + 31) // 32) * 4
    px = [[None] * w for _ in range(h)]   # px[y][x] = (b,g,r)
    for y in range(h):
        src = h - 1 - y if flip else y
        base = off + src * stride
        row = px[y]
        for x in range(w):
            p = base + x * bypp
            row[x] = (d[p], d[p + 1], d[p + 2])
    return w, h, px


def write_bmp24(path, w, h, px):
    stride = ((w * 3 + 3) // 4) * 4
    data = bytearray(stride * h)
    for y in range(h):
        src = h - 1 - y                       # 存成 bottom-up
        base = src * stride
        for x in range(w):
            b, g, r = px[y][x]
            data[base + x * 3 + 0] = b
            data[base + x * 3 + 1] = g
            data[base + x * 3 + 2] = r
    hdr = bytearray(54)
    hdr[0:2] = b'BM'
    fsz = 54 + len(data)
    struct.pack_into('<I', hdr, 2, fsz)
    struct.pack_into('<I', hdr, 10, 54)
    struct.pack_into('<I', hdr, 14, 40)
    struct.pack_into('<i', hdr, 18, w)
    struct.pack_into('<i', hdr, 22, h)
    struct.pack_into('<H', hdr, 26, 1)
    struct.pack_into('<H', hdr, 28, 24)
    struct.pack_into('<I', hdr, 34, len(data))
    open(path, 'wb').write(bytes(hdr) + bytes(data))


def main():
    out = sys.argv[1]
    scale = int(sys.argv[2])
    x0, y0, x1, y1 = (int(v) for v in sys.argv[3:7])
    files = sys.argv[7:]
    cw, chh = (x1 - x0) * scale, (y1 - y0) * scale
    blocks = []
    for f in files:
        w, h, px = read_bmp(f)
        block = [[(0, 0, 0)] * cw for _ in range(chh)]
        for yy in range(y1 - y0):
            ys = 192 + y0 + yy
            for xx in range(x1 - x0):
                c = px[ys][x0 + xx]
                for dy in range(scale):
                    for dx in range(scale):
                        block[yy * scale + dy][xx * scale + dx] = c
        blocks.append(block)
    sep = [[(255, 0, 255)] * cw for _ in range(2)]
    # 竖直拼接
    total = []
    for i, b in enumerate(blocks):
        total.extend(b)
        if i != len(blocks) - 1:
            total.extend(sep)
    write_bmp24(out, cw, len(total), total)
    print("已写出", out, cw, "x", len(total))


main()
