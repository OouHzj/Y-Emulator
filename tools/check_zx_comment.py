# -*- coding: utf-8 -*-
"""R1203b: check_zx_comment.py —— 头注释与实现一致性校验。

规则：`zx.h` 顶部注释里如果写了「未做 / 未实现」，那些词必须**真的**没实现。
判据：从注释里提取「未做：A、B、C」列表，逐个检查源码里是否有对应的实现标记。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HDR = os.path.join(REPO, "src", "core", "zx.h")
SRC = [os.path.join(REPO, "src", "core", p) for p in ("zx.cpp", "zx_exam.cpp")]

# 关键词 → 源码里应出现的实现标记
EVIDENCE = {
    u"多色": [u"RenderChunk", u"kChunksPerLine"],
    u"闪烁": [u"flashPhase"],
    u"时序": [u"kVisibleCycles", u"linePos"],
    u"磁带": [u"LoadTAP"],
    u"IM 2": [u"im2Vector"],
    u"中断": [u"irqCount"],
    u"RLE": [u"z80Unrle"],
}


def scan():
    problems = []
    if not os.path.exists(HDR):
        return [u"zx.h 不存在"]
    hdr = io.open(HDR, encoding="utf-8").read()
    # 只取前 20 行的注释块
    head = "\n".join(hdr.split("\n")[:20])

    src = ""
    for p in SRC:
        if os.path.exists(p):
            src += io.open(p, encoding="utf-8").read()

    # 找「未做 / 未实现」行
    stale = []
    for ln in head.split("\n"):
        if (u"未做" in ln) or (u"未实现" in ln) or (u"仍未做" in ln):
            for kw, marks in EVIDENCE.items():
                if kw in ln:
                    # 这个词在「未做」行里，但源码已有实现标记 → 注释过期
                    if any(m in src for m in marks):
                        stale.append((kw, ln.strip()))
    for kw, ln in stale:
        problems.append(u"头注释说「%s」未做，但源码已有实现：%s" % (kw, ln[:50]))

    # 反向：注释里列出的「已实现」词，源码必须有标记
    done_line = [l for l in head.split("\n") if u"已实现" in l]
    for ln in done_line:
        for kw, marks in EVIDENCE.items():
            if kw in ln and not any(m in src for m in marks):
                problems.append(u"头注释说「%s」已实现，但源码找不到标记" % kw)
    return problems


def selftest():
    global HDR
    import tempfile
    hdr = io.open(HDR, encoding="utf-8").read()
    # 造一个「未做：多色」的头 → 必须报（因为多色已实现）
    bad = hdr.replace(u"// 仍未做（见 docs/ZX.md 缺口表）：128K 的 0x7FFD 分页、AY-3-8912、",
                      u"// 未做：多色、128K 的 0x7FFD 分页、AY-3-8912、", 1)
    fd, tmp = tempfile.mkstemp(suffix=".h")
    os.close(fd)
    io.open(tmp, "w", encoding="utf-8").write(bad)
    orig = HDR
    try:
        HDR = tmp
        ok = any(u"多色" in p for p in scan())
    finally:
        HDR = orig
        os.remove(tmp)
    if ok:
        print(u"OK: 反向验证通过 —— 过期的「未做」声明能被检出")
        return 0
    print(u"FAIL: 过期声明没被检出")
    return 1


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if "--selftest" in sys.argv:
        return selftest()
    problems = scan()
    print(u"ZX 头注释校验：问题 %d" % len(problems))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 头注释的「已实现 / 未做」与源码一致")
    return 0


if __name__ == "__main__":
    sys.exit(main())
