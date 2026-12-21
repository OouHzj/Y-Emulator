#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""nesdemo.py —— 第 125 轮：**自显示演示 ROM**（NES / 6502 + RP2C02）。

为什么需要它（第 124 轮的发现）：
  `gba/hmds-nesppu.nes` 是**考卷夹具**——场景由 C++ 考卷代码直接写 PPU 寄存器/VRAM 构造，
  ROM 自己没有初始化显示的代码。`--play` 跑它几乎全黑（实测非黑像素 0.2%）。
  本 ROM 则全部初始化都从 ROM 代码经总线写 PPU 寄存器完成。

画面内容：背景名表用 3 种"实色图块"（像素值 1/2/3）按 (x+y)%3 交替铺满，属性表按
  32×32 块给 4 个调色板之一 ⇒ 屏上最多 12 种颜色；主循环每帧在 VBlank 里把水平滚动 +1。
  非黑 100%、颜色 ≥ 6、单色占比很低 —— 三条都远强于"刷一屏纯色"的糊弄式通过。

依赖的 NES 硬件行为（都在 src/core/nes.cpp 里确认过）：
  · PPU 用完整的 loopy t/v 模型：$2005 写两次（X，再 Y）、$2006 写两次，`w` 标志自动翻转；
    `v = t` 发生在预渲染行 dot 257，所以**每帧在 VBlank 里重写滚动值**是标准做法。
  · $2002 的读会清零 VBlank 标志 ⇒ `bit $2002 / bpl` 一圈就是"等到下一帧的 VBlank"。
  · ppuCtrl($2000)=0 ⇒ 背景图样表在 $0000；ppuMask($2001)=$0A ⇒ 开背景 + 不裁左侧 8 像素。

用法:
  python tools/nesdemo.py --out gba/hmds-nesdemo.nes
