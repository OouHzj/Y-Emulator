# -*- coding: utf-8 -*-
"""R1704: \u751f\u6210 NDS_3D.md \u00a766 \u7684\u6837\u4f8b\u8868\uff08\u6570\u5b57\u6765\u81ea\u5feb\u7167\uff09\u3002

    python tools/gen_nds3d_table.py --write
    python tools/gen_nds3d_table.py --check
"""
import io
import json
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "NDS_3D.md")
PIX = os.path.join(REPO, "docs", "NDS_3D_PIXELS.json")
SEG = os.path.join(REPO, "docs", "NDS_3D_SEGMENTS.json")
B = "<!-- N3D-TABLE-BEGIN -->"
E = "<!-- N3D-TABLE-END -->"

# 样例 -> (图元说明, 判据, 闸门)
META = [
    ("nds-3d", u"\u4e09\u89d2\u5f62\u00d73\uff08primType=0\uff09", u"\u4e09\u8def\u5f84\u540c\u54c8\u5e0c", "nds-3d-rom / nds-3d-replay"),
    ("nds-3d-quad", u"\u56db\u8fb9\u5f62\uff08primType=1\uff09", u"fill\u22650.97\u3001aspect 1.28\u20131.39\u3001\u9762\u79ef\u6bd4 1.95\u20132.05", "nds-3d-quad-geometry"),
    ("nds-3d-strip", u"strip\uff08primType=2\uff09", u"\u540c quad\uff08\u540c\u5f62\u72b6\u3001\u4e0d\u540c\u8def\u5f84\uff09", "nds-3d-strip-geometry"),
    ("nds-3d-fan", u"fan\uff08primType=3\uff09", u"fill 0.66\u20130.79\u3001aspect 2.50\u20132.85\u3001\u9762\u79ef\u6bd4 2.30\u20132.80", "nds-3d-fan-geometry"),
    ("nds-3d-mix", u"\u4e09\u89d2+\u56db\u8fb9\uff08primType=0/1\uff09", u"A \u4e0d\u53d8\u6bb5\u3001B \u53d8\u5316\u6bb5\u00d71.95\u20132.05\u3001C \u589e\u91cf\u5f52\u56e0", "nds-3d-mix-geometry"),
    ("nds-3d-seg", u"\u4e09\u89d2+strip\uff08primType=0/2\uff09", u"A/B/C \u4e09\u6bb5\u5224\u636e", "nds-3d-seg-geometry"),
    ("nds-3d-quadseg", u"\u4e09\u89d2/quad/strip/fan\uff08\u56db\u6bb5\uff09", u"\u5305\u542b\u8de8\u6bb5\u6c61\u67d3\u65ad\u8a00", "nds-3d-quadseg-geometry"),
]


def build():
    pix = json.loads(io.open(PIX, encoding="utf-8").read())
    seg = json.loads(io.open(SEG, encoding="utf-8").read())
    lines = [u"| \u6837\u4f8b | \u56fe\u5143 / \u6bb5 | \u5373\u65f6 nz | \u4fdd\u7559 nz | \u5224\u636e | \u95f8\u95e8 |",
             u"|---|---|---|---|---|---|"]
    for name, prim, crit, gate in META:
        a = pix.get(name + "/immediate") or {}
        b = pix.get(name + "/retained") or {}
        na = a.get("nz", "-")
        nb = b.get("nz", "-")
        ha = a.get("hash", "-")
        hb = b.get("hash", "-")
        lines.append(u"| `samples/%s.nds` | %s | **%s** `%s` | **%s** `%s` | %s | `%s` |" % (
            name, prim, na, ha, nb, hb, crit, gate))
    return "\n".join(lines) + "\n"


def build_quad():
    pix = json.loads(io.open(PIX, encoding="utf-8").read())
    a = pix.get("nds-3d-quad/immediate", {})
    b = pix.get("nds-3d-quad/retained", {})
    rows = [u"| \u6a21\u5f0f | \u50cf\u7d20 | bbox | \u586b\u5145\u7387 |", u"|---|---|---|---|"]
    for tag, d in ((u"\u5373\u65f6", a), (u"\u4fdd\u7559", b)):
        nz = d.get("nz", 0); bb = d.get("bbox", [0, 0])
        fill = (nz / float(bb[0] * bb[1])) if bb[0] and bb[1] else 0
        rows.append(u"| %s | **%d** | %d\u00d7%d | **%.3f** |" % (tag, nz, bb[0], bb[1], fill))
    return "\n".join(rows) + "\n"


