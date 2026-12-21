# -*- coding: utf-8 -*-
"""R1170: ZX 开工清单检查器 —— 四口径、地址公式、审计前置、开工顺序必须齐全。"""
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "ZX_CHECKLIST.md")

REQUIRED = [
    (u"能启动", u"四口径缺「能启动」"),
    (u"有考卷", u"四口径缺「有考卷」"),
    (u"有样例", u"四口径缺「有样例」"),
    (u"有文档", u"四口径缺「有文档」"),
    (u"AUDIT_METHOD.md", u"没引用审计方法（开工第一步应是审计）"),
    (u"0xFE", u"没写 I/O 端口 0xFE"),
    (u"0x5800", u"没写属性区地址 0x5800"),
    (u"y & 0xC0", u"没写位图地址公式的第三区项"),
    (u"开工顺序", u"没写开工顺序"),
]


def collect(path=DOC):
    problems = []
    if not os.path.exists(path):
        return [u"ZX_CHECKLIST.md 不存在"]
    text = io.open(path, encoding="utf-8").read()
    for key, msg in REQUIRED:
        if key not in text:
            problems.append(msg)
    return problems


def scan():
    problems = collect()
    print(u"ZX 开工清单检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 四口径、地址公式、审计前置、开工顺序都齐全")
    return 0


def selftest():
    import tempfile
    text = io.open(DOC, encoding="utf-8").read()
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(text.replace(u"0x5800", u"XXXX", 1))
    try:
        probs = collect(tmp)
        ok = any(u"0x5800" in p for p in probs)
    finally:
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 删掉关键规格会被检出")
        return 0
    print(u"FAIL: 未检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    return scan()


if __name__ == "__main__":
    sys.exit(main())
