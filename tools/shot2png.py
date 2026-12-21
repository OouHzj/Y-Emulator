#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把 --shot 出的 256x384 BMP 拆成上下屏两张 PNG。

★ 第 40 轮修正：**原实现输出的图是上下颠倒的**（读 BMP 数据行时没有做 BMP 的
   "自下而上"翻正）。BMP 头部高度为正 ⇒ 数据行 0 = **图像最后一行**。
   因此：图像行 r ↔ 数据行 (H-1-r)；上屏 = 图像行 0..191 = 数据行 383..192（逆序读）；
   下屏 = 图像行 192..383 = 数据行 191..0（逆序读）。
   （第 39 轮及更早产出的 *_top.png/*_bot.png 均为此 bug 的翻转版，不影响任何结论
      —— 因为对照图两侧都同样翻转；本文件已修正。）

用法: python tools/shot2png.py in.bmp [out_top.png] [out_bot.png]
"""
import struct, sys, zlib


def chunk(tag, data):
    return (struct.pack('>I', len(data)) + tag + data +
            struct.pack('>I', zlib.crc32(tag + data) & 0xFFFFFFFF))


def write_png(path, W, H, rows):
    raw = b''.join(b'\x00' + r for r in rows)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' +
                           chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) +
                           chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def screen_rows(d, off, rowsz, W, img_row0):
    """取图像行 [img_row0, img_row0+192)，按自下而上的 BMP 行序翻正后返回。"""
    H = 384
    out = []
    for r in range(img_row0, img_row0 + 192):
        base = off + (H - 1 - r) * rowsz
        out.append(bytes(b for x in range(W) for b in (d[base + x * 3 + 2], d[base + x * 3 + 1], d[base + x * 3])))
    return out


bmp = sys.argv[1]
top_out = sys.argv[2] if len(sys.argv) > 2 else None
bot_out = sys.argv[3] if len(sys.argv) > 3 else None
d = open(bmp, 'rb').read()
off = struct.unpack_from('<I', d, 10)[0]
W = struct.unpack_from('<i', d, 18)[0]
assert W == 256, '仅支持 --shot 的 256 宽度 BMP'
rowsz = (W * 3 + 3) // 4 * 4
if top_out:
    write_png(top_out, W, 192, screen_rows(d, off, rowsz, W, 0))
    print('上屏 →', top_out)
if bot_out:
    write_png(bot_out, W, 192, screen_rows(d, off, rowsz, W, 192))
    print('下屏 →', bot_out)
