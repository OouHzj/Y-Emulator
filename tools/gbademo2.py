#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""gbademo2.py —— 第 81 轮：GBA **视频模式 1-5** 的自写夹具 ROM（仿射 BG + 位图）。

与 gbademo.py（模式 0 全家桶）互补；一份 ROM 五个相位：
  相位 1 = 模式 1：BG0 文本 + BG2 仿射（PA/PD=1.0，参考点平移 16,24；256 色瓦片、环绕）
  相位 2 = 模式 2：BG3 仿射（尺寸 128、**不环绕**=bit13；BG3X=-8px、PB=0.5px/行 ⇒ 负侧透明 + 逐行累加）
  相位 3 = 模式 3：240x160 直接色（含"0x0000 也是黑不透明"探针）
  相位 4 = 模式 4：8bpp 调色板 + **帧选择 bit4**（显示帧 1）
  相位 5 = 模式 5：160x128 直接色（屏内出界 ⇒ 背景色）

判定基准独立：期望由本脚本用 Python 按"想要的画面"现算（仿射坐标、环绕/透明、帧选择各有
独立公式）；模拟器算错即红。
本工具**不写文件**：产物经 stdout 由调用方重定向（见 main）。

    python tools/gbademo2.py --check                          # 交叉验证（disasm 回读）
    python tools/gbademo2.py --rom    > gba/hmds-modes.gba    # 二进制 ROM
    python tools/gbademo2.py --expect > gba/hmds-modes.expect # 期望表
"""
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gbaasm import Asm  # noqa: E402

BASE = 0x08000000
POOL_BASE = BASE + 0x6000
TABLE = 0x03000400
DONE_MARK = 0x03000000
DONE_VALUE = 0x484D4453
PH_MARK = 0x03000004           # 相位标记（值 = 0x484D4450 + n）
IRQCTR = 0x03000800
IO = 0x04000000
PALETTE = 0x05000000
VRAM = 0x06000000

EXPECT = {}
PIXES = [None] + [[] for _ in range(8)]      # PIXES[n] = 第 n 相位的 (x, y, 色)

# 调色板：背景色与 1..9 号色全部不同（取错必红）
# ★ 第 102 轮订正：GBA 硬件 555 = **bit0-4=R**（tonc）。R95 曾按 BGR555 信念写字面量 ⇒ R/B 颠倒；
#   本表按「外场互换」机械翻转（显示语义与 R95 版逐像素一致）。
PAL = {0: 0x4060, 1: 0x7C00, 2: 0x03E0, 3: 0x001F, 4: 0x03FF, 5: 0x7FFF,
       6: 0x7C1F, 7: 0x109F, 8: 0x7FFF, 16: 0x6CE1}

# 仿射瓦片（256 色，64 字节）：第 r 行 = 色 r+1（行内恒色 ⇒ 行号即颜色，模型可直接推）
AFF_TILE = bytes((r + 1) for r in range(8) for _ in range(8))
# 文本 BG0 瓦片（4bpp）：整块色 16（橙色）——与仿射/位图色全不同
BG0_TILE = bytes([0x10] * 32)

M3_RED = 0x001F                 # 模式 3 矩形（555 真值红 = 0x001F）
M3_BLACK = 0x0000               # ★直接色的 0 也是黑（不透明）
M3_SPOT = 0x7BFF
M5_A = 0x03DF                   # 模式 5 内部色


def want(tag, v):
    EXPECT[T(tag)] = v & 0xFFFFFFFF


def T(tag):
    b = tag.encode() if isinstance(tag, str) else tag
    return (b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]


def PUT(a, tag, vreg):
    a.li('r11', T(tag))
    a.mov('r12', vreg)
    a.str('r11', 'r4', 4, pre=False)
    a.str('r12', 'r4', 4, pre=False)


def probe(ph, x, y, c):
    # ★ 第 102 轮订正：c 是 **555 真值（bit0-4=R）**；fb 口径 = RGB565 ⇒ 期望表按 565 写出。
    r = c & 31; g = (c >> 5) & 31; b = (c >> 10) & 31
    g6 = (g << 1) | (g >> 4)
    PIXES[ph].append((x, y, ((r << 11) | (g6 << 5) | b) & 0xFFFF))


# ---------------- 期望模型（独立公式，不照抄渲染器） ----------------
def aff_px_p1(x, y):
    """相位 1：BG2 仿射，PA=PD=1.0、PB=PC=0、ref=(16,24)、环绕 256 ⇒ 纹理坐标 = (x+16, y+24)，
    瓦片行号 = ty&7 ⇒ 颜色 = 行号+1。"""
    tx, ty = (x + 16) & 255, (y + 24) & 255
    return PAL[(ty & 7) + 1]


def aff_px_p2(x, y):
    """相位 2：BG3 仿射，PA=PD=1.0、PB=0.5px/行、ref=(-8,64)、尺寸 128、**不环绕**。
    内部参考 = 锁存后逐行 +PB ⇒ tx = -8 + y//2 + x，ty = 64 + y；出 [0,128) ⇒ 背景色。"""
    tx = -8 + (y >> 1) + x
    ty = 64 + y
    if tx < 0 or tx >= 128 or ty < 0 or ty >= 128:
        return PAL[0]
    return PAL[(ty & 7) + 1]


