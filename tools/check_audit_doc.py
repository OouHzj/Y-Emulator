# -*- coding: utf-8 -*-
"""R1167: 审计方法文档的一致性检查。

规则：
  1) `docs/AUDIT_METHOD.md` 必须提到三套检查器（msx-regs / msx-ports / msx-psg）的文件名
  2) 提到的每个 `tools/*.py` 必须**真实存在**
  3) 必须包含「三步做法」「坑」「模板」三节（结构不能塌）
  4) 提到「限制守卫」概念

证伪：把某个文件名改成不存在的 → 必须报。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "AUDIT_METHOD.md")

REQUIRED_TOOLS = (u"check_msx_regs.py", u"check_msx_ports.py", u"check_msx_psg.py",
                   u"check_msx_save_fields.py")
REQUIRED_SECTIONS = (u"三步做法", u"坑", u"模板", u"存档字段")


def collect(path=DOC):
    problems = []
    if not os.path.exists(path):
        return [u"AUDIT_METHOD.md 不存在"]
    text = io.open(path, encoding="utf-8").read()

    for t in REQUIRED_TOOLS:
        if t not in text:
            problems.append(u"没提到检查器 %s" % t)
        elif not os.path.exists(os.path.join(REPO, "tools", t)):
            problems.append(u"提到的检查器不存在: %s" % t)

    for sec in REQUIRED_SECTIONS:
        if sec not in text:
            problems.append(u"缺少章节关键词「%s」" % sec)

    if u"限制守卫" not in text:
        problems.append(u"没讲「限制守卫」")

    # 所有提到的 tools/*.py 都必须存在
    for name in set(re.findall(r"([A-Za-z0-9_]+\.py)", text)):
        if name in REQUIRED_TOOLS:
            continue
        if name.startswith(u"_"):
            continue          # R1167b: 模板里的 <core>_ports.py 这类占位符不算真实文件
        if not os.path.exists(os.path.join(REPO, "tools", name)):
            problems.append(u"文中提到的 %s 不存在" % name)
    return problems


def scan():
    problems = collect()
    print(u"审计方法文档检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 方法文档结构完整，引用的检查器都真实存在")
    return 0


def selftest():
    import tempfile
    text = io.open(DOC, encoding="utf-8").read()
    lines = text.split("\n")
    for i, ln in enumerate(lines):
        if u"check_msx_regs.py" in ln:
            lines[i] = ln.replace(u"check_msx_regs.py", u"check_nonexistent_xyz.py")
            break
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
    try:
        probs = collect(tmp)
        ok = any(u"不存在" in p for p in probs)
    finally:
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 引用不存在的检查器会被检出")
        return 0
    print(u"FAIL: 未检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    return scan()


if __name__ == "__main__":
    sys.exit(main())
