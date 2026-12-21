# -*- coding: utf-8 -*-
"""暴力搜索：在给定 VRAM/PAL 里找出能渲染出最多非透明像素的 (屏基, 字库基, 色深) 组合"""
import struct, sys
v = open(sys.argv[1],'rb').read()
p = open(sys.argv[2],'rb').read()

def score(sb, cb, bpp4):
    tsz = 32 if bpp4 else 64
    cnt = 0; maxidx = len(v)//tsz
    for ty in range(32):
        for tx in range(32):
            o = sb + (ty*32+tx)*2
            if o+2 > len(v): return cnt
            e = struct.unpack_from('<H', v, o)[0]
            idx = e & 0x3FF
            if idx >= maxidx: continue
            toff = cb + idx*tsz
            if toff+tsz > len(v): continue
            for y in range(8):
                for x in range(8):
                    if bpp4:
                        b = v[toff+y*4+x//2]; c = (b >> (4 if x&1 else 0)) & 0xF
                    else:
                        c = v[toff+y*8+x]
                    if c: cnt += 1
    return cnt

res = []
for sb in range(0, 0x20000-0x800, 0x400):
    for cb in range(0, 0x20000-0x4000, 0x4000):
        for b4 in (True, False):
            res.append((score(sb, cb, b4), sb, cb, b4))
res.sort(reverse=True)
print('Top 12 候选（非透明像素数 / 屏基 / 字库基 / 4bpp）:')
for s, sb, cb, b4 in res[:12]:
    print('  %6d  屏基=0x%05X 字库=0x%05X %s' % (s, sb, cb, '4bpp' if b4 else '8bpp'))
