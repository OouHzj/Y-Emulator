# -*- coding: utf-8 -*-
"""samples_tracked_probe.py —— R1612: 样例文件必须是仓库里的固定文件。

为什么有这个探针
----------------
R1611 发现 neogeo 的「样例」实际上是考卷运行时写到 build/ 的临时文件——
别人拿走仓库复现不了。样例必须是**入库的固定文件**。

判据
----
对每个引用的样例路径：
  1) 文件存在且非空
  2) `git ls-files --error-unmatch` 成功（已入库）
"""
import io
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import paths

REG = os.path.join(paths.TOOLS, "regress.py")


def collect():
    """从 regress.py 收集样例路径。"""
    out = set()
    if not os.path.exists(REG):
        return out
    s = io.open(REG, encoding="utf-8", errors="replace").read()
    i = s.find("_mapsa = {")
    if i > 0:
        j = s.find("}", i)
        for m in re.finditer(r'"[a-z0-9]+":\s*"([^"]+)"', s[i:j]):
            out.add(m.group(1))
    for m in re.finditer(r'\[EXE,\s*"--([a-z0-9]+)-sample",\s*"([^"]+)"', s):
        if not m.group(2).startswith("--"):
            out.add(m.group(2))
    # R1767: \u663e\u5f0f\u5217\u8868\uff08\u6ca1\u6709 EXE \u547d\u4ee4\u7684\u6837\u4f8b\uff09
    i2 = s.find("_extra_samples = [")
    if i2 > 0:
        j2 = s.find("]", i2)
        for m in re.finditer(r'"([^"]+)"', s[i2:j2]):
            out.add(m.group(1))
    # R1619: CPS1 \u7684\u56fe\u5757\u4f34\u968f\u6587\u4ef6\u4e5f\u8981\u5165\u5e93
    out.add("samples/cps1-demo.bin+gfx")
    return out


def probe():
    bad = []
    items = sorted(collect())
    if not items:
        return False, u"未收集到任何样例路径", []
    for p in items:
        full = os.path.join(paths.REPO, p)
        if not os.path.exists(full) or os.path.getsize(full) == 0:
            bad.append(u"%s 不存在或为空" % p)
            continue
        r = subprocess.run(["git", "ls-files", "--error-unmatch", p],
                           cwd=paths.REPO, capture_output=True, timeout=60)
        if r.returncode != 0:
            bad.append(u"%s 未入库（可能是运行时产物）" % p)
    ok = not bad
    return ok, u"样例路径 %d 个 · 问题 %d" % (len(items), len(bad)), bad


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
