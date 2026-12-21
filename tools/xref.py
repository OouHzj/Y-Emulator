#!/usr/bin/env python3
# 交叉引用工具：在裸二进制镜像里查找某个地址的引用者
# 用法: python tools/xref.py <bin> <基址hex> <目标hex...>
# 输出: [字面量]=常量池引用(多为 LDR pc-rel)、[BL]/[B]/[BLX]=直接跳转指令
import sys
import struct


def find_bl(d, base, targets):
    n = len(d) // 4
    exact = {}
    for k in range(n):
        w = struct.unpack_from('<I', d, k * 4)[0]
        pc = base + k * 4
        # B / BL：bits27-25 = 101
        if (w & 0x0E000000) == 0x0A000000:
            off = w & 0x00FFFFFF
            if off & 0x00800000:
                off -= 0x01000000
            tgt = pc + 8 + off * 4
            if tgt in targets:
                kind = 'BL' if (w & 0x01000000) else 'B'
                exact.setdefault(tgt, []).append((pc, kind))
        # BLX imm：bits31-28=1111 且 bits27-25=101
        elif (w & 0xFE000000) == 0xFA000000:
            off = w & 0x00FFFFFF
            if off & 0x00800000:
                off -= 0x01000000
            tgt = (pc + 8 + off * 4) & ~3
            if tgt in targets:
                exact.setdefault(tgt, []).append((pc, 'BLX'))
    return exact


def main():
    path = sys.argv[1]
    base = int(sys.argv[2], 16)
    targets = [int(x, 16) for x in sys.argv[3:]]
    d = open(path, 'rb').read()
    exact = find_bl(d, base, set(targets))
    for t in targets:
        print('== 目标 0x%08X ==' % t)
        # 字面量引用
        pat = struct.pack('<I', t)
        i = 0
        while True:
            i = d.find(pat, i)
            if i < 0:
                break
            print('  [字面量] 0x%08X' % (base + i))
            i += 1
        for pc, kind in exact.get(t, []):
            print('  [%s]    0x%08X' % (kind, pc))


main()
