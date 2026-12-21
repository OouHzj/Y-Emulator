# -*- coding: utf-8 -*-
"""R1716: \u6027\u80fd\u6296\u52a8\u5b9e\u6d4b\uff08\u8fde\u8dd1 N \u6b21\uff09\u3002

    python tools/perf_jitter.py --write [N]   # \u9ed8\u8ba4 5 \u6b21
"""
import io
import json
import os
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")
PERF = os.path.join(REPO, "build", "perf.json")
OUT = os.path.join(REPO, "docs", "PERF_JITTER.json")
DOC = os.path.join(REPO, "docs", "PERF_BASELINE.md")
B, E = "<!-- PERF-JITTER-BEGIN -->", "<!-- PERF-JITTER-END -->"


def table(data):
    rows = [u"| \u6838 | min ms | max ms | \u6296\u52a8\u6bd4 |", u"|---|---|---|---|"]
    items = sorted(data["cores"].items(), key=lambda kv: -kv[1]["ratio"])
    for k, v in items:
        rows.append(u"| `%s` | %.3f | %.3f | **%.2f** |" % (k, v["min"], v["max"], v["ratio"]))
    return "\n".join(rows) + "\n"


def main(argv):
    n = 5
    for a in argv:
        if a.isdigit():
            n = int(a)
    runs = []
    for _ in range(n):
        r = subprocess.run([EXE, "--perf-bench", "40"], cwd=REPO, capture_output=True, timeout=600)
        if r.returncode != 0:
            print("FAIL: --perf-bench \u5931\u8d25")
            return 1
        d = json.loads(io.open(PERF, encoding="utf-8").read())
        runs.append({c["core"].strip(): float(c["ms"]) for c in d["perCore"]})
    cores = {}
    for k in sorted(runs[0]):
        vals = [r[k] for r in runs if k in r]
        lo, hi = min(vals), max(vals)
        cores[k] = {"min": round(lo, 3), "max": round(hi, 3), "ratio": round(hi / lo, 2) if lo else 0.0}
    worst = max(v["ratio"] for v in cores.values())
    # R1716: \u4fdd\u7559\u5386\u53f2\uff0cworst_ratio \u53d6\u5386\u53f2\u6700\u5927\u503c\uff08\u5355\u6b21\u91c7\u6837\u4f1a\u4f4e\u4f30\uff09
    hist = []
    if os.path.exists(OUT):
        try:
            old_d = json.loads(io.open(OUT, encoding="utf-8").read())
            hist = list(old_d.get("history", []))
            hist.append(float(old_d.get("worst_ratio", 0.0)))
        except Exception:
            hist = []
    hist = [h for h in hist if h > 0] + [round(worst, 2)]
    worst_all = max(hist)
    _rnd = 0
    try:
        _rr = io.open(os.path.join(REPO, "docs", "ROUNDS.md"), encoding="utf-8", errors="replace").read()
        _ms = [int(m) for m in __import__("re").findall(r"^## R(\d+)\n", _rr, __import__("re").M)]
        _rnd = max(_ms) if _ms else 0
    except Exception:
        _rnd = 0
    data = {"runs": n, "round": _rnd, "worst_ratio": round(worst_all, 2),
            "history": [round(h, 2) for h in hist], "cores": cores}
    io.open(OUT, "w", encoding="utf-8", newline="\n").write(
        json.dumps(data, ensure_ascii=False, indent=2, sort_keys=True) + "\n")
    doc = io.open(DOC, encoding="utf-8").read()
    if B in doc and E in doc:
        doc = doc[:doc.index(B) + len(B)] + "\n" + table(data) + "\n" + doc[doc.index(E):]
        io.open(DOC, "w", encoding="utf-8", newline="\n").write(doc)
        print("OK: %d \u6b21\u5b9e\u6d4b\uff0c\u672c\u6b21 %.2f\uff0c\u5386\u53f2\u6700\u5927 %.2f\uff1b\u5df2\u5199 %s \u5e76\u66f4\u65b0\u6587\u6863" % (n, worst, worst_all, OUT))
    else:
        print("OK: %d \u6b21\u5b9e\u6d4b\uff0c\u6700\u5dee\u6296\u52a8\u6bd4 %.2f\uff08\u6587\u6863\u7f3a\u6807\u8bb0\uff0c\u672a\u66f4\u65b0\uff09" % (n, worst))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
