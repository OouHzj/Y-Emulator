# -*- coding: utf-8 -*-
"""R1714: \u6027\u80fd\u57fa\u7ebf\u5feb\u7167\uff08\u5e26\u5bb9\u5dee\uff09\u3002

\u6027\u80fd\u6570\u5b57\u5929\u751f\u6296\u52a8\uff0c\u4e0d\u80fd\u9010\u5b57\u6bd4\u5bf9\u3002\u8fd9\u91cc\u7684\u89c4\u5219\uff1a

    \u5f53\u524d ms  <=  \u57fa\u7ebf ms \u00d7 TOL      # \u53d8\u6162\u4e86\u5c31\u7ea2
    \u5f53\u524d ms  >=  \u57fa\u7ebf ms \u00f7 4        # \u5feb\u592a\u591a\u8bf4\u660e\u57fa\u7ebf\u8fc7\u65f6\uff0c\u53ea\u63d0\u9192\u4e0d\u7ea2

\u7528\u6cd5\uff1a
    python tools/perf_snapshot.py --write    # \u91cd\u5efa\u57fa\u7ebf\uff08\u5efa\u8bae\u5728\u7a7a\u95f2\u65f6\uff09
    python tools/perf_snapshot.py --check    # \u6821\u9a8c\u662f\u5426\u9000\u5316
"""
import io
import json
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")
PERF = os.path.join(REPO, "build", "perf.json")
OUT = os.path.join(REPO, "docs", "PERF_BASELINE.json")
TOL = 4.0


def measure():
    r = subprocess.run([EXE, "--perf-bench", "40"], cwd=REPO, capture_output=True, timeout=600)
    if r.returncode != 0:
        return None
    d = json.loads(io.open(PERF, encoding="utf-8").read())
    return {c["core"].strip(): round(float(c["ms"]), 3) for c in d.get("perCore", [])}


def main(argv):
    cur = measure()
    if cur is None:
        print("FAIL: --perf-bench \u5931\u8d25")
        return 1
    if "--write" in argv:
        io.open(OUT, "w", encoding="utf-8", newline="\n").write(
            json.dumps({"tol": TOL, "ms": cur}, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
        print("OK: \u5df2\u5199 %s\uff08%d \u4e2a\u6838\uff0c\u5bb9\u5dee \u00d7%.1f\uff09" % (OUT, len(cur), TOL))
        return 0
    if "--check" in argv:
        if not os.path.exists(OUT):
            print("FAIL: \u7f3a\u57fa\u7ebf")
            return 1
        base = json.loads(io.open(OUT, encoding="utf-8").read())
        bms = base["ms"]
        tol = float(base.get("tol", TOL))
        slow = []
        fast = []
        for k, v in bms.items():
            c = cur.get(k)
            if c is None:
                slow.append("%s \u7f3a\u6d4b" % k)
            elif c > v * tol:
                slow.append("%s %.3f > %.3f\u00d7%.1f" % (k, c, v, tol))
            elif c < v / 4.0:
                fast.append("%s %.3f (\u57fa\u7ebf %.3f)" % (k, c, v))
        if slow:
            print("FAIL: \u6027\u80fd\u9000\u5316 " + "; ".join(slow[:4]))
            return 1
        # R1716: \u5bb9\u5dee\u5fc5\u987b\u88ab\u6296\u52a8\u6570\u636e\u652f\u6301\uff08tol >= worst^2 * 1.2\uff09
        _jt = os.path.join(REPO, "docs", "PERF_JITTER.json")
        if os.path.exists(_jt):
            _j = json.loads(io.open(_jt, encoding="utf-8").read())
            _worst = float(_j.get("worst_ratio", 1.0))
            _need = (_worst ** 2) * 1.2
            if tol < _need:
                print("FAIL: \u5bb9\u5dee\u672a\u6821\u51c6 tol=%.1f < %.2f\uff08\u6296\u52a8\u6bd4 %.2f\uff09" % (tol, _need, _worst))
                return 1
        note = ("\uff1b\u5feb\u4e8e\u57fa\u7ebf 4 \u500d\uff1a" + ",".join(fast[:3])) if fast else ""
        print("OK: %d \u4e2a\u6838\u5747\u5728 \u00d7%.1f \u5bb9\u5dee\u5185%s" % (len(bms), tol, note))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
