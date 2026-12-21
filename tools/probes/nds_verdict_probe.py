# -*- coding: utf-8 -*-
"""tools/probes/nds_verdict_probe.py —— NDS_2D_VERDICT.md 的「有样例」必须与现实一致（R1540）。

规则：文档里「有样例」那一行若写 ❌，则仓库内不得存在 samples/*.nds；
      若写 ✅，则必须至少存在一个 samples/*.nds。
目的：等 R1544 真的产出样例后，这条闸门会强制判定文档同步更新，防止"判定过期"。
"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "NDS_2D_VERDICT.md")


def any_sample():
    d = os.path.join(paths.REPO, "samples")
    if not os.path.isdir(d):
        return []
    out = []
    for f in os.listdir(d):
        if f.lower().endswith(".nds"):
            out.append(os.path.join(d, f))
    return out


def probe():
    if not os.path.exists(DOC):
        return False, u"NDS_2D_VERDICT.md \u4e0d\u5b58\u5728", []
    t = io.open(DOC, encoding="utf-8", errors="replace").read()
    m = re.search(r"\|\s*\*\*\u6709\u6837\u4f8b\*\*\s*\|([^|]*)\|", t)
    if not m:
        return False, u"\u627e\u4e0d\u5230\u300c\u6709\u6837\u4f8b\u300d\u884c", []
    cell = m.group(1)
    says_ok = (u"\u2705" in cell)
    samples = any_sample()
    bad = []
    if says_ok and not samples:
        bad.append(u"\u6587\u6863\u5199\u2705\u4f46\u6ca1\u6709 samples/*.nds")
    if (not says_ok) and samples:
        bad.append(u"\u5df2\u6709 %d \u4e2a\u6837\u4f8b\u4f46\u6587\u6863\u4ecd\u5199\u2753" % len(samples))
    # R1556: 判定文档声称的断言数必须等于实测
    doc_n = None
    k = t.find(u"## R1556 复判")
    seg = t[k:] if k >= 0 else t
    _ms = re.findall(r"(\d+)\s*条通过", seg)
    m2 = _ms[-1] if _ms else None
    if m2:
        doc_n = int(m2)
    real_n = None
    try:
        exe = os.path.join(paths.BUILD, "hmds.exe")
        if os.path.exists(exe):
            out = subprocess.run([exe, "--nds-render-exam"], cwd=paths.REPO,
                                 capture_output=True, timeout=180).stdout.decode("utf-8", "replace")
            m3 = re.search(r"PASS (\d+) / FAIL (\d+)", out)
            if m3:
                real_n = int(m3.group(1))
    except Exception:
        real_n = None
    if doc_n is not None and real_n is not None and doc_n != real_n:
        bad.append(u"判定写 %d 条，实测 %d 条" % (doc_n, real_n))

    ok = not bad
    return ok, u"NDS 判定一致性：样例%s · %d 个 · 断言 %s/%s · 问题 %d" % (
        u"✅" if says_ok else u"❌", len(samples),
        (u"-" if doc_n is None else str(doc_n)), (u"-" if real_n is None else str(real_n)),
        len(bad)), bad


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
