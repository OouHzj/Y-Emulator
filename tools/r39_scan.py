#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第39轮：名字界面「決定/確認」触区扫描。
在**单次运行**内按时间顺序注入大量独立单击（--touchseq），并用 --vhash 观察下屏 PAL
是否离开名字界面的 9D67520E270A210B，从而定位第一个"有效"触点。
用法：python tools/r39_scan.py <x0> <x1> <dx> <y0> <y1> <dy> [startFrame] [step]
"""
import subprocess, sys, os, re

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(ROOT, 'build', 'hmds.exe')
NAME_PAL = '9D67520E270A210B'

def build_order(x0, x1, dx, y0, y1, dy):
    xs = list(range(x0, x1 + 1, dx))
    ys = list(range(y0, y1 + 1, dy))
    order = []
    for i, y in enumerate(ys):
        row = xs if i % 2 == 0 else xs[::-1]
        order += [(x, y) for x in row]
    return order

def run(order, start=700, step=24, dur=8, vhash=4):
    base = start + step * (len(order) + 4) + 200
    args = [EXE, '--test', str(base), '--vhash', str(vhash)]
    labels = []          # (frame, x, y)
    args += ['--touchseq', '200', 'on', '128', '96', '--touchseq', '201', 'off']
    args += ['--touchseq', '400', 'on', '240', '180', '--touchseq', '412', 'off']
    labels.append((400, 240, 180))
    frame = start
    for (x, y) in order:
        args += ['--touchseq', str(frame), 'on', str(x), str(y)]
        args += ['--touchseq', str(frame + dur), 'off']
        labels.append((frame, x, y))
        frame += step
    args += ['--keyat', '300', '0x0FFE', '--keyat', '400', '0x0FFF',
             '--keyat', '500', '0x0FFE', '--keyat', '600', '0x0FFF']
    # 场景切换检测：引擎 A 的 DISPCNT/BGxCNT（0x04000000-0x04000010）被重写即为"换场"
    args += ['--watch', '400006C', '400006E']
    subprocess.run(args, cwd=ROOT, capture_output=True)
    log = os.path.join(ROOT, 'emu_log.txt')
    data = open(log, 'rb').read().decode('utf-8', 'replace')
    rows = []
    for m in re.finditer(r'内容哈希\s+帧\s*(\d+)\s+VRAM=(\w+)\s+PAL=(\w+)\s+OAM=(\w+)', data):
        rows.append((int(m.group(1)), m.group(2), m.group(3), m.group(4)))
    disps = []
    for m in re.finditer(r'监视写: cpu(\d) PC=0x(\w+) 写 0x(04\d{6}) = 0x(\w+) \(size(\d+)\) 帧(\d+)', data):
        disps.append((int(m.group(6)), m.group(3), m.group(4)))
    return rows, labels, base, disps

def main():
    x0, x1, dx, y0, y1, dy = map(int, sys.argv[1:7])
    start = int(sys.argv[7]) if len(sys.argv) > 7 else 700
    step = int(sys.argv[8]) if len(sys.argv) > 8 else 24
    order = build_order(x0, x1, dx, y0, y1, dy)
    rows, labels, base, disps = run(order, start=start, step=step)
    print("点数=%d  总帧=%d  vhash 行数=%d  显示写行数=%d" % (len(order), base, len(rows), len(disps)))
    # 先看有没有"引擎A 显示寄存器被重写"（帧 >= 620）= 换场信号
    late = [d for d in disps if d[0] >= 620]
    if late:
        print("★ 引擎A 显示寄存器在帧≥620 被重写 %d 次：" % len(late))
        for d in late[:10]:
            cand = [l for l in labels if l[0] < d[0]]
            print("   帧%d 写 %s = %s  (最近点击帧%d)" % (d[0], d[1], d[2], cand[-1][0] if cand else -1))
    else:
        print("帧≥620 引擎A 显示寄存器未被重写（无换场）")
    basepal = None
    for rec in rows:
        fr, vram, pal, oam = rec
        if fr < 620:
            continue
        if basepal is None:
            basepal = rec
            print("帧%d 基线 VRAM=%s PAL=%s OAM=%s" % rec)
            continue
        if rec[1:] != basepal[1:]:
            cand = [l for l in labels if l[0] < fr]
            print("★ 内容变化 帧%d (最近点击帧%d)" % (fr, cand[-1][0] if cand else -1))
            break
    for s in sorted(set(r[3] for r in rows if r[0] >= 620)):
        print("  OAM=%s" % s)

if __name__ == '__main__':
    main()
