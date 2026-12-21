# -*- coding: utf-8 -*-
"""R1762: 单因素矩阵 —— 从「已知能出画面」的写法出发，逐项加变量，看哪一步坏了。

矩阵（自建 ROM，全部只画主屏 BG0/BG1）：
  A base      : 清图 → map[0]=1（= 既有 nds-2d 写法）          期望 红 64
  B fill      : 整幅 map 填 tile1                              期望 红 49152
  C fill+prio : B + BG0CNT 优先级 1                            期望 红 49152
  D both      : C + 开 BG1（BG1 空块）                          期望 红 49152
"""
import io
import os
import struct
import subprocess
import sys
from collections import Counter

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tools"))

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


def program(mode):
    from gbaasm import Asm

    asm = Asm(ARM9_RAM)
    asm.mov("r0", 0x04000000)
    asm.ldr_pc("r1", "power")
    asm.add("r2", "r0", 0x300)
    asm.strh("r1", "r2", 4)
    asm.mov("r1", 0x81)
    asm.strb("r1", "r0", 0x240)

    asm.mov("r2", 0x05000000)
    asm.ldr_pc("r1", "palette")
    asm.str("r1", "r2")

    asm.mov("r2", 0x06000000)
    asm.ldr_pc("r3", "tile_red")
    for row in range(8):
        asm.str("r3", "r2", 32 + row * 4)

    # 清图（512 word = 1024 halfword）
    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", 0x800)
    asm.mov("r1", 0)
    asm.mov("r3", 512)
    asm.lab("clr")
    asm.str("r1", "r2")
    asm.add("r2", "r2", 4)
    asm.sub("r3", "r3", 1, s=True)
    asm.b("clr", cond="NE")

    asm.mov("r2", 0x06000000)
    asm.add("r2", "r2", 0x800)
    asm.ldr_pc("r3", "one")
    if mode == "base":
        asm.strh("r3", "r2")                     # 只 map[0]=1
    else:
        asm.mov("r1", 0x0001)
        asm.ldr_pc("r3", "word_red")
        asm.mov("r4", 384)
        asm.lab("fill")
        asm.str("r3", "r2")
        asm.add("r2", "r2", 4)
        asm.sub("r4", "r4", 1, s=True)
        asm.b("fill", cond="NE")

    # BG0CNT
    if mode in ("base", "fill"):
        asm.mov("r1", 0x100)                     # prio 0
    else:
        asm.mov("r1", 0x100)
        asm.add("r1", "r1", 1)                   # prio 1
    asm.add("r2", "r0", 0x0008)
    asm.strh("r1", "r2")

    if mode == "both":
        asm.mov("r1", 0x300)                     # BG1CNT: 块 3
        asm.add("r2", "r0", 0x000A)
        asm.strh("r1", "r2")
        asm.mov("r1", 0x300)                     # DISPCNT: BG0+BG1
    else:
        asm.mov("r1", 0x100)                     # 只 BG0
    asm.str("r1", "r0")

    asm.lab("idle")
    asm.b("idle")
    asm.lab("power")
    asm.word(0x0203)
    asm.lab("palette")
    asm.word(0x001F7C00)
    asm.lab("tile_red")
    asm.word(0x11111111)
    asm.lab("one")
    asm.word(1)
    asm.lab("word_red")
    asm.word(0x00010001)
    return asm.build()[0]


def build(mode):
    arm9 = program(mode)
    o9 = 0x8000
    o7 = (o9 + len(arm9) + 0x1FF) & ~0x1FF
    used = o7 + len(IDLE)
    rom = bytearray(128 * 1024)
    rom[:12] = ("Y %s" % mode).encode()[:12].ljust(12, b"\0")
    rom[12:18] = (b"Y2M%s" % mode.upper()[:3].encode())
    struct.pack_into("<4I", rom, 0x20, o9, ARM9_RAM, ARM9_RAM, len(arm9))
    struct.pack_into("<4I", rom, 0x30, o7, ARM7_RAM, ARM7_RAM, len(IDLE))
    struct.pack_into("<2I", rom, 0x80, used, 0x200)
    struct.pack_into("<H", rom, 0x15C, crc16(rom[0xC0:0x15C]))
    struct.pack_into("<H", rom, 0x15E, crc16(rom[:0x15E]))
    rom[o9:o9 + len(arm9)] = arm9
    rom[o7:used] = IDLE
    return bytes(rom)


GROUND_TRUTH = {"red": 64, "blue": 49088}   # R1764: samples/nds-2d.nds 的 raw BGRA 实测