def build_mix():
    pix = json.loads(io.open(PIX, encoding="utf-8").read())
    rows = [u"| \u6a21\u5f0f | \u7eff | \u84dd | \u603b |", u"|---|---|---|---|"]
    for tag, key in ((u"\u5373\u65f6", "nds-3d-mix/immediate"), (u"\u4fdd\u7559", "nds-3d-mix/retained")):
        d = pix.get(key, {})
        g = d.get("green", 0); b = d.get("blue", 0)
        rows.append(u"| %s | **%d** | **%d** | %d |" % (tag, g, b, g + b))
    return "\n".join(rows) + "\n"


def build_quadseg():
    pix = json.loads(io.open(PIX, encoding="utf-8").read())
    rows = [u"| \u6a21\u5f0f | \u7eff | \u84dd | \u7ea2 | \u9ec4 |", u"|---|---|---|---|---|"]
    for tag, key in ((u"\u5373\u65f6", "nds-3d-quadseg/immediate"), (u"\u4fdd\u7559", "nds-3d-quadseg/retained")):
        d = pix.get(key, {})
        rows.append(u"| %s | %d | **%d** | %d | %d |" % (
            tag, d.get("green", 0), d.get("blue", 0), d.get("red", 0), d.get("yellow", 0)))
    return "\n".join(rows) + "\n"


def main(argv):
    table = build()
    txt = io.open(DOC, encoding="utf-8").read()
    if "--write" in argv:
        if B not in txt or E not in txt:
            print("FAIL: \u6587\u6863\u91cc\u7f3a\u6807\u8bb0")
            return 1
        txt = txt[:txt.index(B) + len(B)] + "\n" + table + "\n" + txt[txt.index(E):]
        for bb, be, tt in ((u"<!-- N3D-T-QUAD-BEGIN -->", u"<!-- N3D-T-QUAD-END -->", build_quad()),
                           (u"<!-- N3D-T-MIX-BEGIN -->", u"<!-- N3D-T-MIX-END -->", build_mix()),
                           (u"<!-- N3D-T-QUADSEG-BEGIN -->", u"<!-- N3D-T-QUADSEG-END -->", build_quadseg())):
            if bb in txt and be in txt:
                txt = txt[:txt.index(bb) + len(bb)] + "\n" + tt + "\n" + txt[txt.index(be):]
        io.open(DOC, "w", encoding="utf-8", newline="\n").write(txt)
        print("OK: \u5df2\u91cd\u751f\u6210 \u00a766 \u8868\u683c\uff08%d \u884c\uff09" % (len(META) + 2))
        return 0
    if "--check" in argv:
        if B not in txt or E not in txt:
            print("FAIL: \u6587\u6863\u91cc\u7f3a\u6807\u8bb0")
            return 1
        cur = txt[txt.index(B) + len(B):txt.index(E)]
        for bb, be, tt in ((u"<!-- N3D-T-QUAD-BEGIN -->", u"<!-- N3D-T-QUAD-END -->", build_quad()),
                           (u"<!-- N3D-T-MIX-BEGIN -->", u"<!-- N3D-T-MIX-END -->", build_mix()),
                           (u"<!-- N3D-T-QUADSEG-BEGIN -->", u"<!-- N3D-T-QUADSEG-END -->", build_quadseg())):
            if bb in txt and be in txt:
                seg = txt[txt.index(bb) + len(bb):txt.index(be)]
                if seg.strip() != tt.strip():
                    print("FAIL: \u8868\u683c\u4e0e\u5feb\u7167\u4e0d\u4e00\u81f4\uff08" + bb + "\uff09")
                    return 1
        if cur.strip() != table.strip():
            print("FAIL: \u00a766 \u8868\u683c\u4e0e\u5feb\u7167\u4e0d\u4e00\u81f4\uff08\u8bf7\u8dd1 --write\uff09")
            return 1
        print("OK: \u00a766 \u8868\u683c\u4e0e\u5feb\u7167\u4e00\u81f4\uff08%d \u4e2a\u6837\u4f8b\uff09" % len(META))
        return 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
