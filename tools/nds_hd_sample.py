"""生成独立的 NDS 高清图块测试数据。只写入新键，不读取或修改 ROM。

用法：python tools/nds_hd_sample.py <目录> <ROM指纹> <图块键> --pattern border --scale 6
两个标识均为 16 位十六进制数。新增图块时使用同一个目录和 ROM 指纹。
"""
import os
import sys

# 避免命中同目录的 tools/inspect.py，导致 argparse 加载标准库时失败。
if __name__ == "__main__":
    tools_dir = os.path.dirname(os.path.abspath(__file__))
    sys.path[:] = [p for p in sys.path if os.path.abspath(p) != tools_dir]

import argparse
import re
import struct
import zlib
from pathlib import Path


def hex_id(value):
    if not re.fullmatch(r"[0-9a-fA-F]{16}", value):
        raise argparse.ArgumentTypeError("需要 16 位十六进制标识")
    return value.upper()


def pixel(x, y, size, pattern):
    # 三种自制测试信号分别检查相位与翻转、透明与混色、精细笔画。
    if pattern == "tile":
        if x < size // 3 and y < size // 4:
            return (255, 192, 32, 255)
        if (x + 2 * y) % 8 == 0:
            return (29, 83, 86, 255)
        return (32, 183, 147, 255)
    if pattern == "border":
        edge = min(x, y, size - 1 - x, size - 1 - y)
        if edge == 0:
            return (241, 249, 255, 255)
        if edge <= size // 8:
            return (44, 136, 210, 128)
        return (0, 0, 0, 0)
    # 几何笔画「日」，无字体文件依赖。
    x1, x2, y1, y2 = size // 5, size * 4 // 5, size // 8, size * 7 // 8
    if x1 <= x <= x2 and y1 <= y <= y2 and (x in (x1, x2) or y in (y1, size // 2, y2)):
        return (255, 255, 255, 255)
    return (0, 0, 0, 0)


def make_png(scale, pattern):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    size = 8 * scale
    rows = bytearray()
    for y in range(size):
        rows.append(0)
        for x in range(size):
            rows.extend(pixel(x, y, size, pattern))
    header = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) +
            chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("directory", type=Path)
    ap.add_argument("rom", type=hex_id)
    ap.add_argument("key", type=hex_id)
    ap.add_argument("--pattern", choices=("tile", "border", "glyph"), default="tile")
    ap.add_argument("--scale", type=int, choices=range(2, 7), default=6)
    args = ap.parse_args()
    root = args.directory / args.rom
    manifest = root / "tiles.txt"
    target = root / (args.key + ".png")
    for path in (root, manifest, target):
        if path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction()):
            ap.error(f"拒绝链接路径 {path}")
    root.mkdir(parents=True, exist_ok=True)
    old = b""
    if manifest.exists():
        if not manifest.is_file() or manifest.stat().st_size > 256 * 18:
            ap.error("清单类型或长度错误")
        old = manifest.read_bytes()
        if not re.fullmatch(rb"(?:[0-9A-Fa-f]{16}\r?\n)*[0-9A-Fa-f]{16}(?:\r?\n)?", old):
            ap.error("已有清单格式错误")
    keys = old.upper().splitlines()
    if args.key.encode("ascii") in keys or len(keys) != len(set(keys)) or len(keys) >= 256:
        ap.error("清单含重复键或已满")
    if target.exists():
        ap.error("已存在同名文件，未覆盖")
    with target.open("xb") as output:
        output.write(make_png(args.scale, args.pattern))
    with manifest.open("ab") as out:
        if old and not old.endswith(b"\n"):
            out.write(b"\n")
        out.write(args.key.encode("ascii") + b"\n")
    print(f"{target} ({args.scale * 8} x {args.scale * 8}, RGBA8, {args.pattern})")


if __name__ == "__main__":
    main()
