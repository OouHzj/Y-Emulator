# -*- coding: utf-8 -*-
"""R1683: `nds-3d-strip` \u7684\u51e0\u4f55\u9a8c\u8bc1\uff08primType=2\uff0c5 \u9876\u70b9\uff09\u3002

\u5f53\u524d\u5b9e\u6d4b\uff1a\u5373\u65f6 5191\u50cf\u7d20 fill=0.510\uff1b\u4fdd\u7559 10179\u50cf\u7d20 fill=1.000\u3002
\u65ad\u8a00\u4e0e quad \u76f8\u540c\uff08\u540c\u4e00\u4e2a\u6b63\u65b9\u5f62\uff09\uff0c\u4f46\u8def\u5f84\u4e0d\u540c\uff1a\u8fd9\u91cc\u8d70\u7684\u662f strip\u3002
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import struct
import subprocess

W, H = 256, 192
EXE = _os.path.join(paths.BUILD, "hmds.exe")
ROM = "samples/nds-3d-strip.nds"


def run(env_extra, dump):
    e = dict(_os.environ)
    if env_extra:
        e.update(env_extra)
    return subprocess.run([EXE, "--play", ROM, "--play-frames", "1", "--play-hash", "--play-dump3d", dump],
                          cwd=paths.REPO, capture_output=True, timeout=300, env=e)


def load(p):
    d = io.open(p, "rb").read()
    return list(struct.unpack("<%dH" % (W * H), d[:W * H * 2]))


def stats(px):
    pts = [(i % W, i // W) for i in range(W * H) if px[i] != 0]
    if not pts:
        return None
    xs = [q[0] for q in pts]; ys = [q[1] for q in pts]
    bw = max(xs) - min(xs) + 1; bh = max(ys) - min(ys) + 1
    return dict(n=len(pts), bw=bw, bh=bh, fill=len(pts) / float(bw * bh))


def judge(st, base):
    if st is None or base is None or base["n"] <= 0:
        return False, ["\u7a7a\u5e27"]
    bad = []
    if st["fill"] < 0.97:
        bad.append("fill=%.3f" % st["fill"])
    aspect = st["bw"] / float(st["bh"])
    if not (1.28 <= aspect <= 1.39):
        bad.append("aspect=%.3f" % aspect)
    ratio = st["n"] / float(base["n"])
    if not (1.95 <= ratio <= 2.05):
        bad.append("area ratio=%.3f" % ratio)
    return (not bad), bad


def main():
    d1r, d2r = "build/stg_imm.bin", "build/stg_ret.bin"
    r1 = run(None, d1r)
    r2 = run({"Y_NDS3D_RETAINED": "1"}, d2r)
    if r1.returncode or r2.returncode:
        print("FAIL: rc %d/%d" % (r1.returncode, r2.returncode))
        return 1
    a = stats(load(_os.path.join(paths.REPO, d1r)))
    b = stats(load(_os.path.join(paths.REPO, d2r)))
    ok, why = judge(b, a)
    if not ok:
        print("FAIL: strip retained " + "; ".join(why))
        return 1
    # R1683: \u53cd\u4f8b\u81ea\u68c0 \u2014\u2014 \u53ea\u753b\u5de6\u534a\u5c4f\u5fc5\u987b\u88ab\u62d2\u7edd
    px = load(_os.path.join(paths.REPO, d2r))
    half = [px[k] if (k % W) < (W // 2) else 0 for k in range(W * H)]
    ok2, why2 = judge(stats(half), a)
    if ok2:
        print("FAIL: \u53cd\u4f8b\u81ea\u68c0\u5931\u8d25\uff08\u53ea\u753b\u4e00\u534a\u7684 strip \u901a\u8fc7\u4e86\u5224\u636e\uff09")
        return 1
    print("OK: strip immediate fill=%.2f / retained fill=%.2f ratio=%.2f / selftest rejected(%s)" % (
        a["fill"], b["fill"], b["n"] / float(a["n"]), why2[0]))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
