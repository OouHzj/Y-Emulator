#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""把引擎B OBJ 的某个精灵（按 OAM 条目号）用调色板解码成 ASCII/PNG。
用法: python tools/r39_objdecode.py r39/objB.bin r39/objpalB.bin r39/oam_1100.bin <条目号> [out.png]
OBJ 1D 映射（DISPCNT bit4=1）：addr = tnum*32 + (sy>>3)*tpr*32 + (sx>>3)*32, tpr = w/8
"""
import struct, sys

SW = [[8,16,32,64],[16,32,32,64],[8,8,16,32]]
SH = [[8,16,32,64],[8,8,16,32],[16,32,32,64]]

def read_pal(path):
    d = open(path, 'rb').read()
    return [struct.unpack_from('<H', d, i*2)[0] for i in range(len(d)//2)]

def rgb565(c):
    r = (c >> 11) & 31; g = (c >> 5) & 63; b = c & 31
    return (r*255//31, g*255//63, b*255//31)

def main():
    objp, palp, oamp, idxs = sys.argv[1], sys.argv[2], sys.argv[3], int(sys.argv[4])
    out = sys.argv[5] if len(sys.argv) > 5 else None
    oambase = int(sys.argv[6], 16) if len(sys.argv) > 6 else 0x400
    obj = open(objp, 'rb').read()
    pal = read_pal(palp)
    d = open(oamp, 'rb').read()
    b = oambase + idxs*8
    a0, a1, a2 = struct.unpack_from('<HHH', d, b)
    mode = (a0 >> 8) & 3; shape = (a0 >> 14) & 3; sz = (a1 >> 14) & 3
    if shape == 3:
        print("shape=3 非法"); return
    w, h = SW[shape][sz], SH[shape][sz]
    oy = a0 & 0xFF; ox = a1 & 0x1FF
    if oy >= 128: oy -= 256
    if ox >= 256: ox -= 512
    tnum = a2 & 0x3FF; palno = (a2 >> 12) & 0xF
    c256 = (a0 >> 13) & 1; mos = (a0 >> 12) & 1
    hf = (a1 >> 12) & 1; vf = (a1 >> 13) & 1
    print("条目#%d mode=%d %dx%d pos=(%d,%d) tile=%d pal=%d 256c=%d mos=%d hf=%d vf=%d" %
          (idxs, mode, w, h, ox, oy, tnum, palno, c256, mos, hf, vf))
    tsz = 64 if c256 else 32; tpr = w >> 3
    rows = []
    for py in range(h):
        sy = (h-1-py) if vf else py
        line = []
        for px in range(w):
            sx = (w-1-px) if hf else px
            fxx, fyy = sx & 7, sy & 7
            ta = (tnum + (sy >> 3)*tpr + (sx >> 3)) * tsz
            if c256:
                ix = obj[ta + fyy*8 + fxx]
            else:
                by = obj[ta + fyy*4 + (fxx >> 1)]
                ix = (by >> 4) if (fxx & 1) else (by & 0xF)
                if ix: ix += palno*16
            line.append((ix, ta))
        rows.append(line)
    # ASCII：用不同字符代表不同调色板索引（0=透明）
    chars = " .:-=+*#%@ABCDEFGHIJKLMNOPQRSTUVWXYZ"
    for py, line in enumerate(rows):
        s = ""
        for (ix, ta) in line:
            s += "." if ix == 0 else chars[min(ix, len(chars)-1)]
        print(s)
    # 打印用到的非零索引
    used = sorted(set(ix for line in rows for (ix, ta) in line if ix))
    print("用到索引:", used)
    for ix in used[:24]:
        print("  idx=%d -> 0x%04X RGB=%s" % (ix, pal[ix], rgb565(pal[ix])))

if __name__ == '__main__':
    main()
