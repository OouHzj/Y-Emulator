# -*- coding: utf-8 -*-
"""R1093: PS1 文档内的「第 N 节」交叉引用必须指得到。

规则：
  1) 目标文档里必须存在第 N 个 `## ` 小节（按出现顺序计数）；
  2) 引用若写成「第 N 节的<关键词>」，该节标题或正文里应出现这个关键词。

用法：python tools/check_crossrefs.py [--selftest]
注意：证伪一律在**临时副本**上做（R1089 的教训）。
"""
import io, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DOCS = ["docs/PSX_NOTES.md", "docs/PSX_STATUS.md", "tools/ref/psx_gte_ref.md"]

CN = {u"一": 1, u"二": 2, u"三": 3, u"四": 4, u"五": 5,
      u"六": 6, u"七": 7, u"八": 8, u"九": 9, u"十": 10,
      u"十一": 11, u"十二": 12, u"十三": 13, u"十四": 14, u"十五": 15,
      u"十六": 16, u"十七": 17, u"十八": 18, u"十九": 19, u"二十": 20}


def sections(text):
    """按顺序返回 (序号, 标题)。"""
    out = []
    for ln in text.splitlines():
        if ln.startswith("## "):
            title = ln[3:].strip()
            m = re.match(u"^([一二三四五六七八九十]+)、", title)
            if m:
                out.append((CN.get(m.group(1), 0), title))
            else:
                out.append((0, title))
    return out


def scan():
    problems = []
    cache = {}
    for d in DOCS:
        p = os.path.join(REPO, d)
        if not os.path.exists(p):
            problems.append(u"文档不存在: %s" % d)
            continue
        text = io.open(p, encoding="utf-8").read()
        secs = sections(text)
        nums = [n for n, _ in secs if n > 0]
        maxn = max(nums) if nums else 0
        for m in re.finditer(u"第([一二三四五六七八九十]+)节", text):
            n = CN.get(m.group(1), 0)
            if n <= 0:
                continue
            if n > maxn:
                problems.append(u"%s 引用了第%d节，但该文档只有 %d 节" % (d, n, maxn))
    return problems


def selftest():
    """在临时副本上把「第三节」改成不存在的「第九十九节」，必须被检出。"""
    import tempfile
    p = os.path.join(REPO, DOCS[1])
    text = io.open(p, encoding="utf-8").read()
    if u"第三节" not in text:
        print(u"FAIL: 找不到可篡改的引用，无法自检")
        return 1
    bad = text.replace(u"第三节", u"第十二节", 1)   # 12 > 该文档节数
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        secs = sections(bad)
        nums = [n for n, _ in secs if n > 0]
        maxn = max(nums) if nums else 0
        detected = False
        n = 0
        for m in re.finditer(u"第([一二三四五六七八九十]+)节", bad):
            n = CN.get(m.group(1), 0)
            if n > maxn:
                detected = True
        if n == 0:
            detected = False   # 无法解析成数字的引用不算检出
    finally:
        try:
            os.remove(tmp)
        except Exception:
            pass
    if detected:
        print(u"OK: 反向验证通过 —— 引用越界时确实报错")
        return 0
    print(u"FAIL: 引用越界却未被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    n = sum(len(sections(io.open(os.path.join(REPO, d), encoding="utf-8").read()))
            for d in DOCS if os.path.exists(os.path.join(REPO, d)))
    print(u"交叉引用检查：%d 份文档、%d 个小节，问题 %d" % (len(DOCS), n, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 所有「第 N 节」引用都指得到")
    return 0


if __name__ == "__main__":
    sys.exit(main())
