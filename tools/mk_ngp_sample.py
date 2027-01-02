#!/usr/bin/env python3
"""
Generate an open-source Neo Geo Pocket Color (.ngc) TLCS-900H homebrew fixture
(samples/ngp-demo.ngc) for deterministic verification of the self-developed NGP core.

Exercises:
  - Authentic 64-byte NGPC cartridge header (+0x1C entry PC, +0x23 Color flag 0x10)
  - Toshiba TLCS-900H 8/16/32-bit loads, ALU, memory indirect loops, DJNZ & JR
  - K2GE 12-bit BGR444 palettes (BG, Scroll Plane 1, Scroll Plane 2, Sprites)
  - 2bpp tile graphics ($A000+), Plane 1 ($9000) & Plane 2 ($9800) tilemaps
  - Chained hardware sprites ($8800 / $8C00) with HChain 16x8 double-wide sprite
  - T6W28 stereo PSG tone output ($00B8/$00A0/$00A1)
  - Live VBlank raster sync ($8009) + Scroll animation + Joypad ($00B0) response
"""
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "samples" / "ngp-demo.ngc"


class Tlcs900Asm:
    def __init__(self, base_addr: int = 0x200040):
        self.base = base_addr
        self.buf = bytearray()
        self.labels = {}
        self.fixups = []

    def pc(self) -> int:
        return self.base + len(self.buf)

    def label(self, name: str):
        self.labels[name] = self.pc()

    def emit(self, *bs):
        for b in bs:
            self.buf.append(b & 0xFF)

    def ld_n8_imm8(self, addr8: int, imm8: int):
        self.emit(0x08, addr8, imm8)

    def ld_n16_imm8(self, addr16: int, imm8: int):
        self.emit(0xF1, addr16 & 0xFF, (addr16 >> 8) & 0xFF, 0x00, imm8)

    def ld_n16_imm16(self, addr16: int, imm16: int):
        self.emit(0xF1, addr16 & 0xFF, (addr16 >> 8) & 0xFF, 0x02, imm16 & 0xFF, (imm16 >> 8) & 0xFF)

    def ld_a_imm8(self, imm8: int):
        self.emit(0x21, imm8)

    def ld_b_imm8(self, imm8: int):
        self.emit(0x22, imm8)

    def ld_bc_imm16(self, imm16: int):
        self.emit(0x31, imm16 & 0xFF, (imm16 >> 8) & 0xFF)

    def ld_xhl_imm32(self, imm32: int):
        self.emit(0x43, imm32 & 0xFF, (imm32 >> 8) & 0xFF, (imm32 >> 16) & 0xFF, (imm32 >> 24) & 0xFF)

    def ld_ind_xhl_imm16(self, imm16: int):
        # 0xB3 = dst (XHL), 0x02 = LD (mem), #16
        self.emit(0xB3, 0x02, imm16 & 0xFF, (imm16 >> 8) & 0xFF)

    def inc2_xhl(self):
        # 0xEB = reg32 XHL, 0x62 = INC #2, XHL
        self.emit(0xEB, 0x62)

    def djnz_bc(self, target_label: str):
        # 0xD9 = reg16 BC, 0x1C = DJNZ r, rel8
        self.emit(0xD9, 0x1C)
        self.fixups.append((len(self.buf), target_label))
        self.emit(0)

    def ld_a_from_n8(self, addr8: int):
        # 0xC0 = src8 (n8), 0x21 = LD A, (mem)
        self.emit(0xC0, addr8, 0x21)

    def ld_a_from_n16(self, addr16: int):
        # 0xC1 = src8 (n16), 0x21 = LD A, (mem)
        self.emit(0xC1, addr16 & 0xFF, (addr16 >> 8) & 0xFF, 0x21)

    def ld_b_from_n8(self, addr8: int):
        # 0xC0 = src8 (n8), 0x22 = LD B, (mem)
        self.emit(0xC0, addr8, 0x22)

    def ld_n16_a(self, addr16: int):
        # 0xF1 = dst (n16), 0x41 = LD (mem), A
        self.emit(0xF1, addr16 & 0xFF, (addr16 >> 8) & 0xFF, 0x41)

    def cp_a_imm8(self, imm8: int):
        # 0xC9 = reg8 A, 0xCF = CP r, #8
        self.emit(0xC9, 0xCF, imm8)

    def add_a_imm8(self, imm8: int):
        self.emit(0xC9, 0xC8, imm8)

    def add_a_b(self):
        # 0xCA = reg8 B, 0x81 = ADD A(1), r(B)
        self.emit(0xCA, 0x81)

    def jr(self, cc: int, target_label: str):
        self.emit(0x60 | (cc & 0xF))
        self.fixups.append((len(self.buf), target_label))
        self.emit(0)

    def finalize(self) -> bytes:
        for pos, name in self.fixups:
            target = self.labels[name]
            next_pc = self.base + pos + 1
            rel = target - next_pc
            assert -128 <= rel <= 127, f"Branch {name} out of range: {rel}"
            self.buf[pos] = rel & 0xFF
        return bytes(self.buf)