"""
import sys

PRG_BASE = 0xC000          # 16KB PRG 映射到 $C000-$FFFF
PRG_SIZE = 0x4000
PAL_ADDR = PRG_BASE + 0x1000     # 调色板表在 PRG 内的固定地址
NT_ADDR = PAL_ADDR + 32          # 名表 + 属性表紧随其后

CODE = bytearray()
LABELS = {}
BRANCHES = []              # (位移字节偏移, 标签, 指令地址)
JUMPS = []                 # (操作数偏移, 标签)


def emit(*bs):
    for b in bs:
        CODE.append(b & 0xFF)


def here():
    return PRG_BASE + len(CODE)


def label(name):
    LABELS[name] = here()


def br(op, name):
    addr = here()
    emit(op, 0)
    BRANCHES.append((len(CODE) - 1, name, addr))


def jmp(name):
    emit(0x4C, 0, 0)
    JUMPS.append((len(CODE) - 2, name))


# ---------------- 6502 汇编助手（只留本 ROM 用到的） ----------------
def sei():         emit(0x78)
def cld():         emit(0xD8)
def txs():         emit(0x9A)
def inx():         emit(0xE8)
def iny():         emit(0xC8)
def dex():         emit(0xCA)
def rti_():        emit(0x40)
def lda_i(v):      emit(0xA9, v)
def ldx_i(v):      emit(0xA2, v)
def ldy_i(v):      emit(0xA0, v)
def lda_zp(a):     emit(0xA5, a)
def sta_zp(a):     emit(0x85, a)
def inc_zp(a):     emit(0xE6, a)
def inc_abs(a):    emit(0xEE, a & 0xFF, (a >> 8) & 0xFF)
def lda_abs_x(a):  emit(0xBD, a & 0xFF, (a >> 8) & 0xFF)
def lda_ind_y(a):  emit(0xB1, a)
def sta_abs(a):    emit(0x8D, a & 0xFF, (a >> 8) & 0xFF)
def stx_abs(a):    emit(0x8E, a & 0xFF, (a >> 8) & 0xFF)
def cpx_i(v):      emit(0xE0, v)
def bit_abs(a):    emit(0x2C, a & 0xFF, (a >> 8) & 0xFF)


# ================= 代码 =================
label('reset')
sei()
cld()
ldx_i(0xFF)
txs()
inx()                              # X = 0
stx_abs(0x2000)                    # ppuCtrl = 0（NMI 关；背景图样表 $0000）
stx_abs(0x2001)                    # ppuMask = 0（先关渲染）
stx_abs(0x2005)                    # 滚动清零
stx_abs(0x2005)
stx_abs(0x2006)                    # 地址清零
stx_abs(0x2006)

# 等两个 VBlank（PPU 上电稳定的常规要求）
label('w1')
bit_abs(0x2002)
br(0x10, 'w1')                     # BPL
label('w2')
bit_abs(0x2002)
br(0x10, 'w2')

# ---- 上传调色板 32 字节 ----
lda_i(0x3F)
sta_abs(0x2006)
lda_i(0x00)
sta_abs(0x2006)
ldx_i(0x00)
label('pl')
lda_abs_x(PAL_ADDR)
sta_abs(0x2007)
inx()
cpx_i(0x20)
br(0xD0, 'pl')                     # BNE

# ---- 上传名表 + 属性表：960 + 64 = 1024 字节 ----
# ★ 第 125 轮踩过的坑：**必须先写 $2006 = $2000**。当时漏了这一对写，
#   于是 1024 字节从调色板末尾 $3F20 起一路自增、跨过 $3FFF 回卷到 CHR $0000，
#   把图案表覆盖成了名字表数据，屏幕上是"对角虚线"，而名字表其实是空的。
#   现象和"渲染错"一模一样，只有 `--play-debug` 打出 palRam/vram/chr 才定得下案。
lda_i(0x20)
sta_abs(0x2006)                    # 地址高字节 = $20
lda_i(0x00)
sta_abs(0x2006)                    # 低字节 = $00 ⇒ v = $2000
lda_i(NT_ADDR & 0xFF)
sta_zp(0x00)
lda_i((NT_ADDR >> 8) & 0xFF)
sta_zp(0x01)
ldy_i(0x00)
ldx_i(0x04)                        # 4 × 256 = 1024
label('pg')
lda_ind_y(0x00)
sta_abs(0x2007)
iny()
br(0xD0, 'pg')                     # 内层：Y 走完 256
inc_zp(0x01)                       # 换下一页
dex()
br(0xD0, 'pg')                     # 外层：4 页

# ---- 复位滚动、开渲染 ----
lda_i(0x00)
sta_abs(0x2005)
sta_abs(0x2005)
sta_abs(0x2006)
sta_abs(0x2006)
sta_zp(0x10)                       # 滚动变量 = 0
lda_i(0x0A)                        # 开背景 + 左侧 8 像素不裁
sta_abs(0x2001)

# ---- 主循环：每帧 VBlank 里更新水平滚动 ----
label('main')
bit_abs(0x2002)
br(0x10, 'main')                   # 等 VBlank（这次读已经把标志清掉了）
lda_zp(0x10)
sta_abs(0x2005)                    # X 滚动
lda_i(0x00)
sta_abs(0x2005)                    # Y 滚动 = 0
sta_abs(0x2006)                    # 地址回 $0000（两次写复位 w）
sta_abs(0x2006)
inc_zp(0x10)
jmp('main')

label('stub')
rti_()

# ---- 回填 ----
for off, name, instr_addr in BRANCHES:
    rel = LABELS[name] - (instr_addr + 2)
    assert -128 <= rel <= 127, '分支超界 %s: %d' % (name, rel)
    CODE[off] = rel & 0xFF
for off, name in JUMPS:
    t = LABELS[name]
    CODE[off] = t & 0xFF
    CODE[off + 1] = (t >> 8) & 0xFF

# ================= 数据 =================
# 调色板：$3F00 通用底色 + 4 个背景调色板（各 3 色）+ 4 个精灵调色板（占位）
PALETTE = [
    0x0F,                                      # $3F00 通用背景 = 黑
    0x16, 0x2A, 0x12,                          # 背景板 0：红 / 绿 / 蓝
    0x0F, 0x27, 0x30, 0x11,                    # 背景板 1：黑 / 橙 / 白 / 青
    0x0F, 0x18, 0x21, 0x14,                    # 背景板 2：黑 / 黄 / 浅蓝 / 粉
    0x0F, 0x30, 0x16, 0x2A,                    # 背景板 3：黑 / 白 / 红 / 绿
    0x0F, 0x0F, 0x0F, 0x0F,                    # 精灵板（未用）
    0x0F, 0x0F, 0x0F, 0x0F,
    0x0F, 0x0F, 0x0F, 0x0F,
    0x0F, 0x0F, 0x0F, 0x0F,
]
assert len(PALETTE) == 32

# 名表：tile = (x+y)%3（对应像素值 1/2/3 的三种实色图块）
NT = bytearray()
for y in range(30):
    for x in range(32):
        NT.append((x + y) % 3)
# 属性表：32×32 块给一个调色板号（四象限同色 ⇒ p*0x55）
ATTR = bytearray()
for by in range(8):
    for bx in range(8):
        ATTR.append(((bx + by) & 3) * 0x55)
assert len(NT) == 960 and len(ATTR) == 64

# CHR：tile0 = 全像素 1、tile1 = 全像素 2、tile2 = 全像素 3
CHR = bytearray(0x2000)
CHR[0x00:0x08] = b'\xFF' * 8       # tile0 平面0
CHR[0x08:0x10] = b'\x00' * 8       # tile0 平面1
CHR[0x10:0x18] = b'\x00' * 8       # tile1 平面0
CHR[0x18:0x20] = b'\xFF' * 8       # tile1 平面1
CHR[0x20:0x28] = b'\xFF' * 8       # tile2 平面0
CHR[0x28:0x30] = b'\xFF' * 8       # tile2 平面1

# ================= 组装 =================
PRG = bytearray(PRG_SIZE)
PRG[0:len(CODE)] = CODE
PRG[0x1000:0x1000 + 32] = bytes(PALETTE)
PRG[0x1020:0x1020 + 960] = NT
PRG[0x13E0:0x13E0 + 64] = ATTR
PRG[0x3FFA] = LABELS['stub'] & 0xFF                      # NMI
PRG[0x3FFB] = (LABELS['stub'] >> 8) & 0xFF
PRG[0x3FFC] = LABELS['reset'] & 0xFF                     # RESET
PRG[0x3FFD] = (LABELS['reset'] >> 8) & 0xFF
PRG[0x3FFE] = LABELS['stub'] & 0xFF                      # IRQ/BRK
PRG[0x3FFF] = (LABELS['stub'] >> 8) & 0xFF

HDR = b'NES\x1a' + bytes([1, 1, 0, 0]) + bytes(8)        # 16KB PRG + 8KB CHR，mapper 0


if __name__ == '__main__':
    if '--out' in sys.argv:
        out = sys.argv[sys.argv.index('--out') + 1]
        open(out, 'wb').write(HDR + bytes(PRG) + bytes(CHR))
        print('wrote %s (%d bytes, 代码 %d 字节)' % (out, 16 + len(PRG) + len(CHR), len(CODE)))
    elif '--rom' in sys.argv:
        sys.stdout.buffer.write(HDR + bytes(PRG) + bytes(CHR))
    else:
        print('usage: nesdemo.py --out <rom> | --rom')
