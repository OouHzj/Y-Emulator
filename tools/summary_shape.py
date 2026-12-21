# -*- coding: utf-8 -*-
"""R1746: \u5c0f\u7ed3\u6a21\u677f\u4e03\u8282\u9f50\u5168\u68c0\u67e5\u3002

\u672c\u8f6e\u8d77\u65b0\u5199\u7684 SUMMARY_Rxxxx_Ryyyy.md \u5e94\u5305\u542b\u8fd9\u4e03\u8282\uff08\u542b\u300c\u4ee3\u4ef7\u300d\uff09\u3002
\u65e7\u5c0f\u7ed3\u4e0d\u8ffd\u6eaf\uff0c\u4f46\u6a21\u677f\u672c\u8eab\u5fc5\u987b\u9f50\u5168\u3002
"""
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TPL = os.path.join(REPO, "docs", "SUMMARY_TEMPLATE.md")
NEED = [u"\u6e05\u5355", u"\u4e3b\u7ebf", u"\u6570\u5b57", u"\u4ee3\u4ef7", u"\u6559\u8bad", u"\u4e0b"]


def main():
    if not os.path.exists(TPL):
        print("FAIL: \u7f3a docs/SUMMARY_TEMPLATE.md")
        return 1
    t = io.open(TPL, encoding="utf-8").read()
    miss = [k for k in NEED if k not in t]
    if miss:
        print("FAIL: \u6a21\u677f\u7f3a\u5c11 " + ",".join(miss))
        return 1
    if u"\u611f\u89c9\u4f1a\u6162" not in t:
        print("FAIL: \u6a21\u677f\u7f3a\u5c11\u300c\u611f\u89c9\u4f1a\u6162\u300d\u7684\u53cd\u4f8b\u63d0\u9192")
        return 1

    # R1748: \u82e5\u5c0f\u7ed3\u91cc\u6709\u300c\u56de\u671b\u4ee3\u4ef7\u300d\uff0c\u5fc5\u987b\u6807\u6ce8\u300c\u8865\u5199\u300d\uff08\u4e0d\u5f97\u4f2a\u9020\u5386\u53f2\u6210\u672c\uff09
    import glob as _glob
    for _f in sorted(_glob.glob(os.path.join(REPO, "docs", "SUMMARY_R*.md"))):
        _t = io.open(_f, encoding="utf-8", errors="replace").read()
        if u"\u56de\u671b\u4ee3\u4ef7" in _t and u"\u8865\u5199" not in _t:
            print("FAIL: %s \u542b\u300c\u56de\u671b\u4ee3\u4ef7\u300d\u4f46\u672a\u6807\u6ce8\u300c\u8865\u5199\u300d" % os.path.basename(_f))
            return 1

    print("OK: \u6a21\u677f %d \u8282\u9f50\u5168\uff08\u542b\u4ee3\u4ef7\u4e0e\u53cd\u4f8b\uff09" % len(NEED))
    return 0


if __name__ == "__main__":
    sys.exit(main())
