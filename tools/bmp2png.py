#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把 24 位 BMP 转成 PNG（纯标准库，供无法直接预览 BMP 的场合使用）。
用法: python tools/bmp2png.py in.bmp out.png
"""
import struct, sys, zlib


def read_bmp(path):
    d = open(path, 'rb').read()
    assert d[:2] == b'BM', '不是 BMP'
    off = struct.unpack_from('<I', d, 10)[0]
    w = struct.unpack_from('<i', d, 18)[0]
    h = struct.unpack_from('<i', d, 22)[0]
    bpp = struct.unpack_from('<H', d, 28)[0]
    assert bpp in (24, 32), '仅支持 24/32 位 BMP'
    bypp = bpp // 8
    flip = h > 0
    h = abs(h)
    stride = ((w * bpp + 31) // 32) * 4
    rows = []
    for y in range(h):
        src = h - 1 - y if flip else y
        base = off + src * stride
        row = bytearray()
        for x in range(w):
            b, g, r = d[base + x * bypp], d[base + x * bypp + 1], d[base + x * bypp + 2]
            row += bytes((r, g, b))
        rows.append(bytes(row))
    return w, h, rows


def write_png(path, w, h, rows):
    raw = b''.join(b'\x00' + r for r in rows)

    def chunk(tag, data):
        return (struct.pack('>I', len(data)) + tag + data +
                struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))

    png = (b'\x89PNG\r\n\x1a\n' +
           chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
           chunk(b'IDAT', zlib.compress(raw, 9)) +
           chunk(b'IEND', b''))
    open(path, 'wb').write(png)


if __name__ == '__main__':
    w, h, rows = read_bmp(sys.argv[1])
    write_png(sys.argv[2], w, h, rows)
    print('已写出 %s (%dx%d)' % (sys.argv[2], w, h))
