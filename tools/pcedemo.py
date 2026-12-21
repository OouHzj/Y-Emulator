#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""pcedemo.py —— 第 125 轮：PCE（PC Engine / TurboGrafx-16）**自显示演示 ROM** 生成器。

背景（第 124 轮结论）：gba/hmds-pce.bin 是"考卷夹具"——VDC/VCE 场景由 C++ 考卷代码直接
注入，ROM 自己没有任何初始化显示的代码，所以 `--play` 跑它必然全黑（非黑像素 0.00%）。
本脚本生成的是**真 ROM**：复位后自己把 VDC/VCE/VRAM 配好，整屏出图，并跑确定性动画。

产物：HuCard 卡带镜像（默认 16KB = 2 bank），复位向量在镜像末尾（$FFFE/$FFFF → $E000），
程序整段放在最后一个 bank（物理 $2000-$3FFF = 逻辑 $E000-$FFFF）。

程序流程（全部按真机 VDC/VCE 语义写）：
  1. 入口：SEI/CLD/TXS，TAM 设 MPR0=$FF（硬件页：VDC/VCE/PSG）、MPR1=$F8（RAM）、
     MPR7=本 bank（程序自身）。
  2. VDC 初始化（ST0/ST1/ST2 = HuC6280 的 VDC 寄存器访问指令）：
     CR=0（初始化期间关显示）、MWR=64x32、RCR=0、HSR/HDR/VPR/VDW/VCR（256x224 显示窗）、
     BXR/BYR=0、SATB 基址、DCR=0（DMA 关）。
  3. VRAM 上传：MAWR=$0800（字节 $1000）起 8 个 8x8 4bpp 图块（每个 32 字节 = 16 字）。
  4. VRAM 上传：BAT（背景属性表，VRAM 字地址 0 起，64 列 × 32 行 = 2048 条目 = 4KB）。
     条目格式（本核渲染路径同真机）：bit0-11=图块号、bit12-14=调色板组。
  5. VCE 调色板：$0402/$0405 定色号、$0403/$0404 写 9bit 色（bit0-2=R、3-5=G、6-8=B），
     共 8 组 × 3 色 = 24 色 + 背景色。
  6. 初始化后软件延时 ≈2.8 帧（本核没有 VDC 状态寄存器读通路，无法轮询 VBlank，故用固定
     循环；真机上同样安全），再写 CR=bit6（BG 使能，SPR 保持关）。
  7. 主循环（确定性）：每步 ~2 万周期 → BXR/BYR 递增（水平/垂直滚动）、改写 BAT[0] 的图块号。

★ 本文件内置"协同模型" VdcModel：emit 每条 ST0/ST1/ST2 时**按 src/core/pce.cpp 的
  VdcWrite 语义**同步更新一份 VRAM/寄存器镜像（含 MAWR 自动递增、ST1/ST2 的读改写），
  所以 `--preview` 画出来的图 = 本核（若补上 VCE 写通路）应当显示的画面，而不是另写一套渲染。

用法：
  python tools/pcedemo.py --out gba/hmds-pcedemo.bin
  python tools/pcedemo.py --out gba/hmds-pcedemo.bin --preview shots/r125_pce_expected.bmp
  python tools/pcedemo.py --diag16m C:/tmp/diag.bin     # 诊断镜像（核 bug 取证用，见报告）
  python tools/pcedemo.py --map                          # 只打印布局清单
