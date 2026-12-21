#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""gen_tiles.py —— 生成 MD 演示用 8x8 tile 素材（R953）

输出 src/core/md_tiles_gen.h：16 个 tile × 8 行 × 4 字节（4 个位平面），
图案是可肉眼辨认的形状（实心/棋盘/斜纹/边框/十字/点阵/箭头/半格）。

用法：
    python tools/gen_tiles.py
"""
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "core", "md_tiles_gen.h")


def rows_for(kind):
    """返回 8 个字节，每个字节是该行的像素掩码（bit7 = 最左像素）。"""
    out = []
    for y in range(8):
        b = 0
        for x in range(8):
            on = False
            if kind == 0:                      # 实心
                on = True
            elif kind == 1:                    # 棋盘
                on = ((x + y) & 1) == 0
            elif kind == 2:                    # 斜纹
                on = ((x - y) & 7) < 2
            elif kind == 3:                    # 边框
                on = x in (0, 7) or y in (0, 7)
            elif kind == 4:                    # 十字
                on = x == 3 or x == 4 or y == 3 or y == 4
            elif kind == 5:                    # 点阵
                on = (x % 4 == 0) and (y % 4 == 0)
            elif kind == 6:                    # 上三角
                on = abs(x - 3) <= y // 2
            elif kind == 7:                    # 左半
                on = x < 4
            elif kind == 8:                    # 下三角
                on = abs(x - 3) <= (7 - y) // 2
            elif kind == 9:                    # 竖条
                on = x % 2 == 0
            elif kind == 10:                   # 横条
                on = y % 2 == 0
            elif kind == 11:                   # 右半
                on = x >= 4
            elif kind == 12:                   # 圆环近似
                d = (x - 3.5) ** 2 + (y - 3.5) ** 2
                on = 4.0 <= d <= 9.0
            elif kind == 13:                   # 对角交叉
                on = (x == y) or (x + y == 7)
            elif kind == 14:                   # 中心方块
                on = 2 <= x <= 5 and 2 <= y <= 5
            else:                              # 棋盘反相
                on = ((x + y) & 1) == 1
            if on:
                b |= 1 << (7 - x)
        out.append(b)
    return out


def main():
    lines = [
        "// 由 tools/gen_tiles.py 生成，请勿手改（R953）",
        "#pragma once",
        "",
        "// 16 个 8x8 tile，每个 tile = 8 行 x 4 字节（4 个位平面，行内 1 字节/平面）",
        "static const unsigned char kMdTileData[16][8][4] = {",
    ]
    names = ["实心", "棋盘", "斜纹", "边框", "十字", "点阵", "上三角", "左半",
             "下三角", "竖条", "横条", "右半", "圆环", "对角交叉", "中心方块", "棋盘反相"]
    for t in range(16):
        rows = rows_for(t)
        lines.append("    {   // %d = %s" % (t, names[t]))
        for y, m in enumerate(rows):
            # 4 个位平面都放同一掩码 → 色号 15（便于观察）
            lines.append("        { 0x%02X, 0x%02X, 0x%02X, 0x%02X }," % (m, m, m, m))
        lines.append("    },")
    lines.append("};")
    lines.append("")
    with open(OUT, "w", encoding="utf-8", newline="") as fh:
        fh.write("\n".join(lines))
    print("已生成", OUT)
    return 0


def write_sfc():
    """R957: SFC 2bpp 平面格式 —— 每个 tile 16 字节（plane0 8 行 + plane1 8 行）。"""
    out = os.path.join(ROOT, "src", "core", "sfc_tiles_gen.h")
    names = ["实心", "棋盘", "斜纹", "边框", "十字", "点阵",
             "上三角", "左半", "下三角", "竖条",
             "横条", "右半", "圆环", "对角交叉",
             "中心方块", "棋盘反相"]
    lines = [
        "// 由 tools/gen_tiles.py --planar sfc 生成，请勿手改（R957）",
        "#pragma once",
        "",
        "// 16 个 8x8 tile，每个 16 字节 = plane0(8 行) + plane1(8 行)，2bpp",
        "static const unsigned char kSfcTileData[16][16] = {",
    ]
    for t in range(16):
        rows = rows_for(t)
        lines.append("    {   // %d = %s" % (t, names[t]))
        lines.append("        " + ", ".join("0x%02X" % m for m in rows) + ",")
        lines.append("        " + ", ".join("0x00" for _ in range(8)) + ",")
        lines.append("    },")
    lines.append("};")
    lines.append("")
    with open(out, "w", encoding="utf-8", newline="") as fh:
        fh.write("\n".join(lines))
    print("已生成", out)
    return 0


if __name__ == "__main__":
    if "--planar" in sys.argv and "sfc" in sys.argv:
        sys.exit(write_sfc())
    sys.exit(main())
