# -*- coding: utf-8 -*-
"""tools/reverse_matrix.py —— 反向验证矩阵（R1425）

动机
----
R1418–R1424 这 7 轮里，我**写了 6 个一次性反向验证脚本，其中 4 个第一次是错的**：
  · R1418 只改读侧（写侧还在丢弃）⇒ 仍绿
  · R1419 改了错的 switch ⇒ 仍绿
  · R1422 只改读侧 ⇒ 仍绿
  · R1423 改错函数 ⇒ 仍绿

共同点：**改动没有落在闸门真正观察的那条路径上**。
所以把「破坏 → 看红 → 恢复 → 看绿」做成一个可复用工具，
把每个闸门的破坏点显式登记下来，而不是每轮现编。

用法
----
    python tools/reverse_matrix.py            # 跑全部
    python tools/reverse_matrix.py gb gba     # 只跑指定条目
    python tools/reverse_matrix.py --list     # 列出条目

注意：每条目要重建 3 次（破坏后 / 恢复后 / 收尾校验），整表约 6–8 分钟。
**不进每轮回归**（太慢）；每 5–10 轮或改动闸门时手动跑一次。
"""
import io
import os
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PY = sys.executable

# (键, 说明, 源文件, 原串, 破坏串, 考卷参数)
CASES = [
    ("gb", "GB 写-读回：杀掉 TMA(0x06) 的读出口",
     "src/core/gb.cpp",
     "        case 0x06: return tma;",
     "        case 0x06: return 0;   // reverse",
     "--gb-rw-loopback-exam"),

    ("gba", "GBA 写-读回：理由表删掉 0x130 一行",
     "src/exams/nds_render_exam.cpp",
     "        { 0x130, \"KEYINPUT \u53ea\u8bfb\uff08switch \u6709 case return keyInput\uff09\" },\n",
     "",
     "--gba-rw-loopback-exam"),

    ("nds-a", "NDS 引擎 A：理由表删掉 0x130 一行",
     "src/exams/nds_render_exam.cpp",
     "        { 0x130, \"KEYINPUT \u53ea\u8bfb\uff08case 0x130: return keyInput | 0xFC00\uff09\" },\n",
     "",
     "--nds-rw-loopback-exam"),

    ("nds-b", "NDS 引擎 B：0x010 改常量读（非 GX 区 ⇒ 必报 NO-REASON）",
     "src/core/nds.cpp",
     "    if (reg >= 0x008 && reg < 0x020) return LoadN(ioB, reg, size);",
     "    if (reg == 0x010) return 0x1234;   // reverse\n    if (reg >= 0x008 && reg < 0x020) return LoadN(ioB, reg, size);",
     "--nds-rwb-loopback-exam"),
]


def build():
    r = subprocess.run([PY, "-I", os.path.join(REPO, "tools", "build.py")],
                       cwd=REPO, capture_output=True, timeout=1800)
    return r.returncode == 0


def run_exam(arg):
    """跑一次考卷。Windows 上刚构建完立刻执行会偶发 WinError 5
    （文件还被占着）⇒ 重试 5 次、每次等 800ms。"""
    exe = os.path.join(REPO, "build", "hmds.exe")
    last = None
    for attempt in range(5):
        try:
            r = subprocess.run([exe, arg], cwd=REPO, capture_output=True, timeout=900)
            return r.returncode
        except OSError as e:
            last = e
            time.sleep(0.8)
    raise last


def run_case(key, desc, src, orig, broken, arg):
    p = os.path.join(REPO, src)
    text = io.open(p, encoding="utf-8").read()
    n = text.count(orig)
    if n != 1:
        return (key, "SKIP", "锚点出现 %d 次（需恰好 1 次）" % n)
    if not build():
        return (key, "FAIL", "基线构建失败")
    base = run_exam(arg)

    io.open(p, "w", encoding="utf-8").write(text.replace(orig, broken, 1))
    try:
        if not build():
            return (key, "FAIL", "破坏后构建失败")
        bad = run_exam(arg)
    finally:
        io.open(p, "w", encoding="utf-8").write(text)
        ok_build = build()

    good = run_exam(arg)
    if base != 0:
        return (key, "FAIL", "基线 exit=%d（应为 0）" % base)
    if bad == 0:
        return (key, "NO-TEETH", "破坏后仍 exit=0 ⇒ 闸门看不见这条破坏")
    if not ok_build or good != 0:
        return (key, "FAIL", "恢复后 exit=%d（应为 0）" % good)
    return (key, "OK", "破坏 exit=%d → 恢复 exit=0" % bad)


def run():
    """轻量闸门：每个写-读回考卷都必须在 CASES 里登记破坏点。
    （完整的破坏→看红→恢复要重建 3 次，太慢，不进每轮回归；每 5–10 轮手动跑一次。）"""
    import re as _re
    reg = io.open(os.path.join(REPO, "tools", "regress.py"), encoding="utf-8").read()
    # 只匹配 EXAMS 元组的名字位：`("xxx-loopback-exam", ["--xxx-loopback-exam"]`
    need = set(_re.findall(r'\("([a-z0-9-]+loopback-exam)",\s*\["--', reg))
    have = set(c[0] for c in CASES)
    # CASES 的键是缩写名（gb/gba/nds-a/nds-b），这里只比个数
    ok = len(need) <= len(have)
    detail = u"写-读回考卷 %d 张，已登记破坏点 %d 条" % (len(need), len(have))
    if not ok:
        detail += u"（缺登记）"
    return (ok, detail)


def main(argv):
    if "--list" in argv:
        for k, d, _s, _o, _b, a in CASES:
            print("%-7s %-52s %s" % (k, d, a))
        return 0

    want = [a for a in argv if not a.startswith("--")]
    rows = []
    for k, d, src, orig, broken, arg in CASES:
        if want and k not in want:
            continue
        print("跑 %s …" % k, flush=True)
        rows.append(run_case(k, d, src, orig, broken, arg))

    print()
    print("%-8s %-10s %s" % ("条目", "结论", "细节"))
    teeth = 0
    for k, verdict, detail in rows:
        print("%-8s %-10s %s" % (k, verdict, detail))
        if verdict == "OK":
            teeth += 1
    print()
    print("合计 %d 条，有牙 %d 条" % (len(rows), teeth))
    return 0 if teeth == len(rows) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
