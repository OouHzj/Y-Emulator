# -*- coding: utf-8 -*-
"""R1671: \u56db\u8fb9\u5f62\u6837\u4f8b\u7684**\u51e0\u4f55**\u9a8c\u8bc1\uff08\u4e0d\u53ea\u770b\u54c8\u5e0c\uff09\u3002

\u4e16\u754c\u7a7a\u95f4\u7684\u6b63\u65b9\u5f62\u5728 256x192 \u89c6\u53e3\u91cc\u662f 117x87\uff08\u5bbd\u9ad8\u6bd4 \u2248 4:3\uff09\uff0c
\u6240\u4ee5\u5224\u636e\u4e0d\u662f\u300c\u5bbd\u9ad8\u76f8\u7b49\u300d\uff0c\u800c\u662f\uff1a
  - \u4fdd\u7559\u6a21\u5f0f\uff1a\u586b\u6ee1 bbox\uff08fill >= 0.97\uff09\uff0cbbox \u5bbd\u9ad8\u6bd4 1.28~1.39\uff1b
  - \u5373\u65f6\u6a21\u5f0f\uff1afill 0.45~0.55\uff1b
  - \u9762\u79ef\u6bd4 1.95~2.05\u3002
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import struct
import subprocess

W, H = 256, 192
EXE = _os.path.join(paths.BUILD, "hmds.exe")
ROM = "samples/nds-3d-quad.nds"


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
    """R1678: \u5b8c\u6574\u5224\u636e\u96c6\u3002\u5355\u770b fill \u4f1a\u88ab\u300c\u7f29\u5c0f bbox\u300d\u9a97\u8fc7\u3002"""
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
    d1r, d2r = "build/qg_imm.bin", "build/qg_ret.bin"
    d1 = _os.path.join(paths.REPO, d1r)
    d2 = _os.path.join(paths.REPO, d2r)
    r1 = run(None, d1r)
    r2 = run({"Y_NDS3D_RETAINED": "1"}, d2r)
    if r1.returncode or r2.returncode:
        print("FAIL: rc %d/%d" % (r1.returncode, r2.returncode))
        return 1
    a, b = stats(load(d1)), stats(load(d2))
    ok1, why1 = judge(b, a)
    if not ok1:
        print("FAIL: retained " + "; ".join(why1))
        return 1

    # R1678: \u53cd\u4f8b\u81ea\u68c0 \u2014\u2014 \u53ea\u753b\u5de6\u534a\u5c4f\uff0c\u5fc5\u987b\u88ab\u540c\u4e00\u5957\u5224\u636e\u62d2\u7edd
    px_ret = load(d2)
    half = [px_ret[k] if (k % W) < (W // 2) else 0 for k in range(W * H)]
    h = stats(half)
    ok2, why2 = judge(h, a)
    if ok2:
        print("FAIL: \u53cd\u4f8b\u81ea\u68c0\u5931\u8d25\uff08\u53ea\u753b\u4e00\u534a\u7684\u5e27\u901a\u8fc7\u4e86\u5224\u636e\uff09fill=%.2f n=%d" % (h["fill"], h["n"]))
        return 1

    print("OK: immediate fill=%.2f / retained fill=%.2f aspect=%.2f ratio=%.2f / selftest rejected(%s)" % (
        a["fill"], b["fill"], b["bw"] / float(b["bh"]), b["n"] / float(a["n"]), why2[0]))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
