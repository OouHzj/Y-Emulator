# -*- coding: utf-8 -*-
"""tools/reg_write_probe.py —— 「写入后必可观测」探针（R1403）

动机
----
本季度至少 10 个真缺陷属于同一类：**寄存器被写入、但没有任何读出口能观测到**。
（PCE VDC LFO 死字段、WSC 死参数、NDS SPU 声像、GBA Sound3 使能位…）
"实现了"如果只是单向的，游戏写进去、模拟器记下来、然后再也不看，就等于没实现。

做法
----
写侧取 `case 0xNN:` 标签（**只认 case**：写函数里的 `== 0xNN` 多是守卫条件，不是寄存器选择器）。
读侧取 `case 0xNN:` + `== 0xNN`（读函数常用 `if` 分派）。
若读侧是表驱动（`LoadN(base, reg` / `StoreN(base, reg`）⇒ 视为**全可观测**。
写有读无 ⇒ **候选死寄存器**，再扣白名单（合法 write-only + 已知守卫常量）。

模型覆盖
--------
7 个核里只有 **gb / gba** 的写读结构符合这套静态模型。
其余 5 核（nds/pce/sms/wsc/sfc）的读出口不按偏移分支或结构完全不同，
硬套会报 71 个假候选 —— 所以标 **〔模型不适用〕**，不计入判定。
这是本工具最重要的一条诚实边界：**假红和假绿一样有害**。

用法
----
    python tools/reg_write_probe.py      # 人读
"""
import io
import os
import re

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

CORES = [
    ("gb",  "src/core/gb.cpp",    ["IoWr"],                    ["IoRd"],                    0x00, 0x7F),
    ("gba", "src/core/gba.cpp",   ["IoWrite", "IoWr"],         ["IoRead", "IoRd"],          0x00, 0x3FF),
    ("nds", "src/core/nds.cpp",   ["WriteIO", "WriteIORaw"],   ["ReadIO", "ReadIORaw"],     0x00, 0x3FF),
    ("pce", "src/core/pce.cpp",   ["Wr"],                      ["Rd"],                      0x00, 0x1FFF),
    ("sms", "src/core/sms.cpp",   ["Out"],                     ["In"],                      0x00, 0xFF),
    ("wsc", "src/core/wsc.cpp",   ["IoWr"],                    ["IoRd"],                    0x00, 0xFF),
    ("sfc", "src/core/sfc.cpp",   ["IoWr"],                    ["IoRd"],                    0x2100, 0x43FF),
]

# 模型不适用的核 —— 不计入判定
MODEL_NA = {
    "nds": "读出口 ReadIORaw 走地址段分派，不按偏移逐项 case",
    "pce": "Wr/Rd 按 off 段分派，VDC 走 vdcSel 内部 switch",
    "sms": "Out/In 全是 if (p == 0x..) 分派，无 case 标签",
    "wsc": "IoRd 是自由函数 + 按 port 段分派",
    "sfc": "写侧 30 个 case 而读侧 13 个，多为成对寄存器高位字节",
}

# 合法 write-only：(核, 偏移) 或 (核, 低, 高)，附原因
WHITELIST = [
    ("gb",  0x46, "DMA 触发（OAM DMA，写即启动）"),
    ("gb",  0x04, "DIV 写即复位，读回恒 0"),
    ("gb",  0x30, 0x3F, "波形 RAM（读走 `if (off >= 0x30)` 的数组路径）"),
    ("gb",  0x70, "守卫常量，不是寄存器"),
    ("gba", 0xB8, "DMA0 控制（写即启动）"),
    ("gba", 0xBA, "DMA1 控制"),
    ("gba", 0xA0, "FIFO_A 数据口"),
    ("gba", 0xA4, "FIFO_B 数据口"),
    ("gba", 0x02, "HALT 写即生效"),
    ("gba", 0x03, "中断应答（写 1 清）"),
    ("gba", 0x300, "守卫常量，不是寄存器"),
]

