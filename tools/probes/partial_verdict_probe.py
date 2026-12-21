# -*- coding: utf-8 -*-
"""R1462: `tools/probes/partial_verdict_probe.py` —— PS1「⚠️ 部分」评估表的裁决自洽。

`check_partial_review.py` 已检查：裁决合法、已补要有 T 编号、待补要有目标轮次、
与 PSX_STATUS 交叉一致。**它没检查两件事**：
  1) 「已补 R1132」里的轮次是否 **≤ 当前轮**（不能声称补在未来）；
  2) 「不补」的理由是否**具体**（≥ 15 字），不能只写"不补"。
"""
import io
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "PSX_PARTIAL_REVIEW.md")
STATE = os.path.join(paths.DOCS, "STATE.md")


def current_round():
    t = io.open(STATE, encoding="utf-8", errors="replace").read()
    m = re.search(r"^## 当前[（(]\s*R(\d+)\b", t, re.M)
    if m:
        return int(m.group(1))
    m = re.search(r"R(\d{3,4})\s*\u7ed3\u675f", t)
    if m:
        return int(m.group(1))
    m = re.search(r"R(\d{3,4})", t)
    return int(m.group(1)) if m else 0


def probe():
    cur = current_round()
    bad = []
    rows = 0
    for ln in io.open(DOC, encoding="utf-8", errors="replace").read().split("\n"):
        if not ln.startswith("|"):
            continue
        cells = [c.strip() for c in ln.strip().strip("|").split("|")]
        if len(cells) < 3:
            continue
        verdict = cells[1]
        if verdict not in (u"**\u5df2\u8865**", u"**\u4e0d\u8865**", u"**\u5f85\u8865**"):
            continue
        rows += 1
        reason = cells[2]
        if verdict == u"**\u5df2\u8865**":
            m = re.search(r"R(\d{3,4})", reason)
            if not m:
                bad.append((cells[0], "\u5df2\u8865\u4f46\u65e0\u8f6e\u6b21"))
            elif int(m.group(1)) > cur:
                bad.append((cells[0], "\u5df2\u8865\u8f6e\u6b21 R%s > \u5f53\u524d R%d" % (m.group(1), cur)))
        elif verdict == u"**\u4e0d\u8865**":
            if len(reason) < 15:
                bad.append((cells[0], "\u4e0d\u8865\u7406\u7531\u8fc7\u77ed"))
        else:  # 待补
            if not re.search(r"R\d{3,4}", reason):
                bad.append((cells[0], "\u5f85\u8865\u65e0\u76ee\u6807\u8f6e\u6b21"))
    ok = rows >= 5 and not bad
    detail = u"PS1 \u90e8\u5206\u8868\uff1a%d \u884c \u00b7 \u5f53\u524d R%d \u00b7 \u95ee\u9898 %d" % (rows, cur, len(bad))
    return ok, detail, bad


def run():
    ok, d, _b = probe()
    return (ok, d)


def main():
    ok, d, bad = probe()
    print(d)
    for a, b in bad:
        print("  [BAD] %s: %s" % (a, b))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
