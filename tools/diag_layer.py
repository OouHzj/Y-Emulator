#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 25 轮排查：对若干差异像素，逐层打印 render24.py 的取色与 C++ --shot 的实际取色。"""
import struct, sys
sys.path.insert(0, 'tools')
from render24 import render_text, pal16, load

shot, vramp, palp, iop = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
vram, pal, io = load(vramp), load(palp), load(iop)
d = open(shot, 'rb').read()
off = struct.unpack_from('<I', d, 10)[0]
W = struct.unpack_from('<i', d, 18)[0]
rowsz = (W*3+3)//4*4
dispcnt = struct.unpack_from('<H', io, 0)[0]
cx = [struct.unpack_from('<H', io, 8+i*2)[0] for i in range(4)]
ho = [struct.unpack_from('<H', io, 0x10+i*4)[0] for i in range(4)]
vo = [struct.unpack_from('<H', io, 0x12+i*4)[0] for i in range(4)]
layers = {}
for b in range(4):
    if not ((dispcnt >> (8+b)) & 1):
        continue
    px, pr = render_text(vram, pal, cx[b], 256, 192, ho[b], vo[b])
    layers[b] = (pr, px)
for (x, y) in [(6,0), (11,0), (100,50), (250,190), (200,150), (128,96)]:
    base = off + (192+y)*rowsz
    cpp = (d[base+x*3+2], d[base+x*3+1], d[base+x*3])
    print('像素(%3d,%3d)  C++ --shot = %s' % (x, y, cpp))
    for b in sorted(layers, key=lambda k: layers[k][0]):
        pr, px = layers[b]
        print('    BG%d prio=%d -> %s' % (b, pr, px[y][x]))
