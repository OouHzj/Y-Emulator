# -*- coding: utf-8 -*-
"""tools/selfcheck_claims.py —— 「内测自检 N 项」必须等于 --selfcheck 实测 PASS 数（R1452）

R1452 实测：`--selfcheck` 输出 **PASS 14 / FAIL 0**，而 `docs/FEATURES.md` 第 89 行
仍写「内测自检 **13** 项」—— 自检项从 13 加到 14 时文档没跟着改。
"""
import io
import os
import re
import subprocess
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
EXE = os.path.join(REPO, "build", "hmds.exe")
DOC = os.path.join(REPO, "docs", "FEATURES.md")


def actual():
    out = subprocess.run([EXE, "--selfcheck"], cwd=REPO, capture_output=True, timeout=600)
    txt = (out.stdout or b"").decode("utf-8", "replace")
    m = re.search(r"自检结论:\s*PASS\s*(\d+)\s*/\s*FAIL\s*(\d+)", txt)
    if not m:
        return None
    return int(m.group(1)), int(m.group(2))


def claimed():
    t = io.open(DOC, encoding="utf-8", errors="replace").read()
    m = re.search(r"内测自检\s*(\d+)\s*项", t)
    return int(m.group(1)) if m else None


def probe():
    a = actual()
    c = claimed()
    if a is None:
        return False, u"--selfcheck \u8f93\u51fa\u4e0d\u53ef\u89e3\u6790", a, c
    if a[1] != 0:
        return False, u"--selfcheck \u6709 %d \u9879 FAIL" % a[1], a, c
    if c is None:
        return False, u"FEATURES \u672a\u627e\u5230\u300c\u5185\u6d4b\u81ea\u68c0 N \u9879\u300d", a, c
    ok = a[0] == c
    detail = u"\u81ea\u68c0\u5b9e\u6d4b PASS %d\u3001\u6587\u6863\u58f0\u79f0 %d \u9879 \u00b7 %s" % (
        a[0], c, u"\u4e00\u81f4" if ok else u"\u4e0d\u4e00\u81f4")
    return ok, detail, a, c


def run():
    ok, detail, _a, _c = probe()
    return (ok, detail)


def main():
    ok, detail, _a, _c = probe()
    print(detail)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
