#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把两张 --shot BMP 的同一屏做左右并排对照（左=before，右=after），输出 PNG。
用法: python tools/r43_sbs.py in1.bmp in2.bmp <top|bot> <scale> out.png
"""
import struct, sys, zlib

def read_bmp24(path):
    d = open(path, 'rb').read()
    assert d[:2] == b'BM', '不是 BMP'
    off = struct.unpack_from('<I', d, 10)[0]
    w = struct.unpack_from('<i', d, 18)[0]
    h = abs(struct.unpack_from('<i', d, 22)[0])
    stride = ((w * 3 + 3) // 4) * 4
    return d, off, w, h, stride

def get_rows(path):
    d, off, w, h, stride = read_bmp24(path)
    # 数据行 0 = 图像最后一行
    rows = []
    for r in range(h):                       # r = 图像行
        base = off + (h - 1 - r) * stride
        row = []
        for x in range(w):
            b, g, rr = d[base + x*3], d[base + x*3 + 1], d[base + x*3 + 2]
            row.append((rr, g, b))
        rows.append(row)
    return rows, w, h

def chunk(tag, data):
    return (struct.pack('>I', len(data)) + tag + data +
            struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))

def write_png(px, w, h, path):
    raw = b''.join(b'\x00' + b''.join(bytes(p) for p in row) for row in px)
    hdr = struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', hdr) +
                           chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))

def main():
    a, b, half, sc, out = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4]), sys.argv[5]
    ra, wa, ha = get_rows(a)
    rb, wb, hb = get_rows(b)
    y0 = 0 if half == 'top' else 192
    H = 192
    GAP = 8
    W = wa + GAP + wb
    px = []
    for r in range(H*sc):
        sy = y0 + r // sc
        row = []
        for x in range(wa):
            row.append(ra[sy][x])
        for _ in range(GAP):
            row.append((255, 0, 255))
        for x in range(wb):
            row.append(rb[sy][x])
        px.append(row)
    write_png(px, W*1, H*sc, out)
    print("wrote", out, W, H*sc)

main()