CASE_RE = re.compile(r"case\s+(0x[0-9A-Fa-f]+|\d+)\s*:")
CMP_RE = re.compile(r"==\s*(0x[0-9A-Fa-f]+|\d+)\b")
TABLE_RE = re.compile(r"\b(?:LoadN|StoreN)\s*\(\s*\w+\s*,\s*reg\b")


def _brace_body(text, start):
    i = text.find("{", start)
    if i < 0:
        return None
    depth = 0
    for j in range(i, len(text)):
        ch = text[j]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return text[i:j + 1]
    return None


def function_body(text, names):
    for pat in (r"::", r"\b"):
        for nm in names:
            for m in re.finditer(pat + re.escape(nm) + r"\s*\(", text):
                b = _brace_body(text, m.end())
                if b:
                    return b
    return None


def _collect(body, regex):
    out = set()
    for m in regex.finditer(body):
        s = m.group(1)
        out.add(int(s, 16) if s.lower().startswith("0x") else int(s))
    return out


def waived(name, off):
    # 支持 (核, 偏移, 原因) 与 (核, 低, 高, 原因) 两种写法
    for w in WHITELIST:
        if w[0] != name:
            continue
        if len(w) == 2 and w[1] == off:
            return True
        if len(w) == 3 and isinstance(w[1], int) and isinstance(w[2], str) and w[1] == off:
            return True
        if len(w) == 4 and w[1] <= off <= w[2]:
            return True
    return False


def probe():
    rows, total = [], 0
    for name, rel, wr_names, rd_names, lo, hi in CORES:
        p = os.path.join(REPO, rel)
        if not os.path.exists(p):
            rows.append((name, "文件缺失 %s" % rel, -1, False))
            total += 1
            continue
        text = io.open(p, encoding="utf-8", errors="replace").read()
        wb = function_body(text, wr_names)
        rb = function_body(text, rd_names)
        if wb is None or rb is None:
            rows.append((name, "写/读函数未找到", -1, False))
            total += 1
            continue
        if TABLE_RE.search(rb):
            rows.append((name, "表驱动读（全可观测）", 0, False))
            continue
        wset = {o for o in _collect(wb, CASE_RE) if lo <= o <= hi}
        rset = {o for o in (_collect(rb, CASE_RE) | _collect(rb, CMP_RE)) if lo <= o <= hi}
        dead = sorted(o for o in (wset - rset) if not waived(name, o))
        na = name in MODEL_NA
        if not na:
            total += len(dead)
        rows.append((name,
                     "写入 %3d · 可观测 %3d · 候选 %2d%s"
                     % (len(wset), len(wset & rset), len(dead),
                        ("  → " + ", ".join("0x%X" % o for o in dead[:8])) if dead else ""),
                     len(dead), na))
    return rows, total


def run():
    """给 regress.py 当流程闸门：模型适用的核里未豁免候选必须为 0。"""
    rows, total = probe()
    na = [n for n, _, _, isna in rows if isna]
    detail = u"模型适用 %d 核 / 不适用 %d 核（%s）· 未豁免候选 %d 个" % (
        len(rows) - len(na), len(na), "/".join(na), total)
    return (total == 0, detail)


def main():
    rows, total = probe()
    print(u"寄存器「写入后必可观测」探针：")
    for name, msg, dead, na in rows:
        if na:
            # 不适用的核不打印写/读计数 —— 那会让人误以为"查过了、是 0"
            print(u"  %-4s: 未检查（模型不适用：%s）" % (name, MODEL_NA[name]))
        else:
            print(u"  %-4s: %s" % (name, msg))
    print(u"合计：模型适用核里未豁免候选 %d 个" % total)
    print(u"豁免白名单 %d 条（合法 write-only + 守卫常量）" % len(WHITELIST))
    return 0 if total == 0 else 1


if __name__ == "__main__":
    import sys
    sys.exit(main())
