# -*- coding: utf-8 -*-
"""tools/probes/nds3d_doc_probe.py —— NDS_3D.md 的「考卷 N 条」必须等于实跑（R1570）。"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "NDS_3D.md")
EXE = os.path.join(paths.BUILD, "hmds.exe")


def probe():
    if not os.path.exists(DOC):
        return False, u"NDS_3D.md \u4e0d\u5b58\u5728", []
    t = io.open(DOC, encoding="utf-8", errors="replace").read()
    m = re.search(r"\u8003\u5377\s*(\d+)\s*\u6761", t)
    if not m:
        return False, u"\u6587\u6863\u91cc\u627e\u4e0d\u5230\u300c\u8003\u5377 N \u6761\u300d", []
    doc_n = int(m.group(1))
    real = None
    try:
        out = subprocess.run([EXE, "--nds-3d-exam"], cwd=paths.REPO,
                             capture_output=True, timeout=180).stdout.decode("utf-8", "replace")
        mm = re.search(r"PASS (\d+) / FAIL (\d+)", out)
        if mm:
            real = int(mm.group(1))
    except Exception:
        real = None
    bad = []
    if real is None:
        bad.append(u"\u8003\u5377\u8f93\u51fa\u4e0d\u53ef\u89e3\u6790")
    elif doc_n != real:
        bad.append(u"\u6587\u6863\u5199 %d \u6761\uff0c\u5b9e\u6d4b %d \u6761" % (doc_n, real))
    ok = not bad
    return ok, u"NDS_3D \u65ad\u8a00\u6570\uff1a\u6587\u6863 %d \u00b7 \u5b9e\u6d4b %s \u00b7 \u95ee\u9898 %d" % (
        doc_n, "-" if real is None else str(real), len(bad)), bad


def run():
    ok, d, _b = probe()
    return (ok, d)


def main():
    ok, d, bad = probe()
    print(d)
    for b in bad:
        print("  [BAD] " + b)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
