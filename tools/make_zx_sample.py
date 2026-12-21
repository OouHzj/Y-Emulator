# -*- coding: utf-8 -*-
"""R1183: ZX 样例 ROM —— 真实 Z80 程序驱动 ULA（边框 + 位图 + 属性）。

程序（全部用 Z80 指令，无主机侧干预）：
  1. `OUT (0xFE),A` 设边框为红（2）
  2. 把 0x4000–0x57FF 填 0xAA（位图）
  3. 把 0x5800–0x5AFF 填 0x0F（属性：墨白 / 纸蓝）
  4. `HALT`

**为什么必须自己写而不是 C++ 直接填 ram**：四口径的「有样例」要的是
「真实程序能驱动硬件」，C++ 填数组证明不了 ULA 与 Z80 是连着的。
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-zx.rom")


class Asm(object):
    def __init__(self):
        self.code = bytearray()
        self.labels = {}
        self.fixups = []

    def emit(self, *bs):
        for b in bs:
            self.code.append(b & 0xFF)

    def label(self, n):
        self.labels[n] = len(self.code)

    def jp_nz(self, n):
        self.emit(0xC2)
        self.fixups.append((len(self.code), n))
        self.emit(0, 0)

    def resolve(self):
        for at, n in self.fixups:
            t = self.labels[n]
            self.code[at] = t & 0xFF
            self.code[at + 1] = (t >> 8) & 0xFF


def build():
    a = Asm()
    # 边框 = 2（红）
    a.emit(0x3E, 0x02)
    a.emit(0xD3, 0xFE)

    # 位图 0x4000 起 0x1800 字节填 0xAA
    a.emit(0x21, 0x00, 0x40)      # LD HL,0x4000
    a.emit(0x01, 0x00, 0x18)      # LD BC,0x1800
    a.label("FILL1")
    a.emit(0x36, 0xAA)            # LD (HL),0xAA
    a.emit(0x23)                  # INC HL
    a.emit(0x0B)                  # DEC BC
    a.emit(0x78)                  # LD A,B
    a.emit(0xB1)                  # OR C
    a.jp_nz("FILL1")

    # 属性 0x5800 起 0x0300 字节填 0x0F
    a.emit(0x21, 0x00, 0x58)      # LD HL,0x5800
    a.emit(0x01, 0x00, 0x03)      # LD BC,0x0300
    a.label("FILL2")
    a.emit(0x36, 0x0F)            # LD (HL),0x0F
    a.emit(0x23)
    a.emit(0x0B)
    a.emit(0x78)
    a.emit(0xB1)
    a.jp_nz("FILL2")

    a.emit(0x76)                  # HALT
    a.resolve()
    return bytes(a.code)


def main():
    code = build()
    img = bytearray(b"\xFF" * 0x200)
    img[0:len(code)] = code
    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes, code=%d)" % (OUT, len(img), len(code)))


if __name__ == "__main__":
    main()
