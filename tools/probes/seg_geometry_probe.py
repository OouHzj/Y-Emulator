# -*- coding: utf-8 -*-
"""R1688: `nds-3d-seg` \u7684\u6309\u6bb5\u51e0\u4f55\u9a8c\u8bc1\uff08\u4e09\u89d2\u5f62\u6bb5 + strip \u6bb5\uff09\u3002

\u4e0e mix \u4e0d\u540c\uff1a\u7b2c\u4e8c\u6bb5\u8d70 **strip**\uff08primType=2\uff0c5 \u9876\u70b9\uff09\uff0c\u4e0d\u662f\u56db\u8fb9\u5f62\u3002
\u65ad\u8a00\uff1aA \u7eff\u4e0d\u53d8\uff1bB \u84dd \u00d71.95\u20132.05\uff1bC \u589e\u91cf\u5f52\u56e0\u3002
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import struct
import subprocess

W, H = 256, 192
EXE = _os.path.join(paths.BUILD, "hmds.exe")
ROM = "samples/nds-3d-seg.nds"
GREEN, BLUE = 0x03E0, 0x7C00


def run(env_extra, dump):
    e = dict(_os.environ)
    if env_extra:
        e.update(env_extra)
    return subprocess.run([EXE, "--play", ROM, "--play-frames", "1", "--play-hash", "--play-dump3d", dump],
                          cwd=paths.REPO, capture_output=True, timeout=300, env=e)


def load(p):
    d = io.open(p, "rb").read()
    return list(struct.unpack("<%dH" % (W * H), d[:W * H * 2]))


def counts(px):
    return sum(1 for v in px if v == GREEN), sum(1 for v in px if v == BLUE)


def main():
    d1r, d2r = "build/seg_imm.bin", "build/seg_ret.bin"
    r1 = run(None, d1r)
    r2 = run({"Y_NDS3D_RETAINED": "1"}, d2r)
    if r1.returncode or r2.returncode:
        print("FAIL: rc %d/%d" % (r1.returncode, r2.returncode))
        return 1
    g1, b1 = counts(load(_os.path.join(paths.REPO, d1r)))
    g2, b2 = counts(load(_os.path.join(paths.REPO, d2r)))
    bad = []
    if g1 != g2:
        bad.append("green %d != %d" % (g1, g2))
    if b1 <= 0:
        bad.append("blue_imm=%d" % b1)
    else:
        ratio = b2 / float(b1)
        if not (1.90 <= ratio <= 2.10):
            bad.append("blue ratio=%.3f" % ratio)
    if (g2 + b2) - (g1 + b1) != b2 - b1:
        bad.append("total delta != blue delta")
    # \u53cd\u4f8b\uff1a\u628a\u7b2c\u4e8c\u6bb5\uff08\u84dd\uff09\u5168\u6e05\u96f6\uff0c\u5fc5\u987b\u88ab\u62d2\u7edd
    px = load(_os.path.join(paths.REPO, d2r))
    nob = [0 if v == BLUE else v for v in px]
    g3, b3 = counts(nob)
    if b3 != 0 or (g3 + b3) - (g1 + b1) == 0:
        bad.append("selftest: \u6e05\u96f6\u7b2c\u4e8c\u6bb5\u540e\u589e\u91cf\u4ecd\u4e3a 0\uff0c\u672a\u88ab\u62d2\u7edd")
    if bad:
        print("FAIL: " + "; ".join(bad))
        return 1
    print("OK: green %d==%d, blue %d->%d (x%.2f), delta=%d" % (g1, g2, b1, b2, b2 / float(b1), b2 - b1))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
