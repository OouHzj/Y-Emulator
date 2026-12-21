# -*- coding: utf-8 -*-
"""R1168: 第二个样例 ROM —— SCREEN 2 图形。

第一个样例（hmds-msx.msx）只跑文本模式。这个跑：
  设 5 个 VDP 寄存器（SCREEN 2）→ 拷 512 字节图案 → 拷 96 字节颜色 → 拷 768 字节名字表 → HALT
证明**图形路径也能由真实 Z80 程序驱动**，而不是只在 C++ 里调 RenderFrame。
"""
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-msx-gfx.msx")


class Asm(object):
    def __init__(self):
        self.code = bytearray()
        self.labels = {}
        self.fixups = []

    def emit(self, *bs):
        for b in bs:
            self.code.append(b & 0xFF)

    def label(self, name):
        self.labels[name] = len(self.code)

    def jp_nz(self, name):
        self.emit(0xC2)
        self.fixups.append((len(self.code), name, u"abs"))
        self.emit(0, 0)

    def djnz(self, name):
        self.emit(0x10)
        self.fixups.append((len(self.code), name, u"rel"))
        self.emit(0)

    def ld_hl(self, v):
        self.emit(0x21, v & 0xFF, (v >> 8) & 0xFF)

    def ld_bc(self, v):
        self.emit(0x01, v & 0xFF, (v >> 8) & 0xFF)

    def resolve(self):
        for at, name, kind in self.fixups:
            tgt = self.labels[name]
            if kind == u"abs":
                self.code[at] = tgt & 0xFF
                self.code[at + 1] = (tgt >> 8) & 0xFF
            else:
                rel = tgt - (at + 1)
                assert -128 <= rel <= 127, "DJNZ 越界: %d" % rel
                self.code[at] = rel & 0xFF


def copy_block(a, src, n, label):
    a.ld_hl(src)
    a.ld_bc(n)
    a.label(label)
    a.emit(0x7E)          # LD A,(HL)
    a.emit(0xD3, 0x98)    # OUT (0x98),A
    a.emit(0x23)          # INC HL
    a.emit(0x0B)          # DEC BC
    a.emit(0x78)          # LD A,B
    a.emit(0xB1)          # OR C
    a.jp_nz(label)


def set_addr(a, hi):
    a.emit(0xAF)              # XOR A
    a.emit(0xD3, 0x99)
    a.emit(0x3E, hi)          # LD A,hi
    a.emit(0xD3, 0x99)


def build():
    a = Asm()
    # 设 5 个寄存器（10 字节在 0x0040）
    a.ld_hl(0x0080)
    a.emit(0x06, 10)
    a.label("SETUP")
    a.emit(0x7E)
    a.emit(0xD3, 0x99)
    a.emit(0x23)
    a.djnz("SETUP")

    set_addr(a, 0x40)
    copy_block(a, 0x0100, 0x0200, "COPY1")     # 图案 512 字节 → 0x0000
    set_addr(a, 0x48)                          # 0x0800 | 0x40
    copy_block(a, 0x0300, 0x0060, "COPY2")     # 颜色 96 字节 → 0x0800
    set_addr(a, 0x58)                          # 0x1800 | 0x40
    copy_block(a, 0x0400, 0x0300, "COPY3")     # 名字表 768 字节 → 0x1800

    a.emit(0x76)                               # HALT
    a.resolve()
    return bytes(a.code)


def main():
    code = build()
    assert len(code) < 0x80, "代码越过 0x80，会压到寄存器表: %d" % len(code)

    pat = bytearray()
    for i in range(64):
        base = (i * 37) & 0xFF
        for y in range(8):
            pat.append((base + y * 17) & 0xFF)

    col = bytearray()
    for bank in range(3):
        for row in range(32):
            fg = (row + bank * 5) & 0x0F
            bg = (row * 3 + 1) & 0x0F
            col.append(((fg << 4) | bg) & 0xFF)

    nt = bytearray()
    for tr in range(24):
        for tc in range(32):
            nt.append((tr * 32 + tc) & 0xFF)

    img = bytearray(b"\xFF" * 0x800)
    img[0:len(code)] = code
    regs = bytes([0x02, 0x80, 0x48, 0x81, 0x06, 0x82, 0x20, 0x83, 0x00, 0x84])
    img[0x0080:0x0080 + len(regs)] = regs
    img[0x0100:0x0100 + 512] = bytes(pat)
    img[0x0300:0x0300 + 96] = bytes(col)
    img[0x0400:0x0400 + 768] = bytes(nt)

    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes, code=%d)" % (OUT, len(img), len(code)))


if __name__ == "__main__":
    main()
