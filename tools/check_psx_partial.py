# -*- coding: utf-8 -*-
"""R1131c: 检查 PSX_STATUS 里每条「⚠️ 部分」都写清了「缺什么 / 为什么不补」。

规则：
  1) 每条含 ⚠️ 的行，备注里必须有「缺什么：」与「为什么不补：」
  2) 两段内容各至少 10 字
  3) 「缺什么」必须具体 —— 至少提到一个反引号包住的标识符，或一个 `0x` 地址，或一个命令名
     （只写「未实现」不算具体）

证伪：删掉一条的「为什么不补：」，必须报错。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
P = os.path.join(REPO, "docs", "PSX_STATUS.md")

KEY_MISSING = u"缺什么："
KEY_WHY = u"为什么不补："


def collect(path=P):
    problems = []
    if not os.path.exists(path):
        return [u"PSX_STATUS.md 不存在"]
    for i, ln in enumerate(io.open(path, encoding="utf-8").read().split("\n"), 1):
        if not ln.startswith("|") or u"⚠️" not in ln:
            continue
        cells = [c.strip() for c in ln.strip().strip("|").split("|")]
        name = cells[0]
        body = ln
        if KEY_MISSING not in body:
            problems.append(u"第 %d 行「%s」缺少「%s」" % (i, name, KEY_MISSING))
            continue
        if KEY_WHY not in body:
            problems.append(u"第 %d 行「%s」缺少「%s」" % (i, name, KEY_WHY))
            continue
        miss = body.split(KEY_MISSING, 1)[1].split(KEY_WHY, 1)[0].strip()
        why = body.split(KEY_WHY, 1)[1].strip().rstrip("|").strip()
        if len(miss) < 10:
            problems.append(u"第 %d 行「%s」的「缺什么」太短（%d 字）" % (i, name, len(miss)))
        if len(why) < 10:
            problems.append(u"第 %d 行「%s」的「为什么不补」太短（%d 字）" % (i, name, len(why)))
        # 具体性：缺什么里要有一个可定位的标识
        if not re.search(r"`[^`]+`|0x[0-9A-Fa-f]+|bit\d+", miss):
            problems.append(u"第 %d 行「%s」的「缺什么」不够具体（没提寄存器/地址/字段）" % (i, name))
    return problems


def scan():
    problems = collect()
    n = sum(1 for ln in io.open(P, encoding="utf-8").read().split("\n")
            if ln.startswith("|") and u"⚠️" in ln)
    print(u"⚠️ 部分行体检：%d 条，问题 %d" % (n, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每条「⚠️ 部分」都写清了缺什么与为什么不补，且缺什么可定位")
    return 0


def selftest():
    import tempfile
    text = io.open(P, encoding="utf-8").read()
    # 删掉第一条的「为什么不补：」整段
    lines = text.split("\n")
    hit = False
    for i, ln in enumerate(lines):
        if ln.startswith("|") and u"⚠️" in ln and KEY_WHY in ln:
            lines[i] = ln.split(KEY_WHY)[0] + u" |"
            hit = True
            break
    if not hit:
        print(u"FAIL: 找不到可篡改的行")
        return 1
    fd, tmp = tempfile.mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write("\n".join(lines))
    try:
        probs = collect(tmp)
        detected = any(KEY_WHY in p for p in probs)
    finally:
        os.remove(tmp)
    if detected:
        print(u"OK: 反向验证通过 —— 删掉「为什么不补」时确实报错")
        return 0
    print(u"FAIL: 删掉后未被检出")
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
