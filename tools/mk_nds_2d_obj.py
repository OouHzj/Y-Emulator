# -*- coding: utf-8 -*-
"""R1774: NDS 2D 三图层归因样例（BG0 + BG1 + OBJ 优先级夹层 + OBJ 透明像素回退）。

画面布局（主屏 256x192 = 49,152 像素，下屏全黑）：
  - BG0（prio 2，全屏）：红色（0x001F）
  - BG1（prio 0，左半屏 x=0..127）：绿色（0x03E0）
  - OBJ #0（prio 0，64x64 @ x=96..159, y=32..95）：黄色（0x03FF）
      同 prio 0 下 OBJ > BG1，且高于 BG0 → 跨界完整显示 4,096 像素黄
  - OBJ #1（prio 1，64x64 @ x=96..159, y=112..175）：白色（0x7FFF）
      优先级夹层 BG1(0) > OBJ#1(1) > BG0(2) → 左半被 BG1 遮挡，右半覆盖 BG0，显示 2,048 像素白
  - OBJ #2（prio 0，32x32 @ x=16..47, y=16..47）：左 4 像素青色（0x7FE0）、右 4 像素 index=0 透明
      测 OBJ 逐像素透明回退到 BG1 → 512 像素青 + 512 像素透出绿

理论精确像素总数（sum = 49,152）：
  红 20,480 / 绿 22,016 / 黄 4,096 / 白 2,048 / 青 512 / 蓝 0 / 其它 0
"""
import argparse
import hashlib
import os as _os
import struct
import sys as _sys
from pathlib import Path

_sys.path.append(_os.path.dirname(_os.path.abspath(__file__)))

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


