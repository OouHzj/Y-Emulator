#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""tools/soak.py —— 每核 soak 跑批（第 266 轮）

目的：不是"能跑一帧"，而是"连续跑 N 帧不崩、不卡死、画面哈希稳定"。
做法：对每个有夹具的核，用 --play 跑固定帧数（默认 10 分钟等效 = 60fps × 600s，可按 --frames 覆盖），
      记录墙钟时间、退出码、是否输出屏幕哈希；最后写一份 Markdown 报告并给出 SOAK OK/FAIL。

用法：
    python tools/soak.py                 # 默认每核 36000 帧（10 分钟 @60fps，实际跑得快）
    python tools/soak.py --frames 600    # 快速自检
    python tools/soak.py --report dist/soak.md
"""
import argparse
import datetime
import os
import subprocess
import sys
import time

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(REPO, "build", "hmds.exe")
LOG = os.path.join(REPO, "emu_log.txt")

# 核 → 夹具（与 regress 的渲染闸门同一批，避免"另一套夹具"失真）
FIXTURES = [
    ("nds", "rom/牧场物语精灵驿站.nds", 2),
    ("gba", "gba/hmds-demo.gba", 1),
    ("gb",  "gba/hmds-gbtest.gb", 1),
    ("nes", "gba/hmds-nesdemo.nes", 1),
    ("md",  "gba/hmds-mddemo.bin", 1),
    ("pce", "gba/hmds-pcedemo.bin", 1),
    ("wsc", "gba/hmds-wscdemo.wsc", 1),
    ("sfc", "gba/hmds-sfcdemo.bin", 1),
    ("n64", "gba/hmds-n64demo.n64", 1),
    ("dos", "gba/hmds-dosdemo.com", 1),
]


def run_one(core, rom, frames):
    cmd = [EXE, "--play", rom, "--play-core", core, "--play-frames", str(frames),
           "--play-hash", "--noaudio", "--log-level", "warn"]
    t0 = time.time()
    try:
        p = subprocess.run(cmd, cwd=REPO, capture_output=True, timeout=900)
        rc = p.returncode
        out = (p.stdout or b"").decode("utf-8", "replace")
    except subprocess.TimeoutExpired:
        rc = -9
        out = ""
    dt = time.time() - t0
    hashed = "屏幕哈希" in out
    if not hashed and os.path.exists(LOG):
        tail = open(LOG, encoding="utf-8", errors="replace").read()[-4000:]
        hashed = "播放屏幕哈希" in tail
    return rc, dt, hashed


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--frames", type=int, default=36000, help="每核帧数（默认 10 分钟 @60fps）")
    ap.add_argument("--report", default="", help="报告路径（默认 dist/soak-<日期>.md）")
    a = ap.parse_args()

    if not os.path.exists(EXE):
        print("没有 build/hmds.exe，先跑 python tools/build.py")
        return 2
    rows, ok = [], 0
    for core, rom, _screens in FIXTURES:
        if not os.path.exists(os.path.join(REPO, rom)):
            rows.append((core, rom, a.frames, 0.0, "缺夹具", False))
            continue
        rc, dt, hashed = run_one(core, rom, a.frames)
        good = (rc == 0) and hashed
        ok += 1 if good else 0
        rows.append((core, rom, a.frames, dt, "exit=%d%s" % (rc, "" if hashed else " 无哈希"), good))
        print("%-4s %-28s %6d 帧 %6.1fs %s" % (core, rom, a.frames, dt, "OK" if good else "FAIL"))

    total = len(rows)
    now = datetime.datetime.now()
    out = a.report or os.path.join(REPO, "dist", "soak-%s.md" % now.strftime("%Y%m%d"))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# soak 报告（%s）\n\n" % now.strftime("%Y-%m-%d %H:%M"))
        f.write("每核帧数：%d（≈ %.0f 秒游戏时间）\n\n" % (a.frames, a.frames / 60.0))
        f.write("| 核 | 夹具 | 帧数 | 墙钟 | 结果 |\n|---|---|---|---|---|\n")
        for core, rom, frames, dt, note, good in rows:
            f.write("| %s | `%s` | %d | %.1fs | %s %s |\n" % (core, rom, frames, dt, "OK" if good else "FAIL", note))
        f.write("\n结论：**SOAK %s（%d/%d）**\n" % ("OK" if ok == total else "FAIL", ok, total))
    print("报告:", out)
    print("SOAK %s（%d/%d）" % ("OK" if ok == total else "FAIL", ok, total))
    return 0 if ok == total else 1


if __name__ == "__main__":
    sys.exit(main())