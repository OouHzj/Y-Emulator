#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mdz80.py —— 第 95 轮：MD Z80 指令考卷（迷你汇编器 + 独立语义模型，两遍装配带标签）。

协议：
  --rom    → gba/hmds-z80.bin（Z80 机器码；加载到 Z80 RAM $0000、释放复位后执行）
  --expect → gba/hmds-z80.expect（TZ 行 = tag + 期望值）
  结果邮箱：Z80 RAM $1E00 起，每项 8 字节 **LE**（tag4 + val4）；val 由 Z80 **运行时寄存器内容**写入
  （存寄存器段用 LD (HL),A / EX+LD (HL),E/D —— 不是立即数 ⇒ 非自证）。
★ 模型 = 本脚本按 Z80 手册语义独立再实现（仅覆盖考卷指令），与 C++ 解释器互为判伪。
★ 约定：store_HL 会破坏 DE（文档化）；SP 初值 0xF000。
"""
import struct, sys

EXPECT = {}
CODE = bytearray()
FIX = []            # (offset, label, kind) kind: 'jp16'/'call16'/'jr8'
LBL = {}
REG8 = {'b': 0, 'c': 1, 'd': 2, 'e': 3, 'h': 4, 'l': 5, 'a': 7}
M = {}              # 模型状态


def mreset():
    M.update(a=0, f=0, b=0, c=0, d=0, e=0, h=0, l=0, sp=0x2000, ix=0, mem={})


def emit(*bs):
    CODE.extend(bytes(bs))


def emit_u16fix(label, opcode):
    FIX.append((len(CODE) + 1, label, 'abs16'))
    emit(opcode, 0, 0)


def emit_jrfix(label):
    FIX.append((len(CODE) + 1, label, 'rel8'))
    emit(0x18, 0)


def label(name):
    LBL[name] = len(CODE)


# ---------- 汇编助手 ----------
def ld_a_n(n): emit(0x3E, n & 0xFF); M['a'] = n & 0xFF
def ld_r_n(r, n): emit(0x06 + REG8[r] * 8, n & 0xFF); M[r] = n & 0xFF
def ld_rr_nn(rr, n):
    emit({'bc': 0x01, 'de': 0x11, 'hl': 0x21, 'sp': 0x31}[rr], n & 0xFF, (n >> 8) & 0xFF)
    if rr == 'hl': M['h'], M['l'] = (n >> 8) & 0xFF, n & 0xFF
    if rr == 'de': M['d'], M['e'] = (n >> 8) & 0xFF, n & 0xFF
    if rr == 'bc': M['b'], M['c'] = (n >> 8) & 0xFF, n & 0xFF
def add_a_n(n):
    t = M['a'] + n; M['f'] = zf(t & 0xFF) | (1 if t > 0xFF else 0) | (0x10 if ((M['a'] ^ n ^ t) & 0x10) else 0)
    M['a'] = t & 0xFF; emit(0xC6, n & 0xFF)
def sub_n(n):
    t = M['a'] - n; M['f'] = zf(t & 0xFF) | 2 | (1 if t < 0 else 0)
    M['a'] = t & 0xFF; emit(0xD6, n & 0xFF)
def and_n(n): M['a'] &= n; M['f'] = zf(M['a']) | 0x10; emit(0xE6, n & 0xFF)
def or_n(n): M['a'] |= n; M['f'] = zf(M['a']); emit(0xF6, n & 0xFF)
def xor_n(n): M['a'] ^= n; M['f'] = zf(M['a']); emit(0xEE, n & 0xFF)
def cp_n(n):
    t = M['a'] - n; M['f'] = zf(t & 0xFF) | 2 | (1 if t < 0 else 0); emit(0xFE, n & 0xFF)
def zf(v): return 0x40 if v == 0 else 0
def hl(): return (M['h'] << 8) | M['l']
def ld_hl_mem(n):   # ld (hl),n
    emit(0x36, n & 0xFF); M['mem'][hl()] = n & 0xFF
def ld_a_mem():     # ld a,(hl)
    emit(0x7E); M['a'] = M['mem'].get(hl(), 0)
def inc_hl(): emit(0x23); M['l'] = (M['l'] + 1) & 0xFF; M['h'] = (M['h'] + (1 if M['l'] == 0 else 0)) & 0xFF
def add_hl_bc():
    t = hl() + ((M['b'] << 8) | M['c']); M['h'], M['l'] = (t >> 8) & 0xFF, t & 0xFF; emit(0x09)
def inc_de(): emit(0x13); M['e'] = (M['e'] + 1) & 0xFF; M['d'] = (M['d'] + (1 if M['e'] == 0 else 0)) & 0xFF
def rlca():
    v = M['a']; M['a'] = ((v << 1) | (v >> 7)) & 0xFF; emit(0x07)
def rrca():
    v = M['a']; M['a'] = ((v >> 1) | (v << 7)) & 0xFF; emit(0x0F)
def sla_a(): emit(0xCB, 0x27); M['a'] = (M['a'] << 1) & 0xFF
def bit4_a(): emit(0xCB, 0x67); return (M['a'] >> 4) & 1
def push_hl(): emit(0xE5); M['sp'] -= 2
def pop_de(): emit(0xD1); M['d'], M['e'] = M['h'], M['l']
def djnz_back(n):   # 生成「回跳 n 字节」的 DJNZ：模型循环次数由调用方给定
    pass


# ---------- 邮箱存值段 ----------
MB = 0x1E00
_slot = [0]

def store_tag(tag):
    tv = struct.unpack('<I', tag.encode()[:4].ljust(4, b'_'))[0]
    ld_rr_nn('hl', MB + _slot[0] * 8)
    for b in struct.pack('<I', tv):
        ld_hl_mem(b); inc_hl()

def store_A(tag):
    store_tag(tag)
    emit(0x77)                      # ld (hl),a
    M['mem'][hl()] = M['a']; inc_hl()
    for _ in range(3):
        ld_hl_mem(0); inc_hl()
    _slot[0] += 1

def store_HL(tag):
    # ★ 值在 HL：先 EX DE,HL 保住值（约定：本助手破坏 DE），再写 tag（会覆写 HL）
    emit(0xEB)
    ov = (M['d'], M['e']); M['d'], M['e'] = M['h'], M['l']; M['h'], M['l'] = ov
    store_tag(tag)                      # HL → 槽+4
    emit(0x73); M['mem'][hl()] = M['e']; inc_hl()
    emit(0x72); M['mem'][hl()] = M['d']; inc_hl()
    ld_hl_mem(0); inc_hl(); ld_hl_mem(0); inc_hl()
    _slot[0] += 1


# 期望值由模型在生成时同步记录到 RESULTS
RESULTS = []

def rec(tag, val):
    RESULTS.append((tag, val))


def build2():
    mreset()
    _slot[0] = 0
    # T1: ADD A,n
    ld_a_n(0x37); add_a_n(0x49); store_A('T1__'); rec('T1__', M['a'])
    # T2: SUB→0 且 Z=1（条件跳转把标志转数据：Z 置位 ⇒ 0xC4，否则落到 0xEE）
    ld_a_n(0x5A); sub_n(0x5A)
    zset = (M['f'] & 0x40) != 0
    ld_a_n(0xC4)
    FIX.append((len(CODE) + 1, 'T2ok', 'abs16')); emit(0xCA, 0, 0)
    emit(0x3E, 0xEE)                      # 落穿路径（Z=0 才执行）
    if not zset: M['a'] = 0xEE
    label('T2ok'); v = M['a']
    store_A('T2__'); rec('T2__', v)
    # T3: AND/OR/XOR 链
    ld_a_n(0xF0); and_n(0x3C); or_n(0x05); xor_n(0x0F); store_A('T3__'); rec('T3__', M['a'])
    # T4: ADD HL,BC
    ld_rr_nn('bc', 0x1234); ld_rr_nn('hl', 0x00FF); add_hl_bc(); v4 = hl()
    store_HL('T4__'); rec('T4__', v4)
    # T5: INC DE 溢出回 0
    ld_rr_nn('de', 0xFFFF); inc_de()
    store_tag('T5__'); emit(0x73); M['mem'][hl()] = M['e']; inc_hl()
    emit(0x72); M['mem'][hl()] = M['d']; inc_hl()
    ld_hl_mem(0); inc_hl(); ld_hl_mem(0); inc_hl(); _slot[0] += 1
    rec('T5__', (M['d'] << 8) | M['e'])
    # T6: RLCA/RRCA 往返
    ld_a_n(0x81); rlca(); rrca(); store_A('T6__'); rec('T6__', M['a'])
    # T7: CB SLA A + BIT 4,A（BIT 置位 ⇒ Z=0 ⇒ jp nz 取 0xC4）
    ld_a_n(0x0F); sla_a(); b4 = bit4_a()
    ld_a_n(0xC4)
    FIX.append((len(CODE) + 1, 'T7ok', 'abs16')); emit(0xC2, 0, 0)
    emit(0x3E, 0xEE)
    if not b4: M['a'] = 0xEE
    label('T7ok'); store_A('T7__'); rec('T7__', M['a'])
    # T8: PUSH HL / POP DE
    ld_rr_nn('hl', 0x1234); push_hl(); pop_de(); store_tag('T8__')
    emit(0x73); M['mem'][hl()] = M['e']; inc_hl()
    emit(0x72); M['mem'][hl()] = M['d']; inc_hl()
    ld_hl_mem(0); inc_hl(); ld_hl_mem(0); inc_hl(); _slot[0] += 1
    rec('T8__', (M['d'] << 8) | M['e'])
    # T9: 内存写读
    ld_rr_nn('hl', 0x1D00); ld_hl_mem(0xA5); ld_a_mem(); store_A('T9__'); rec('T9__', M['a'])
    # T10: LDIR 4 字节（先填源）
    ld_rr_nn('hl', 0x1D10)
    for i, n in enumerate((0x11, 0x12, 0x13, 0x14)):
        ld_hl_mem(n); inc_hl()
    ld_rr_nn('hl', 0x1D10); ld_rr_nn('de', 0x1D20); ld_rr_nn('bc', 4)
    emit(0xED, 0xB0)
    for i in range(4): M['mem'][0x1D20 + i] = M['mem'][0x1D10 + i]
    M['b'], M['c'] = 0, 0
    ld_rr_nn('hl', 0x1D23); ld_a_mem(); store_A('T10_'); rec('T10_', M['a'])
    # T11: IX 变址写读
    emit(0xDD, 0x21, 0x40, 0x1D); M['ix'] = 0x1D40
    emit(0xDD, 0x36, 0x03, 0x77); M['mem'][0x1D43] = 0x77
    emit(0xDD, 0x7E, 0x03); M['a'] = M['mem'][0x1D43]
    store_A('T11_'); rec('T11_', M['a'])
    # T12: DJNZ 循环（b=4，每次 +3；生成期 add_a_n 已建模 1 次，补 3 次）
    ld_r_n('b', 4); ld_a_n(0x00)
    label('L12'); add_a_n(0x03)
    FIX.append((len(CODE) + 1, 'L12', 'rel8')); emit(0x10, 0)
    for _ in range(3): M['a'] = (M['a'] + 3) & 0xFF
    M['b'] = 0
    store_A('T12_'); rec('T12_', M['a'])
    # T13: CALL/RET
    ld_a_n(0x11)
    emit_u16fix('SUB1', 0xCD)
    emit_jrfix('DONE')
    label('SUB1'); add_a_n(0x22); emit(0xC9)
    label('DONE'); store_A('T13_'); rec('T13_', M['a'])
    # T14: CP 借位（C=1 ⇒ jp c 取 0xC4，否则 0xEE）
    ld_a_n(0x20); cp_n(0x30)
    cset = (M['f'] & 1) != 0
    ld_a_n(0xC4)
    FIX.append((len(CODE) + 1, 'T14ok', 'abs16')); emit(0xDA, 0, 0)
    emit(0x3E, 0xEE)
    if not cset: M['a'] = 0xEE
    label('T14ok'); store_A('T14_'); rec('T14_', M['a'])
    # （手柄用例在 68K 考卷 mdexam.py 的 T7/T8：Z80 地址总线 16 位，垫口不在 Z80 空间）
    return RESULTS


def patch():
    for off, lab, kind in FIX:
        tgt = LBL[lab]
        if kind == 'abs16':
            CODE[off] = tgt & 0xFF; CODE[off + 1] = (tgt >> 8) & 0xFF
        else:
            rel = tgt - (off + 1)
            assert -128 <= rel <= 127, (lab, rel)
            CODE[off] = rel & 0xFF


def main():
    res = build2()
    patch()
    # 标记 + 死循环
    ld_rr_nn('hl', 0x1DFC)
    for b in struct.pack('<I', 0x485A3830):
        ld_hl_mem(b); inc_hl()
    emit(0x18, 0xFE)
    for tag, v in res:
        EXPECT[tag] = v & 0xFFFFFFFF
    if '--rom' in sys.argv:
        sys.stdout.buffer.write(bytes(CODE)); return 0
    if '--expect' in sys.argv:
        print('# MD Z80 考卷期望（mdz80.py 独立模型）')
        for k in sorted(EXPECT): print('%s 0x%08X' % (k, EXPECT[k]))
        return 0
    print('用例 %d，代码 %d 字节' % (len(res), len(CODE)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
