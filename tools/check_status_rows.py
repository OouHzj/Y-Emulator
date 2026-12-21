# -*- coding: utf-8 -*-
"""R1082: PSX_STATUS 逐行体检 —— 状态标记与证据必须自洽。

规则：
  A) 已实现行（打勾/扳手）必须给出证据：至少一个 T 编号，或一个反引号引用
  B) 缺失行（叉）不得引用任何 T 编号（没实现就不该有断言支撑）
  C) 部分行（感叹号）必须写明「部分」或「未验证」
"""
import io, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "PSX_STATUS.md")

OK_MARK = u"\u2705"     # 勾
WARN_MARK = u"\u26a0"   # 感叹号
BAD_MARK = u"\u274c"    # 叉
TOOL_MARK = u"\U0001f527"  # 扳手

HEAD_WORDS = (u"部件", u"项", u"口径", u"优先", u"类别")


def scan(path):
    """返回问题列表（供 main 与 selftest 共用）。"""
    lines = io.open(path, encoding="utf-8").read().split("\n")
    problems = []
    checked = 0
    for ln in lines:
        s = ln.strip()
        if not s.startswith("|"):
            continue
        cells = [c.strip() for c in s.strip("|").split("|")]
        if len(cells) < 4:
            continue
        head = cells[0]
        if set(head) <= set("-: ") or head in HEAD_WORDS:
            continue
        status = cells[1]
        evidence = " ".join(cells[2:])
        checked += 1
        has_t = re.search(r"T\d+", evidence) is not None
        has_ref = "`" in evidence
        if (OK_MARK in status) or (TOOL_MARK in status):
            if not (has_t or has_ref):
                problems.append(u"缺证据（已实现行既无 T 编号也无反引号引用）：%s" % head)
        elif BAD_MARK in status:
            if has_t:
                problems.append(u"缺失行却引用了 T 编号：%s" % head)
        elif WARN_MARK in status:
            if (u"部分" not in status) and (u"部分" not in evidence) and (u"未验证" not in evidence):
                problems.append(u"部分行未写明「部分/未验证」：%s" % head)
        if cells[2].isdigit():
            cap = int(cells[2])
            ts = [int(x) for x in re.findall(r"T(\d+)", evidence)]
            if ts and max(ts) > cap:
                problems.append(u"引用了 T%d，但该行考卷列写 %d：%s" % (max(ts), cap, head))
    return checked, problems


def selftest():
    """反向验证：把某行的 T 编号改大，必须被检出。"""
    import tempfile
    text = io.open(DOC, encoding="utf-8").read()
    m = re.search(r"\|\s*\d+\s*\|\s*T\d+", text)
    if not m:
        print(u"FAIL: 找不到可篡改的行，无法自检")
        return 1
    idx = text.find(u"T", m.start())
    bad = text[:idx + 1] + u"99" + text[idx + 2:]
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        _, problems = scan(tmp)
        detected = len(problems) > 0
    finally:
        try:
            os.remove(tmp)
        except Exception:
            pass
    if detected:
        print(u"OK: 反向验证通过 —— T 编号越界时确实报错")
        return 0
    print(u"FAIL: T 编号改大却未被检出")
    return 1


def main():
    if "--selftest" in sys.argv:
        try:
            sys.stdout.reconfigure(encoding="utf-8")
        except Exception:
            pass
        return selftest()
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    lines = io.open(DOC, encoding="utf-8").read().split("\n")
    problems = []
    checked = 0
    for ln in lines:
        s = ln.strip()
        if not s.startswith("|"):
            continue
        cells = [c.strip() for c in s.strip("|").split("|")]
        if len(cells) < 4:
            continue
        head = cells[0]
        if set(head) <= set("-: ") or head in HEAD_WORDS:
            continue
        status = cells[1]
        evidence = " ".join(cells[2:])
        checked += 1
        has_t = re.search(r"T\d+", evidence) is not None
        has_ref = "`" in evidence
        if (OK_MARK in status) or (TOOL_MARK in status):
            if not (has_t or has_ref):
                problems.append(u"缺证据（已实现行既无 T 编号也无反引号引用）：%s" % head)
        elif BAD_MARK in status:
            if has_t:
                problems.append(u"缺失行却引用了 T 编号：%s" % head)
        elif WARN_MARK in status:
            if (u"部分" not in status) and (u"部分" not in evidence) and (u"未验证" not in evidence):
                problems.append(u"部分行未写明「部分/未验证」：%s" % head)
        # D：考卷列是纯数字时，T 编号不得超过它
        if cells[2].isdigit():
            cap = int(cells[2])
            ts = [int(x) for x in re.findall(r"T(\d+)", evidence)]
            if ts and max(ts) > cap:
                problems.append(u"引用了 T%d，但该行考卷列写 %d：%s" % (max(ts), cap, head))
    print(u"PSX_STATUS 行体检：检查 %d 行，问题 %d" % (checked, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 状态标记与证据自洽")
    return 0


if __name__ == "__main__":
    sys.exit(main())
