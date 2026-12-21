#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""裁剪 256x384 截图的下屏(或指定区域)并整数倍放大输出 PNG(最近邻)。
用法: python tools/r38_crop.py in.bmp out.png y0 y1 x0 x1 scale
"""
import struct, sys, zlib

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

def write_png(path, w, h, rows):
    raw = b''.join(b'\x00' + bytes(v for px in r for v in px) for r in rows)
    def chunk(tag, data):
        return (struct.pack('>I', len(data)) + tag + data +
                struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))
    png = (b'\x89PNG\r\n\x1a\n' +
           chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
           chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
    open(path, 'wb').write(png)

w, h, rows = read_bmp(sys.argv[1])
y0, y1, x0, x1, sc = (int(v) for v in sys.argv[3:8])
cw, ch = x1 - x0, y1 - y0
out = []
for y in range(y0, y1):
    line = []
    for x in range(x0, x1):
        px = rows[y][x]
        line.extend([px] * sc)
    for _ in range(sc):
        out.append(line)
write_png(sys.argv[2], cw*sc, ch*sc, out)
print("已写出 %s (%dx%d)" % (sys.argv[2], cw*sc, ch*sc))
