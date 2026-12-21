#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 80 轮：GBA **EEPROM** 存档的外部核对器（判定基准 = 落盘文件，由另一个进程读）。

夹具 T24（tools/gbademo.py，--gba-backup eeprom64k --gba-savmode 2）执行后：
  块 1（偏移 8-15） = DE AD BE EF 11 22 44 88（DMA3 位流写入，读回已在期望表判过）
  块 0（偏移 0-7）  = [持久计数器, C0, FF, EE, 00, 11, 22, 33]
                      计数器：首轮 = FF+1 = 00、二轮 = 00+1 = 01 …（读→+1→写回整块）
  其余（16-8191）   = FF（擦除态；证明没有无关内存误落盘）

用法: python tools/verify_gba_eeprom.py [gba/hmds-demo-eeprom.sav] [运行轮次(1起)]
      不给轮次 ⇒ 只核对块 1，不核对计数器。
退出码 0 = 全部通过。
"""
import sys

BLK1 = bytes([0xDE, 0xAD, 0xBE, 0xEF, 0x11, 0x22, 0x44, 0x88])
TAIL = bytes([0xC0, 0xFF, 0xEE, 0x00, 0x11, 0x22, 0x33])


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'gba/hmds-demo-eeprom.sav'
    run = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    try:
        data = open(path, 'rb').read()
    except OSError:
        print('FAIL 找不到 %s' % path)
        return 1
    bad = 0
    if len(data) != 8192:
        print('FAIL 尺寸=%d，期望 8192（EEPROM 64Kbit）' % len(data))
        bad += 1
    print('文件 %s  %d 字节' % (path, len(data)))
    if data[8:16] == BLK1:
        print('PASS 块1 = %s（位流写入的固定图案）' % BLK1.hex())
    else:
        print('FAIL 块1 = %s，期望 %s' % (data[8:16].hex(), BLK1.hex()))
        bad += 1
    if data[1:8] == TAIL:
        print('PASS 块0 后 7 字节 = %s（运行期拼的写流）' % TAIL.hex())
    else:
        print('FAIL 块0 后 7 字节 = %s，期望 %s' % (data[1:8].hex(), TAIL.hex()))
        bad += 1
    if run:
        want = (run - 1) & 0xFF
        got = data[0]
        if got == want:
            print('PASS 持久计数器 = 0x%02X（第 %d 轮）' % (got, run))
        else:
            print('FAIL 持久计数器 = 0x%02X，第 %d 轮应 = 0x%02X' % (got, run, want))
            bad += 1
    stray = None
    for off in range(16, len(data)):
        if data[off] != 0xFF:
            stray = off
            break
    if stray is not None:
        print('FAIL 块2 起出现非 FF：0x%04X = 0x%02X' % (stray, data[stray]))
        bad += 1
    else:
        print('PASS 块2 起全 FF（擦除态干净）')
    print('结论: %s' % ('PASS' if bad == 0 else 'FAIL（%d 处）' % bad))
    return 0 if bad == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
