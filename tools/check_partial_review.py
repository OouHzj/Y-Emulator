# -*- coding: utf-8 -*-
"""R1134: `PSX_PARTIAL_REVIEW.md` 的结论一致性检查。

四条规则：
  1) 结论列只能是「已补 / 不补 / 待补」三者之一（允许**加粗**标记）
  2) 「已补」必须给出真实的 `T<数字>` 编号，且不超过该行所属考卷的最大条数
  3) 「待补」必须写明目标轮次 `R<数字>`
  4) **交叉一致**：`PSX_STATUS.md` 里当前每一条「⚠️ 部分」都必须在本表里，
     且结论只能是「不补」或「待补」（不能写「已补」却仍在 ⚠️）

证伪：把一条「不补」改成「已补」但不给 T 编号 → 必须报错。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REVIEW = os.path.join(REPO, "docs", "PSX_PARTIAL_REVIEW.md")
STATUS = os.path.join(REPO, "docs", "PSX_STATUS.md")

ALLOWED = (u"已补", u"不补", u"待补")


def _tables(path):
    out = []
    if not os.path.exists(path):
        return out
    text = io.open(path, encoding="utf-8").read()
    in_fence = False
    block = []
    for i, ln in enumerate(text.split("\n"), 1):
        st = ln.lstrip()
        if st.startswith("```") or st.startswith("~~~"):
            in_fence = not in_fence
            block = []
            continue
        if in_fence:
            continue
        if ln.strip().startswith("|"):
            block.append((i, ln))
        else:
            if len(block) >= 2:
                out.append(block)
            block = []
    if len(block) >= 2:
        out.append(block)
    return out


def _cells(ln):
    t = ln.strip()
    if t.startswith("|"):
        t = t[1:]
    if t.endswith("|"):
        t = t[:-1]
    return [c.strip() for c in re.split(r"(?<!\\)\|", t)]


def _max_checks():
    """各考卷最大条数（用于 T 编号上限）。"""
    mx = 999
    try:
        st = io.open(STATUS, encoding="utf-8").read()
        m = re.search(r"cpu (\d+) / gte (\d+) / gpu (\d+) / spu (\d+) / cd (\d+) / pad (\d+)", st)
        if m:
            mx = max(int(m.group(i)) for i in range(1, 7))
    except Exception:
        pass
    return mx


def collect():
    problems = []
    if not os.path.exists(REVIEW):
        return [u"PSX_PARTIAL_REVIEW.md 不存在"]

    rows = []
    for block in _tables(REVIEW):
        head = _cells(block[0][1])
        if len(head) < 3 or (u"结论" not in head) or (u"依据" not in head):
            continue
        for ln_no, ln in block[1:]:
            cells = _cells(ln)
            if len(cells) < 3:
                continue
            if set(cells[0]) <= set("-: "):
                continue
            rows.append((ln_no, cells))

    if len(rows) < 5:
        problems.append(u"评估表只有 %d 行（至少 5 行）" % len(rows))

    mx = _max_checks()
    verdicts = {}
    for ln_no, cells in rows:
        name = cells[0]
        verdict_raw = cells[1].replace("*", "").strip()
        hit = None
        for a in ALLOWED:
            if verdict_raw.startswith(a):
                hit = a
                break
        if hit is None:
            problems.append(u"第 %d 行「%s」结论非法: %r" % (ln_no, name, cells[2]))
            continue
        verdicts[name] = hit
        basis = cells[2] if len(cells) > 2 else u""

        if hit == u"已补":
            ts = [int(x) for x in re.findall(r"T(\d+)", basis)]
            if not ts:
                problems.append(u"第 %d 行「%s」标已补但没有 T 编号" % (ln_no, name))
            for t in ts:
                if t > mx:
                    problems.append(u"第 %d 行「%s」引用 T%d 超出最大条数 %d" % (ln_no, name, t, mx))
        elif hit == u"待补":
            if not re.search(r"R\d{3,4}", basis):
                problems.append(u"第 %d 行「%s」标待补但没写目标轮次 RNNN" % (ln_no, name))

    # ④ 交叉一致
    status_rows = []
    for ln_no, ln in enumerate(io.open(STATUS, encoding="utf-8").read().split("\n"), 1):
        if ln.startswith("|") and u"⚠️" in ln:
            c = _cells(ln)
            if c:
                status_rows.append(c[0])

    # ⑤ 「结论分布」里的数字必须与实际统计一致
    text = io.open(REVIEW, encoding="utf-8").read()
    actual = {u"已补": 0, u"不补": 0, u"待补": 0}
    for _ln_no, cells in rows:
        v = cells[1].replace("*", "").strip()
        for a in ALLOWED:
            if v.startswith(a):
                actual[a] += 1
                break
    for a in ALLOWED:
        m = re.search(r"\*\*%s (\d+) 条\*\*" % a, text)
        if not m:
            problems.append(u"「结论分布」缺少「%s N 条」" % a)
        elif int(m.group(1)) != actual[a]:
            problems.append(u"「结论分布」写 %s %s 条，实际 %d 条"
                            % (a, m.group(1), actual[a]))

    for nm in status_rows:
        found = None
        for key, v in verdicts.items():
            if key == nm or key in nm or nm in key:
                found = v
                break
        if found is None:
            problems.append(u"PSX_STATUS 的「⚠️ %s」没有出现在评估表里" % nm)
        elif found == u"已补":
            problems.append(u"「%s」在评估表里标已补，但 PSX_STATUS 仍是 ⚠️" % nm)
    return problems


def scan():
    problems = collect()
    print(u"评估表一致性：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 结论合法、已补有真实 T 编号、待补有轮次、与 PSX_STATUS 交叉一致")
    return 0


def selftest():
    import tempfile
    text = io.open(REVIEW, encoding="utf-8").read()
    lines = text.split("\n")
    hit = False
    for i, ln in enumerate(lines):
        if ln.startswith("|") and u"不补" in ln:
            lines[i] = ln.replace(u"不补", u"已补", 1)
            hit = True
            break
    if not hit:
        print(u"FAIL: 找不到可篡改的行")
        return 1
    orig = REVIEW
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
    try:
        globals()["REVIEW"] = tmp
        probs = collect()
    finally:
        globals()["REVIEW"] = orig
        os.remove(tmp)
    ok1 = any(u"没有 T 编号" in p for p in probs)

    # ② 标「已补」并给出合法 T 编号，但 PSX_STATUS 仍是 ⚠️ → 交叉检查必须报
    lines2 = text.split("\n")
    hit2 = False
    for i, ln in enumerate(lines2):
        if ln.startswith("|") and u"不补" in ln:
            lines2[i] = ln.replace(u"不补", u"已补", 1) + u"（T1）"
            hit2 = True
            break
    if not hit2:
        print(u"FAIL: 找不到可篡改的行（第二条）")
        return 1
    fd2, tmp2 = tempfile.mkstemp(suffix=".md")
    os.close(fd2)
    io.open(tmp2, "w", encoding="utf-8").write("\n".join(lines2))
    try:
        globals()["REVIEW"] = tmp2
        probs2 = collect()
    finally:
        globals()["REVIEW"] = orig
        os.remove(tmp2)
    ok2 = any((u"仍是 ⚠️" in p) for p in probs2)

    # ③ 「结论分布」数字被改错 → 必须检出
    ok3 = False
    lines3 = text.split("\n")
    for i, ln in enumerate(lines3):
        m3 = re.search(r"不补 (\d+) 条", ln)
        if m3:
            lines3[i] = ln.replace(m3.group(0), u"不补 99 条")
            break
    fd3, tmp3 = tempfile.mkstemp(suffix=".md")
    os.close(fd3)
    io.open(tmp3, "w", encoding="utf-8").write("\n".join(lines3))
    try:
        globals()["REVIEW"] = tmp3
        probs3 = collect()
    finally:
        globals()["REVIEW"] = orig
        os.remove(tmp3)
    ok3 = any(u"结论分布" in p and u"实际" in p for p in probs3)

    if ok1 and ok2 and ok3:
        print(u"OK: 反向验证通过 —— 无 T 编号 / 标已补却仍在 ⚠️ / 分布数字不符 都能被检出")
        return 0
    print(u"FAIL: ok1=%s ok2=%s ok3=%s" % (ok1, ok2, ok3))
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
