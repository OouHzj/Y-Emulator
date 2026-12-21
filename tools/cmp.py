# -*- coding: utf-8 -*-
"""比较 60/300 帧的调色板、VRAM、共享区快照，判断游戏是否推进。
用法: python tools/cmp.py <标签> [标签...]      （文件位于 dumps/probe/）
  <标签>_pal<N>.bin / _vram<N>.bin / _shr<N>.bin(0x027FFC00) / _hi<N>.bin(0x027FFF00)
"""
import sys, os

D = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dumps", "probe")


def rd(p):
    with open(os.path.join(D, p), "rb") as f:
        return f.read()


def nz(b):
    return sum(1 for x in b if x)


def diff(a, b):
    return sum(1 for x, y in zip(a, b) if x != y)


def w(b, off):
    return int.from_bytes(b[off:off + 2], "little")


for L in sys.argv[1:]:
    try:
        pal60, pal300 = rd(L + "_pal60.bin"), rd(L + "_pal300.bin")
        vr60, vr300 = rd(L + "_vram60.bin"), rd(L + "_vram300.bin")
        sh60, sh300 = rd(L + "_shr60.bin"), rd(L + "_shr300.bin")
        hi60, hi300 = rd(L + "_hi60.bin"), rd(L + "_hi300.bin")
    except FileNotFoundError as e:
        print("== %s == 缺文件: %s" % (L, e))
        continue
    print("== %s ==" % L)
    print("  调色板非零 60=%-5d 300=%-5d | 60→300 差异=%d" % (nz(pal60), nz(pal300), diff(pal60, pal300)))
    print("  VRAM  非零 60=%-5d 300=%-5d | 60→300 差异=%d" % (nz(vr60), nz(vr300), diff(vr60, vr300)))
    print("  帧计数[0x027FFC3C] 60=0x%X 300=0x%X" % (w(sh60, 0x3C), w(sh300, 0x3C)))
    print("  共享输入字[0x027FFFA8] 60=0x%04X 300=0x%04X" % (w(hi60, 0xA8), w(hi300, 0xA8)))
    print("  [0x027FFF88]=0x%04X [0x027FFF8C]=0x%04X  (判据: bit8=1)"
          % (w(hi300, 0x88), w(hi300, 0x8C)))
