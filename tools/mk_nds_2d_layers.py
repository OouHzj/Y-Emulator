# -*- coding: utf-8 -*-
"""R1758: \u53cc\u5c42 2D \u6837\u4f8b\uff08BG0 \u7ea2\u5168\u5c4f / BG1 \u7eff \u5de6\u534a\u5c4f\uff09\u3002

R1757 \u4e24\u5904\u7f3a\u53e3\u7684\u4fee\u6cd5\uff1a
  1) \u586b\u56fe\u6539\u6210\u300c\u663e\u5f0f\u6307\u9488\u81ea\u589e\u300d\uff08str [r2]; add r2,r2,#4\uff09\uff0c\u4e0d\u4f9d\u8d56\u5199\u56de\u4f4d\uff1b
  2) \u8c03\u8272\u677f\u5199\u6ee1 entry0..3\uff1a0x001F7C00 + 0x000003E0\uff08entry2 = \u7eff\uff09\u3002
"""
import os as _os
import sys as _sys

_SELF_DIR = _os.path.dirname(_os.path.abspath(__file__))
_sys.path[:] = [p for p in _sys.path if _os.path.abspath(p or _os.getcwd()) != _SELF_DIR] + [_SELF_DIR]

import argparse
import hashlib
import struct
from pathlib import Path

ARM9_RAM = 0x02000000
ARM7_RAM = 0x02380000
IDLE = struct.pack("<I", 0xEAFFFFFE)


def crc16(data):
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xA001 if crc & 1 else 0)
    return crc


def fill_word(asm, value_reg, count, label):
    asm.mov("r3", count)
    asm.lab(label)
    asm.str(value_reg, "r2")
    asm.add("r2", "r2", 4)
    asm.sub("r3", "r3", 1, s=True)
    asm.b(label, cond="NE")


