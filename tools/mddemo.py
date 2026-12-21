#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""mddemo.py —— 第 125 轮：MD（Mega Drive / Genesis）**自显示演示 ROM** 生成器。

与 mdexam.py 同一风格：不依赖任何汇编器，直接手写 68000 大端机器码填 ROM 镜像。
与考卷 ROM 的根本区别：gba/hmds-md.bin 的画面是 C++ 考卷代码直接往 VDP 里塞出来的，
ROM 自己没有初始化显示 ⇒ `--play` 跑它必然黑屏。本 ROM 是**真 ROM**：显示、调色板、
图块、名字表、滚动全部由 ROM 代码经 68K 总线写 VDP 完成，所以 `--play` 能自己画出整屏。

★ 本 ROM 按 **src/core 的实际解码**写，不是照真机手册（本核与真机有 4 处差异，
  每条都在下面标注，见 md.cpp:104-135 / md_vdp.cpp:40-138）：

  1) 控制口/数据口的判据是 `port & 2`（真机是地址位 2 = $C00004）⇒ 本核控制口在
     **$C00006**（写 $C00004 会被当数据口）。本 ROM 用 数据=$C00000 / 控制=$C00006：
     这个组合在 "port&2" 与 "port&4" 两种判据下都成立，将来修核不必改 ROM。
  2) 数据口写入的**目标存储体**由 `(vdpCode>>2)&3` 选：00=VRAM、01=CRAM、10=VSRAM、
     11=HSRAM（真机是 6 位 CD5-CD0 编码，且 H 滚动表在 VRAM 里、没有独立 HSRAM）。
     本核的代码位来自第二字的 **bit5-4**（`(v>>2)&0xC`）⇒ 第二字要写
     0x0000(VRAM) / 0x0010(CRAM) / 0x0020(VSRAM) / 0x0030(HSRAM)。
  3) 自动递增寄存器 R15 **不生效**：数据写永远 +2（16 位一字）。本 ROM 只用 16 位写。
  4) 窗口判据是 `winRight = (R17 & 0x1F) * 16`，`x >= winRight` 走窗口平面 ⇒ **R17=0 会让
     整屏都走窗口平面**（真机 R17=0 = 不启用窗口）。本 ROM 设 **R17=0x1F ⇒ 496 > 320**，
     两种语义下都等于"不启用窗口"。
  另：CRAM 数组只有 0x40 字节（= 调色板 0/1 共 32 项），渲染时 `cram[c*2]` 对
     c>=32（调色板 2/3）会越界读到 vsram/hsram ⇒ 本 ROM **只用调色板 0 和 1**。

VDP 寄存器设置清单（写入顺序 = 代码顺序）：
  R00 = 0x04  模式寄存器 1（本核不读，按真机惯例）
  R01 = 0x44  bit6 = 显示使能（真机语义；本核不读，按惯例给上）
  R02 = 0x20  平面 A 名字表 = ((0x20 & 0x38)>>3) * 0x2000 = **0x8000**
  R03 = 0x0C  窗口名字表   = ((0x0C & 0x3E)>>1) * 0x2000 = **0xC000**（不用，但必须 != A/B 基址，
              否则 md_vdp.cpp:117 的"窗口按基址识别"会把 A 平面滚动清零）
  R04 = 0x05  平面 B 名字表 = (0x05 & 7) * 0x2000 = **0xA000**（不用，全 0 = 全透明）
  R05 = 0x78  精灵属性表   = (0x78 & 0x7F) * 0x200 = **0xF000**（全 0 ⇒ 0 号精灵在屏外并立即断链）
  R06 = 0x00  （本核不读）
  R07 = 0x00  背景色索引（本核不读——本核背景色固定取 CRAM[0]）
  R10 = 0x00  H 滚动模式（本核不读）
  R11 = 0x00  整行 H 滚动（本核不读）
  R12 = 0x81  **先关显示**：bit7+bit0 = H40(320 列)，bit6 = 0（显示关）
  R13 = 0x00  H 滚动表基址（本核不读——HSRAM 数组直接按地址索引）
  R15 = 0x02  自动递增（本核不生效，固定 +2）
  R16 = 0x00  平面尺寸：A=32x32、B=32x32（bit4-5=A，bit0-1=B）
  R17 = 0x1F  ★ winRight = 31*16 = 496 > 320 ⇒ 整屏都走平面 A（不启用窗口）
  R18 = 0x00  窗口纵向起点（不用）
  ……数据上传完……
  R12 = 0xC1  ★ **开显示**：bit7+bit0 = H40，bit6 = 1（dispOn）
             （md_vdp.cpp:42 h40 = (R12&0x81)==0x81；md_vdp.cpp:48 dispOn = R12&0x40）

