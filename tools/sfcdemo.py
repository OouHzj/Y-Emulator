#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""sfcdemo.py —— 第 125 轮：**自显示演示 ROM**（SFC / 65816 + S-PPU）。

为什么需要它（第 124 轮的发现）：
  `gba/hmds-sfc.bin` 是**考卷夹具**——场景由 C++ 考卷代码直接写 `m.vram/m.cgram/m.tm`
  构造，ROM 自己没有"初始化显示"的代码。所以 `--play` 跑它必然全黑（实测非黑像素 0.00%，
  而且整帧哈希与 PCE 的黑屏完全相同，是"空白页"指纹）。
  本文件生成的 ROM 则**全部初始化都从 ROM 代码经总线写寄存器完成**，跑起来真有画面。

画面内容：8 条竖色彩条（每条 32px 宽，占满 256x224），主循环每帧把 BG1 水平滚动 +1。
  用"色条"而不是纯色填充，是为了截图一眼能判"对/错"，且像素统计上
  非黑 100%、颜色 8 种、背景色占比 12.5% —— 三条都远强于"刷一屏纯色"的糊弄式通过。

依赖的 SFC 硬件行为（都在 src/core/sfc.cpp 里确认过，不是凭印象）：
  · PpuWrite 0x18/0x19：VMAIN.7=1 时**写完高字节才自增**，故 16 位的 `STA $2118`
    （低→$2118、高→$2119）恰好写一个 VRAM 字并 +1。
  · 名字表位 10-12 = 调色板号（`pal = (entry >> 10) & 7`）。
  · mode 0 为 4 层 2bpp；2bpp 下像素值 0 透明，故图块像素值取 1。
  · `inidisp.7` = 强制消隐（RenderLine 直接输出黑）；亮度 = inidisp & 0x0F。
  · BGxNBA 低半字节 = BG1 字符基址，单位 0x1000 字。

用法:
  python tools/sfcdemo.py --out gba/hmds-sfcdemo.bin
