# -*- coding: utf-8 -*-
"""R1208: 逐核命令覆盖审计 —— 第三方视角的检查器 + 真实矩阵文档。

**问题**：16 个核的诊断命令**参差不齐**，没有一张表能说清哪个核有什么，
也没有任何机制保证这张表不会漂移。

**做法**：
  1) `tools/check_core_commands.py` 直接扫 `src/main.cpp`，提取每个 `--<核>-<命令>`；
  2) 与 `docs/CORE_COMMANDS.md` 的矩阵**双向核对**：
     源码有而表里说没有 → 报错；表里说有而源码没有 → 报错；
  3) 缺失项必须在该文件里显式列为「缺」，不许留白。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAIN = os.path.join(REPO, "src", "main.cpp")
DOC = os.path.join(REPO, "docs", "CORE_COMMANDS.md")

CORES = ["nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc",
         "n64", "dos", "ss", "cps1", "sms", "psx", "msx", "zx"]
CMDS = ["status", "exam", "soak", "roundtrip", "sample", "audio", "rom-test"]


def scan_source():
    """返回 {核: {命令: True}}"""
    text = io.open(MAIN, encoding="utf-8").read()
    got = {c: set() for c in CORES}
    for m in re.finditer(r'--([a-z0-9]+)-(status|exam|soak|roundtrip|sample|audio|rom-test)\b', text):
        core, cmd = m.group(1), m.group(2)
        if core in got:
            got[core].add(cmd)
    return got


def scan_doc():
    """解析文档矩阵：表格行 `| <核> | ✅ | ❌ | ... |`，返回 {核: {命令: bool}}"""
    if not os.path.exists(DOC):
        return None
    text = io.open(DOC, encoding="utf-8").read()
    rows = {}
    header = None
    for ln in text.split("\n"):
        if not ln.startswith("|"):
            continue
        cols = [c.strip() for c in ln.strip().strip("|").split("|")]
        if not cols:
            continue
        if cols[0] in (u"核", u"Core"):
            header = cols[1:]
            continue
        if set(cols[0]) <= set("-: "):
            continue
        if cols[0] in CORES and header:
            rows[cols[0]] = {}
            for i, h in enumerate(header):
                if i + 1 < len(cols) and h in CMDS:
                    rows[cols[0]][h] = (cols[i + 1] not in (u"❌", u"—", u"缺"))
    return rows


def scan():
    problems = []
    src = scan_source()
    doc = scan_doc()
    if doc is None:
        return [u"docs/CORE_COMMANDS.md 不存在"]

    for c in CORES:
        if c not in doc:
            problems.append(u"矩阵缺少核：%s" % c)
            continue
        for cmd in CMDS:
            if cmd not in doc[c]:
                problems.append(u"%s 的 %s 列缺失（必须显式写 ✅ 或 ❌）" % (c, cmd))
                continue
            has_src = cmd in src[c]
            has_doc = doc[c][cmd]
            if has_src and not has_doc:
                problems.append(u"%s 的 %s：源码有，表里写没有" % (c, cmd))
            if has_doc and not has_src:
                problems.append(u"%s 的 %s：表里说有，源码找不到" % (c, cmd))

    # 缺失统计必须与文档的汇总行一致
    miss = sum(1 for c in CORES for cmd in CMDS if cmd not in src[c])
    m = re.search(r"缺失合计\D*(\d+)", io.open(DOC, encoding="utf-8").read())
    if not m:
        problems.append(u"文档缺少「缺失合计 N」汇总行")
    elif int(m.group(1)) != miss:
        problems.append(u"文档写缺失 %s，实测 %d" % (m.group(1), miss))
    return problems


def selftest():
    """把文档里某个 ✅ 改成 ❌，必须被检出。"""
    global DOC                       # 必须先声明（R1203 犯过同样的错）
    text = io.open(DOC, encoding="utf-8").read()
    bad = re.sub(r"(\| msx \|[^\n]*?)\| ✅ \|", r"\1| ❌ |", text, count=1)
    if bad == text:
        print(u"FAIL: selftest 无法构造反向样本")
        return 1
    fd, tmp = __import__("tempfile").mkstemp(suffix=".md")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = DOC
    try:
        DOC = tmp
        ok = any(u"源码有，表里写没有" in p for p in scan())
    finally:
        DOC = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 表格与源码不一致能被检出")
        return 0
    print(u"FAIL: 不一致没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"核命令矩阵校验：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    src = scan_source()
    miss = sum(1 for c in CORES for cmd in CMDS if cmd not in src[c])
    print(u"OK: 16 核 x 7 命令已逐个表态，缺失 %d 项与源码一致" % miss)
    return 0


if __name__ == "__main__":
    sys.exit(main())