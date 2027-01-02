#!/usr/bin/env python3
"""
Y-Emulator Cross-Platform Non-Invasive HD Texture Pack Toolchain (GBA / SFC / PS1 / Retro).

Zero external dependencies (Python 3 stdlib only, built-in RGBA PNG encoder/decoder).
Supports packing, inspecting, extracting, and converting dumped 8x8 tile catalogs into
single-file `.yhdp` HD texture packs without ever modifying original game ROMs or saves.

Usage:
  python tools/retro_hd_pack.py dump-to-png <tiles_dump.bin> -o <out_dir>
  python tools/retro_hd_pack.py pack <tiles_png_dir> -o <pack.yhdp> --scale 2
  python tools/retro_hd_pack.py inspect <pack.yhdp>
  python tools/retro_hd_pack.py extract <pack.yhdp> -o <out_dir>
"""
import argparse
import json
from pathlib import Path
import struct
import sys
import zlib

YHDP_MAGIC = b"YHDP"
YHDP_VER = 1
YHDT_MAGIC = b"YHDT"


def _png_chunk(tag: bytes, payload: bytes) -> bytes:
    crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
    return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)


def write_png_rgba(path: Path, width: int, height: int, rgba: bytes) -> None:
    assert len(rgba) == width * height * 4
    rows = []
    stride = width * 4
    for y in range(height):
        rows.append(b"\x00" + rgba[y * stride : (y + 1) * stride])
    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    data = (
        b"\x89PNG\r\n\x1a\n"
        + _png_chunk(b"IHDR", ihdr)
        + _png_chunk(b"IDAT", zlib.compress(b"".join(rows), 6))
        + _png_chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def read_png_rgba(path: Path):
    raw = path.read_bytes()
    if raw[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError(f"{path}: invalid PNG signature")
    pos = 8
    width = height = bit_depth = color_type = 0
    idat = bytearray()
    plte = b""
    trns = b""
    while pos + 8 <= len(raw):
        length = struct.unpack_from(">I", raw, pos)[0]
        ctype = raw[pos + 4 : pos + 8]
        chunk = raw[pos + 8 : pos + 8 + length]
        pos += 12 + length
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", chunk)
            if comp != 0 or filt != 0 or interlace != 0 or bit_depth != 8:
                raise ValueError(f"{path}: unsupported PNG format (need non-interlaced 8-bit)")
        elif ctype == b"PLTE":
            plte = chunk
        elif ctype == b"tRNS":
            trns = chunk
        elif ctype == b"IDAT":
            idat.extend(chunk)
        elif ctype == b"IEND":
            break

    bpp_map = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}
    if color_type not in bpp_map:
        raise ValueError(f"{path}: unsupported color_type={color_type}")
    bpp = bpp_map[color_type]
    stride = width * bpp
    inflated = zlib.decompress(bytes(idat))
    if len(inflated) < height * (stride + 1):
        raise ValueError(f"{path}: truncated PNG pixel stream")

    prev = bytearray(stride)
    out = bytearray(width * height * 4)
    in_pos = 0
    for y in range(height):
        flt = inflated[in_pos]
        in_pos += 1
        cur = bytearray(inflated[in_pos : in_pos + stride])
        in_pos += stride
        if flt == 1:
            for i in range(bpp, stride):
                cur[i] = (cur[i] + cur[i - bpp]) & 0xFF
        elif flt == 2:
            for i in range(stride):
                cur[i] = (cur[i] + prev[i]) & 0xFF
        elif flt == 3:
            for i in range(stride):
                a = cur[i - bpp] if i >= bpp else 0
                cur[i] = (cur[i] + ((a + prev[i]) >> 1)) & 0xFF
        elif flt == 4:
            for i in range(stride):
                a = cur[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                cur[i] = (cur[i] + _paeth(a, b, c)) & 0xFF
        elif flt != 0:
            raise ValueError(f"{path}: unknown PNG filter {flt}")
        prev = cur

        row_base = y * width * 4
        if color_type == 6:
            out[row_base : row_base + width * 4] = cur
        elif color_type == 2:
            for x in range(width):
                out[row_base + x * 4 + 0] = cur[x * 3 + 0]
                out[row_base + x * 4 + 1] = cur[x * 3 + 1]
                out[row_base + x * 4 + 2] = cur[x * 3 + 2]
                out[row_base + x * 4 + 3] = 255
        elif color_type == 0:
            for x in range(width):
                v = cur[x]
                out[row_base + x * 4 : row_base + x * 4 + 4] = bytes((v, v, v, 255))
        elif color_type == 4:
            for x in range(width):
                v, a = cur[x * 2], cur[x * 2 + 1]
                out[row_base + x * 4 : row_base + x * 4 + 4] = bytes((v, v, v, a))
        elif color_type == 3:
            for x in range(width):
                idx = cur[x]
                r, g, b = plte[idx * 3 : idx * 3 + 3]
                a = trns[idx] if idx < len(trns) else 255
                out[row_base + x * 4 : row_base + x * 4 + 4] = bytes((r, g, b, a))
    return width, height, bytes(out)


def cmd_dump_to_png(args) -> int:
    raw = Path(args.dump).read_bytes()
    if len(raw) < 8 or raw[:4] != YHDT_MAGIC:
        print("[ERROR] Invalid tiles_dump.bin magic (expected YHDT)", file=sys.stderr)
        return 1
    count = struct.unpack_from("<I", raw, 4)[0]
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)
    off = 8
    manifest = []
    for _ in range(count):
        if off + 8 + 128 > len(raw):
            break
        h = struct.unpack_from("<Q", raw, off)[0]
        off += 8
        px565 = struct.unpack_from("<64H", raw, off)
        off += 128
        rgba = bytearray(64 * 4)
        for i, c in enumerate(px565):
            r = ((c >> 11) & 31) * 255 // 31
            g = ((c >> 5) & 63) * 255 // 63
            b = (c & 31) * 255 // 31
            rgba[i * 4 : i * 4 + 4] = bytes((r, g, b, 255))
        name = f"{h:016X}.png"
        write_png_rgba(out_dir / name, 8, 8, bytes(rgba))
        manifest.append(name)
    (out_dir / "manifest.json").write_text(json.dumps({"tiles": manifest}, indent=2), encoding="utf-8")
    print(f"[OK] Exported {len(manifest)} unique 8x8 tiles -> {out_dir}")
    return 0


def cmd_pack(args) -> int:
    src_dir = Path(args.tiles_dir)
    scale = int(args.scale)
    if scale not in (2, 3, 4):
        print("[ERROR] --scale must be 2, 3, or 4", file=sys.stderr)
        return 1
    expect_side = 8 * scale
    entries = []
    for p in sorted(src_dir.glob("*.png")):
        stem = p.stem.upper()
        if len(stem) != 16:
            print(f"[SKIP] {p.name}: filename stem must be 16-hex tile hash", file=sys.stderr)
            continue
        try:
            h = int(stem, 16)
        except ValueError:
            print(f"[SKIP] {p.name}: invalid hex hash", file=sys.stderr)
            continue
        w, ht, rgba = read_png_rgba(p)
        if w != expect_side or ht != expect_side:
            print(f"[ERROR] {p.name}: expected {expect_side}x{expect_side}, got {w}x{ht}", file=sys.stderr)
            return 1
        has_alpha = 1 if any(rgba[i] < 255 for i in range(3, len(rgba), 4)) else 0
        entries.append((h, has_alpha, rgba))

    out_path = Path(args.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    buf = bytearray()
    buf.extend(YHDP_MAGIC)
    buf.extend(struct.pack("<III", YHDP_VER, scale, len(entries)))
    for h, has_alpha, rgba in entries:
        buf.extend(struct.pack("<QBBBB", h, has_alpha, 0, 0, 0))
        buf.extend(rgba)
    out_path.write_bytes(bytes(buf))
    print(f"[OK] Packed {len(entries)} tiles ({expect_side}x{expect_side}, {scale}x) -> {out_path} ({len(buf)} bytes)")
    return 0


def cmd_inspect(args) -> int:
    raw = Path(args.pack).read_bytes()
    if len(raw) < 16 or raw[:4] != YHDP_MAGIC:
        print("[ERROR] Invalid .yhdp magic", file=sys.stderr)
        return 1
    ver, scale, count = struct.unpack_from("<III", raw, 4)
    side = 8 * scale
    entry_sz = 12 + side * side * 4
    expected = 16 + count * entry_sz
    ok = (ver == YHDP_VER and scale in (2, 3, 4) and len(raw) == expected)
    print(f"YHDP v{ver} | scale={scale}x ({side}x{side}) | tiles={count} | bytes={len(raw)} | valid={ok}")
    return 0 if ok else 1


def cmd_extract(args) -> int:
    raw = Path(args.pack).read_bytes()
    if len(raw) < 16 or raw[:4] != YHDP_MAGIC:
        print("[ERROR] Invalid .yhdp magic", file=sys.stderr)
        return 1
    ver, scale, count = struct.unpack_from("<III", raw, 4)
    side = 8 * scale
    pix_sz = side * side * 4
    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)
    off = 16
    for _ in range(count):
        h = struct.unpack_from("<Q", raw, off)[0]
        rgba = raw[off + 12 : off + 12 + pix_sz]
        off += 12 + pix_sz
        write_png_rgba(out_dir / f"{h:016X}.png", side, side, rgba)
    print(f"[OK] Extracted {count} HD tiles ({side}x{side}) -> {out_dir}")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Y-Emulator Retro HD Texture Pack Toolchain (.yhdp)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_d = sub.add_parser("dump-to-png", help="Convert tiles_dump.bin to editable 8x8 PNGs")
    p_d.add_argument("dump")
    p_d.add_argument("-o", "--out", required=True)
    p_d.set_defaults(func=cmd_dump_to_png)

    p_p = sub.add_parser("pack", help="Pack <16-hex>.png tiles into a single .yhdp archive")
    p_p.add_argument("tiles_dir")
    p_p.add_argument("-o", "--out", required=True)
    p_p.add_argument("--scale", type=int, default=2, choices=(2, 3, 4))
    p_p.set_defaults(func=cmd_pack)

    p_i = sub.add_parser("inspect", help="Verify and inspect a .yhdp pack")
    p_i.add_argument("pack")
    p_i.set_defaults(func=cmd_inspect)

    p_e = sub.add_parser("extract", help="Extract a .yhdp pack back into RGBA PNGs")
    p_e.add_argument("pack")
    p_e.add_argument("-o", "--out", required=True)
    p_e.set_defaults(func=cmd_extract)

    args = ap.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
