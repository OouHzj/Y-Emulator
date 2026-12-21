# -*- coding: utf-8 -*-
"""R1479②: `nds-mem-map` 闸门 —— NDS_BG.md 里写的 5 个常量必须真的在源码里。

文档引用了 4 个地址常量 + 1 条调色板偏移；本闸门逐个核对**源码里确实存在**，
防止文档写着写着与代码分家（R1464/R1451 的同类问题）。
"""
import io
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

DOC = os.path.join(paths.DOCS, "NDS_BG.md")
SRC = os.path.join(paths.CORE, "nds_boot.cpp")

WANT = [
    "0x06200000u",
    "0x06000000u",
    "0x06600000u",
    "0x06400000u",
    "pal + (engB ? 0x600 : 0x200)",
]


def probe():
    if not os.path.exists(DOC):
        return False, u"NDS_BG.md \u4e0d\u5b58\u5728", []
    doc = io.open(DOC, encoding="utf-8", errors="replace").read()
    src = io.open(SRC, encoding="utf-8", errors="replace").read()
    bad = []
    for w in WANT:
        if w not in doc:
            bad.append(u"\u6587\u6863\u672a\u5f15\u7528: %s" % w)
        if w not in src:
            bad.append(u"\u6e90\u7801\u65e0\u6b64\u5e38\u91cf: %s" % w)
    # R1489：palWrites 增量必须存在于 nds.cpp（否则调色板缓存永不失效）
    io_src = io.open(os.path.join(paths.CORE, "nds.cpp"), encoding="utf-8", errors="replace").read()
    if "palWrites++" not in io_src and "palWrites +=" not in io_src:
        bad.append(u"nds.cpp 中找不到 palWrites 增量（调色板缓存永不失效）")
    ok = not bad
    return ok, u"NDS \u5185\u5b58\u5e03\u5c40\u6587\u6863\u6838\u5bf9\uff1a%d \u4e2a\u5e38\u91cf \u00b7 \u95ee\u9898 %d" % (len(WANT), len(bad)), bad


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
