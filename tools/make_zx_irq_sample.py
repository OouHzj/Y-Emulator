# -*- coding: utf-8 -*-
"""R1186b: 中断样例 ROM —— EI + HALT 等 50Hz 中断，处理程序改边框。

布局：
  0x0000  JP 0x0100          ; 跳过 RST 向量区
  0x0038  RST 38h 处理程序：INC (0xC000) ; 边框 = 计数器低 3 位 ; EI ; RETI
  0x0100  主程序：LD SP,0xFFFF ; IM 1 ; EI ; 循环 HALT

证明：如果中断没接，`0xC000` 永远是 0，边框永远是 0。
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-zx-irq.rom")


def main():
    img = bytearray(b"\xFF" * 0x200)

    # 0x0000: JP 0x0100
    img[0x0000] = 0xC3
    img[0x0001] = 0x00
    img[0x0002] = 0x01

    # 0x0038: RST 38h 处理程序
    #   LD HL,0xC000 ; INC (HL) ; LD A,(HL) ; AND 0x07 ; OUT (0xFE),A ; EI ; RETI
    handler = [
        0x21, 0x00, 0xC0,        # LD HL,0xC000
        0x34,                    # INC (HL)
        0x7E,                    # LD A,(HL)
        0xE6, 0x07,              # AND 0x07
        0xD3, 0xFE,              # OUT (0xFE),A
        0xFB,                    # EI
        0xED, 0x4D,              # RETI
    ]
    img[0x0038:0x0038 + len(handler)] = bytes(handler)

    # 0x0100: 主程序
    main_code = [
        0x31, 0xFF, 0xFF,        # LD SP,0xFFFF
        0xED, 0x56,              # IM 1
        0xFB,                    # EI
        # 循环：HALT（等中断）
        0x76,                    # HALT
        0x18, 0xFD,              # JR -3（回到 HALT）
    ]
    img[0x0100:0x0100 + len(main_code)] = bytes(main_code)

    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes)" % (OUT, len(img)))


if __name__ == "__main__":
    main()
