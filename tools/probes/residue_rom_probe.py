# -*- coding: utf-8 -*-
"""R1700: \u6b8b\u6599\u77e9\u9635\u2014\u2014\u5feb\u7167\u5bf9\u6bd4\u7248\uff08\u671f\u671b\u6765\u81ea docs/NDS_3D_SEGMENTS.json\uff09\u3002

\u5feb\u7167\u7531 `python tools/nds_3d_segments.py --write` \u4ece cmd_stream() \u751f\u6210\u3002
\u672c\u63a2\u9488\u53ea\u505a\u4e00\u4ef6\u4e8b\uff1a\u5f53\u524d\u751f\u6210\u5668\u4ea7\u51fa\u7684\u6bb5\u77e9\u9635 == \u5feb\u7167\u3002
"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io
import json

TOOLS = _os.path.join(paths.REPO, "tools")
if TOOLS not in _sys.path:
    _sys.path.insert(0, TOOLS)
import mk_nds_3d_rom as M

SNAP = _os.path.join(paths.DOCS, "NDS_3D_SEGMENTS.json")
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


def main():
    if not _os.path.exists(SNAP):
        print("FAIL: \u7f3a\u5feb\u7167 %s\uff08\u8bf7\u8dd1 python tools/nds_3d_segments.py --write\uff09" % SNAP)
        return 1
    want = json.loads(io.open(SNAP, encoding="utf-8").read())
    keys = [k for k in _os.environ if k.startswith("Y_NDS3D_")]
    for k in keys:
        del _os.environ[k]
    bad = []
    for name in MODES:
        _os.environ["Y_NDS3D_" + name] = "1"
        try:
            got = segments(M.cmd_stream())
        finally:
            del _os.environ["Y_NDS3D_" + name]
        if got != want.get(name):
            bad.append("%s: got %s snap %s" % (name, got, want.get(name)))
    if bad:
        for b in bad:
            print("FAIL: " + b)
        return 1
    print("OK: %d \u4e2a\u6a21\u5f0f\u7684\u547d\u4ee4\u6d41\u6bb5\u6570\u4e0e\u5feb\u7167\u4e00\u81f4" % len(MODES))
    return 0


if __name__ == "__main__":
    _sys.exit(main())
