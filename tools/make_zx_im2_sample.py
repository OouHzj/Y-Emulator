# -*- coding: utf-8 -*-
"""R1195g: 重写生成器 —— 全部放 ROM 区，向量与处理程序不重叠。

I = 0x10 → 向量地址 = (0x10 << 8) | 0xFF = 0x10FF
向量表占 0x10FF-0x1100（两字节）
处理程序从 0x1200 开始（不与 0x1100 重叠）
主程序从 0x1300 开始
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-zx-im2.rom")

IVEC = 0x10FF
HANDLER = 0x1200
MAIN = 0x1300


def main():
    img = bytearray(b"\xFF" * 0x4000)   # 16KB ROM

    img[0x0000] = 0xC3                  # JP MAIN
    img[0x0001] = MAIN & 0xFF
    img[0x0002] = (MAIN >> 8) & 0xFF

    # 向量表（两字节，0x10FF 与 0x1100）
    img[IVEC] = HANDLER & 0xFF
    img[IVEC + 1] = (HANDLER >> 8) & 0xFF

    handler = [
        0x21, 0x00, 0xC0,        # LD HL,0xC000
        0x34,                    # INC (HL)
        0x7E,                    # LD A,(HL)
        0xE6, 0x07,              # AND 0x07
        0xD3, 0xFE,              # OUT (0xFE),A
        0xFB,                    # EI
        0xED, 0x4D,              # RETI
    ]
    img[HANDLER:HANDLER + len(handler)] = bytes(handler)

    main_code = [
        0x31, 0xFF, 0xFF,        # LD SP,0xFFFF
        0x3E, 0x10,              # LD A,0x10
        0xED, 0x47,              # LD I,A
        0xED, 0x5E,              # IM 2
        0xFB,                    # EI
        0x76,                    # HALT
        0x18, 0xFD,              # JR -3
    ]
    img[MAIN:MAIN + len(main_code)] = bytes(main_code)

    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes)" % (OUT, len(img)))
    print("vec[0x%04X] = %02X %02X -> 0x%04X" % (IVEC, img[IVEC], img[IVEC+1],
                                                 img[IVEC] | (img[IVEC+1] << 8)))
    print("handler[0x%04X] = %s" % (HANDLER, img[HANDLER:HANDLER+7].hex()))
    print("main[0x%04X]    = %s" % (MAIN, img[MAIN:MAIN+8].hex()))


if __name__ == "__main__":
    main()
