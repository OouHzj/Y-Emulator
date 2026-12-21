# -*- coding: utf-8 -*-
"""R1166: PSG 寄存器审计 + 「形状寄存器被忽略」的显式考卷。

AY-3-8910 有 16 个寄存器。本项目实际**读取**的：
  · R0–R5  音调（PsgToneHz 用 ch*2 / ch*2+1 动态索引）
  · R6     噪声周期
  · R7     混音
  · R8–R10 音量（PsgLevel 用 8+ch）
  · R11/R12 包络周期
**R13（包络形状）只写不读** —— 存进 psgEnvShape 但包络永远按三角走。
R14/R15 是芯片的 I/O 端口，本项目没有外设。

R1163/R1165 的教训：只写不读的寄存器必须**显式记录**，否则就是"静默忽略"。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(REPO, "src", "core", "msx.cpp")

UNUSED = {
    13: u"包络形状；直接读 psgEnvShape 状态机（R1898 补齐 16 波形）",
    14: u"芯片 I/O 端口 A；R1898 在 In(0xA2) 按 psgAddr==14 直接路由 1P/2P 手柄口，不直接索引 psgRegs[14]",
}

DYNAMIC = [
    (u"psgRegs[ch * 2]", (0, 2, 4)),        # 三个通道的音调低字节
    (u"psgRegs[ch * 2 + 1]", (1, 3, 5)),    # 三个通道的音调高字节
    (u"psgRegs[8 + ch]", (8, 9, 10)),       # 三个通道的音量
]


def used_regs(path=SRC):
    s = io.open(path, encoding="utf-8").read()
    used = set()
    for m in re.finditer(r"psgRegs\[(\d+)\]", s):
        n = int(m.group(1))
        tail = s[m.end():m.end() + 3]
        if tail.startswith(" ="):
            continue
        used.add(n)
    for pat, regs in DYNAMIC:
        if pat.replace(u" ", u"") in s.replace(u" ", u""):
            used.update(regs)
    return used


def collect(path=SRC):
    problems = []
    used = used_regs(path)
    for n in range(16):
        if n in used:
            continue
        if n not in UNUSED:
            problems.append(u"PSG R%d 从没被读取，也没有说明" % n)
        elif len(UNUSED[n]) < 10:
            problems.append(u"PSG R%d 的说明太短" % n)
    for n, why in UNUSED.items():
        if n in used:
            problems.append(u"PSG R%d 在 UNUSED 里但实际有读取（说明过时）" % n)
    return problems


def scan():
    problems = collect()
    used = sorted(used_regs())
    print(u"MSX PSG 寄存器审计：读取 %d 个 %s，未读 %d 个（均已说明），问题 %d"
          % (len(used), used, len(UNUSED), len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每个只写不读的 PSG 寄存器都写清了理由")
    return 0


def selftest():
    ok1 = ok2 = False
    saved = dict(UNUSED)
    try:
        del UNUSED[14]
        ok1 = any(u"R14" in p for p in collect())
    finally:
        UNUSED.clear(); UNUSED.update(saved)
    try:
        UNUSED[7] = u"x" * 20
        ok2 = any(u"说明过时" in p for p in collect())
    finally:
        UNUSED.clear(); UNUSED.update(saved)
    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— 未说明的 PSG 寄存器 / 过时说明 都能被检出")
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
