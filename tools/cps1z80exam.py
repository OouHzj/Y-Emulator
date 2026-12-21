#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""cps1z80exam.py —— ★ R579/R583：CPS1 Z80 音频考卷。

R579 基础（读锁存/存 RAM/YM2151 数据口写 0x77/HALT——3 项）；
R583 追加：Z80 真实配置 YM2151 开键（连接 7/TTL/KC/AR/KeyOn），验证 OPM 输出环非零（+2 项）。
写寄存器序列 = 选号(0xF000) + 数据(0xF001) 交替；后 HALT 等待。
"""
import sys

ROM = bytearray(0x100)
prog = [
    0x3A, 0x08, 0xF0,       # LD A,(0xF008) 读锁存
    0x32, 0x00, 0xD0,       # LD (0xD000),A
    0x3E, 0x77,             # LD A,0x77
    0x32, 0x01, 0xF0,       # LD (0xF001),A（YM2151 数据口直写——R579 用例）
]
# R583：YM2151 寄存器序列（ch0 定音 + KeyOn；连接 7 = 单载波）
ymseq = [
    (0x20, 0xC7),   # RL/FB/连接：连接 7
    (0x40, 0x01),   # DT/MUL M1：mul=1
    (0x60, 0x00),   # TL M1：总电平 0（最响）
    (0xA4, 0x21),   # KC 高位（ch0）
    (0xA0, 0x53),   # KC 低位（ch0）
    (0x80, 0x0F),   # M1 KS/AR：AR=15（快起音）——KS/AR 寄存器组 = 0x80-0x9F（M1=0x80）；
                    #   首版 0x30/0x50 均错组（0x30→KC 组、0x50 无 case）
    (0x08, 0x78),   # ★ R583 订正：KeyOn 寄存器号 = **0x08**（首版误写 0x28 = KC 通道寄存器，
                    #   mode write switch 里根本没有 0x28 case ⇒ 静默丢弃）——0x78=全算子+ch0
]
for reg, val in ymseq:
    prog += [0x3E, reg]                 # LD A,reg
    prog += [0xE6, 0xF0]                # OUT (0xF0),A ——错了：Z80 口与内存口不同！
# CPS1 的 YM2151 是**内存映射**（0xF000/0xF001），不是 IO 口——用 LD (nn),A：
ROM[:len(prog)] = bytes(prog)

# 重新完整装配（内存映射写法）
ROM = bytearray(0x100)
prog = [
    0x3A, 0x08, 0xF0,       # LD A,(0xF008) 读锁存
    0x32, 0x00, 0xD0,       # LD (0xD000),A
    0x3E, 0x77,             # LD A,0x77
    0x32, 0x01, 0xF0,       # LD (0xF001),A
]
for reg, val in ymseq:
    prog += [0x3E, reg,               # LD A,reg
             0x32, 0x00, 0xF0,        # LD (0xF000),A 选号
             0x3E, val,               # LD A,val
             0x32, 0x01, 0xF0]        # LD (0xF001),A 数据
prog += [0x76]                        # HALT
ROM[:len(prog)] = bytes(prog)

def main():
    if '--rom' in sys.argv:
        sys.stdout.buffer.write(bytes(ROM)); return 0
    print('CPS1 Z80 考卷：程序 %d 字节（YM 寄存器序列 %d 条）' % (len(prog), len(ymseq)))
    return 0

if __name__ == '__main__':
    sys.exit(main())
