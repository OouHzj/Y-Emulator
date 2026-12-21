#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把多张 256x384 截图横向拼接成一张对比图（纯标准库）。
用法: python tools/r38_montage.py out.png a.bmp b.bmp ...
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

imgs = [read_bmp(p) for p in sys.argv[2:]]
W = sum(i[0] for i in imgs) + 4 * (len(imgs) - 1)
H = max(i[1] for i in imgs)
SEP = (255, 0, 0)
out = [[SEP] * W for _ in range(H)]
xo = 0
for w, h, rows in imgs:
    for y in range(h):
        for x in range(w):
            out[y][xo + x] = rows[y][x]
    xo += w + 4
write_png(sys.argv[1], W, H, out)
print("已写出 %s (%dx%d)" % (sys.argv[1], W, H))
