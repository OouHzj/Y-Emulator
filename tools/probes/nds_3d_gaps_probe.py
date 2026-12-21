# -*- coding: utf-8 -*-
"""tools/probes/nds_3d_gaps_probe.py —— NDS_3D.md 缺口清单必须可验收（R1563）。

规则：
  1) 必须存在「## 2. 缺口清单」小节；
  2) 至少 5 条数据行；
  3) 每行必须有非空的「最小验收判据」列（倒数第 2 列）与非空「计划轮次」。
"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "NDS_3D.md")


def probe():
    if not os.path.exists(DOC):
        return False, u"NDS_3D.md \u4e0d\u5b58\u5728", []
    t = io.open(DOC, encoding="utf-8", errors="replace").read()
    i = t.find(u"## 2. \u7f3a\u53e3\u6e05\u5355")
    if i < 0:
        return False, u"\u627e\u4e0d\u5230\u7f3a\u53e3\u6e05\u5355\u5c0f\u8282", []
    j = t.find(u"\n## ", i + 5)
    seg = t[i: j if j > 0 else len(t)]
    rows = []
    for ln in seg.split("\n"):
        s = ln.strip()
        if not s.startswith("|"):
            continue
        cells = [c.strip() for c in s.strip("|").split("|")]
        if len(cells) < 5:
            continue
        if set(cells[0]) <= set("-: "):
            continue
        if cells[0] in (u"#", u"\u5e8f\u53f7"):
            continue
        rows.append(cells)
    bad = []
    if len(rows) < 7:
        bad.append(u"\u7f3a\u53e3\u6761\u6570 %d\uff08\u81f3\u5c11 7\uff09" % len(rows))
    for r in rows:
        if not r[-2]:
            bad.append(u"%s \u7f3a\u300c\u6700\u5c0f\u9a8c\u6536\u5224\u636e\u300d" % r[0][:12])
        if not r[-1]:
            bad.append(u"%s \u7f3a\u300c\u8ba1\u5212\u8f6e\u6b21\u300d" % r[0][:12])
    ok = not bad
    return ok, u"NDS_3D \u7f3a\u53e3\uff1a%d \u6761 \u00b7 \u95ee\u9898 %d" % (len(rows), len(bad)), bad


def _verdict_check(t):
    """R1596: §3 判定口径必须与实测一致。"""
    bad = []
    i = t.find(u"## 3. \u5224\u5b9a\u53e3\u5f84")
    if i < 0:
        return [u"找不到§3 判定口径"]
    j = t.find(u"\n## ", i + 5)
    seg = t[i: j if j > 0 else len(t)]
    # 1) 考卷数
    m = re.search(r"\*\*(\d+) \u6761\*\*", seg)
    doc_n = int(m.group(1)) if m else -1
    exe = os.path.join(paths.BUILD, "hmds.exe")
    real_n = -1
    if os.path.exists(exe):
        try:
            r = subprocess.run([exe, "--nds-3d-exam"], cwd=paths.REPO,
                               capture_output=True, timeout=180)
            out = r.stdout.decode("utf-8", "replace")
            m2 = re.search(r"PASS (\d+) / FAIL", out)
            if m2:
                real_n = int(m2.group(1))
        except Exception:
            pass
    if doc_n > 0 and real_n > 0 and doc_n != real_n:
        bad.append(u"§3 考卷数 文档 %d ≠ 实测 %d" % (doc_n, real_n))
    # 2) 有样例
    if u"samples/nds-3d.nds" not in seg:
        bad.append(u"§3 「有样例」未引用 samples/nds-3d.nds")
    # 3) 旧结论残留
    for stale in (u"脚手架（1/4）", u"脚手架（3/4）"):
        if stale in seg:
            bad.append(u"§3 残留旧结论：" + stale)
    return bad


def run():
    ok, d, _b = probe()
    if ok:
        t = io.open(DOC, encoding="utf-8", errors="replace").read()
        vb = _verdict_check(t)
        if vb:
            ok = False
            d = d + u" · §3 判定问题 %d" % len(vb)
            _b = vb
            print(d)
            for x in vb:
                print("  [BAD] " + x)
            return (False, d)
    return (ok, d)


def main():
    ok, d = run()          # R1596: 走 run()，否则 §3 检查永不执行
    _ok2, _d2, bad = probe()
    print(d)
    for b in bad:
        print("  [BAD] " + b)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
