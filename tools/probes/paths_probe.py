# -*- coding: utf-8 -*-
"""tools/probes/paths_probe.py —— 路径事实必须只有一处（R1461）

规则：
  1) paths.REPO 必须真的是仓库根（含 tools/ 与 docs/ 与 src/）；
  2) 除 paths.py 外，探针目录下不得出现 `REPO = os.path.dirname(` 这种自算。
"""
import io, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths


def probe():
    bad = []
    if not (os.path.isdir(os.path.join(paths.REPO, "tools"))
            and os.path.isdir(os.path.join(paths.REPO, "docs"))
            and os.path.isdir(os.path.join(paths.REPO, "src"))):
        bad.append("paths.REPO 不是仓库根: %s" % paths.REPO)
    for fn in sorted(os.listdir(HERE)):
        if not fn.endswith(".py") or fn in ("paths.py", "paths_probe.py"):
            continue
        s = io.open(os.path.join(HERE, fn), encoding="utf-8", errors="replace").read()
        if "REPO = os.path.dirname(" in s:
            bad.append("%s 自算 REPO" % fn)
    ok = not bad
    return ok, "路径事实：问题 %d" % len(bad), bad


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
