#!/usr/bin/env python3
"""
Generate an open-source Nintendo Virtual Boy (.vb) NEC V810 homebrew fixture
(samples/vb-demo.vb) for deterministic verification of the self-developed VB core.

Exercises:
  - Authentic VB ROM layout with footer title (-0x220) and Reset vector (0xFFFFFFF0 -> JR)
  - NEC V810 32-bit RISC instructions (MOVHI/MOVEA/ST.H/ST.W/LD.H/IN.H/ADD/CMP/Bcond/JR/HALT)
  - VIP CHR 2bpp tiles ($00006000), BG Map 0 ($00020000), Worlds 31 & 30 (Normal BG + OBJ with parallax!)
  - Hardware VIP brightness & palette registers ($0005F824..$0005F870)
  - VSU wavetable RAM ($01000000) & Channel 0 stereo square/triangle audio ($01000400)
  - Live VIP FRAMESTART IRQ + GamePad ($02000010 SDLR) parallax/sprite response
"""
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "samples" / "vb-demo.vb"


class V810Asm:
    def __init__(self, base_addr: int = 0x07000000):
        self.base = base_addr
        self.buf = bytearray()
        self.labels = {}
        self.fixups = []  # (byte_pos, kind, label_name)

    def pc(self) -> int:
        return self.base + len(self.buf)

    def label(self, name: str):
        self.labels[name] = self.pc()

    def hw(self, v: int):
        self.buf.extend(struct.pack("<H", v & 0xFFFF))

    def fmt1(self, op: int, r1: int, r2: int):
        self.hw(((op & 0x3F) << 10) | ((r2 & 31) << 5) | (r1 & 31))

    def fmt2(self, op: int, imm5: int, r2: int):
        self.hw(((op & 0x3F) << 10) | ((r2 & 31) << 5) | (imm5 & 31))

    def fmt5(self, op: int, r1: int, r2: int, imm16: int):
        self.hw(((op & 0x3F) << 10) | ((r2 & 31) << 5) | (r1 & 31))
        self.hw(imm16 & 0xFFFF)

    def mov_imm32(self, r_dst: int, val: int):
        val &= 0xFFFFFFFF
        lo = val & 0xFFFF
        hi = (val >> 16) & 0xFFFF
        if lo >= 0x8000:
            hi = (hi + 1) & 0xFFFF
        self.fmt5(0x2F, 0, r_dst, hi)       # MOVHI hi, r0, r_dst
        if lo != 0:
            self.fmt5(0x28, r_dst, r_dst, lo)  # MOVEA lo, r_dst, r_dst

    def mov_imm5(self, r_dst: int, imm5: int):
        self.fmt2(0x10, imm5, r_dst)

    def add_imm5(self, r_dst: int, imm5: int):
        self.fmt2(0x11, imm5, r_dst)

    def add_r(self, r_src: int, r_dst: int):
        self.fmt1(0x01, r_src, r_dst)

    def cmp_r(self, r_src: int, r_dst: int):
        self.fmt1(0x03, r_src, r_dst)

    def andi(self, r_src: int, r_dst: int, imm16: int):
        self.fmt5(0x2D, r_src, r_dst, imm16)

    def st_b(self, r_val: int, disp16: int, r_base: int):
        self.fmt5(0x34, r_base, r_val, disp16)

    def st_h(self, r_val: int, disp16: int, r_base: int):
        self.fmt5(0x35, r_base, r_val, disp16)

    def ld_h(self, r_dst: int, disp16: int, r_base: int):
        self.fmt5(0x31, r_base, r_dst, disp16)

    def in_h(self, r_dst: int, disp16: int, r_base: int):
        self.fmt5(0x39, r_base, r_dst, disp16)

    def out_b(self, r_val: int, disp16: int, r_base: int):
        self.fmt5(0x3C, r_base, r_val, disp16)

    def bcond(self, cond: int, target_label: str):
        self.fixups.append((len(self.buf), "bcond", cond, target_label))
        self.hw(0x8000 | ((cond & 15) << 9))

    def jr(self, target_label: str):
        self.fixups.append((len(self.buf), "jr", 0, target_label))
        self.hw(0x2A << 10)
        self.hw(0)

    def halt(self):
        self.fmt2(0x1A, 0, 0)

    def cli(self):
        self.fmt2(0x16, 0, 0)

    def reti(self):
        self.fmt2(0x19, 0, 0)

    def finalize(self) -> bytes:
        for pos, kind, cond, name in self.fixups:
            cur_pc = self.base + pos
            target = self.labels[name]
            disp = target - cur_pc
            if kind == "bcond":
                assert -256 <= disp <= 254 and (disp & 1) == 0, f"Bcond {name} out of range: {disp}"
                w = 0x8000 | ((cond & 15) << 9) | (disp & 0x1FF)
                struct.pack_into("<H", self.buf, pos, w)
            elif kind == "jr":
                w1 = (0x2A << 10) | ((disp >> 16) & 0x3FF)
                w2 = disp & 0xFFFF
                struct.pack_into("<HH", self.buf, pos, w1, w2)
        return bytes(self.buf)


