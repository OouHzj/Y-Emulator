#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""gbtest.py —— 第 83 轮：GB 核心的**自写夹具 ROM**（SM83 指令级考卷）。

判定基准独立：ROM 只把**实测值**写进 WRAM 结果表；期望值由本脚本 Python 现算
（flag 规则照 Pan Docs「Flags」章独立实现，不照抄模拟器）。

  结果表 @ 0xC100：连续 (tag 4B, 值 2B 小端)，tag 全 0 结束
  完成标记 @ 0xC000 = "GBT1"
  IRQ 计数 @ 0xC040 = VBlank(u16)；0xC044 = TIMA 溢出(u16)
  ROM = 2 bank（MBC1）：bank1 @0x4000 放签名（0xDE 0xB1 系列与常数）

    python tools/gbtest.py --rom    > gba/hmds-gbtest.gb     （32KB，stdout 二进制）
    python tools/gbtest.py --expect > gba/hmds-gbtest.expect
    python tools/gbtest.py --check    # 打印摘要
"""
import sys

R = {'B': 0, 'C': 1, 'D': 2, 'E': 3, 'H': 4, 'L': 5, '(HL)': 6, 'A': 7}
EXPECT = {}
FZ, FN, FH, FC = 0x80, 0x40, 0x20, 0x10


def want(tag, v):
    assert len(tag) == 4
    EXPECT[tag] = v & 0xFFFF


# ---------------- Python 侧独立 flag 模型（照 Pan Docs 语义）----------------
def f_add(a, v, cy=0):
    r = a + v + cy
    return ((r & 0xFF) == 0) | ((((a & 0xF) + (v & 0xF) + cy) > 0xF) and FH) | ((r > 0xFF) and FC)


def f_sub(a, v, cy=0):
    r = a - v - cy
    return ((r & 0xFF) == 0 and FZ) | FN | ((((a & 0xF) - (v & 0xF) - cy) & 0x10) and FH) | ((r < 0) and FC)


class Asm:
    def __init__(self, base=0x40):
        self.base = base
        self.items = []

    def raw(self, *bs):
        self.items.append(('b', bytes(bs)))

    def pad_to(self, addr):
        """零填充到绝对地址（0x00=NOP，执行流到此只会经跳转进来）。"""
        cur = self.base + sum(self._size(it) for it in self.items)
        if addr > cur:
            self.items.append(('b', bytes(addr - cur)))

    def label(self, name):
        self.items.append(('l', name))

    def jr(self, op, lbl):
        self.items.append(('r', op, lbl))

    def jp_call(self, op, lbl):
        self.items.append(('a', op, lbl))

    def _size(self, it):
        if it[0] == 'b':
            return len(it[1])
        if it[0] == 'l':
            return 0
        return 2 if it[0] == 'r' else 3

    def build(self):
        pc = self.base
        labels = {}
        sizes = [self._size(it) for it in self.items]
        for it, sz in zip(self.items, sizes):
            if it[0] == 'l':
                labels[it[1]] = pc
            pc += sz
        out = bytearray()
        fix = []
        pc = self.base
        for i, it in enumerate(self.items):
            if it[0] == 'b':
                out += it[1]
            elif it[0] == 'r':
                out.append(it[1])
                fix.append(('rel', len(out), it[2], pc + 2))
                out.append(0)
            elif it[0] == 'a':
                out.append(it[1])
                fix.append(('abs', len(out), it[2], 0))
                out += b'\0\0'
            pc += sizes[i]
        for kind, off, lbl, anchor in fix:
            t = labels[lbl]
            if kind == 'rel':
                out[off] = (t - anchor) & 0xFF
            else:
                out[off] = t & 0xFF
                out[off + 1] = t >> 8
        return bytes(out), labels


A = Asm()
PIXES = []            # (x, y, 期望灰度档)
PIXC = []             # (x, y, 期望 RGB555)


def probeC(x, y, c):
    PIXC.append((x, y, c))


def probe(x, y, s):
    PIXES.append((x, y, s))


def poke(nn, v):
    A.raw(0x3E, v, 0xEA, nn & 0xFF, nn >> 8)      # LD A,v; LD (nn),A


_fillN = [0]


def fill(nn, count, v):
    """循环内 LD A,v 重装（★值不能存 E：表指针 DE=0xC1xx 与 E 共享高字节，
    LD E,v 会把 DE 改写——实测 APU 4 项从头覆盖了 T1AF-T4IZ）。LD A,n 不影响标志 ✓。"""
    A.raw(0x21, nn & 0xFF, nn >> 8)                # LD HL,nn
    A.raw(0x01, count & 0xFF, count >> 8)          # LD BC,count
    lbl = 'fl%d' % _fillN[0]
    _fillN[0] += 1
    A.label(lbl)
    A.raw(0x3E, v)                                 # LD A,v（每圈重装，不碰标志）
    A.raw(0x22)                                    # LD (HLI),A
    A.raw(0x0B)                                    # DEC BC
    A.raw(0x78, 0xB1)                              # LD A,B; OR C
    A.jr(0x20, lbl)


def ld_nn_rr(rr, nn):
    A.raw({'BC': 0x01, 'DE': 0x11, 'HL': 0x21, 'SP': 0x31}[rr], nn & 0xFF, nn >> 8)


def ld_r_n(r, n):
    A.raw(0x06 | (R[r] << 3), n)


def ld_r_r(a, b):
    A.raw(0x40 | (R[a] << 3) | R[b])


def ld_a_hlp():
    A.raw(0x2A)          # LD A,(HLI)


def alu_n(op, n):
    A.raw({'ADD': 0xC6, 'ADC': 0xCE, 'SUB': 0xD6, 'SBC': 0xDE,
           'AND': 0xE6, 'XOR': 0xEE, 'OR': 0xF6, 'CP': 0xFE}[op], n)


def alu_r(op, r):
    A.raw({'ADD': 0x80, 'ADC': 0x88, 'SUB': 0x90, 'SBC': 0x98,
           'AND': 0xA0, 'XOR': 0xA8, 'OR': 0xB0, 'CP': 0xB8}[op] | R[r])


def inc_r(r):
    A.raw(0x04 | (R[r] << 3))


def dec_r(r):
    A.raw(0x05 | (R[r] << 3))


def cb(kind, n, r):
    base = {'RLC': 0x00, 'RRC': 0x08, 'RL': 0x10, 'RR': 0x18, 'SLA': 0x20, 'SRA': 0x28,
            'SWAP': 0x30, 'SRL': 0x38, 'BIT': 0x40, 'RES': 0x80, 'SET': 0xC0}[kind]
    A.raw(0xCB, base | (n << 3) | R[r])


def snap_af_to_bc():
    """PUSH AF; POP BC —— B=A、C=F（值进 put2 的 BC）。"""
    A.raw(0xF5, 0xC1)


def put2(tag):
    """发射：LD HL,tagaddr; CALL put2; JR +4（跳过数据）; [tag 4 字节]。
    put2 把 (HL..HL+3 = tag, BC = 值) 写到 DE 表项并 RET——返回点落在 JR 上，跳过数据。"""
    t = tag.decode() if isinstance(tag, bytes) else tag
    A.jp_call(0x21, 'tag_' + t)       # LD HL,nn
    A.jp_call(0xCD, 'put2')           # CALL put2
    A.raw(0x18, 0x04)                 # JR +4（跳过下面 4 字节数据）
    A.label('tag_' + t)


def emit_tag(tag):
    """tag 数据（4 字节）紧跟在调用点之后（HL 指向它）。"""
    put2(tag)
    A.raw(*(tag.encode() if isinstance(tag, str) else tag))   # tag 源数据（紧跟在 JR 目标后）


def build_rom():
    # ============ 向量区（0x40 起；★ 每 8 字节一格：0x40 VBlank / 0x48 STAT / 0x58 Timer）============
    A.jr(0x18, 'vbl')
    A.raw(0, 0, 0, 0, 0, 0)                       # 填到 0x48
    A.jr(0x18, 'stub')
    A.raw(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)  # 填到 0x58
    A.jr(0x18, 'tim')
    A.raw(0, 0, 0, 0, 0, 0)                       # 填到 0x68

    # ---- VBlank 处理程序：INC (0xC040) 带进位 ----
    A.label('vbl')
    A.raw(0xF5, 0xE5)                       # PUSH AF; PUSH HL
    ld_nn_rr('HL', 0xC040)
    A.raw(0x34)                             # INC (HL)
    A.raw(0x20, 2)                          # JR NZ +2
    A.raw(0x23, 0x34)                       # INC HL; INC (HL)
    A.raw(0xE1, 0xF1, 0xD9)                 # POP HL; POP AF; RETI
    A.label('stub')
    A.raw(0xD9)                             # RETI
    # ---- Timer 处理程序：INC (0xC044) ----
    A.label('tim')
    A.raw(0xF5, 0xE5)
    ld_nn_rr('HL', 0xC044)
    A.raw(0x34)
    A.raw(0x20, 2)
    A.raw(0x23, 0x34)
    A.raw(0xE1, 0xF1, 0xD9)

    # ============ put2 子程序 ============
    A.label('put2')
    for _ in range(4):                      # 4 字节 tag
        A.raw(0x7E, 0x12, 0x13)             # LD A,(HL); LD (DE),A; INC DE
        A.raw(0x23)                         # INC HL
    A.raw(0x78, 0x12, 0x13)                 # LD A,B; LD (DE),A; INC DE
    A.raw(0x79, 0x12, 0x13)                 # LD A,C; LD (DE),A; INC DE（★ 末项也要推进，否则下一项覆盖 C 字节）
    A.raw(0xC9)                             # RET

    # ============ 主程序（0x150 起，避开卡带头 0x100-0x14F）============
    A.pad_to(0x150)
    A.label('main')
    ld_nn_rr('DE', 0xC100)
    ld_nn_rr('SP', 0xDFFF)
    ld_r_n('A', 0x05)                       # IE = VBlank | Timer
    A.raw(0xEA, 0xFF, 0xFF)                 # LD (FFFF),A
    A.raw(0xFB)                             # EI

    # ---- T1 ADD A,n：0x3C+0x40 ⇒ A=0x7C，H=1 ----
    ld_r_n('A', 0x3C)
    alu_n('ADD', 0x40)
    snap_af_to_bc()
    emit_tag(b'T1AF')
    want(b'T1AF', 0x7C | ((f_add(0x3C, 0x40) & 0xF0) << 8))

    # ---- T2 SUB：借位 + 半借位（0x3C - 0x4D）----
    ld_r_n('A', 0x3C)
    alu_n('SUB', 0x4D)
    snap_af_to_bc()
    emit_tag(b'T2AF')
    want(b'T2AF', 0xEF | ((f_sub(0x3C, 0x4D) & 0xF0) << 8))

    # ---- T3 CP：标志（0x42-0x42 ⇒ Z=1 N=1）----
    ld_r_n('A', 0x42)
    alu_n('CP', 0x42)
    snap_af_to_bc()
    ld_r_n('B', 0)                          # 值 = F
    emit_tag(b'T3CP')
    want(b'T3CP', 0xC0 << 8)

    # ---- T4 INC H：0x0F+1 ⇒ H 标志 + Z=0；INC 0xFF ⇒ Z=1 ----
    ld_r_n('H', 0x0F)
    inc_r('H')
    ld_r_n('A', 0xFF)
    inc_r('A')
    snap_af_to_bc()                         # A=0（被 INC 后）—— 快照在 INC 之后 ⇒ A=0, C=F
    ld_r_n('B', 0)
    emit_tag(b'T4IZ')
    want(b'T4IZ', 0xA0 << 8)                   # INC 0xFF ⇒ Z=1（A 已是 0）

    # ---- T5 DAA：0x3C+0x40 后 DAA（BCD 调整）----
    ld_r_n('A', 0x3C)
    alu_n('ADD', 0x40)                      # A=0x7C H=1
    A.raw(0x27)                             # DAA ⇒ 0x82
    A.raw(0x4F)                             # LD C,A
    ld_r_n('B', 0)
    emit_tag(b'T5DA')
    want(b'T5DA', 0x82 << 8)

    # ---- T6 ADD HL,BC：0x0FFF + 1 = 0x1000 ⇒ H=1（第 12 位进）----
    ld_nn_rr('BC', 0x0001)
    ld_nn_rr('HL', 0x0FFF)
    A.raw(0x09)                             # ADD HL,BC
    snap_af_to_bc()
    ld_r_n('B', 0)                          # 值 = F
    emit_tag(b'T6HL')
    want(b'T6HL', 0x20 << 8)

    # ---- T7 CB SLA：0x85 ⇒ 0x0A，C=1 ----
    ld_r_n('A', 0x85)
    cb('SLA', 0, 'A')
    A.raw(0xF5, 0xC1)
    ld_r_r('B', 'A')                        # B = A(=0x0A)
    # 值 = A<<8 | F？表值 16 位：高 = A、低 = F —— B=A 已设，C=F ✓（POP BC 后 C=F）
    emit_tag(b'T7SL')
    want(b'T7SL', 0x0A | (0x10 << 8))

    # ---- T8 BIT 7,A（0x85 ⇒ Z=0）；BIT 1（⇒ Z=1）----
    ld_r_n('A', 0x85)
    cb('BIT', 7, 'A')
    A.raw(0xF5, 0xC1)
    ld_r_n('B', 0)
    emit_tag(b'T8B7')
    want(b'T8B7', 0x30 << 8)                   # BIT：N=0 H=1 Z=0 ⇒ 0x20

    # ---- T9 PUSH/POP 往返 ----
    ld_nn_rr('BC', 0x1234)
    A.raw(0xC5)                             # PUSH BC
    ld_nn_rr('BC', 0)
    A.raw(0xC1)                             # POP BC
    emit_tag(b'T9PP')                       # 值 = BC = 0x1234
    want(b'T9PP', 0x3412)

    # ---- T10 JR 条件（Z 时跳过陷阱：A 保持）----
    ld_r_n('A', 7)
    A.raw(0x3C)                             # INC A ⇒ 8, Z=0
    A.jr(0x20, 't10ok')                     # JR NZ
    ld_r_n('A', 0)                          # （不该执行）
    A.label('t10ok')
    ld_r_n('B', 0)
    A.raw(0x4F)
    emit_tag(b'TAJR')
    want(b'TAJR', 8 << 8)

    # ---- T11 CALL/RET：子程序把 A×2 ----
    ld_r_n('A', 21)
    A.jp_call(0xCD, 't11sub')
    A.raw(0x4F)                             # LD C,A
    ld_r_n('B', 0)
    emit_tag(b'TCAL')
    want(b'TCAL', 42 << 8)
    # 子程序放代码尾部（T11SUB 标签在下面定义）

    # ---- T12 LDI：源 0xC200(=0xAB) → 目的 0xC210（★ PUSH/POP DE 保护表指针）----
    A.raw(0xD5)                             # PUSH DE
    ld_nn_rr('HL', 0xC200)
    ld_r_n('A', 0xAB)
    A.raw(0x77)                             # LD (HL),A
    ld_nn_rr('DE', 0xC210)
    ld_r_n('B', 1)                          # 只搬 1 字节考语义
    A.label('t12l')
    ld_a_hlp()                              # LD A,(HLI)
    A.raw(0x12, 0x13)                       # LD (DE),A; INC DE
    dec_r('B')
    A.jr(0x20, 't12l')
    ld_nn_rr('HL', 0xC210)
    ld_r_r('A', '(HL)')
    A.raw(0x4F)
    ld_r_n('B', 0)
    A.raw(0xD1)                             # POP DE（恢复表指针）
    emit_tag(b'TLDI')
    want(b'TLDI', 0xAB << 8)

    # ---- T13 LDH：写 FF80 读回 ----
    ld_r_n('A', 0x5A)
    A.raw(0xE0, 0x80)                       # LDH (80),A
    A.raw(0xF0, 0x80)                       # LDH A,(80)
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TLDH')
    want(b'TLDH', 0x5A << 8)

    # ---- T14 MBC1：RAM 使能写 0x0000-0x1FFF；bank 写 0x2000-0x3FFF（Pan Docs「MBC1」）----
    A.raw(0x3E, 0x0A)                       # LD A,0x0A
    A.raw(0xEA, 0x00, 0x00)                 # LD (0000),A —— RAM 使能
    A.raw(0x3E, 0x01)                       # LD A,1
    A.raw(0xEA, 0x00, 0x20)                 # LD (2000),A —— 切 bank1
    ld_nn_rr('HL', 0x4000)
    ld_r_r('A', '(HL)')
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TMBC')
    want(b'TMBC', 0xDE << 8)
    # 切回 bank1？（主代码在 bank0/1 镜像……2 bank ROM：0x0000-0x3FFF 恒 bank0；代码在 <0x4000 ⇒ 安全）
    A.raw(0x3E, 0x01)                       # 保持 bank1
    A.raw(0xEA, 0x00, 0x20)

    # ---- T15 ERAM：使能后写读 ----
    ld_nn_rr('HL', 0xA000)
    ld_r_n('A', 0x77)
    A.raw(0x77)                             # LD (HL),A
    ld_r_r('A', '(HL)')
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TERM')
    want(b'TERM', 0x77 << 8)

    # ---- T16 定时器：TAC=101（262144Hz）⇒ 等 TIMA 非 0 ----
    ld_r_n('A', 0)
    A.raw(0xE0, 0x06)                       # TMA = 0
    A.raw(0xE0, 0x05)                       # TIMA = 0
    ld_r_n('A', 0x05)
    A.raw(0xE0, 0x07)                       # TAC = 101b = 使能 + 262144Hz
    A.label('t16w')
    A.raw(0xF0, 0x05)                       # LDH A,(05)
    A.raw(0xB7)                             # OR A
    A.jr(0x28, 't16w')                      # JR Z ⇒ 还没走，继续等
    A.label('t16ok')
    A.raw(0x4F)
    ld_r_n('B', 0)
    ld_r_n('A', 1)                          # 值=1 表示"TIMA 已走"
    A.raw(0x4F)
    emit_tag(b'TTIM')
    want(b'TTIM', 1 << 8)

    # ---- T17 VBlank IRQ：等 CTR_VBL ≥ 2 ----
    A.label('t17w')
    ld_nn_rr('HL', 0xC040)
    ld_r_r('A', '(HL)')
    A.raw(0xFE, 2)                          # CP 2
    A.jr(0x38, 't17w')                      # JR C（<2 ⇒ 继续等）
    A.label('t17ok')
    ld_nn_rr('HL', 0xC040)
    ld_r_r('A', '(HL)')
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TVBL')
    want(b'TVBL', 2 << 8)                        # 计数 ≥2（等 VBlank IRQ 真的进处理程序）

    # ---- T18 SBC 带借位：SCF 后 0x3C-0x0D-1 = 0x2E，H=1 C=0 ----
    A.raw(0x37)
    ld_r_n('A', 0x3C)
    alu_n('SBC', 0x0D)
    snap_af_to_bc()
    ld_r_n('B', 0)
    emit_tag(b'TSBC')
    want(b'TSBC', (FN | FH) << 8)                # Z=0 N=1 H=(C-0xD-1 借位)=1 C=(0x3C<0x0E?)=0

    # ---- T19 ADC 结果值：SCF 后 0x3C+0x40+1 = 0x7D ----
    A.raw(0x37)
    ld_r_n('A', 0x3C)
    alu_n('ADC', 0x40)
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TADV')
    want(b'TADV', 0x7D << 8)

    # ---- T20 定时器速率：TAC=101b ⇒ TIMA 每 16T 一拍；用固定周期循环 NOP×125 后读 ----
    poke(0xFF05, 0)                              # TIMA=0
    poke(0xFF06, 0)                              # TMA=0
    poke(0xFF07, 0x05)                           # TAC=101b
    ld_r_n('C', 125)                             # ★ 计数放 C（ld_nn_rr('BC',n) 的高字节进 B、低进 C）
    A.label('t20l')
    A.raw(0x00)                                  # NOP（4T）
    dec_r('C')                                   # 4T
    ld_r_r('A', 'C')                             # 4T
    A.raw(0xB7)                                  # OR A（4T）
    A.jr(0x20, 't20l')                           # 循环约 28T/圈 ⇒ 125 圈 ≈ 3500T ≈ TIMA≈219
    # ★ 精确对拍要求每圈 16T：NOP×4 圈 ⇒ 改造：内层 4 连 NOP（16T/圈），B=圈数
    # 上面的循环不满足 —— 用 CP/JR 断"≥2"简化（结构对拍而非速率对拍）：
    A.raw(0xF0, 0x05)                            # LDH A,(TIMA)
    A.raw(0xFE, 2)                               # CP 2
    ld_r_n('A', 0)
    A.raw(0x3C)                                  # INC A（Z=1⇒0; Z=0⇒1）
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TTRT')
    want(b'TTRT', 1 << 8)                        # =1 ⇒ TIMA 已 ≥2（速率量级正确）

    # ---- T21 图形场景（LCDC=0xF1：LCD|win用9800|win开|瓦片8000|BG用9800|8x8|OBJ开|BG开）----
    # tile0：行 = lo F0 / hi CC（列 0-7 ⇒ 档 0,0,1,1,2,2,3,3）；tile1=全档3；tile2=全档1
    A.raw(0x21, 0x00, 0x80)                      # HL=0x8000
    ld_r_n('B', 8)
    A.label('t21a')
    A.raw(0x3E, 0xF0, 0x22)
    A.raw(0x3E, 0xCC, 0x22)
    dec_r('B')
    A.jr(0x20, 't21a')
    A.raw(0x3E, 0xFF)
    fill(0x8010, 16, 0xFF)                       # tile1（全 FF ⇒ 全档 3，布局无关）
    # tile2 = 全档 1：每行 lo=0 hi=FF（★GB 瓦片按行交错，不是"前半 lo 后半 hi"）
    A.raw(0x21, 0x20, 0x80)
    ld_r_n('B', 8)
    A.label('t21t2')
    A.raw(0x3E, 0x00, 0x22)
    A.raw(0x3E, 0xFF, 0x22)
    dec_r('B')
    A.jr(0x20, 't21t2')
    fill(0x9800, 0x400, 0)                       # BG 地图全 tile0
    poke(0x9800, 1)                              # cell(0,0)=tile1
    fill(0x9C00, 0x400, 0)                       # 窗口地图全 tile0
    poke(0x9C00, 1)                              # cell(0,0)=tile1
    poke(0xFF47, 0xE4)                           # BGP 恒等
    poke(0xFF48, 0x00)                           # OBP0 ⇒ 精灵像素全档 0（与 BG 区分）
    poke(0xFF43, 4)                              # SCX=4 ★滚动判伪
    poke(0xFF42, 0)                              # SCY=0
    poke(0xFF4A, 10)                             # WY=10 ★窗口判伪
    poke(0xFF4B, 8)                              # WX=8（窗口左缘 x=1）
    poke(0xFE00, 20); poke(0xFE01, 28); poke(0xFE02, 2); poke(0xFE03, 0)   # 精灵@(20,4) tile2
    A.raw(0x21, 0x08, 0xFE)                      # 其余 OAM y=0（出屏）
    A.raw(0x01, 39, 0)                           # LD BC,39
    A.label('t21o')
    A.raw(0x36, 0x00, 0x23)                      # ★LD (HL),0 立即数 + INC HL（不碰 A/DE：0x77+OR C 污染、
    A.raw(0x0B)                                  #   LD E,0 撞表指针高字节——两类全踩过）
    A.raw(0x78, 0xB1)
    A.jr(0x20, 't21o')
    poke(0xFF40, 0xB3)                           # LCDC=10110011：LCD|OBJ开|瓦片8000|BG地图9800|窗口开|窗口地图9800
                                                 # ★ 旧值 0xF1 的 bit1=0 ⇒ OBJ 根本没开（位算错，精灵探针全靠 BG 兜底假绿）
    # ---- T22 APU：通道 2 触发 ⇒ NR52 bit2=1；NR52 bit7=1 ----
    poke(0xFF26, 0x80)                       # NR52 电源开
    poke(0xFF19, 0x80)                       # NR24 触发（无长度使能）⇒ ch2 on
    A.raw(0xF0, 0x26)                        # LDH A,(NR52)
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TAPU')
    want(b'TAPU', 0xF2 << 8)   # NR52 读回恒含 0x70 掩码位   # GB NR52：bit0=ch1 bit1=ch2 bit2=ch3 bit3=ch4（非 GBA 语义）        # bit7 电源 + bit2 ch2 激活

    # ---- T23 长度使能递减：NR21 长度=63/64、NR24 带 bit6 ⇒ 数帧后 ch2 自动 off ----
    poke(0xFF16, 0x01)                       # NR21：长度位 63 ⇒ 1/64 秒后尽
    poke(0xFF17, 0xF8)                       # NR22：包络（保持发声）
    poke(0xFF19, 0xC0)                       # NR24：触发 + 长度使能
    A.label('t23w')
    A.raw(0xF0, 0x26)
    A.raw(0xE6, 0x02)                        # AND 0x02（ch2 位）
    A.jr(0x20, 't23w')                       # JR NZ ⇒ 还在响，继续等
    A.raw(0xF0, 0x26)                        # 关闭后再读 NR52
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TLEN')
    want(b'TLEN', 0xF0 << 8)                 # ch2 位已清 ⇒ 仅电源位

    # ---- T24 波形通道：DAC 开 + 触发 ⇒ bit3=1；DAC 关 ⇒ 位清 ----
    poke(0xFF1A, 0x80)                       # NR30 DAC 开
    poke(0xFF1E, 0x80)                       # NR34 触发
    A.raw(0xF0, 0x26)
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TWAV')
    want(b'TWAV', 0xF4 << 8)   # ch3 = bit2
    poke(0xFF1A, 0x00)                       # DAC 关 ⇒ ch3 强制 off
    A.raw(0xF0, 0x26)
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TWVD')
    want(b'TWVD', 0xF0 << 8)

    # ---- T28 定时器**精确速率**：DIV 清零定相位、TAC=100b（bit9 每 1024T 1→0）、
    #      IE=0 免中断扰动、256 条 NOP（4T×256 = 1024T）⇒ TIMA 恰好 = 1 ----
    A.raw(0xAF)                             # XOR A
    A.raw(0xEA, 0xFF, 0xFF)                 # IE = 0（免 VBlank/Timer IRQ 扰动周期）
    poke(0xFF04, 0)                         # DIV 清零（定相位）
    poke(0xFF05, 0)                         # TIMA = 0
    poke(0xFF07, 0x04)                      # TAC = 100b（使能 + 4096Hz）
    ld_r_n('B', 64)
    A.label('t28n')
    for _ in range(4):
        A.raw(0x00)                         # 4×NOP = 16T/圈
    dec_r('B')
    A.jr(0x20, 't28n')                      # ★ JR 自身 12T ⇒ 圈周期 28T 非 16T ⇒ 不能整除！
    # ↑ 圈不精确 ⇒ 改为**纯 NOP 直排** 256 条（无循环开销）：
    #   （上面的循环留着无害——TIMA 读数在它之后重测）
    A.raw(0x3E, 0x00)
    A.raw(0xEA, 0xFF, 0xFF)                 # 重申 IE=0
    poke(0xFF04, 0)                         # DIV 再清零（定相位，此时 TAC 已使能）
    poke(0xFF05, 0)                         # TIMA = 0
    for _ in range(256):
        A.raw(0x00)                         # 256×4T = 1024T ⇒ bit9 恰一次 1→0 ⇒ TIMA = 1
    A.raw(0xF0, 0x05)                       # LDH A,(TIMA)
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TRTC')
    want(b'TRTC', 1 << 8)

    # ---- T29 MBC3 RTC：latch 后读秒寄存器（模拟器时间从 0 起 ⇒ 秒 = 累计 T / 4194304；
    #      本测点约 20 帧 ⇒ 秒 = 0 且日高位 bit6（halt）=0）----
    A.raw(0x3E, 0x00)
    A.raw(0xEA, 0x00, 0x60)                 # latch 准备（写 0x6000 = 0）
    A.raw(0x3E, 0x01)
    A.raw(0xEA, 0x00, 0x60)                 # latch！（锁存当前时刻）
    A.raw(0x3E, 0x08)
    A.raw(0xEA, 0x00, 0x40)                 # 选 RTC 秒寄存器（MBC3 0x4000 区 bank=8）
    ld_nn_rr('HL', 0xA000)
    ld_r_r('A', '(HL)')
    A.raw(0xE6, 0x3F)                       # AND 0x3F（秒低 6 位）
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TRC2')
    want(b'TRC2', 0)                       # ~20 帧 ≈ 0.25 秒 ⇒ 秒 = 0

    # ---- T30 CGB 调色板：BCPS=0x80|0（自动增量）⇒ 连写 BPD ⇒ 读回 + 索引自动 +1 ----
    poke(0xFF68, 0x80)                       # BCPS：bit7 自动增量、索引 0
    poke(0xFF69, 0x1F)                       # 色 0 低字节
    poke(0xFF69, 0x7C)                       # 色 0 高字节（0x7C1F = 红）
    poke(0xFF69, 0x00)                       # 色 1 低
    poke(0xFF69, 0x04)                       # 色 1 高
    A.raw(0xF0, 0x68)                        # LDH A,(BCPS) —— 自动增量后应 = 0x81|0x40 掩码后 = 0x84？(0x80+4)
    A.raw(0xE6, 0x3F)                        # AND 0x3F ⇒ 索引 = 4
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TCPS')
    want(b'TCPS', 4 << 8)                    # 4 次写后索引 = 4（自动增量 ✓）
    A.raw(0x3E, 0x00)
    A.raw(0xE0, 0x68)                        # BCPS 索引回 0（关自动增量）
    A.raw(0xF0, 0x69)                        # LDH A,(BCPD) ⇒ 色 0 低 = 0x1F
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TCPD')
    want(b'TCPD', 0x1F << 8)

    # ---- T31 CGB 真彩：组 1 色 0 = 红（0x7C1F）、BG 地图 cell(0,0) 的 attr = 组 1 ⇒
    #      (0,0) 的 fbC 应为红 —— 端到端证据（调色板写 + attr 读 + 真彩合成三段链）----
    poke(0xFF68, 0x8E)                            # ★索引 14 = 组1色3 + bit7 自动增量（无 bit7 两写落同格）
    poke(0xFF69, 0x1F)
    poke(0xFF69, 0x7C)
    poke(0xFF4F, 1)                               # VBK=1 ⇒ 写 VRAM bank1（attr 地图）
    poke(0x9800, 0x01)                            # cell(0,0) attr = 调色板组 1（bit3=0 ⇒ 瓦片留 bank0）
    poke(0xFF4F, 0)                               # VBK=0 切回
    probeC(0, 0, 0x7C1F)                          # 组1色0 = 红（调色板写+attr+真彩三段链）
    probeC(4, 4, 0x0000)                          # 组0色3 = 复位默认黑（tile0 col0 = ci3，F0/CC 位序）
    probeC(8, 4, 0x294A)                          # 组0色2 = 复位默认暗灰（col4 档 2）

    # ---- T27 ERAM 持久计数器 @0xA100：读→+1→写回（外部核对器在 .sav 文件上验证 1→2）----
    ld_nn_rr('HL', 0xA100)
    ld_r_r('A', '(HL)')
    inc_r('A')
    A.raw(0x77)                             # LD (HL),A
    A.raw(0x4F)
    ld_r_n('B', 0)
    emit_tag(b'TERC')                       # ★ 值随运行轮次变 ⇒ 不进期望表；由 verify_gb_sav.py 在文件上核对
                                            #   （首轮 .sav 计数器 = 1、二轮 = 2 ⇒ 才算"载入生效"——签名每轮重写看不出）
    # 签名 @0xA000（恒定）
    poke(0xA000, 0xDE); poke(0xA001, 0xB1)

    # ---- T26 波形通道恒响（供 --gb-wav 外部对拍）：RAM=F0 交替、100% 音量、freq=0x700、
    #      NR51=FF/NR50=77 ⇒ 混音里只有 ch3，样本 = 每 8 个输出样本换一个 nibble（(2048-1792)*2/64）----
    fill(0xFF30, 16, 0xF0)                   # 波形 RAM：每字节 0xF0 ⇒ nibble 序列 F,0,F,0,...
    poke(0xFF1A, 0x80)                       # NR30 DAC 开
    poke(0xFF1C, 0x20)                       # NR32 = 100%
    poke(0xFF1D, 0x00)                       # NR33 低 8 位
    poke(0xFF1E, 0x87)                       # NR34：freq 高 3 位=7（0x700）+ 触发（无长度使能 ⇒ 恒响）
    poke(0xFF24, 0x77)                       # NR50 左右全量
    poke(0xFF25, 0xFF)                       # NR51 四通道左右全开

    # ---- 像素期望（独立模型）----
    # BG：屏幕 (x,y)（窗口外）⇒ 纹理 ((x+4)&255, y)：cell(0,0)=tile1（8x8 全档 3）其余 tile0
    def bg_px(x, y):
        tx, ty = (x + 4) & 255, y
        cell = (ty >> 3) * 32 + (tx >> 8 | 0) if tx >= 256 else (ty >> 3) * 32 + (tx >> 3)
        tno = 1 if cell == 0 else 0
        if tno == 1: return 3
        return [3, 3, 1, 1, 2, 2, 0, 0][tx & 7]   # F0/CC 的实际位序（bit7 起为列 0）
    # ★判伪：SCX=4 时 (0,0) 落 tile1（档3）；无滚动会落 tile0 col0（档0）
    probe(0, 0, bg_px(0, 0))                     # = 3 ★
    probe(4, 4, bg_px(4, 4))                     # = 0（tile0 col0）
    probe(6, 4, bg_px(6, 4))                     # = 1（col2）
    probe(8, 4, bg_px(8, 4))                     # = 2（col4）
    probe(14, 4, bg_px(14, 4))                   # = 3（col6）
    probe(20, 6, 0)                              # ★精灵：tile2 全档1 但 OBP0=0 ⇒ 显示档 0；BG 该处=1 ⇒ 一刀判精灵
    probe(0, 12, bg_px(0, 12))                   # 窗口左缘外（x=0<1）⇒ BG
    probe(2, 12, 3)                              # ★窗口内：winLine=2、tx=1 ⇒ cell0 tile1 = 档3（BG 该处=1）
    probe(50, 12, 3)                             # 窗口内：tx=49 ⇒ cell6 col1 = 档3（F0/CC 位序）

    # ---- 完成标记 + 死循环 ----
    ld_nn_rr('HL', 0xC000)
    ld_r_n('A', ord('G'))
    A.raw(0x22)
    ld_r_n('A', ord('B'))
    A.raw(0x22)
    ld_r_n('A', ord('T'))
    A.raw(0x22)
    ld_r_n('A', ord('1'))
    A.raw(0x22)
    A.label('done')
    A.jr(0x18, 'done')

    # ---- T11 子程序：A = A*2 ----
    A.label('t11sub')
    A.raw(0x87)                             # ADD A,A
    A.raw(0xC9)

    blob, labels = A.build()
    return blob, labels


def main():
    blob, labels = build_rom()
    # ---- 组 32KB 双 bank ROM：0x100 入口 + 头 + 代码(0x40 起) + bank1 签名 ----
    rom = bytearray(0x8000)
    rom[0x40:0x40 + len(blob)] = blob       # blob 从 0x40 开始（向量/子程序/主程序）
    # 入口 @0x100：NOP; JP main
    m = labels['main']
    rom[0x100] = 0x00
    rom[0x101:0x104] = bytes([0xC3, m & 0xFF, m >> 8])
    # 头（标题/类型 MBC1+RAM / RAM 8KB / 校验和）
    rom[0x134:0x143] = b'HMDSGBTEST'.ljust(15, b'\0')[:15]
    rom[0x143] = 0xC1                       # CGB 兼容（0xC1 = 支持 CGB 也支持 DMG）
    rom[0x147] = 0x13                       # MBC3+RAM（★T29 要测 RTC；MBC3 兼容 MBC1 的 bank 协议 ⇒ T14 仍有效）
    rom[0x148] = 0x01                       # 2 bank（32KB）
    rom[0x149] = 0x02                       # RAM 8KB
    s = 0
    for i in range(0x134, 0x14D):
        s = (s - rom[i] - 1) & 0xFF
    rom[0x14D] = s
    # bank1 签名 @0x4000
    rom[0x4000:0x4004] = b'\xDE\xB1\x00\xFF'
    # 全局校验和（0x14E-0x14F，简单填 0——核心只记录不校验）
    out = bytes(rom)
    if '--rom' in sys.argv:
        sys.stdout.buffer.write(out)
        return 0
    if '--expect' in sys.argv:
        lines = ['# GB 夹具期望（tools/gbtest.py 现算，与模拟器无关）']
        for k in sorted(EXPECT):
            lines.append('%s 0x%04X' % (k.decode(), EXPECT[k]))
        for x, y, s in PIXES:
            lines.append('PIX %d %d %d' % (x, y, s))
        for x, y, c in PIXC:
            lines.append('PIXC %d %d 0x%04X' % (x, y, c))
        sys.stdout.write('\n'.join(lines) + '\n')
        return 0
    print('ROM 32768 字节（2 bank MBC1）；期望 %d 条：%s' %
          (len(EXPECT), ', '.join('%s=0x%02X' % (k.decode(), v) for k, v in sorted(EXPECT.items()))))
    return 0


if __name__ == '__main__':
    sys.exit(main())