# 相位 6 的 OBJ 仿射场景（GBATEK「OAM Rotation/Scaling」：中心 = 原尺寸正中、
# 双倍尺寸 = 显示区 2w×2h 锚在 X/Y、纹理外透明；块布局 = 2D 四块异色）
OPAL6 = {1: 0x7C00, 2: 0x7FFF, 3: 0x03FF, 4: 0x001F}          # OBJ 调色板 1-4（555 真值，第 102 轮订正）
AFF_SPR = [   # (x, y, 组号, 双倍)   组: 0=恒等 1=2x放大 2=90° 旋转 3=45° 旋转
    (30, 40, 0, False), (80, 40, 1, False), (130, 40, 2, False), (180, 40, 3, True)]
AFF_GRP = {0: (0x0100, 0, 0, 0x0100),
           1: (0x0200, 0, 0, 0x0200),      # 0.5x 缩小（放大 2x 居中时四象限映射不变 ⇒ 探针不敏感，弃）
           2: (0x0000, 0x0100, -0x0100, 0x0000),
           3: (0x00B5, 0x00B5, -0x00B5, 0x00B5)}


def obj_px_p6(x, y, grpOverride=None):
    """按 GBATEK 公式独立计算相位 6 的期望色：tx = ((PA·Δsx+PB·Δsy)>>8)+8，ty 同；
    2D 四块（0/1/32/33 号）各一色；纹理外/显示区外 = 背景绿。"""
    for (sx, sy, g, dbl) in AFF_SPR:
        pa, pb, pc, pd = AFF_GRP[grpOverride if grpOverride is not None else g]
        w = h = 16
        dw, dh = (2 * w, 2 * h) if dbl else (w, h)
        if not (sx <= x < sx + dw and sy <= y < sy + dh):
            continue
        dsx, dsy = x - (sx + w // 2), y - (sy + h // 2)        # 中心 = 原尺寸正中
        tx = ((pa * dsx + pb * dsy) >> 8) + w // 2
        ty = ((pc * dsx + pd * dsy) >> 8) + h // 2
        if tx < 0 or tx >= w or ty < 0 or ty >= h:
            continue
        blk = (0 if tx < 8 and ty < 8 else 1 if tx >= 8 and ty < 8
               else 32 if tx < 8 else 33)
        return OPAL6[{0: 1, 1: 2, 32: 3, 33: 4}[blk]]
    return PAL[0]


def build():
    a = Asm(BASE)
    a.set_pool_base(POOL_BASE)

    a.b('start')
    logo = (b'HMDS-MODES-SELF-ASSEMBLED-NO-NINTENDO-LOGO-' + bytes(range(0x20, 0x100)))[:156]
    assert len(logo) == 156
    a.bytes_(logo)
    a.bytes_(b'HMDSMODESGBA')                 # 12B 标题字段（正好 12 字节，不加终止符）
    a.bytes_(b'HM2G')
    a.halfword(0x0096)
    a.halfword(0)
    a.word(0)
    a.bytes_(b'\0' * 8)
    assert a.size() == 0xC0
    a.pad_to(BASE + 0x200, '代码前对齐')

    # ---------------- 入口 ----------------
    a.lab('start')
    a.init_pool_base(0x08000000, 0x00006000)
    a.li('r0', 0x03007FA0)
    a.mov('sp', 'r0')
    a.li('r4', TABLE)
    a.li('r9', 0x3FF)

    # ---- 调色板（BG）：PAL 字典逐色写 ----
    a.li('r2', PALETTE)
    for ci in sorted(PAL):
        a.li('r0', PAL[ci])
        a.strh('r0', 'r2', ci * 2)

    # ---- 仿射瓦片（256 色，charBase 0）+ 文本 BG0 瓦片（4bpp，charBase 1 @0x4000）----
    a.li('r3', VRAM)
    for j, b in enumerate(AFF_TILE):
        a.mov('r0', b)
        a.strb('r0', 'r3', j)
    a.li('r3', VRAM + 0x4000)
    for j, b in enumerate(BG0_TILE):
        a.mov('r0', b)
        a.strb('r0', 'r3', j)
    # 仿射地图（1 字节项）：screenBase 16 @0x8000，32x32 全 0（= 瓦片 0）；BG0 地图 @0x8800 全 0
    a.li('r3', VRAM + 0x8000)
    a.mov('r2', 32 * 32 + 32 * 32)
    a.mov('r0', 0)
    a.lab('map0')
    a.strb('r0', 'r3', 0)
    a.add('r3', 'r3', 1)
    a.sub('r2', 'r2', 1, s=True)
    a.b('map0', cond='NE')

    # ---- 模式 4 帧 1 内容 @0x0600A000：6 行矩形 idx1(红)、单点 idx0(透明) ----
    a.li('r3', VRAM + 0xA000)
    a.mov('r2', 6)
    a.lab('m4r')
    a.li('r0', 0x01010101)                    # 4 像素 idx1 一并写
    a.str('r0', 'r3', 0)
    a.add('r3', 'r3', 240)
    a.sub('r2', 'r2', 1, s=True)
    a.b('m4r', cond='NE')
    a.li('r3', VRAM + 0xA000 + 8 * 240 + 30)
    a.mov('r0', 0)
    a.strb('r0', 'r3', 0)                     # (30,8) = idx0 ⇒ 透明露背景

    # ---- 相位 6（第 82 轮）：OBJ 仿射素材 ----
    # OBJ 调色板 @0x05000200：1-4 号色（与 BG 调色板全不同）
    a.li('r2', PALETTE + 0x200)
    for ci, cv in ((1, 0xF800), (2, 0x07FF), (3, 0xFFE0), (4, 0x001F)):
        a.li('r0', cv); a.strh('r0', 'r2', ci * 2)
    # OBJ 瓦片（4bpp，2D 映射）：16x16 精灵 tile0 的四块 = 0/1/32/33 号块，各一色
    #   块内每行 4 字节 = 1 个字；4bpp 整行同色 = 色*0x11111111
    for blk, ci in ((0, 1), (1, 2), (32, 3), (33, 4)):
        a.li('r3', VRAM + 0x10000 + blk * 32)          # 每块显式定位（块号不连续：0,1,32,33）
        a.li('r2', 8)
        a.li('r1', ci * 0x11111111)
        a.lab('ob%d' % blk)
        a.str('r1', 'r3', 0)
        a.add('r3', 'r3', 4)
        a.sub('r2', 'r2', 1, s=True)
        a.b('ob%d' % blk, cond='NE')
    # 参数组（OAM 空隙）：组 k 的 PA@0x06+k*0x20、PB@+8、PC@+0x10、PD@+0x18（16 位 8.8）
    #   组0 = 恒等；组1 = 2 倍放大（PA=PD=0x80）；组2 = 90° 旋转（PA=0,PB=0x100,PC=-0x100,PD=0）
    def oamh(off, v):
        a.li('r2', 0x07000000 + off)
        a.li('r0', v & 0xFFFF)
        a.strh('r0', 'r2', 0)
    oamh(0x06, 0x0100); oamh(0x0E, 0); oamh(0x16, 0); oamh(0x1E, 0x0100)          # 组0
    oamh(0x26, 0x0200); oamh(0x2E, 0); oamh(0x36, 0); oamh(0x3E, 0x0200)          # 组1 = 0.5x 缩小
    oamh(0x46, 0x0000); oamh(0x4E, 0x0100); oamh(0x56, 0xFF00); oamh(0x5E, 0x0000)  # 组2
    oamh(0x66, 0x00B5); oamh(0x6E, 0x00B5); oamh(0x76, 0xFF4B); oamh(0x7E, 0x00B5)  # 组3 = 45°（cos/sin≈0xB5）
    # OAM 条目 0-3：仿射 16x16（size=1,shape=0），组号在 attr1 bits9-13；bit8=旋转、bit9=双倍
    #   obj0 (30,40) 组0 恒等｜obj1 (80,40) 组1 放大｜obj2 (130,40) 组2 旋转90°
    #   obj3 (180,40) 组0 + 双倍尺寸（显示区 32x32）
    for idx, (x, y, grp, dbl) in enumerate(((30, 40, 0, 0), (80, 40, 1, 0),
                                            (130, 40, 2, 0), (180, 40, 3, 1))):
        a0 = (y & 0xFF) | 0x0100 | ((1 if dbl else 0) << 9) | (1 << 14)   # 旋转|双倍|size1
        a1 = (x & 0x1FF) | (grp << 9)
        a.li('r2', 0x07000000 + idx * 8)
        a.li('r0', a0); a.strh('r0', 'r2', 0)
        a.li('r0', a1); a.strh('r0', 'r2', 2)
        a.mov('r0', 0); a.strh('r0', 'r2', 4)                             # attr2 = tile0 prio0
    # 条目 4-127 禁用（attr0 bits12-13=3）
    a.li('r2', 0x07000000 + 4 * 8)
    a.mov('r1', 124)
    a.mov('r0', 0x3000)
    a.lab('oam_off2')
    a.strh('r0', 'r2', 0)
    a.add('r2', 'r2', 8)
    a.sub('r1', 'r1', 1, s=True)
    a.b('oam_off2', cond='NE')

    # ---- 相位 1 寄存器（模式 1）：BG0 prio3 / BG2 prio1 环绕 256 ----
    a.li('r2', IO + 0x08)                     # BG0CNT：charBase1(bits2-3=1) screenBase17 prio3
    a.mov('r0', (1 << 2) | (17 << 8) | 3)
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x0C)                     # BG2CNT：charBase0 screenBase16 prio1 size1(256) 环绕
    a.mov('r0', (16 << 8) | (1 << 14) | 1)
    a.strh('r0', 'r2', 0)
    # BG2 仿射参数：PA=PD=0x100（1.0），PB=PC=0；ref=(16,24)px ⇒ 8.8 定点 = <<8
    a.li('r2', IO + 0x20)
    a.mov('r0', 0x0100); a.strh('r0', 'r2', 0)        # PA
    a.mov('r0', 0);     a.strh('r0', 'r2', 2)        # PB
    a.mov('r0', 0);     a.strh('r0', 'r2', 4)        # PC
    a.mov('r0', 0x0100); a.strh('r0', 'r2', 6)       # PD
    a.li('r0', 16 << 8); a.str('r0', 'r2', 8)        # BG2X（0x28）
    a.li('r0', 24 << 8); a.str('r0', 'r2', 12)       # BG2Y（0x2C）
    # ---- 相位 2 寄存器（模式 2）：BG3 prio1 不环绕 128、PB=0.5px/行、ref=(-8,64) ----
    a.li('r2', IO + 0x0E)                     # BG3CNT：bit13=1(不环绕) size0(128) prio1
    a.mov('r0', 0x2000 | (16 << 8) | 1)
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x30)
    a.mov('r0', 0x0100); a.strh('r0', 'r2', 0)       # PA
    a.mov('r0', 0x0080); a.strh('r0', 'r2', 2)       # PB = 0.5px/行 ★逐行累加
    a.mov('r0', 0);     a.strh('r0', 'r2', 4)       # PC
    a.mov('r0', 0x0100); a.strh('r0', 'r2', 6)      # PD
    a.li('r0', (-8 << 8) & 0xFFFFFFFF); a.str('r0', 'r2', 8)    # BG3X
    a.li('r0', 64 << 8); a.str('r0', 'r2', 12)       # BG3Y

    # ---- 开显示（模式 1）+ 读回 tag ----
    a.li('r2', IO)
    a.li('r0', 0x0501)                        # mode1 | BG0 | BG2
    a.strh('r0', 'r2', 0)
    a.ldrh('r0', 'r2', 0)
    want('DSPC', 0x0501); PUT(a, 'DSPC', 'r0')
    a.li('r2', IO + 0x130)
    a.ldrh('r0', 'r2', 0)
    a.andr('r0', 'r0', 'r9', s=True)
    want('TKEY', 0x3FF); PUT(a, 'TKEY', 'r0')
    a.li('r2', IO + 0x06)
    a.ldrh('r0', 'r2', 0)
    a.ldrh('r1', 'r2', 0)
    a.cmp('r1', 'r0')
    a.mov('r3', 0)
    a.mov('r3', 1, cond='GE')
    want('VCNT', 1); PUT(a, 'VCNT', 'r3')

    # ---- 向量 + 开 IRQ（绝对跳转桩，样式与 gbademo 相同）----
    a.li('r2', IO + 0x04)                   # DISPSTAT bit3 = VBlank IRQ 使能（不开则核心不投递）
    a.mov('r0', 0x0008)
    a.strh('r0', 'r2', 0)
    a.li('r2', IO + 0x200)                   # IE = VBlank（相位机由 VBlank 驱动）
    a.mov('r0', 1)
    a.strh('r0', 'r2', 0)
    a.li('r1', 0x00000018)
    a.li('r2', 0xE59FF018)
    a.str('r2', 'r1', 0)
    a.li('r3', lambda s: s['irq_handler'])
    a.str('r3', 'r1', 0x20)
    a.mov('r0', 0)
    a.msr('cpsr_c', 0)
    a.li('r6', IRQCTR)
    a.lab('iw')
    a.ldr('r0', 'r6', 0)
    a.cmp('r0', 3)
    a.b('iw_ok', cond='GE')
    a.b('iw')
    a.lab('iw_ok')
    want('IRQ3', 3)
    PUT(a, 'IRQ3', 'r0')

    # ---- 主标记后进空转；IRQ 推相位（相位标记初值 = 0x484D4451 = 相位 1）----
    a.li('r0', PH_MARK)
    a.li('r1', 0x484D4451)
    a.str('r1', 'r0', 0)
    a.li('r0', DONE_MARK)
    a.li('r1', DONE_VALUE)
    a.str('r1', 'r0', 0)
    a.lab('main_loop')
    a.b('main_loop')
    a.lab('fail')
    a.b('fail')

    # ---------------- IRQ 处理程序：VBlank 计数驱动的相位机 ----------------
    a.lab('irq_handler')
    a.push(['r0', 'r1', 'r2', 'r3', 'r10'])
    a.mov('r10', 0x08000000)
    a.orr('r10', 'r10', 0x00006000)
    a.li('r2', IO + 0x200)
    a.ldrh('r3', 'r2', 2)
    a.strh('r3', 'r2', 2)
    a.andr('r0', 'r3', 1, s=True)             # bit0 = VBlank
    a.b('ih_out', cond='EQ')
    # VBlank 计数（与 gbademo 的 IRQCTR 同址同义；主流程 iw 等它 ≥3 才写主标记）
    a.li('r1', IRQCTR)
    a.ldr('r0', 'r1', 0)
    a.add('r0', 'r0', 1)
    a.str('r0', 'r1', 0)
    # 主标记写完？没写 ⇒ 相位机不动（等画面定稿）
    a.li('r1', DONE_MARK)
    a.ldr('r0', 'r1', 0)
    a.li('r2', DONE_VALUE)
    a.cmp('r0', 'r2')
    a.b('ih_out', cond='NE')
    # 已到最高相位（6）⇒ 不再切换
    a.li('r1', PH_MARK)
    a.ldr('r0', 'r1', 0)
    a.li('r2', 0x484D4456)
    a.cmp('r0', 'r2')                         # r2 持有 0x484D4456（最高相位标记）
    a.b('ih_out', cond='GE')                  # ≥ 相位 6 ⇒ 不再切换（含 EQ，双保险）
    # 相位计数 +1（IWRAM+0x10）；每 2 个 VBlank 切一档
    a.li('r1', 0x03000010)
    a.ldr('r0', 'r1', 0)
    a.add('r0', 'r0', 1)
    a.str('r0', 'r1', 0)
    a.cmp('r0', 2)
    a.b('ih_out', cond='LT')
    a.mov('r0', 0)
    a.str('r0', 'r1', 0)                      # 清零，下一档再数 2
    a.li('r1', PH_MARK)
    a.ldr('r0', 'r1', 0)                      # 当前相位标记值
    a.add('r0', 'r0', 1)
    a.str('r0', 'r1', 0)                      # 写新相位标记 = 0x484D4450+n
    a.li('r2', 0x484D4452)
    a.cmp('r0', 'r2')
    a.b('ph2', cond='EQ')
    a.li('r2', 0x484D4453)
    a.cmp('r0', 'r2')
    a.b('ph3', cond='EQ')
    a.li('r2', 0x484D4454)
    a.cmp('r0', 'r2')
    a.b('ph4', cond='EQ')
    a.li('r2', 0x484D4455)
    a.cmp('r0', 'r2')
    a.b('ph5', cond='EQ')
    a.b('ph6')                                # 其余 = 6
    a.lab('ph2')                              # 模式 2：只开 BG3
    a.li('r2', IO)
    a.li('r0', 0x0802)
    a.strh('r0', 'r2', 0)
    a.b('ih_out')
    a.lab('ph3')                              # 模式 3：直接色像素（矩形 + 定点 + 黑色探针）
    a.li('r2', IO)
    a.li('r0', 0x0403)
    a.strh('r0', 'r2', 0)
    a.li('r3', VRAM)
    a.mov('r2', 3)
    a.lab('p3r')
    a.li('r0', 0xF800F800)                    # 2 像素红一并写
    a.str('r0', 'r3', 0)
    a.add('r3', 'r3', 240 * 2)
    a.sub('r2', 'r2', 1, s=True)
    a.b('p3r', cond='NE')
    a.li('r3', VRAM + (10 * 240 + 20) * 2)
    a.li('r0', M3_SPOT); a.strh('r0', 'r3', 0)
    a.li('r0', M3_BLACK); a.strh('r0', 'r3', 2)     # (21,10) 黑 ★直接色无透明
    a.b('ih_out')
    a.lab('ph4')                              # 模式 4：显示帧 1（bit4），内容已在主流程写好
    a.li('r2', IO)
    a.li('r0', 0x0414)
    a.strh('r0', 'r2', 0)
    a.b('ih_out')
    a.lab('ph5')                              # 模式 5：帧 0 写 2 个探针点
    a.li('r2', IO)
    a.li('r0', 0x0405)
    a.strh('r0', 'r2', 0)
    a.li('r3', VRAM + (10 * 160 + 10) * 2)    # ★ 全地址 li：半字立即数偏移只有 8 位，>255 会被截断
    a.li('r0', M5_A); a.strh('r0', 'r3', 0)
    a.li('r3', VRAM + (60 * 160 + 100) * 2)
    a.li('r0', 0x0000); a.strh('r0', 'r3', 0)
    a.b('ih_out')
    a.lab('ph6')                              # 模式 0 + OBJ：仿射精灵场景（OAM/瓦片已在主流程备好）
    a.li('r2', IO)
    a.li('r0', 0x1100)                        # mode0 | OBJ(bit12)
    a.strh('r0', 'r2', 0)
    a.lab('ih_out')
    a.pop(['r0', 'r1', 'r2', 'r3', 'r10'])
    a.sub('pc', 'lr', 4, s=True)
    return a