def vb_tile_row(pixels_8) -> int:
    """Pack 8 pixels (0..3) into a 16-bit VB VIP tile row (LSB = x=0)."""
    w = 0
    for x, p in enumerate(pixels_8):
        w |= (p & 3) << (x * 2)
    return w


def build_rom() -> bytes:
    rom_size = 65536
    base = 0xFFFF0000  # 64 KB ROM mirrored at top of 32-bit V810 address space (matches 0xFFFFFFF0 reset!)
    a = V810Asm(base)

    # 1. Load VIP CHR tiles at 0x00006000 (tile 1 = framed grid, tile 2 = 3D diamond sprite)
    a.mov_imm32(10, 0x00006000)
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
        [0, 0, 0, 3, 3, 0, 0, 0],
        [0, 0, 3, 2, 2, 3, 0, 0],
        [0, 3, 2, 3, 3, 2, 3, 0],
        [3, 2, 3, 3, 3, 3, 2, 3],
        [3, 2, 3, 3, 3, 3, 2, 3],
        [0, 3, 2, 3, 3, 2, 3, 0],
        [0, 0, 3, 2, 2, 3, 0, 0],
        [0, 0, 0, 3, 3, 0, 0, 0],
    ]
    for tid, rows in ((1, tile1), (2, tile2)):
        for ry, row in enumerate(rows):
            a.mov_imm32(11, vb_tile_row(row))
            a.st_h(11, tid * 16 + ry * 2, 10)

    # 2. Fill BG Map 0 (0x00020000, 64x32 = 2048 entries) with tile 1 (palette 0)
    a.mov_imm32(10, 0x00020000)
    a.mov_imm32(11, 0x0001)       # tile 1
    a.mov_imm32(12, 2048)
    a.label("fill_bg")
    a.st_h(11, 0, 10)
    a.add_imm5(10, 2)
    a.add_imm5(12, -1)
    a.cmp_r(0, 12)
    a.bcond(0xA, "fill_bg")       # BNE

    # 3. Configure World 31 (OBJ), World 30 (Normal BG with stereo parallax GP=2), World 29 (END)
    # World 30 @ 0x0003DBC0: LON|RON|NormalBG|map0 = 0xC000
    a.mov_imm32(10, 0x0003DBC0)
    a.mov_imm32(11, 0xC000)
    a.st_h(11, 0, 10)             # Header
    a.mov_imm5(11, 0)
    a.st_h(11, 2, 10)             # GX = 0
    a.mov_imm5(11, 2)
    a.st_h(11, 4, 10)             # GP = +2 (stereo parallax!)
    a.mov_imm5(11, 0)
    a.st_h(11, 6, 10)             # GY = 0
    a.st_h(11, 8, 10)             # MX = 0
    a.st_h(11, 10, 10)            # MP = 0
    a.st_h(11, 12, 10)            # MY = 0
    a.mov_imm32(11, 383)
    a.st_h(11, 14, 10)            # W = 384-1
    a.mov_imm32(11, 223)
    a.st_h(11, 16, 10)            # H = 224-1

    # World 31 @ 0x0003DBE0: LON|RON|OBJ(3<<12) = 0xF000
    a.mov_imm32(10, 0x0003DBE0)
    a.mov_imm32(11, 0xF000)
    a.st_h(11, 0, 10)

    # World 29 @ 0x0003DBA0: END bit6 = 0x0040
    a.mov_imm32(10, 0x0003DBA0)
    a.mov_imm32(11, 0x0040)
    a.st_h(11, 0, 10)

    # OAM Object 1023 @ 0x0003FFF8: tile 2, JLON|JRON|JP=-4 (pop-out 3D!), X=120, Y=104
    a.mov_imm32(10, 0x0003FFF8)
    a.mov_imm32(11, 120)
    a.st_h(11, 0, 10)             # JX
    a.mov_imm32(11, 0xC3FC)       # JLON|JRON + parallax -4
    a.st_h(11, 2, 10)             # JP
    a.mov_imm32(11, 104)
    a.st_h(11, 4, 10)             # JY
    a.mov_imm32(11, 0x0002)       # tile 2
    a.st_h(11, 6, 10)             # JCA

    # 4. VIP Registers: enable FRAMESTART IRQ (INTENB = 0x0010), set SPT3 = 1023, palettes & brightness
    a.mov_imm32(10, 0x0005F800)
    a.mov_imm32(11, 0x0010)
    a.st_h(11, 0x02, 10)          # INTENB
    a.mov_imm32(11, 1023)
    a.st_h(11, 0x4E, 10)          # SPT3
    a.mov_imm32(11, 32)
    a.st_h(11, 0x24, 10)          # BRTA
    a.mov_imm32(11, 64)
    a.st_h(11, 0x26, 10)          # BRTB
    a.mov_imm32(11, 32)
    a.st_h(11, 0x28, 10)          # BRTC

    # 5. VSU Wavetable 0 ($01000000): 32-point square wave (63 / 0) + Ch0 stereo tone
    a.mov_imm32(10, 0x01000000)
    a.mov_imm5(12, 15)
    a.mov_imm32(13, 63)
    a.label("wave_hi")
    a.st_b(13, 0, 10)
    a.add_imm5(10, 4)
    a.add_imm5(12, -1)
    a.cmp_r(0, 12)
    a.bcond(0xE, "wave_hi")       # BGE (16 samples)

    a.mov_imm32(10, 0x01000400)
    a.mov_imm32(11, 0xAA)         # L=10, R=10
    a.st_b(11, 0x04, 10)          # S0LRV
    a.mov_imm32(11, 0x40)         # freq low
    a.st_b(11, 0x08, 10)          # S0FQL
    a.mov_imm32(11, 0x06)         # freq high -> period ~448 (clear tone!)
    a.st_b(11, 0x0C, 10)          # S0FQH
    a.mov_imm32(11, 0xC0)         # initial env = 12
    a.st_b(11, 0x10, 10)          # S0EV0
    a.mov_imm5(11, 0)             # wavetable 0
    a.st_b(11, 0x18, 10)          # S0RAM
    a.mov_imm32(11, 0x80)         # enable Ch0!
    a.st_b(11, 0x00, 10)          # S0INT

    # 6. Enable interrupts (clear PSW NP/EP/ID -> 0) and HALT loop (VIP IRQ wakes us every frame!)
    a.fmt2(0x1C, 5, 0)            # LDSR r0, PSW (PSW = 0, interrupts enabled at level 0!)
    a.label("main_loop")
    a.halt()
    # On each frame wake-up: scroll World 30 MX by +2, move OAM 1023 JX by +3 and JY by +padButtons
    a.mov_imm32(10, 0x0003DBC0)
    a.ld_h(11, 8, 10)             # MX
    a.add_imm5(11, 2)
    a.st_h(11, 8, 10)

    a.mov_imm32(10, 0x0003FFF8)
    a.ld_h(11, 0, 10)             # JX
    a.add_imm5(11, 3)
    a.st_h(11, 0, 10)

    # Read GamePad SDHR ($02000014) -> shift JY when buttons are pressed!
    a.mov_imm32(14, 0x02000010)
    a.in_h(15, 4, 14)             # SDHR (D-Pad & A/B bits)
    a.andi(15, 15, 0x00FF)
    a.ld_h(11, 4, 10)             # JY
    a.add_r(15, 11)
    a.st_h(11, 4, 10)
    a.jr("main_loop")

    # 7. VIP IRQ handler (called from 0xFFFFFE40): acknowledge VIP INTCLR and RETI
    a.label("vip_isr")
    a.mov_imm32(20, 0x0005F800)
    a.mov_imm32(21, 0xFFFF)
    a.st_h(21, 0x04, 20)          # INTCLR = 0xFFFF
    a.reti()

    code = a.finalize()

    rom = bytearray([0xFF] * rom_size)
    rom[0:len(code)] = code

    # Authentic VB footer title at -0x220
    title = b"Y-VB 3D DEMO        "
    rom[rom_size - 0x220:rom_size - 0x220 + 20] = title

    # Hardware interrupt vector at 0xFFFFFE40 (ROM offset rom_size - 0x1C0): JR vip_isr
    vip_vec_off = rom_size - 0x1C0
    vip_vec_pc = 0xFFFFFE40
    vip_disp = (a.labels["vip_isr"] - vip_vec_pc) & 0x03FFFFFF
    struct.pack_into("<HH", rom, vip_vec_off, (0x2A << 10) | ((vip_disp >> 16) & 0x3FF), vip_disp & 0xFFFF)

    # Hardware Reset vector at 0xFFFFFFF0 (ROM offset rom_size - 0x10): JR 0x07FF0000 (start of code!)
    rst_off = rom_size - 0x10
    # Relative jump from 0xFFFFFFF0 to 0xFFFF0000 (= -0xFFF0, same ROM mirror!)
    rst_disp = (-0xFFF0) & 0x03FFFFFF
    struct.pack_into("<HH", rom, rst_off, (0x2A << 10) | ((rst_disp >> 16) & 0x3FF), rst_disp & 0xFFFF)

    return bytes(rom)


def main():
    OUT.parent.mkdir(parents=True, exist_ok=True)
    data = build_rom()
    OUT.write_bytes(data)
    print(f"Wrote {OUT} ({len(data)} bytes)")


if __name__ == "__main__":
    main()
