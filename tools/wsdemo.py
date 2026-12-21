#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""wsdemo.py —— 第 125 轮：WSC（V30MZ + WSC 显示控制器）**自显示演示 ROM** 生成器。

为什么需要它：gba/hmds-wsctest.wsc 这类文件是"考卷夹具"——画面由 C++ 考卷代码直接写
VRAM/调色板端口构造，ROM 自身**没有任何初始化显示的代码**，所以 `--play` 跑出来必然全黑
（R124 实测非黑 0.00%）。本脚本生成一份会自己开显示的 ROM：上电后自己写调色板 / 图块 /
屏幕 map / 显示控制口，然后进主循环按 VBlank 递增 BG 横向滚动寄存器（确定性动画）。

★ 显示参数全部照 src/core/wsc.cpp 的 RenderFrame()/Reset() 与 tools/ref/wstech24.txt 逐条核对，
  不凭印象。

端口清单（本 ROM 实际写到的）：
  $00 显示控制     bit0=BG / bit1=FG / bit2=精灵 / bit3=精灵窗 / bit4-5=FG 窗      [§10 $00]
  $01 背景色       bit0-3=色号 / bit4-7=调色板组（WSC）                              [§10 $01]
  $07 屏幕基址     bit2-0 = BG map base<<12（本 ROM 写 1 ⇒ $1000）；bit6-4 = FG      [§10 $07]
  $10/$11          BG 横向/纵向滚动（本 ROM：$10 每帧 +1 = 动画）                    [§10 $10/$11]
  $14 LCD 控制     bit0 = LCD 使能（复位值已是 1；显式再写一次）                      [§10 $14]
  $60 视频模式     bit7=16/4 色、bit6=彩色、bit5=packed                              [§10 $60]
                   0xE0 = 16 色 packed（本脚本默认）；0x40 = 4 色（--mode 4 备用）
  $B6 中断状态     bit6 = VBlank 标志（主循环轮询它做帧同步，写完清 0）              [§7]

关键内存地址（段 0 = 64KB 内部 RAM，本 ROM 全程 DS=SS=0）：
  $1000-$17FF  BG 屏幕 map：32×32 条目 × 2 字节，条目 = 瓦片号(bit0-8)
               | 调色板(bit9-12) | 图块 bank(bit13) | H/V 翻转(bit14/15)
  $2000-$2FFF  4 色图块区（2bpp planar，每瓦片 16 字节；--mode 4 用）
  $4000-$5FFF  16 色图块区 bank0（4bpp packed，每瓦片 32 字节；默认模式用）
  $FE00-$FFFF  调色板：16 组 × 16 色 × 2 字节 = BGR444（低 4=蓝、中 4=绿、高 4=红）
  ★ 复位 SP=0xFFFE 正压在 $FE00 调色板末 2 字节上 ⇒ 本 ROM 开头先把栈迁到 $C000。

★ 本 ROM 刻意避开的两种编码（核的实现与 x86 不符，见报告 R125 的 bug 清单）：
  1) 组 1 ALU：80/81/83 —— wsc.cpp Step() 里 `int fn = -1;` 只在 00-3D 操作码族里被赋值，
     80/81/83 三个 case 直接拿 fn 去调 Alu8/Alu16 ⇒ fn 恒为 -1 ⇒ 走 Alu 的 default 分支
     = **一律按 SUB 算并写回**（所以 `cmp r/m,imm` 会破坏目的操作数！）。
     本 ROM 因此只用累加器立即数形（04/0C/14/1C/24/2C/34/3C/3D）与寄存器-寄存器形（00-3B）。
  2) Jcc 条件表：核按 `switch (c >> 1)` 取 (O,S,Z,C,BE,L,LE)，而 x86 的 0x70-0x7F 里
     bit0 是"取反"、高位是 (O,B,Z,BE,S,P,L,LE) ⇒ 只有 0x70/71/74/75 与 x86 一致
     （0x72 被当成 JS、0x76 被当成 JC……）。本 ROM 只用了 0x74/0x75（JZ/JNZ，两者一致），
     外加 `cmp ax,16` 后的 0x72（此时 CF 与 SF 必然同号，两种解释结果相同，故既符合 x86
     也能在本核跑对）。