VRAM 布局（64KB）：
  0x0000  图块表：16 个 8x8 4bpp 纯色块（tile k = 颜色索引 k 铺满；tile0 = 全透明）0x200 字节
  0x8000  平面 A 名字表：32x32 = 1024 项（2048 字节），16 色对角马赛克
  0xA000  平面 B（不用）      0xC000 窗口（不用）      0xF000 精灵表（不用）

CRAM（32 项，只用调色板 0/1）：[0]=深蓝背景，[1..8]=8 色，[17..24]=另 8 色 ⇒ 16 种
  视觉上明显不同的颜色；背景色只出现在"名字表透明格"（本 ROM 没有透明格）。

主循环（确定性动画）：延时一小段 → 写 HSRAM[0..1]（平面 A 水平滚动值，大端）
  → 滚动值 +1 并限幅 0..255（32x32 名字表宽 256px，正好无缝回绕）→ 循环。

用法:
  python tools/mddemo.py --out gba/hmds-mddemo.bin
  python tools/mddemo.py --out gba/hmds-mddemo-compat.bin --compat-core   # 诊断用，见下

★★ 第 125 轮实测：本核（build/hmds.exe 2026-11-01）跑**按规范写**的本 ROM 画不出平面 A，
  原因在核里，不在 ROM 里（证据见交付报告）：
    BUG-1 md.cpp:121 `int r = v & 0x1F;` —— 寄存器号取了**整字低 5 位**（应为 (v>>8)&0x1F）。
          寄存器写 0x8000|(r<<8)|val 因此落到 r = val&0x1F 号寄存器上；R12 想要 0xC1
          （bit0=H40）时 val&0x1F = 1 ⇒ **H40 与"显示开"永远写不进 R12**（R12=0x4C 才能开显示，
          但 0x4C&0x81=0 ⇒ 永远 H32/256 列）；R05=0x78 还会写到 vdpRegs[24] 越界。
    BUG-2 md.cpp:166-176 VdpPump —— 每帧只泵 20 次、每次 dot += 4（行宽 420 dot）
          ⇒ 每帧只推进 80/420 行 ⇒ 60 帧只能渲染 10 行（实测正是 10 行，见报告）。
          （真机节奏应是每帧 262 行 = 27510 次泵；这里差约 1375 倍。）
  为把"数据通路对不对"和"寄存器解码/泵速"两件事分开，本脚本留了 --compat-core 诊断模式：
  它只把寄存器写改成核**实际**解码的编码（第二字高 5 位留 0 ⇒ 落在 R0），其余数据完全不变。
  实测 compat 模式能画出 16 色马赛克 ⇒ CRAM/图块/名字表/平面 A 解码全部正常，问题只在上面两条。
