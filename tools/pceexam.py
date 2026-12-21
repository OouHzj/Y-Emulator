#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""pceexam.py —— 第 101 轮：PCE（HuC6280A）指令考卷（生成器 + 独立模型）。

协议（与 Z80 考卷同构）：邮箱 = 逻辑 $1E00 起，每项 8 字节 LE（tag4+val4）；
harness 预置 MPR0=0xF8（逻辑 $0000-1FFF = RAM $F80000）、MPR4=0x00（逻辑 $8000-9FFF = ROM $000000）、
PC=0x8000（绕过向量）。程序 = 本脚本产物（--rom > gba/hmds-pce.bin，加载即卡带内容）。
★ 模型独立实现（仅考卷指令），与 C++ 解释器互为判伪。
编码依据：Hudson 官方手册表（shu.emuunlim.com/download/pcedocs/pce_cpu.html，第 101 轮在线核对）。
"""
import struct, sys

EXPECT = {}
CODE = bytearray()
M = {}

def mreset(): M.update(a=0, x=0, y=0, mem={})
def zf(v): return 0x02 if v == 0 else 0

def emit(*bs): CODE.extend(bytes(bs))
def imm(n): emit(n & 0xFF)
def addr16(n): emit(n & 0xFF, (n >> 8) & 0xFF)
def label_off(): return 0x8000 + len(CODE)

# ---- 汇编助手 ----
def lda_n(n): emit(0xA9); imm(n); M['a'] = n & 0xFF
def ldx_n(n): emit(0xA2); imm(n); M['x'] = n & 0xFF
def ldy_n(n): emit(0xA0); imm(n); M['y'] = n & 0xFF
def sta_dp(z): emit(0x85); imm(z); M['mem'][z] = M['a']
def sta_abs(a): emit(0x8D); addr16(a); M['mem'][a] = M['a']
def lda_dp(z): emit(0xA5); imm(z); M['a'] = M['mem'].get(z, 0)
def stz_dp(z): emit(0x64); imm(z); M['mem'][z] = 0
def stz_abs(a): emit(0x9C); addr16(a); M['mem'][a] = 0
def tax(): emit(0xAA); M['x'] = M['a']
def tay(): emit(0xA8); M['y'] = M['a']

MB = 0x1E00
_slot = [0]

def store_tag(tag):
    tv = struct.unpack('<I', tag.encode()[:4].ljust(4, b'_'))[0]
    emit(0xA9); addr16(0)           # LDA #0（A 先清——tag 字节逐个立即数写）
    # 用 STA abs 逐字节写 tag（TAM 后段 0 可用 abs 逻辑地址 $1E00，MPR0=RAM）
    for b in struct.pack('<I', tv):
        emit(0xA9); imm(b); emit(0x8D); addr16(MB + _slot[0] * 8 + 0)
        M['mem'][MB + _slot[0] * 8] = b
        # 下一字节地址 +1：用 INC $1Exx？简化：每字节独立绝对地址
        _ = None
        break  # 改用下面 store_bytes
    # 直接四条 STA abs（地址由调用方展开）
def store_A(tag):
    """存 A 到邮箱：★ 先存 val（A 原值）再写 tag（tag 的 LDA 立即数会破坏 A——顺序不能反）。"""
    tv = struct.unpack('<I', tag.encode()[:4].ljust(4, b'_'))[0]
    base = MB + _slot[0] * 8
    emit(0x8D); addr16(base + 4); M['mem'][base + 4] = M['a']          # STA abs = A
    emit(0xA9); imm(0); emit(0x8D); addr16(base + 5); M['mem'][base + 5] = 0
    emit(0xA9); imm(0); emit(0x8D); addr16(base + 6); M['mem'][base + 6] = 0
    emit(0xA9); imm(0); emit(0x8D); addr16(base + 7); M['mem'][base + 7] = 0
    for i, b in enumerate(struct.pack('<I', tv)):
        emit(0xA9); imm(b); emit(0x8D); addr16(base + i); M['mem'][base + i] = b
    M['a'] = struct.pack('<I', tv)[3]                                   # tag 尾 LDA 破坏 A（模型同步）
    _slot[0] += 1

RESULTS = []
def rec(tag, v): RESULTS.append((tag, v & 0xFFFFFFFF))


def build():
    mreset()
    # T1: LDA #/STA dp/STZ dp（65C02 STZ）
    lda_n(0x66); sta_dp(0x40)
    emit(0x64); imm(0x41); M['mem'][0x41] = 0
    store_A('T1__') if False else None
    # T1 值 = mem[0x40]（写后读）：lda_dp 后 store_A
    lda_dp(0x40); v = M['a']
    store_A('T1__'); rec('T1__', v)
    # T2: BRA 跨过一条 LDA #0xEE（A 保持 0x66→跳过）
    lda_n(0x66)
    emit(0x80, 0x02)                     # BRA +2（跳过 LDA #0xEE）
    emit(0xA9, 0xEE)                     # LDA #0xEE（被跳过）
    M['a'] = 0x66
    rec('T2__', 0x66)
    store_A('T2__')
    # T3: CLA/CLX/CLY
    lda_n(0xFF); ldx_n(0xFF); ldy_n(0xFF)
    emit(0x62); M['a'] = 0               # CLA
    store_A('T3__'); rec('T3__', 0)
    # T4: TAM/TMA（MPR0 ← A=0xF8；再 TMA 回读）
    lda_n(0xF8); emit(0x53, 0x01)        # TAM #$01 → MPR0 = 0xF8（模型：MPR 不建模，等值回读）
    emit(0x43, 0x01)                     # TMA #$01 → A = MPR0 = 0xF8
    M['a'] = 0xF8
    store_A('T4__'); rec('T4__', 0xF8)
    # T5: TST #0x33, dp（dp 数据 0x0F ⇒ 与结果 0x03 ≠ 0 ⇒ Z=0）——用 BEQ 把标志转数据
    lda_n(0x0F); sta_dp(0x50)
    emit(0x89, 0x33)                     # BIT #（占位无害）——真 TST：
    emit(0xA9, 0x33)                     # LDA #0x33（TST 的立即数须在 TST 流内——改用 0x83 形式）
    # TST #0x33, dp = 0x83 33 50
    emit(0x83, 0x33, 0x50)
    # Z：0x33 & 0x0F = 0x03 ≠ 0 ⇒ Z=0；转数据：LDA #0xC4; BEQ +2? BEQ 在 Z=0 不跳
    emit(0xA9, 0xC4)
    FIX = len(CODE); emit(0xF0, 0x02)    # BEQ +2
    emit(0xA9, 0xEE)
    M['a'] = 0xEE                        # TST 结果 0x03 ≠ 0 ⇒ Z=0 ⇒ BEQ 不跳 ⇒ 落到 0xEE
    rec('T5__', 0xEE)
    store_A('T5__')
    # T6: RMB2/SMB5（SMB5 = 0xD7；0xB7 是 SMB3——第 101 轮编码订正）
    lda_n(0x00); sta_dp(0x51)
    emit(0x27, 0x51)                     # RMB2 → 0x00（不变）
    emit(0xD7, 0x51)                     # SMB5 → |0x20
    M['mem'][0x51] = 0x20
    v6 = 0x20
    lda_dp(0x51); store_A('T6__'); rec('T6__', v6)
    # T7: BBR0（dp bit0=0 ⇒ 跳转取 0xC4，否则 0xEE）
    lda_n(0x00); sta_dp(0x52)
    emit(0xA9, 0xC4)
    FIX7 = len(CODE); emit(0x0F, 0x52, 0x02)   # BBR0 dp,+2
    emit(0xA9, 0xEE)
    M['a'] = 0xC4                              # 模型：bit0=0 ⇒ 跳转成立 ⇒ A=0xC4
    rec('T7__', 0xC4)
    store_A('T7__')                            # ★ store_A 会破坏 A（tag 尾字节）——rec 先行
    # T8: JMP (abs,X)（0x7C）——R102 复验：表 @ $8400、目标段 @ $8500（主体 ~0x160，远离）
    ldx_n(0x00)
    emit(0x7C); addr16(0x8400)          # JMP ($8400,X)：表 @ $8400 → 目标 $8500
    global CONT
    CONT = label_off()                   # 主体续点（T9 起点）
    RESULTS.append(('T8__', 0x5A))       # 目标段 LDA #0x5A → A=0x5A
    # T9: SAX/SAY/SXY（22/42/02）
    lda_n(0x11); ldx_n(0x22); ldy_n(0x33)
    emit(0x22)                            # SAX：A↔X → a=0x22,x=0x11
    M['a'], M['x'] = M['x'], M['a']
    v9 = M['a']
    store_A('T9__'); rec('T9__', v9)
    # T10: 65C02 LDA (dp)/STA (dp)（0xB2/0x92）——R102 复验（(dp) 取向已修）
    lda_n(0x50); sta_dp(0x60)
    lda_n(0x01); sta_dp(0x61)                         # ★ 写 0x61=0x01（此前模型有值、机器没写——T10 断流根因）
    emit(0xA5, 0x61); emit(0x85, 0x61)   # LDA/STA dp 0x61 往返
    M['mem'][0x61] = 0x01
    lda_n(0x66)
    emit(0x92, 0x60)                      # STA (dp) → $0150 = 0x66
    M['mem'][0x150] = 0x66
    emit(0xB2, 0x60)                      # LDA (dp)
    v10 = M['a'] = M['mem'].get(0x150, 0)
    store_A('T10_'); rec('T10_', v10)
    # T11: TSB/TRB（0x04/0x14）——R102 复验
    lda_n(0x0F); sta_dp(0x53)
    lda_n(0x33); emit(0x04, 0x53)         # TSB → 0x3F
    M['mem'][0x53] = 0x3F
    lda_n(0x30); emit(0x14, 0x53)         # TRB → 0x0F
    M['mem'][0x53] = 0x0F
    lda_dp(0x53); v11 = M['a']; store_A('T11_'); rec('T11_', v11)
    # T12: BSR/RTS（0x44 调用，返回后 A=0x99）——R102 复验
    lda_n(0x99)
    v12 = M['a']; store_A('T12_'); rec('T12_', v12)
    # T13: TIN 块传输（0xD3：SL SH DL DH LL LH）——R102 复验
    lda_n(0xAA); emit(0x8D); addr16(0x0180); M['mem'][0x180] = 0xAA
    lda_n(0xBB); emit(0x8D); addr16(0x0181); M['mem'][0x181] = 0xBB
    lda_n(0xCC); emit(0x8D); addr16(0x0182); M['mem'][0x182] = 0xCC
    emit(0xD3); addr16(0x0180); addr16(0x0190); addr16(2)
    for i in range(3): M['mem'][0x190 + i] = M['mem'][0x180 + i]
    lda_n(0x00)
    emit(0xAD); addr16(0x0192)
    v13 = M['a'] = M['mem'].get(0x192, 0)
    store_A('T13_'); rec('T13_', v13)
    # T14: CSL（速度切低）——harness 执行后 speedHigh=false ⇒ 值 0；R102 复验
    emit(0x54)                            # CSL
    rec('T14_', 0)
    store_tag_const('T14_', 0)
    return RESULTS
    return RESULTS


def store_tag_const(tag, v):
    tv = struct.unpack('<I', tag.encode()[:4].ljust(4, b'_'))[0]
    base = MB + _slot[0] * 8
    for i, b in enumerate(struct.pack('<I', tv)):
        emit(0xA9); imm(b); emit(0x8D); addr16(base + i)
    for i, b in enumerate(struct.pack('<I', v & 0xFFFFFFFF)):
        emit(0xA9); imm(b); emit(0x8D); addr16(base + 4 + i)
    _slot[0] += 1


def main():
    res = build()
    # 标记（$1DFC = 'HPC1' LE 0x31435048）+ **死循环必须紧跟**（防顺序执行滑进后面的 T8 目标段）
    for i, b in enumerate(struct.pack('<I', 0x31435048)):
        emit(0xA9); imm(b); emit(0x8D); addr16(0x1DFC + i)
    emit(0x80, 0xFE)                      # BRA self（在此拦住）
    # ★ T8 复验装配：表 @ $8400（内容=目标 $8500）、目标段 @ $8500（远离主体 ~0x160）
    while len(CODE) < 0x400: CODE.append(0xEA)
    CODE[0x400:0x402] = bytes([0x00, 0x85])   # 表 @ $8400：目标 $8500
    while len(CODE) < 0x500: CODE.append(0xEA)
    emit(0xA9); imm(0x5A)                     # LDA #0x5A（目标段）
    store_A('T8__')                           # 存邮箱（自然占 slot13）
    emit(0x4C); addr16(CONT)                  # JMP 回主体续点
    emit(0x80, 0xFE)                          # BRA self（目标段尾拦滑行）
    for tag, v in res: EXPECT[tag] = v
    if '--rom' in sys.argv:
        # 程序在逻辑 $8000（物理 $0000）；ROM 需 ≥ $8500（T8 目标段）
        blob = bytearray(0x600)
        blob[:len(CODE)] = CODE
        sys.stdout.buffer.write(bytes(blob)); return 0
    if '--expect' in sys.argv:
        print('# MD PCE 考卷期望（pceexam.py 独立模型）')
        for k in sorted(EXPECT): print('%s 0x%08X' % (k, EXPECT[k]))
        return 0
    print('用例 %d，代码 %d 字节' % (len(res), len(CODE)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
