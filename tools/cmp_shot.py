#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 25 轮：把模拟器 --shot 出的上屏与 tools/render24.py 的合成结果逐像素比对。

用法: python tools/cmp_shot.py <shot.bmp> <render24_out.png> <pal.bin>
  - BMP 是**自下而上**存储：数据行 0-191 = 下屏，192-383 = 上屏。
  - render24.py 不含 OBJ，所以"OBJ 差异"是预期内的；只应关注 BG-BG 差异。
输出：BG-BG 差异像素数 / OBJ 差异像素数 / 一致率，并可选写差异图。
"""
import struct, sys, zlib


def decode_png(path):
    d = open(path, 'rb').read()
    i = 8; w = h = None; idat = b''
    while i < len(d):
        ln = struct.unpack_from('>I', d, i)[0]
        tag = d[i+4:i+8]; dat = d[i+8:i+8+ln]
        if tag == b'IHDR': w, h = struct.unpack_from('>II', dat, 0)
        elif tag == b'IDAT': idat += dat
        i += 12 + ln
    raw = zlib.decompress(idat); stride = w * 3; prev = bytearray(stride); pos = 0
    out = []
    for _ in range(h):
        f = raw[pos]; pos += 1
        line = bytearray(raw[pos:pos+stride]); pos += stride
        for x in range(stride):
            a = line[x-3] if x >= 3 else 0
            b = prev[x]
            c = prev[x-3] if x >= 3 else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                pp = a + b - c; pa = abs(pp-a); pb = abs(pp-b); pc = abs(pp-c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[x] = (line[x] + pr) & 255
        out.append(bytes(line)); prev = line
    return w, h, out


def png_chunk(tag, data):
    return (struct.pack('>I', len(data)) + tag + data +
            struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))


def write_png(path, w, h, rows):
    raw = b''.join(b'\x00' + r for r in rows)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' +
                           png_chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0)) +
                           png_chunk(b'IDAT', zlib.compress(raw, 9)) +
                           png_chunk(b'IEND', b''))


def main():
    shot, png, palpath = sys.argv[1], sys.argv[2], sys.argv[3]
    d = open(shot, 'rb').read()
    off = struct.unpack_from('<I', d, 10)[0]
    W = struct.unpack_from('<i', d, 18)[0]
    rowsz = (W * 3 + 3) // 4 * 4
    _, _, py = decode_png(png)
    pal = open(palpath, 'rb').read()
    bgset = set()
    for k in range(128):
        v = pal[k*2] | (pal[k*2+1] << 8)
        bgset.add(((v & 31) * 255 // 31, ((v >> 5) & 31) * 255 // 31, ((v >> 10) & 31) * 255 // 31))
    objonly = bgdiff = 0
    rows = []
    for y in range(192):
        base = off + (192 + y) * rowsz
        row = b''
        for x in range(W):
            c = (d[base+x*3+2], d[base+x*3+1], d[base+x*3])
            p = (py[y][x*3], py[y][x*3+1], py[y][x*3+2])
            if abs(c[0]-p[0]) > 8 or abs(c[1]-p[1]) > 8 or abs(c[2]-p[2]) > 8:
                if c in bgset:
                    bgdiff += 1; row += b'\xff\x00\xff'      # 洋红 = BG-BG 差异（应为 0）
                else:
                    objonly += 1; row += b'\x00\xff\xff'     # 青 = OBJ（render24 无 OBJ，预期存在）
            else:
                row += bytes((p[0] // 3, p[1] // 3, p[2] // 3))
        rows.append(row)
    total = 192 * W
    print('BG-BG 差异像素: %d    OBJ 差异像素: %d    一致: %d / %d (%.1f%%)'
          % (bgdiff, objonly, total - bgdiff - objonly, total,
             100.0 * (total - bgdiff - objonly) / total))
    if len(sys.argv) > 4:
        write_png(sys.argv[4], W, 192, rows)
        print('差异图已写出:', sys.argv[4])


if __name__ == '__main__':
    main()
