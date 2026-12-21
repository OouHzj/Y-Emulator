# -*- coding: utf-8 -*-
"""R1681: \u9a8c\u8bc1 DEV_GUIDE \u4fdd\u7559\u300c\u5148\u6784\u9020\u53cd\u4f8b\u300d\u65b9\u6cd5\u8282\u3002"""
import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths

import io

NEED = (u"\u5148\u6784\u9020\u53cd\u4f8b", u"\u56db\u6b65\u6cd5", u"\u53cd\u4f8b\u81ea\u68c0", u"\u68c0\u67e5\u6e05\u5355",
            u"\u9010\u5b57\u6821\u9a8c", u"\u751f\u6210\u5668", u"\u5feb\u7167\u5931\u6548", u"\u91cd\u5efa\u5feb\u7167", u"\u8003\u5377\u6761\u6570\u89c4\u5219\u94fe", u"\u65b0\u589e\u6837\u4f8b\u4e94\u6b65")


def main():
    p = _os.path.join(paths.DOCS, "DEV_GUIDE.md")
    if not _os.path.exists(p):
        print("FAIL: \u7f3a DEV_GUIDE.md")
        return 1
    body = io.open(p, encoding="utf-8", errors="replace").read()
    miss = [w for w in NEED if w not in body]
    if miss:
        print("FAIL: DEV_GUIDE.md \u7f3a\u5c11\u65b9\u6cd5\u8282\u5173\u952e\u8bcd " + ",".join(miss))
        return 1
    print("OK: DEV_GUIDE.md \u4fdd\u7559\u4e86\u300c\u5148\u6784\u9020\u53cd\u4f8b\u300d\u56db\u6b65\u6cd5\u4e0e\u6e05\u5355")
    return 0


if __name__ == "__main__":
    _sys.exit(main())
