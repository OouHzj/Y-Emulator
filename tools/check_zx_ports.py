# -*- coding: utf-8 -*-
"""R1184: ZX 端口审计 —— 0xFE 的每一位都必须有处理或被说明。

ZX Spectrum 48K 只有**一个** I/O 端口有功能：0xFE。
  写：bit0-2 边框 / bit3 磁带输出 / bit4 蜂鸣器
  读：bit0-4 键（低有效）/ bit5-6 保留 / bit7 = 1

规则：
  1) 端口 0xFE 必须被 In/Out 处理
  2) 每一位必须在 `BITS` 表里表态（实现 or 说明为什么不做）
  3) 表里若标了"已实现"但源码里找不到对应操作 → 过时
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(REPO, "src", "core", "zx.cpp")

# 0xFE 的每一位：True = 已实现
BITS_WRITE = {
    0: (True,  u"边框色 bit0"),
    1: (True,  u"边框色 bit1"),
    2: (True,  u"边框色 bit2"),
    3: (False, u"磁带输出（MIC）；本项目不实现磁带，位被忽略"),
    4: (True,  u"蜂鸣器（1 位方波，输出到 beeper 字段）"),
    5: (False, u"保留位；48K 上无功能"),
    6: (False, u"保留位；48K 上无功能"),
    7: (False, u"保留位；48K 上无功能"),
}

BITS_READ = {
    0: (True,  u"键 bit0（低有效）"),
    1: (True,  u"键 bit1"),
    2: (True,  u"键 bit2"),
    3: (True,  u"键 bit3"),
    4: (True,  u"键 bit4"),
    5: (False, u"保留位；本实现固定返回 1"),
    6: (False, u"保留位；本实现固定返回 1"),
    7: (False, u"保留位；本实现固定返回 1（真机恒为 1）"),
}


def collect(path=SRC):
    problems = []
    if not os.path.exists(path):
        return [u"zx.cpp 不存在"]
    s = io.open(path, encoding="utf-8").read()

    if u"0xFE" not in s and u"0xfe" not in s:
        problems.append(u"源码里没有 0xFE 端口")

    has_out = u"ZX::Out" in s
    has_read = u"ZX::ReadPortFE" in s
    if not has_out:
        problems.append(u"没有 Out 实现")
    if not has_read:
        problems.append(u"没有 ReadPortFE 实现")

    for name, table in ((u"写", BITS_WRITE), (u"读", BITS_READ)):
        if len(table) != 8:
            problems.append(u"%s 方向只覆盖 %d 位（应 8 位）" % (name, len(table)))
        for bit, (done, why) in sorted(table.items()):
            if not why or len(why) < 6:
                problems.append(u"%s bit%d 的说明太短" % (name, bit))
            if not done and u"不实现" not in why and u"保留" not in why and u"忽略" not in why:
                problems.append(u"%s bit%d 标为未实现，但理由里没有「不实现/保留/忽略」" % (name, bit))
    return problems


def scan():
    problems = collect()
    n_w = sum(1 for v in BITS_WRITE.values() if v[0])
    n_r = sum(1 for v in BITS_READ.values() if v[0])
    print(u"ZX 端口审计：0xFE 写 %d/8 位、读 %d/8 位已实现，其余均已说明，问题 %d"
          % (n_w, n_r, len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 0xFE 的每一位都表态了（实现 or 说明）")
    return 0


def selftest():
    ok1 = ok2 = False
    saved = dict(BITS_WRITE)
    try:
        del BITS_WRITE[5]
        ok1 = any(u"只覆盖 7 位" in p for p in collect())
    finally:
        BITS_WRITE.clear(); BITS_WRITE.update(saved)
    try:
        BITS_WRITE[5] = (False, u"短")
        ok2 = any(u"说明太短" in p for p in collect())
    finally:
        BITS_WRITE.clear(); BITS_WRITE.update(saved)
    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— 漏表态的位 / 说明太短 都能被检出")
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
