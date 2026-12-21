# -*- coding: utf-8 -*-
"""R1063: docs/STATE.md 的三个计数由机器算出并回填。

三个数：
  regress 条目 —— regress.py 里 EXAMS 的条目数
  GATES 行     —— docs/GATES.md 的表格行数
  回归项数      —— 最近一次全量回归的实际项数（build/regress_last.json）

用法：
  python tools/sync_counts.py          # 回填
  python tools/sync_counts.py --check  # 只检查，不一致返回 1（供闸门用）
"""
import io, json, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATE = os.path.join(REPO, "docs", "STATE.md")
GATES = os.path.join(REPO, "docs", "GATES.md")
REG = os.path.join(REPO, "tools", "regress.py")
LAST = os.path.join(REPO, "build", "regress_last.json")


def count_exams():
    """与 regress.py 的 counts 闸门同一正则：带 CLI 标志的考试条目。"""
    src = io.open(REG, encoding="utf-8").read()
    return len(re.findall(r'\(\s*"([a-z0-9\-]+)"\s*,\s*\[\s*"--', src))


def count_gates():
    """与 regress.py 的 counts 闸门同一正则：| `名字` | 开头的行。"""
    text = io.open(GATES, encoding="utf-8").read()
    return len(re.findall(r'^\|\s*`[a-z0-9_\-]+`\s*\|', text, re.M))


def last_items():
    if not os.path.exists(LAST):
        return None, False
    d = json.load(io.open(last_path(), encoding="utf-8"))
    return d.get("items"), d.get("subset", False)


def state_path():
    """--state PATH 可覆盖，供 --selftest 指向临时副本。"""
    for i, a in enumerate(sys.argv):
        if a == "--state" and i + 1 < len(sys.argv):
            return sys.argv[i + 1]
    return STATE


def last_path():
    """--last PATH 可覆盖，供 selftest_write 指向临时副本。"""
    for i, a in enumerate(sys.argv):
        if a == "--last" and i + 1 < len(sys.argv):
            return sys.argv[i + 1]
    return LAST


def selftest_write():
    """反向验证：子集跑不得改写 STATE 的项数。"""
    import tempfile
    text = io.open(state_path(), encoding="utf-8").read()
    m = re.search(u"(\\d+) 项 0 失败", text)
    if not m:
        print(u"FAIL: STATE 里找不到项数，无法自检")
        return 1
    keep = m.group(1)
    # R1099f: 必须制造一个 gates 差异，否则 main() 会在写盘前就 return（旧缺陷不会暴露）
    mg = re.search(r"\|\s*GATES 行\s*\|\s*(\d+)\s*\|[^\n]*docs/GATES\.md", text)
    if not mg:
        print(u"FAIL: STATE 里找不到 GATES 行，无法自检")
        return 1
    real_gates = mg.group(1)
    forced = text[:mg.start(1)] + "999999" + text[mg.end(1):]
    fd, tmp_state = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp_state, "w", encoding="utf-8").write(forced)
    fd, tmp_last = tempfile.mkstemp(suffix=".json")
    os.close(fd)
    io.open(tmp_last, "w", encoding="utf-8").write(
        u'{"items": 4, "failed": 2, "subset": true}')
    argv_save = list(sys.argv)
    sys.argv = [sys.argv[0], "--state", tmp_state, "--last", tmp_last]
    buf = io.StringIO()
    import contextlib
    try:
        with contextlib.redirect_stdout(buf):
            main()
        after = io.open(tmp_state, encoding="utf-8").read()
    finally:
        sys.argv = argv_save
        for f in (tmp_state, tmp_last):
            try:
                os.remove(f)
            except Exception:
                pass
    m2 = re.search(u"(\\d+) 项 0 失败", after)
    got = m2.group(1) if m2 else u"?"
    mg2 = re.search(r"\|\s*GATES 行\s*\|\s*(\d+)\s*\|[^\n]*docs/GATES\.md", after)
    gates_after = mg2.group(1) if mg2 else u"?"
    if got == keep and gates_after == real_gates:
        print(u"OK: 反向验证通过 —— 子集跑未改写项数（仍为 %s），gates 已修回 %s"
              % (keep, real_gates))
        return 0
    print(u"FAIL: 项数 %s→%s（应保持），gates %s→%s（应修回 %s）"
          % (keep, got, "999999", gates_after, real_gates))
    return 1


