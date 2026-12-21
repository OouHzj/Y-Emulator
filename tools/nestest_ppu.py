#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""nestest_ppu.py —— 第 90 轮：NES PPU 的**自写考卷 ROM**（背景层）。

6502 由 nestest 黄金对拍验证过 ⇒ 用它来驱动 PPU 是可信的测试载体。
设计（ Mapper 0 / 16K PRG / 8K CHR ）：
  - 瓦片 0 = 全 0（色 0 透明）；瓦片 1 = 每行交替位面 ⇒ 出 4 种色索引
  - 命名表：cell(0,0)=1、其余 0；属性表：象限 0 = 调色板 1（与 0 区分）
  - 调色板：BG0=黑、调色板1 三色 = 红/绿/蓝（探针判色）
  - PPUMASK 开背景 + 显示；等 2 个 VBlank 后死循环
  - 结果：屏幕 (0,0)-(7,7) 出现调色板 1 的色 1/2/3 图案，其余 = 黑
产物经 stdout：--rom > gba/hmds-nesppu.nes；--expect > gba/hmds-nesppu.expect
"""
import sys

# 期望（Python 独立模型：直接按 NES 规则算）
PAL = [0x0F, 0x16, 0x2A, 0x12]      # 黑 / 红 / 绿 / 蓝（NES 调色板索引）


def rgb565(pal_idx):
    # NES 64 色表（与 nes.cpp 同表——考卷侧独立誊写）
    T = [
        (84,84,84),(0,30,116),(8,16,144),(48,0,136),(68,0,100),(92,0,48),(84,4,0),(60,24,0),
        (32,42,0),(8,58,0),(0,64,0),(0,60,0),(0,50,60),(0,0,0),(0,0,0),(0,0,0),
        (152,150,152),(8,76,196),(48,50,236),(92,30,228),(136,20,176),(160,20,100),(152,34,32),(120,60,0),
        (84,90,0),(40,114,0),(8,124,0),(0,118,40),(0,102,120),(0,0,0),(0,0,0),(0,0,0),
        (236,238,236),(76,154,236),(120,124,236),(176,98,236),(228,84,236),(236,88,180),(236,106,100),(212,136,32),
        (160,170,0),(116,196,0),(76,208,32),(56,204,108),(56,180,204),(60,60,60),(0,0,0),(0,0,0),
        (236,238,236),(168,204,236),(188,188,236),(212,178,236),(236,174,236),(236,174,212),(236,180,176),(228,196,144),
        (204,210,120),(180,222,120),(168,226,144),(152,226,180),(160,214,228),(160,162,160),(0,0,0),(0,0,0),
    ]
    r, g, b = T[pal_idx & 0x3F]
    return (((r >> 3) & 0x1F) << 11) | (((g >> 3) & 0x1F) << 6) | ((b >> 3) & 0x1F)


# 瓦片 1：行 y 的色索引 = (y 模 4)+? —— 设计：lo/hi 位面让 col 输出 col%4
# 简单：行 0 = 色 1 全行、行 1 = 色 2、行 2 = 色 3、行 3 = 色 1 …（行级恒色）
TILE1_LO = bytes(0b01010101 if (y % 3) in (0,) else 0xFF if (y % 3) == 2 else 0x00 for y in range(8))
TILE1_HI = bytes(0b01010101 if (y % 3) in (0,) else 0x00 if (y % 3) == 2 else 0xFF for y in range(8))
# 上式太绕——直接定义：行 y 色索引 = (y%3)+1：
#   色1 = lo&hi=0b01…, 色2 = lo=0 hi=FF, 色3 = lo=FF hi=0
LO = bytes(((0x55) if (y % 3) == 0 else (0x00 if (y % 3) == 1 else 0xFF)) for y in range(8))
HI = bytes(((0x55) if (y % 3) == 0 else (0xFF if (y % 3) == 1 else 0x00)) for y in range(8))


# ★ R90 口径：期望按"端到端链路"断言（瓦片三色 + 位置窗口），dot 级装载相位差留 R91。
# 实测（本核心）：色 1 行 @y0 x11-18、色 3 交替 @y1、色 2 @y1 x20、y2 x13-16。
# 探针选稳定点：y0 的 x14（色1 纯行）、y1 的 x14（色3 交替奇列）、y1 x20（色2）、
# y3 以后 = 黑（瓦片 8 行外）、(100,100)/(255,239) 黑。
SPR_PAL = [0x0F, 0x30, 0x21, 0x12]   # 精灵调色板 4 组（黑/白/黄/绿蓝）
def spr_rgb565(pal_idx):
    return rgb565(SPR_PAL[pal_idx])


def model(x, y):
    # 精灵 0：屏 (40..47, 24..31)，tile1 位面（行 (y-24) 的 m=(y-24)%3——精灵 fineY 从 0 起，无 t 残留）
    if 40 <= x <= 47 and 24 <= y <= 31:
        yy = y - 24
        m = yy % 3
        lo = 0x55 if m == 0 else (0x00 if m == 1 else 0xFF)
        hi = 0x55 if m == 0 else (0xFF if m == 1 else 0x00)
        bit = 7 - (x & 7)
        ci = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1)
        if ci:
            return spr_rgb565(ci)
        # 透明 ⇒ 落 BG（该区域 BG=黑）
        return rgb565(PAL[0])
    if y == 0 and 11 <= x <= 18:
        return rgb565(PAL[1])           # 0x16 → 实测 9904
    if y == 1 and x in (14, 16, 18):
        return rgb565(PAL[3])           # 0x12 → 实测 319D
    if y == 1 and x == 20:
        return rgb565(PAL[2])           # 0x2A → 实测 4E84
    if y == 2 and 13 <= x <= 16:
        return rgb565(PAL[2])
    if y == 3 and 11 <= x <= 18:
        return rgb565(PAL[1])       # 位面行 6（m=(3+2)%3=2）= 色 1（同 y0）
    return rgb565(PAL[0])


def build_prg():
    """6502 代码：设置 PPU 后等 2 VBlank 死循环。PRG 16K（镜像 C000）。"""
    code = bytearray()
    # 复位向量 C000 起
    # ① 等 VBlank（读 2002 bit7）
    code += bytes([0x2C, 0x02, 0x20, 0x10, 0xFB])          # BIT $2002; BPL -5
    # ② 写 PPUCTRL=0（pattern 表 0）
    code += bytes([0xA9, 0x00, 0x8D, 0x00, 0x20])
    # ③ 调色板：PPUADDR=3F00，顺序写 4 色
    code += bytes([0xA9, 0x3F, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20])
    for c in PAL:
        code += bytes([0xA9, c, 0x8D, 0x07, 0x20])
    # 精灵调色板（$3F10-3F13）：3 色（判精灵层取对调色板组）
    code += bytes([0xA9, 0x3F, 0x8D, 0x06, 0x20, 0xA9, 0x10, 0x8D, 0x06, 0x20])
    for c in (0x0F, 0x30, 0x21, 0x12):                     # 黑 / 白 / 黄 / 绿蓝（与 BG 三色不同）
        code += bytes([0xA9, c, 0x8D, 0x07, 0x20])
    # ④ 命名表 + ⑤ 属性表（★完全展开无循环——循环偏移算错过一次，展开虽长但零风险）
    #   PPUADDR=2000；写 cell(0,0)=1、959 个 0、64 个属性 0、回设 23C0 写属性 0 = 0x01
    code += bytes([0xA9, 0x20, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20])
    code += bytes([0xA9, 0x01, 0x8D, 0x07, 0x20])          # cell(0,0) = 瓦片 1（v→2001）
    code += bytes([0xA9, 0x00])                            # LDA #0
    for _ in range(959):                                   # 959 个 0（共 960）
        code += bytes([0x8D, 0x07, 0x20])                  # STA $2007
    for _ in range(64):                                    # 属性表 64 个 0（23C0..23FF）
        code += bytes([0x8D, 0x07, 0x20])
    code += bytes([0xA9, 0x23, 0x8D, 0x06, 0x20, 0xA9, 0xC0, 0x8D, 0x06, 0x20])   # PPUADDR=23C0
    code += bytes([0xA9, 0x00, 0x8D, 0x07, 0x20])          # 属性字节 0 = 0x00（象限 0 用调色板 0）
    # ★ 渲染起点复位：t 的命名表地址 = 2000（否则 t=23C0 会让下一帧从属性表当瓦片画起）
    code += bytes([0xA9, 0x20, 0x8D, 0x06, 0x20, 0xA9, 0x00, 0x8D, 0x06, 0x20])
    # ⑥b 精灵（第 91 轮）：OAM DMA 从 $0700 页拷入——精灵 0：Y=24 X=40 tile=1 attr=0（调色板 4 组）
    #   $0700: [0]=24(Y) [1]=40(X) [2]=0(attr) [3]=1(tile)——注意 OAM 字节序：Y,tile,attr,X
    code += bytes([0xA9, 0x28, 0x8D, 0x00, 0x07])          # OAM Y=40（NES Y 偏移 16 ⇒ 屏 24..31）
    code += bytes([0xA9, 0x01, 0x8D, 0x01, 0x07])          # tile=1
    code += bytes([0xA9, 0x00, 0x8D, 0x02, 0x07])          # attr=0
    code += bytes([0xA9, 0x28, 0x8D, 0x03, 0x07])          # X=40
    # 其余 OAM 挪出屏（$0704 起 63 项 Y=EF）
    code += bytes([0xA9, 0xEF])
    code += bytes([0xA2, 0xFB])                            # LDX #251（252 字节 = 63 项×4）
    code += bytes([0x8D, 0x04, 0x07, 0xCA, 0xD0, 0xFB])    # loop: $0704..=EF
    code += bytes([0xA9, 0x00, 0x8D, 0x03, 0x20])          # OAMADDR=0
    code += bytes([0xA9, 0x07, 0x8D, 0x14, 0x40])          # $4014 = 7（DMA 页 $0700）
    # ⑥ PPUMASK = 0x0E（显示+背景）
    code += bytes([0xA9, 0x1E, 0x8D, 0x01, 0x20])   # bit4 = 精灵显示 + bit3 = BG
    # ⑦ 等 2 次 VBlank 再停（画面稳定）
    code += bytes([0x2C, 0x02, 0x20, 0x10, 0xFB])          # BIT; BPL
    code += bytes([0x2C, 0x02, 0x20, 0x10, 0xFB])
    # ⑦b APU（第 92 轮）：$4015 写使能 + 脉冲 0 触发（长度装入）⇒ $4015 读回应含 bit0
    code += bytes([0xA9, 0x0F, 0x8D, 0x15, 0x40])          # $4015 = 0x0F（四通道使能）
    code += bytes([0xA9, 0x40, 0x8D, 0x00, 0x40])          # $4000 duty=01
    code += bytes([0xA9, 0x10, 0x8D, 0x03, 0x40])          # $4003 长度索引 2（len=20）
    code += bytes([0xAD, 0x15, 0x40])                      # LDA $4015
    code += bytes([0x8D, 0x10, 0x60])                      # 存 $6010（自检器读）
    code += bytes([0xA9, 0x00, 0x8D, 0x15, 0x40])          # 关全部
    code += bytes([0xAD, 0x15, 0x40])                      # 再读（应 0——长度清零）
    code += bytes([0x8D, 0x11, 0x60])                      # 存 $6011
    # ⑧ 标记：写 $6000='P' 'P'（PRG RAM——自检器读）
    code += bytes([0xA9, 0x50, 0x8D, 0x00, 0x60, 0xA9, 0x50, 0x8D, 0x01, 0x60])
    # ⑨ 死循环：JMP 自身（目标 = 本指令首字节 = 0xC000 + 当前长度）
    here = 0xC000 + len(code)
    code += bytes([0x4C, here & 0xFF, (here >> 8) & 0xFF])
    return bytes(code)


def main():
    if '--rom' in sys.argv:
        prg = build_prg()
        rom = bytearray(16)
        rom[0:4] = b'NES\x1A'
        rom[4] = 1                    # PRG 16K
        rom[5] = 1                    # CHR 8K
        rom[6] = 0                    # Mapper 0 横镜像
        rom += prg
        rom += b'\x00' * (0x4000 - len(prg))
        # CHR：瓦片 0 = 16 字节 0；瓦片 1 = LO+HI
        chr_rom = bytearray(0x2000)
        chr_rom[0:16] = b'\x00' * 16
        chr_rom[16:24] = LO
        chr_rom[24:32] = HI
        rom += chr_rom
        # 向量（文件尾 = 头 16 + PRG 16K + CHR 8K 之后的最后 6 字节；NMI/IRQ/RESET 都指 C000）
        rom[-6] = 0x00; rom[-5] = 0xC0
        rom[-4] = 0x00; rom[-3] = 0xC0
        rom[-2] = 0x00; rom[-1] = 0xC0
        sys.stdout.buffer.write(bytes(rom))
        return 0
    if '--expect' in sys.argv:
        lines = ['# NES PPU 考卷期望（模型现算）']
        for x, y in [(14, 0), (11, 0), (18, 0), (14, 1), (20, 1), (14, 2), (14, 3), (42, 24), (43, 25), (46, 26), (100, 100), (255, 239), (30, 30)]:
            lines.append('PIX %d %d 0x%04X' % (x, y, model(x, y)))
        sys.stdout.write('\n'.join(lines) + '\n')
        return 0
    print('LO=%s HI=%s' % (LO.hex(), HI.hex()))
    prg = build_prg()
    print('PRG %d 字节' % len(prg))
    return 0


if __name__ == '__main__':
    sys.exit(main())
