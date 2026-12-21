#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 40 轮：把 --shot 的 256x384 BMP 按上下屏拆开并放大 N 倍输出 PNG（便于肉眼比对）。

行序约定（与 tools/shot2png.py 一致，★ 第 40 轮已修正）：
  BMP 高度为正 ⇒ 数据行 0 = 图像最后一行。图像行 r ↔ 数据行 383-r。
  上屏 = 图像行 0..191；下屏 = 图像行 192..383。

用法: python tools/r40_scale.py in.bmp [倍数=3] [out_top.png] [out_bot.png]
"""
import struct, sys, zlib


def read_bmp24(path):
    d = open(path, 'rb').read()
    assert d[:2] == b'BM', '不是 BMP'
    off = struct.unpack_from('<I', d, 10)[0]
    w = struct.unpack_from('<i', d, 18)[0]
    h = struct.unpack_from('<i', d, 22)[0]
    bpp = struct.unpack_from('<H', d, 28)[0]
    assert bpp == 24, '仅支持 24 位 BMP'
    h = abs(h)
    stride = ((w * 3 + 3) // 4) * 4
    return d, off, w, h, stride


def chunk(tag, data):
    return (struct.pack('>I', len(data)) + tag + data +
            struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))


def write_png(path, W, H, rows):
    raw = b''.join(b'\x00' + r for r in rows)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' +
                           chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def screen_rows(d, off, w, h, stride, img_row0, k):
    out = []
    for r in range(img_row0, img_row0 + 192):
        base = off + (h - 1 - r) * stride
        src = bytes(v for x in range(w) for v in (d[base + x * 3 + 2], d[base + x * 3 + 1], d[base + x * 3]))
        hline = b''.join(src[i * 3:i * 3 + 3] * k for i in range(w))
        for _ in range(k):
            out.append(hline)
    return out


def main():
    bmp = sys.argv[1]
    k = int(sys.argv[2]) if len(sys.argv) > 2 else 3
    top_out = sys.argv[3] if len(sys.argv) > 3 else None
    bot_out = sys.argv[4] if len(sys.argv) > 4 else None
    d, off, w, h, stride = read_bmp24(bmp)
    W = w * k
    if top_out:
        write_png(top_out, W, 192 * k, screen_rows(d, off, w, h, stride, 0, k))
        print('上屏 → %s (%dx%d)' % (top_out, W, 192 * k))
    if bot_out:
        write_png(bot_out, W, 192 * k, screen_rows(d, off, w, h, stride, 192, k))
        print('下屏 → %s (%dx%d)' % (bot_out, W, 192 * k))


if __name__ == '__main__':
    main()
