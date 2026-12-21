# -*- coding: utf-8 -*-
"""R1644: NDS_3D.md 的缺口表述必须与代码同步（防止「已实现却还写着没做」）。"""
import io
import os
import sys

import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths
DOC = os.path.join(paths.DOCS, "NDS_3D.md")


def main():
    if not os.path.exists(DOC):
        print("FAIL \u7f3a docs/NDS_3D.md")
        return 2
    s = io.open(DOC, encoding="utf-8", errors="replace").read()
    fails = []

    # 1) \u4e0d\u5f97\u518d\u51fa\u73b0\u5df2\u8fc7\u65f6\u7684\u65ad\u8a00
    stale = u"primType \u53ea\u8bb0\u5f55\u4e0d\u53c2\u4e0e"
    if stale in s:
        fails.append(u"\u4ecd\u6709\u8fc7\u65f6\u65ad\u8a00\uff1a" + stale)

    # 2) \u5df2\u5b9e\u73b0\u7684\u4e1c\u897f\u5fc5\u987b\u51fa\u73b0\u5728\u6587\u6863\u91cc
    for token, why in ((u"EndPrim", u"\u56fe\u5143\u7c7b\u578b\u63d0\u4ea4"),
                       (u"retained", u"\u4fdd\u7559\u6a21\u5f0f\u5f00\u5173"),
                       (u"\u4fdd\u7559\u6a21\u5f0f\u9ed8\u8ba4\u503c", u"R1658 \u9ed8\u8ba4\u503c\u7ed3\u8bba"),
                       (u"\u6309\u6bb5\u51e0\u4f55", u"R1675 \u6309\u6bb5\u51e0\u4f55\u9a8c\u8bc1\u65b9\u6cd5"),
                       (u"\u589e\u91cf\u5f52\u56e0", u"R1675 \u7b2c\u4e09\u6761\u65ad\u8a00")):
        if token not in s:
            fails.append(u"\u7f3a\u5c11\u5df2\u5b9e\u73b0\u9879\u7684\u8bb0\u8f7d\uff1a%s\uff08%s\uff09" % (token, why))

    # R1686: 五个几何闸门的名字必须都在文档里
    for _g in ("nds-3d-quad-geometry", "nds-3d-strip-geometry", "nds-3d-fan-geometry", "nds-3d-mix-geometry", "nds-3d-seg-geometry", "nds-3d-quadseg-geometry"):
        if _g not in s:
            fails.append(u"缺少闸门名：" + _g)

    for _w in (u"\u8de8\u6bb5\u6c61\u67d3", u"\u6b8b\u6599"):
        if _w not in s:
            fails.append(u"\u7f3a\u5c11\u5173\u952e\u8bcd\uff1a" + _w)

    # 3) \u5fc5\u987b\u5199\u660e\u4fdd\u7559\u6a21\u5f0f\u4e0d\u662f\u9ed8\u8ba4
    if u"\u4e0d\u8bbe\u9ed8\u8ba4" not in s and u"\u4e0d\u662f\u9ed8\u8ba4" not in s:
        fails.append(u"\u672a\u5199\u660e\u4fdd\u7559\u6a21\u5f0f\u4e0d\u662f\u9ed8\u8ba4")

    if fails:
        for f in fails:
            print("FAIL: " + f)
        return 1
    print("OK: NDS_3D.md \u7f3a\u53e3\u8868\u8fbe\u4e0e\u4ee3\u7801\u540c\u6b65\uff08EndPrim / retained / \u975e\u9ed8\u8ba4\uff09")
    return 0


if __name__ == "__main__":
    sys.exit(main())
