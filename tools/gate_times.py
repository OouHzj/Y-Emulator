# -*- coding: utf-8 -*-
"""R1744: \u8bb0\u5f55\u8d35\u95f8\u95e8\u8017\u65f6\u3002

    python tools/gate_times.py --write   # \u9010\u4e2a\u5355\u8dd1\u5e76\u8ba1\u65f6
    python tools/gate_times.py --show    # \u6309\u8017\u65f6\u6392\u5e8f\u6253\u5370

\u4e3a\u4ec0\u4e48\u53ea\u8ba1\u8fd9\u51e0\u4e2a\uff1a\u5b83\u4eec\u662f\u300c\u91cd\u8dd1\u5168\u90e8\u8003\u5377/\u5168\u90e8\u6837\u4f8b\u300d\u7684\u95f8\u95e8\uff0c
\u5176\u4f59\u95f8\u95e8\u57fa\u672c\u90fd\u662f\u79d2\u7ea7\u4ee5\u4e0b\u3002
"""
import io
import json
import os
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(REPO, "build", "gate_times.json")
GATES = ["exam-counts-fresh", "nds-3d-pixels-fresh", "render-determinism", "perf-baseline-tol"]


def main(argv):
    reg = os.path.join(REPO, "tools", "regress.py")
    if "--write" in argv:
        data = {}
        for g in GATES:
            t0 = time.time()
            r = subprocess.run([sys.executable, "-I", reg, "--only", g], cwd=REPO,
                               capture_output=True, timeout=3600)
            data[g] = round(time.time() - t0, 1)
            print("%-22s %6.1fs rc=%d" % (g, data[g], r.returncode))
        total = round(sum(data.values()), 1)
        io.open(OUT, "w", encoding="utf-8", newline="\n").write(
            json.dumps({"gates": data, "total": total}, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
        print("OK: \u5df2\u5199 %s\uff08\u5408\u8ba1 %.1fs\uff09" % (OUT, total))
        return 0
    if "--show" in argv:
        if not os.path.exists(OUT):
            print("FAIL: \u7f3a %s\uff0c\u5148\u8dd1 --write" % OUT)
            return 1
        d = json.loads(io.open(OUT, encoding="utf-8").read())
        for k, v in sorted(d["gates"].items(), key=lambda kv: -kv[1]):
            print("%-22s %6.1fs" % (k, v))
        print("\u5408\u8ba1 %.1fs" % d["total"])
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
