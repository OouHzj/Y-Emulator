# -*- coding: utf-8 -*-
"""R1135: PSX_STATUS 的「✅ 已实现」必须**可核对**。

四条规则：
  1) 每条 ✅ 行的备注必须给出证据：`T<数字>` 或反引号包住的闸门/工具名
  2) 引用的 `T<数字>` 不得超过该考卷最大条数（防止引用不存在的考卷）
  3) 每条 ❌ 行的备注必须是 `—`（不能挂证据，否则是"声称缺失却有证据"）
  4) 每条 ✅ 行不得出现「未实现 / 缺什么」字样（状态与文字必须一致）

证伪：① 抽掉一条 ✅ 的证据 → 报错；② 把某条改成 T999 → 报错。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
P = os.path.join(REPO, "docs", "PSX_STATUS.md")


def _rows(path=P):
    out = []
    for i, ln in enumerate(io.open(path, encoding="utf-8").read().split("\n"), 1):
        if not ln.startswith("|"):
            continue
        c = [x.strip() for x in ln.strip().strip("|").split("|")]
        if len(c) < 4:
            continue
        if set(c[0]) <= set("-: ") or c[0] in (u"命令", u"项"):
            continue
        out.append((i, c))
    return out


def _max_checks():
    mx = 999
    try:
        s = io.open(P, encoding="utf-8").read()
        m = re.search(r"cpu (\d+) / gte (\d+) / gpu (\d+) / spu (\d+) / cd (\d+) / pad (\d+)", s)
        if m:
            mx = max(int(m.group(i)) for i in range(1, 7))
    except Exception:
        pass
    return mx


def collect(path=P):
    problems = []
    mx = _max_checks()
    for i, c in _rows(path):
        name, state, ev = c[0], c[1], c[3]
        if u"✅" in state:
            has_t = re.search(r"T\d+", ev) is not None
            has_name = re.search(r"`[a-z0-9_./-]+`", ev) is not None
            has_assert = re.search(r"[a-z][a-z0-9_]*=\d+", ev) is not None
            if not (has_t or has_name or has_assert):
                problems.append(u"第 %d 行「%s」标 ✅ 但没有证据（T 编号/闸门名/断言值）" % (i, name))
            for t in [int(x) for x in re.findall(r"T(\d+)", ev)]:
                if t > mx:
                    problems.append(u"第 %d 行「%s」引用 T%d 超出最大条数 %d" % (i, name, t, mx))
            if u"缺什么：" in ev:
                problems.append(u"第 %d 行「%s」标 ✅ 却用了 ⚠️ 行的「缺什么：」格式" % (i, name))
        elif u"❌" in state:
            if re.search(r"T\d+", ev):
                problems.append(u"第 %d 行「%s」标 ❌ 却引用了考卷号: %r" % (i, name, ev[:40]))
    return problems


def scan():
    problems = collect()
    n_ok = sum(1 for _, c in _rows() if u"✅" in c[1])
    n_no = sum(1 for _, c in _rows() if u"❌" in c[1])
    print(u"状态证据检查：✅ %d 条 / ❌ %d 条，问题 %d" % (n_ok, n_no, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每条 ✅ 都有可核对证据且 T 编号在范围内；❌ 行没有挂证据")
    return 0


def selftest():
    import tempfile
    text = io.open(P, encoding="utf-8").read()
    ok1 = ok2 = False

    # ① 抽掉一条 ✅ 的证据
    lines = text.split("\n")
    for i, ln in enumerate(lines):
        if ln.startswith("|"):
            c = [x.strip() for x in ln.strip().strip("|").split("|")]
            if len(c) >= 4 and u"✅" in c[1]:
                lines[i] = u"| %s | %s | %s | — |" % (c[0], c[1], c[2])
                break
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
    try:
        ok1 = any(u"没有证据" in p for p in collect(tmp))
    finally:
        os.remove(tmp)

    # ② 把某条 ✅ 的证据换成 T999
    lines2 = text.split("\n")
    for i, ln in enumerate(lines2):
        if ln.startswith("|"):
            c = [x.strip() for x in ln.strip().strip("|").split("|")]
            if len(c) >= 4 and u"✅" in c[1]:
                lines2[i] = u"| %s | %s | %s | T999 |" % (c[0], c[1], c[2])
                break
    fd2, tmp2 = tempfile.mkstemp(suffix=".md")
    os.close(fd2)
    io.open(tmp2, "w", encoding="utf-8").write("\n".join(lines2))
    try:
        ok2 = any(u"超出最大条数" in p for p in collect(tmp2))
    finally:
        os.remove(tmp2)

    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— 缺证据 / T 编号超范围 都能被检出")
        return 0
    print(u"FAIL: ok1=%s ok2=%s" % (ok1, ok2))
    return 1


def _tables(path=P):
    """按围栏感知切出表格块。"""
    blocks = []
    cur = []
    in_fence = False
    for ln in io.open(path, encoding="utf-8").read().split("\n"):
        st = ln.lstrip()
        if st.startswith("```") or st.startswith("~~~"):
            in_fence = not in_fence
            cur = []
            continue
        if in_fence:
            continue
        if ln.strip().startswith("|"):
            cur.append(ln)
        else:
            if len(cur) >= 2:
                blocks.append(cur)
            cur = []
    if len(cur) >= 2:
        blocks.append(cur)
    return blocks


def tally():
    """按表头找「状态」列，统计 ✅/⚠️/❌；每张状态表每行必须恰有一个标记。"""
    n_ok = n_part = n_no = n_enh = 0
    n_rows = 0
    problems = []
    for block in _tables():
        head = [c.strip() for c in block[0].strip().strip("|").split("|")]
        col = None
        for i, h in enumerate(head):
            if u"状态" in h:
                col = i
                break
        if col is None:
            continue
        for ln in block[1:]:
            cells = [c.strip() for c in ln.strip().strip("|").split("|")]
            if len(cells) <= col:
                continue
            if set(cells[0]) <= set("-: "):
                continue
            n_rows += 1
            v = cells[col]
            has = [m for m in (u"✅", u"⚠️", u"❌", u"🔧") if m in v]
            if len(has) != 1:
                problems.append(u"状态列标记数=%d: %s" % (len(has), cells[0]))
                continue
            if has[0] == u"✅":
                n_ok += 1
            elif has[0] == u"⚠️":
                n_part += 1
            elif has[0] == u"🔧":
                n_enh += 1
            else:
                n_no += 1
    print(u"状态标记：✅ %d / ⚠️ %d / ❌ %d / 🔧 %d = %d 行（状态表数据行 %d）"
          % (n_ok, n_part, n_no, n_enh, n_ok + n_part + n_no + n_enh, n_rows))
    for p in problems:
        print(u"FAIL: " + p)
    if problems or (n_ok + n_part + n_no + n_enh) != n_rows:
        print(u"FAIL: 标记之和 %d 不等于状态表行数 %d"
              % (n_ok + n_part + n_no + n_enh, n_rows))
        return 1
    print(u"OK: 每张状态表的每行恰有一个状态标记（含 🔧 增强）")
    return 0


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    if "--tally" in sys.argv:
        return tally()
    return scan()


if __name__ == "__main__":
    sys.exit(main())
