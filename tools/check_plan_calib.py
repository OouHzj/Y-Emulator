# -*- coding: utf-8 -*-
"""R1097: 校验路线图的校准段存在且结构完整（每项都带退出条件）。"""
import io, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PLAN = os.path.join(REPO, "docs", "PLAN_R587_R2000.md")


def scan():
    if not os.path.exists(PLAN):
        return [u"路线图不存在"]
    text = io.open(PLAN, encoding="utf-8").read()
    if u"R1101–R1150 校准" not in text:
        return [u"缺少 R1101–R1150 校准段"]
    seg = text.split(u"R1101–R1150 校准", 1)[1]
    # R1141c: 截到下一个 `## ` 标题 —— 否则后面新增章节的表会被误算进本段
    _cut = seg.find(u"\n## ")
    if _cut >= 0:
        seg = seg[:_cut]
    problems = []
    rows = 0
    for ln in seg.splitlines():
        if not ln.startswith("|"):
            continue
        cols = [c.strip() for c in ln.strip().strip("|").split("|")]
        if len(cols) < 3:
            continue
        if set(cols[0]) <= set("-: ") or cols[0] in (u"段",):
            continue
        rows += 1
        if len(cols) < 5:
            problems.append(u"校准行缺列（应含完成判据与退出条件）: %s" % cols[0])
    if rows < 4:
        problems.append(u"校准段只有 %d 行，应有 4 段" % rows)
    if u"退出条件" not in seg:
        problems.append(u"校准段没有「退出条件」列")
    return problems


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    problems = scan()
    print(u"路线图校准校验：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: R1101–R1150 校准段完整，每段都有退出条件")
    return 0


if __name__ == "__main__":
    sys.exit(main())
