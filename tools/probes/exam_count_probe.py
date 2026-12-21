# -*- coding: utf-8 -*-
"""R1648: \u6761\u6570\u62bd\u6837\u590d\u6838\uff08\u76f4\u63a5\u8dd1 vs \u63a2\u9488\uff09\u3002"""
import os
import re
import subprocess
import sys

import os as _os, sys as _sys
_sys.path.insert(0, _os.path.dirname(_os.path.abspath(__file__)))
import paths
import core_verdicts_probe as cv

# R1647 \u53cc\u8ba1\u7684\u4e24\u4e2a\u6838\uff1b\u5b83\u4eec\u4e00\u4e2a\u5199 stdout+log\uff0c\u4e00\u4e2a\u53ea\u5199 stdout
CORES = ("n64", "dos")


def raw_pass(core):
    exe = os.path.join(paths.BUILD, "hmds.exe")
    r = subprocess.run([exe, "--%s-exam" % core], cwd=paths.REPO,
                       capture_output=True, timeout=300)
    out = r.stdout.decode("utf-8", "replace")
    tot = sum(int(m) for m in re.findall(r"PASS (\d+)", out))
    fails = sum(int(m) for m in re.findall(r"FAIL (\d+)", out))
    return tot, fails, r.returncode


def main():
    fails = []
    notes = []
    for c in CORES:
        raw, rf, rc = raw_pass(c)
        probe = cv._exam_pass(c)
        notes.append("%s raw=%d probe=%d" % (c, raw, probe))
        if rc != 0 or rf != 0:
            fails.append("%s \u76f4\u63a5\u8dd1 rc=%d FAIL=%d" % (c, rc, rf))
        if probe != raw:
            fails.append("%s \u63a2\u9488 %d != \u76f4\u63a5 %d" % (c, probe, raw))
    if fails:
        for f in fails:
            print("FAIL: " + f)
        return 1
    print("OK: " + " \u00b7 ".join(notes))
    return 0


if __name__ == "__main__":
    sys.exit(main())