def tile_row_2bpp(pixels_8) -> int:
    """Pack 8 pixels (0..3) into a 16-bit NGPC K2GE tile row word (MSB = x=0)."""
    w = 0
    for x, p in enumerate(pixels_8):
        w |= (p & 3) << ((7 - x) * 2)
    return w


def build_rom() -> bytes:
    a = Tlcs900Asm(0x200040)

    # 1. K2GE Palettes (12-bit 0x0BGR: low nibble R, mid nibble G, high nibble B)
    a.ld_n16_imm16(0x83E0, 0x0521)  # BG color 0: deep midnight teal
    a.ld_n16_imm8(0x8118, 0x80)     # Enable BG color 0 override
    # Plane 1 Palette 0 ($8280): cyan / gold / white
    a.ld_n16_imm16(0x8282, 0x0FD2)
    a.ld_n16_imm16(0x8284, 0x02DF)
    a.ld_n16_imm16(0x8286, 0x0FFF)
    # Plane 2 Palette 0 ($8300): ocean blue / coral / pale cyan
    a.ld_n16_imm16(0x8302, 0x0941)
    a.ld_n16_imm16(0x8304, 0x036F)
    a.ld_n16_imm16(0x8306, 0x0EC8)
    # Sprite Palette 0 ($8200): bright yellow / orange / white
    a.ld_n16_imm16(0x8202, 0x01FF)
    a.ld_n16_imm16(0x8204, 0x018F)
    a.ld_n16_imm16(0x8206, 0x0FFF)

    # 2. Write 3 distinct 8x8 2bpp tiles at $A010 (tile 1), $A020 (tile 2), $A030 (tile 3)
    tile1 = [
        [3, 3, 3, 3, 3, 3, 3, 3],
        [3, 1, 1, 1, 1, 1, 1, 3],
        [3, 1, 2, 2, 2, 2, 1, 3],
        [3, 1, 2, 0, 0, 2, 1, 3],
        [3, 1, 2, 0, 0, 2, 1, 3],
        [3, 1, 2, 2, 2, 2, 1, 3],
        [3, 1, 1, 1, 1, 1, 1, 3],
        [3, 3, 3, 3, 3, 3, 3, 3],
    ]
    tile2 = [
        [1, 1, 0, 0, 2, 2, 0, 0],
        [0, 1, 1, 0, 0, 2, 2, 0],
        [0, 0, 1, 1, 0, 0, 2, 2],
        [2, 0, 0, 1, 1, 0, 0, 2],
        [2, 2, 0, 0, 1, 1, 0, 0],
        [0, 2, 2, 0, 0, 1, 1, 0],
        [0, 0, 2, 2, 0, 0, 1, 1],
        [1, 0, 0, 2, 2, 0, 0, 1],
    ]
    tile3 = [
        [0, 0, 0, 3, 3, 0, 0, 0],
        [0, 0, 3, 1, 1, 3, 0, 0],
        [0, 3, 1, 2, 2, 1, 3, 0],
        [3, 1, 2, 3, 3, 2, 1, 3],
        [3, 1, 2, 3, 3, 2, 1, 3],
        [0, 3, 1, 2, 2, 1, 3, 0],
        [0, 0, 3, 1, 1, 3, 0, 0],
        [0, 0, 0, 3, 3, 0, 0, 0],
    ]
    for tid, rows in ((1, tile1), (2, tile2), (3, tile3)):
        base = 0xA000 + tid * 16
        for ry, row in enumerate(rows):
            a.ld_n16_imm16(base + ry * 2, tile_row_2bpp(row))

    # 3. Fill Scroll Plane 2 ($9800, 32x32 = 1024 entries) with tile 2 (diagonal backdrop)
    a.ld_xhl_imm32(0x00009800)
    a.ld_bc_imm16(1024)
    a.label("fill_p2")
    a.ld_ind_xhl_imm16(0x0002)
    a.inc2_xhl()
    a.djnz_bc("fill_p2")

    # 4. Fill Scroll Plane 1 ($9000) top & bottom frame bands (rows 2..4 & 14..16) with tile 1
    a.ld_xhl_imm32(0x00009000 + 2 * 64)
    a.ld_bc_imm16(64)
    a.label("fill_p1a")
    a.ld_ind_xhl_imm16(0x0001)
    a.inc2_xhl()
    a.djnz_bc("fill_p1a")

    a.ld_xhl_imm32(0x00009000 + 14 * 64)
    a.ld_bc_imm16(64)
    a.label("fill_p1b")
    a.ld_ind_xhl_imm16(0x0001)
    a.inc2_xhl()
    a.djnz_bc("fill_p1b")

    # 5. Configure 2 chained sprites (16x8 pair, priority 3 = top) at ($8800, $8804)
    # Sprite 0: tile 3, prio 3 (attr=0x18), X=40, Y=68
    a.ld_n16_imm8(0x8800, 0x03)
    a.ld_n16_imm8(0x8801, 0x18)
    a.ld_n16_imm8(0x8802, 40)
    a.ld_n16_imm8(0x8803, 68)
    a.ld_n16_imm8(0x8C00, 0x00)
    # Sprite 1: tile 3, prio 3 + HChain(0x04) + VChain(0x02) + HFlip(0x80) = 0x9E, relX=+8, relY=0
    a.ld_n16_imm8(0x8804, 0x03)
    a.ld_n16_imm8(0x8805, 0x9E)
    a.ld_n16_imm8(0x8806, 8)
    a.ld_n16_imm8(0x8807, 0)
    a.ld_n16_imm8(0x8C01, 0x00)

    # 6. Enable T6W28 sound chip + play warm A4 (440 Hz -> period ~218 = 0x0DA) stereo tone
    a.ld_n8_imm8(0xB8, 0x55)   # Sound chip ON
    a.ld_n8_imm8(0xA0, 0x8A)   # Ch0 tone low nibble = 0xA
    a.ld_n8_imm8(0xA0, 0x0D)   # Ch0 tone high 6 bits = 0x0D (period = 0x0DA)
    a.ld_n8_imm8(0xA0, 0x94)   # Ch0 Right attenuation = 4
    a.ld_n8_imm8(0xA1, 0x94)   # Ch0 Left attenuation = 4

    # 7. Main per-frame loop: wait for scanline >= 152 (VBlank), animate scroll & sprite + read pad $00B0
    a.label("wait_vbl")
    a.ld_a_from_n16(0x8009)
    a.cp_a_imm8(152)
    a.jr(0x7, "wait_vbl")      # JR ULT (C=1) while scanline < 152

    # Increment Plane 1 Scroll X ($8032) by 1 + joypad ($00B0)
    a.ld_a_from_n16(0x8032)
    a.add_a_imm8(1)
    a.ld_b_from_n8(0xB0)
    a.add_a_b()
    a.ld_n16_a(0x8032)

    # Increment Plane 2 Scroll Y ($8035) by 1
    a.ld_a_from_n16(0x8035)
    a.add_a_imm8(1)
    a.ld_n16_a(0x8035)

    # Move Sprite 0 X ($8802) by +2 each frame, and Y ($8803) by +joypad ($00B0) (Sprite 1 follows via HChain/VChain!)
    a.ld_a_from_n16(0x8802)
    a.add_a_imm8(2)
    a.ld_n16_a(0x8802)
    a.ld_a_from_n16(0x8803)
    a.ld_b_from_n8(0xB0)
    a.add_a_b()
    a.ld_n16_a(0x8803)

    # Wait until VBlank ends (scanline < 152) before next frame update
    a.label("wait_active")
    a.ld_a_from_n16(0x8009)
    a.cp_a_imm8(152)
    a.jr(0xF, "wait_active")   # JR UGE (C=0) while scanline >= 152
    a.jr(0x8, "wait_vbl")      # JR T (always)

    code = a.finalize()

    # Build 64 KB NGPC ROM image with authentic 64-byte header
    rom = bytearray(65536)
    rom[0x00:0x1C] = b" LICENSED BY SNK CORPORATION"
    struct.pack_into("<I", rom, 0x1C, 0x00200040)  # Entry PC
    struct.pack_into("<H", rom, 0x20, 0x0001)      # Software ID
    rom[0x22] = 0x00                               # Subcode
    rom[0x23] = 0x10                               # NGPC Color system code
    rom[0x24:0x30] = b"Y-NGP DEMO  "               # 12-byte title
    rom[0x40:0x40 + len(code)] = code
    return bytes(rom)


def main():
    OUT.parent.mkdir(parents=True, exist_ok=True)
    data = build_rom()
    OUT.write_bytes(data)
    print(f"Wrote {OUT} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
