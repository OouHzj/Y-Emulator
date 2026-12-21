# -*- coding: utf-8 -*-
"""tools/state_edit.py —— 用哨兵替换 STATE 的「当前」段（R1438）

动机：连续 4 轮手工正则替换都把 `## 轮次台账` 吃掉，导致
行数超 200 / 标题重复 / doctor 报"台账=缺"。手工正则在**结构化文档**上不可靠。

用法：
    python tools/state_edit.py --check
    python tools/state_edit.py --install        # 给现有 STATE 插哨兵（一次性）
    python tools/state_edit.py --replace FILE   # FILE 内容替换哨兵之间的段
"""
import io
import os
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
STATE = os.path.join(REPO, "docs", "STATE.md")
BEGIN = "<!-- CURRENT-BEGIN -->"
END = "<!-- CURRENT-END -->"


def check():
    s = io.open(STATE, encoding="utf-8").read()
    ok = (BEGIN in s) and (END in s) and (s.index(BEGIN) < s.index(END))
    return ok, (u"\u54e8\u5175\u5c31\u4f4d" if ok else u"\u7f3a\u54e8\u5175")


def run():
    return check()


def install():
    s = io.open(STATE, encoding="utf-8").read()
    if BEGIN in s and END in s:
        print("already installed")
        return 0
    lines = s.split("\n")
    # 找「## 当前」行，和其后的第一个「## 」标题
    start = None
    for i, ln in enumerate(lines):
        if ln.startswith(u"## \u5f53\u524d"):
            start = i
            break
    if start is None:
        print("no current section")
        return 2
    end = None
    for i in range(start + 1, len(lines)):
        if lines[i].startswith("## "):
            end = i
            break
    if end is None:
        end = len(lines)
    lines.insert(end, END)
    lines.insert(start, BEGIN)
    io.open(STATE, "w", encoding="utf-8").write("\n".join(lines))
    print("installed at %d..%d" % (start, end))
    return 0


def replace(path):
    body = io.open(path, encoding="utf-8").read().rstrip("\n")
    s = io.open(STATE, encoding="utf-8").read()
    b = s.find(BEGIN)
    e = s.find(END)
    if b < 0 or e < 0 or e < b:
        print("no sentinel")
        return 2
    s = s[:b + len(BEGIN)] + "\n\n" + body + "\n\n" + s[e:]
    io.open(STATE, "w", encoding="utf-8").write(s)
    print("replaced")
    return 0


def main(argv):
    if "--check" in argv:
        ok, d = check()
        print(d)
        return 0 if ok else 1
    if "--install" in argv:
        return install()
    if "--replace" in argv:
        i = argv.index("--replace")
        return replace(argv[i + 1])
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