def arm9_program(variant=""):
    from gbaasm import Asm

    asm = Asm(ARM9_RAM)
    asm.mov("r0", 0x04000000)
    asm.ldr_pc("r1", "power")
    asm.add("r2", "r0", 0x300)
    asm.strh("r1", "r2", 4)                # POWCNT1
    asm.mov("r1", 0x81)
    asm.strb("r1", "r0", 0x240)            # VRAM A -> BG @0x06000000

    # \u8c03\u8272\u677f entry0=backdrop(\u84dd) entry1=\u7ea2 entry2=\u7eff entry3=0
    asm.mov("r2", 0x05000000)
    asm.ldr_pc("r1", "pal0")
    asm.str("r1", "r2")
    asm.ldr_pc("r1", "pal1")
    asm.str("r1", "r2", 4)

    # tile1 = 0x11111111(\u7ea2) @32\uff0ctile2 = 0x22222222(\u7eff) @64
    asm.mov("r2", 0x06000000)
    asm.ldr_pc("r3", "tile_red")
    for row in range(8):
        asm.str("r3", "r2", 32 + row * 4)
    asm.ldr_pc("r3", "tile_green")
    for row in range(8):
        asm.str("r3", "r2", 64 + row * 4)

    # BG0 map: \u9ed8\u8ba4 @0x800\uff1b\u53d8\u4f53 bg0only \u6539\u5230 0x1000\uff08\u5df2\u77e5\u53ef\u8bfb\u5c4f\u5e55\u5757\uff09
    _bg0_off = 0x1000 if variant == "bg0only" else 0x800
    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", _bg0_off)
    asm.ldr_pc("r1", "map_red")
    fill_word(asm, "r1", 384, "fill_red")

    # BG1 map: \u9ed8\u8ba4 @0x1000\uff1b\u53d8\u4f53 bg1empty \u6539\u5230 0x1800\uff08\u7a7a\u5757 3\uff09
    _bg1_off = 0x1800 if variant == "bg1empty" else 0x1000
    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", _bg1_off)
    asm.mov("r1", 0)
    fill_word(asm, "r1", 512, "fill_clear")

    # BG1 \u5de6\u534a\uff08\u5217 0..15\u00d7\u884c 0..23\uff09= tile2\uff08bg1empty \u4e0d\u5199\uff0c\u4fdd\u6301\u5168\u900f\u660e\uff09
    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", _bg1_off)
    if variant != "bg1empty":
        asm.ldr_pc("r3", "map_green")
        for row in range(24):
            for w in range(8):
                asm.str("r3", "r2", row * 64 + w * 4)

    # BG0CNT: \u4f18\u5148\u7ea7 1\uff0c\u5c4f\u5e55\u5757 1\uff08\u53d8\u4f53\uff1a\u5c4f\u5e55\u5757 2 = 0x200\uff09
    if variant == "bg0only":
        asm.mov("r1", 0x200)
        asm.add("r1", "r1", 1)
    elif variant == "bg0prio0":
        asm.mov("r1", 0x100)               # \u5757 1\uff0c\u4f18\u5148\u7ea7 0
    else:
        asm.mov("r1", 0x100)
        asm.add("r1", "r1", 1)             # \u5757 1\uff0c\u4f18\u5148\u7ea7 1
    asm.add("r2", "r0", 0x0008)
    asm.strh("r1", "r2")
    # BG1CNT: \u4f18\u5148\u7ea7 0\uff0c\u5c4f\u5e55\u5757 2\uff08bg1empty\uff1a\u5757 3 = 0x300\uff09
    asm.mov("r1", 0x300 if variant == "bg1empty" else 0x200)
    asm.add("r2", "r0", 0x000A)
    asm.strh("r1", "r2")

    asm.mov("r1", 0x10000)
    asm.add("r2", "r0", 0x1000)
    asm.str("r1", "r2")
    if variant in ("bg0only", "bg0prio0"):
        asm.mov("r1", 0x100)               # \u53ea\u5f00 BG0
    else:
        asm.mov("r1", 0x300)               # mode0 + BG0 + BG1\uff08bg1empty \u4e5f\u8d70\u8fd9\u8fb9\uff09
    asm.str("r1", "r0")

    asm.lab("idle")
    asm.b("idle")

    asm.lab("power")
    asm.word(0x0203)
    asm.lab("pal0")
    asm.word(0x001F7C00)
    asm.lab("pal1")
    asm.word(0x000003E0)
    asm.lab("tile_red")
    asm.word(0x11111111)
    asm.lab("tile_green")
    asm.word(0x22222222)
    asm.lab("map_red")
    asm.word(0x00010001)
    asm.lab("map_green")
    asm.word(0x00020002)
    return asm.build()[0]


def build_rom(variant=""):
    arm9 = arm9_program(variant)
    arm9_offset = 0x8000
    arm7_offset = (arm9_offset + len(arm9) + 0x1FF) & ~0x1FF
    used = arm7_offset + len(IDLE)
    rom = bytearray(128 * 1024)
    rom[:12] = (b"Y 2D BG0" if variant == "bg0only" else b"Y 2D LAYERS").ljust(12, b"\0")
    rom[12:18] = b"Y2DB0" if variant == "bg0only" else b"Y2DL01"
    struct.pack_into("<4I", rom, 0x20, arm9_offset, ARM9_RAM, ARM9_RAM, len(arm9))
    struct.pack_into("<4I", rom, 0x30, arm7_offset, ARM7_RAM, ARM7_RAM, len(IDLE))
    struct.pack_into("<2I", rom, 0x80, used, 0x200)
    struct.pack_into("<H", rom, 0x15C, crc16(rom[0xC0:0x15C]))
    struct.pack_into("<H", rom, 0x15E, crc16(rom[:0x15E]))
    rom[arm9_offset:arm9_offset + len(arm9)] = arm9
    rom[arm7_offset:used] = IDLE
    return bytes(rom)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--variant", default="", help="bg0only: BG0 \u5355\u72ec\u7528\u5c4f\u5e55\u5757 2")
    args = parser.parse_args()
    data = build_rom(args.variant)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    print("%s %d bytes sha256=%s" % (args.output, len(data), hashlib.sha256(data).hexdigest()[:16]))


if __name__ == "__main__":
    main()
