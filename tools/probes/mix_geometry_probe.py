# -*- coding: utf-8 -*-
"""R1673: `nds-3d-mix` \u7684**\u6309\u6bb5**\u51e0\u4f55\u9a8c\u8bc1\u3002

\u6837\u4f8b\u4e24\u6bb5\uff1a\u7eff\u4e09\u89d2\u5f62\uff080x03E0\uff09+ \u84dd\u56db\u8fb9\u5f62\uff080x7C00\uff09\u3002
\u65ad\u8a00\uff1a
  1) \u7eff\u50cf\u7d20\u6570**\u4e24\u79cd\u6a21\u5f0f\u76f8\u7b49**\uff08\u4e09\u89d2\u5f62\u6bb5\u4e0d\u53d7\u6a21\u5f0f\u5f71\u54cd\uff09\uff1b
  2) \u84dd\u50cf\u7d20\u6570 \u4fdd\u7559/\u5373\u65f6 \u2248 2\uff1b
  3) \u603b\u589e\u91cf == \u84dd\u589e\u91cf\uff08\u591a\u51fa\u6765\u7684\u50cf\u7d20\u5168\u6765\u81ea\u7b2c\u4e8c\u6bb5\uff09\u3002
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import struct
import subprocess

W, H = 256, 192
EXE = _os.path.join(paths.BUILD, "hmds.exe")
ROM = "samples/nds-3d-mix.nds"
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
    g = sum(1 for v in px if v == GREEN)
    b = sum(1 for v in px if v == BLUE)
    return g, b


def main():
    d1r, d2r = "build/mg_imm.bin", "build/mg_ret.bin"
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
        if not (1.95 <= ratio <= 2.05):
            bad.append("blue ratio=%.3f" % ratio)
    if (g2 + b2) - (g1 + b1) != b2 - b1:
        bad.append("total delta != blue delta")
    if bad:
        print("FAIL: " + "; ".join(bad))
        return 1
    print("OK: green %d==%d, blue %d->%d (x%.2f), delta=%d" % (g1, g2, b1, b2, b2 / float(b1), b2 - b1))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
