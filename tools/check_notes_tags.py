# -*- coding: utf-8 -*-
"""R1081: 校验 PSX_NOTES 的每节都带「类别」标注，且只用三类之一。

用法：
  python tools/check_notes_tags.py [--check] [--selftest]
"""
import io, os, re, sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NOTES = os.path.join(REPO, "docs", "PSX_NOTES.md")
ALLOWED = (u"硬件语义", u"实现取舍", u"未验证")


def scan(path):
    """返回 (节数, 缺标注的节标题列表, 非法类别列表)"""
    text = io.open(path, encoding="utf-8").read()
    lines = text.split("\n")
    sections = 0
    missing = []
    bad = []
    for i, ln in enumerate(lines):
        if not ln.startswith("## "):
            continue
        title = ln[3:].strip()
        if title.startswith(u"分类索引"):
            continue
        sections += 1
        tag = None
        for j in range(i + 1, min(i + 4, len(lines))):
            m = re.search(u"类别：\\*\\*([^*]+)\\*\\*", lines[j])
            if m:
                tag = m.group(1).strip()
                break
        if not tag:
            missing.append(title)
        elif tag not in ALLOWED:
            bad.append((title, tag))
    return sections, missing, bad


def selftest():
    """反向验证：删掉一节里的类别标注，必须被检出。"""
    import tempfile
    text = io.open(NOTES, encoding="utf-8").read()
    idx = text.find(u"> 类别：")
    if idx < 0:
        print(u"FAIL: 文档里没有任何类别标注，无法自检")
        return 1
    end = text.find(u"\n", idx)
    bad = text[:idx] + text[end + 1:]
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    try:
        _, missing, _ = scan(tmp)
        detected = len(missing) > 0
    finally:
        try:
            os.remove(tmp)
        except Exception:
            pass
    if detected:
        print(u"OK: 反向验证通过 —— 删掉标注时确实被检出")
        return 0
    print(u"FAIL: 删掉标注却未被检出")
    return 1


def main():
    if "--selftest" in sys.argv:
        return selftest()
    sections, missing, bad = scan(NOTES)
    print(u"PSX_NOTES 标注检查：%d 节，缺标注 %d，非法类别 %d" % (sections, len(missing), len(bad)))
    if missing:
        for t in missing:
            print(u"FAIL: 缺类别标注 —— %s" % t)
    for t, c in bad:
        print(u"FAIL: 非法类别「%s」—— %s" % (c, t))
    if missing or bad:
        return 1
    print(u"OK: 每节都有合法类别标注")
    return 0


if __name__ == "__main__":
    sys.exit(main())
