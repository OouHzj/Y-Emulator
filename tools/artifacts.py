#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""artifacts.py —— 产物清单（R821）

把一次运行会产出的文件列成清单（名称 / 大小 / 时间），方便用户知道"跑完生成了什么"。

用法：
    python tools/artifacts.py
    python tools/artifacts.py --dir output
"""
import os
import sys
import time

try:
    sys.stdout.reconfigure(errors="replace")
except Exception:
    pass

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
KNOWN = [
    ("build/md_exam.wav", "MD 音频（RIFF/44100）"),
    ("build/md_path.wav", "MD 音频（自定义路径验证用）"),
    ("build/md_frame.bmp", "MD 扫描线测试图（320x224）"),
    ("build/md_plane.bmp", "MD VRAM 渲染图（320x224）"),
    ("build/md_vdp.bmp", "MD 真 VDP 输出（当前空白）"),
    ("build/md_tiles.bmp", "MD 16 个真实 tile 上屏（R956）"),
    ("build/md_test.srm", "MD SRAM（8KB 往返测试）"),
    ("gba/hmds-md.srm", "MD SRAM（自动保存位置）"),
    ("build/buildstats.json", "构建统计"),
    ("emu_log.txt", "运行日志"),
]


def main():
    base = ROOT
    if "--dir" in sys.argv:
        base = os.path.join(ROOT, sys.argv[sys.argv.index("--dir") + 1])
    print("目录:", os.path.relpath(base, ROOT))
    print("%-26s %10s  %-19s %s" % ("文件", "字节", "修改时间", "说明"))
    total = 0
    for rel, desc in KNOWN:
        p = os.path.join(ROOT, rel)
        if os.path.exists(p):
            st = os.stat(p)
            total += st.st_size
            print("%-26s %10d  %-19s %s" % (
                rel, st.st_size,
                time.strftime("%Y-%m-%d %H:%M:%S", time.localtime(st.st_mtime)), desc))
    print("合计:", total, "字节")
    return 0


if __name__ == "__main__":
    sys.exit(main())
