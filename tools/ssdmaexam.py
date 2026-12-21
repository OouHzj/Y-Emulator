#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""ssdmaexam.py —— ★ R576：SS SCU DMA 考卷生成器。

ROM = BIOS 镜像。复位 PC=[0x00000000]、SP=[0x00000004]。
harness 预填 WorkRAM-H 0x06030000 起 8 字节图案（11 22 … 88）；SH-2 程序经
MOV.L 池装载五个常量、以 MOV.L Rm,@Rn 写 SCU 0x25FE0000/04/08/0C/10 完成一次
WriteAdd=0（+4/字节）搬运；再写第二次（WriteAdd=3 且 writeUpdate=0 ⇒ 固定目的填充）。
池放自环后不可达区（R573 教训）。
"""
import struct, sys

BIOS = bytearray(0x10000)
def put32(off, v): BIOS[off:off+4] = struct.pack('>I', v)
def put16(off, v): BIOS[off:off+2] = struct.pack('>H', v)

cur = 0x200
def emit(*ops):
    global cur
    for o in ops:
        put16(cur, o); cur += 2
def here(): return cur
def align4():
    global cur
    while cur % 4: emit(0x0009)

put32(0x00000000, 0x00000200)
put32(0x00000004, 0x060FFF00)

loads = []    # (指令地址, 目标寄存器, 值)
def load(reg, val):
    emit(0xD000 | (reg << 8))
    loads.append((here() - 2, reg, val))

# ---- 第一次 DMA：src=0x06030000 dst=0x05E00100 count=8 mode=0x0100（读增/写档0）----
load(1, 0x06030000)          # R1 = src
load(2, 0x05E00100)          # R2 = dst
load(3, 0x00000008)          # R3 = count
load(4, 0x25FE0000)          # R4 = SCU 基
load(5, 0x00000100)          # R5 = mode（bit8=1 读增、写档 0）
load(6, 0x00000001)          # R6 = 1（启动）
emit(0x2002 | (4 << 8) | (1 << 4))   # MOV.L R1,@R4（0x2002 组！★ 首版误写 0x1401=disp 组）→ [0x00] src
emit(0x1400 | (4 << 8) | (2 << 4) | 1)   # MOV.L R2,@(4,R4)  → [0x04] dst
emit(0x1400 | (4 << 8) | (3 << 4) | 2)   # MOV.L R3,@(8,R4)  → [0x08] count
emit(0x1400 | (4 << 8) | (5 << 4) | 3)   # MOV.L R5,@(12,R4) → [0x0C] mode
emit(0x1400 | (4 << 8) | (6 << 4) | 4)   # MOV.L R6,@(16,R4) → [0x10] 启动！
# ---- 第二次 DMA：writeUpdate=0（D0MD=0）⇒ 固定目的；rAdd=1、count=5 ⇒ 终值=第 5 字节 0x55 ----
load(1, 0x06030000)
load(2, 0x05E00200)
load(3, 0x00000005)
load(5, 0x00000103)          # bit8 读增 + 写档 3（档位被 D0MD=0 关闭 ⇒ 固定目的）
load(6, 0x00000001)
load(7, 0x00000000)          # D0MD = 0（写址不更新）
emit(0x2002 | (4 << 8) | (1 << 4))    # src（同上修正）
emit(0x1400 | (4 << 8) | (2 << 4) | 1)        # dst
emit(0x1400 | (4 << 8) | (3 << 4) | 2)        # count
emit(0x1400 | (4 << 8) | (5 << 4) | 3)        # mode（写档 3）
emit(0x1400 | (4 << 8) | (7 << 4) | 5)        # @(20,R4) = D0MD = 0（写址固定）
emit(0x1400 | (4 << 8) | (6 << 4) | 4)        # 启动
# 结束：真自环（R573 教训 d=-2）
emit(0xAFFE, 0x0009)

# ---- 池（自环后不可达区）----
align4()
pool_base = here()
for _, reg, val in loads:
    put32(here(), val); cur += 4
for idx, (at, reg, val) in enumerate(loads):
    pool_addr = pool_base + idx * 4
    d = (pool_addr - ((at + 4) & ~3)) // 4
    put16(at, 0xD000 | (reg << 8) | d)

def main():
    if '--rom' in sys.argv:
        sys.stdout.buffer.write(bytes(BIOS[:0x8000])); return 0
    print('SS DMA 考卷：代码止于 %04X，池 %d 项' % (cur, len(loads)))
    return 0

if __name__ == '__main__':
    sys.exit(main())