"""
import struct
import sys

ROM_SIZE = 0x8000          # 32KB（代码 <0x300，数据 0x800..0x1800，够用且远小于卡带上限）
ORG_CODE = 0x0200          # 代码起点（复位向量指向这里）
OFF_CRAM = 0x0800          # CRAM 表（32 项 × 2 字节 = 64 字节）
OFF_TILE = 0x0880          # 图块表（16 瓦片 × 32 字节 = 512 字节）
OFF_NAME = 0x1000          # 平面 A 名字表（32×32×2 = 2048 字节）
VEC_SP = 0x00FF8000        # 初始 SP：68K RAM 顶（RAM = $FF0000-$FFFFFF，向下生长）
VEC_PC = ORG_CODE          # 初始 PC

VRAM_TILE = 0x0000
VRAM_PLANE_A = 0x8000
VRAM_PLANE_B = 0xA000
VRAM_WINDOW = 0xC000
VRAM_SPRITE = 0xF000

PORT_DATA = 0x00C00000     # VDP 数据口
PORT_CTRL = 0x00C00006     # VDP 控制口（★ 本核判据 port&2 ⇒ 控制口在 +6；见文件头差异 1）

# 控制字第二字：本核 (v>>2)&0xC 取第二字 bit5-4 作 code 的 bit3-2（见文件头差异 2）
CW_VRAM = 0x0000
CW_CRAM = 0x0010
CW_VSRAM = 0x0020
CW_HSRAM = 0x0030

# ---- CRAM 9 位真实位序：bit0-2 = R、bit4-6 = G、bit8-10 = B（与 MdCram565 同式）----
BACKDROP = 0x300           # 深蓝（R0 G0 B3）——背景色 = CRAM[0]
COLORS = [
    0x007,   # 0 红
    0x047,   # 1 橙
    0x077,   # 2 黄
    0x074,   # 3 黄绿
    0x070,   # 4 绿
    0x470,   # 5 青绿
    0x770,   # 6 青
    0x740,   # 7 天蓝
    0x700,   # 8 蓝
    0x703,   # 9 蓝紫
    0x706,   # 10 紫
    0x707,   # 11 品红
    0x547,   # 12 粉
    0x777,   # 13 白
    0x444,   # 14 灰
    0x024,   # 15 棕
]


def cram_table():
    """32 项 CRAM：0=背景，1..8=颜色 0..7（调色板 0），17..24=颜色 8..15（调色板 1）。"""
    t = [0] * 32
    t[0] = BACKDROP
    for i in range(8):
        t[1 + i] = COLORS[i]             # 调色板 0 的索引 1..8
        t[17 + i] = COLORS[8 + i]        # 调色板 1 的索引 1..8
    return t


def tile_solid(k):
    """8x8 纯色瓦片：像素索引恒为 k（1..15）；k=0 ⇒ 全透明。
    4bpp 行 = 4 字节位平面（p0 p1 p2 p3），像素索引 = 各平面同一 bit 拼成 4 位。
    纯色 ⇒ 每行 4 字节为 0xFF/0x00 组合，8 行相同 = 32 字节 = 16 字。"""
    w0 = (0xFF00 if (k & 1) else 0x0000) | (0x00FF if (k & 2) else 0x0000)
    w1 = (0xFF00 if (k & 4) else 0x0000) | (0x00FF if (k & 8) else 0x0000)
    return [w0, w1] * 8


def tile_table():
    """16 个瓦片：tile0 透明（名字表里的"空格"），tile1..15 = 纯色索引 1..15。"""
    out = []
    for k in range(16):
        out += tile_solid(k)
    return out


def color_id(tx, ty):
    """16 色对角马赛克：每 2x2 瓦片（16x16 像素）一个色块，色号 = (bx + by) & 15。
    水平周期 16 块 = 256px = 名字表宽度 ⇒ 32 列表回绕（40 列屏宽）与水平滚动都无缝。"""
    return ((tx >> 1) + (ty >> 1)) & 15


def name_table(cols):
    """平面 A 名字表（cols×32）。条目：bit0-10=瓦片号、bit13-14=调色板、bit15=优先级(0=低)。"""
    out = []
    for ty in range(32):
        for tx in range(cols):
            c = color_id(tx, ty)
            if c < 8:
                out.append((c + 1) | (0 << 13))          # 调色板 0，瓦片 1..8
            else:
                out.append((c - 7) | (1 << 13))          # 调色板 1，瓦片 1..8
    return out


# ---- VDP 寄存器表（r, value）。规格值按真机/本核渲染判据 ----
REGS_SPEC = [
    (0x00, 0x04), (0x01, 0x44),
    (0x02, (VRAM_PLANE_A // 0x2000) << 3),              # A @ 0x8000
    (0x03, ((VRAM_WINDOW // 0x2000) & 0x3F) << 1),      # 窗口 @ 0xC000
    (0x04, (VRAM_PLANE_B // 0x2000) & 7),               # B @ 0xA000
    (0x05, (VRAM_SPRITE // 0x200) & 0x7F),              # 精灵表 @ 0xF000
    (0x06, 0x00), (0x07, 0x00), (0x0A, 0x00), (0x0B, 0x00),
    (0x0C, 0x81),                                        # H40 + 显示关
    (0x0D, 0x00), (0x0F, 0x02),
    (0x10, 0x00),                                        # A/B 都 32x32
    (0x11, 0x1F),                                        # winRight=496 ⇒ 不启用窗口
    (0x12, 0x00),
]
REG_SPEC_DISPON = (0x0C, 0xC1)                           # 开显示：H40 + dispOn

# --compat-core 诊断表：值低 5 位 = 寄存器号（本核 BUG-1 的解码），高 5 位留 0。
#   R02=0x22 ⇒ (0x22&0x38)>>3=4 ⇒ A@0x8000；R03=0x03 ⇒ 窗口@0x2000（≠A 基址）；
#   R04=0x04 ⇒ B@0x8000（与 A 同表，A 低优先覆盖 B，视觉无差）；R05=0x05 ⇒ 精灵表@0xA00；
#   R16=0x10 ⇒ A=64x32（名字表必须 64 列）、B=32x32；R12=0x4C ⇒ 显示开、H32(256 列)。
REGS_COMPAT = [0x00, 0x41, 0x22, 0x03, 0x04, 0x05, 0x00, 0x07, 0x00, 0x00,
               0x0C, 0x00, 0x02, 0x10, 0x1F, 0x00]
REG_COMPAT_DISPON = 0x4C


class Asm:
    """极小 68K 机器码发射器：只覆盖本 ROM 用到的指令 + PC 相对标签（两遍：先占位后回填）。"""

    def __init__(self, org):
        self.org = org
        self.buf = bytearray()
        self.labels = {}
        self.fixups = []            # (buf 内位移字段偏移, 标签名)

    def pc(self):
        return self.org + len(self.buf)

    def dw(self, v):
        self.buf += struct.pack('>H', v & 0xFFFF)

    def dl(self, v):
        self.buf += struct.pack('>I', v & 0xFFFFFFFF)

    def lab(self, name):
        self.labels[name] = self.pc()

    # ---- 指令（只用到的这些）----
    def movea_l_imm(self, an, imm):
        """MOVEA.L #imm,An"""
        self.dw(0x207C | (an << 9))
        self.dl(imm)

    def move_w_imm_dn(self, dn, imm):
        """MOVE.W #imm,Dn"""
        self.dw(0x3000 | (dn << 9) | 0x003C)
        self.dw(imm)

    def move_w_imm_ind(self, an, imm):
        """MOVE.W #imm,(An)"""
        self.dw(0x3000 | (an << 9) | 0x00BC)
        self.dw(imm)

    def move_w_postinc(self, src_an, dst_an):
        """MOVE.W (Asrc)+,(Adst)"""
        self.dw(0x3000 | (dst_an << 9) | 0x0098 | src_an)

    def move_w_dn_ind(self, dn, an):
        """MOVE.W Dn,(An)"""
        self.dw(0x3000 | (an << 9) | 0x0080 | dn)

    def moveq(self, dn, imm8):
        """MOVEQ #imm8,Dn"""
        self.dw(0x7000 | (dn << 9) | (imm8 & 0xFF))

    def subq_w_1(self, dn):
        """SUBQ.W #1,Dn"""
        self.dw(0x5340 | dn)

    def addq_w_1(self, dn):
        """ADDQ.W #1,Dn"""
        self.dw(0x5240 | dn)

    def andi_w(self, dn, imm):
        """ANDI.W #imm,Dn"""
        self.dw(0x0240 | dn)
        self.dw(imm)

    def lea_pc(self, an, label):
        """LEA (d16,PC),An —— 位移相对扩展字地址（= 指令地址 + 2）"""
        self.dw(0x41FA | (an << 9))
        self.fixups.append((len(self.buf), label))
        self.dw(0)

    def bra(self, op, label):
        """Bcc.W（op: 0x6000=bra / 0x6600=bne）"""
        self.dw(op)
        self.fixups.append((len(self.buf), label))
        self.dw(0)

    def patch(self):
        for off, label in self.fixups:
            if label not in self.labels:
                raise KeyError('未定义标签：%s' % label)
            # LEA/Bcc 的位移都相对"扩展字地址" = org + off
            disp = self.labels[label] - (self.org + off)
            if not (-32768 <= disp <= 32767):
                raise ValueError('位移越界：%s %d' % (label, disp))
            self.buf[off:off + 2] = struct.pack('>h', disp)


