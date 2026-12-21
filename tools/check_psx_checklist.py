# -*- coding: utf-8 -*-
"""R1094: 体检清单必须"每一项都真的有人管"。

规则：
  1) 清单里点名的每个闸门，必须在 docs/GATES.md 里存在；
  2) 清单里点名的每个工具脚本，必须真的存在于 tools/；
  3) 现有的文档检查工具必须至少被清单覆盖一次（防止漏登记）。
用法：python tools/check_psx_checklist.py [--selftest]
"""
import io, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LIST = os.path.join(REPO, "docs", "PSX_CHECKLIST.md")
GATES = os.path.join(REPO, "docs", "GATES.md")

REQUIRED_TOOLS = [
    "check_psx_status.py", "check_status_rows.py", "check_notes_tags.py",
    "check_gte_ref.py", "verify_psx_quad.py", "check_psx_blocks.py",
    "check_crossrefs.py", "sync_counts.py", "check_docs.py",
    "check_build_fresh.py", "check_traces.py",
]


def scan(path=LIST):
    problems = []
    if not os.path.exists(path):
        return [u"清单文件不存在: %s" % path]
    text = io.open(path, encoding="utf-8").read()
    gates_src = io.open(GATES, encoding="utf-8").read()
    gate_names = set(re.findall(r"^\|\s*`([a-z0-9_\-]+)`\s*\|", gates_src, re.M))

    # 1) 清单里的闸门必须存在
    for g in set(re.findall(r"\|\s*`([a-z0-9_\-]+)`\s*\|\s*$", text, re.M)):
        if g not in gate_names:
            problems.append(u"闸门不存在于 GATES.md: %s" % g)
    # 2) 清单里的工具必须存在
    for t in set(re.findall(r"([a-z_0-9]+\.py)", text)):
        if not os.path.exists(os.path.join(REPO, "tools", t)):
            problems.append(u"工具不存在: %s" % t)
    # 3) 必需工具都要被覆盖
    for t in REQUIRED_TOOLS:
        if t not in text:
            problems.append(u"清单漏登记必需工具: %s" % t)
    return problems


def selftest():
    """在临时副本上把某个闸门名改坏，必须被检出。"""
    import tempfile
    text = io.open(LIST, encoding="utf-8").read()
    if u"`psx-quad`" not in text:
        print(u"FAIL: 找不到可篡改的闸门名，无法自检")
        return 1
    bad = text.replace(u"`psx-quad`", u"`psxquadx`", 1)   # 全小写才会被正则匹配
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        problems = scan(tmp)
        detected = len(problems) > 0
    finally:
        try:
            os.remove(tmp)
        except Exception:
            pass
    if detected:
        print(u"OK: 反向验证通过 —— 闸门名写错时确实报错")
        return 0
    print(u"FAIL: 闸门名写错却未被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"体检清单校验：%d 个工具为必需项，问题 %d" % (len(REQUIRED_TOOLS), len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 清单里每项都有真实工具与闸门支撑")
    return 0


if __name__ == "__main__":
    sys.exit(main())
