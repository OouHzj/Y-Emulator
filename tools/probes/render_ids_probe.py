# -*- coding: utf-8 -*-
"""tools/probes/render_ids_probe.py —— `--nds-render-exam` 的断言编号必须连续（R1520）。

从 src/main.cpp 的 RunNdsRenderExam 函数体里提取所有 `chk("R<n> ...`，
要求编号集合恰好是 {1..N}，**不重、不漏、不跳号**。
（重复由 chk-label-probe 管；本闸门专管"跳号"，防止删断言时留下空洞。）
"""
import io
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

SRC_CANDS = [
    os.path.normpath(os.path.join(paths.CORE, "..", "exams", "nds_render_exam.cpp")),
    os.path.normpath(os.path.join(paths.CORE, "..", "main.cpp")),
]


def exam_body():
    for path in SRC_CANDS:
        if not os.path.isfile(path):
            continue
        t = io.open(path, encoding="utf-8", errors="replace").read()
        m0 = re.search(r"int RunNdsRenderExam\(\)\s*\n\{", t)
        if not m0:
            continue
        i = m0.start()
        j = t.find("{", i)
        depth = 0
        k = j
        while k < len(t):
            if t[k] == "{":
                depth += 1
            elif t[k] == "}":
                depth -= 1
                if depth == 0:
                    break
            k += 1
        return t[j:k + 1]
    return ""


# R1520: 已退役的编号（对应实验已撤回）。
#   R27/R28 = R1496 的 BG1 cb=2 实验，因配置错误撤回；
#   日后删断言必须在这里登记，否则探针会报跳号。
RETIRED = {27, 28}


def probe():
    body = exam_body()
    if not body:
        return False, u"\u627e\u4e0d\u5230 RunNdsRenderExam", []
    ids = set()
    for m in re.finditer(r'chk\("R(\d+)', body):
        ids.add(int(m.group(1)))
    if not ids:
        return False, u"\u672a\u627e\u5230\u4efb\u4f55 chk(\"R<n>", []
    n = max(ids)
    missing = [x for x in range(1, n + 1) if x not in ids and x not in RETIRED]
    bad = []
    if missing:
        bad.append(u"\u7f16\u53f7\u8df3\u53f7\uff1a%s" % ",".join("R%d" % x for x in missing[:8]))
    ok = not bad
    return ok, u"\u65ad\u8a00\u7f16\u53f7 R1\u2013R%d\uff08\u5171 %d \u6761\uff09\u00b7 \u95ee\u9898 %d" % (n, len(ids), len(bad)), bad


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
