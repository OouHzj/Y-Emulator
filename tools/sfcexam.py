#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""sfcexam.py —— ★ 第 106 轮：SFC（65816）考卷生成器 + 独立模型。

产物：64KB LoROM 卡带（代码 @ 00:8000，向量 @ 00:FFE0-FFFF）。
邮箱 = $7E1000 起，每项 8 字节：tag(4 ASCII) + u32 LE 值。
程序结束时进入 `BRA *`；NMI 处理器把 $72 加一（harness 另行检查）。

用法：
  python tools/sfcexam.py --rom    > gba/hmds-sfc.bin
  python tools/sfcexam.py --expect > gba/hmds-sfc.expect
"""
import sys

ROM = bytearray(0x10000)
CODE = bytearray()
EXPECT = []
MB = 0x7E1000
_slot = [0]


def emit(*bs):
    CODE.extend(bytes(b & 0xFF for b in bs))


def here():
    return len(CODE)          # 代码内偏移（映射地址 = 0x8000 + off）


# ---------------- 汇编小工具（8 位模式为主） ----------------
def lda_i(v): emit(0xA9, v)
def ldx_i(v): emit(0xA2, v)
def ldy_i(v): emit(0xA0, v)
def lda_dp(a): emit(0xA5, a)
def sta_dp(a): emit(0x85, a)
def sta_dp_x(a): emit(0x95, a)
def lda_dp_x(a): emit(0xB5, a)
def lda_abs(a): emit(0xAD, a & 0xFF, a >> 8)
def sta_abs(a): emit(0x8D, a & 0xFF, a >> 8)
def lda_abs_x(a): emit(0xBD, a & 0xFF, a >> 8)
def sta_abs_x(a): emit(0x9D, a & 0xFF, a >> 8)
def lda_long(a): emit(0xAF, a & 0xFF, (a >> 8) & 0xFF, (a >> 16) & 0xFF)
def sta_long(a): emit(0x8F, a & 0xFF, (a >> 8) & 0xFF, (a >> 16) & 0xFF)
def lda_ind_y(a): emit(0xB1, a)
def sta_ind_y(a): emit(0x91, a)
def lda_dpl_y(a): emit(0xB7, a)
def sta_dpl_y(a): emit(0x97, a)
def lda_sr(a): emit(0xA3, a)
def lda_sr_ind_y(a): emit(0xB3, a)
def clc(): emit(0x18)
def sec(): emit(0x38)
def adc_i(v): emit(0x69, v)
def sbc_i(v): emit(0xE9, v)
def cmp_i(v): emit(0xC9, v)
def beq(rel): emit(0xF0, rel)
def bne(rel): emit(0xD0, rel)
def bra(rel): emit(0x80, rel)
def pha(): emit(0x48)
def pla(): emit(0x68)
def phb(): emit(0x8B)
def plb(): emit(0xAB)
def pea(lo, hi): emit(0xF4, lo, hi)
def jsr(op_off): emit(0x20, op_off & 0xFF, (op_off >> 8) & 0xFF)
def jsl(addr24): emit(0x22, addr24 & 0xFF, (addr24 >> 8) & 0xFF, (addr24 >> 16) & 0xFF)
def rts(): emit(0x60)
def rtl(): emit(0x6B)
def rti(): emit(0x40)
def rep(v): emit(0xC2, v)
def sep(v): emit(0xE2, v)
def brk(): emit(0x00, 0x00)
def inc_dp(a): emit(0xE6, a)


# ---------------- 邮箱写入 ----------------
def _put_tag(tag):
    base = MB + _slot[0] * 8
    for i, ch in enumerate(tag.ljust(4, '_')[:4]):
        lda_i(ord(ch))
        sta_long(base + i)


def slot_dp8(tag, dp, expect):
    """读 DP 地址（8 位）→ 邮箱；同时登记独立模型期望值。"""
    sep(0x20)
    _put_tag(tag)
    base = MB + _slot[0] * 8
    lda_dp(dp)
    sta_long(base + 4)
    lda_i(0)
    sta_long(base + 5)
    sta_long(base + 6)
    sta_long(base + 7)
    EXPECT.append((tag, expect & 0xFFFFFFFF))
    _slot[0] += 1


def slot_dp16(tag, dp, expect):
    sep(0x20)
    _put_tag(tag)
    base = MB + _slot[0] * 8
    rep(0x20)
    lda_dp(dp)
    sta_long(base + 4)
    sep(0x20)
    lda_i(0)
    sta_long(base + 6)
    sta_long(base + 7)
    EXPECT.append((tag, expect & 0xFFFFFFFF))
    _slot[0] += 1


def slot_abs8_dbr(tag, addr, expect):
    """读绝对地址（当前 DBR）→ 邮箱。"""
    sep(0x20)
    _put_tag(tag)
    base = MB + _slot[0] * 8
    lda_abs(addr)
    sta_long(base + 4)
    lda_i(0)
    sta_long(base + 5)
    sta_long(base + 6)
    sta_long(base + 7)
    EXPECT.append((tag, expect & 0xFFFFFFFF))
    _slot[0] += 1


# ================= T1：8 位 ALU / 存储 / 分支 =================
emit(0x78)            # SEI
emit(0xD8)            # CLD
clc()
emit(0xFB)            # XCE：离开 6502 仿真模式，进入 65816 原生模式
sep(0x30)             # 8 位 A/X/Y

lda_i(0x5A); sta_dp(0x10)
lda_i(0xF0); clc(); adc_i(0x20); sta_dp(0x11)     # 0x10，C=1
lda_i(0x10); sec(); sbc_i(0x08); sta_dp(0x12)     # 0x08
lda_i(0x7F); clc(); adc_i(0x01); sta_dp(0x13)     # 0x80，V=1
lda_i(0x42); cmp_i(0x42); beq(2); lda_i(0xEE); sta_dp(0x14)
slot_dp8('T1A_', 0x10, 0x5A)
slot_dp8('T1B_', 0x11, 0x10)
slot_dp8('T1C_', 0x12, 0x08)
slot_dp8('T1D_', 0x13, 0x80)
slot_dp8('T1E_', 0x14, 0x42)

# ================= T2：16 位模式（REP #$30） =================
rep(0x30)
emit(0xA9, 0x34, 0x12); emit(0x85, 0x20)          # LDA #$1234; STA $20
emit(0xA9, 0xFF, 0x00); clc(); emit(0x69, 0x01, 0x00); emit(0x85, 0x22)  # $0100
emit(0xA9, 0x00, 0x00); sec(); emit(0xE9, 0x01, 0x00); emit(0x85, 0x24)  # $FFFF
sep(0x30)
slot_dp16('T2A_', 0x20, 0x1234)
slot_dp16('T2B_', 0x22, 0x0100)
slot_dp16('T2C_', 0x24, 0xFFFF)

# ================= T3：寻址模式 =================
# (dp),Y：指针 $30=$0400
lda_i(0x00); sta_dp(0x30)
lda_i(0x04); sta_dp(0x31)
ldy_i(0x02)
lda_i(0x77); sta_ind_y(0x30)
ldy_i(0x02); lda_ind_y(0x30); sta_dp(0x18)
slot_dp8('T3A_', 0x18, 0x77)

# dp,X：$40+X
ldx_i(0x05); lda_i(0x99); sta_dp_x(0x40)
lda_dp(0x45); sta_dp(0x19)
slot_dp8('T3B_', 0x19, 0x99)

# abs,X（DBR=$7E）
lda_i(0x7E); pha(); plb()                         # DBR=$7E（LDA #$7E; PHA; PLB）
ldx_i(0x01); lda_i(0xA5); sta_abs_x(0x0500)
lda_abs_x(0x0500); sta_dp(0x1A)
slot_dp8('T3C_', 0x1A, 0xA5)

# long：$7E0600
lda_i(0x5A); sta_long(0x7E0600)
lda_long(0x7E0600); sta_dp(0x1B)
slot_dp8('T3D_', 0x1B, 0x5A)

# [dp],Y：24 位指针 @ $32=$7E0610
lda_i(0x10); sta_dp(0x32)
lda_i(0x06); sta_dp(0x33)
lda_i(0x7E); sta_dp(0x34)
ldy_i(0x01); lda_i(0xC3); sta_dpl_y(0x32)
ldy_i(0x01); lda_dpl_y(0x32); sta_dp(0x1C)
slot_dp8('T3E_', 0x1C, 0xC3)

# ================= T4：JSR/RTS + JSL/RTL =================
jsr(0x8500)
lda_dp(0x50); sta_dp(0x1D)
slot_dp8('T4A_', 0x1D, 0x11)
jsl(0x808500 | 0x10)                              # 目标 $80:8510
lda_dp(0x51); sta_dp(0x1E)
slot_dp8('T4B_', 0x1E, 0x22)

# ================= T5：MVN 块搬移 =================
lda_i(0x11); sta_abs(0x0480)
lda_i(0x22); sta_abs(0x0481)
lda_i(0x33); sta_abs(0x0482)
lda_i(0x44); sta_abs(0x0483)
rep(0x30)
emit(0xA2, 0x80, 0x04)                            # LDX #$0480
emit(0xA0, 0x00, 0x07)                            # LDY #$0700
emit(0xA9, 0x03, 0x00)                            # LDA #$0003
emit(0x54, 0x7E, 0x7E)                            # MVN $7E,$7E
sep(0x30)
lda_abs(0x0700); sta_dp(0x1F)
lda_abs(0x0701); sta_dp(0x21)
slot_dp8('T5A_', 0x1F, 0x11)
slot_dp8('T5B_', 0x21, 0x22)

# ================= T6：栈相对 / 长间接 =================
pea(0x34, 0x12)
lda_sr(0x01); sta_dp(0x22)
pla(); pla()
slot_dp8('T6A_', 0x22, 0x34)

# (dp,S),Y：栈上指针 $0680（bank 0）
lda_i(0xC5); sta_long(0x000680)
pea(0x80, 0x06)
ldy_i(0x00); lda_sr_ind_y(0x01); sta_dp(0x23)
pla(); pla()
slot_dp8('T6B_', 0x23, 0xC5)

# [dp]（无 Y）：$7E0610
lda_i(0xC6); sta_long(0x7E0610)
lda_dpl_y(0x32)                                   # Y=0
sta_dp(0x24)
slot_dp8('T6C_', 0x24, 0xC6)

# ================= T7：BRK / RTI =================
lda_i(0x00); sta_dp(0x70)
brk()
lda_i(0x5A); sta_dp(0x71)
slot_dp8('T7A_', 0x70, 0x01)
slot_dp8('T7B_', 0x71, 0x5A)

# 主程序结束：死循环（NMI 仍可打断）
emit(0x80, 0xFE)

# ================= 固定地址子程序 / 异常处理器 =================
def pad_to(off):
    while len(CODE) < off:
        emit(0xEA)

pad_to(0x500)
lda_i(0x11); sta_dp(0x50); rts()                  # SUB1 @ 00:8500
pad_to(0x510)
lda_i(0x22); sta_dp(0x51); rtl()                  # SUB2 @ 80:8510
pad_to(0x700)
inc_dp(0x70); rti()                               # BRK   @ 00:8700
pad_to(0x710)
inc_dp(0x72); rti()                               # NMI   @ 00:8710

# ================= 卡带头 / 向量 =================
ROM[0:len(CODE)] = CODE
title = b'HMDS SFC EXAM'
ROM[0x7FC0:0x7FC0 + len(title)] = title
ROM[0x7FD5] = 0x20        # LoROM
ROM[0x7FD6] = 0x00
ROM[0x7FD7] = 0x06        # 64KB
ROM[0x7FD8] = 0x00        # 2KB SRAM（未用）
ROM[0x7FD9] = 0x01
ROM[0x7FDA] = 0x33
ROM[0x7FDB] = 0x00
ROM[0x7FDC:0x7FDE] = b'\xFF\xFF'   # checksum complement（与 checksum XOR = FFFF）
ROM[0x7FDE:0x7FE0] = b'\x00\x00'

vec = [
    (0x7FE4, 0x8700), (0x7FE6, 0x8700), (0x7FE8, 0x8700),
    (0x7FEA, 0x8710), (0x7FEE, 0x8700),
    (0x7FF4, 0x8700), (0x7FF8, 0x8700), (0x7FFA, 0x8710),
    (0x7FFC, 0x8000), (0x7FFE, 0x8700),
]
for a, t in vec:
    ROM[a] = t & 0xFF
    ROM[a + 1] = (t >> 8) & 0xFF


if __name__ == '__main__':
    if '--rom' in sys.argv:
        sys.stdout.buffer.write(ROM)
    elif '--expect' in sys.argv:
        for tag, val in EXPECT:
            print('%s 0x%08X' % (tag, val))
    elif '--out' in sys.argv:
        i = sys.argv.index('--out')
        with open(sys.argv[i + 1], 'wb') as f:
            f.write(ROM)
        print('wrote %s (%d bytes, %d checks)' % (sys.argv[i + 1], len(ROM), len(EXPECT)))
    elif '--expect-out' in sys.argv:
        i = sys.argv.index('--expect-out')
        with open(sys.argv[i + 1], 'w', encoding='utf-8', newline='\n') as f:
            for tag, val in EXPECT:
                f.write('%s 0x%08X\n' % (tag, val))
        print('wrote %s (%d checks)' % (sys.argv[i + 1], len(EXPECT)))
    else:
        print('usage: sfcexam.py --rom | --expect | --out <rom> | --expect-out <txt>')
