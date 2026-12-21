# -*- coding: utf-8 -*-
"""R1684: `nds-3d-fan` \u7684\u51e0\u4f55\u9a8c\u8bc1\uff08primType=3\uff0c6 \u9876\u70b9 \u2192 4 \u4e2a\u4e09\u89d2\u5f62\uff09\u3002

\u534a\u5706\u5f62\uff08\u516d\u8fb9\u5f62\u4e00\u534a\uff09\u7684\u7406\u8bba\u503c\uff1a
  - \u5bbd\u9ad8\u6bd4 = 2 \u4e16\u754c\u5355\u4f4d \u00d7 \u89c6\u53e3 4:3 \u2192 \u5c4f\u5e55 ~2.67\uff1b
  - fill = 4 \u4e2a 45\u00b0 \u6247\u5f62\u4e09\u89d2\u5f62 / bbox \u2248 0.707\uff08\u5149\u6805\u5316\uff09\uff1b
  - \u4fdd\u7559/\u5373\u65f6 \u9762\u79ef\u6bd4 \u2248 2.5\uff08\u5373\u65f6\u53ea\u753b 2 \u4e2a\uff0c\u4e14\u7b2c 2 \u4e2a\u662f\u8fb9\u7f18\u7ec6\u6761\uff09\u3002
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import struct
import subprocess

W, H = 256, 192
EXE = _os.path.join(paths.BUILD, "hmds.exe")
ROM = "samples/nds-3d-fan.nds"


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


def judge(st):
    if st is None:
        return False, ["\u7a7a\u5e27"]
    bad = []
    if not (0.66 <= st["fill"] <= 0.79):
        bad.append("fill=%.3f" % st["fill"])
    aspect = st["bw"] / float(st["bh"])
    if not (2.50 <= aspect <= 2.85):
        bad.append("aspect=%.3f" % aspect)
    return (not bad), bad


def main():
    d1r, d2r = "build/fng_imm.bin", "build/fng_ret.bin"
    r1 = run(None, d1r)
    r2 = run({"Y_NDS3D_RETAINED": "1"}, d2r)
    if r1.returncode or r2.returncode:
        print("FAIL: rc %d/%d" % (r1.returncode, r2.returncode))
        return 1
    a = stats(load(_os.path.join(paths.REPO, d1r)))
    b = stats(load(_os.path.join(paths.REPO, d2r)))
    ok, why = judge(b)
    if not ok:
        print("FAIL: fan retained " + "; ".join(why))
        return 1
    if a is None:
        print("FAIL: fan immediate \u7a7a")
        return 1
    ratio = b["n"] / float(a["n"])
    if not (2.30 <= ratio <= 2.80):
        print("FAIL: fan area ratio=%.3f" % ratio)
        return 1
    # \u53cd\u4f8b\u81ea\u68c0\uff1a\u4e0b\u534a\u5c4f\u6e05\u96f6\u5fc5\u987b\u88ab\u62d2\u7edd
    px = load(_os.path.join(paths.REPO, d2r))
    _ys = [k // W for k in range(W * H) if px[k] != 0]
    _mid = (min(_ys) + max(_ys)) // 2 if _ys else H // 2
    half = [px[k] if (k // W) <= _mid else 0 for k in range(W * H)]   # R1684: \u6309\u5185\u5bb9 bbox \u53d6\u4e0a\u534a
    ok2, why2 = judge(stats(half))
    if ok2:
        print("FAIL: \u53cd\u4f8b\u81ea\u68c0\u5931\u8d25\uff08\u4e0b\u534a\u6e05\u96f6\u7684 fan \u901a\u8fc7\u4e86\u5224\u636e\uff09")
        return 1
    print("OK: fan immediate n=%d fill=%.2f / retained n=%d fill=%.2f aspect=%.2f ratio=%.2f / selftest rejected(%s)" % (
        a["n"], a["fill"], b["n"], b["fill"], b["bw"] / float(b["bh"]), ratio, why2[0]))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
