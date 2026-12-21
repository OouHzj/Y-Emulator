# -*- coding: utf-8 -*-
"""R1202b: 造 .z80 v2 样例（扩展头 + 三个压缩块）。

程序在 0x8000：LD A,7 ; OUT (0xFE),A ; HALT
RAM 布局：0x4000 块全 0（RLE 极度压缩）、0x8000 块含程序、0xC000 块全 0。
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-zx-v2.z80")

ENTRY = 0x8000
STACK = 0xFF00


def rle(data):
    """RLE 编码：连续 >=4 个相同字节用 ED ED cnt val；ED ED 用 ED ED 00 00。"""
    out = bytearray()
    i = 0
    n = len(data)
    while i < n:
        v = data[i]
        j = i
        while j < n and data[j] == v and (j - i) < 255:
            j += 1
        run = j - i
        if run >= 4:
            out += bytes([0xED, 0xED, run, v])
            i = j
        else:
            if v == 0xED:
                out += bytes([0xED, 0xED, 0x00, 0x00])
            else:
                out.append(v)
            i += 1
    return bytes(out)


def main():
    # 三个 16KB 页
    p1 = bytearray(0x4000)          # 0x4000
    p2 = bytearray(0x4000)          # 0x8000
    p3 = bytearray(0x4000)          # 0xC000

    prog = bytes([0x3E, 0x07, 0xD3, 0xFE, 0x76])   # LD A,7 ; OUT (0xFE),A ; HALT
    p2[0:len(prog)] = prog

    c1 = rle(bytes(p1))
    c2 = rle(bytes(p2))
    c3 = rle(bytes(p3))

    hdr = bytearray(30)
    hdr[0] = 0x00                   # A
    hdr[1] = 0x00                   # F
    hdr[2:4] = (0x0000).to_bytes(2, "little")     # BC
    hdr[4:6] = (0x0000).to_bytes(2, "little")     # DE
    hdr[6:8] = (0x0000).to_bytes(2, "little")     # HL
    hdr[8] = 0x00                   # A'
    hdr[9] = 0x00                   # F'
    hdr[10:12] = (0x0000).to_bytes(2, "little")   # BC'
    hdr[12:14] = (0x0000).to_bytes(2, "little")   # DE'
    hdr[14:16] = (0x0000).to_bytes(2, "little")   # HL'
    hdr[16] = 0x00                  # I
    hdr[17] = 0x00                  # R
    hdr[18:20] = (0x0000).to_bytes(2, "little")   # DE''
    hdr[20:22] = (0x0000).to_bytes(2, "little")   # BC''
    hdr[22:24] = (0x0000).to_bytes(2, "little")   # HL''
    hdr[24] = 0x00                  # R bit7
    hdr[25:27] = (0x0000).to_bytes(2, "little")   # PC = 0 → v2/v3 判据
    hdr[27:29] = STACK.to_bytes(2, "little")      # SP
    hdr[29] = 0x01 | 0x02 | (1 << 2)              # IFF1 + IFF2 + IM1

    # 扩展头（23 字节：PC 在 byte32-33）
    ext = bytearray(23)
    ext[0:2] = ENTRY.to_bytes(2, "little")        # byte32-33: PC
    ext[2] = 3                                    # byte34: 硬件模式（3 = 48K/+）
    ext[3] = 0x00                                 # byte35: 端口 7FFD（128K 用）
    ext[4] = 0x00                                 # byte36: 接口 1
    ext[5] = 0x00                                 # byte37: 低 T 状态标志（0 = v2）
    hdr += bytes([len(ext) & 0xFF, (len(ext) >> 8) & 0xFF]) + bytes(ext)

    img = bytearray(hdr)
    for c in (c1, c2, c3):
        img += bytes([len(c) & 0xFF, (len(c) >> 8) & 0xFF]) + c
    img += bytes([0x00, 0x00])                    # 结束标记

    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes)" % (OUT, len(img)))
    print("  块长度: %d / %d / %d（原各 16384）" % (len(c1), len(c2), len(c3)))


if __name__ == "__main__":
    main()
