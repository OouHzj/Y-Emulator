# -*- coding: utf-8 -*-
"""R1700: \u4ece cmd_stream() \u751f\u6210\u6bb5\u77e9\u9635\u5feb\u7167\uff08docs/NDS_3D_SEGMENTS.json\uff09\u3002

\u7528\u6cd5\uff1a
    python tools/nds_3d_segments.py --write   # \u91cd\u65b0\u751f\u6210\u5feb\u7167
    python tools/nds_3d_segments.py --check   # \u6821\u9a8c\u5feb\u7167\u662f\u5426\u4e0e\u751f\u6210\u5668\u4e00\u81f4
"""
import io
import json
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, "tools"))
import mk_nds_3d_rom as M

OUT = os.path.join(REPO, "docs", "NDS_3D_SEGMENTS.json")
MODES = ["QUAD", "STRIP", "FAN", "MIX", "SEG", "QUADSEG"]


def segments(stream):
    out = []
    cur = None
    for op, params in stream:
        if op == M.GE_BEGIN_VTXS:
            cur = [params[0], 0]
            out.append(cur)
        elif op == M.GE_VTX_16 and cur is not None:
            cur[1] += 1
        elif op == M.GE_END_VTXS:
            cur = None
    return out


def snapshot():
    data = {}
    keys = [k for k in os.environ if k.startswith("Y_NDS3D_")]
    for k in keys:
        del os.environ[k]
    for name in MODES:
        os.environ["Y_NDS3D_" + name] = "1"
        try:
            data[name] = segments(M.cmd_stream())
        finally:
            del os.environ["Y_NDS3D_" + name]
    return data


def main(argv):
    data = snapshot()
    if "--write" in argv:
        io.open(OUT, "w", encoding="utf-8", newline="\n").write(
            json.dumps(data, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
        print("OK: \u5df2\u5199 %s\uff08%d \u4e2a\u6a21\u5f0f\uff09" % (OUT, len(data)))
        return 0
    if "--check" in argv:
        if not os.path.exists(OUT):
            print("FAIL: \u7f3a\u5feb\u7167 %s" % OUT)
            return 1
        old = json.loads(io.open(OUT, encoding="utf-8").read())
        if old != data:
            print("FAIL: \u5feb\u7167\u4e0e\u751f\u6210\u5668\u4e0d\u4e00\u81f4\uff0c\u8bf7\u8dd1 --write \u5e76\u5ba1\u67e5 diff")
            return 1
        print("OK: \u5feb\u7167\u4e0e\u751f\u6210\u5668\u4e00\u81f4\uff08%d \u4e2a\u6a21\u5f0f\uff09" % len(data))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
