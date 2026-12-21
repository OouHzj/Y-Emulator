# -*- coding: utf-8 -*-
"""R1149: 生成一个真实的 MSX1 样例 ROM（`gba/hmds-msx.msx`）。

ROM 里是一段**真正的 Z80 程序**：
  1. 通过 0x99 端口设置 6 个 VDP 寄存器（文本模式 40×24）
  2. 把 512 字节图案数据拷到 VRAM 0x0000
  3. 把 960 字节名字表拷到 VRAM 0x1800
  4. HALT

这样 `--msx-rom-test` 走的是「读文件 → 载入 → Z80 执行 → VDP 渲染」的全链，
而不是 `--msx-sample` 那种在内存里直接铺 VRAM。
"""
import io
import os
import struct

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-msx.msx")

# ---------------------------------------------------------------- 小汇编器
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
        self.fixups.append((len(self.code), name, "abs"))
        self.emit(0, 0)

    def djnz(self, name):
        self.emit(0x10)
        self.fixups.append((len(self.code), name, "rel"))
        self.emit(0)

    def ld_hl(self, v):
        self.emit(0x21, v & 0xFF, (v >> 8) & 0xFF)

    def ld_bc(self, v):
        self.emit(0x01, v & 0xFF, (v >> 8) & 0xFF)

    def resolve(self):
        for at, name, kind in self.fixups:
            tgt = self.labels[name]
            if kind == "abs":
                self.code[at] = tgt & 0xFF
                self.code[at + 1] = (tgt >> 8) & 0xFF
            else:
                rel = tgt - (at + 1)
                assert -128 <= rel <= 127, "相对跳转越界: %d" % rel
                self.code[at] = rel & 0xFF


def build():
    a = Asm()

    # ---- 1. 设 VDP 寄存器 ----
    a.ld_hl(0x0040)          # 寄存器表在 0x0040
    a.emit(0x06, 12)         # LD B,12
    a.label("SETUP")
    a.emit(0x7E)             # LD A,(HL)
    a.emit(0xD3, 0x99)       # OUT (0x99),A
    a.emit(0x23)             # INC HL
    a.djnz("SETUP")

    # ---- 2. 地址 0x0000 ----
    a.emit(0xAF)             # XOR A
    a.emit(0xD3, 0x99)
    a.emit(0x3E, 0x40)       # LD A,0x40
    a.emit(0xD3, 0x99)

    # ---- 3. 拷图案 512 字节 ----
    a.ld_hl(0x0100)
    a.ld_bc(0x0200)
    a.label("COPY1")
    a.emit(0x7E)             # LD A,(HL)
    a.emit(0xD3, 0x98)       # OUT (0x98),A
    a.emit(0x23)             # INC HL
    a.emit(0x0B)             # DEC BC
    a.emit(0x78)             # LD A,B
    a.emit(0xB1)             # OR C
    a.jp_nz("COPY1")

    # ---- 4. 地址 0x1800 ----
    a.emit(0xAF)
    a.emit(0xD3, 0x99)
    a.emit(0x3E, 0x58)       # LD A,0x58
    a.emit(0xD3, 0x99)

    # ---- 5. 拷名字表 960 字节 ----
    a.ld_hl(0x0400)
    a.ld_bc(0x03C0)
    a.label("COPY2")
    a.emit(0x7E)
    a.emit(0xD3, 0x98)
    a.emit(0x23)
    a.emit(0x0B)
    a.emit(0x78)
    a.emit(0xB1)
    a.jp_nz("COPY2")

    a.emit(0x76)             # HALT
    a.resolve()
    return bytes(a.code)


# ---------------------------------------------------------------- 数据
def font5x7():
    """5×7 字库，和 src/core/textfont.h 同源。"""
    path = os.path.join(REPO, "src", "core", "textfont.h")
    txt = io.open(path, encoding="utf-8").read()
    rows = []
    for line in txt.split("\n"):
        line = line.strip()
        if line.startswith("{") and "}" in line and "0x" in line:
            body = line[1:line.index("}")]
            vals = [int(x.strip(), 16) for x in body.split(",") if x.strip()]
            if len(vals) == 5:
                rows.append(vals)
    assert len(rows) >= 59, len(rows)
    return rows


def pattern_table():
    """64 个字符 × 8 字节 = 512 字节。"""
    font = font5x7()
    out = bytearray()
    for ch in range(64):
        g = font[ch] if ch < len(font) else [0, 0, 0, 0, 0]
        for y in range(8):
            bits = 0
            for x in range(5):
                if (g[x] >> y) & 1:
                    bits |= 1 << (7 - (x + 1))
            out.append(bits)
    assert len(out) == 512
    return bytes(out)


def name_table():
    """40×24 = 960 字节，中间三行写字。"""
    nt = bytearray([0] * 960)
    lines = [u"MSX1 ROM OK", u"Z80 + VDP", u"R1149 SAMPLE"]
    for r, text in enumerate(lines):
        row = 8 + r
        for c, ch in enumerate(text):
            if c >= 40:
                break
            code = ord(ch) - 32
            if 0 <= code < 64:
                nt[row * 40 + c] = code
    return bytes(nt)


def main():
    code = build()
    pat = pattern_table()
    nt = name_table()

    img = bytearray(b"\xFF" * 0x800)
    img[0:len(code)] = code
    # 寄存器表（12 字节）在 0x0040
    regs = bytes([0x04, 0x80, 0x40, 0x81, 0x06, 0x82,
                  0x20, 0x83, 0x00, 0x84, 0xF4, 0x87])
    img[0x0040:0x0040 + len(regs)] = regs
    img[0x0100:0x0100 + 512] = pat
    img[0x0400:0x0400 + 960] = nt

    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes, code=%d)" % (OUT, len(img), len(code)))


if __name__ == "__main__":
    main()
