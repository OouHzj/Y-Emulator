# -*- coding: utf-8 -*-
"""tools/probes/nds_render_doc_probe.py —— NDS_RENDER.md 的断言条数必须等于实测（R1514）。

文档 §7 末尾写「合计 60 条，全绿」。本闸门实跑 `--nds-render-exam`，
用 `PASS n / FAIL m` 的 n 与文档里的「合计 N 条」比对。
"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "NDS_RENDER.md")
EXE = os.path.join(paths.BUILD, "hmds.exe")


def probe():
    if not os.path.exists(DOC):
        return False, u"NDS_RENDER.md \u4e0d\u5b58\u5728", []
    txt = io.open(DOC, encoding="utf-8", errors="replace").read()
    m = re.search(r"\u5408\u8ba1\s*(\d+)\s*\u6761", txt)
    if not m:
        return False, u"\u6587\u6863\u91cc\u627e\u4e0d\u5230\u300c\u5408\u8ba1 N \u6761\u300d", []
    doc_n = int(m.group(1))
    try:
        x = subprocess.run([EXE, "--nds-render-exam"], cwd=paths.REPO,
                           capture_output=True, timeout=180)
    except Exception as e:
        return False, u"\u8dd1\u8003\u5377\u5931\u8d25: %s" % e, []
    real = None
    for ln in (x.stdout or b"").decode("utf-8", "replace").split("\n"):
        mm = re.search(r"PASS (\d+) / FAIL (\d+)", ln)
        if mm:
            real = int(mm.group(1))
    if real is None:
        return False, u"\u8003\u5377\u8f93\u51fa\u4e0d\u53ef\u89e3\u6790", []
    bad = []
    if doc_n != real:
        bad.append(u"\u6587\u6863\u5199 %d \u6761\uff0c\u5b9e\u6d4b %d \u6761" % (doc_n, real))
    ok = not bad
    return ok, u"NDS_RENDER \u65ad\u8a00\u6570\uff1a\u6587\u6863 %d \u00b7 \u5b9e\u6d4b %d \u00b7 \u95ee\u9898 %d" % (doc_n, real, len(bad)), bad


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