def build(compat=False):
    """生成 ROM 镜像（bytearray）。compat=True ⇒ 诊断模式（按本核 BUG-1 的解码写寄存器）。"""
    img = bytearray(ROM_SIZE)

    # ---------------- 向量表 ----------------
    img[0x00:0x04] = struct.pack('>I', VEC_SP)      # 初始 SP
    img[0x04:0x08] = struct.pack('>I', VEC_PC)      # 初始 PC

    # ---------------- 卡带头（$100-$1FF；本核只读 $120 的 48 字节标题）----------------
    def put_str(off, s, n):
        b = s.encode('ascii')[:n]
        img[off:off + len(b)] = b

    put_str(0x100, 'SEGA MEGA DRIVE ', 16)
    put_str(0x110, '(C)HMD 2026.JAN', 16)
    put_str(0x120, 'HMD MD DEMO - SELF DISPLAY (68K+VDP)', 48)   # 国内名
    put_str(0x150, 'HMD MD DEMO - SELF DISPLAY (68K+VDP)', 48)   # 海外名
    put_str(0x180, 'GM HMD00000001-00', 14)                      # 序列号
    put_str(0x190, 'J               ', 16)                       # 版本/地区
    put_str(0x1F0, 'JUE             ', 16)                       # 地区支持

    # ---------------- 数据表 ----------------
    cols = 64 if compat else 32               # compat: R16=0x10 ⇒ 平面 A 是 64x32
    for i, v in enumerate(cram_table()):
        img[OFF_CRAM + i * 2:OFF_CRAM + i * 2 + 2] = struct.pack('>H', v)
    for i, v in enumerate(tile_table()):
        img[OFF_TILE + i * 2:OFF_TILE + i * 2 + 2] = struct.pack('>H', v)
    for i, v in enumerate(name_table(cols)):
        img[OFF_NAME + i * 2:OFF_NAME + i * 2 + 2] = struct.pack('>H', v)

    # ---------------- 代码 ----------------
    a = Asm(ORG_CODE)

    a.movea_l_imm(0, PORT_DATA)          # a0 = VDP 数据口
    a.movea_l_imm(1, PORT_CTRL)          # a1 = VDP 控制口

    # ---- 1) VDP 寄存器：先关显示，设基址/模式 ----
    if compat:                            # 诊断：按本核 BUG-1 的实际解码编码（第二字高 5 位=0）
        for v in REGS_COMPAT:
            a.move_w_imm_ind(1, 0x8000 | v)
    else:                                 # 规范：0x8000 | (reg<<8) | value
        for r, v in REGS_SPEC:
            a.move_w_imm_ind(1, 0x8000 | (r << 8) | v)

    # ---- 2) CRAM：32 项 ----
    a.move_w_imm_ind(1, 0x0000)          # 地址低 14 位 = 0
    a.move_w_imm_ind(1, CW_CRAM)         # 第二字 ⇒ code 01 = CRAM
    a.lea_pc(2, 'cramtab')
    a.move_w_imm_dn(0, 32)               # 32 项（subq/bne 载 N 跑 N 次）
    a.lab('cram_l')
    a.move_w_postinc(2, 0)
    a.subq_w_1(0)
    a.bra(0x6600, 'cram_l')

    # ---- 3) 图块：VRAM 0x0000 ----
    a.move_w_imm_ind(1, 0x0000)
    a.move_w_imm_ind(1, CW_VRAM)
    a.lea_pc(2, 'tiletab')
    a.move_w_imm_dn(0, 256)              # 16 瓦片 × 16 字 = 256 字
    a.lab('tile_l')
    a.move_w_postinc(2, 0)
    a.subq_w_1(0)
    a.bra(0x6600, 'tile_l')

    # ---- 4) 平面 A 名字表：VRAM 0x8000（地址高位在第二字 bits1-0）----
    a.move_w_imm_ind(1, VRAM_PLANE_A & 0x3FFF)
    a.move_w_imm_ind(1, ((VRAM_PLANE_A >> 14) & 3) | CW_VRAM)
    a.lea_pc(2, 'nametab')
    a.move_w_imm_dn(0, 32 * cols)        # 32 行 × cols 列
    a.lab('name_l')
    a.move_w_postinc(2, 0)
    a.subq_w_1(0)
    a.bra(0x6600, 'name_l')

    # ---- 5) 开显示 ----
    if compat:
        a.move_w_imm_ind(1, 0x8000 | REG_COMPAT_DISPON)   # R12=0x4C（本核解码下才能开显示）
    else:
        a.move_w_imm_ind(1, 0x8000 | (REG_SPEC_DISPON[0] << 8) | REG_SPEC_DISPON[1])
    a.moveq(2, 0)                        # d2 = 水平滚动值

    # ---- 6) 主循环：延时 → 写 HSRAM[0..1] = d2 → d2 递增 ----
    a.lab('main')
    a.move_w_imm_dn(1, 0x1FFF)           # 延时计数（约 8 万周期 ≈ 2/3 帧）
    a.lab('delay')
    a.subq_w_1(1)
    a.bra(0x6600, 'delay')
    a.move_w_imm_ind(1, 0x0000)          # HSRAM 地址 0
    a.move_w_imm_ind(1, CW_HSRAM)        # 第二字 ⇒ code 11 = HSRAM
    a.move_w_dn_ind(2, 0)                # hsram[0..1] = d2（大端 ⇒ A 平面 hscr = d2）
    a.addq_w_1(2)
    a.andi_w(2, 0x00FF)                  # 限幅 0..255（名字表宽 256px，无缝）
    a.bra(0x6000, 'main')

    # ---- 数据表标签（PC 相对寻址）----
    a.labels['cramtab'] = OFF_CRAM
    a.labels['tiletab'] = OFF_TILE
    a.labels['nametab'] = OFF_NAME
    a.patch()

    if ORG_CODE + len(a.buf) > OFF_CRAM:
        raise SystemExit('代码越界：0x%X > 0x%X' % (ORG_CODE + len(a.buf), OFF_CRAM))
    img[ORG_CODE:ORG_CODE + len(a.buf)] = a.buf
    return img, len(a.buf)


