# -*- coding: utf-8 -*-
"""R1171: 第三个样例 ROM —— 精灵 + PSG，由真实 Z80 程序驱动。

前两个样例只覆盖视频（文本 / SCREEN 2）。这个覆盖：
  · 8 个精灵（写属性表 0x1B00）
  · PSG 八个寄存器（0xA0/0xA1 端口），让程序真的"调音"
然后 HALT。

**为什么需要**：现有 PSG 考卷全在 C++ 里直接调 PsgStep，
**没有一条证明客机程序能通过端口让它发声**。这个 ROM 补上。
"""
import importlib.util
import io
import os

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "gba", "hmds-msx-full.msx")

# 复用上一轮修好的汇编器
_spec = importlib.util.spec_from_file_location(
    "mk_gfx", os.path.join(REPO, "tools", "make_msx_gfx_sample.py"))
_mk = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_mk)

Asm = _mk.Asm
copy_block = _mk.copy_block
set_addr = _mk.set_addr


def psg_set(a, reg, val):
    a.emit(0x3E, reg)      # LD A,reg
    a.emit(0xD3, 0xA0)     # OUT (0xA0),A
    a.emit(0x3E, val)      # LD A,val
    a.emit(0xD3, 0xA1)     # OUT (0xA1),A


def build():
    a = Asm()
    # --- VDP 寄存器（SCREEN 2）---
    a.ld_hl(0x00F0)
    a.emit(0x06, 10)
    a.label("SETUP")
    a.emit(0x7E)
    a.emit(0xD3, 0x99)
    a.emit(0x23)
    a.djnz("SETUP")

    # --- 图案 512 → 0x0000 ---
    set_addr(a, 0x40)
    copy_block(a, 0x0100, 0x0200, "COPY1")
    # --- 颜色 96 → 0x0800 ---
    set_addr(a, 0x48)
    copy_block(a, 0x0300, 0x0060, "COPY2")
    # --- 名字表 768 → 0x1800 ---
    set_addr(a, 0x58)
    copy_block(a, 0x0400, 0x0300, "COPY3")
    # --- 精灵属性表 32 → 0x1B00 ---
    set_addr(a, 0x5B)                       # 0x1B00 | 0x40
    copy_block(a, 0x0500, 0x0020, "COPY4")

    # --- PSG ---
    psg_set(a, 7, 0x38)     # 三通道音调允许
    psg_set(a, 8, 12)
    psg_set(a, 9, 9)
    psg_set(a, 10, 6)
    psg_set(a, 0, 0xFE)     # A4 ≈ 440Hz
    psg_set(a, 1, 0x00)
    psg_set(a, 2, 0x00)     # ≈437Hz
    psg_set(a, 3, 0x01)
    psg_set(a, 4, 0x7F)     # ≈174Hz
    psg_set(a, 5, 0x02)

    a.emit(0x76)            # HALT
    a.resolve()
    return bytes(a.code)


def main():
    code = build()
    assert len(code) < 0xF0, "代码越过 0xF0，会压到寄存器表: %d" % len(code)

    pat = bytearray()
    for i in range(64):
        base = (i * 53) & 0xFF
        for y in range(8):
            pat.append((base + y * 11) & 0xFF)

    col = bytearray()
    for bank in range(3):
        for row in range(32):
            col.append((((row + bank * 3) & 0x0F) << 4) | ((row * 2 + 1) & 0x0F))

    nt = bytearray()
    for tr in range(24):
        for tc in range(32):
            nt.append((tr * 7 + tc * 3) & 0xFF)

    sat = bytearray()
    for i in range(8):
        sat.append(80)
        sat.append(i * 24)
        sat.append(0)
        sat.append(2 + i)

    img = bytearray(b"\xFF" * 0x800)
    img[0:len(code)] = code
    regs = bytes([0x02, 0x80, 0x48, 0x81, 0x06, 0x82, 0x20, 0x83, 0x00, 0x84])
    img[0x00F0:0x00F0 + len(regs)] = regs
    img[0x0100:0x0100 + 512] = bytes(pat)
    img[0x0300:0x0300 + 96] = bytes(col)
    img[0x0400:0x0400 + 768] = bytes(nt)
    img[0x0500:0x0500 + 32] = bytes(sat)

    io.open(OUT, "wb").write(bytes(img))
    print("wrote %s (%d bytes, code=%d)" % (OUT, len(img), len(code)))


if __name__ == "__main__":
    main()
