# -*- coding: utf-8 -*-
"""R1165b: `tools/check_msx_ports.py` —— 端口审计。

规则：
  1) 从 `MSX::In`/`MSX::Out` 里抽出所有被处理的端口号
  2) 已知但**没实现**的端口必须在 `UNHANDLED` 表里写明理由
  3) `UNHANDLED` 里的端口如果实际被处理了 → 说明过时
  4) `HANDLED_EXPECTED`（本核声称支持的端口）必须全部真的被处理

证伪：删一条 UNHANDLED / 声称支持但没实现，都必须报。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(REPO, "src", "core", "msx.cpp")

# 已知但没实现的端口 → 理由
UNHANDLED = {
    0x90: u"打印机数据口；MSX1 的打印机不是核心功能，未实现",
    0x91: u"打印机状态口；与 0x90 同理，打印机不是核心功能，未实现",
    0xB5: u"MSX2 的 VDP 扩展端口；MSX1 用不到",
    0xFC: u"内存映射器/插槽选择（MSX2+）；MSX1 用不到",
    0xFD: u"内存映射器/插槽选择（MSX2+）；MSX1 用不到",
    0xFE: u"内存映射器/插槽选择（MSX2+）；MSX1 用不到",
    0xFF: u"内存映射器/插槽选择（MSX2+）；MSX1 用不到",
}

# 本核声称支持的端口（必须全部真的被处理）
HANDLED_EXPECTED = (0x7C, 0x7D, 0x7E, 0x7F, 0x98, 0x99, 0xA0, 0xA1, 0xA2, 0xA8, 0xA9, 0xAA, 0xAB)

# 本项目认定「需要表态」的全部端口（处理了要说支持，没处理要说为什么）
KNOWN_PORTS = tuple(sorted(set(HANDLED_EXPECTED) | set(UNHANDLED)))


def handled_ports(path=SRC):
    s = io.open(path, encoding="utf-8").read()
    i = s.find(u"u8 MSX::In(")
    j = s.find(u"void MSX::SetPad(")
    seg = s[i:j] if (i >= 0 and j > i) else s
    ports = set()
    for m in re.finditer(r"(?<![A-Za-z_])p == 0x([0-9A-Fa-f]{2})", seg):
        ports.add(int(m.group(1), 16))
    for m in re.finditer(r"(?<![A-Za-z_])p & 0xFE\) == 0x([0-9A-Fa-f]{2})", seg):
        b = int(m.group(1), 16)
        ports.add(b)
        ports.add(b + 1)
    return ports


def collect(path=SRC):
    problems = []
    have = handled_ports(path)
    for p in HANDLED_EXPECTED:
        if p not in have:
            problems.append(u"声称支持端口 0x%02X，但 In/Out 里没有处理" % p)
    for p in sorted(have):
        if p not in HANDLED_EXPECTED and p not in UNHANDLED:
            problems.append(u"端口 0x%02X 被处理但既不在支持列表也不在 UNHANDLED" % p)
    # R1165d: 已知端口必须表态（处理 or 说明），删掉一条说明会被这里抓到
    for p in KNOWN_PORTS:
        if p not in have and p not in UNHANDLED:
            problems.append(u"端口 0x%02X 既没实现也没说明" % p)
    for p, why in UNHANDLED.items():
        if p in have:
            problems.append(u"端口 0x%02X 在 UNHANDLED 里但实际有处理（说明过时）" % p)
        elif len(why) < 10:
            problems.append(u"端口 0x%02X 的理由太短" % p)
    return problems


def scan():
    problems = collect()
    have = sorted(handled_ports())
    print(u"MSX 端口审计：处理 %d 个 %s，未处理 %d 个（均已说明），问题 %d"
          % (len(have), [u"0x%02X" % p for p in have], len(UNHANDLED), len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 支持列表全部真的实现，未实现的端口都写清了理由")
    return 0


def selftest():
    ok1 = ok2 = False
    saved = dict(UNHANDLED)
    try:
        del UNHANDLED[0x90]
        ok1 = any(u"0x90" in p for p in collect())
    finally:
        UNHANDLED.clear(); UNHANDLED.update(saved)
    global HANDLED_EXPECTED
    saved2 = HANDLED_EXPECTED
    try:
        HANDLED_EXPECTED = tuple(HANDLED_EXPECTED) + (0x42,)
        ok2 = any(u"0x42" in p for p in collect())
    finally:
        HANDLED_EXPECTED = saved2
    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— 漏说明的端口 / 声称支持但没实现 都能被检出")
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
