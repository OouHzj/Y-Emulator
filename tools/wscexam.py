#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""wscexam.py —— ★ 第 104 轮：WSC（V30MZ）考卷生成器 + 独立模型。

ROM = 2 × 64KB bank。段2 初值 = 末 bank（bank1）⇒ 代码在 bank1 偏移 0（CS=0x2000, IP=0）。
邮箱 = RAM $0600 起（DS=0）。keyButtons 预置 0x04（A 按下）。
★ 顺序装配（无空洞——R104b 教训：单字节 0x00 空洞被解码成 ADD [bx+si],al 吞掉后续指令）。
8086 编码手写核对（B0+r/B8+r=MOV reg,imm；88,89,8A,8B；C6,C7；04..3D ALU；80,81,83；
31=xor r/m,r；70-7F Jcc；E8 CALL；C3 RET；E4-E7,EC-EF IN,OUT；9C PUSHF；58 POP；
8C,8E Sreg（0=ES 1=CS 2=SS 3=DS）；F4 HLT；CF IRET；FB STI）。
"""
import struct, sys

CODE = bytearray(0x10000)      # bank1（代码段内容）
EXPECT = []                    # (addr, val16, 说明)

cur = [0]
def emit(*bs):
    off = cur[0]
    for i, b in enumerate(bs): CODE[off + i] = b & 0xFF
    cur[0] += len(bs)

def here():
    return cur[0]

# ---------- T1: MOV imm → reg → 内存 ----------
# mov al,0x5A; mov bx,0x1234; mov [0x600],al; mov [0x601],bx
emit(0xB0, 0x5A)
emit(0xBB, 0x34, 0x12)
emit(0x88, 0x06, 0x00, 0x06)
emit(0x89, 0x1E, 0x01, 0x06)
EXPECT += [(0x600, 0x005A, 'T1 mov al,imm → [0x600]'),
           (0x601, 0x1234, 'T1 mov bx,imm → [0x601]')]

# ---------- T2: ADD 半字节进位 + PUSHF/POP ----------
emit(0xB0, 0xF0)                       # mov al,0xF0
emit(0x04, 0x20)                       # add al,0x20 ⇒ al=0x10, CF=1
emit(0x88, 0x06, 0x04, 0x06)           # mov [0x604],al
emit(0x9C)                             # pushf
emit(0x58)                             # pop ax
emit(0x89, 0x06, 0x06, 0x06)           # mov [0x606],ax
# 模型：0xF0+0x20=0x110 ⇒ al=0x10 CF=1；PF(0x10=1 位,奇)=0；ZF/SF/AF/OF=0；bit1 恒 1 ⇒ 0x0003
EXPECT += [(0x604, 0x0010, 'T2 add al=0x10'),
           (0x606, 0x0003, 'T2 pushf→ax = CF|bit1 = 0x0003')]

# ---------- T3: JZ 跳过 ----------
emit(0x31, 0xC0)                       # xor ax,ax（ZF=1）
emit(0xB3, 0xEE)                       # mov bl,0xEE
emit(0x74, 0x02)                       # jz +2
emit(0xB3, 0xAA)                       # （被跳过）
emit(0x88, 0x1E, 0x08, 0x06)           # mov [0x608],bl ⇒ 0xEE
EXPECT += [(0x608, 0x00EE, 'T3 jz 跳过（bl=0xEE 非 0xAA）')]

# ---------- T4: CALL/RET ----------
emit(0xE8, 0x00, 0x00)                 # call SUB（回填 rel16）
CALL_T4 = here() - 2
emit(0xB1, 0x77)                       # mov cl,0x77
emit(0x88, 0x0E, 0x0A, 0x06)           # mov [0x60A],cl
emit(0xEB, 0x00)                       # jmp 越过子程序（回填目标 = 子程序**之后**的 T5）
JMP_T4 = here() - 1
SUB = here()
emit(0xC6, 0x06, 0x1C, 0x06, 0x99)     # mov byte [0x61C],0x99（移出 0x60x 邮箱块防串读）
emit(0xC3)                             # ret
AFTER_SUB = here()
# 回填（★ rel = 目标 - 返回地址：E8 的 next_ip = CALL_T4+2；EB 的 next_ip = JMP_T4+1；
#   jmp 越过子程序 ⇒ 目标 = AFTER_SUB——首版误填 SUB 致跳进子程序、空栈 ret 回 0 重启）
rel = SUB - (CALL_T4 + 2)
CODE[CALL_T4], CODE[CALL_T4 + 1] = rel & 0xFF, (rel >> 8) & 0xFF
rel = AFTER_SUB - (JMP_T4 + 1)
CODE[JMP_T4] = rel & 0xFF
EXPECT += [(0x60A, 0x0077, 'T4 call 返回后继续'),
           (0x61C, 0x0099, 'T4 子程序写入')]

# ---------- T5: IN/OUT 回读 + 银行切换读 bank0 ----------
emit(0xB0, 0x77)                       # mov al,0x77
emit(0xE6, 0x07)                       # out 0x07,al
emit(0xE4, 0x07)                       # in al,0x07
emit(0x88, 0x06, 0x0C, 0x06)           # mov [0x60C],al
# ★ 银行读经段 4（$C0 基）：段4-F 的 bank=(C0&0xF)<<4|段号。C0=0 ⇒ 段4 = bank $04 → %2 = bank0。
#   （不能切 $C2——段 2 正是代码段，自毁；探针实证：下条取指落进 bank0 全零区）
emit(0xB0, 0x00)                       # mov al,0
emit(0xE6, 0xC0)                       # out 0xC0,al（段 4-F 基 = 0）
emit(0xB8, 0x00, 0x40)                 # mov ax,0x4000（段 4）
emit(0x8E, 0xD8)                       # mov ds,ax
emit(0x8A, 0x1E, 0x00, 0x90)           # mov bl,[0x9000]（线性 0x49000 → bank0 ⇒ 0xA7）
emit(0xB8, 0x00, 0x00)                 # mov ax,0
emit(0x8E, 0xD8)                       # mov ds,ax（恢复 DS=0）
emit(0x88, 0x1E, 0x1E, 0x06)           # mov [0x61E],bl（挪出 0x60x 邮箱块） ⇒ 0xA7
EXPECT += [(0x60C, 0x0077, 'T5 out→in 回读 0x07'),
           (0x61E, 0x00A7, 'T5 段4 基 0 后读 [0x4000:0x9000]=0xA7（bank0）')]

# ---------- T8: 按键扫描（预置 A=0x04；★ 必须排在 T6 的 hlt 之前——hlt 后只在唤醒与 jmp self 间循环）----------
emit(0xB0, 0x40)                       # mov al,0x40
emit(0xE6, 0xB5)                       # out 0xB5,al（选按钮组）
emit(0xE4, 0xB5)                       # in al,0xB5 ⇒ 0x44
emit(0x88, 0x06, 0x0E, 0x06)           # mov [0x60E],al
EXPECT += [(0x60E, 0x0044, 'T8 按键 B5 写 $40 读回 0x44（A 按下）')]

# ---------- T6: VBlank 中断 ----------
emit(0xE9, 0x00, 0x00)                 # jmp MAIN6（越过 handler；回填）
JMP_T6 = here() - 2
HDL = here()
emit(0xC6, 0x06, 0x18, 0x06, 0x99)     # mov byte [0x618],0x99
emit(0xB0, 0x40)                       # mov al,0x40
emit(0xE6, 0xB6)                       # out 0xB6,al（ack VBlank）
emit(0xCF)                             # iret
MAIN6 = here()
rel = MAIN6 - (JMP_T6 + 2)
CODE[JMP_T6], CODE[JMP_T6 + 1] = rel & 0xFF, (rel >> 8) & 0xFF
# IVT[6] = (HDL, 0x2000)
emit(0xB8, HDL & 0xFF, HDL >> 8)       # mov ax,HDL
emit(0x89, 0x06, 0x18, 0x00)           # mov [0x0018],ax
emit(0xB8, 0x00, 0x20)                 # mov ax,0x2000
emit(0x89, 0x06, 0x1A, 0x00)           # mov [0x001A],ax
emit(0xB0, 0x40)                       # mov al,0x40
emit(0xE6, 0xB2)                       # out 0xB2,al（使能 VBlank）
emit(0xFB)                             # sti
emit(0xC6, 0x06, 0x18, 0x06, 0x00)     # mov byte [0x618],0
emit(0xF4)                             # hlt（等 VBlank）
emit(0xEB, 0xFE)                       # jmp self（唤醒后停在此）
EXPECT += [(0x618, 0x0099, 'T6 VBlank 中断处理器写入')]

# ---------- ROM 装配 ----------
blob = bytearray(0x20000)          # 2 bank
blob[0x9000] = 0xA7                # bank0 @0x9000 的已知字节（T5）
blob[0x10000:0x20000] = CODE[:0x10000]
# 头 = 末 10 字节（wstech24 §6）：byte1=01 WSC、byte4=02（4Mbit=2 bank）
hdr = bytes([0x51, 0x01, 0x00, 0x00, 0x02, 0x00, 0x04, 0x00, 0x00, 0x00])
blob[-10:] = hdr

def main():
    if '--rom' in sys.argv:
        sys.stdout.buffer.write(bytes(blob)); return 0
    if '--expect' in sys.argv:
        for a, v, why in EXPECT:
            print('%04X 0x%04X | %s' % (a, v, why))
        return 0
    print('WSC 考卷：用例 %d，代码 %d 字节，ROM %d KB' % (len(EXPECT), cur[0], len(blob) >> 10))
    return 0

if __name__ == '__main__':
    sys.exit(main())
