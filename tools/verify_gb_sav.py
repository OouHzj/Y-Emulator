#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 86 轮：GB ERAM 存档的外部核对器（判定基准 = 落盘 .sav，由另一进程读）。

夹具（tools/gbtest.py）写入：
  偏移 0x000 = DE B1（签名，每轮由 ROM 重写 ⇒ 看不出载入）
  偏移 0x100 = 持久计数器（读→+1→写回；首轮 = 0+1 = 1、二轮 = 2 …）
  其余（除上述）= 0（上电态；证明没有无关内存误落盘）

用法: python tools/verify_gb_sav.py [gba/hmds-gbtest.sav] [期望轮次(1起)]
退出码 0 = 全部通过。
"""
import sys

SIG = bytes([0xDE, 0xB1])
CTR_OFF = 0x100


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'gba/hmds-gbtest.sav'
    run = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    try:
        data = open(path, 'rb').read()
    except OSError:
        print('FAIL 找不到 %s' % path)
        return 1
    bad = 0
    if len(data) != 8192:
        print('FAIL 尺寸=%d，期望 8192（1 bank × 8KB）' % len(data))
        bad += 1
    print('文件 %s  %d 字节' % (path, len(data)))
    if data[0:2] == SIG:
        print('PASS 签名 = %s' % SIG.hex())
    else:
        print('FAIL 签名 = %s，期望 %s' % (data[0:2].hex(), SIG.hex()))
        bad += 1
    if run:
        want = run & 0xFF          # 上电 ERAM = 0 ⇒ 第 run 轮计数器 = run
        got = data[CTR_OFF]
        if got == want:
            print('PASS 计数器 = %d（第 %d 轮 ⇒ .sav 载入生效）' % (got, run))
        else:
            print('FAIL 计数器 = %d，第 %d 轮应 = %d' % (got, run, want))
            bad += 1
    stray = None
    for off in range(len(data)):
        if off < 2 or off == CTR_OFF:
            continue
        if data[off] != 0:
            stray = off
            break
    if stray is not None:
        print('FAIL 无关区域非零：0x%04X = %02X' % (stray, data[stray]))
        bad += 1
    else:
        print('PASS 无关区域全零')
    print('结论: %s' % ('PASS' if bad == 0 else 'FAIL（%d 处）' % bad))
    return 0 if bad == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
