# -*- coding: utf-8 -*-
"""R1127: 文档覆盖检查 —— `docs/` 下每一份 .md 都必须「有校验器」或「有豁免理由」。

规则：
  1) `docs/*.md` 每个文件必须被 `docs/DOC_CHECKS.md` 的某一行覆盖（精确名或通配）
  2) 「有校验器」的行，校验器文件必须存在
  3) 「豁免」的行，理由列必须非空（不许写"暂无"）
  4) 表里列出的文档必须真实存在（防止删了文档留下幽灵条目）

证伪能力：新增一个未登记的 .md → 必须报错。
"""
import fnmatch
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(REPO, "docs")
TABLE = os.path.join(DOCS, "DOC_CHECKS.md")
TOOLS = os.path.join(REPO, "tools")

EXEMPT_WORDS = (u"豁免", u"—")


def parse_table(path=TABLE):
    """返回 [(pattern, checker, reason)]"""
    rows = []
    if not os.path.exists(path):
        return rows
    for ln in io.open(path, encoding="utf-8").read().splitlines():
        if not ln.startswith("|"):
            continue
        cols = [c.strip() for c in ln.strip().strip("|").split("|")]
        if len(cols) < 3:
            continue
        if set(cols[0]) <= set("-: ") or cols[0] in (u"文档",):
            continue
        rows.append((cols[0].strip("`"), cols[1].strip("`"), cols[2]))
    return rows


def collect(path=TABLE):
    problems = []
    rows = parse_table(path)
    if not rows:
        return [u"DOC_CHECKS.md 不存在或没有数据行"]

    # 4) 列出的文档必须存在
    for pat, chk, reason in rows:
        if any(ch in pat for ch in "*?["):
            if not any(fnmatch.fnmatch(f, pat) for f in os.listdir(DOCS)):
                problems.append(u"条目指向的文档不存在: %s" % pat)
        else:
            if not os.path.exists(os.path.join(DOCS, pat)):
                problems.append(u"条目指向的文档不存在: %s" % pat)

    # 2) 校验器必须存在
    for pat, chk, reason in rows:
        if chk in EXEMPT_WORDS or chk == u"—":
            continue
        p = os.path.join(TOOLS, chk)
        if not os.path.exists(p):
            problems.append(u"校验器不存在: %s（行 %s）" % (chk, pat))

    # 3) 豁免必须有理由
    for pat, chk, reason in rows:
        if chk in EXEMPT_WORDS or chk == u"—":
            if not reason or len(reason) < 6 or reason in (u"暂无", u"待补"):
                problems.append(u"豁免没写清理由: %s" % pat)

    # 3b) 豁免不得超过总条数的一半 —— 否则全改成豁免就能绕过
    n_exempt = 0
    for pat, chk, reason in rows:
        if chk in EXEMPT_WORDS or chk == u"—":
            n_exempt += 1
    if len(rows) > 0 and n_exempt * 2 > len(rows):
        problems.append(u"豁免条数 %d / %d 超过一半 —— 豁免被滥用" % (n_exempt, len(rows)))

    # 1) 每个 docs/*.md 都要被覆盖
    covered = []
    for f in sorted(os.listdir(DOCS)):
        if not f.endswith(".md"):
            continue
        hit = False
        for pat, chk, reason in rows:
            if fnmatch.fnmatch(f, pat):
                hit = True
                break
        if not hit:
            problems.append(u"文档没有登记: %s" % f)
        else:
            covered.append(f)

    return problems


def scan(path=TABLE):
    problems = collect(path)
    n_docs = len([f for f in os.listdir(DOCS) if f.endswith(".md")])
    n_rows = len(parse_table(path))
    print(u"文档覆盖检查：docs 下 %d 份 .md，登记 %d 条，问题 %d"
          % (n_docs, n_rows, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每份文档都有校验器或明确豁免，校验器都存在")
    return 0


def selftest():
    """反向验证：
       ① 造一个未登记的临时文档 → 必须被检出；
       ② 造一条指向不存在校验器的行 → 必须被检出；
       ③ 造一条没写理由的豁免 → 必须被检出。
    """
    import tempfile
    fake_doc = os.path.join(DOCS, "zz_unregistered_test.md")
    io.open(fake_doc, "w", encoding="utf-8").write(u"# test\n")
    try:
        bad1 = any(u"没有登记" in p for p in collect())
    finally:
        os.remove(fake_doc)

    # ②③ 用临时表
    base = io.open(TABLE, encoding="utf-8").read()
    lines = base.split("\n")
    lines.append(u"| `STATE.md` | `zz_no_such_checker.py` | 测试 |")
    lines.append(u"| `STATE.md` | — | 短 |")
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
    try:
        probs = collect(tmp)
        bad2 = any(u"校验器不存在" in p for p in probs)
        bad3 = any(u"豁免没写清理由" in p for p in probs)
    finally:
        os.remove(tmp)

    # ④ 全改成豁免 → 必须被「超过一半」规则拒绝
    lines4 = base.split("\n")
    out4 = []
    for ln in lines4:
        if ln.startswith("|") and "`check_" in ln:
            cols = [c.strip() for c in ln.strip().strip("|").split("|")]
            cols[1] = u"—"
            cols[2] = u"临时测试改为豁免（理由足够长）"
            out4.append(u"| " + u" | ".join(cols) + u" |")
        else:
            out4.append(ln)
    fd4, tmp4 = tempfile.mkstemp(suffix=".md")
    os.close(fd4)
    io.open(tmp4, "w", encoding="utf-8").write("\n".join(out4))
    try:
        probs4 = collect(tmp4)
        bad4 = any(u"超过一半" in p for p in probs4)
    finally:
        os.remove(tmp4)

    if bad1 and bad2 and bad3 and bad4:
        print(u"OK: 反向验证通过 —— 未登记文档/缺失校验器/无理由豁免/豁免超半 都能被检出")
        return 0
    print(u"FAIL: bad1=%s bad2=%s bad3=%s bad4=%s" % (bad1, bad2, bad3, bad4))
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
