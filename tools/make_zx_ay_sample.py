# -*- coding: utf-8 -*-
"""R1207f: 样例 ROM 改用 `OUT (C),A`（`ED 79`）—— 地址来自 BC，值来自 A。

`OUT (n),A` 的**高字节就是 A 本身**，所以「把值写进 0xFFFD」必然写成 0xFF，
无法既选寄存器又带任意值。`OUT (C),A` 把两件事分开：

    LD BC,0xFFFD ; LD A,reg  ; OUT (C),A     ← 选寄存器
    LD BC,0xBFFD ; LD A,val  ; OUT (C),A     ← 写值
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-zx-ay.rom")
MAIN = 0x0100


def main():
    img = bytearray(b"\xFF" * 0x4000)
    img[0x0000] = 0xC3
    img[0x0001] = MAIN & 0xFF
    img[0x0002] = (MAIN >> 8) & 0xFF
    img[0x0038] = 0xFB          # EI
    img[0x0039] = 0xED
    img[0x003A] = 0x4D          # RETI

    def sel(reg):   # LD BC,0xFFFD ; LD A,reg ; OUT (C),A
        return [0x01, 0xFD, 0xFF, 0x3E, reg, 0xED, 0x79]

    def wr(val):    # LD BC,0xBFFD ; LD A,val ; OUT (C),A
        return [0x01, 0xFD, 0xBF, 0x3E, val, 0xED, 0x79]

    code = []
    code += [0x31, 0xFF, 0xFF]      # LD SP,0xFFFF
    code += [0xED, 0x56]            # IM 1
    code += [0xFB]                  # EI
    code += sel(0x00) + wr(0x00)    # R0 = 0x00
    code += sel(0x01) + wr(0x01)    # R1 = 0x01 → 周期 256（太快会采样混叠）
    code += sel(0x07) + wr(0x3E)    # R7: A 音调开、B/C 关、噪声全关
    code += sel(0x08) + wr(0x0F)    # R8: A 音量 15
    code += [0x76]                  # HALT
    code += [0x18, 0xFD]            # JR -3

    img[MAIN:MAIN + len(code)] = bytes(code)
    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes, code %d bytes)" % (OUT, len(img), len(code)))


if __name__ == "__main__":
    main()