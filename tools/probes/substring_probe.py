# -*- coding: utf-8 -*-
"""tools/substring_probe.py —— 禁止非命令行长度的字面串做 `in` 判断（R1455）

规则：`'字面' in 变量` 这种写法里，字面串必须以 `--` 开头（命令行参数检查，安全）
或整串是完整单词比较（长度 ≥ 12，误报风险低）。
其余一律报可疑 —— 因为 R1420/1426/1435/1449/1454 五次都是这种形态出的事。

白名单：`tools/impl_registry.txt` 不在扫描范围；`.py` 才扫。
"""
import io
import os
import re
import sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
TOOLS = os.path.join(REPO, "tools")

PAT = re.compile(r"'([A-Za-z0-9_-]{2,11})'\s+in\s+[A-Za-z_]")


def probe():
    suspects = []
    for fn in sorted(os.listdir(TOOLS)):
        if not fn.endswith(".py"):
            continue
        if fn == "substring_probe.py":
            continue
        s = io.open(os.path.join(TOOLS, fn), encoding="utf-8", errors="replace").read()
        for m in PAT.finditer(s):
            lit = m.group(1)
            if lit.startswith("--") or len(lit) >= 12:
                continue
            suspects.append((fn, lit, s[:m.start()].count("\n") + 1))
    ok = not suspects
    detail = u"\u5b50\u4e32\u5339\u914d\u63a2\u9488\uff1a\u53ef\u7591 %d \u5904" % len(suspects)
    return ok, detail, suspects


def run():
    ok, detail, _s = probe()
    return (ok, detail)


def main():
    ok, detail, suspects = probe()
    print(detail)
    for fn, lit, ln in suspects[:20]:
        print("  [SUSPECT] %s:%d  '%s' in ..." % (fn, ln, lit))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