"""
import sys

BASE = 0x8000          # LoROM 代码基址（00:8000）
ROM_SIZE = 0x10000

CODE = bytearray()
LABELS = {}
PATCHES = []           # (branch_operand_offset, label, instr_addr)


def emit(*bs):
    for b in bs:
        CODE.append(b & 0xFF)


def here():
    return BASE + len(CODE)


def label(name):
    LABELS[name] = here()


def branch(op, name):
    """相对分支：op + 1 字节有符号位移（相对**下一条指令**）。"""
    addr = here()
    emit(op, 0)
    PATCHES.append((len(CODE) - 1, name, addr))


def pad_to(off):
    while len(CODE) < off:
        emit(0xEA)                     # NOP


# ---------------- 65816 汇编助手（只留本 ROM 用到的） ----------------
def sei():          emit(0x78)
def clc():          emit(0x18)
def xce():          emit(0xFB)         # 交换 C 与 E 标志 ⇒ 进入 65816 原生模式
def rep(m):        emit(0xC2, m)
def sep(m):        emit(0xE2, m)
def tcd():          emit(0x5B)
def rti():          emit(0x40)
def inx():          emit(0xE8)
def lda_i8(v):     emit(0xA9, v)
def lda_i16(v):    emit(0xA9, v & 0xFF, (v >> 8) & 0xFF)
def cpx_i16(v):    emit(0xE0, v & 0xFF, (v >> 8) & 0xFF)
def lda_abs(a):    emit(0xAD, a & 0xFF, (a >> 8) & 0xFF)
def lda_abs_x(a):  emit(0xBD, a & 0xFF, (a >> 8) & 0xFF)
def sta_abs(a):    emit(0x8D, a & 0xFF, (a >> 8) & 0xFF)
def ldx_i16(v):    emit(0xA2, v & 0xFF, (v >> 8) & 0xFF)
def asl_a():        emit(0x0A)


# ---------------- 常量表（放在 ROM 高位的固定地址） ----------------
CG_ADDR = 0x9000       # CGRAM 表：32 项 × 2 字节
TM_ADDR = 0x9100       # 名字表：896 字 = 1792 字节
TILE_ADDR = 0x9800     # 图块 0：8 字

# 只给"被用到的"调色板项上色：色条 p 用 CGRAM[p*4+1]
BARS = [
    (0, 0x001F),   # 红
    (1, 0x03E0),   # 绿
    (2, 0x7C00),   # 蓝
    (3, 0x03FF),   # 青
    (4, 0x7C1F),   # 洋红
    (5, 0x7FE0),   # 黄
    (6, 0x7FFF),   # 白
    (7, 0x4210),   # 灰
]


# ================= 代码 =================
sei()
clc()
xce()                              # 进原生模式
rep(0x30)                          # A/X/Y 全 16 位
lda_i16(0x0000)
tcd()                              # 直接页 = 0（$00 起是 WRAM 低端，放滚动变量）
sep(0x20)                          # A 回 8 位

lda_i8(0x8F)
sta_abs(0x2100)                    # INIDISP：强制消隐 + 亮度 15
lda_i8(0x00)
sta_abs(0x2105)                    # BGMODE = 0（4 层 2bpp）
sta_abs(0x2107)                    # BG1SC：名字表在 VRAM 字 0x0000
lda_i8(0x01)
sta_abs(0x210B)                    # BG12NBA：BG1 字符基址 = 0x1000 字
lda_i8(0x80)
sta_abs(0x2115)                    # VMAIN：写完高字节自增
lda_i8(0x00)
sta_abs(0x212C)                    # TM = 0（装填期间先不开层）
sta_abs(0x212D)                    # TS = 0
sta_abs(0x210D)                    # BG1HOFS 低
sta_abs(0x210D)                    # BG1HOFS 高
sta_abs(0x210E)                    # BG1VOFS 低
sta_abs(0x210E)                    # BG1VOFS 高

# ---- 装填名字表：896 字 ----
lda_i8(0x00)
sta_abs(0x2116)                    # VMADDL = 0
sta_abs(0x2117)                    # VMADDH = 0
rep(0x10)                          # X 16 位
ldx_i16(0x0000)
label('tm_loop')
lda_abs_x(TM_ADDR)                 # 低字节
sta_abs(0x2118)                    # 写完不自增（VMAIN.7=1）
inx()
lda_abs_x(TM_ADDR)                 # 高字节
sta_abs(0x2119)                    # 写高字节 ⇒ 地址 +1
inx()
cpx_i16(0x0700)                    # 896 字 × 2 字节
branch(0xD0, 'tm_loop')            # BNE

# ---- 装填 CGRAM：32 项 ----
lda_i8(0x00)
sta_abs(0x2121)                    # CGADD = 0
ldx_i16(0x0000)
label('cg_loop')
lda_abs_x(CG_ADDR)
sta_abs(0x2122)                    # 低字节
inx()
lda_abs_x(CG_ADDR)
sta_abs(0x2122)                    # 高字节 ⇒ 下一个颜色
inx()
cpx_i16(0x0040)                    # 32 项 × 2 字节
branch(0xD0, 'cg_loop')

# ---- 装填图块 0：8 个字，每个像素值都是 1 ----
lda_i8(0x00)
sta_abs(0x2116)                    # VMADDL = 0x00
lda_i8(0x10)
sta_abs(0x2117)                    # VMADDH = 0x10 ⇒ 字地址 0x1000
ldx_i16(0x0000)
label('tl_loop')
lda_abs_x(TILE_ADDR)
sta_abs(0x2118)
inx()
lda_abs_x(TILE_ADDR)
sta_abs(0x2119)
inx()
cpx_i16(0x0010)                    # 8 字 × 2 字节
branch(0xD0, 'tl_loop')

# ---- 开显示 ----
lda_i8(0x01)
sta_abs(0x212C)                    # TM = BG1 上主屏
lda_i8(0x0F)
sta_abs(0x2100)                    # INIDISP：取消消隐，亮度 15
lda_i8(0x00)
sta_abs(0x00)                      # 滚动变量 = 0

# ---- 主循环：等 VBlank 开始 → 等它结束 → 滚动 +1 ----
label('main')
label('wait_set')
lda_abs(0x4212)
branch(0x10, 'wait_set')           # BPL：等 bit7（VBlank 标志）置位
label('wait_clr')
lda_abs(0x4212)
branch(0x30, 'wait_clr')           # BMI：等它清零（VBlank 结束，进入新的一帧）
lda_abs(0x00)
clc()
emit(0x69, 0x01)                   # ADC #$01（8 位）
sta_abs(0x00)
sta_abs(0x210D)                    # BG1HOFS 低字节
lda_i8(0x00)
sta_abs(0x210D)                    # BG1HOFS 高字节（写完两次才生效）
sta_abs(0x210E)                    # BG1VOFS 低
sta_abs(0x210E)                    # BG1VOFS 高
emit(0x4C)                         # JMP main
PATCHES.append((len(CODE), 'main', here() - 1))
emit(0x00, 0x00)

# 中断向量落点：一律 RTI（本 ROM 不开 NMI/IRQ，但向量必须合法）
pad_to(0x700)
label('stub')
rti()
pad_to(0x800)

# ---- 回填相对分支 ----
ADDR = dict(LABELS)
for i, (off, name, instr_addr) in enumerate(PATCHES):
    target = None
    if off < len(CODE) and CODE[off] in (0x4C, 0x20, 0x6C):
        target = ADDR[name]                       # 绝对跳转：补 16 位地址
        CODE[off + 1] = target & 0xFF
        CODE[off + 2] = (target >> 8) & 0xFF
    else:
        target = ADDR[name]
        after = instr_addr + 2
        rel = target - after
        assert -128 <= rel <= 127, '分支超界 %s: %d' % (name, rel)
        CODE[off] = rel & 0xFF

# ---- 组 ROM ----
ROM = bytearray(ROM_SIZE)
ROM[0:len(CODE)] = CODE

# CGRAM 表
cg = bytearray(64)
for p, col in BARS:
    idx = p * 4 + 1
    cg[idx * 2 + 0] = col & 0xFF
    cg[idx * 2 + 1] = (col >> 8) & 0xFF
sy = CG_ADDR - BASE
ROM[sy:sy + 64] = cg

# 名字表：8 条竖色条，每条 4 个图块宽（=32px）
tm = bytearray()
for y in range(28):
    for x in range(32):
        entry = (x >> 2) << 10                 # 调色板号 = 色条号，图块号恒 0
        tm += bytes((entry & 0xFF, (entry >> 8) & 0xFF))
sy = TM_ADDR - BASE
assert sy + len(tm) <= TILE_ADDR - BASE, '名字表与图块重叠'
ROM[sy:sy + len(tm)] = tm

# 图块 0：每个像素值 = 1 ⇒ bitplane0 = 0xFF、bitplane1 = 0x00
tile = bytes([0xFF, 0x00] * 8)
sy = TILE_ADDR - BASE
ROM[sy:sy + 16] = tile

# ---- 卡带头 / 向量 ----
title = b'HMDS SFC DEMO'
ROM[0x7FC0:0x7FC0 + len(title)] = title
ROM[0x7FD5] = 0x20        # LoROM
ROM[0x7FD6] = 0x00
ROM[0x7FD7] = 0x06        # 64KB
ROM[0x7FD8] = 0x00
ROM[0x7FD9] = 0x01
ROM[0x7FDA] = 0x33
ROM[0x7FDB] = 0x00
ROM[0x7FDC:0x7FDE] = b'\xFF\xFF'
ROM[0x7FDE:0x7FE0] = b'\x00\x00'

VEC = [
    (0x7FE4, 'stub'),   # COP
    (0x7FE6, 'stub'),   # BRK
    (0x7FE8, 'stub'),   # ABT
    (0x7FEA, 'stub'),   # NMI（原生）
    (0x7FEC, 'stub'),   # 未用
    (0x7FEE, 'stub'),   # IRQ（原生）
    (0x7FF4, 'stub'),   # COP（仿真）
    (0x7FF8, 'stub'),   # ABT（仿真）
    (0x7FFA, 'stub'),   # NMI（仿真）
    (0x7FFC, None),     # RESET ⇒ 0x8000
    (0x7FFE, 'stub'),   # IRQ/BRK（仿真）
]
for a, name in VEC:
    t = 0x8000 if name is None else ADDR[name]
    ROM[a] = t & 0xFF
    ROM[a + 1] = (t >> 8) & 0xFF


if __name__ == '__main__':
    if '--out' in sys.argv:
        out = sys.argv[sys.argv.index('--out') + 1]
        open(out, 'wb').write(bytes(ROM))
        print('wrote %s (%d bytes, 代码 %d 字节, 名字表 %d 字)'
              % (out, len(ROM), len(CODE), len(tm) // 2))
    elif '--rom' in sys.argv:
        sys.stdout.buffer.write(bytes(ROM))
    else:
        print('usage: sfcdemo.py --out <rom> | --rom')
