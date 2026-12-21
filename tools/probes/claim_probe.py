# -*- coding: utf-8 -*-
"""tools/claim_probe.py —— FEATURES.md 的「口径公式」行必须与实测统计一致（R1451）

**不自己重数功能行**：`check_docs.features_stat()` 已经数过（且 docs-check 会比对
「当前统计」表）。本工具只补它**没查**的那一处：文件末尾那句手写的公式
`可用率 = (OK + 0.5×部分) / 总项 = (95 + 8.5) / 113 = 91.6%`。

R1451 实测：这句写的是 95/8.5/91.6%，而表格是 97/15/92.5% —— **陈旧两年没被发现**。
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
sys.path.insert(0, os.path.join(REPO, "tools", "probes"))

DOC = os.path.join(REPO, "docs", "FEATURES.md")


def probe():
    import check_docs
    st = check_docs.features_stat()
    text = io.open(DOC, encoding="utf-8", errors="replace").read()

    m = re.search(r"\(\s*(\d+)\s*\+\s*([\d.]+)\s*\)\s*/\s*(\d+)", text)
    problems = []
    if not m:
        problems.append(u"\u672a\u627e\u5230\u53e3\u5f84\u516c\u5f0f")
    else:
        f_ok, f_half, f_tot = int(m.group(1)), float(m.group(2)), int(m.group(3))
        if f_ok != st["ok"]:
            problems.append(u"\u516c\u5f0f OK %d \u2260 \u5b9e\u6d4b %d" % (f_ok, st["ok"]))
        if abs(f_half - st["part"] * 0.5) > 1e-9:
            problems.append(u"\u516c\u5f0f\u90e8\u5206 %.1f \u2260 \u5b9e\u6d4b %d/2=%.1f"
                            % (f_half, st["part"], st["part"] * 0.5))
        if f_tot != st["tot"]:
            problems.append(u"\u516c\u5f0f\u603b\u9879 %d \u2260 \u5b9e\u6d4b %d" % (f_tot, st["tot"]))
        want = round((st["ok"] + 0.5 * st["part"]) / st["tot"] * 100, 1)
        pm = re.search(r"=\s*([\d.]+)%", text)
        if pm and abs(float(pm.group(1)) - want) > 0.05:
            problems.append(u"\u516c\u5f0f\u7ed3\u679c %s%% \u2260 \u5b9e\u6d4b %.1f%%" % (pm.group(1), want))

    ok = not problems
    detail = u"FEATURES \u53e3\u5f84\u516c\u5f0f\u6838\u5bf9\uff1a\u5b9e\u6d4b OK %d/\u90e8\u5206 %d/\u7f3a %d \u00b7 \u95ee\u9898 %d" % (
        st["ok"], st["part"], st["miss"], len(problems))
    return ok, detail, problems, st


def run():
    ok, detail, _p, _s = probe()
    return (ok, detail)


def main():
    ok, detail, problems, st = probe()
    print(detail)
    for p in problems:
        print("  [BAD] " + p)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
