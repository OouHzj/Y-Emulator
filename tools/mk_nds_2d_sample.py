"""Build the homebrew NDS 2D sample for direct boot with hmds."""
import os as _os
import sys as _sys

_SELF_DIR = _os.path.dirname(_os.path.abspath(__file__))
_sys.path[:] = [p for p in _sys.path if _os.path.abspath(p or _os.getcwd()) != _SELF_DIR] + [_SELF_DIR]

import argparse
import hashlib
from pathlib import Path
import struct

ARM9_RAM = 0x02000000
ARM7_RAM = 0x02380000
IDLE = struct.pack("<I", 0xEAFFFFFE)  # ARM: B .


def crc16(data):
    """NDS header CRC (reflected polynomial 0xA001)."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            crc = (crc >> 1) ^ (0xA001 if crc & 1 else 0)
    return crc


def arm9_program(interactive=False):
    from gbaasm import Asm

    asm = Asm(ARM9_RAM)
    asm.mov("r0", 0x04000000)             # display registers
    asm.ldr_pc("r1", "power")
    asm.add("r2", "r0", 0x300)
    asm.strh("r1", "r2", 4)               # POWCNT1: main engine on lower LCD
    asm.mov("r1", 0x81)
    asm.strb("r1", "r0", 0x240)           # map VRAM A to main BG at 0x06000000

    asm.mov("r2", 0x05000000)
    asm.ldr_pc("r1", "palette")
    asm.str("r1", "r2")                   # entry 0 blue, entry 1 red (BGR555)
    asm.mov("r1", 0)
    asm.add("r3", "r2", 0x400)
    asm.strh("r1", "r3")                  # sub-engine backdrop black
    asm.mov("r2", 0x06000000)
    asm.ldr_pc("r3", "tile_row")
    for row in range(8):
        asm.str("r1", "r2", row * 4)      # transparent tile 0
        asm.str("r3", "r2", 32 + row * 4) # solid tile 1

    asm.add("r2", "r2", 0x800)            # BG0 map, screen block 1
    asm.mov("r3", 512)                    # clear 32 x 32 halfwords
    asm.lab("clear_map")
    asm.str("r1", "r2", 4, pre=False)
    asm.sub("r3", "r3", 1, s=True)
    asm.b("clear_map", cond="NE")
    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", 0x800)
    asm.mov("r3", 1)
    asm.strh("r3", "r2")                  # map[0,0] selects tile 1
    asm.str("r1", "r0", 0x10)             # both BG0 scroll offsets = 0
    asm.mov("r1", 0x100)
    asm.strh("r1", "r0", 8)               # BG0CNT, 4bpp, char block 0, screen block 1
    asm.mov("r1", 0x10000)
    asm.add("r2", "r0", 0x1000)
    asm.str("r1", "r2")                   # upper LCD: sub backdrop
    asm.add("r1", "r1", 0x100)
    asm.str("r1", "r0")                   # normal graphics, mode 0, BG0 enabled
    if interactive:
        asm.add("r7", "r0", 0x100)         # KEYINPUT is r7 + 0x30 (active low).
        asm.mov("r2", 0x06000000)
        asm.add("r2", "r2", 0x800)         # BG0 map entries 0 and 16.
        asm.mov("r4", 0)                   # 0 = left, 1 = centre
        asm.lab("wait_press")
        asm.ldrh("r1", "r7", 0x30)
        asm.tst("r1", 1)
        asm.b("wait_press", cond="NE")
        asm.eor("r4", "r4", 1)
        asm.eor("r5", "r4", 1)
        asm.strh("r5", "r2")
        asm.strh("r4", "r2", 32)
        asm.lab("wait_release")
        asm.ldrh("r1", "r7", 0x30)
        asm.tst("r1", 1)
        asm.b("wait_release", cond="EQ")
        asm.b("wait_press")
    else:
        asm.lab("idle")
        asm.b("idle")
    asm.lab("power")
    asm.word(0x0203)
    asm.lab("palette")
    asm.word(0x001F7C00)
    asm.lab("tile_row")
    asm.word(0x11111111)
    return asm.build()[0]


def build_rom(interactive=False):
    arm9 = arm9_program(interactive)
    arm9_offset = 0x8000
    arm7_offset = (arm9_offset + len(arm9) + 0x1FF) & ~0x1FF
    used = arm7_offset + len(IDLE)
    rom = bytearray(128 * 1024)  # device capacity 0 in the NTR header
    title = b"Y 2D INPUT" if interactive else b"Y NDS 2D"
    rom[:12] = title.ljust(12, b"\0")
    rom[12:18] = b"Y2DI00" if interactive else b"Y2DE00"
    struct.pack_into("<4I", rom, 0x20, arm9_offset, ARM9_RAM, ARM9_RAM, len(arm9))
    struct.pack_into("<4I", rom, 0x30, arm7_offset, ARM7_RAM, ARM7_RAM, len(IDLE))
    struct.pack_into("<2I", rom, 0x80, used, 0x200)
    # Direct boot uses no firmware logo. Both CRC fields cover the actual bytes.
    struct.pack_into("<H", rom, 0x15C, crc16(rom[0xC0:0x15C]))
    struct.pack_into("<H", rom, 0x15E, crc16(rom[:0x15E]))
    rom[arm9_offset:arm9_offset + len(arm9)] = arm9
    rom[arm7_offset:used] = IDLE
    return bytes(rom)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="destination .nds file")
    parser.add_argument("--interactive", action="store_true", help="toggle the tile with the A button")
    args = parser.parse_args()
    output = args.output
    data = build_rom(args.interactive)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(data)
    print(f"{hashlib.sha256(data).hexdigest()}  {output}")


if __name__ == "__main__":
    main()