"""
import struct
import sys

# ============================================================================
# 一、布局常量
# ============================================================================
BANK = 0x2000                  # HuCard bank = 8KB
ROM_BANKS = 2                  # 16KB 卡带
ROM_SIZE = BANK * ROM_BANKS
PROG_PHYS = BANK * (ROM_BANKS - 1)   # 0x2000：程序所在物理偏移（最后一个 bank）
PROG_LOG = 0xE000              # 复位后最后一个 bank 映射到逻辑 $E000-$FFFF
LAST_BANK = ROM_BANKS - 1      # TAM #$80 要写的 bank 号
VECTOR_LOG = 0xFFFE            # 复位向量（真机从卡带最后一个 bank 的末尾取）

BAT_W = 64                     # BAT 每行条目数（本核渲染路径固定 64；真机由 MWR 决定）
BAT_H = 32                     # BAT 行数（MWR 的 BATH 码 = 32）
BAT_BYTES = BAT_W * BAT_H * 2  # 4096 字节 = 4KB（VRAM $0000-$0FFF）
TILE_BASE_WORD = BAT_BYTES // 2       # 0x0800：图块区字地址（字节 $1000）
TILE_BASE_TILE = TILE_BASE_WORD // 16  # 128：图块号基址（tile*32 字节）
NTILES = 8
NCOLORS = 8                    # 调色板组数（每组 16 色，本 ROM 只用 0/1/4/5 号色）
SCRATCH_WORD = 0x3FFF          # 换"高字节"时的垃圾桶字地址（VRAM 最后一个字，真机 64KB 内）

TABLE_ADDR = 0xEF00            # BAT 列模板表（本 bank 内的固定地址，便于直接 LDA abs,X）
TABLE_OFF = TABLE_ADDR - PROG_LOG

# VDC 寄存器号（真机编号）
VDC_MAWR, VDC_MARR, VDC_VRR = 0x00, 0x01, 0x02
VDC_CR, VDC_RCR = 0x05, 0x06
VDC_BXR, VDC_BYR, VDC_MWR = 0x07, 0x08, 0x09
VDC_HSR, VDC_HDR, VDC_VPR, VDC_VDW, VDC_VCR = 0x0A, 0x0B, 0x0C, 0x0D, 0x0E
VDC_DCR, VDC_SATB = 0x0F, 0x13
# ★ 第 125 轮修正：真机 VCE 端口是 $0400/$0401 = 色号（12 位，自增）、$0402/$0403 = 9bit 颜色数据。
#   原表把 $0402/$0405 当色号、$0403/$0404 当数据（错位 2），核按真机补上写通路后两边就对不上了。
VCE_ADDR_LO, VCE_DATA_LO, VCE_DATA_HI, VCE_ADDR_HI = 0x0400, 0x0402, 0x0403, 0x0401

# ============================================================================
# 二、图案 / 调色板数据
# ============================================================================
# 图块像素索引只用 0/1/4/5 —— 即只用到位平面 0 与 2。原因（本核 VRAM 写通路决定，见报告）：
# 每个 VRAM 字 = (高字节<<8)|低字节，而本核 ST1/ST2 一次写整字且"另一字节保持上次值"，
# 所以一批字只有**高字节恒定**时才能纯用 ST1 顺序写。位平面 1/3 落在奇数地址（高字节），
# 只画平面 0/2 ⇒ 图块区所有字高字节都是 0，128 个字一条 ST1 流水写完。
# 颜色丰富度改由"每组 BAT 行用不同调色板"提供：8 组 × 3 色 = 24 色。
def shape_px(shape, x, y):
    """8 种 8x8 图案，返回像素索引（1=亮 / 4=中 / 5=淡）。"""
    if shape == 0:
        return 1                       # 实心亮
    if shape == 1:
        return 4                       # 实心中
    if shape == 2:
        return 5                       # 实心淡
    if shape == 3:
        return 1 if ((x + y) & 1) == 0 else 4     # 棋盘
    if shape == 4:
        return 1 if (y & 1) == 0 else 4           # 横条
    if shape == 5:
        return 1 if (x & 1) == 0 else 4           # 竖条
    if shape == 6:
        return 1 if (x in (0, 7) or y in (0, 7)) else 4   # 方框
    return 5 if (abs(x - 3.5) + abs(y - 3.5) <= 2.5) else 1   # 菱形


def tile_bytes(shape):
    """一个图块 = 8 行 × 4 字节（位平面 0-3，每行 4 字节），共 32 字节。"""
    out = bytearray()
    for y in range(8):
        planes = [0, 0, 0, 0]
        for x in range(8):
            v = shape_px(shape, x, y)
            m = 1 << (7 - x)           # 本核/真机都是"最左像素 = 位 7"
            for k in range(4):
                if v & (1 << k):
                    planes[k] |= m
        out += bytes(planes)
    return out


def tile_words(shape):
    """按 VRAM 字顺序（每行先 (平面0,平面1) 再 (平面2,平面3)）给出 16 个字。"""
    tb = tile_bytes(shape)
    ws = []
    for r in range(8):
        ws.append(tb[r * 4] | (tb[r * 4 + 1] << 8))
        ws.append(tb[r * 4 + 2] | (tb[r * 4 + 3] << 8))
    return ws


def bat_table(row=0):
    """BAT 列模板：第 r 行第 c 列用第 ((c + r) & 7) 号图案 → 8 种纹理沿对角线错开。"""
    return [TILE_BASE_TILE + ((c + row) & 7) for c in range(BAT_W)]


# 8 组调色板 × 3 色：每组一个色相，亮 / 中 / 淡三档。9bit = R | G<<3 | B<<6
HUES = [
    ("红", 0x007, 0x004, 0x127),
    ("橙", 0x01F, 0x014, 0x0EF),
    ("黄", 0x03F, 0x024, 0x13F),
    ("绿", 0x038, 0x020, 0x13C),
    ("青", 0x1F8, 0x120, 0x1FC),
    ("蓝", 0x1C0, 0x100, 0x1E4),
    ("紫", 0x1C7, 0x104, 0x1E7),
    ("白", 0x1FF, 0x0DB, 0x16D),
]
BACKDROP = 0x001               # VCE[0] = 背景色（深蓝，图案全不透明所以实际看不到）


def palette_entries():
    """返回 [(色号, 9bit 色)]：0 号 = 背景，其余 = 每组 1/4/5 号色。"""
    out = [(0, BACKDROP)]
    for p, (_name, c1, c4, c5) in enumerate(HUES):
        out.append((p * 16 + 1, c1))
        out.append((p * 16 + 4, c4))
        out.append((p * 16 + 5, c5))
    return out


# ============================================================================
# 三、协同模型：镜像 src/core/pce.cpp 的 VDC 写通路 + VCE 调色板 + BG 渲染
# ============================================================================
class VdcModel:
    def __init__(self):
        self.vram = bytearray(0x10000)     # 64KB（真机也是 64KB）
        self.reg = [0] * 32
        self.vce = bytearray(0x200)        # 512 色 × 2 字节
        self.sel = 0
        self.writes = 0                    # 统计 VRR 写入次数（报告用）
        # 本核在 VdcWrite 里把滚动/使能缓存成 bgX/bgY/bgEnabled，这里同样保存一份
        self.bgx = 0
        self.bgy = 0
        self.bgen = False

    # --- 与 pce.cpp VdcWrite 完全同构 ---
    def write_reg(self, reg, v):
        reg &= 0x1F
        self.reg[reg] = v & 0xFFFF
        if reg == VDC_VRR:                 # 写 $02 = 往 MAWR 指向的字写数据并自动递增
            a = self.reg[VDC_MAWR] * 2
            if a + 1 < len(self.vram):
                self.vram[a] = v & 0xFF
                self.vram[a + 1] = (v >> 8) & 0xFF
                self.writes += 1
            self.reg[VDC_MAWR] = (self.reg[VDC_MAWR] + 1) & 0x7FFF

    def st0(self, n):                      # ST0 #n：选 VDC 寄存器号
        self.sel = n & 0x1F

    def st1(self, a):                      # ST1：写低字节（读改写）
        self.write_reg(self.sel, (self.reg[self.sel] & 0xFF00) | (a & 0xFF))

    def st2(self, a):                      # ST2：写高字节（读改写）
        self.write_reg(self.sel, (self.reg[self.sel] & 0x00FF) | ((a & 0xFF) << 8))

    # --- VCE：真机 $0402/$0405 定色号、$0403/$0404 写色（本核没有这条通路）---
    def vce_set(self, idx, c9):
        self.vce[(idx & 0x1FF) * 2] = c9 & 0xFF
        self.vce[(idx & 0x1FF) * 2 + 1] = (c9 >> 8) & 1

    def vce_color(self, idx):
        """与 pce.cpp VceColor 同构：9bit → RGB565。"""
        v = self.vce[(idx & 0x1FF) * 2] | (self.vce[(idx & 0x1FF) * 2 + 1] << 8)
        v &= 0x1FF
        r, g, b = v & 7, (v >> 3) & 7, (v >> 6) & 7
        r = (r << 2) | (r >> 1)
        g = (g << 3) | (g << 1) | (g >> 1)
        b = (b << 2) | (b >> 1)
        return (r << 11) | (g << 5) | b

    def render(self, bgx=None, bgy=None, w=256, h=224):
        """与 pce.cpp RenderLine 同构（BG 层；SPR 关）。返回 RGB565 行列表。"""
        if bgx is None:
            bgx = self.bgx
        if bgy is None:
            bgy = self.bgy
        back = self.vce_color(0)
        fb = []
        for y in range(h):
            row = [back] * w
            if self.bgen:
                sy = (y + bgy) & 0x1FF
                for x in range(w):
                    sx = (x + bgx) & 0x1FF
                    ne = ((sy >> 3) * 64 + (sx >> 3)) * 2
                    if ne + 1 >= len(self.vram):
                        continue
                    e = self.vram[ne] | (self.vram[ne + 1] << 8)
                    tile, pal = e & 0xFFF, (e >> 12) & 7
                    fx, fy = sx & 7, sy & 7
                    ta = tile * 32 + fy * 4
                    if ta + 4 > len(self.vram):
                        continue
                    m0 = 1 << (7 - fx)
                    idx = ((1 if self.vram[ta] & m0 else 0)
                           | (2 if self.vram[ta + 1] & m0 else 0)
                           | (4 if self.vram[ta + 2] & m0 else 0)
                           | (8 if self.vram[ta + 3] & m0 else 0))
                    if idx:
                        row[x] = self.vce_color(pal * 16 + idx)
            fb.append(row)
        return fb

    # 渲染用的滚动/使能（本核在 VdcWrite 里把它们缓存成 bgX/bgY/bgEnabled）
    def sync_scroll(self):
        """把寄存器文件里的滚动值同步成"本核缓存"（$08→bgX、$09→bgY，注意本核是错位映射）。"""
        self.bgx = self.reg[0x08] & 0x1FF
        self.bgy = self.reg[0x09] & 0x1FF
        self.bgen = bool(self.reg[VDC_CR] & 0x40)


# ============================================================================
# 四、汇编器（只用本核 RunCycles 已实现的 HuC6280/65C02 指令）
# ============================================================================
class Asm:
    def __init__(self, base, model):
        self.base = base
        self.buf = bytearray()
        self.m = model
        self.a = 0

    def pc(self):
        return self.base + len(self.buf)

    def raw(self, *bs):
        self.buf.extend(bytes(bs))

    # ---- 数据传送 ----
    def lda_i(self, v):
        self.a = v & 0xFF
        self.raw(0xA9, self.a)

    def lda_absx(self, a):
        self.a = None                    # 运行期才知道
        self.raw(0xBD, a & 0xFF, (a >> 8) & 0xFF)

    def ldx_i(self, v):
        self.raw(0xA2, v & 0xFF)

    def ldy_i(self, v):
        self.raw(0xA0, v & 0xFF)

    def sta_abs(self, a):
        self.raw(0x8D, a & 0xFF, (a >> 8) & 0xFF)

    def tax(self):
        self.raw(0xAA)
    def txa(self):
        self.raw(0x8A)
    def inx(self):
        self.raw(0xE8)
    def iny(self):
        self.raw(0xC8)
    def dey(self):
        self.raw(0x88)
    def clc(self):
        self.raw(0x18)
    def adc_i(self, v):
        self.raw(0x69, v & 0xFF)
    def cmp_i(self, v):
        self.raw(0xC9, v & 0xFF)
    def and_i(self, v):
        self.raw(0x29, v & 0xFF)
    def ora_i(self, v):
        self.raw(0x09, v & 0xFF)
    def tam(self, mask):
        self.raw(0x53, mask)
    def jmp(self, a):
        self.raw(0x4C, a & 0xFF, (a >> 8) & 0xFF)

    def branch(self, op, target):
        off = target - (self.pc() + 2)
        assert -128 <= off <= 127, "分支超出范围：%d" % off
        self.raw(op, off & 0xFF)

    # ---- VDC：ST0 选号 / ST1 低 / ST2 高（真机 HuC6280 指令，本核 RunCycles 已实现）----
    def st0(self, n):
        self.raw(0x03, n & 0x1F)
        self.m.st0(n)

    def st1(self, v=None):
        self.raw(0x13)
        if v is not None:
            self.m.st1(v)

    def st2(self, v=None):
        self.raw(0x23)
        if v is not None:
            self.m.st2(v)


def vdc_reg(a, reg, val):
    """写一个 16bit VDC 寄存器（★ 不能用于 $02 VRR——那会真的写 VRAM）。"""
    assert (reg & 0x1F) != VDC_VRR, "vdc_reg 不能用于 $02"
    a.st0(reg)
    a.lda_i(val & 0xFF)
    a.st1(val & 0xFF)
    a.lda_i((val >> 8) & 0xFF)
    a.st2((val >> 8) & 0xFF)


def set_mawr(a, word):
    """MAWR = VRAM 字地址（$00 的 ST1/ST2 不触发 VRAM 写，是纯寄存器写）。"""
    a.st0(VDC_MAWR)
    a.lda_i(word & 0xFF)
    a.st1(word & 0xFF)
    a.lda_i((word >> 8) & 0xFF)
    a.st2((word >> 8) & 0xFF)


def vce_set(a, idx, c9):
    """真机 VCE 写色协议：$0402 色号低 8 位 → $0405 色号 bit8 → $0403 色低 → $0404 色高。"""
    a.lda_i(idx & 0xFF)
    a.sta_abs(VCE_ADDR_LO)
    a.lda_i((c9 >> 0) & 0xFF)
    a.sta_abs(VCE_DATA_LO)
    a.lda_i((c9 >> 8) & 0x01)
    a.sta_abs(VCE_DATA_HI)
    a.m.vce_set(idx, c9)


def delay_loop(a, outer, inner=256):
    """固定延时：outer × inner × ~5 周期（A/Y 会被破坏，X 保留）。outer 取 1-255。"""
    assert 1 <= outer <= 255, "延时外层次数须为 1-255"
    a.lda_i(0)
    o = a.pc()
    a.ldy_i(0)
    i = a.pc()
    a.dey()
    a.branch(0xD0, i)                # BNE 内层
    a.clc()
    a.adc_i(1)
    a.cmp_i(outer & 0xFF)
    a.branch(0xD0, o)                # BNE 外层


# ============================================================================
# 五、生成程序
# ============================================================================
def build():
    m = VdcModel()
    a = Asm(PROG_LOG, m)
    marks = {}

    # ---------- 1) 复位入口 ----------
    a.raw(0x78)                      # SEI（本核未实现 ⇒ 2 周期空转；真机屏蔽 IRQ）
    a.raw(0xD8)                      # CLD
    a.ldx_i(0xFF)
    a.raw(0x9A)                      # TXS
    a.lda_i(0xFF); a.tam(0x01)       # MPR0 = $FF → $0000-1FFF = 硬件页（VDC/VCE/PSG）
    a.lda_i(0xF8); a.tam(0x02)       # MPR1 = $F8 → $2000-3FFF = 8KB RAM
    a.lda_i(LAST_BANK); a.tam(0x80)  # MPR7 = 本 bank → $E000-FFFF = 程序自身
    marks['entry'] = PROG_LOG

    # ---------- 2) VDC 寄存器（先关显示再配） ----------
    vdc_reg(a, VDC_CR, 0x0000)       # CR：BG/SPR 全关（初始化期间）
    vdc_reg(a, VDC_MWR, 0x0001)      # MWR：BAT 64 列 × 32 行
    vdc_reg(a, VDC_RCR, 0x0000)      # RCR：不用光栅中断
    vdc_reg(a, VDC_HSR, 0x0202)      # HSR：HSW=2、HDS=2
    vdc_reg(a, VDC_HDR, 0x0303)      # HDR：HDW=3、HDE=3（256 点显示窗）
    vdc_reg(a, VDC_VPR, 0x0202)      # VPR：VSW=2、VDS=2
    vdc_reg(a, VDC_VDW, 0x00DF)      # VDW：224 行有效显示
    vdc_reg(a, VDC_VCR, 0x0003)      # VCR：垂直显示结束
    vdc_reg(a, VDC_BXR, 0x0000)      # BXR：水平滚动 = 0
    vdc_reg(a, VDC_BYR, 0x0000)      # BYR：垂直滚动 = 0
    vdc_reg(a, VDC_SATB, 0x1F00)     # SATB：精灵属性表基址（字地址，SPR 关，仅占位）
    vdc_reg(a, VDC_DCR, 0x0000)      # DCR：DMA 关
    marks['vdc_regs'] = a.pc()

    # ---------- 3) VRAM 图块：MAWR=$0800，8 个图块 × 16 字，高字节恒 0 → 纯 ST1 ----------
    set_mawr(a, TILE_BASE_WORD)
    a.st0(VDC_VRR)
    for t in range(NTILES):
        for w in tile_words(t):
            assert (w >> 8) == 0, "图块字高字节必须为 0（只画位平面 0/2）"
            a.lda_i(w & 0xFF)
            a.st1(w & 0xFF)
    marks['tiles'] = a.pc()

    # ---------- 4) VRAM BAT：64 列 × 32 行，每行换一个调色板组 ----------
    for r in range(BAT_H):
        pal = r % NCOLORS
        # 换"高字节"：ST2 会往当前 MAWR 写一个 (新高字节<<8)|旧低字节 的字并递增，
        # 这个字落在本行第一个条目上，随后重设 MAWR 再写一遍即可覆盖（真机同理）。
        a.st0(VDC_VRR)
        a.lda_i(pal << 4)
        a.st2(pal << 4)
        set_mawr(a, r * BAT_W)
        a.st0(VDC_VRR)
        a.ldx_i(0)
        lp = a.pc()
        a.lda_absx(TABLE_ADDR + r * BAT_W)   # 本行的列模板（64 字节）
        a.st1()
        a.inx()
        a.txa()
        a.cmp_i(BAT_W)
        a.branch(0xD0, lp)
        for c in range(BAT_W):       # 模型补上这 64 次写（代码是循环，值来自表）
            m.st1(bat_table(r)[c])
    marks['bat'] = a.pc()

    # ---------- 5) VCE 调色板 ----------
    a.lda_i(0x00)
    a.sta_abs(VCE_ADDR_HI)           # 色号 bit8 = 0（本 ROM 只用 0-31 号色）
    for idx, c9 in palette_entries():
        vce_set(a, idx, c9)
    # ★ 本核 IO 解码用 p & 0x3FF：写 $0402-$0405 会顺带落到 ioPorts[2..5]（= MPR2..5），
    #   而 $0400 会落到 MPR0。本 ROM 不写 $0400，并在调色板写完后恢复一次 MPR0。
    a.lda_i(0xFF); a.tam(0x01)
    marks['palette'] = a.pc()

    # ---------- 6) 初始化延时（≈2.7 帧）后开 BG ----------
    delay_loop(a, 255)
    vdc_reg(a, VDC_CR, 0x0040)       # CR bit6 = BG 使能（bit7 = SPR，保持关）
    marks['cr_on'] = a.pc()

    # ---------- 7) 主循环：确定性动画 ----------
    # 先让 VRR 的"高字节状态"归零，之后 BAT[0] 的改写只用 ST1。
    set_mawr(a, SCRATCH_WORD)
    a.st0(VDC_VRR)
    a.lda_i(0x00)
    a.st2(0x00)
    a.ldx_i(0)                       # X = 动画计数器（无 RAM 依赖，纯寄存器）
    marks['main'] = a.pc()
    loop = a.pc()
    delay_loop(a, 16)                # 每步 ≈2 万周期
    set_mawr(a, 0)                   # BAT[0] = 屏幕左上角那个 8x8 格
    a.st0(VDC_VRR)
    a.txa()
    a.and_i(0x07)
    a.ora_i(TILE_BASE_TILE)          # 图块号 = 128 + (X & 7)
    a.st1(0x80)                      # 模型按 X=0 记一次（预览取初始帧）
    a.st0(VDC_BXR)                   # 真机：水平滚动
    a.txa()
    a.st1(0x00)
    a.st0(VDC_BYR)                   # 真机：垂直滚动；★本核把 $08 当 BXR ⇒ 本核里表现为水平滚动
    a.txa()
    a.st1(0x00)
    a.inx()
    a.branch(0xD0, loop)
    marks['end'] = a.pc()

    assert len(a.buf) <= TABLE_OFF, "代码超出本 bank 预留区（%d > %d）" % (len(a.buf), TABLE_OFF)
    return a, m, marks


def build_rom():
    a, m, marks = build()
    bank = bytearray(BANK)
    bank[0:len(a.buf)] = a.buf
    # BAT 列模板表：每行一份（8 种纹理按行错开 = 斜向纹理）
    for r in range(BAT_H):
        tbl = bytes(bat_table(r))
        off = TABLE_OFF + r * BAT_W
        bank[off:off + len(tbl)] = tbl
    # 复位向量（真机：卡带最后一个 bank 的 $FFFE/$FFFF）
    bank[BANK - 2] = PROG_LOG & 0xFF
    bank[BANK - 1] = (PROG_LOG >> 8) & 0xFF

    rom = bytearray(ROM_SIZE)
    rom[PROG_PHYS:PROG_PHYS + BANK] = bank
    # HuCard 头：标题 ASCII（$20 起 32 字节）。本核 LoadROM 从 $29 读 52 字节做 title。
    title = b'PCE R125 SELF-DISPLAY DEMO'
    rom[0x20:0x20 + len(title)] = title
    rom[0x20 + len(title):0x40] = b' ' * (0x40 - 0x20 - len(title))
    return bytes(rom), m, marks, a


def build_diag16m(rom16):
    """诊断镜像：把同一份 16KB 镜像垫到 16MB+，再在物理 $FF0000 放一段引导桩。

    为什么需要它：本核 Reset() 之后 pc=0 且 MPR0=$FF（硬件页），**从不读复位向量**，
    所以正常 ROM 一条指令都跑不起来。而 Rd() 里 "p < rom.size()" 的判断排在 IO 判断之前，
    因此把镜像撑到 >$FF0000 后，逻辑 $0000（MPR0=$FF）就能读到物理 $FF0000 的内容——
    用这个（非真机的）办法让 CPU 真正执行起来，才能验证"ROM 逻辑本身对不对"。
    """
    stub = bytes((
        0xA9, 0x00,        # LDA #$00
        0x53, 0x01,        # TAM #$01 → MPR0 = 0（$0000-1FFF = ROM bank0）
        0xA9, 0x01,        # LDA #$01
        0x53, 0x80,        # TAM #$80 → MPR7 = 1（$E000-FFFF = 物理 $2000 = 程序）
        0x4C, 0x00, 0xE0,  # JMP $E000
    ))
    img = bytearray(rom16)
    img += bytearray(0xFF0000 - len(img))
    img += stub
    img[0:len(stub)] = stub        # 镜像到物理 0：TAM 改 MPR0 之后取指要走这里
    return bytes(img)


# ============================================================================
# 六、预览渲染（= 本核渲染路径 + 本 ROM 的 VCE 调色板）
# ============================================================================
def write_bmp24(path, fb, w, h):
    rowsz = (w * 3 + 3) // 4 * 4
    data = bytearray()
    for y in range(h - 1, -1, -1):          # BMP 自下而上
        r = bytearray()
        for c565 in fb[y]:
            r5 = (c565 >> 11) & 31
            g6 = (c565 >> 5) & 63
            b5 = c565 & 31
            r += bytes((b5 * 255 // 31, g6 * 255 // 63, r5 * 255 // 31))
        r += b'\x00' * (rowsz - len(r))
        data += r
    hdr = b'BM' + struct.pack('<IHHI', 14 + 40 + len(data), 0, 0, 54)
    info = struct.pack('<IiiHHIIiiII', 40, w, h, 1, 24, 0, len(data), 2835, 2835, 0, 0)
    open(path, 'wb').write(hdr + info + bytes(data))


def print_map(m, marks):
    print('ROM 布局：%d bank × 8KB = %dKB；程序 bank %d（物理 $%04X = 逻辑 $%04X-$FFFF）'
          % (ROM_BANKS, ROM_SIZE // 1024, LAST_BANK, PROG_PHYS, PROG_LOG))
    print('复位向量 @$%04X = $%04X（真机从最后一个 bank 末尾取）' % (VECTOR_LOG, PROG_LOG))
    print('代码段：')
    for k in ('entry', 'vdc_regs', 'tiles', 'bat', 'palette', 'cr_on', 'main', 'end'):
        if k in marks:
            print('  %-9s $%04X' % (k, marks[k]))
    print('BAT 模板表 @$%04X（%d 行 × %d 字节 = %d 字节）' % (TABLE_ADDR, BAT_H, BAT_W, BAT_H * BAT_W))
    print('VRAM：BAT 字节 $0000-$%04X（%dx%d 条目）；图块字节 $%04X 起（图块号 %d-%d）'
          % (BAT_BYTES - 1, BAT_W, BAT_H, TILE_BASE_WORD * 2, TILE_BASE_TILE, TILE_BASE_TILE + NTILES - 1))
    print('VDC 寄存器：CR=$%04X MWR=$%04X HSR=$%04X HDR=$%04X VPR=$%04X VDW=$%04X VCR=$%04X BXR=$%04X BYR=$%04X SATB=$%04X'
          % (m.reg[VDC_CR], m.reg[VDC_MWR], m.reg[VDC_HSR], m.reg[VDC_HDR], m.reg[VDC_VPR],
             m.reg[VDC_VDW], m.reg[VDC_VCR], m.reg[VDC_BXR], m.reg[VDC_BYR], m.reg[VDC_SATB]))
    print('VCE 调色板：%d 个色号已写（背景 VCE[0]=$%03X）' % (len(palette_entries()), BACKDROP))
    for p, (name, c1, c4, c5) in enumerate(HUES):
        print('  组%d %s：色%2d=$%03X 色%2d=$%03X 色%2d=$%03X'
              % (p, name, p * 16 + 1, c1, p * 16 + 4, c4, p * 16 + 5, c5))
    print('VRAM 写入次数（模型统计）= %d 字' % m.writes)


def main(argv):
    out = 'gba/hmds-pcedemo.bin'
    preview = None
    diag = None
    only_map = False
    i = 0
    while i < len(argv):
        w = argv[i]
        if w == '--out' and i + 1 < len(argv):
            out = argv[i + 1]; i += 2
        elif w == '--preview' and i + 1 < len(argv):
            preview = argv[i + 1]; i += 2
        elif w == '--diag16m' and i + 1 < len(argv):
            diag = argv[i + 1]; i += 2
        elif w == '--map':
            only_map = True; i += 1
        else:
            print('未知参数：%s' % w); return 2

    rom, m, marks, a = build_rom()
    m.sync_scroll()
    print_map(m, marks)

    if only_map:
        return 0

    with open(out, 'wb') as f:
        f.write(rom)
    print('已写出 %s（%d 字节 = %dKB）' % (out, len(rom), len(rom) // 1024))

    if preview:
        fb = m.render(bgx=m.bgx, bgy=m.bgy)
        write_bmp24(preview, fb, 256, 224)
        print('已写出预览 %s（按本核渲染路径 + 本 ROM 调色板；256x224）' % preview)

    if diag:
        d = build_diag16m(rom)
        with open(diag, 'wb') as f:
            f.write(d)
        print('已写出诊断镜像 %s（%d 字节；引导桩 @物理 $FF0000）' % (diag, len(d)))
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
