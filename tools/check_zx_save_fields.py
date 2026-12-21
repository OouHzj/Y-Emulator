# -*- coding: utf-8 -*-
"""R1184c: ZX 存档字段审计 —— 每个成员要么进存档，要么写明理由。"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HDR = os.path.join(REPO, "src", "core", "zx.h")
SRC = os.path.join(REPO, "src", "core", "zx.cpp")

NOT_SAVED = {
    "rom":    u"卡带内容由 --zx-rom-test / 打开文件时载入，存档只存机器状态",
    "contendedAccess": u"行内临时计数：每行开始清零，不是跨帧状态",
    "linePos": u"行内临时量：每行开始清零，不是跨帧状态",
    "lastPortAddr": u"诊断用：记录最近一次端口地址，不影响行为",
    "ayLevel": u"派生值：由 AyStep 每次重算（各声道音量求和），不是独立状态",
    "ayRing": u"音频输出环形缓冲：播放侧状态，读档后从静音重新填充",
    "ayRd":   u"音频输出读指针：同上",
    "ayWr":   u"音频输出写指针：同上",
    "audioAcc": u"音频采样累加器：同上（只影响输出采样时刻，不影响机器行为）",
    "audioPushed": u"音频诊断计数：只用于 --zx-audio 输出统计，读档后从 0 重新计数",
    "tapBlocks": u"装载统计：由 LoadTAP 填充，不是机器状态（读档后由 tapEntry 决定行为）",
    "z80Version": u"装载统计：由 LoadZ80 填充，只用于诊断输出，不影响行为",
    "tapBytes":  u"装载统计：同上，只用于诊断输出",
    "fb":     u"派生量：由 RAM 位图 + 属性渲染得出，读档后必须 RenderFrame 重算",
    "z80CyclesPerFrame": u"构造时常量，不由程序修改",
}


def members(path=HDR):
    text = io.open(path, encoding="utf-8").read()
    i = text.find(u"class ZX")
    seg = text[i:]
    out = []
    for line in seg.split("\n"):
        if not line.startswith(u"    ") or line.startswith(u"     "):
            continue
        ln = line.strip()
        if u"//" in ln:
            ln = ln.split(u"//")[0].strip()
        if not ln or ln.startswith(u"static") or ln.startswith(u"return"):
            continue
        if ln.startswith(u"void") or ln.startswith(u"bool") or ln.endswith(u")") or ln.endswith(u");"):
            continue
        m = re.match(r"[A-Za-z_][\w:]*(?:\s*<[^>]*>)?\s+(.+)$", ln)
        if not m:
            continue
        m2 = re.match(r"([A-Za-z_]\w*)\s*(?:\[[^\]]*\])?\s*(?:=[^;]*)?;?$", m.group(1))
        if m2:
            out.append(m2.group(1))
    seen, res = set(), []
    for n in out:
        if n in seen:
            continue
        seen.add(n)
        res.append(n)
    return res


def save_body(path=SRC):
    s = io.open(path, encoding="utf-8").read()
    i = s.find(u"bool ZX::SaveState(")
    j = s.find(u"bool ZX::LoadState(")
    assert i >= 0 and j > i
    return s[i:j]


def collect(hdr=HDR, src=SRC):
    problems = []
    body = save_body(src)
    for n in members(hdr):
        if n == u"ZX":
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
    print(u"ZX 存档字段审计：成员 %d 个，已序列化 %d 个，不存 %d 个（均已说明），问题 %d"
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
