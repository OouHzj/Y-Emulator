#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""ssexam.py —— ★ R573：SS（SH-2 主核）考卷生成器 + 独立模型。

ROM = BIOS 镜像（大端）。复位：PC=[0x00000000]、SP=[0x00000004]。
邮箱 = WorkRAM-H $06020000 起（harness 直读 ss.wramH[0x20000..]）。
编码出处 = tools/ref/ss_encodings.txt（Mednafen 65536 项分派表反解）。
地址基准（Mednafen 实现核对）：相对分支与 MOV.L/W@(disp,PC)、MOVA 的基准 = **指令+4**；
  ⇒ BT/BF 跳过紧跟延迟槽后的 1 条 = d:1；BRA/BSR d=(目标−(指令+4))/2；
  MOV.L 池 d=(池−((指令+4)&~3))/4（池须 4 对齐）。
延迟槽铁则：分支后必跟 NOP(0x0009)。
"""
import struct, sys

BIOS = bytearray(0x10000)
EXPECT = []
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

MB = 0x06020000
def mb(w): return 0x20000 + w          # 邮箱字偏移 → wramH 下标

# ---------- 复位向量 ----------
put32(0x00000000, 0x00000200)
put32(0x00000004, 0x060FFF00)

# ---------- 序章：R4 = MB（邮箱基 0x06020000，经 PC 相对池装载）----------
emit(0xD400)                 # MOV.L @(0,PC),R4（池紧随：指令+4 对齐处）
emit(0x0009)                 # 对齐填充 NOP
put32(here(), 0x06020000)    # 池 @ (0x200+4)&~3 = 0x204
cur += 4

# ---------- T1: MOV #imm / MOV Rm,Rn / 写 WorkRAM-H ----------
emit(0xE104)                # MOV #4,R1
emit(0xE2CD)                # MOV #-51,R2
emit(0x6313)                # MOV R1,R3
emit(0x2432)                # MOV.L R3,@R4（R4 = MB 池装载）
EXPECT.append((mb(0), 4, struct.pack('>I', 4), 'T1 MOV #4 → WorkRAM-H'))

# ---------- T2: ADDC 链 + ADD #imm + MOVT ----------
emit(0xE5FF, 0xE601)        # MOV #-1,R5; MOV #1,R6
emit(0x356E)                # ADDC R6,R5 → 0，T=1
emit(0xE700)                # MOV #0,R7
emit(0x376E)                # ADDC R6,R7 → 2，T=0
emit(0x8029)                # MOVT R8 → 0
emit(0x7505)                # ADD #5,R5 → 5
emit(0x1000 | (4 << 8) | (5 << 4) | 1)   # MOV.L R5,@(4,R4)
emit(0x1000 | (4 << 8) | (7 << 4) | 2)   # MOV.L R7,@(8,R4)
emit(0x1000 | (4 << 8) | (8 << 4) | 3)   # MOV.L R8,@(12,R4)
EXPECT.append((mb(4), 12, struct.pack('>III', 5, 2, 0),
               'T2 ADDC 链 -1+1=0/T=1 → 0+1+T=2/T=0 + ADD #5'))

# ---------- T3: CMP/EQ #imm,R0 + BT/BF（跳过 1 条 = d:1）----------
emit(0xE005, 0x8805)        # MOV #5,R0; CMP/EQ #5,R0 → T=1
emit(0x8901, 0x0009)        # BT d:1 + NOP
emit(0xEBEE)                # （跳过）MOV #-18,R11
emit(0x8B01, 0x0009)        # BF d:1（T=1 不跳）+ NOP
emit(0xEC77)                # MOV #0x77,R12（执行）
emit(0x1000 | (4 << 8) | (11 << 4) | 4)  # MOV.L R11,@(16,R4) → 0
emit(0x1000 | (4 << 8) | (12 << 4) | 5)  # MOV.L R12,@(20,R4) → 0x77
EXPECT.append((mb(16), 8, struct.pack('>II', 0, 0x77),
               'T3 BT 跳过（R11=0）+ BF 不跳（R12=0x77）'))

# ---------- T4: BSR/RTS（PR = R14——子程序不得动它，结果用 R9；SUB 内联须 BRA 越过）----------
emit(0xB000)                # BSR（disp 回填）
BSR_AT = here() - 2
emit(0x0009)                # 延迟槽 NOP
emit(0x6293)                # MOV R9,R2（0x6003|(2<<8)|(9<<4)）
emit(0x1000 | (4 << 8) | (2 << 4) | 6)   # MOV.L R2,@(24,R4)
emit(0xA000)                # BRA 越过子程序（disp 回填）
OVER_AT = here() - 2
emit(0x0009)                # 延迟槽 NOP
SUB = here()
emit(0xE999)                # SUB: MOV #0x99,R9（★ 首版误用 R14=PR 自毁——探针实证）
emit(0x000B, 0x0009)        # RTS + NOP
put16(BSR_AT, 0xB000 | (((SUB - (BSR_AT + 4)) // 2) & 0xFFF))
put16(OVER_AT, 0xA000 | (((here() - (OVER_AT + 4)) // 2) & 0xFFF))
EXPECT.append((mb(24), 4, struct.pack('>I', 0xFFFFFF99), 'T4 BSR/RTS 回传（MOV #imm 符号扩展 ⇒ 0xFFFFFF99）'))

# ---------- T5: 常量池 MOV.L @(disp,PC) + MOVA ----------
# ★ 池放在**自环之后**（不可达区）：内联池会被当指令执行——0xCAFEBABE 的 BABE 恰落 BSR
#   操作码组（0xBxxx），带着延迟槽跳进 0xFFFFF7D6（探针实证）。池改为末尾统一回填。
emit(0xD200)                # MOV.L @(d,PC),R2（d 回填）
T5_POOL_LD = here() - 2
emit(0xC700)                # MOVA @(d,PC),R0（d 回填）
T5_MOVA = here() - 2
emit(0x1000 | (4 << 8) | (2 << 4) | 7)   # MOV.L R2,@(28,R4)
emit(0x1000 | (4 << 8) | (0 << 4) | 8)   # MOV.L R0,@(32,R4)
POOL_DEFERRED = True   # 池值/池地址在末尾池区回填后追加 EXPECT

# ---------- T6: DT 循环 + SHLL2 ----------
emit(0xE603)                # MOV #3,R6
emit(0x4610)                # DT R6 → 2,T=0
emit(0x4610)                # DT R6 → 1,T=0
emit(0x4610)                # DT R6 → 0,T=1
emit(0x8901, 0x0009)        # BT +1（T=1 跳过下一条）+ NOP（★ 首版误写 0x8701）
emit(0xE6AA)                # （跳过）MOV #-86,R6
emit(0xE702)                # MOV #2,R7
emit(0x4608)                # SHLL2 R6 → 0<<2=0
emit(0x4708)                # SHLL2 R7 → 8
emit(0x1000 | (4 << 8) | (6 << 4) | 9)   # MOV.L R6,@(36,R4)
emit(0x1000 | (4 << 8) | (7 << 4) | 10)  # MOV.L R7,@(40,R4)
EXPECT.append((mb(36), 8, struct.pack('>II', 0, 8),
               'T6 DT×3 归零 T=1 + BT 跳过 + SHLL2'))

# ---------- T7: 内存图路由（VDP2 VRAM / SCSP RAM）----------
emit(0xD100)                # MOV.L @(d,PC),R1（回填：POOL2）
T7_LD1 = here() - 2
emit(0xD200)                # MOV.L @(d,PC),R2（回填：POOL2+4）
T7_LD2 = here() - 2
emit(0xE3AB)                # MOV #-85,R3
emit(0x2132)                # MOV.L R3,@R1（0010 0001 0011 0010；★两版教训：1313 是 disp 组、2133 是 m=3 借位错——子码 0010|m<<4）
emit(0x2231)                # MOV.W R3,@R2   → scspRam[0x80..81]=FF AB
align4()
POOL2 = here()
put32(POOL2, 0x05E00123)             # VDP2 VRAM 某地址
put32(POOL2 + 4, 0x05A00080)         # SCSP RAM 某地址
cur += 8
d = (POOL2 - ((T7_LD1 + 4) & ~3)) // 4
put16(T7_LD1, 0xD000 | (1 << 8) | d)
d = ((POOL2 + 4) - ((T7_LD2 + 4) & ~3)) // 4
put16(T7_LD2, 0xD000 | (2 << 8) | d)
EXPECT.append((0x123, 4, struct.pack('>I', 0xFFFFFFAB), 'T7 VDP2 VRAM 写（经池地址）'))
EXPECT.append((0x80, 2, bytes([0xFF, 0xAB]), 'T7 SCSP RAM 写（MOV.W 大端）'))

# ---------- T9: VBlank 中断链（R582；编码全部经 ss_tab.pkl 验证）----------
# 主流程（连续）：R9←池 0x400 / LDC R9,VBR(0x492E) / MOV #0,R10 / LDC R10,SR(0x4A0E)
#   / R11←池 0x25FE00A0 / MOV #0x3F,R12(0xEC3F) / MOV.W R12,@R11(0x2BC2=IMS 开 bit0)
#   / BRA 自环。处理器 @0x500：MOV #0x99,R9 / MOV.L R9,@(44,R4) / RTE+NOP。
emit(0xD900)                     # MOV.L @(d,PC),R9 ← 池 0x400
T9_VBR_LD = here() - 2
emit(0x492E)                     # LDC R9,VBR（0x400|9<<8|2<<4|E）
emit(0xEA00)                     # MOV #0,R10
emit(0x4A0E)                     # LDC R10,SR（0x400|10<<8|0<<4|E ⇒ IPR=0）
emit(0xDB00)                     # MOV.L @(d,PC),R11 ← 池 0x25FE00A0
T9_A0_LD = here() - 2
emit(0xEC3F)                     # MOV #0x3F,R12（0xE n imm8，n=12）
emit(0x2BC2)                     # MOV.W R12,@R11（0x2001|11<<8|12<<4）
emit(0xAFFE, 0x0009)             # BRA d=-2 自环（等中断）
# 处理器：VBR=0x400 + vec 0x40*4 = 0x500（**IVT 槽**：存处理器入口地址）；
#   处理器代码体 @0x600（★ 首版把指令写在槽本身——向量读出 E999 当 PC 跳飞，探针实证）
IVT9 = 0x500
HDL9 = 0x600
put32(IVT9, HDL9)                              # IVT[0x40] = 处理器入口
put16(HDL9,      0xE999)                        # MOV #0x99,R9
put16(HDL9 + 2,  0x1000 | (4 << 8) | (9 << 4) | 11)   # MOV.L R9,@(11,R4)——disp×4=44 字节（SH-2 disp 按 4 缩放）
put16(HDL9 + 6,  0x002B)                        # RTE
put16(HDL9 + 8,  0x0009)                        # 延迟槽 NOP

# ---------- T10: 从 SH-2（R585）----------
# 从核代码 @0x700：写邮箱+48 = 0xAA55 → 自环（0x28D? 从核独立执行）
# harness 复位后填 slave.r[15]/pc 并推 1000 时钟。
put32(0x00000008, 0x00000700)              # 从核入口（harness 读此构造从核 PC）——放自定义字段
SL10 = 0x700
put16(SL10,      0xE8AA)                        # MOV #0xAA,R8
put16(SL10 + 2,  0xE955)                        # MOV #0x55,R9
put16(SL10 + 4,  0x1000 | (4 << 8) | (8 << 4) | 12)   # MOV.L R8,@(48,R4) 邮箱+48 高字
put16(SL10 + 8,  0x1000 | (4 << 8) | (9 << 4) | 13)   # MOV.L R9,@(52,R4) 邮箱+48 低字
put16(SL10 + 12, 0xAFFE)                        # BRA -2 自环
put16(SL10 + 16, 0x0009)                        # NOP

# 池追加：0x400、0x25FE00A0（在末尾池区对齐回填——见文件尾）

# ---------- T5 池（自环后不可达区；统一回填）----------
# （T9 已含 BRA 自环收尾——原"结束"段删除）
align4()
POOL = here()
put32(POOL, 0xCAFEBABE)
put32(POOL + 4, 0x00000400)              # T9：VBR 值
put32(POOL + 8, 0x25FE00A0)              # T9：IMS 地址
cur += 12
d = (POOL - ((T5_POOL_LD + 4) & ~3)) // 4
put16(T5_POOL_LD, 0xD000 | (2 << 8) | d)
d = (POOL - ((T5_MOVA + 4) & ~3)) // 4
put16(T5_MOVA, 0xC700 | d)
EXPECT.append((mb(28), 8, struct.pack('>II', 0xCAFEBABE, POOL), 'T5 常量池 0xCAFEBABE + MOVA 池地址'))
d = ((POOL + 4) - ((T9_VBR_LD + 4) & ~3)) // 4
put16(T9_VBR_LD, 0xD000 | (9 << 8) | d)
d = ((POOL + 8) - ((T9_A0_LD + 4) & ~3)) // 4
put16(T9_A0_LD, 0xD000 | (11 << 8) | d)
EXPECT.append((mb(44), 4, struct.pack('>I', 0xFFFFFF99), 'T9 VBlank 中断处理器写邮箱（RTE 回主流程）'))
EXPECT.append((mb(48), 8, struct.pack('>II', 0xFFFFFFAA, 0x00000055), 'T10 从 SH-2 写邮箱（MOV #imm 符号扩展：高=FFFFFFAA/低字=00000055）'))

def main():
    if '--rom' in sys.argv:
        sys.stdout.buffer.write(bytes(BIOS[:0x8000])); return 0
    if '--expect' in sys.argv:
        for a, n, bs, why in EXPECT:
            print('%05X %d %s | %s' % (a, n, bs.hex().upper(), why))
        return 0
    print('SS 考卷：用例 %d，代码止于 %04X' % (len(EXPECT), cur))
    return 0

if __name__ == '__main__':
    sys.exit(main())
