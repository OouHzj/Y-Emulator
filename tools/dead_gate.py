# -*- coding: utf-8 -*-
"""R1360: `dead_gate.py` —— 全仓「死参数」数量不许上升（闸门版）。

**为什么**：R1358（PCE LFO 死字段）与 R1359（WSC 死参数）都是**手工统计**发现的。
现在有 `tools/dead_probe_focus.py`，把基线锁在闸门里：**新增死参数 = 红**。

**基线**：R1360 清理 `Okim6295::Clock` 的死参数后，当前 = **0**。

实现：直接 import 探针模块复用其扫描逻辑（本机 LibreOffice python 的
subprocess 启动会被权限拒绝，所以不起子进程）。
"""
import io
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import dead_probe_focus as dpf          # noqa: E402

BASELINE = 0    # R1361：修复「前向声明被误配函数体」后，自研核可疑死参数实测 = 0


def run():
    findings = []
    paths = dpf.suspect_paths()
    for path in paths:
        raw = io.open(path, encoding="utf-8", errors="replace").read()
        clean = dpf.strip_comments_and_strings(raw)
        for name, ptext, body, line in dpf.find_functions(clean):
            if body.count("\n") < 3:
                continue
            for p in dpf.split_params(ptext):
                if p in dpf.KEYWORDS or len(p) <= 2:
                    continue
                cnt = len(re.findall(r"\b" + re.escape(p) + r"\b", body))
                if cnt == 0:
                    findings.append((os.path.relpath(path, REPO).replace("\\", "/"),
                                     line, name, p))
    n = len(findings)
    if n > BASELINE:
        for f in findings[:10]:
            print("  %s:%d %s %s" % f)
        return False, u"死参数 %d 处 > 基线 %d" % (n, BASELINE)
    return True, u"死参数 %d 处 ≤ 基线 %d" % (n, BASELINE)


if __name__ == "__main__":
    ok, detail = run()
    print(("[OK]   " if ok else "[FAIL] ") + detail)
    sys.exit(0 if ok else 1)
