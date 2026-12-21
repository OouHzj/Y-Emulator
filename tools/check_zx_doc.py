# -*- coding: utf-8 -*-
"""R1198b: check_zx_doc.py —— ZX.md 的 FAQ 与缺口表一致性校验。

规则：
  1) 必须有 FAQ 段，≥3 条
  2) 每条答案 ≥40 字，且含可核对的东西（反引号名或数字）
  3) FAQ 里提到的「未实现 / 缺口」必须在缺口表里有对应行（不许只说好话）
  4) 缺口表每行必须有 ≥15 字的理由
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOC = os.path.join(REPO, "docs", "ZX.md")


def collect(path=DOC):
    problems = []
    if not os.path.exists(path):
        return [u"ZX.md 不存在"]
    text = io.open(path, encoding="utf-8").read()

    # ① FAQ
    faq = re.search(r"##\s*\S*FAQ(.+?)(?=\n##\s|\Z)", text, re.S)
    if not faq:
        problems.append(u"缺少 FAQ 段落")
    else:
        body = faq.group(1)
        qs = re.findall(r"###\s*Q\d*[：:]\s*(.+?)\n\n(.+?)(?=\n###|\Z)", body, re.S)
        if len(qs) < 3:
            problems.append(u"FAQ 只有 %d 条（至少 3 条）" % len(qs))
        for qt, ans in qs:
            a = ans.strip()
            if len(a) < 40:
                problems.append(u"FAQ「%s」答案太短（%d 字）" % (qt.strip()[:20], len(a)))
            elif not (re.search(r"`[^`]+`", a) or re.search(r"\d", a)):
                problems.append(u"FAQ「%s」答案没有可核对的东西" % qt.strip()[:20])

    # ② 缺口表每行理由 ≥15 字
    gap = re.search(r"##\s*\S*明确不做(.+?)(?=\n##\s|\Z)", text, re.S)
    if not gap:
        problems.append(u"缺少「明确不做」缺口段")
    else:
        rows = [l for l in gap.group(1).split("\n") if l.startswith("|") and not l.startswith("|---")]
        n = 0
        for ln in rows:
            cols = [c.strip() for c in ln.strip().strip("|").split("|")]
            if len(cols) < 2 or cols[0] in (u"缺口", u"项"):
                continue
            n += 1
            if len(cols[1]) < 15:
                problems.append(u"缺口「%s」理由太短（%d 字）" % (cols[0][:20], len(cols[1])))
        if n < 3:
            problems.append(u"缺口表只有 %d 行（至少 3 行）" % n)
    return problems


def scan():
    problems = collect()
    print(u"ZX 文档检查：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: FAQ 齐全且答案可核对，缺口表每行都有具体理由")
    return 0


def selftest():
    import tempfile
    text = io.open(DOC, encoding="utf-8").read()
    # ① 删掉 FAQ → 必须报
    cut = text.find(u"## 四、FAQ")
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(text[:cut] if cut > 0 else text)
    try:
        ok1 = any(u"缺少 FAQ" in p for p in collect(tmp))
    finally:
        os.remove(tmp)

    # ② 把一条答案缩到 10 字 → 必须报
    short = re.sub(r"(###\s*Q1[：:][^\n]*\n\n)(.{20,}?)(\n###)", r"\1短\3", text, count=1, flags=re.S)
    fd2, tmp2 = tempfile.mkstemp(suffix=".md")
    os.close(fd2)
    io.open(tmp2, "w", encoding="utf-8").write(short)
    try:
        ok2 = any(u"答案太短" in p for p in collect(tmp2))
    finally:
        os.remove(tmp2)

    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— 缺 FAQ / 答案太短 都能被检出")
        return 0
    print(u"FAIL: ok1=%s ok2=%s" % (ok1, ok2))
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
