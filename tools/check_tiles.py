#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""check_tiles.py —— 校验 tools/gen_tiles.py 的产物（R953）

检查项：
  1) 文件存在且含 16 个 tile；
  2) 每个 tile 8 行 x 4 字节；
  3) 16 个 tile 的图案**两两不同**（否则"素材"退化成同一个方块）；
  4) 抽查两个可肉眼判定的形状：tile 3 边框（角上亮、中心暗）、tile 14 中心方块。

用法：python tools/check_tiles.py
"""
import os
import re
import sys

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HDR = os.path.join(ROOT, "src", "core", "md_tiles_gen.h")

ROW = re.compile(r"\{\s*0x([0-9A-Fa-f]{2}),\s*0x([0-9A-Fa-f]{2}),"
                 r"\s*0x([0-9A-Fa-f]{2}),\s*0x([0-9A-Fa-f]{2})\s*\}")


def main():
    if not os.path.exists(HDR):
        print("FAIL: 缺少 %s，先跑 python tools/gen_tiles.py" % HDR)
        return 1
    with open(HDR, "r", encoding="utf-8", errors="replace") as fh:
        text = fh.read()

    rows = ROW.findall(text)
    if len(rows) != 128:                       # 16 tile x 8 行
        print("FAIL: 行数 %d，应为 128" % len(rows))
        return 1

    tiles = []
    for t in range(16):
        block = rows[t * 8:(t + 1) * 8]
        # 四个位平面应当相同（生成器就是这么写的），取第 0 个作图案
        for r in block:
            if len(set(r)) != 1:
                print("FAIL: tile %d 的位平面不一致 %s" % (t, r))
                return 1
        tiles.append(tuple(int(r[0], 16) for r in block))

    uniq = len(set(tiles))
    if uniq != 16:
        print("FAIL: 只有 %d 个不同图案，应为 16" % uniq)
        return 1

    # tile 3 = 边框：第 0 行全亮、中心行只有两端亮
    border = tiles[3]
    if border[0] != 0xFF or border[4] != 0x81:
        print("FAIL: tile 3 边框形状不符 first=%02X mid=%02X" % (border[0], border[4]))
        return 1

    # tile 14 = 中心方块：中心行 0x3C（bit2..5）
    center = tiles[14]
    if center[4] != 0x3C or center[0] != 0x00:
        print("FAIL: tile 14 中心方块不符 first=%02X mid=%02X" % (center[0], center[4]))
        return 1

    # 非全同：至少有一个 tile 既不是全 0 也不是全 1
    if not any(0 < sum(1 for b in t if b) < 8 for t in tiles):
        print("FAIL: 所有 tile 都是纯色")
        return 1

    # R957: SFC 2bpp 平面产物同样要校验
    sfc = os.path.join(ROOT, "src", "core", "sfc_tiles_gen.h")
    if not os.path.exists(sfc):
        print("FAIL: 缺少 %s，先跑 python tools/gen_tiles.py --planar sfc" % sfc)
        return 1
    with open(sfc, "r", encoding="utf-8", errors="replace") as fh:
        stext = fh.read()
    ROW8 = re.compile(r"^\s*((?:0x[0-9A-Fa-f]{2},\s*){7}0x[0-9A-Fa-f]{2}),\s*$", re.M)
    rows8 = ROW8.findall(stext)
    if len(rows8) != 32:                       # 16 tile x 2 行
        print("FAIL: SFC 行数 %d，应为 32" % len(rows8))
        return 1
    sfc_tiles = []
    for t in range(16):
        p0 = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", rows8[t * 2])]
        p1 = [int(v, 16) for v in re.findall(r"0x([0-9A-Fa-f]{2})", rows8[t * 2 + 1])]
        if len(p0) != 8 or len(p1) != 8:
            print("FAIL: SFC tile %d 行列数不对 %d/%d" % (t, len(p0), len(p1)))
            return 1
        if any(p1):
            print("FAIL: SFC tile %d 的 plane1 应全 0" % t)
            return 1
        sfc_tiles.append(tuple(p0))
    if len(set(sfc_tiles)) != 16:
        print("FAIL: SFC 只有 %d 个不同图案，应为 16" % len(set(sfc_tiles)))
        return 1
    if sfc_tiles[3][0] != 0xFF or sfc_tiles[3][4] != 0x81:
        print("FAIL: SFC tile 3 边框形状不符")
        return 1

    print("OK: 16 tile x 8 行 x 4 平面，图案两两不同，边框/中心方块形状正确；"
          "SFC 2bpp 16 tile 亦通过（32 行、图案两两不同）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
