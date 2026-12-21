# -*- coding: utf-8 -*-
"""R1177: 存档字段审计 —— 每个成员要么在 SaveState 里，要么写明是派生/外部。

R1176 的教训：新增成员忘了进存档，考卷、样例、长跑全都看不出来。
规则：
  1) 从 `msx.h` 抽出 `MSX` 类的成员名
  2) `SaveState` 函数体里出现过 → 已序列化
  3) 否则必须在 `NOT_SAVED` 表里写明理由（派生量 / 外部载入 / 会话级）
  4) `NOT_SAVED` 里若实际已被序列化 → 说明过时
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HDR = os.path.join(REPO, "src", "core", "msx.h")
SRC = os.path.join(REPO, "src", "core", "msx.cpp")

# 不进存档的成员 → 理由
NOT_SAVED = {
    "rom":            u"卡带内容由 --msx-rom-test / 打开文件时载入，存档只存机器状态",
    "vdpLatchFull":   u"控制端口两字节序列的中间态；读档后重新从头收字节，不需要保留",
    "fb":             u"派生量：由 VRAM + 寄存器渲染得出，读档后必须 RenderFrame 重算",
    "z80CyclesPerFrame": u"构造时常量，不由程序修改",
    "psgRing":        u"音频输出环是输出缓冲，不是机器状态",
    "psgWr":          u"环写指针，随环一起重置",
    "psgRd":          u"环读指针，随环一起重置",
}


def members(path=HDR):
    text = io.open(path, encoding="utf-8").read()
    i = text.find(u"class MSX")
    seg = text[i:]
    out = []
    for line in seg.split("\n"):
        if not line.startswith(u"    ") or line.startswith(u"     "):
            continue
        ln = line.strip()
        if u"//" in ln:
            ln = ln.split(u"//")[0].strip()      # R1177c: 去掉行尾注释
        if not ln or ln.startswith(u"//") or ln.startswith(u"static") or ln.startswith(u"return"):
            continue
        if ln.startswith(u"void") or ln.startswith(u"bool") or ln.endswith(u")") or ln.endswith(u");"):
            continue
        m = re.match(r"[A-Za-z_][\w:]*(?:\s*<[^>]*>)?\s+(.+)$", ln)
        if not m:
            continue
        rest = m.group(1)
        m2 = re.match(r"([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*(?:=[^;]*)?;?$", rest)
        if m2:
            out.append(m2.group(1))
    # 去重保序
    seen = set()
    res = []
    for n in out:
        if n in seen:
            continue
        seen.add(n)
        res.append(n)
    return res


def save_body(path=SRC):
    s = io.open(path, encoding="utf-8").read()
    i = s.find(u"bool MSX::SaveState(")
    j = s.find(u"bool MSX::LoadState(")
    assert i >= 0 and j > i
    return s[i:j]


def collect(hdr=HDR, src=SRC):
    problems = []
    body = save_body(src)
    for n in members(hdr):
        if n == u"MSX":
            continue
        if re.search(r"\b" + re.escape(n) + r"\b", body):
            if n in NOT_SAVED:
                problems.append(u"%s 已在存档里，NOT_SAVED 的说明过时" % n)
            continue
        if n not in NOT_SAVED:
            problems.append(u"成员 %s 没进存档，也没说明" % n)
        elif len(NOT_SAVED[n]) < 10:
            problems.append(u"%s 的理由太短" % n)
    return problems


def scan():
    problems = collect()
    ms = members(HDR)
    body = save_body(SRC)
    saved = [n for n in ms if re.search(r"\b" + re.escape(n) + r"\b", body)]
    print(u"MSX 存档字段审计：成员 %d 个，已序列化 %d 个，不存 %d 个（均已说明），问题 %d"
          % (len(ms), len(saved), len(NOT_SAVED), len(problems)))
    for p in problems:
        print(u"FAIL: " + p)
    if problems:
        return 1
    print(u"OK: 每个成员要么进存档，要么写清了为什么不进")
    return 0


def selftest():
    ok1 = ok2 = False
    saved = dict(NOT_SAVED)
    try:
        del NOT_SAVED["fb"]
        ok1 = any(u"fb" in p for p in collect())
    finally:
        NOT_SAVED.clear(); NOT_SAVED.update(saved)
    try:
        NOT_SAVED["ram"] = u"x" * 20
        ok2 = any(u"说明过时" in p for p in collect())
    finally:
        NOT_SAVED.clear(); NOT_SAVED.update(saved)
    if ok1 and ok2:
        print(u"OK: 反向验证通过 —— 漏说明的成员 / 过时说明 都能被检出")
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
