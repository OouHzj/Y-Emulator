#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""r41: 分析引擎B OBJ 青绿图块的来源。
用法:
  python tools/r41_analyze.py pal <pal_phys.bin>            # 打印引擎B OBJ 调色板 8/9
  python tools/r41_analyze.py tile <bankD.bin> <tile> [palno] [engA|engB]
  python tools/r41_analyze.py img <shot.bmp>                # 统计下屏非背景色像素的 RGB 分布
"""
import struct, sys

def rgb565(c):
    return ((c >> 11) & 31, (c >> 5) & 63, c & 31)

def rgb565_888(c):
    r, g, b = rgb565(c)
    return (r * 255 // 31, g * 255 // 63, b * 255 // 31)

def load_pal(path):
    d = open(path, 'rb').read()
    return [struct.unpack_from('<H', d, i * 2)[0] for i in range(len(d) // 2)]

def cmd_pal(path):
    pal = load_pal(path)
    for eng, base in (('A', 0x000), ('B', 0x400)):
        print("=== 引擎%s BG(0x%03X) ===" % (eng, base))
        for i in range(8):
            print("  BG%d: %s" % (i, " ".join("%04X" % pal[base + i*16 + j] for j in range(16))))
        print("=== 引擎%s OBJ(0x%03X) ===" % (eng, base + 0x200))
        for i in range(16):
            vals = [pal[base + 0x200 + i*16 + j] for j in range(16)]
            print("  pal%-2d: %s" % (i, " ".join("%04X" % v for v in vals)))
            print("         RGB: %s" % " ".join("%3d,%3d,%3d" % rgb565_888(v) for v in vals))

def cmd_tile(vram_phys, tnum, palno, which):
    d = open(vram_phys, 'rb').read()
    # 引擎B OBJ 基址 = 0x06600000 = 物理 bank D 0x60000；引擎A OBJ = 0x06400000 = bank B 0x20000
    base = 0x60000 if which == 'engB' else 0x20000
    tsz = 32
    print("=== tile %d (pal %d, %s, 物理基址 0x%X) ===" % (tnum, palno, which, base))
    for ty in range(8):
        line = ""
        for tx in range(8):
            ta = base + tnum * tsz + ty * 4 + (tx >> 1)
            by = d[ta] if ta < len(d) else 0
            ix = (by >> 4) if (tx & 1) else (by & 0xF)
            line += "%X" % ix
        print("  " + line)
    print("  原始32字节:", " ".join("%02X" % d[base + tnum*32 + k] for k in range(32)))

def cmd_img(path):
    d = open(path, 'rb').read()
    W, H = struct.unpack_from('<ii', d, 18)
    off = struct.unpack_from('<I', d, 10)[0]
    rowPad = (4 - (W*3) % 4) % 4
    rowSz = W*3 + rowPad
    # BMP 自下而上；输出时 y=0 是图像顶
    from collections import Counter
    cnt = Counter()
    for y in range(H):
        sy = H - 1 - y
        row = d[off + sy*rowSz: off + sy*rowSz + W*3]
        for x in range(W):
            r, g, b = row[x*3], row[x*3+1], row[x*3+2]
            cnt[(r, g, b)] += 1
    print("图像 %dx%d；前 20 个颜色:" % (W, H))
    for (c, n) in cnt.most_common(20):
        print("  RGB%-15s x%d" % (str(c), n))

if __name__ == '__main__':
    c = sys.argv[1]
    if c == 'pal':
        cmd_pal(sys.argv[2])
    elif c == 'tile':
        cmd_tile(sys.argv[2], int(sys.argv[3]), int(sys.argv[4]) if len(sys.argv) > 4 else 8,
                 sys.argv[5] if len(sys.argv) > 5 else 'engB')
    elif c == 'img':
        cmd_img(sys.argv[2])
