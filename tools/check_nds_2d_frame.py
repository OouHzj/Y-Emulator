"""Check the two LCDs in a BMP written by hmds --shot or --play-shot."""
import argparse
from pathlib import Path
import struct


def check_frame(image, *, tile_x=0):
    if len(image) < 54 or image[:2] != b"BM":
        raise ValueError("missing BMP header")
    offset, dib_size, width, height, planes, depth, compression = struct.unpack_from(
        "<IIiiHHI", image, 10
    )
    if (dib_size, width, abs(height), planes, compression) != (40, 256, 384, 1, 0):
        raise ValueError("expected a 256 x 384 uncompressed BMP")
    if depth not in (24, 32):
        raise ValueError(f"unsupported BMP depth {depth}")
    step = depth // 8
    stride = (width * step + 3) & ~3
    if offset < 54 or len(image) < offset + stride * abs(height):
        raise ValueError("incomplete BMP pixel data")
    for y in range(abs(height)):
        file_y = y if height < 0 else abs(height) - 1 - y
        row = offset + file_y * stride
        for x in range(width):
            expected = (0, 0, 0) if y < 192 else (0, 0, 255)
            if 192 <= y < 200 and tile_x <= x < tile_x + 8:
                expected = (255, 0, 0)
            start = row + x * step
            b, g, r = image[start:start + 3]
            if (r, g, b) != expected:
                raise ValueError(f"pixel ({x},{y}): RGB {(r, g, b)}, expected {expected}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bmp", type=Path)
    try:
        check_frame(parser.parse_args().bmp.read_bytes())
    except (OSError, ValueError) as error:
        parser.exit(1, f"FAIL: {error}\n")
    print("OK: 98304 pixels; top black, bottom 8x8 red on blue")


if __name__ == "__main__":
    main()