# ---------------- 期望表 ----------------
def emit_expectations():
    # 相位 1（模式 1）：BG2 仿射恒覆盖（环绕 ⇒ 全屏不透明），BG0 全被压住
    for (x, y) in [(0, 0), (5, 3), (100, 60), (239, 159), (120, 0), (0, 152)]:
        probe(1, x, y, aff_px_p1(x, y))
    # 相位 2（模式 2）：负侧透明 + 出界透明 + PB 逐行累加
    for (x, y) in [(0, 0), (9, 0), (10, 10), (100, 100), (30, 64), (60, 20),
                   (7, 2), (7, 10)]:        # ★PB 边界：无累加时 tx=-8+x ⇒ (7,y) 恒透明；有累加 tx=-8+y//2+7 ⇒ y>=2 起显纹理
        probe(2, x, y, aff_px_p2(x, y))
    # 相位 3（模式 3）：直接色（0x0000 = 黑不透明）
    probe(3, 1, 1, M3_RED)                 # 矩形实际写在 (x=0..3, y=0..2)
    probe(3, 21, 10, M3_BLACK)
    probe(3, 20, 10, M3_SPOT)
    # 相位 4（模式 4）：帧 1 显示 + idx0 透明
    probe(4, 3, 3, PAL[1])
    probe(4, 2, 4, PAL[1])                 # 帧 1 矩形实际写在 (x=0..3, y=0..5)
    probe(4, 30, 8, PAL[0])
    probe(4, 200, 100, PAL[0])
    # 相位 5（模式 5）：160x128 内部 + 出界
    probe(5, 10, 10, M5_A)
    probe(5, 100, 60, 0x0000)
    probe(5, 200, 100, PAL[0])
    probe(5, 10, 140, PAL[0])
    # 相位 6（OBJ 仿射）：恒等基线 + 放大/旋转/双倍尺寸的判伪点
    p6 = [(34, 44, 'obj0 恒等基线：tex(4,4) → 块0 红'),
          (36, 52, 'obj0 下半 → 块32 黄'),
          (94, 54, '★obj1 缩小0.5x：tex(20,20) 出界 → 背景；恒等时 → 块33 蓝'),
          (82, 40, '★obj1 缩小左上角：出界 → 背景；恒等时 → 块0 红'),
          (131, 40, '★obj2 旋转90°：tex(0,15) → 块32 黄；恒等时 → 块0 红'),
          (197, 48, '★obj3 双倍+45°：显示区右翼 → 块1 青；无双倍或无旋转 → 背景'),
          (185, 56, '★obj3 双倍+45° 下翼 → 块33 蓝；无双倍或无旋转 → 背景'),
          (60, 60, '精灵之间 ⇒ 背景绿')]
    for (x, y, _why) in p6:
        probe(6, x, y, obj_px_p6(x, y))
    # 变异敏感度闸（生成期自检，三点）：
    #   ① 参数换恒等阵 ⇒ ★探针必须变色；② 双倍尺寸探针必须非背景（关 dbl 或关旋转都会变背景）；
    #   ③ 旋转探针必须与恒等不同色。任一不满足 = 探针无判伪力，拒绝出包。
    dead = [(x, y) for (x, y, w_) in p6
            if '★' in w_ and obj_px_p6(x, y, grpOverride=0) == obj_px_p6(x, y)]
    if dead:
        raise AssertionError('相位6 判伪探针对参数不敏感：%s' % dead)
    for (x, y) in ((197, 48), (185, 56)):
        if obj_px_p6(x, y) == PAL[0]:
            raise AssertionError('相位6 双倍探针 (%d,%d) 落在透明区' % (x, y))


