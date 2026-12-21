# -*- coding: utf-8 -*-
"""R1712: \u6587\u6863\u53d7\u7ba1\u533a\u57df\u4f53\u68c0\u3002

\u533a\u57df\u7528 HTML \u6ce8\u91ca\u5212\u5b9a\uff1a

    <!-- NAME-BEGIN -->   ...\u751f\u6210\u5668\u5199\u5165...   <!-- NAME-END -->

\u68c0\u67e5\uff1a
  1) \u6bcf\u4e2a BEGIN \u6709\u5bf9\u5e94 END\uff0c\u4e14\u4e0d\u4ea4\u53c9\uff1b
  2) \u540c\u4e00\u6587\u4ef6\u5185\u540c\u540d\u533a\u57df\u4e0d\u91cd\u590d\uff1b
  3) \u6bcf\u4e2a\u533a\u57df\u540d\u90fd\u5728\u6ce8\u518c\u8868\u91cc\uff08\u5426\u5219\u6ca1\u4eba\u7ef4\u62a4\uff09\u3002
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(REPO, "docs")

# \u533a\u57df\u540d -> \u751f\u6210\u5668\uff08\u4eba\u53ef\u8bfb\uff09
REGISTRY = {
    "N3D-TABLE": "tools/gen_nds3d_table.py",
    "N3D-T-QUAD": "tools/gen_nds3d_table.py",
    "N3D-T-MIX": "tools/gen_nds3d_table.py",
    "N3D-T-QUADSEG": "tools/gen_nds3d_table.py",
    "PERF-JITTER": "tools/perf_jitter.py",
    "CURRENT": "tools/state_edit.py",   # STATE.md \u6b63\u6587\u533a\u57df
}

PAT = re.compile(r"<!--\s*([A-Za-z0-9_\-]+)-(BEGIN|END)\s*-->")


def main():
    bad = []
    total = 0
    for name in sorted(os.listdir(DOCS)):
        if not name.endswith(".md"):
            continue
        path = os.path.join(DOCS, name)
        text = io.open(path, encoding="utf-8", errors="replace").read()
        # R1712: \u8df3\u8fc7\u4ee3\u7801\u56f4\u680f\uff0c\u907f\u514d\u628a\u793a\u4f8b\u6807\u8bb0\u5f53\u771f
        _keep = []
        _fence = False
        for _ln in text.split("\n"):
            if _ln.lstrip().startswith("```"):
                _fence = not _fence
                _keep.append("")
                continue
            _keep.append("" if _fence else _ln)
        text = "\n".join(_keep)
        # R1712: \u518d\u53bb\u6389\u884c\u5185\u4ee3\u7801\uff08\u53cd\u5f15\u53f7\u5305\u88f9\uff09\uff0c\u6b63\u6587\u91cc\u5f15\u7528\u793a\u4f8b\u6807\u8bb0\u4e0d\u7b97
        text = re.sub(r"`[^`]*`", "", text)
        if "BEGIN" not in text and "END" not in text:
            continue
        stack = []
        seen = set()
        for m in PAT.finditer(text):
            tag, kind = m.group(1), m.group(2)
            if kind == "BEGIN":
                if tag in seen:
                    bad.append("%s: \u533a\u57df %s \u91cd\u590d" % (name, tag))
                seen.add(tag)
                stack.append(tag)
            else:
                if not stack:
                    bad.append("%s: %s-END \u6ca1\u6709\u5bf9\u5e94 BEGIN" % (name, tag))
                elif stack[-1] != tag:
                    bad.append("%s: %s-END \u4e0e %s \u4ea4\u53c9" % (name, tag, stack[-1]))
                    stack.pop()
                else:
                    stack.pop()
            total += 1
        for tag in stack:
            bad.append("%s: %s-BEGIN \u6ca1\u6709 END" % (name, tag))
        for tag in seen:
            if tag not in REGISTRY:
                bad.append("%s: \u533a\u57df %s \u672a\u6ce8\u518c\u751f\u6210\u5668" % (name, tag))
    if bad:
        for b in bad[:10]:
            print("FAIL: " + b)
        return 1
    print("OK: %d \u4e2a\u6807\u8bb0\u6210\u5bf9\u3001\u4e0d\u4ea4\u53c9\u3001\u533a\u57df\u5747\u5df2\u6ce8\u518c\u751f\u6210\u5668" % total)
    return 0


if __name__ == "__main__":
    sys.exit(main())
