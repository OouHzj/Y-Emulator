# -*- coding: utf-8 -*-
"""R1651: \u68c0\u67e5\u63a2\u9488\u662f\u5426\u90fd\u8d70\u4e86\u516c\u5171\u5934\uff08\u9632 `import paths` \u76f4\u63a5\u8dd1\u62a5 ModuleNotFoundError\uff09\u3002"""
import io
import os
import sys

import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths


def main():
    bad = []
    checked = 0
    for fn in sorted(os.listdir(paths.PROBES)):
        if not fn.endswith(".py") or fn in ("paths.py", "_bootstrap.py", "probe_import_probe.py"):
            continue
        fp = os.path.join(paths.PROBES, fn)
        lines = io.open(fp, encoding="utf-8", errors="replace").read().splitlines()
        checked += 1
        for i, ln in enumerate(lines):
            if ln.strip() == "import paths":
                window = "\n".join(lines[max(0, i - 5):i])
                if "sys.path.insert" not in window and "_bootstrap" not in window:
                    bad.append("%s:%d" % (fn, i + 1))
    if bad:
        print("FAIL: \u63a2\u9488\u672a\u8d70\u516c\u5171\u5934 " + ", ".join(bad))
        return 1
    print("OK: %d \u4e2a\u63a2\u9488\u90fd\u6ee1\u8db3\u5bfc\u5165\u7ea6\u5b9a" % checked)
    return 0


if __name__ == "__main__":
    sys.exit(main())
