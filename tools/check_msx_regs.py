# -*- coding: utf-8 -*-
"""R1164: VDP 寄存器「写了但从未读」的系统性审计。

R1163 的教训：**没人读的位，默认值恰好看起来对**。所以要把这件事变成机器能查的：
遍历 `src/core/msx.cpp` 里所有 `vdpRegs[N]` 的**读取**，凡是没被读的寄存器，
必须在 `UNUSED` 表里写明「它管什么、为什么没实现」。

证伪：往 UNUSED 里删一条 → 必须报「没被读取也没说明」。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(REPO, "src", "core", "msx.cpp")

# 没被读取的寄存器：必须在这里说明理由（键 = 寄存器号）
UNUSED = {
    6:  u"MSX 用 R5 bit7 + R6 扩展精灵属性表基址；具体位分配未核实，本项目只按 R5 计算",
    8:  u"屏幕 0 的背景色/第 3 色；模式与颜色的对应表未核实",
    9:  u"Y 方向滚动；需要逐扫描线的垂直滚动时序，本项目未做",
    10: u"颜色表掩码；需要 V9938 文档，MSX1 用不到",
    11: u"颜色表掩码；需要 V9938 文档，MSX1 用不到",
    12: u"颜色表掩码；需要 V9938 文档，MSX1 用不到",
    13: u"颜色表掩码/闪烁；需要 V9938 文档，MSX1 用不到",
    14: u"VRAM 分页；V9938 及以后的功能，MSX1 用不到",
    15: u"状态寄存器选择；V9938 及以后的功能，MSX1 用不到",
    16: u"调色板指针；V9938 及以后的功能，MSX1 用不到",
    17: u"间接寄存器指针；V9938 及以后的功能，MSX1 用不到",
    19: u"行中断位置低 8 位；需要行中断时序文档，本项目只按帧中断简化",
    20: u"行中断位置高 8 位；同上",
    21: u"行中断使能；需要行中断时序文档，本项目只按帧中断简化",
    22: u"行中断/垂直滚动相关；同上",
    23: u"垂直滚动；需要 V9938 文档，MSX1 用不到",
}


def scan_reads(path=SRC):
    s = io.open(path, encoding="utf-8").read()
    read = set()
    for m in re.finditer(r"vdpRegs\[(\d+)\]", s):
        n = int(m.group(1))
        tail = s[m.end():m.end() + 3]
        if tail.startswith(" ="):
            continue
        read.add(n)
    return read


def collect(path=SRC):
    problems = []
    read = scan_reads(path)
    for n in range(24):
        if n in read:
            continue
        if n not in UNUSED:
            problems.append(u"寄存器 R%d 从没被读取，也没有在 UNUSED 里说明" % n)
        elif len(UNUSED[n]) < 10:
            problems.append(u"R%d 的说明太短" % n)
    for n, why in UNUSED.items():
        if n in read:
            problems.append(u"R%d 已在 UNUSED 里但实际有读取（说明过时）" % n)
    return problems


def scan():
    problems = collect()
    read = sorted(scan_reads())
    print(u"MSX VDP 寄存器审计：读取 %d 个 %s，未读 %d 个（均已说明），问题 %d"
          % (len(read), read, len(UNUSED), len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每个没被读取的 VDP 寄存器都写清了它管什么、为什么没实现")
    return 0


def selftest():
    ok1 = ok2 = False
    saved = dict(UNUSED)
    try:
        del UNUSED[9]
        ok1 = any(u"R9" in p for p in collect())
    finally:
        UNUSED.clear(); UNUSED.update(saved)
    try:
        UNUSED[2] = u"x" * 20          # R2 实际有读取 → 应报过时
        ok2 = any(u"说明过时" in p for p in collect())
    finally:
        UNUSED.clear(); UNUSED.update(saved)
    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— 未说明的寄存器 / 过时的说明 都能被检出")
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