ROM 布局：8 × 64KB bank = 512KB（4Mbit，与头 byte4=0x02 相符）。
  段 2 初值 $C2=$FF ⇒ bank = $FF % 8 = 7 = **末 bank**，故代码放在 bank7 偏移 0（CS=0x2000, IP=0）。
  头 = ROM 末 10 字节（wstech24 §6）：byte1=01（WSC 彩色）、byte4=02（4Mbit）、byte6=04（bit2 恒 1）、
  byte8-9 = 除末 2 字节外全部字节之和。

用法：
  python tools/wsdemo.py --out gba/hmds-wscdemo.wsc      # 生成 ROM（默认 16 色）
  python tools/wsdemo.py --mode 4 --out <路径>            # 备用：4 色 2bpp planar 模式
  python tools/wsdemo.py --listing --out <路径>           # 同时打印代码清单
  python tools/wsdemo.py --probe <目录>                   # 生成两个核 bug 取证探针 ROM

验收（第 125 轮口径，判定工具 tools/playstat.py）：
  hmds.exe --play <rom> --play-core wsc --play-frames 60 --play-hash --play-shot <前缀>
  ★ 外壳会给 --play-shot 的值**再追加** ".bmp"（main.cpp: snprintf("%s.bmp")），
    所以传 "x.bmp" 实际落地是 "x.bmp.bmp"——验收时按此重命名即可。