def main(argv):
    out = 'gba/hmds-mddemo.bin'
    compat = False
    i = 0
    while i < len(argv):
        if argv[i] == '--out' and i + 1 < len(argv):
            out = argv[i + 1]
            i += 2
        elif argv[i] == '--compat-core':
            compat = True
            i += 1
        else:
            i += 1
    img, codelen = build(compat)
    with open(out, 'wb') as f:
        f.write(img)
    print('mddemo: %s  %d 字节（代码 %d 字节 @0x%04X）%s'
          % (out, len(img), codelen, ORG_CODE,
             '  【诊断模式 --compat-core：寄存器按本核 BUG-1 解码编码，非规范】' if compat else ''))
    print('  SP=0x%08X PC=0x%04X | 平面A=0x%04X 平面B=0x%04X 窗口=0x%04X 精灵=0x%04X'
          % (VEC_SP, VEC_PC, VRAM_PLANE_A, VRAM_PLANE_B, VRAM_WINDOW, VRAM_SPRITE))
    if compat:
        print('  R12=0x4C(显示开/H32 256 列) R16=0x10(A=64x32) R17=0x1F(不启用窗口) | CRAM 32 项 / 16 色')
        print('  名字表 64x32 = 2048 项')
    else:
        print('  R12=0xC1(H40+显示开) R16=0x00(32x32) R17=0x1F(不启用窗口) | CRAM 32 项 / 16 色')
        print('  名字表 32x32 = 1024 项（16 色对角马赛克，每块 16x16 像素）')
    return 0


if __name__ == '__main__':
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    sys.exit(main(sys.argv[1:]))
