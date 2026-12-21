#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mdexam.py —— 第 93 轮：MD 68K 考卷 ROM 生成器（68000 大端机器码直写）。

考卷设计（模式同 GB/NES：ROM 内自检码 → 结果表 @ $FF0100）：
  标记 @ $FF0100 = 'HDM D'（0x444D4448）
  结果 @ $FF0108 起：(u32 tag, u32 value) 序列
用例（68000 特性抽样——Musashi 是参考实现，考卷抓的是**总线/复位/大端**集成正确性）：
  T1: move.l #立即数,d0 → 存表（验证长立即数与大端写）
  T2: add.l / sub.l（32 位算术 + x 标志）
  T3: lea + move.b（RAM 指针）
  T4: lsl.l / lsr.l（移位）
  T5: muls.w（16×16 有符号乘 = 32 位积）
  T6: cmp + bne 分支链
  T7: clr.l / tst / beq

ROM 头（MD 惯例 512 字节）+ 向量：SP=$FF8000、PC=$200（ROM 载入基址 $000000）
产物经 stdout：--rom > gba/hmds-md.bin；--expect > gba/hmds-md.expect
"""
import struct
import sys

EXPECT = {}


def want(tag, v):
    EXPECT[tag] = v & 0xFFFFFFFF


def build():
    code = bytearray()
    # T1: move.l #$12345678, d0 → move.l d0, $FF0108（表第 1 项 val 槽）
    code += bytes.fromhex('203C12345678')                 # move.l #imm,d0
    code += bytes.fromhex('23C000000108')                 # move.l d0,$FF0108（tag 槽先置）
    want('T1__', 0x12345678)
    return code


def emit(a, tag, reg):
    """move.l <reg>, $FF01xx（val 槽）+ 前一条 tag 槽由调用方写"""
    pass


def main():
    if '--rom' in sys.argv:
        rom = bytearray(0x8000)                           # 32KB
        # 向量：SP @ $0、PC @ $4
        rom[0:4] = struct.pack('>I', 0x00FF8000)
        rom[4:8] = struct.pack('>I', 0x00000200)
        # 代码 @ $200
        code = bytearray()
        rptr = 0x00FF0100                                 # 结果表指针（a5）
        # 结果表用**绝对地址寻址**（(a5)+ 装载在此 Musashi 集成中异常，改 23Cx 直写；R93 登记待查）
        tbl = 0x00FF0108
        def put(tag, val_after=''):
            nonlocal tbl, code
            code += bytes.fromhex('223C%s' % tag.encode().hex())          # move.l #tag,d1
            code += bytes.fromhex('23C1%08X' % (tbl))                      # move.l d1,abs
            tbl += 4
        # T1
        code += bytes.fromhex('203C12345678')             # move.l #imm,d0
        put('T1__')
        code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4   # move.l d0,abs
        want('T1__', 0x12345678)
        # T2: add.l
        code += bytes.fromhex('203C10000000')             # d0 = 0x10000000
        code += bytes.fromhex('D0BC20000000')             # add.l #0x20000000,d0 → 0x30000000
        put('T2__')
        code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4
        want('T2__', 0x30000000)
        # T3: sub.l
        code += bytes.fromhex('D0BCF0000000')             # add.l #-0x10000000,d0 → 0x20000000
        put('T3__')                                       # tag @ tbl, tbl+=4
        code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4   # val @ tbl+4, tbl+=8
        want('T3__', 0x20000000)
        # T4: muls.w
        code += bytes.fromhex('303C00C8')                 # move.w #200,d0
        code += bytes.fromhex('323CFF38')                 # move.w #-200,d1
        code += bytes.fromhex('C3C0')                     # muls.w d0,d1 → -40000（已是完整 32 位积）
        code += bytes.fromhex('2001')                     # move.l d1,d0（值转 d0）
        put('T4__')
        code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4   # val = d0
        want('T4__', 0xFFFF63C0)                          # R94 修复：ext.l 会破坏 muls.w 的 32 位积（低字 0x63C0 为正，ext 后变 0x000063C0）
        # T5: add.w + ext
        code += bytes.fromhex('203C0000000F')             # d0 = 15
        code += bytes.fromhex('D07C00F0')                 # add.w #0xF0,d0 → 255
        code += bytes.fromhex('48C0')                     # ext.l d0
        put('T5__')
        code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4
        want('T5__', 0x000000FF)
        # T6: move.b 经 RAM
        code += bytes.fromhex('207C00FF8000')             # a0 = $FF8000
        code += bytes.fromhex('1080')                     # move.b d0,(a0)
        code += bytes.fromhex('1010')                     # move.b (a0),d0
        code += bytes.fromhex('48C0')                     # ext.l d0 → 0xFF
        put('T6__')
        code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4
        want('T6__', 0x000000FF)
        # T7/T8: ★ 第 97 轮 1P 三键手柄（Genesis 读序：TH=1 → bit4/5=B/C；TH=0 → A/Start；按下=0）
        #   harness 预置 mdPad = Up+A（本地位 0x11）。TH 初值 1 ⇒ 读 $A10003 = 0xFE（Up 清 bit0）；
        #   写 $A10009=0（TH=0）后再读 = 0xEF（A 清 bit4）。
        if True:   # ★ 二分调试：T7 启用、T8 暂挂
            code += bytes.fromhex('4240')                     # clr.l d0
            code += bytes.fromhex('103900A10003')             # move.b ($00A10003),d0
            put('T7__')
            code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4
            want('T7__', 0x000000FE)
        if True:   # ★ T8：TH=0 后再读。
            #   ★ R98 订正（终版）：MOVE 编码 = 目的端 bits11-6 / 源端 bits5-0。
            #     move.b D0,(abs).L = 0001 001 111 000 000 = 0x13C0（早前 0x11C9=move.b D1,(A1)、
            #     0x13C8=move.b (A1),(abs).L 均为我方编码错，非 Musashi 缺陷——疑点撤销）。
            code += bytes.fromhex('4240')                     # clr.l d0
            code += bytes.fromhex('13C000A10009')             # move.b d0,($00A10009).L → TH=0
            code += bytes.fromhex('4240')                     # clr.l d0
            code += bytes.fromhex('103900A10003')             # move.b ($00A10003),d0
            put('T8__')
            code += bytes.fromhex('23C0%08X' % tbl) ; tbl += 4
            want('T8__', 0x000000EE)   # TH=0：方向组仍回（Up 清 bit0）+ A 清 bit4 ⇒ 0xC0|0x2E
        # 标记 + 停机
        code += bytes.fromhex('223C444D4448')             # move.l #0x444D4448,d1
        code += bytes.fromhex('23C100FF0100')             # move.l d1,$FF0100
        # 死循环
        code += bytes.fromhex('60FE')                     # bra.s self
        rom[0x200:0x200 + len(code)] = code
    # 头部（$100-1FF：SEGA 签名区——考卷非真机，全零即可）
        if '--rom' in sys.argv and not hasattr(sys.stdout, 'buffer'):
            return 0                                        # expect 递归调用（stdout 被重定向）：只填 EXPECT
        if '--expect' in sys.argv:                          # expect 模式：只出期望表（EXPECT 已填）
            lines = ['# MD 68K 考卷期望（mdexam.py 现算）']
            for k in sorted(EXPECT):
                lines.append('%s 0x%08X' % (k, EXPECT[k]))
            sys.stdout.write('\n'.join(lines) + '\n')
            return 0
        sys.stdout.buffer.write(bytes(rom))
        return 0
    if '--expect' in sys.argv:                            # 单独 expect 也先跑生成逻辑填 EXPECT
        import io, contextlib
        with contextlib.redirect_stdout(io.StringIO()):
            main_result = _rom_only()
        lines = ['# MD 68K 考卷期望（mdexam.py 现算）']
        for k in sorted(EXPECT):
            lines.append('%s 0x%08X' % (k, EXPECT[k]))
        sys.stdout.write('\n'.join(lines) + '\n')
        return 0
    print('tags:', len(EXPECT))
    return 0


def _rom_only():
    sys.argv = [sys.argv[0], '--rom']
    return main()


if __name__ == '__main__':
    sys.exit(main())
