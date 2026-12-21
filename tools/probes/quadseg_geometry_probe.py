# -*- coding: utf-8 -*-
"""R1691: \u56db\u6bb5\u6837\u4f8b\u7684\u51e0\u4f55\u9a8c\u8bc1\uff08\u4e09\u89d2/quad/strip/fan\uff09\u3002

\u65ad\u8a00\uff1a
  1) \u7eff\uff08\u4e09\u89d2\u5f62\u6bb5\uff09\u4e24\u79cd\u6a21\u5f0f\u76f8\u7b49\uff1b
  2) \u4fdd\u7559\u6a21\u5f0f\uff1a\u84dd/\u7ea2/\u9ec4\u4e09\u4e2a\u77e9\u5f62\u50cf\u7d20\u6570\u76f8\u7b49\uff08\u540c\u5c3a\u5bf8\uff09\uff1b
  3) \u5373\u65f6\u6a21\u5f0f\uff1a\u84dd\u8272 bbox \u53f3\u8fb9\u754c\u8d8a\u8fc7\u81ea\u5df1\u7684\u533a\u57df\uff08\u8de8\u6bb5\u6c61\u67d3\uff09\uff0c\u800c\u4fdd\u7559\u6a21\u5f0f\u4e0d\u8d8a\u754c\u3002
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import struct
import subprocess

W, H = 256, 192
EXE = _os.path.join(paths.BUILD, "hmds.exe")
ROM = "samples/nds-3d-quadseg.nds"
COLORS = {"green": 0x03E0, "blue": 0x7C00, "red": 0x001F, "yellow": 0x03FF}


def run(env_extra, dump):
    e = dict(_os.environ)
    if env_extra:
        e.update(env_extra)
    return subprocess.run([EXE, "--play", ROM, "--play-frames", "1", "--play-hash", "--play-dump3d", dump],
                          cwd=paths.REPO, capture_output=True, timeout=300, env=e)


def load(p):
    d = io.open(p, "rb").read()
    return list(struct.unpack("<%dH" % (W * H), d[:W * H * 2]))


def stats(px, color):
    pts = [(i % W, i // W) for i in range(W * H) if px[i] == color]
    if not pts:
        return None
    xs = [q[0] for q in pts]
    ys = [q[1] for q in pts]
    return dict(n=len(pts), x0=min(xs), x1=max(xs), y0=min(ys), y1=max(ys))


def main():
    d1r, d2r = "build/qs_imm.bin", "build/qs_ret.bin"
    r1 = run(None, d1r)
    r2 = run({"Y_NDS3D_RETAINED": "1"}, d2r)
    if r1.returncode or r2.returncode:
        print("FAIL: rc %d/%d" % (r1.returncode, r2.returncode))
        return 1
    pi = load(_os.path.join(paths.REPO, d1r))
    pr = load(_os.path.join(paths.REPO, d2r))
    si = {k: stats(pi, v) for k, v in COLORS.items()}
    sr = {k: stats(pr, v) for k, v in COLORS.items()}
    bad = []
    for k in COLORS:
        if not si.get(k) or not sr.get(k):
            bad.append("%s \u7f3a\u8272" % k)
    if bad:
        print("FAIL: " + "; ".join(bad))
        return 1
    # 1) \u7eff\u76f8\u7b49
    if si["green"]["n"] != sr["green"]["n"]:
        bad.append("green %d != %d" % (si["green"]["n"], sr["green"]["n"]))
    # 2) \u4fdd\u7559\u4e09\u4e2a\u77e9\u5f62\u540c\u5c3a\u5bf8
    ns = [sr[k]["n"] for k in ("blue", "red", "yellow")]
    if max(ns) - min(ns) > 5:
        bad.append("retained rect sizes %s" % ns)
    # 3) \u5373\u65f6\u8de8\u6bb5\uff1a\u84dd\u8272\u53f3\u8fb9\u754c\u8d8a\u754c\uff0c\u4fdd\u7559\u4e0d\u8d8a\u754c
    if si["blue"]["x1"] <= si["red"]["x0"]:
        bad.append("\u5373\u65f6\u6a21\u5f0f\u672a\u89c1\u8de8\u6bb5\u6c61\u67d3\uff08blue x1=%d, red x0=%d\uff09" % (si["blue"]["x1"], si["red"]["x0"]))
    if sr["blue"]["x1"] >= sr["red"]["x0"]:
        bad.append("\u4fdd\u7559\u6a21\u5f0f\u4e5f\u8de8\u6bb5\uff08blue x1=%d, red x0=%d\uff09" % (sr["blue"]["x1"], sr["red"]["x0"]))
    if bad:
        print("FAIL: " + "; ".join(bad))
        return 1
    print("OK: green %d==%d; retained blue/red/yellow=%s; immediate blue x1=%d > red x0=%d (cross-segment), retained blue x1=%d < red x0=%d" % (
        si["green"]["n"], sr["green"]["n"], ns, si["blue"]["x1"], si["red"]["x0"], sr["blue"]["x1"], sr["red"]["x0"]))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