def raw_rgb_counts(p):
    """\u4e0d\u505a\u901a\u9053\u63a8\u65ad\uff1a\u76f4\u63a5\u6309 BMP \u7684 B,G,R \u5b57\u8282\u8ba1\u6570\u3002"""
    d = io.open(p, "rb").read()
    off = struct.unpack_from("<I", d, 10)[0]
    w = struct.unpack_from("<i", d, 18)[0]
    h = abs(struct.unpack_from("<i", d, 22)[0])
    bpp = struct.unpack_from("<H", d, 28)[0] // 8
    out = {}
    for y in range(h):
        row = off + y * ((w * bpp + 3) & ~3)
        for x in range(w):
            o = row + x * bpp
            k = (d[o + 2], d[o + 1], d[o])          # (R,G,B)
            out[k] = out.get(k, 0) + 1
    return out


def load_bmp(p):
    d = io.open(p, "rb").read()
    off = struct.unpack_from("<I", d, 10)[0]
    w = struct.unpack_from("<i", d, 18)[0]
    h = struct.unpack_from("<i", d, 22)[0]
    bpp = struct.unpack_from("<H", d, 28)[0]
    top = h < 0
    h = abs(h)
    stride = ((w * bpp // 8) + 3) & ~3
    px = []
    for y in range(h):
        row = off + (y if top else (h - 1 - y)) * stride
        for x in range(w):
            o = row + x * (bpp // 8)
            b, g, r = d[o], d[o + 1], d[o + 2]
            px.append(((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3))
    return w, h, px


def main():
    exe = os.path.join(REPO, "build", "hmds.exe")
    for mode in ("base", "fill", "fillprio", "both"):
        p = os.path.join(REPO, "build", "m2d-%s.nds" % mode)
        io.open(p, "wb").write(build(mode))
        shot = os.path.join(REPO, "build", "m2d-%s.bmp" % mode)
        r = subprocess.run([exe, "--play", os.path.relpath(p, REPO), "--play-frames", "3",
                            "--play-shot", os.path.relpath(shot, REPO)],
                           cwd=REPO, capture_output=True, timeout=300)
        if not os.path.exists(shot):
            print("%-9s rc=%d no shot" % (mode, r.returncode))
            continue
        rgb = raw_rgb_counts(shot)
        red = rgb.get((0xFF, 0, 0), 0)
        blue = rgb.get((0, 0, 0xFF), 0)
        green = rgb.get((0, 0xFF, 0), 0)
        zero = rgb.get((0, 0, 0), 0)
        mark = ""
        if mode == "base":
            ok = (red == GROUND_TRUTH["red"] and blue == GROUND_TRUTH["blue"])
            mark = "  <\u5730\u9762\u771f\u503c %s>" % ("OK" if ok else "MISMATCH")
        print("%-9s red=%5d green=%5d blue=%5d zero=%5d%s" % (mode, red, green, blue, zero, mark))


def check():
    """R1764: \u5730\u9762\u771f\u503c + \u53cc\u5c42\u6837\u4f8b\u8fbe\u6807\u3002"""
    exe = os.path.join(REPO, "build", "hmds.exe")
    if not os.path.exists(exe):
        print("FAIL: \u7f3a build/hmds.exe")
        return 1
    rom = os.path.join(REPO, "samples", "nds-2d-layers.nds")
    if not os.path.exists(rom):
        print("FAIL: \u7f3a samples/nds-2d-layers.nds")
        return 1
    shot = os.path.join(REPO, "build", "layers-check.bmp")
    r = subprocess.run([exe, "--play", os.path.relpath(rom, REPO), "--play-frames", "3",
                        "--play-shot", os.path.relpath(shot, REPO)],
                       cwd=REPO, capture_output=True, timeout=300)
    if not os.path.exists(shot):
        print("FAIL: \u672a\u751f\u6210\u622a\u56fe rc=%d" % r.returncode)
        return 1
    rgb = raw_rgb_counts(shot)
    red = rgb.get((0xFF, 0, 0), 0)
    green = rgb.get((0, 0xFF, 0), 0)
    # BG0 \u7ea2\u94fa\u53f3\u534a\u5c4f\u3001BG1 \u7eff\u8986\u76d6\u5de6\u534a\u5c4f\uff08\u5404 128x192 = 24576\uff09
    ok = (red == 24576 and green == 24576)
    print("%s: \u7ea2 %d / \u7eff %d\uff08\u671f\u671b 24576 / 24576\uff09" % ("OK" if ok else "FAIL", red, green))
    return 0 if ok else 1


if __name__ == "__main__":
    if "--check" in sys.argv:
        sys.exit(check())
    main()
