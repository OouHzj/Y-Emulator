# -*- coding: utf-8 -*-
"""R1128: 通用 Markdown 体检 —— 给「没有专门校验器」的文档一个最低保障。

四条规则：
  1) 相对链接必须指向真实文件（坏链会让读者点进 404）
  2) 标题层级不许跳级（h1 → h3）——**必须跳过围栏代码块**，
     否则代码里的 `# 注释` 会被当成一级标题
  3) 不许留 TODO / TBD / FIXME / 待填 占位（`ROUNDS.md` 豁免：它是生成的历史日志，
     里面可能引用当时的 TODO 文本）
  4) 非空、且以换行结尾

证伪：造一份同时含坏链、跳级标题、TODO 的临时文档，三条都必须被检出。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = os.path.join(REPO, "docs")

PLACEHOLDER = re.compile(r"\bTODO\b|\bTBD\b|\bFIXME\b|\u5f85\u586b")
PLACEHOLDER_EXEMPT = {u"ROUNDS.md"}


def _split_row(ln):
    t = ln.strip()
    if t.startswith("|"):
        t = t[1:]
    if t.endswith("|"):
        t = t[:-1]
    return re.split(r"(?<!\\)\|", t)


def _table_problems(name, text):
    """表格列数必须与表头一致（跳过围栏代码块）。"""
    out = []
    in_fence = False
    block = []

    def flush():
        if len(block) < 2:
            return
        n = len(_split_row(block[0][1]))
        for ln_no, row in block[1:]:
            if len(_split_row(row)) != n:
                out.append(u"表格列数不一致: %s 第 %d 行 %d 列（表头 %d）"
                           % (name, ln_no, len(_split_row(row)), n))
                return

    for i, ln in enumerate(text.split("\n"), 1):
        st = ln.lstrip()
        if st.startswith("```") or st.startswith("~~~"):
            in_fence = not in_fence
            flush()
            block = []
            continue
        if in_fence:
            continue
        if ln.strip().startswith("|"):
            block.append((i, ln))
        else:
            flush()
            block = []
    flush()
    return out


def _fence_problems(name, text):
    """围栏必须成对、且用同一种字符闭合。"""
    out = []
    open_at = 0
    open_ch = u""
    for i, ln in enumerate(text.split("\n"), 1):
        st = ln.lstrip()
        for ch in ("```", "~~~"):
            if st.startswith(ch):
                if open_at == 0:
                    open_at = i
                    open_ch = ch
                elif open_ch == ch:
                    open_at = 0
                    open_ch = u""
                else:
                    out.append(u"围栏字符不匹配: %s 第 %d 行（开的是 %s）" % (name, i, open_ch))
                break
    if open_at:
        out.append(u"围栏未闭合: %s 第 %d 行（%s）" % (name, open_at, open_ch))
    return out


def _heading_problems(name, text):
    """恰好一个 H1；同级标题不重复。"""
    out = []
    h1 = []
    seen = {}
    in_fence = False
    for i, ln in enumerate(text.split("\n"), 1):
        st = ln.lstrip()
        if st.startswith("```") or st.startswith("~~~"):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        m = re.match(r"^(#{1,6})\s+(.*)$", ln)
        if not m:
            continue
        lv = len(m.group(1))
        title = m.group(2).strip()
        if lv == 1:
            h1.append(i)
        key = (lv, title)
        if key in seen:
            out.append(u"标题重复: %s 「%s」（第 %d 与 %d 行）" % (name, title[:30], seen[key], i))
        else:
            seen[key] = i
    if len(h1) != 1:
        out.append(u"H1 数量为 %d（应为 1）: %s" % (len(h1), name))
    return out


def collect(paths=None):
    problems = []
    if paths is None:
        paths = [os.path.join(DOCS, f) for f in sorted(os.listdir(DOCS)) if f.endswith(".md")]

    for path in paths:
        name = os.path.basename(path)
        if not os.path.exists(path):
            problems.append(u"文件不存在: %s" % name)
            continue
        text = io.open(path, encoding="utf-8").read()
        if not text.strip():
            problems.append(u"空文件: %s" % name)
            continue
        if not text.endswith("\n"):
            problems.append(u"结尾没有换行: %s" % name)

        # 1) 相对链接
        for m in re.finditer(r"\[[^\]]*\]\(([^)]+)\)", text):
            tgt = m.group(1).strip()
            if not tgt or tgt.startswith(("http://", "https://", "#", "mailto:")):
                continue
            tgt = tgt.split("#", 1)[0]
            if not tgt:
                continue
            if not os.path.exists(os.path.normpath(os.path.join(DOCS, tgt))):
                problems.append(u"坏链: %s -> %s" % (name, m.group(1)))

        # 2) 标题层级（跳过围栏代码块）
        level = 0
        in_fence = False
        for ln in text.split("\n"):
            st = ln.lstrip()
            if st.startswith("```") or st.startswith("~~~"):
                in_fence = not in_fence
                continue
            if in_fence:
                continue
            m = re.match(r"^(#{1,6})\s", ln)
            if not m:
                continue
            n = len(m.group(1))
            if level and n > level + 1:
                problems.append(u"标题跳级 %d→%d: %s（%s）" % (level, n, ln.strip()[:40], name))
                break
            level = n

        # 3) 表格列数
        problems.extend(_table_problems(name, text))

        # 5) 围栏成对 / 6) H1 唯一 / 7) 标题不重复
        problems.extend(_fence_problems(name, text))
        problems.extend(_heading_problems(name, text))

        # 8) 占位符
        if name not in PLACEHOLDER_EXEMPT:
            hits = PLACEHOLDER.findall(text)
            if hits:
                problems.append(u"占位符 %s x%d（%s）" % (sorted(set(hits)), len(hits), name))
    return problems


def scan():
    problems = collect()
    n = len([f for f in os.listdir(DOCS) if f.endswith(".md")])
    print(u"Markdown 体检：%d 份，问题 %d" % (n, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 无坏链、无跳级、无重复标题、无占位符、表格列数一致、围栏成对、H1 唯一")
    return 0


def selftest():
    import tempfile
    d = tempfile.mkdtemp()
    p = os.path.join(d, "zz_bad.md")
    io.open(p, "w", encoding="utf-8").write(
        u"# 标题\n\n"
        u"### 跳级到这里\n\n"
        u"见 [坏链](no_such_file_zz.md)\n\n"
        u"TODO: 待补\n")
    try:
        probs = collect([p])
        bad_link = any(u"坏链" in x for x in probs)
        bad_jump = any(u"标题跳级" in x for x in probs)
        bad_ph = any(u"占位符" in x for x in probs)
        # ⑤ 表格列数
        p2 = os.path.join(d, "zz_bad_table.md")
        io.open(p2, "w", encoding="utf-8").write(
            u"| a | b |\n|---|---|\n| 1 | 2 | 3 |\n")
        try:
            probs2 = collect([p2])
            bad_tbl = any(u"表格列数" in x for x in probs2)
        finally:
            try:
                os.remove(p2)
            except Exception:
                pass
        # ⑥ 围栏未闭合
        p3 = os.path.join(d, "zz_bad_fence.md")
        io.open(p3, "w", encoding="utf-8").write(u"# T\n\n```\ncode\n")
        try:
            bad_fence = any(u"围栏未闭合" in x for x in collect([p3]))
        finally:
            try:
                os.remove(p3)
            except Exception:
                pass
        # ⑦ 两个 H1
        p4 = os.path.join(d, "zz_bad_h1.md")
        io.open(p4, "w", encoding="utf-8").write(u"# A\n\n# B\n")
        try:
            bad_h1 = any(u"H1 数量" in x for x in collect([p4]))
        finally:
            try:
                os.remove(p4)
            except Exception:
                pass
    finally:
        try:
            os.remove(p)
            os.rmdir(d)
        except Exception:
            pass
    if bad_link and bad_jump and bad_ph and bad_tbl and bad_fence and bad_h1:
        print(u"OK: 反向验证通过 —— 坏链/跳级/占位符/表格列数/围栏/H1 都能被检出")
        return 0
    print(u"FAIL: link=%s jump=%s ph=%s table=%s fence=%s h1=%s"
          % (bad_link, bad_jump, bad_ph, bad_tbl, bad_fence, bad_h1))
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
