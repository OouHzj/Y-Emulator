# -*- coding: utf-8 -*-
"""第16轮取证：解析 ARM9 卡点处的“2D 范围查表”结构
用法: python tools/inspect4.py
读取 dumps/a9live.bin（base 0x02000000）
"""
import struct

img = open(r"dumps\a9live.bin", "rb").read()
BASE = 0x02000000


def rd(a, n):
    return img[a - BASE: a - BASE + n]


tbl = 0x0219EC08
print("== u16 段偏移表 @ 0x%08X ==" % tbl)
secs = [struct.unpack_from("<H", rd(tbl, 64), i * 2)[0] for i in range(16)]
for i, s in enumerate(secs):
    if i + 1 < 16:
        print("  sec[%2d]: ofs=0x%04X -> 0x%04X  (长度 0x%X)" % (i, s, secs[i + 1], secs[i + 1] - s))

print("\n== u16 表全量（0..0x60），找 (0x1F0,0x504) 对 ==")
all16 = [struct.unpack_from("<H", rd(tbl, 0x200), i * 2)[0] for i in range(0x100)]
for i in range(0x100 - 1):
    if all16[i] == 0x1F0:
        print("  idx=%d(0x%X): 0x%04X 0x%04X" % (i, i, all16[i], all16[i + 1]))
print("  u16[0..0x30]: " + " ".join("%04X" % v for v in all16[:0x30]))

# 运行现场：循环扫 +0x1F0 .. +0x504（ring 实测 r0=0x0219EDF8, r12=0x0219F10C）
a = 0
s, e = 0x1F0, 0x504
print("\n== 段条目 (0x%08X+0x%X .. +0x%X)，匹配键 r1=0x75 r2=0x8A ==" % (tbl, s, e))
n = 0
for o in range(s, e, 8):
    b = rd(tbl + o, 8)
    b0, b1, b2, b3 = b[0], b[1], b[2], b[3]
    w = struct.unpack_from("<I", b, 4)[0]
    hit = (b0 <= 0x75 < b2) and (b1 <= 0x8A < b3)
    print("  +0x%03X: b=[%02X %02X %02X %02X] pay=0x%08X  x=[%d,%d) y=[%d,%d) %s"
          % (o, b0, b1, b2, b3, w, b0, b2, b1, b3, "  <== 命中" if hit else ""))
    n += 1
print("  共 %d 条" % n)