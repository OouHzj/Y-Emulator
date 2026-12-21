# -*- coding: utf-8 -*-
"""R1447: `tools/chk_label_probe.py` —— 断言标签唯一性 + 前缀复用分析闸门。

背景（R1446 教训）：`chk("C4 ...` 在 4 个考卷里都出现，按标签定位行号必错。
标签在**单个考卷内**必须唯一（否则结果没法分辨）；跨考卷允许重名，
但必须带考卷可辨识的前缀（如 `chk("L5 ...")` 在多个考卷出现是常态）。

规则
----
1. 解析 `src/main.cpp`，按 `int RunXxxExam()` 定义切出每个考卷的函数体；
2. 函数体内每个 `chk("标签"`、`chkS("标签"` 等，标签**在函数体内必须唯一**
   （重复 ⇒ 红灯：谁是谁分不清）；
3. 输出跨考卷重名 top 报告（信息性，不红）。

用法：`python tools/chk_label_probe.py`
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
MAIN = os.path.join(REPO, "src", "main.cpp")

FUNC_RE = re.compile(r"^int (Run\w+Exam)\(\)\n\{", re.M)
CHK_RE = re.compile(r"\bchk[A-Za-z]*\s*\(\s*\"([^\"]+)\"")


def exam_bodies(text):
    """返回 [(考卷名, 起始行, 结束行)]；结束 = 下一个 '^int ' 或文件尾。"""
    out = []
    ms = list(FUNC_RE.finditer(text))
    for i, m in enumerate(ms):
        start = m.start()
        end = ms[i + 1].start() if i + 1 < len(ms) else len(text)
        out.append((m.group(1), start, end))
    return out


def _scan_files():
    files = [MAIN]
    exams = os.path.join(REPO, "src", "exams")
    if os.path.isdir(exams):
        for n in sorted(os.listdir(exams)):
            if n.endswith(".cpp"):
                files.append(os.path.join(exams, n))
    return files


def probe():
    total_bodies = 0
    dup_total = 0
    examples = []
    for path in _scan_files():
        text = io.open(path, encoding="utf-8", errors="replace").read()
        bodies = exam_bodies(text)
        total_bodies += len(bodies)
        for name, a, b in bodies:
            seg = text[a:b]
            seen = {}
            for m in CHK_RE.finditer(seg):
                lab = m.group(1)
                seen[lab] = seen.get(lab, 0) + 1
            for lab, n in seen.items():
                if n > 1:
                    dup_total += 1
                    if len(examples) < 12:
                        examples.append((name, lab, n))
    ok = dup_total == 0
    detail = u"\u8003\u5377 %d \u4e2a \u00b7 \u6807\u7b7e\u91cd\u590d %d \u5904" % (total_bodies, dup_total)
    return ok, detail, examples, total_bodies


def run():
    ok, detail, _ex, _n = probe()
    return (ok, detail)


def main():
    ok, detail, examples, nb = probe()
    print(detail)
    for name, lab, n in examples:
        msg = "  [DUP] %s : %s x%d" % (name, lab.encode("ascii", "replace").decode(), n)
        print(msg)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