def generate():
    """构建 ROM 与期望文本（纯内存，不写文件）。产物由调用方重定向落盘：
       python tools/gbademo2.py --rom    > gba/hmds-modes.gba
       python tools/gbademo2.py --expect > gba/hmds-modes.expect
    """
    emit_expectations()
    a = build()
    blob, syms = a.build()
    s = sum(blob[0xB0:0xBD]) + 0x196
    blob = blob[:0xBD] + bytes([(-s) & 0xFF]) + blob[0xBE:]
    lines = ['# GBA 视频模式 1-5 夹具期望（tools/gbademo2.py 现算）']
    for k in sorted(EXPECT):
        name = ''.join(chr((k >> sh) & 0xFF) for sh in (24, 16, 8, 0))
        lines.append('%s 0x%08X' % (name, EXPECT[k]))
    names = ['PIX', 'PIX2', 'PIX3', 'PIX4', 'PIX5', 'PIX6', 'PIX7', 'PIX8']
    for n in range(1, 9):
        lines.append('# 相位 %d' % n)
        for x, y, c in PIXES[n]:
            lines.append('%s %d %d 0x%04X' % (names[n - 1], x, y, c))
    return blob, a, '\n'.join(lines) + '\n'


def main():
    blob, a, expect_text = generate()
    if '--rom' in sys.argv:                   # 二进制 ROM → stdout（调用方重定向落盘）
        sys.stdout.buffer.write(blob)
        return 0
    if '--expect' in sys.argv:                # 期望表 → stdout
        sys.stdout.write(expect_text)
        return 0
    print('ROM %d 字节；期望 tag %d 条 + 相位像素 %s' %
          (len(blob), len(EXPECT), [len(p) for p in PIXES[1:]]))
    if '--check' in sys.argv:
        from gbademo import load_disasm      # 复用已入库的装载器（disasm.py 反汇编交叉验证）
        arm_one = load_disasm()
        bad = []
        n = 0
        for i, (gen, text, mn) in enumerate(a.items):
            if not mn or isinstance(gen, tuple):
                continue
            w = struct.unpack_from('<I', blob, a.offsets[i])[0]
            dis = arm_one(w, BASE + a.offsets[i])
            if not dis.upper().startswith(mn.upper()):
                bad.append('  0x%08X  装配=%-26s 反汇编=%s' % (BASE + a.offsets[i], text, dis))
            n += 1
        print('交叉验证：装配器声明 %d 条指令 ⇒ %s' % (n, '全部一致' if not bad else '%d 条不一致' % len(bad)))
        for b in bad[:16]:
            print(b)
        if bad:
            return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
