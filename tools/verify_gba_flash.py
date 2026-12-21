#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 80 轮：GBA **FLASH** 存档的外部核对器（判定基准 = 落盘文件，由另一个进程读）。

夹具 T23（tools/gbademo.py，--gba-backup flash64/flash128 --gba-savmode 1）执行后：
  扇区 4（0x4000-0x4FFF）：0x4000 = 0x0A（0x5A 编程后再编程 0x0F ⇒ 闪存只能 1→0：0x5A&0x0F），
                            其余 0x4001-0x4FFF = FF（擦除态）
  扇区 5（0x5000-0x5FFF）：0x5010 = 持久计数器（首轮 = FF+1 = 0x00、二轮 = 0x01、…），
                            其余 = FF
  窗口 1（仅 128K：0x10000-0x1FFFF）：0x12000 = 0x77（B0h 切窗口后编程），其余 = FF
  其余全部 = FF（没有无关内存误落盘 / 写入越界）

用法: python tools/verify_gba_flash.py [gba/hmds-demo-flash128.sav] [运行轮次(1起)] [128|64]
      不给轮次 ⇒ 只核对布局，不核对计数器。
退出码 0 = 全部通过。
"""
import sys

CTR_OFF = 0x5010


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'gba/hmds-demo-flash128.sav'
    run = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    is128 = not (len(sys.argv) > 3 and sys.argv[3] == '64')
    try:
        data = open(path, 'rb').read()
    except OSError:
        print('FAIL 找不到 %s' % path)
        return 1
    cap = 131072 if is128 else 65536
    bad = 0
    if len(data) != cap:
        print('FAIL 尺寸=%d，期望 %d（%s）' % (len(data), cap, 'FLASH 128K' if is128 else 'FLASH 64K'))
        bad += 1
    print('文件 %s  %d 字节' % (path, len(data)))

    def chk(off, want, why):
        nonlocal bad
        got = data[off] if off < len(data) else None
        ok = got == want
        if not ok:
            bad += 1
        print('%s 0x%05X = 0x%02X（期望 0x%02X）%s' % ('PASS' if ok else 'FAIL', off,
              got if got is not None else -1, want, ' ' + why))

    chk(0x4000, 0x0A, '扇区4：编程 0x5A 后再编程 0x0F = AND 0x0A（闪存只能 1→0）')
    for off in range(0x4001, 0x5000):
        if data[off] != 0xFF:
            print('FAIL 扇区4 残留：0x%05X = 0x%02X（应 FF）' % (off, data[off]))
            bad += 1
            break
    else:
        print('PASS 扇区4 其余全 FF')
    for off in range(0x5000, 0x6000):
        if off == CTR_OFF:
            continue
        if data[off] != 0xFF:
            print('FAIL 扇区5 残留：0x%05X = 0x%02X（应 FF，计数器外必须干净）' % (off, data[off]))
            bad += 1
            break
    else:
        print('PASS 扇区5 除计数器外全 FF')
    if is128:
        chk(0x12000, 0x77, '窗口1 的 0x2000 = 0x77（B0h 切窗后编程）')
        chk(0x2000, 0xFF, '窗口0 的 0x2000 = FF（两窗独立 ⇒ 证明窗口切换真的生效）')
    if run:
        want = (run - 1) & 0xFF          # 首轮：FF+1 = 00；二轮：00+1 = 01 …
        chk(CTR_OFF, want, '持久计数器（第 %d 轮应 = 0x%02X）' % (run, want))
    # 计数器之外的其它扇区（0/1/2/3、6..、以及 64K 外）必须全 FF
    stray = None
    for off in range(0, len(data)):
        if 0x4000 <= off < 0x6000:
            continue
        if is128 and 0x12000 <= off < 0x12100:
            continue
        if data[off] != 0xFF:
            stray = off
            break
    if stray is not None:
        print('FAIL 无关区域非 FF：0x%05X = 0x%02X' % (stray, data[stray]))
        bad += 1
    else:
        print('PASS 无关区域全 FF')
    print('结论: %s' % ('PASS' if bad == 0 else 'FAIL（%d 处）' % bad))
    return 0 if bad == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
