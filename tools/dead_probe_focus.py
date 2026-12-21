# -*- coding: utf-8 -*-
"""R1360b: 过滤误报 —— 排除关键字/类型名/override 等，并按「可疑度」排序。"""
import io
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from dead_probe import strip_comments_and_strings, find_functions, split_params, REPO, CORE, SKIP_DIRS

KEYWORDS = {
    "const", "override", "final", "noexcept", "static", "inline", "virtual",
    "enum", "union", "struct", "class", "namespace", "unsigned", "signed",
    "int", "char", "bool", "void", "long", "short", "double", "float",
    "size_t", "nullptr", "true", "false", "default", "defined", "A", "B",
    "x", "y", "g", "pc", "self", "_", "__", "e", "ex", "v", "T", "N",
}


def suspect_paths():
    """只扫自研核文件：排除第三方 68K 与纯数据头。"""
    paths = []
    for root, dirs, files in os.walk(CORE):
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
        for fn in sorted(files):
            if not (fn.endswith(".cpp") or fn.endswith(".h")):
                continue
            if fn.startswith("m68k") or fn.startswith("md_m68k"):
                continue
            paths.append(os.path.join(root, fn))
    paths.sort()
    return paths


def main():
    paths = suspect_paths()
    findings = []
    for path in paths:
        raw = io.open(path, encoding="utf-8", errors="replace").read()
        clean = strip_comments_and_strings(raw)
        rel = os.path.relpath(path, REPO).replace("\\", "/")
        for name, ptext, body, line in find_functions(clean):
            if body.count("\n") < 3:
                continue
            for p in split_params(ptext):
                if p in KEYWORDS or len(p) <= 2:
                    continue          # 关键字/单字母/双字母（误报率极高）
                cnt = len(re.findall(r"\b" + re.escape(p) + r"\b", body))
                if cnt == 0:
                    findings.append((rel, line, name, p))

    print("死参数探针（自研核 %d 文件）：%d 处可疑" % (len(paths), len(findings)))
    print("-" * 78)
    by_file = {}
    for f in findings:
        by_file.setdefault(f[0], []).append(f)
    for fn in sorted(by_file):
        lst = by_file[fn]
        print("%s  (%d)" % (fn, len(lst)))
        for rel, line, name, p in lst[:20]:
            print("  :%-5d %-26s %s" % (line, name, p))
    return 0


if __name__ == "__main__":
    sys.exit(main())
