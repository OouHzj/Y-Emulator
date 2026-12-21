# -*- coding: utf-8 -*-
"""tools/pitfalls_probe.py —— 踩坑清单的每一条都必须带轮次与闸门（R1459）

规则：
  1) 至少 6 个 `## ` 条目；
  2) 每个条目的正文（到下一个 `## ` 为止）必须含 `R\d+`（轮次）；
  3) 每个条目必须含 `闸门`二字（写清谁在守，没有也要写「无」）。
"""
import io, os, re, sys

import paths  # noqa: E402  (R1461：唯一路径事实)
REPO = paths.REPO
DOC = os.path.join(REPO, "docs", "PITFALLS.md")


def probe():
    t = io.open(DOC, encoding="utf-8", errors="replace").read()
    parts = re.split(r"(?m)^## ", t)[1:]
    bad = []
    for p in parts:
        title = p.split("\n", 1)[0].strip()
        if not re.search(r"R\d+", p):
            bad.append((title, "\u7f3a\u8f6e\u6b21"))
        if u"\u95f8\u95e8" not in p:
            bad.append((title, "\u7f3a\u95f8\u95e8"))
    ok = len(parts) >= 6 and not bad
    detail = u"\u8e29\u5751\u6e05\u5355\uff1a%d \u6761 \u00b7 \u95ee\u9898 %d" % (len(parts), len(bad))
    return ok, detail, bad


def run():
    ok, detail, _b = probe()
    return (ok, detail)


def main():
    ok, detail, bad = probe()
    print(detail)
    for t, w in bad:
        print("  [BAD] %s: %s" % (t, w))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
