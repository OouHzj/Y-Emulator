#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""dbg_color.py —— R102 颜色诊断：对比新旧 NDS 截图的通道分布与采样点。
用法：python tools/dbg_color.py shots/r97_nds_f080.bmp shots/dbg_r102_f080.bmp
BMP 为 32bpp 顶行在下（SaveBmp32），宽 256 高 384（两屏上下叠：上=屏0，下=屏1）。
"""
import sys, struct

def load_bmp(path):
    with open(path, 'rb') as f:
        d = f.read()
    off = struct.unpack('<I', d[10:14])[0]
    w = struct.unpack('<i', d[18:22])[0]
    h = struct.unpack('<i', d[22:26])[0]
    bpp = struct.unpack('<H', d[28:30])[0]
    assert bpp == 32, bpp
    top_down = h < 0
    h = abs(h)
    px = [[None] * w for _ in range(h)]
    rowsize = w * 4
    for y in range(h):
        src_y = y if top_down else h - 1 - y
        row = d[off + src_y * rowsize: off + (src_y + 1) * rowsize]
        for x in range(w):
            b, g, r, a = row[x * 4], row[x * 4 + 1], row[x * 4 + 2], row[x * 4 + 3]
            px[y][x] = (r, g, b)
    return w, h, px

def stats(name, px, w, h, y0, y1):
    rs = gs = bs = n = 0
    redmax = 0
    from collections import Counter
    cc = Counter()
    for y in range(y0, y1):
        for x in range(w):
            r, g, b = px[y][x]
            rs += r; gs += g; bs += b; n += 1
            cc[(r >> 4, g >> 4, b >> 4)] += 1
    print(f"  [{name}] 均值 R={rs/n:.1f} G={gs/n:.1f} B={bs/n:.1f}  R占比={(rs/max(rs+gs+bs,1))*100:.1f}%")
    top = cc.most_common(8)
    print("    主色(16级): " + "  ".join(f"({r},{g},{b})x{c}" for (r, g, b), c in top))

def sample(px, label, x, y):
    print(f"    {label}({x},{y}) = RGB{px[y][x]}")

for path in sys.argv[1:]:
    w, h, px = load_bmp(path)
    print(f"== {path}  {w}x{h}")
    stats("上屏", px, w, h, 0, 192)
    stats("下屏", px, w, h, 192, 384)
    # 采样点：文字（白色应=~255）、气泡底、画面中部
    for (label, x, y) in [("下屏-气泡内", 128, 192 + 60), ("下屏-中部背景", 60, 192 + 120),
                          ("下屏-左上背景", 30, 192 + 20), ("下屏-底部", 128, 192 + 180),
                          ("上屏-中心", 128, 96)]:
        sample(px, label, x, y)
