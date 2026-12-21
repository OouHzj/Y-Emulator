# -*- coding: utf-8 -*-
"""R1201c: 用汇编器算地址，不手算。

手算 fill/attr/red 循环的地址全部差 1 —— 改用 `Asm` 类自动解析标签。
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-zx-mc.rom")

MAIN = 0x0100
IRQ = 0x0038


class Asm:
    def __init__(self, base):
        self.base = base
        self.code = bytearray()
        self.labels = {}
        self.fixups = []

    @property
    def pc(self):
        return self.base + len(self.code)

    def label(self, name):
        self.labels[name] = self.pc

    def db(self, *vals):
        for v in vals:
            self.code.append(v & 0xFF)

    def jp(self, op, label):
        self.db(op)
        self.fixups.append((len(self.code), label, "abs"))
        self.db(0, 0)

    def jp_nz(self, label):
        self.jp(0xC2, label)

    def jp_z(self, label):
        self.jp(0xCA, label)

    def resolve(self):
        for off, label, kind in self.fixups:
            if label not in self.labels:
                raise KeyError("未定义标签: " + label)
            t = self.labels[label]
            self.code[off] = t & 0xFF
            self.code[off + 1] = (t >> 8) & 0xFF


def main():
    img = bytearray(b"\xFF" * 0x4000)

    # 0x0000: JP MAIN
    img[0x0000] = 0xC3
    img[0x0001] = MAIN & 0xFF
    img[0x0002] = (MAIN >> 8) & 0xFF

    # 0x0038: EI ; RETI
    img[IRQ] = 0xFB
    img[IRQ + 1] = 0xED
    img[IRQ + 2] = 0x4D

    a = Asm(MAIN)
    a.db(0x31, 0xFF, 0xFF)            # LD SP,0xFFFF
    a.db(0xED, 0x56)                  # IM 1

    # 填位图：6144 字节 0xFF
    a.db(0x21, 0x00, 0x40)            # LD HL,0x4000
    a.db(0x01, 0x00, 0x18)            # LD BC,0x1800
    a.label("fill")
    a.db(0x36, 0xFF)                  # LD (HL),0xFF
    a.db(0x23)                        # INC HL
    a.db(0x0B)                        # DEC BC
    a.db(0x78, 0xB1)                  # LD A,B ; OR C
    a.jp_nz("fill")

    # 属性全白
    a.db(0x21, 0x00, 0x58)            # LD HL,0x5800
    a.db(0x01, 0x00, 0x03)            # LD BC,0x0300
    a.label("attr")
    a.db(0x36, 0x07)                  # LD (HL),0x07
    a.db(0x23, 0x0B)
    a.db(0x78, 0xB1)
    a.jp_nz("attr")

    a.db(0xFB)                        # EI

    # 等约 150 行（150*224 = 33600 T-state）
    a.db(0x11, 0x00, 0x00)            # LD DE,0x0000  → 65536 轮过多
    a.db(0x11, 0x2C, 0x01)            # LD DE,0x012C  → 300 轮 x 26 = 7800
    a.label("wait")
    a.db(0x1B)                        # DEC DE
    a.db(0x7A, 0xB3)                  # LD A,D ; OR E
    a.jp_nz("wait")

    # 改属性为红
    a.db(0x21, 0x00, 0x58)            # LD HL,0x5800
    a.db(0x01, 0x00, 0x03)            # LD BC,0x0300
    a.label("red")
    a.db(0x36, 0x02)                  # LD (HL),0x02
    a.db(0x23, 0x0B)
    a.db(0x78, 0xB1)
    a.jp_nz("red")
    a.db(0x76)                        # HALT

    a.resolve()
    img[MAIN:MAIN + len(a.code)] = bytes(a.code)

    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes)" % (OUT, len(img)))
    for k, v in sorted(a.labels.items(), key=lambda kv: kv[1]):
        print("  %-6s 0x%04X" % (k, v))
    print("code ends at 0x%04X" % a.pc)


if __name__ == "__main__":
    main()
