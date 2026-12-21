# -*- coding: utf-8 -*-
"""在二进制镜像中查找 BL/B 目标（用于定位调用点）
用法: python findcall.py <文件> <基址hex> <目标地址hex> [目标2hex ...]
"""
import struct, sys

path = sys.argv[1]
base = int(sys.argv[2], 16)
targets = set(int(x, 16) for x in sys.argv[3:])

data = open(path, "rb").read()
for off in range(0, len(data) - 4, 4):
    w = struct.unpack_from("<I", data, off)[0]
    if (w & 0x0E000000) == 0x0A000000:          # B / BL
        a = base + off
        o = w & 0xFFFFFF
        if o & 0x800000:
            o -= 0x1000000
        t = a + 8 + o * 4
        if t in targets:
            kind = "BL" if (w >> 24) & 1 else "B "
            print("%08X: %08X -> %08X  %s" % (a, w, t, kind))