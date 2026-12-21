#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
fetch_tests.py —— ★ 第 107 轮：拉取外部测试语料（SingleStepTests/65816）

为什么需要它：本项目此前的验收全部是"自写夹具 + 自算期望"，没有判伪能力。
本脚本把第三方单步测试集取到本地：git **稀疏克隆**（--filter=blob:none），
只下载清单里列出的那几个 JSON，不拉 489MB 全量。

网络现实（2026-11-01 实测，本机）：
  · raw.githubusercontent.com 被重置、jsDelivr 只有 ~13KB/s；
  · `git clone --filter=blob:none --sparse` + `git sparse-checkout add` 走 git 通道，约 90KB/s，
    且**可断点续传**（已取到的文件不会重下）⇒ 本项目统一用这条通路。
  · 单文件约 4~7MB、耗时 1 分钟上下，故按清单逐个 add，失败重试，绝不整批失败。

用法：
    python tools/fetch_tests.py --list           # 只打印清单与已取数量
    python tools/fetch_tests.py --wave 1         # 取第 1 批（默认）
    python tools/fetch_tests.py --ops 69,A5,AD   # 指定操作码（默认取 .e 与 .n 两种模式）
    python tools/fetch_tests.py --modes e        # 只取仿真模式
"""

import os
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
DST = os.path.join(REPO, "tools", "testroms", "sst-sparse")
REMOTE = "https://github.com/SingleStepTests/65816"

# 第 1 批：把 65816 的"操作族 × 寻址模式"全覆盖一遍（每项 1 万条用例）
WAVE1 = [
    # 传送/算术已验：69 ADC #imm, E9 SBC #imm
    "69", "E9",
    # 载入：覆盖 直接页 / dp,X / 绝对 / 绝对,X / 绝对,Y / (dp,X) / (dp),Y / (dp) / [dp] / [dp],Y / 长 / 长,X / 栈相对 / (sr,S),Y
    "A5", "B5", "AD", "BD", "B9", "A1", "B1", "B2", "A7", "B7", "AF", "BF", "A3", "B3",
    # 存储：绝对 / 长,X / dp / dp,X
    "8D", "9F", "85", "95",
    # 读改写：INC/DEC/ASL/LSR/ROL/ROR（acc 与 dp/abs/abs,X）
    "E6", "C6", "1A", "3A", "0A", "4A", "2A", "6A", "0E", "1E", "06",
    # 比较
    "C9", "E0", "C0", "24", "2C", "89",
    # 子程序/返回
    "20", "60", "6B", "5C", "22", "6B",
    # 分支（含 16 位 BRL）
    "F0", "D0", "80", "82",
    # 栈：PHP/PLP/PHA/PLA/PHX/PLX/PHY/PLY/PHK/PHB/PLB/PEA/PEI/PER
    "08", "28", "48", "68", "DA", "FA", "5A", "7A", "4B", "8B", "AB", "F4", "D4", "62",
    # 标志/交换
    "C2", "E2", "FB", "EB", "9B", "BB", "1B", "3B", "5B", "7B",
    # 块搬移与中断
    "54", "44", "00", "02",
    # 存储清零
    "9C", "64",
]

WAVE2 = [
    # 第二波：把 ORA/AND/EOR/CMP/SBC 的其余寻址模式补齐，用于交叉验证寻址实现
    "09", "29", "49", "05", "25", "45", "0D", "2D", "4D",
    "0F", "2F", "4F", "07", "27", "47", "17", "37", "57",
    "03", "23", "43", "12", "32", "52", "01", "21", "41", "11", "31", "51",
    "C5", "D5", "CD", "DD", "D9", "DF", "C7", "D7", "C3", "D3", "C1", "D1",
    "E5", "F5", "ED", "FD", "F9", "EF", "E7", "F7", "E3", "F3", "E1", "F1",
    "74", "9E", "34", "3C", "84", "86", "8C", "8E", "94", "96", "04", "14",
]


def run(cmd, cwd=None):
    return subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, encoding="utf-8", errors="replace")


def ensure_repo():
    if os.path.isdir(os.path.join(DST, ".git")):
        return True
    os.makedirs(os.path.dirname(DST), exist_ok=True)
    # 目录可能残留半成品：先清掉再克隆
    if os.path.isdir(DST):
        import shutil
        shutil.rmtree(DST, ignore_errors=True)
    print(f"初始化稀疏克隆 → {DST}")
    r = run(["git", "clone", "--depth", "1", "--filter=blob:none", "--sparse", REMOTE, DST])
    if r.returncode != 0:
        print("克隆失败：", (r.stderr or r.stdout).strip()[:400])
        return False
    return True


def have(ops_mode):
    return os.path.exists(os.path.join(DST, "v1", ops_mode))


def main():
    args = sys.argv[1:]
    if not args or "--list" in args:
        wave = 1
        for a in args:
            if a.startswith("--wave"):
                wave = int(args[args.index(a) + 1]) if a == "--wave" else wave
        ops = WAVE1 if wave == 1 else WAVE2
        print(f"第 {wave} 批：{len(ops)} 个操作码 × 2 模式")
        got = 0
        for o in ops:
            for m in ("e", "n"):
                if have(f"{o}.{m}.json"):
                    got += 1
        print(f"已取到 {got}/{len(ops) * 2} 个文件")
        return 0

    wave = 1
    modes = ["e", "n"]
    ops = None
    i = 0
    while i < len(args):
        a = args[i]
        if a == "--wave":
            wave = int(args[i + 1]); i += 2
        elif a == "--modes":
            modes = list(args[i + 1]); i += 2
        elif a == "--ops":
            ops = [x.strip() for x in args[i + 1].split(",") if x.strip()]; i += 2
        else:
            i += 1
    if ops is None:
        ops = WAVE1 if wave == 1 else WAVE2

    if not ensure_repo():
        return 1

    todo = []
    for o in ops:
        for m in modes:
            f = f"{o}.{m}.json"
            if not have(f):
                todo.append(f"/v1/{f}")
    print(f"待取 {len(todo)} 个文件（已有 {len(ops) * len(modes) - len(todo)} 个）")

    ok = fail = 0
    t0 = time.time()
    for n, pat in enumerate(todo, 1):
        name = os.path.basename(pat)
        done = False
        for attempt in range(1, 4):
            r = run(["git", "sparse-checkout", "add", pat], cwd=DST)
            if r.returncode == 0 and have(name):
                done = True
                break
            time.sleep(3)
        if done:
            ok += 1
            mb = os.path.getsize(os.path.join(DST, "v1", name)) / 1048576.0
            print(f"[{n}/{len(todo)}] {name} OK ({mb:.1f}MB, 累计 {time.time()-t0:.0f}s)", flush=True)
        else:
            fail += 1
            print(f"[{n}/{len(todo)}] {name} FAIL（重试 3 次仍失败，跳过）", flush=True)

    print(f"\n完成：成功 {ok}，失败 {fail}，耗时 {time.time()-t0:.0f}s")
    return 0 if fail == 0 else 2


if __name__ == "__main__":
    sys.exit(main())
