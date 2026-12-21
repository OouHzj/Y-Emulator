# -*- coding: utf-8 -*-
"""从 src/main.cpp 生成 docs/CORE_COMMANDS.md（**不手写**）。

闸门 `core-commands` 会与生成结果双向核对 —— 手改这张表会让闸门变红，
重新跑本脚本即可修复。
"""
import io
import os
import re
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MAIN = os.path.join(REPO, "src", "main.cpp")
OUT = os.path.join(REPO, "docs", "CORE_COMMANDS.md")

CORES = ["nds", "gba", "gb", "nes", "md", "pce", "wsc", "sfc",
         "n64", "dos", "ss", "cps1", "sms", "psx", "msx", "zx"]
CMDS = ["status", "exam", "soak", "roundtrip", "sample", "audio", "rom-test"]
LABEL = {
    "nds": u"NDS", "gba": u"GBA", "gb": u"GB/GBC", "nes": u"NES", "md": u"MD",
    "pce": u"PCE", "wsc": u"WSC", "sfc": u"SFC", "n64": u"N64", "dos": u"DOS",
    "ss": u"SS", "cps1": u"CPS1", "sms": u"SMS/GG", "psx": u"PSX",
    "msx": u"MSX1", "zx": u"ZX Spectrum",
}


def build():
    text = io.open(MAIN, encoding="utf-8").read()
    got = {c: set() for c in CORES}
    for m in re.finditer(r"--([a-z0-9]+)-(status|exam|soak|roundtrip|sample|audio|rom-test)\b", text):
        if m.group(1) in got:
            got[m.group(1)].add(m.group(2))
    miss = sum(1 for c in CORES for cmd in CMDS if cmd not in got[c])

    L = []
    L.append(u"# 各核诊断命令矩阵")
    L.append(u"")
    L.append(u"> 本文件由 `tools/make_core_commands.py` **从 `src/main.cpp` 生成**，不要手改。")
    L.append(u"> 闸门 `core-commands` 与源码**双向核对**：任一侧漂移都会变红。")
    L.append(u"")
    L.append(u"缺失合计 %d 项（%d 核 × %d 命令 = %d 项中）。" %
             (miss, len(CORES), len(CMDS), len(CORES) * len(CMDS)))
    L.append(u"")
    L.append(u"| 核 | " + u" | ".join(CMDS) + u" |")
    L.append(u"|---|" + u"|".join(["---"] * len(CMDS)) + u"|")
    for c in CORES:
        L.append(u"| %s | %s |" % (c, u" | ".join(
            u"✅" if cmd in got[c] else u"❌" for cmd in CMDS)))
    L.append(u"")
    L.append(u"## 列的含义")
    L.append(u"")
    L.append(u"| 命令 | 作用 |")
    L.append(u"|---|---|")
    L.append(u"| `--<核>-status` | 一屏摘要：部件 / 缺口 / 存档长度（实时算）/ 商业口径 |")
    L.append(u"| `--<核>-exam` | 考卷：部件行为的逐条断言 |")
    L.append(u"| `--<核>-soak` | 长跑：跑 N 帧按间隔采样屏幕摘要，报告 `unstable` |")
    L.append(u"| `--<核>-roundtrip` | 存档自洽：存盘 → 复位 → 读盘 → **再存** → 两次字节必须相等 |")
    L.append(u"| `--<核>-sample` | 生成或校验内置样例 |")
    L.append(u"| `--<核>-audio` | 音频路径自检：推入样本数、非零数、峰值 |")
    L.append(u"| `--<核>-rom-test` | 用真实 ROM/快照跑一遍，报告画面与寄存器 |")
    L.append(u"")
    L.append(u"**通用命令**：`soak` 与 `roundtrip` 由 `src/core/core_soak.cpp` **一份实现覆盖 16 核**，")
    L.append(u"只用 `IEmulatorCore` 的公共接口；两者**都要求带 ROM 路径**。")
    L.append(u"")
    L.append(u"## 缺口（按此补齐）")
    L.append(u"")
    by_core = {}
    for c in CORES:
        for cmd in CMDS:
            if cmd not in got[c]:
                by_core.setdefault(c, []).append(cmd)
    for c in CORES:
        if c in by_core:
            L.append(u"- **%s**：缺 `%s`" % (LABEL[c], u"`、`".join(by_core[c])))
    L.append(u"")
    L.append(u"## 已知问题（R1210 实测 → **R1238–R1240 全部修完**）")
    L.append(u"")
    L.append(u"这些**不是命令缺失**，是**核本身的健壮性缺陷**。R1210 记录时通用命令一律要求带 ROM 以避开；现在三条都已修，探针（`--reset-probe` / `--save-probe`）**不需要 ROM** 就能验。")
    L.append(u"")
    L.append(u"| 核 | 问题 | 触发 |")
    L.append(u"|---|---|---|")
    L.append(u"| ~~`nds` `nes` `md` `cps1` `sms`~~ | ~~未载入 ROM 时 `Reset()` 走到崩溃处理器~~ "
         u"—— **R1238 已修**：根因是 `NES::Rd()` 在**空 PRG 上取模**"
         u"（`prg[(a-0x8000) % prg.size()]`，除以零 → abort → 退出码 3）；"
         u"已改为返回 0（open bus），且 `NesCore::Reset()` 在无 ROM 时不再跳到 0xC000。 "
         u"闸门 `reset-probe` 逐个进程验证 **16 核** | `--reset-probe <核>` |")
    L.append(u"| ~~`n64`~~ | ~~`SaveState` 成功但 `LoadState` 拒绝自己的存档~~ "
         u"—— **R1239 已修**：`SaveState` 写 12 字节头（magic+pc+steps），"
         u"而 `LoadState` 的最低长度按 16 字节算，**多算 4 字节**，永远判太短；"
         u"现两边共用常量并改为精确长度校验 | `--save-probe n64` |")
    L.append(u"| ~~`psx`~~ | ~~未实现 `SaveState`~~ —— **R1240 已修**："
             u"`Psx::SaveFullState`（R1059 就实现了：CPU + 2MB RAM + 帧缓冲 + "
             u"24 声部 + 512KB 声音 RAM）本身没问题，是 `PsxCore` 适配器里两个方法"
             u"**硬返回 false**，对外表现成\"不支持存档\"；本轮只改接线 "
             u"| `--save-probe psx`（2775704 字节往返一致） |")
    return u"\n".join(L) + u"\n", miss


def main():
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    text, miss = build()
    if "--check" in sys.argv:
        cur = io.open(OUT, encoding="utf-8").read() if os.path.exists(OUT) else u""
        if cur != text:
            print(u"FAIL: docs/CORE_COMMANDS.md 与生成结果不一致（跑不带 --check 的版本修复）")
            return 1
        print(u"OK: 矩阵与源码一致（缺失 %d 项）" % miss)
        return 0
    io.open(OUT, "w", encoding="utf-8").write(text)
    print(u"已生成 %s（缺失 %d 项）" % (OUT, miss))
    return 0


if __name__ == "__main__":
    sys.exit(main())
