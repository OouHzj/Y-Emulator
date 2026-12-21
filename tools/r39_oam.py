#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""解码 OAM（--dumpmem 0 0x07000000 0x800）中的引擎 A/B 精灵条目。
用法: python tools/r39_oam.py r39/oam_1100.bin [engA|engB|both]
"""
import struct, sys

def main():
    path = sys.argv[1]
    which = sys.argv[2] if len(sys.argv) > 2 else 'both'
    d = open(path, 'rb').read()
    sw = [[8,16,32,64],[16,32,32,64],[8,8,16,32]]
    sh = [[8,16,32,64],[8,8,16,32],[16,32,32,64]]
    for eng, off in (('A',0),('B',0x400)):
        if which not in ('both', eng):
            continue
        print("=== 引擎 %s（OAM+0x%X）===" % (eng, off))
        n = 0
        for i in range(128):
            b = off + i*8
            a0, a1, a2 = struct.unpack_from('<HHH', d, b)
            mode = (a0 >> 8) & 3
            if mode == 2:
                continue   # 隐藏
            shape = (a0 >> 14) & 3
            if shape == 3:
                continue
            sz = (a1 >> 14) & 3
            w, h = sw[shape][sz], sh[shape][sz]
            oy = a0 & 0xFF
            ox = a1 & 0x1FF
            if oy >= 128: oy -= 256
            if ox >= 256: ox -= 512
            tnum = a2 & 0x3FF
            prio = (a2 >> 10) & 3
            pal = (a2 >> 12) & 0xF
            c256 = (a0 >> 13) & 1
            mos = (a0 >> 12) & 1
            rot = (a1 >> 9) & 0x1F
            hf = (a1 >> 12) & 1
            vf = (a1 >> 13) & 1
            print("  #%3d mode=%d shape=%d sz=%d %dx%d pos=(%d,%d) tile=%d pal=%d prio=%d 256c=%d mos=%d rot=%d hf=%d vf=%d (a0=%04X a1=%04X a2=%04X)"
                  % (i, mode, shape, sz, w, h, ox, oy, tnum, pal, prio, c256, mos, rot, hf, vf, a0, a1, a2))
            n += 1
        print("  可见条目=%d" % n)

if __name__ == '__main__':
    main()
