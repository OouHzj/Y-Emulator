#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""第 79 轮：GBA 存档的**外部**核对器。

判定基准是**落盘的 .sav 文件本身**（由另一个进程读），不是模拟器内存里的自述。
夹具（tools/gbademo.py 的 T22）往 0x0E000000 写了这些签名，本脚本逐字节核对：

  偏移 0x000  48 53 41 4D 31 56 41 53   （两个小端字 0x4D415348 / 0x53415631）
  偏移 0x008  00 00 00 00               （显式写 0 ⇒ 不是"未初始化"）
  偏移 0x100  EF BE AD DE               （小端 0xDEADBEEF）
  偏移 0x104  小端 32 位**持久计数器**   （夹具读→+1→写回；期望值由命令行给 ⇒ 证明上一轮的 .sav 真被载入）
  其余字节   必须全 0                   （证明没有把别的内存内容误落盘）

用法: python tools/verify_gba_sav.py [gba/hmds-demo.sav] [期望计数值]
      不给第二个参数 ⇒ 只核对签名，不核对计数器。
退出码 0 = 全部核对通过；非 0 = 不符（并打印差异）。
"""
import os
import struct
import sys

EXPECT = {0: bytes([0x48, 0x53, 0x41, 0x4D, 0x31, 0x56, 0x41, 0x53]),
          8: bytes(4),
          0x100: bytes([0xEF, 0xBE, 0xAD, 0xDE])}
CTR_OFF = 0x104


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.dirname(here)
    path = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, 'gba', 'hmds-demo.sav')
    if not os.path.exists(path):
        print('FAIL 找不到 %s ⇒ 先跑: ./build/hmds.exe --gba-selftest' % path)
        return 1
    data = open(path, 'rb').read()
    print('文件 %s  %d 字节' % (path, len(data)))
    bad = 0
    if len(data) != 32768:
        print('FAIL 尺寸=%d，期望 32768（★第 80 轮起 SRAM 按器件容量 32K 落盘；旧 64K 是无类型时代的窗口全量）' % len(data))
        bad += 1
    for off, want in EXPECT.items():
        got = data[off:off + len(want)]
        if got != want:
            print('FAIL 偏移 0x%04X 期望=%s 实测=%s' % (off, want.hex(), got.hex()))
            bad += 1
        else:
            print('PASS 偏移 0x%04X = %s' % (off, got.hex()))
    # 持久计数器：证明"上一轮落盘的 .sav 被这一轮读到"
    if len(sys.argv) > 2:
        wantCtr = int(sys.argv[2])
        gotCtr = struct.unpack_from('<I', data, CTR_OFF)[0] if len(data) > CTR_OFF + 3 else None
        if gotCtr != wantCtr:
            print('FAIL 计数器 期望=%d 实测=%s' % (wantCtr, gotCtr))
            bad += 1
        else:
            print('PASS 计数器 = %d（⇒ 上一轮的 .sav 确实被载入并累加）' % gotCtr)
    # 其余区域必须全 0：抓"把无关内存落盘"和"写入越界"两类错
    sig = set()
    for off, want in EXPECT.items():
        sig.update(range(off, off + len(want)))
    sig.update(range(CTR_OFF, CTR_OFF + 4))
    stray = [i for i in range(min(len(data), 0x2000)) if i not in sig and data[i]]
    if stray:
        print('FAIL 签名之外仍有非零字节 %d 个，前 8 个偏移 %s' % (len(stray), [hex(i) for i in stray[:8]]))
        bad += 1
    else:
        print('PASS 签名之外（前 8KB）全零')
    print('结论: %s' % ('全部 PASS' if bad == 0 else '%d 项 FAIL' % bad))
    return 0 if bad == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