def selftest():
    """反向验证：把 GATES 行 +1 写进临时副本，必须被检出。"""
    import tempfile
    text = io.open(state_path(), encoding="utf-8").read()
    m = re.search(r"\|\s*GATES 行\s*\|\s*(\d+)\s*\|[^\n]*docs/GATES\.md", text)
    if not m:
        print(u"FAIL: 找不到 GATES 行，无法自检")
        return 1
    bad = text[:m.start(1)] + "999999" + text[m.end(1):]   # R1077c: 绝不可能是真值
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    argv_save = list(sys.argv)
    sys.argv = [sys.argv[0], "--check", "--state", tmp]
    buf = io.StringIO()
    import contextlib
    try:
        with contextlib.redirect_stdout(buf):
            rc_bad = main()
    finally:
        sys.argv = argv_save
        try:
            os.remove(tmp)
        except Exception:
            pass
    detected = (rc_bad != 0)
    if detected:
        print(u"OK: 反向验证通过 —— GATES 行改错时确实报错")
        return 0
    print(u"FAIL: 项数改错却未被检出（校验逻辑失效）")
    return 1


def main():
    if "--selftest-write" in sys.argv:
        return selftest_write()
    if "--selftest" in sys.argv:
        return selftest()
    check = "--check" in sys.argv
    exams = count_exams()
    gates = count_gates()
    items, subset = last_items()

    text = io.open(state_path(), encoding="utf-8").read()
    cur_exams = re.search(r"\|\s*regress 条目\s*\|\s*(\d+)\s*\|", text)
    cur_gates = re.search(r"\|\s*GATES 行\s*\|\s*(\d+)\s*\|[^\n]*docs/GATES\.md", text)
    cur_items = re.search(u"(\\d+) 项 0 失败", text)
    now = {
        "regress": int(cur_exams.group(1)) if cur_exams else -1,
        "gates": int(cur_gates.group(1)) if cur_gates else -1,
        "items": int(cur_items.group(1)) if cur_items else -1,
    }
    # 子集跑的 items 不可用于回填全量项数
    want = {"regress": exams, "gates": gates,
            "items": now["items"] if subset else (items if items else now["items"])}

    diffs = []
    for k in ("regress", "gates", "items"):
        if want[k] != now[k]:
            diffs.append(u"%s: STATE 写 %s，实际 %s" % (k, now[k], want[k]))

    if check:
        if subset:
            print(u"注意：最近一次是子集跑，项数未校验")
        if diffs:
            for d in diffs:
                print(u"FAIL: " + d)
            return 1
        print(u"OK: STATE 三个计数与实际一致（regress %d / GATES %d / 项数 %d）"
              % (want["regress"], want["gates"], want["items"]))
        return 0

    if not diffs:
        print(u"无需改动（regress %d / GATES %d / 项数 %d）" % (want["regress"], want["gates"], want["items"]))
        return 0

    text = re.sub(r"(\|\s*regress 条目\s*\|\s*)\d+(\s*\|)", r"\g<1>%d\g<2>" % want["regress"], text, count=1)
    text = re.sub(r"(\|\s*GATES 行\s*\|\s*)\d+(\s*\|[^\n]*docs/GATES\.md)", r"\g<1>%d\g<2>" % want["gates"], text, count=1)
    # R1099: 必须用 want["items"]（子集跑时它等于现值），不能用原始 items
    if want["items"] > 0:
        text = re.sub(u"\\d+ 项 0 失败", u"%d 项 0 失败" % want["items"], text)
    io.open(state_path(), "w", encoding="utf-8").write(text)   # R1099g: 必须走 state_path()
    for d in diffs:
        print(u"已修正 " + d)
    return 0


if __name__ == "__main__":
    sys.exit(main())
