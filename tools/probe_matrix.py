# -*- coding: utf-8 -*-
"""tools/probe_matrix.py —— 三条验证线索的覆盖矩阵（R1408）

动机
----
R1382 以来三条线索各自命中：跨核一致性、响度基线、死寄存器探针。
但"下一个该查哪个核的哪条线索"一直靠记忆挑。本工具把这件事变成可查的表。

四列判据（全部**从真实文件解析**，不维护副本 —— R1399 的教训）
--------------------------------------------------------------
1. **响度**：`tools/regress.py` 的 EXAMS 里是否注册了 `--<核>-loudness-exam`
2. **死寄存器**：`tools/reg_write_probe.py` 的 CORES 是否覆盖该核（且是否模型不适用）
3. **存档字段**：`tools/save_gate.py` 的 BASELINE 是否含该核
4. **跨核一致性**：该核是否属于某个"两核共享同一硬件"的对（下表手工登记，附依据）

输出
----
    <核>  响度  死寄存器  存档  跨核      备注

用法
----
    python tools/probe_matrix.py
"""
import io
import os
import re

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 已注册核（顺序 = core_status 的顺序；PSX 单独）
CORES = ["nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc", "n64",
         "ss", "cps1", "cps2", "neogeo", "msx", "zx", "dos", "java", "psx"]

# 「两核共享同一硬件」的对（手工登记，附依据）
SHARED_HW = [
    ("sms", "md", "SN76489 PSG（音量表 / LFSR 抽头）"),
    ("gb", "gba", "方波占空比表 / 噪声 LFSR"),
    ("nds", "gba", "4 位 ADPCM 家族（NDS 硬件、GBA 软件）"),
]

# 响度基线已覆盖的核（从 regress 解析，这里只留文档说明）

README_NOTE = {
    "ss": "SH-2 双核 + SCU；音频为最小通路",
    "cps2": "第 18 核（68K/三层/精灵/QSound 16ch 立体声 + 响度基线 12 条）",
    "neogeo": "第 17 核（YM2610 立体声 FM/ADPCM + 响度基线 12 条）",
    "msx": "演示",
    "zx": "演示",
    "java": "J2ME 运行环境，非硬件核",
    "dos": "PC 平台，无独立音频硬件",
    "n64": "HLE；音频未接真机管线",
}


def exam_names():
    p = os.path.join(REPO, "tools", "regress.py")
    t = io.open(p, encoding="utf-8", errors="replace").read()
    return set(re.findall(r'\("([a-z0-9\-]+)",\s*\["--', t))


def probe_cores():
    p = os.path.join(REPO, "tools", "reg_write_probe.py")
    t = io.open(p, encoding="utf-8", errors="replace").read()
    cores = set(re.findall(r'\("([a-z0-9]+)",\s*"src/core/[^"]+",\s*\[', t))
    na = set(re.findall(r'^\s*"([a-z0-9]+)":\s*"', t, re.M))
    return cores, na


RING_RE = re.compile(r"short\s+(\w+)\s*\[")
BUF_NAME_RE = re.compile(r"(?:short|s16|int16_t)\s+(\w+)\s*\[")


def audio_impl_cores():
    """哪些核**真的有**音频输出：.h 里声明了 short 环形缓冲，且同名缓冲在 .cpp 里被使用。"""
    core = os.path.join(REPO, "src", "core")
    files = [f for f in sorted(os.listdir(core)) if f.endswith((".h", ".cpp"))]
    bufs = {}     # stem -> set(buffer names)
    texts = {}
    for fn in files:
        stem, ext = os.path.splitext(fn)
        t = io.open(os.path.join(core, fn), encoding="utf-8", errors="replace").read()
        texts[fn] = t
        if ext == ".h":
            for m in BUF_NAME_RE.finditer(t):
                bufs.setdefault(stem, set()).add(m.group(1))
    names = set()
    for stem, bs in bufs.items():
        cpp = texts.get(stem + ".cpp", "")
        if not cpp:
            continue
        if any(b in cpp for b in bs):
            core_id = stem.split("_")[0]
            if core_id == "sdsp":
                core_id = "sfc"
            names.add(core_id)
    # SFC 实跑音频由 src/core/sdsp.h / SDSP 提供（输出写入 Spc700/Sfc 环）
    if "sdsp.cpp" in texts and "sdsp.h" in texts:
        names.add("sfc")
    return names


def save_cores():
    p = os.path.join(REPO, "tools", "save_gate.py")
    if not os.path.exists(p):
        return set()
    t = io.open(p, encoding="utf-8", errors="replace").read()
    # BASELINE 字典的键
    m = re.search(r"BASELINE\s*=\s*\{(.*?)\n\}", t, re.S)
    if not m:
        return set()
    return set(re.findall(r'"([a-z0-9]+)"\s*:', m.group(1)))


def matrix():
    ex = exam_names()
    pc, pna = probe_cores()
    sc = save_cores()
    ai = audio_impl_cores()
    pair_of = {}
    for a, b, why in SHARED_HW:
        pair_of.setdefault(a, []).append((b, why))
        pair_of.setdefault(b, []).append((a, why))

    rows = []
    gaps = 0
    for c in CORES:
        has_loud = (u"%s-loudness-exam" % c) in ex or (c == "sfc" and "sfc-sdsp-exam" in ex)
        loud = ("yes" if has_loud else "no")   # ex 存考卷名，不带 --
        # 响度只对"有独立音频硬件"的核适用
        if c in ("dos", "java", "msx", "zx"):
            loud = "n/a"
        # ★ R1414：**没写音频硬件**的核，缺的是实现而非考卷 —— 不能当成同一种缺口
        if c not in ai and loud == "no":
            loud = "n/a(未实现)"
        if c in pc:
            dead = "n/a(模型)" if c in pna else "yes"
        else:
            dead = "no"
        sav = "yes" if c in sc else "no"
        sh = "yes" if c in pair_of else "no"
        if loud == "no":
            gaps += 1
        if dead == "no":
            gaps += 1
        if sh == "no" and c not in README_NOTE:
            gaps += 1
        rows.append((c, loud, dead, sav, sh))
    return rows, gaps, pair_of


def run():
    """给 regress 当流程闸门：矩阵必须能生成，且缺口数不超过基线。"""
    rows, gaps, _ = matrix()
    base = 18   # R1430：SFC 补上响度基线，缺口回到 18
    detail = u"覆盖矩阵 %d 核 · 缺口 %d（基线 %d）" % (len(rows), gaps, base)
    return (gaps <= base, detail)


def main():
    rows, gaps, pair_of = matrix()
    print(u"三条验证线索的覆盖矩阵（loud=响度 dead=死寄存器 save=存档 sh=跨核）")
    print(u"  %-8s %-6s %-9s %-5s %-5s  %s" % ("core", "loud", "dead", "save", "sh", "备注"))
    for c, loud, dead, sav, sh in rows:
        note = README_NOTE.get(c, "")
        if c in pair_of:
            note = u"配对: " + ", ".join("%s(%s)" % (x, w) for x, w in pair_of[c]) + ("; " + note if note else "")
        print(u"  %-8s %-6s %-9s %-5s %-5s  %s" % (c, loud, dead, sav, sh, note))
    print(u"合计缺口 %d" % gaps)
    print(u"下一步队列（loud=no 且非 n/a 的核）：")
    for c, loud, dead, sav, sh in rows:
        if loud == "no":
            print(u"  - %s：缺响度基线" % c)
    return 0


if __name__ == "__main__":
    import sys
    sys.exit(main())