"""
import os
import sys

BANKS = 8                    # 8 × 64KB = 512KB = 4Mbit
CODE_BANK = BANKS - 1        # 段2 初值 $C2=$FF ⇒ bank = $FF % BANKS = 末 bank
CODE_BASE = CODE_BANK * 0x10000

MAP_BASE = 0x1000            # BG 屏幕 map（$07 低 3 位 = 1）
TILE16_BASE = 0x4000         # 16 色图块 bank0
TILE4_BASE = 0x2000          # 4 色图块
PAL_BASE = 0xFE00            # 调色板（16 组 × 16 色 × 2B）


# ============================== 顺序装配器 ==============================
class Asm:
    """只追加字节的顺序装配（★ 无空洞——R104b 教训：单字节 0x00 空洞会被解码成
    ADD [bx+si],al 吞掉后续指令），带 8/16 位相对跳转回填与清单注释。"""

    def __init__(self):
        self.code = bytearray()
        self.lbl = {}
        self.fix = []            # (rel 字段位置, 标签, 宽度 8/16)
        self.notes = []          # (偏移, 说明)

    # ---- 基础 ----
    def emit(self, *bs):
        for b in bs:
            self.code.append(b & 0xFF)

    def note(self, text):
        self.notes.append((len(self.code), text))

    def label(self, name):
        assert name not in self.lbl, '标签重复：%s' % name
        self.lbl[name] = len(self.code)

    # ---- 相对跳转（先占位，resolve() 回填）----
    def jmp8(self, name):
        self.emit(0xEB, 0x00)
        self.fix.append((len(self.code) - 1, name, 8))

    def jcc8(self, op, name):
        self.emit(op, 0x00)
        self.fix.append((len(self.code) - 1, name, 8))

    def jmp16(self, name):
        self.emit(0xE9, 0x00, 0x00)
        self.fix.append((len(self.code) - 2, name, 16))

    def resolve(self):
        for pos, name, w in self.fix:
            assert name in self.lbl, '未定义标签：%s' % name
            d = self.lbl[name] - (pos + (1 if w == 8 else 2))    # rel = 目标 - 下一条指令
            if w == 8:
                assert -128 <= d <= 127, 'rel8 越界：%s=%d' % (name, d)
                self.code[pos] = d & 0xFF
            else:
                self.code[pos] = d & 0xFF
                self.code[pos + 1] = (d >> 8) & 0xFF
        return bytes(self.code)

    # ---- 指令助手（编码逐条按 8086 手册核对；核实际实现的子集见 wsc.cpp Step()）----
    # ★ 组 1（80/81/83）在本核里 fn 恒 -1 ⇒ 一律 SUB+写回，本脚本一律不用；
    #   8 位立即数运算统一走累加器形（04/0C/14/1C/24/2C/34/3C），16 位比较走 3D。
    def mov_al(self, v):          self.emit(0xB0, v)                  # mov al,imm8
    def mov_bl(self, v):          self.emit(0xB3, v)                  # mov bl,imm8
    def mov_ax(self, v):          self.emit(0xB8, v & 0xFF, v >> 8)   # mov ax,imm16
    def mov_cx(self, v):          self.emit(0xB9, v & 0xFF, v >> 8)   # mov cx,imm16
    def mov_dx(self, v):          self.emit(0xBA, v & 0xFF, v >> 8)   # mov dx,imm16
    def mov_bp(self, v):          self.emit(0xBD, v & 0xFF, v >> 8)   # mov bp,imm16
    def mov_si(self, v):          self.emit(0xBE, v & 0xFF, v >> 8)   # mov si,imm16
    def mov_di(self, v):          self.emit(0xBF, v & 0xFF, v >> 8)   # mov di,imm16
    def mov_al_bl(self):          self.emit(0x8A, 0xC3)               # mov al,bl
    def mov_bl_al(self):          self.emit(0x88, 0xC3)               # mov bl,al
    def mov_bh_bl(self):          self.emit(0x8A, 0xFB)               # mov bh,bl
    def mov_dl_al(self):          self.emit(0x88, 0xC2)               # mov dl,al
    def out(self, port):          self.emit(0xE6, port)               # out imm8,al
    def in_al(self, port):        self.emit(0xE4, port)               # in al,imm8
    def add_al_al(self):          self.emit(0x02, 0xC0)               # add al,al
    def add_al(self, v):          self.emit(0x04, v)                  # add al,imm8
    def and_al(self, v):          self.emit(0x24, v)                  # and al,imm8
    def sub_al_bl(self):          self.emit(0x2A, 0xC3)               # sub al,bl
    def or_al_bl(self):           self.emit(0x08, 0xD8)               # or al,bl
    def or_al_dl(self):           self.emit(0x08, 0xD0)               # or al,dl
    def cmp_ax(self, v):          self.emit(0x3D, v & 0xFF, v >> 8)   # cmp ax,imm16
    def add_di_bp(self):          self.emit(0x01, 0xEF)               # add di,bp
    def add_di_si(self):          self.emit(0x01, 0xF7)               # add di,si
    def inc_ax(self):             self.emit(0x40)                     # inc ax
    def inc_di(self):             self.emit(0x47)                     # inc di
    def dec_cx(self):             self.emit(0x49)                     # dec cx
    def dec_dx(self):             self.emit(0x4A)                     # dec dx
    def st_di_al(self):           self.emit(0x88, 0x05)               # mov [di],al
    def st_di_al8(self, d):       self.emit(0x88, 0x45, d)            # mov [di+d],al
    def st_di_bh(self):           self.emit(0x88, 0x3D)               # mov [di],bh
    def st_di_0(self, d):         self.emit(0xC6, 0x45, d, 0x00)      # mov byte [di+d],0
    def st_di_imm8(self, d, v):   self.emit(0xC6, 0x45, d, v)         # mov byte [di+d],imm8
    def st_di_imm8_0(self, v):    self.emit(0xC6, 0x05, v)            # mov byte [di],imm8


# ============================== 公共段 ==============================
def _prologue(a):
    """① 关显示 + ② 迁栈（16 色/4 色两种模式共用）。"""
    a.note('① 关显示：$00=0（BG/FG/精灵全关）——先关再改 VRAM，避免半截画面')
    a.mov_al(0x00)
    a.out(0x00)

    a.note('② 迁栈：SS=0、SP=0xC000。★ 复位 SP=0xFFFE 正压在 $FE00 调色板末 2 字节上，'
           '一旦 push/中断压栈就踩掉 palette15 的色14/15')
    a.mov_ax(0x0000)                  # mov ax,0
    a.emit(0x8E, 0xD0)                # mov ss,ax
    a.emit(0xBC, 0x00, 0xC0)          # mov sp,0xC000


def _tail(a):
    """⑥ 开显示 + ⑦ 主循环（每帧 VBlank 同步递增 BG 横向滚动）。"""
    a.note('⑥ 开显示：$00=1 只开 BG 层（本 ROM 不用 FG/精灵）；$14=1 LCD 使能')
    a.mov_al(0x01)
    a.out(0x00)
    a.mov_al(0x01)
    a.out(0x14)

    a.note('⑦ 主循环：轮询 $B6 bit6（VBlank 标志）→ 清标志 → BG 横向滚动 +1（确定性动画，'
           '每帧恰好一次）')
    a.label('main')
    a.label('wait')
    a.in_al(0xB6)                     # in al,$B6
    a.and_al(0x40)                    # and al,0x40
    a.jcc8(0x74, 'wait')              # jz wait
    a.emit(0x30, 0xC0)                # xor al,al
    a.out(0xB6)                       # out $B6,al —— 清 VBlank 标志
    a.in_al(0x10)                     # in al,$10 —— 读当前 BG 滚动 X
    a.add_al(0x01)                    # add al,1
    a.out(0x10)                       # out $10,al
    a.jmp16('main')


def _palette_step(a):
    """调色板一个条目的算术（不用查表）：BGR444 = r=i、g=15-i、b=(i&3)*4。
    入口：AX = i（1..15，AH 必须为 0）、DI = 目标地址。
    出口：AL 写进 [DI]（低字节 = (g<<4)|b）、BH 写进 [DI+1]（高字节 = r），AX 被破坏。
    ★ 核没实现 SHL，只能 add al,al 连做 4 次；也没实现 TEST，判零一律 and+jcc。"""
    a.mov_bl_al()                     # mov bl,al       → BL = i（备份）
    a.mov_bh_bl()                     # mov bh,bl       → BH = r = i（高字节）
    a.mov_al_bl()                     # mov al,bl       → al = i
    a.and_al(0x03)                    # and al,3
    a.add_al_al()                     # add al,al
    a.add_al_al()                     # add al,al       → al = (i&3)*4（蓝）
    a.mov_dl_al()                     # mov dl,al       （暂存蓝）
    a.mov_al(15)                      # mov al,15
    a.sub_al_bl()                     # sub al,bl       → al = 15-i（绿）
    for _ in range(4):
        a.add_al_al()                 # add al,al ×4    → (15-i)<<4
    a.or_al_dl()                      # or al,dl        → 低字节 = (g<<4)|b
    a.st_di_al()                      # mov [di],al
    a.inc_di()
    a.st_di_bh()                      # mov [di],bh     → 高字节 = r
    a.inc_di()


def _palette_restore_ax(a):
    """调色板循环尾：AL 已被算术破坏，用 BL 里的 i 复原 AX，再自增/比较。"""
    a.mov_al_bl()                     # mov al,bl       → AX = i（AH 全程为 0）
    a.inc_ax()                        # inc ax
    a.cmp_ax(16)                      # cmp ax,16


# ============================== 16 色 packed（默认） ==============================
def build16():
    a = Asm()
    _prologue(a)

    a.note('③ 显示控制：$60=0xE0（bit7=16 色 / bit6=彩色 / bit5=packed）；'
           '$07=1 ⇒ BG map base=$1000；$10/$11=0 滚动归零')
    a.mov_al(0xE0)
    a.out(0x60)
    a.mov_al(0x01)
    a.out(0x07)
    a.mov_al(0x00)
    a.out(0x10)
    a.out(0x11)

    a.note('④ 调色板 $FE00（组 0，BGR444）：色0 = $0000 黑（同时被 $01=0 当背景色），'
           '色1..15 = 彩虹（r=i, g=15-i, b=(i&3)*4）')
    a.mov_di(PAL_BASE)
    a.st_di_0(0)                      # $FE00 低字节
    a.st_di_0(1)                      # $FE01 高字节 ⇒ 色0 = 0x0000
    a.mov_di(PAL_BASE + 2)            # 色1 起
    a.mov_ax(0x0001)                  # i = 1
    a.label('pal')
    _palette_step(a)
    _palette_restore_ax(a)
    a.jcc8(0x72, 'pal')               # jb pal（1..15 共 15 个条目；ax=16 时退出）

    a.note('⑤ 图块 $4000（16 色 4bpp，每瓦片 32 字节）：tile t(1..15) = 32 字节全 0x11*t 的纯色块；'
           'tile0 保持全零 = 全透明（map 条目绝不指向它）')
    a.mov_di(TILE16_BASE + 0x20)      # tile1 起点（tile0 在 $4000 留空）
    a.mov_ax(0x0001)                  # t = 1
    a.label('tile')
    a.mov_bl_al()                     # mov bl,al → BL = t
    a.mov_al_bl()                     # mov al,bl
    for _ in range(4):
        a.add_al_al()                 # add al,al ×4 → t<<4
    a.or_al_bl()                      # or al,bl → 0x11*t = (t<<4)|t（4bpp 高低半字节同色）
    a.mov_cx(32)
    a.label('t32')
    a.st_di_al()                      # mov [di],al
    a.inc_di()
    a.dec_cx()
    a.jcc8(0x75, 't32')               # jnz t32
    a.mov_al_bl()                     # 复原 AL = t（AL 未被内层循环改动，这行只为对称保险）
    a.inc_ax()                        # inc ax
    a.cmp_ax(16)
    a.jcc8(0x72, 'tile')              # jb tile

    a.note('⑥ 屏幕 map $1000（32×32 条目 = 整屏 + 滚动余量）：2×2 瓦片（16×16 px）一个色块，'
           '色号 1..15 循环，行对之间错开 1 格 ⇒ 斜向彩色块阵')
    a.mov_di(MAP_BASE)
    a.mov_bp(0x40)                    # BP = 一行 32 条目 = 64 字节（避开 83 /r 的 add di,imm）
    a.mov_dx(16)                      # 16 个"行对"
    a.mov_ax(0x0001)                  # 色号 = 1（AX 就是色号，AL 直接当数据字节）
    a.label('rowp')
    a.mov_cx(16)                      # 每行 16 个双列块（=32 瓦片）
    a.label('colp')
    a.st_di_al()                      # 行0 条目0 低字节 = 瓦片号 = 色号
    a.st_di_0(1)                      # 行0 条目0 高字节 = 0（调色板0/bank0/不翻转）
    a.st_di_al8(2)                    # 行0 条目1
    a.st_di_0(3)
    a.st_di_al8(0x40)                 # 行1 条目0（+64B = 32 条目）
    a.st_di_0(0x41)
    a.st_di_al8(0x42)                 # 行1 条目1
    a.st_di_0(0x43)
    a.inc_di()
    a.inc_di()
    a.inc_di()
    a.inc_di()                        # add di,4（两个条目）
    a.inc_ax()                        # 色号 +1
    a.cmp_ax(16)
    a.jcc8(0x72, 'nsk')               # jb nsk（<16 就不回卷）
    a.mov_ax(0x0001)                  # 回卷到 1（0 = 透明色，不用）
    a.label('nsk')
    a.dec_cx()
    a.jcc8(0x75, 'colp')              # jnz colp
    a.add_di_bp()                     # add di,bp（跳过本行对已写的第二行）
    a.dec_dx()
    a.jcc8(0x75, 'rowp')              # jnz rowp

    _tail(a)
    return a


# ============================== 4 色 2bpp planar（备用） ==============================
def build4():
    """备用模式：$60=0x40（bit7=0 ⇒ 核走 4 色 2bpp planar 分支）。
    4 色模式一屏只有 4 色，但 map 条目的调色板位（bit9-12）可选 16 组 ⇒ 用 16 组各出一色。"""
    a = Asm()
    _prologue(a)

    a.note('③ 显示控制：$60=0x40（bit7=0 ⇒ 4 色 2bpp）；$07=1 ⇒ BG map base=$1000；滚动归零')
    a.mov_al(0x40)
    a.out(0x60)
    a.mov_al(0x01)
    a.out(0x07)
    a.mov_al(0x00)
    a.out(0x10)
    a.out(0x11)

    a.note('④ 调色板：16 组各只写色1（色0 在 WSC 恒透明）——组 p 的色1 地址 = $FE00+p*32+2，'
           '颜色 = r=p, g=15-p, b=(p&3)*4')
    a.mov_di(PAL_BASE + 2)
    a.mov_si(0x1E)                    # SI = 30：每组 32 字节，但 _palette_step 已写掉 2 字节
                                      #   （DI 自增 2）⇒ 这里只补 30（避开 83 /r 的 add di,imm）
    a.mov_ax(0x0000)                  # p = 0
    a.label('pal4')
    _palette_step(a)
    _palette_restore_ax(a)            # AX = p+1
    a.jcc8(0x73, 'pal4end')           # jae pal4end（p+1 >= 16 收工；此处 CF 与 SF 同号，
                                      #   故 x86 的 JAE 与本核的 JNS 判定一致）
    a.add_di_si()                     # add di,si（下一组）
    a.jmp8('pal4')                    # 继续
    a.label('pal4end')

    a.note('⑤ 图块 $2000（4 色 2bpp planar，每瓦片 16 字节）：tile1 = 纯色1'
           '（plane0=0xFF / plane1=0x00，8 行交替）')
    a.mov_di(TILE4_BASE + 0x10)       # tile1 起点
    a.mov_cx(8)
    a.label('t4')
    a.st_di_imm8_0(0xFF)              # mov byte [di],0xFF（plane0 全 1）
    a.inc_di()
    a.st_di_imm8_0(0x00)              # mov byte [di],0x00（plane1 全 0 ⇒ 像素值 = 1）
    a.inc_di()
    a.dec_cx()
    a.jcc8(0x75, 't4')                # jnz t4

    a.note('⑥ 屏幕 map $1000：条目 = tile1 | pal<<9 ⇒ 低字节=1、高字节=pal<<1；'
           '2×2 瓦片一个色块，组号 0..15 循环（16 个颜色）')
    a.mov_di(MAP_BASE)
    a.mov_bp(0x40)
    a.mov_dx(16)
    a.mov_ax(0x0000)                  # 组号 = 0
    a.label('rowp4')
    a.mov_cx(16)
    a.label('colp4')
    a.mov_bl_al()                     # mov bl,al → BL = 组号
    a.add_al_al()                     # al = pal<<1（条目 bit9 = 高字节 bit1）
    a.st_di_imm8_0(0x01)              # 行0 条目0 低字节 = 瓦片1
    a.st_di_al8(1)
    a.st_di_imm8(2, 0x01)             # 行0 条目1
    a.st_di_al8(3)
    a.st_di_imm8(0x40, 0x01)          # 行1 条目0
    a.st_di_al8(0x41)
    a.st_di_imm8(0x42, 0x01)          # 行1 条目1
    a.st_di_al8(0x43)
    a.inc_di()
    a.inc_di()
    a.inc_di()
    a.inc_di()
    a.mov_al_bl()                     # 复原 AL = 组号
    a.inc_ax()
    a.cmp_ax(16)
    a.jcc8(0x72, 'nsk4')              # jb nsk4
    a.mov_ax(0x0000)                  # 回卷到 0
    a.label('nsk4')
    a.dec_cx()
    a.jcc8(0x75, 'colp4')             # jnz colp4
    a.add_di_bp()
    a.dec_dx()
    a.jcc8(0x75, 'rowp4')             # jnz rowp4

    _tail(a)
    return a


# ============================== 探针 ROM（核 bug 取证） ==============================
# 用途：把"核的 80/81/83 与 Jcc 与 x86 不符"这两条结论做成**可复现**的画面判据——
#   跑 2 帧截图，看背景色：绿 = 按 x86 正确语义执行，红 = 走了本核的错误分支。
#   生成：python tools/wsdemo.py --probe <目录>  ⇒ probe_alu.wsc / probe_jcc.wsc

def _probe_color(a, lo, hi):
    """写调色板组0 色0（= 背景色）为 BGR444 词 (hi<<8)|lo。"""
    a.emit(0xC6, 0x06, 0x00, 0xFE, lo)    # mov byte [0xFE00],lo
    a.emit(0xC6, 0x06, 0x01, 0xFE, hi)    # mov byte [0xFE01],hi


def _probe_show(a):
    """背景色取调色板组0 色0，开 LCD，然后自旋。"""
    a.mov_al(0x00)
    a.out(0x01)                           # $01 = 0 ⇒ 背景色 = palette0[0]
    a.mov_al(0x01)
    a.out(0x14)                           # LCD 开
    a.label('spin')
    a.jmp8('spin')


def build_probe_alu():
    """组 1 ALU 探针：`cmp bl,3` 在 x86 里只改标志（BL 仍 7 ⇒ 绿）；
    本核 80 /7 的 fn 恒 -1 ⇒ 按 SUB 算并写回（BL = 4 ⇒ 红）。"""
    a = Asm()
    a.note('组 1 探针：cmp bl,3 后 BL 应为 7（绿）；若被写成 4 则红')
    a.mov_bl(0x07)                        # mov bl,7
    a.emit(0x80, 0xFB, 0x03)              # cmp bl,3  ← 组 1（本核 fn=-1 ⇒ SUB 并写回）
    a.mov_al_bl()                         # mov al,bl
    a.emit(0x3C, 0x07)                    # cmp al,7（累加器形，本核正确）
    a.jcc8(0x74, 'alu_ok')                # je alu_ok
    _probe_color(a, 0x00, 0x0F)           # 红 0x0F00（BL 被破坏）
    a.jmp8('alu_show')
    a.label('alu_ok')
    _probe_color(a, 0xE0, 0x00)           # 绿 0x00E0（BL 完好）
    a.label('alu_show')
    _probe_show(a)
    return a


def build_probe_jcc():
    """Jcc 探针：0x72 在 x86 是 JB（CF=0 ⇒ 不跳 ⇒ 绿）；本核按 `c>>1` 取条件 = JS
    （SF=1 ⇒ 跳 ⇒ 红）。用 al=0x80 与 0 比较制造 SF=1 且 CF=0。"""
    a = Asm()
    a.note('Jcc 探针：cmp al,0 后 SF=1、CF=0；0x72 若按 x86 JB 则不跳（绿），按本核 JS 则跳（红）')
    a.mov_al(0x80)                        # mov al,0x80
    a.emit(0x3C, 0x00)                    # cmp al,0 ⇒ 0x80-0 = 0x80：SF=1、CF=0
    a.jcc8(0x72, 'jcc_bad')               # jb（x86）/ js（本核）
    _probe_color(a, 0xE0, 0x00)           # 绿：按 x86 不跳
    a.jmp8('jcc_show')
    a.label('jcc_bad')
    _probe_color(a, 0x00, 0x0F)           # 红：按本核跳了
    a.label('jcc_show')
    _probe_show(a)
    return a


# ============================== ROM 装配 ==============================
def build_rom(code):
    """2 的幂 bank 数 + 末 bank 放代码 + wstech24 §6 的 10 字节头与校验和。"""
    assert len(code) <= 0x10000, '代码超出 64KB bank'
    blob = bytearray(BANKS * 0x10000)
    blob[CODE_BASE:CODE_BASE + len(code)] = code
    hdr = bytearray(10)
    hdr[0] = 0x51     # Developer ID（沿用 wscexam 的取值）
    hdr[1] = 0x01     # 最低支持系统 = 01 WS Color（核按这一字节置 colorMode）
    hdr[2] = 0x00     # 卡带编号
    hdr[3] = 0x00
    hdr[4] = 0x02     # ROM Size = 02 4Mbit（8 bank × 64KB = 512KB）
    hdr[5] = 0x00     # 无 SRAM/EEPROM
    hdr[6] = 0x04     # bit2 恒 1
    hdr[7] = 0x00     # 无 RTC
    blob[-10:] = hdr
    cs = sum(blob[:-2]) & 0xFFFF          # §6：除末 2 字节外全部字节之和
    blob[-2] = cs & 0xFF
    blob[-1] = cs >> 8
    return bytes(blob)


def print_listing(a):
    code = bytes(a.code)
    marks = list(a.notes) + [(len(code), '（代码结束）')]
    for k in range(len(marks)):
        off, text = marks[k]
        end = marks[k + 1][0] if k + 1 < len(marks) else len(code)
        print('%04X  %s' % (off, text))
        for j in range(off, end, 16):
            print('        ' + ' '.join('%02X' % b for b in code[j:min(j + 16, end)]))


def main(argv):
    out = None
    mode = 16
    listing = False
    probe = None
    i = 0
    while i < len(argv):
        w = argv[i]
        if w == '--out' and i + 1 < len(argv):
            out = argv[i + 1]; i += 2
        elif w == '--mode' and i + 1 < len(argv):
            mode = int(argv[i + 1]); i += 2
        elif w == '--probe' and i + 1 < len(argv):
            probe = argv[i + 1]; i += 2
        elif w == '--listing':
            listing = True; i += 1
        else:
            print(__doc__)
            return 2

    if probe is not None:                       # 取证探针：生成两个小 ROM
        os.makedirs(probe, exist_ok=True)
        for name, builder in (('probe_alu.wsc', build_probe_alu),
                              ('probe_jcc.wsc', build_probe_jcc)):
            p = os.path.join(probe, name)
            with open(p, 'wb') as f:
                f.write(build_rom(builder().resolve()))
            print('→ %s' % p)
        print('跑法：hmds.exe --play <rom> --play-core wsc --play-frames 2 --play-shot <前缀>')
        print('判读：截图背景色为绿(#00E0 → #00FF00) = 按 x86 正确语义；红(#0F00 → #FF0000) = 走了核的错误分支')
        return 0

    if out is None:
        print(__doc__)
        return 2
    if mode not in (4, 16):
        print('--mode 只支持 4 或 16（给的是 %d）' % mode)
        return 2

    asm = build16() if mode == 16 else build4()
    code = asm.resolve()
    rom = build_rom(code)
    if listing:
        print_listing(asm)
        print('')
    print('WSC 自显示演示 ROM：%d 色模式，代码 %d 字节，ROM %d KB（%d bank），'
          '代码在 bank%d 偏移 0（CS=0x2000/IP=0）'
          % (mode, len(code), len(rom) // 1024, BANKS, CODE_BANK))
    d = os.path.dirname(os.path.abspath(out))
    if d and not os.path.isdir(d):
        os.makedirs(d, exist_ok=True)
    with open(out, 'wb') as f:
        f.write(rom)
    print('→ %s' % out)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
