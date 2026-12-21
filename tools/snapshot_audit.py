# -*- coding: utf-8 -*-
"""R1733: \u5feb\u7167\u91cd\u5efa\u5fc5\u987b\u89e3\u91ca\u539f\u56e0\u3002

\u5bf9\u6bcf\u4e2a**\u4fee\u6539**\u5feb\u7167\u6587\u4ef6\u7684\u63d0\u4ea4\uff08\u4e0d\u542b\u9996\u6b21\u521b\u5efa\uff09\uff0c
\u8981\u6c42\u5bf9\u5e94\u8f6e\u6b21\u7684\u62a5\u544a\u91cc\u51fa\u73b0 `\u5feb\u7167\u91cd\u5efa\u539f\u56e0\uff1a`\u3002
"""
import io
import os
import re
import subprocess
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FILES = ["docs/NDS_3D_PIXELS.json", "docs/NDS_3D_SEGMENTS.json"]
TOKEN = u"\u5feb\u7167\u91cd\u5efa\u539f\u56e0"
# R1735: \u539f\u56e0\u5fc5\u987b\u5f52\u5165\u4e94\u7c7b\u4e4b\u4e00
ENUM = [
    u"\u6539\u7f16\u8bd1\u5668",   # \u6362\u5de5\u5177\u94fe
    u"\u6539\u4f18\u5316",           # \u4f18\u5316\u7b49\u7ea7\u53d8\u5316
    u"\u6539\u6e32\u67d3",           # \u6e32\u67d3\u4ee3\u7801\u53d8\u5316
    u"\u6539\u6837\u4f8b",           # \u6837\u4f8b\u5185\u5bb9\u53d8\u5316
    u"\u6539\u5feb\u7167\u5b57\u6bb5",  # \u5feb\u7167\u5de5\u5177\u6269\u5c55\u5b57\u6bb5\uff08\u4e0d\u5f71\u54cd\u6e32\u67d3\uff09
]


def main():
    r = subprocess.run(["git", "log", "--format=%s", "--diff-filter=M", "--"] + FILES,
                       cwd=REPO, capture_output=True, timeout=120)
    subs = [(r.stdout or b"").decode("utf-8", "replace").splitlines()]
    bad = []
    checked = 0
    for line in subs[0]:
        m = re.match(r"R(\d+):", line.strip())
        if not m:
            continue
        n = int(m.group(1))
        checked += 1
        rep = os.path.join(REPO, "r%d" % n, "round%d_report.md" % n)
        if not os.path.exists(rep):
            bad.append("R%d \u7f3a\u62a5\u544a" % n)
            continue
        txt = io.open(rep, encoding="utf-8", errors="replace").read()
        if TOKEN not in txt:
            bad.append("R%d \u62a5\u544a\u672a\u5199\u300c%s\u300d" % (n, TOKEN))
            continue
        # R1735: \u53d6 TOKEN \u6240\u5728\u884c\uff0c\u8981\u6c42\u542b\u4e94\u7c7b\u5173\u952e\u8bcd\u4e4b\u4e00
        _line = [ln for ln in txt.splitlines() if TOKEN in ln]
        _line = _line[0] if _line else u""
        if not any(k in _line for k in ENUM):
            bad.append("R%d \u539f\u56e0\u672a\u5f52\u7c7b\uff08\u9700\u542b %s \u4e4b\u4e00\uff09"
                       % (n, u" / ".join(ENUM)))
    if bad:
        for b in bad[:6]:
            print("FAIL: " + b)
        return 1
    print("OK: %d \u6b21\u5feb\u7167\u4fee\u6539\u90fd\u6709\u539f\u56e0\u8bf4\u660e" % checked)
    return 0


if __name__ == "__main__":
    sys.exit(main())