def arm9_program():
    from gbaasm import Asm

    asm = Asm(ARM9_RAM)
    asm.mov("r0", 0x04000000)

    # POWCNT1 = 0x0203（开 LCD + 2D Engine A/B）
    asm.ldr_pc("r1", "power")
    asm.add("r2", "r0", 0x300)
    asm.strh("r1", "r2", 4)

    # VRAMCNT_A = 0x81 -> Engine A BG @ 0x06000000
    # VRAMCNT_B = 0x82 -> Engine A OBJ @ 0x06400000
    asm.mov("r1", 0x81)
    asm.strb("r1", "r0", 0x240)
    asm.mov("r1", 0x82)
    asm.strb("r1", "r0", 0x241)

    # BG 调色板 @ 0x05000000: entry0=蓝(0x7C00) entry1=红(0x001F) entry2=绿(0x03E0) entry3=0
    asm.mov("r2", 0x05000000)
    asm.ldr_pc("r1", "bg_pal0")
    asm.str("r1", "r2")
    asm.ldr_pc("r1", "bg_pal1")
    asm.str("r1", "r2", 4)

    # OBJ 调色板 @ 0x05000200: entry0=透明(0) entry1=黄(0x03FF) entry2=白(0x7FFF) entry3=青(0x7FE0)
    asm.mov("r2", 0x05000000)
    asm.add("r2", "r2", 0x200)
    asm.ldr_pc("r1", "obj_pal0")
    asm.str("r1", "r2")
    asm.ldr_pc("r1", "obj_pal1")
    asm.str("r1", "r2", 4)

    # BG tile1=红(0x11111111) @ 0x06000020, tile2=绿(0x22222222) @ 0x06000040
    asm.mov("r2", 0x06000000)
    asm.ldr_pc("r3", "tile_red")
    for row in range(8):
        asm.str("r3", "r2", 32 + row * 4)
    asm.ldr_pc("r3", "tile_green")
    for row in range(8):
        asm.str("r3", "r2", 64 + row * 4)

    # BG0 map @ 0x06000800：全屏填 tile1（红），32x24 / 2 = 384 words
    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", 0x800)
    asm.ldr_pc("r1", "map_red")
    fill_word(asm, "r1", 384, "fill_bg0")

    # BG1 map @ 0x06001000：先清零（512 words），左半（列 0..15 x 行 0..23）写 tile2（绿）
    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", 0x1000)
    asm.mov("r1", 0)
    fill_word(asm, "r1", 512, "clr_bg1")

    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", 0x1000)
    asm.ldr_pc("r3", "map_green")
    for row in range(24):
        for w in range(8):
            asm.str("r3", "r2", row * 64 + w * 4)

    # OBJ VRAM @ 0x06400000:
    #   tile 0..63   (512 words): 0x11111111（黄，供 64x64 OBJ#0）
    #   tile 64..127 (512 words): 0x22222222（白，供 64x64 OBJ#1）
    #   tile 128..143 (128 words): 0x00003333（左 4px 青、右 4px 透明，供 32x32 OBJ#2）
    asm.mov("r2", 0x06400000)
    asm.ldr_pc("r1", "obj_tile_yellow")
    fill_word(asm, "r1", 512, "fill_obj0")
    asm.ldr_pc("r1", "obj_tile_white")
    fill_word(asm, "r1", 512, "fill_obj1")
    asm.ldr_pc("r1", "obj_tile_cyan_half")
    fill_word(asm, "r1", 128, "fill_obj2")

    # OAM @ 0x07000000：先禁用全部 128 个槽（attr0=0x0200, attr1=0, attr2=0）
    asm.mov("r2", 0x07000000)
    asm.mov("r1", 0x0200)
    asm.mov("r4", 0)
    asm.mov("r3", 128)
    asm.lab("clr_oam")
    asm.str("r1", "r2")
    asm.str("r4", "r2", 4)
    asm.add("r2", "r2", 8)
    asm.sub("r3", "r3", 1, s=True)
    asm.b("clr_oam", cond="NE")

    # 写入三个测试 OBJ
    asm.mov("r2", 0x07000000)
    # OBJ #0: Y=32, X=96, 64x64(shape=0,sz=3), prio=0, tile=0 -> a0=0x0020, a1=0xC060, a2=0x0000
    asm.ldr_pc("r1", "oam0_a01")
    asm.str("r1", "r2", 0)
    asm.ldr_pc("r1", "oam0_a2")
    asm.str("r1", "r2", 4)
    # OBJ #1: Y=112, X=96, 64x64(shape=0,sz=3), prio=1, tile=64 -> a0=0x0070, a1=0xC060, a2=0x0440
    asm.ldr_pc("r1", "oam1_a01")
    asm.str("r1", "r2", 8)
    asm.ldr_pc("r1", "oam1_a2")
    asm.str("r1", "r2", 12)
    # OBJ #2: Y=16, X=16, 32x32(shape=0,sz=2), prio=0, tile=128 -> a0=0x0010, a1=0x8010, a2=0x0080
    asm.ldr_pc("r1", "oam2_a01")
    asm.str("r1", "r2", 16)
    asm.ldr_pc("r1", "oam2_a2")
    asm.str("r1", "r2", 20)

    # BG0CNT = 0x0102（屏幕块 1，优先级 2）
    asm.ldr_pc("r1", "bg0cnt")
    asm.add("r2", "r0", 0x0008)
    asm.strh("r1", "r2")
    # BG1CNT = 0x0200（屏幕块 2，优先级 0）
    asm.mov("r1", 0x0200)
    asm.add("r2", "r0", 0x000A)
    asm.strh("r1", "r2")

    # Engine B 保持黑屏；Engine A DISPCNT = 0x1310（mode0 + 1D OBJ + BG0 + BG1 + OBJ）
    asm.mov("r1", 0x10000)
    asm.add("r2", "r0", 0x1000)
    asm.str("r1", "r2")
    asm.ldr_pc("r1", "dispcnt_a")
    asm.str("r1", "r0")

    asm.lab("idle")
    asm.b("idle")

    asm.lab("power")
    asm.word(0x0203)
    asm.lab("bg_pal0")
    asm.word(0x001F7C00)
    asm.lab("bg_pal1")
    asm.word(0x000003E0)
    asm.lab("obj_pal0")
    asm.word(0x03FF0000)
    asm.lab("obj_pal1")
    asm.word(0x7FE07FFF)
    asm.lab("tile_red")
    asm.word(0x11111111)
    asm.lab("tile_green")
    asm.word(0x22222222)
    asm.lab("map_red")
    asm.word(0x00010001)
    asm.lab("map_green")
    asm.word(0x00020002)
    asm.lab("obj_tile_yellow")
    asm.word(0x11111111)
    asm.lab("obj_tile_white")
    asm.word(0x22222222)
    asm.lab("obj_tile_cyan_half")
    asm.word(0x00003333)
    asm.lab("oam0_a01")
    asm.word((0xC060 << 16) | 0x0020)
    asm.lab("oam0_a2")
    asm.word(0x00000000)
    asm.lab("oam1_a01")
    asm.word((0xC060 << 16) | 0x0070)
    asm.lab("oam1_a2")
    asm.word(0x00000440)
    asm.lab("oam2_a01")
    asm.word((0x8010 << 16) | 0x0010)
    asm.lab("oam2_a2")
    asm.word(0x00000080)
    asm.lab("bg0cnt")
    asm.word(0x0102)
    asm.lab("dispcnt_a")
    asm.word(0x1310)
    return asm.build()[0]


def build_rom():
    arm9 = arm9_program()
    arm9_offset = 0x8000
    arm7_offset = (arm9_offset + len(arm9) + 0x1FF) & ~0x1FF
    used = arm7_offset + len(IDLE)
    rom = bytearray(128 * 1024)
    rom[:12] = b"Y 2D OBJ3L".ljust(12, b"\0")
    rom[12:18] = b"Y2DO01"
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
    args = parser.parse_args()
    data = build_rom()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(data)
    print("%s %d bytes sha256=%s" % (args.output, len(data), hashlib.sha256(data).hexdigest()[:16]))


if __name__ == "__main__":
    main()
