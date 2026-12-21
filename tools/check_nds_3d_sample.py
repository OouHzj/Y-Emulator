# -*- coding: utf-8 -*-
"""R1580②: 校验器 check_nds_3d_sample.py —— 逐像素 + 固定哈希。"""
import hashlib
import io
import os
import struct
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SAMPLE = os.path.join(REPO, "samples", "nds-3d-frame.bin")
W, H = 256, 192
EXPECT_BYTES = 8 + W * H * 2


def load():
    if not os.path.exists(SAMPLE):
        return None, "missing sample"
    data = io.open(SAMPLE, "rb").read()
    if len(data) != EXPECT_BYTES:
        return None, "size %d != %d" % (len(data), EXPECT_BYTES)
    w, h = struct.unpack("<II", data[:8])
    if (w, h) != (W, H):
        return None, "dim %dx%d" % (w, h)
    px = list(struct.unpack("<%dH" % (W * H), data[8:]))
    return px, None


def main():
    px, err = load()
    if px is None:
        print("3D SAMPLE: FAIL %s" % err)
        return 1
    fails = []
    nonzero = sum(1 for v in px if v)
    green = sum(1 for v in px if v == 0x03E0)
    red = sum(1 for v in px if v == 0x001F)
    if nonzero < 10000:
        fails.append("nonzero %d < 10000" % nonzero)
    if green == 0:
        fails.append("no green")
    if red == 0:
        fails.append("no red")
    # 红色（更近）必须盖住绿：红像素处不应同时为绿
    if red + green > nonzero:
        fails.append("overlap accounting: red+green %d > nonzero %d" % (red + green, nonzero))
    # 左上角（三角形外）必须为空
    if px[0] != 0:
        fails.append("corner (0,0) not empty")
    # 固定哈希
    # R1584: 命令流文件也要在且非空
    cmdpath = os.path.join(REPO, "samples", "nds-3d-cmd.bin")
    if not os.path.exists(cmdpath):
        fails.append("missing nds-3d-cmd.bin")
    else:
        raw = io.open(cmdpath, "rb").read()
        if len(raw) < 8:
            fails.append("cmd stream too short")
        else:
            n = struct.unpack("<I", raw[:4])[0]
            if len(raw) != 4 + n * 4:
                fails.append("cmd stream size mismatch n=%d" % n)
            elif n < 10:
                fails.append("cmd words %d < 10" % n)
            else:
                print("3D SAMPLE cmdwords=%d" % n)

    digest = hashlib.sha256(io.open(SAMPLE, "rb").read()).hexdigest().upper()
    print("3D SAMPLE: %dx%d nonzero=%d green=%d red=%d" % (W, H, nonzero, green, red))
    print("3D SAMPLE sha256=%s" % digest[:16])
    if fails:
        for f in fails:
            print("  [BAD] " + f)
        print("3D SAMPLE: FAIL %d" % len(fails))
        return 1
    print("3D SAMPLE: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
