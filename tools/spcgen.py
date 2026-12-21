#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
spcgen.py —— ★ 第 119 轮：SPC700 的**独立第二实现**（用于差分对拍）

背景：SingleStepTests 没有 SPC700 语料，本项目此前只有自写考卷 + 真机 IPL。
本脚本按 tools/ref/fullsnes.txt 的 SPC700 指令表**另写一份 Python 语义**（不同语言、
不同代码结构，只共享规格），随机造用例并给出期望终态；C++ 侧用 --spc-difftest 逐条比对。
两份实现若有任何一处对规格理解不同，用例就会红。

覆盖（数据运算族，flags 最容易写错的区域）：
  六族 ALU（OR/AND/EOR/CMP/ADC/SBC）× 12 种寻址 + 移位/增减族 6 种 × 4 种寻址。

用例格式（一行一条，全部十六进制）：
  a x y sp psw pc | 5 个代码字节 | 48 个 RAM 字节 | 期望 a x y sp psw pc | 期望 48 个 RAM 字节
RAM 布局（两侧必须一致）：
  0x0000..0x000F 直接页区 / 0x0100..0x010F 栈区 / 0x0200..0x020F 绝对区 / 0x0300..0x0304 代码
"""

import random
import sys

DP_BASE = 0x0000
ST_BASE = 0x0100
AB_BASE = 0x0200
PC_BASE = 0x02F0      # 放在观测窗口内，代码字节也随窗口一起对拍
RAM_N = 48
WIN_BASE = 0x0000      # 观测窗口（dp + 栈 + 绝对区一次全覆盖）
WIN_SIZE = 0x300

EN, EV, EP, EB, EH, EI, EZ, EC = 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01


class Spc:
    def __init__(self):
        self.ram = [0] * 0x10000
        self.a = self.x = self.y = 0
        self.sp = 0xEF
        self.psw = 0x02
        self.pc = PC_BASE
        self.writes = []          # 窗口外的写（供 C++ 侧核对"没有写错地方"）
        self.window_dirty = False

    # ---- 内存 ----
    def rd(self, adr):
        return self.ram[adr & 0xFFFF]

    def wr(self, adr, v):
        adr &= 0xFFFF
        self.ram[adr] = v & 0xFF
        if WIN_BASE <= adr < WIN_BASE + WIN_SIZE:
            self.window_dirty = True
        else:
            self.writes.append((adr, v & 0xFF))

    def dp(self, aa):
        return ((0x100 if (self.psw & EP) else 0) | aa) & 0xFFFF

    def fetch(self):
        v = self.rd(self.pc)
        self.pc = (self.pc + 1) & 0xFFFF
        return v

    def fetch16(self):
        lo = self.fetch()
        hi = self.fetch()
        return lo | (hi << 8)

    # ---- flags ----
    def set_nz(self, v):
        v &= 0xFF
        self.psw = (self.psw & ~(EN | EZ)) | (v & EN) | (EZ if v == 0 else 0)

    def set_nz16(self, v):
        self.psw = (self.psw & ~(EN | EZ)) | ((v >> 8) & EN) | (EZ if (v & 0xFFFF) == 0 else 0)

    def flag(self, f):
        return 1 if (self.psw & f) else 0

    def setf(self, f, on):
        if on:
            self.psw |= f
        else:
            self.psw &= ~f

    # ---- ALU ----
    def alu(self, kind, v):
        a = self.a
        if kind == 0:      # OR
            self.a = a | v
            self.set_nz(self.a)
        elif kind == 1:    # AND
            self.a = a & v
            self.set_nz(self.a)
        elif kind == 2:    # EOR
            self.a = a ^ v
            self.set_nz(self.a)
        elif kind == 3:    # CMP
            r = (a - v) & 0x1FF
            self.setf(EC, a >= v)
            self.set_nz(r & 0xFF)
        elif kind == 4:    # ADC
            c = self.flag(EC)
            r = a + v + c
            h = ((a & 0x0F) + (v & 0x0F) + c) > 0x0F
            ov = ((~(a ^ v)) & (a ^ r) & 0x80) != 0
            self.setf(EC, r > 0xFF)
            self.setf(EH, h)
            self.setf(EV, ov)
            self.a = r & 0xFF
            self.set_nz(self.a)
        else:              # SBC
            c = self.flag(EC)
            borrow = 0 if c else 1
            r = a - v - borrow
            h = ((a & 0x0F) - (v & 0x0F) - borrow) >= 0
            ov = ((a ^ v) & (a ^ (r & 0xFF)) & 0x80) != 0
            self.setf(EC, r >= 0)
            self.setf(EH, h)
            self.setf(EV, ov)
            self.a = r & 0xFF
            self.set_nz(self.a)

    def shift(self, kind, v):
        c = self.flag(EC)
        if kind == 0:      # ASL
            self.setf(EC, v & 0x80)
            v = (v << 1) & 0xFF
        elif kind == 1:    # ROL
            self.setf(EC, v & 0x80)
            v = ((v << 1) | c) & 0xFF
        elif kind == 2:    # LSR
            self.setf(EC, v & 0x01)
            v = v >> 1
        elif kind == 3:    # ROR
            self.setf(EC, v & 0x01)
            v = ((v >> 1) | (c << 7)) & 0xFF
        elif kind == 4:    # DEC
            v = (v - 1) & 0xFF
        else:              # INC
            v = (v + 1) & 0xFF
        self.set_nz(v)
        return v

    # ---- 单步（只覆盖被测子集）----
    def step(self):
        op = self.fetch()
        lo5 = op & 0x1F
        base = op & 0xE0

        # 六族 ALU
        if base <= 0xA0 and lo5 in (0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
                                    0x14, 0x15, 0x16, 0x17, 0x18, 0x19):
            kind = base >> 5
            if lo5 == 0x08:
                self.alu(kind, self.fetch())
            elif lo5 == 0x04:
                self.alu(kind, self.rd(self.dp(self.fetch())))
            elif lo5 == 0x14:
                self.alu(kind, self.rd(self.dp((self.fetch() + self.x) & 0xFF)))
            elif lo5 == 0x05:
                self.alu(kind, self.rd(self.fetch16()))
            elif lo5 == 0x15:
                self.alu(kind, self.rd((self.fetch16() + self.x) & 0xFFFF))
            elif lo5 == 0x16:
                self.alu(kind, self.rd((self.fetch16() + self.y) & 0xFFFF))
            elif lo5 == 0x06:
                self.alu(kind, self.rd(((0x100 if (self.psw & EP) else 0) | self.x) & 0xFFFF))
            elif lo5 == 0x07:       # [dp+X] (R1890: 与真机一致，先页内回绕加X再取16位指针)
                d0 = (self.fetch() + self.x) & 0xFF
                d = self.rd(self.dp(d0)) | (self.rd(self.dp((d0 + 1) & 0xFF)) << 8)
                self.alu(kind, self.rd(d))
            elif lo5 == 0x17:
                d0 = self.fetch()
                d = self.rd(self.dp(d0)) | (self.rd(self.dp((d0 + 1) & 0xFF)) << 8)
                self.alu(kind, self.rd((d + self.y) & 0xFFFF))
            elif lo5 == 0x09:       # dp,dp (R1890: dst OP src -> dst，不破坏A，CMP不写回)
                src = self.rd(self.dp(self.fetch()))
                da = self.dp(self.fetch())
                saved = self.a
                self.a = self.rd(da)
                self.alu(kind, src)
                if kind != 3:
                    self.wr(da, self.a)
                self.a = saved
            elif lo5 == 0x18:
                n = self.fetch()
                da = self.dp(self.fetch())
                saved = self.a
                self.a = self.rd(da)
                self.alu(kind, n)
                if kind != 3:       # CMP 不写回
                    self.wr(da, self.a)
                self.a = saved
            else:                   # 0x19: (X),(Y) (R1890: (X) OP (Y) -> (X)，CMP不写回)
                px = ((0x100 if (self.psw & EP) else 0) | self.x) & 0xFFFF
                py = ((0x100 if (self.psw & EP) else 0) | self.y) & 0xFFFF
                saved = self.a
                self.a = self.rd(px)
                self.alu(kind, self.rd(py))
                if kind != 3:
                    self.wr(px, self.a)
                self.a = saved
            return

        # 移位/增减族
        if base <= 0xA0 and lo5 in (0x0B, 0x0C, 0x1B, 0x1C):
            kind = base >> 5
            if lo5 == 0x1C:
                self.a = self.shift(kind, self.a)
            elif lo5 == 0x0B:
                d = self.dp(self.fetch())
                self.wr(d, self.shift(kind, self.rd(d)))
            elif lo5 == 0x1B:
                d = self.dp((self.fetch() + self.x) & 0xFF)
                self.wr(d, self.shift(kind, self.rd(d)))
            else:
                d = self.fetch16()
                self.wr(d, self.shift(kind, self.rd(d)))
            return

        # ---- 栈 ----
        if op == 0x2D:
            self.push(self.a); return
        if op == 0x4D:
            self.push(self.x); return
        if op == 0x6D:
            self.push(self.y); return
        if op == 0x0D:
            self.push(self.psw); return
        if op == 0xAE:
            self.a = self.pop(); return
        if op == 0xCE:
            self.x = self.pop(); return
        if op == 0xEE:
            self.y = self.pop(); return
        if op == 0x8E:
            self.psw = self.pop(); return

        # ---- 传送 ----
        if op == 0xE8:
            self.a = self.fetch(); self.set_nz(self.a); return
        if op == 0xCD:
            self.x = self.fetch(); self.set_nz(self.x); return
        if op == 0x8D:
            self.y = self.fetch(); self.set_nz(self.y); return
        if op == 0x7D:
            self.a = self.x; self.set_nz(self.a); return
        if op == 0x5D:
            self.x = self.a; self.set_nz(self.x); return
        if op == 0xDD:
            self.a = self.y; self.set_nz(self.a); return
        if op == 0xFD:
            self.y = self.a; self.set_nz(self.y); return
        if op == 0x9D:
            self.x = self.sp; self.set_nz(self.x); return
        if op == 0xBD:
            self.sp = self.x; return
        if op == 0xE4:
            self.a = self.rd(self.dp(self.fetch())); self.set_nz(self.a); return
        if op == 0xE5:
            self.a = self.rd(self.fetch16()); self.set_nz(self.a); return
        if op == 0xC4:
            self.wr(self.dp(self.fetch()), self.a); return
        if op == 0x8F:
            n = self.fetch(); self.wr(self.dp(self.fetch()), n); return

        # ---- 16 位 ----
        if op == 0x1A:   # DECW dp
            d0 = self.fetch(); d = self.dp(d0); d2 = self.dp((d0 + 1) & 0xFF)
            w = ((self.rd(d) | (self.rd(d2) << 8)) - 1) & 0xFFFF
            self.wr(d, w & 0xFF); self.wr(d2, w >> 8)
            self.set_nz16(w); return
        if op == 0x3A:   # INCW dp
            d0 = self.fetch(); d = self.dp(d0); d2 = self.dp((d0 + 1) & 0xFF)
            w = ((self.rd(d) | (self.rd(d2) << 8)) + 1) & 0xFFFF
            self.wr(d, w & 0xFF); self.wr(d2, w >> 8)
            self.set_nz16(w); return
        if op == 0x5A:   # CMPW YA,dp
            d0 = self.fetch(); d = self.dp(d0); d2 = self.dp((d0 + 1) & 0xFF)
            w = self.rd(d) | (self.rd(d2) << 8)
            ya = (self.y << 8) | self.a
            self.setf(EC, ya >= w)
            self.set_nz16((ya - w) & 0xFFFF); return
        if op == 0x7A:   # ADDW YA,dp
            d0 = self.fetch(); d = self.dp(d0); d2 = self.dp((d0 + 1) & 0xFF)
            w = self.rd(d) | (self.rd(d2) << 8)
            ya = (self.y << 8) | self.a
            r = ya + w
            h = ((ya & 0x0FFF) + (w & 0x0FFF)) > 0x0FFF
            ov = ((~(ya ^ w)) & (ya ^ (r & 0xFFFF)) & 0x8000) != 0
            self.setf(EC, r > 0xFFFF); self.setf(EH, h); self.setf(EV, ov)
            self.y = (r >> 8) & 0xFF; self.a = r & 0xFF
            self.set_nz16(r & 0xFFFF); return
        if op == 0x9A:   # SUBW YA,dp
            d0 = self.fetch(); d = self.dp(d0); d2 = self.dp((d0 + 1) & 0xFF)
            w = self.rd(d) | (self.rd(d2) << 8)
            ya = (self.y << 8) | self.a
            r = ya - w
            h = ((ya & 0x0FFF) - (w & 0x0FFF)) >= 0
            ov = (((ya ^ w)) & (ya ^ (r & 0xFFFF)) & 0x8000) != 0
            self.setf(EC, r >= 0); self.setf(EH, h); self.setf(EV, ov)
            self.y = (r >> 8) & 0xFF; self.a = r & 0xFF
            self.set_nz16(r & 0xFFFF); return
        if op == 0xCF:   # MUL YA
            r = self.a * self.y
            self.a = r & 0xFF; self.y = (r >> 8) & 0xFF
            self.set_nz(self.y); return
        if op == 0x9E:   # DIV YA,X
            ya = (self.y << 8) | self.a
            if self.x == 0:
                self.a = (0xFF - (ya >> 8)) & 0xFF; self.y = 0xFF
            else:
                self.a = ya // self.x; self.y = ya % self.x
            self.set_nz(self.a)
            self.setf(EV, (self.y & 0x0F) > (self.x & 0x0F))
            self.setf(EH, (self.y & 0x0F) > (self.a & 0x0F)); return

        # ---- 分支/跳转 ----
        if op in (0xF0, 0xD0, 0x2F):
            rel = self.fetch()
            if rel >= 0x80:
                rel -= 0x100
            take = (op == 0x2F) or (op == 0xF0 and self.flag(EZ)) or (op == 0xD0 and not self.flag(EZ))
            if take:
                self.pc = (self.pc + rel) & 0xFFFF
            return
        if op == 0x5F:
            self.pc = self.fetch16(); return
        if op == 0x3F:
            t = self.fetch16()
            self.push16(self.pc)
            self.pc = t; return
        if op == 0x6F:
            self.pc = self.pop16(); return

        # ---- 位操作 ----
        if (op & 0x0F) == 0x02:      # SET1/CLR1 dp.bit
            bit = op >> 5
            d = self.dp(self.fetch())
            v = self.rd(d)
            v = (v & ~(1 << bit)) if (op & 0x10) else (v | (1 << bit))
            self.wr(d, v & 0xFF); return
        if op == 0x0A:               # OR1 C,m.b
            adr = self.fetch16()
            bit = (adr >> 13) & 7
            adr &= 0x1FFF
            self.setf(EC, self.flag(EC) or ((self.rd(adr) >> bit) & 1)); return
        if op == 0x4A:               # AND1 C,m.b
            adr = self.fetch16()
            bit = (adr >> 13) & 7
            adr &= 0x1FFF
            self.setf(EC, self.flag(EC) and ((self.rd(adr) >> bit) & 1)); return
        if op == 0x8A:               # EOR1 C,m.b
            adr = self.fetch16()
            bit = (adr >> 13) & 7
            adr &= 0x1FFF
            self.setf(EC, self.flag(EC) != ((self.rd(adr) >> bit) & 1)); return

        # ---- 间接传送 ----
        if op == 0xE6:   # MOV A,(X)
            self.a = self.rd(self.pdp(self.x)); self.set_nz(self.a); return
        if op == 0xC6:   # MOV (X),A
            self.wr(self.pdp(self.x), self.a); return
        if op == 0xBF:   # MOV A,(X)+
            self.a = self.rd(self.pdp(self.x)); self.set_nz(self.a)
            self.x = (self.x + 1) & 0xFF; return
        if op == 0xAF:   # MOV (X)+,A
            self.wr(self.pdp(self.x), self.a)
            self.x = (self.x + 1) & 0xFF; return
        if op == 0xE7:     # MOV A,[aa+X] (R1890: 先页内加X再取指针)
            d0 = (self.fetch() + self.x) & 0xFF
            d = self.rd(self.dp(d0)) | (self.rd(self.dp((d0 + 1) & 0xFF)) << 8)
            self.a = self.rd(d); self.set_nz(self.a); return
        if op == 0xF7:     # MOV A,[aa]+Y
            d0 = self.fetch()
            d = self.rd(self.dp(d0)) | (self.rd(self.dp((d0 + 1) & 0xFF)) << 8)
            self.a = self.rd((d + self.y) & 0xFFFF); self.set_nz(self.a); return
        if op == 0xC7:     # MOV [aa+X],A (R1890: 先页内加X再取指针)
            d0 = (self.fetch() + self.x) & 0xFF
            d = self.rd(self.dp(d0)) | (self.rd(self.dp((d0 + 1) & 0xFF)) << 8)
            self.wr(d, self.a); return
        if op == 0xD7:     # MOV [aa]+Y,A
            d0 = self.fetch()
            d = self.rd(self.dp(d0)) | (self.rd(self.dp((d0 + 1) & 0xFF)) << 8)
            self.wr((d + self.y) & 0xFFFF, self.a); return
        if op == 0xF4:   # MOV A,dp+X
            self.a = self.rd(self.dp((self.fetch() + self.x) & 0xFF)); self.set_nz(self.a); return
        if op == 0xF8:   # MOV X,dp
            self.x = self.rd(self.dp(self.fetch())); self.set_nz(self.x); return
        if op == 0xF9:   # MOV X,dp+Y
            self.x = self.rd(self.dp((self.fetch() + self.y) & 0xFF)); self.set_nz(self.x); return
        if op == 0xEB:   # MOV Y,dp
            self.y = self.rd(self.dp(self.fetch())); self.set_nz(self.y); return
        if op == 0xFB:   # MOV Y,dp+X
            self.y = self.rd(self.dp((self.fetch() + self.x) & 0xFF)); self.set_nz(self.y); return
        if op == 0xE9:   # MOV X,!abs
            self.x = self.rd(self.fetch16()); self.set_nz(self.x); return
        if op == 0xEC:   # MOV Y,!abs
            self.y = self.rd(self.fetch16()); self.set_nz(self.y); return
        if op == 0x8E + 0x1000:  # 占位（不会命中）
            return
        if op == 0xFA:   # MOV dp,dp
            bb = self.fetch()
            da = self.dp(self.fetch())
            self.wr(da, self.rd(self.dp(bb))); return
        if op == 0xBA:   # MOVW YA,dp
            d0 = self.fetch()
            self.a = self.rd(self.dp(d0)); self.y = self.rd(self.dp((d0 + 1) & 0xFF))
            self.set_nz16((self.y << 8) | self.a); return
        if op == 0xDA:   # MOVW dp,YA
            d0 = self.fetch()
            self.wr(self.dp(d0), self.a); self.wr(self.dp((d0 + 1) & 0xFF), self.y); return

        # ---- 特殊 ALU / 标志 ----
        if op == 0x9F:   # XCN A
            self.a = ((self.a >> 4) | (self.a << 4)) & 0xFF
            self.set_nz(self.a); return
        if op == 0xDF:   # DAA
            t = self.a
            if (self.flag(EH)) or ((self.a & 0x0F) > 9):
                t += 0x06
            if (self.flag(EC)) or t > 0x9F:
                t += 0x60
            self.setf(EC, t > 0xFF)
            self.a = t & 0xFF
            self.set_nz(self.a); return
        if op == 0xBE:   # DAS
            t = self.a
            if (self.flag(EH)) or ((self.a & 0x0F) > 9):
                t -= 0x06
            if (self.flag(EC)) or t > 0x9F:
                t -= 0x60
            self.setf(EC, t >= 0)
            self.a = t & 0xFF
            self.set_nz(self.a); return
        if op in (0x60, 0x80, 0xED, 0xE0, 0x20, 0x40, 0xA0, 0xC0):
            if op == 0x60:
                self.setf(EC, False)
            elif op == 0x80:
                self.setf(EC, True)
            elif op == 0xED:
                self.setf(EC, not self.flag(EC))
            elif op == 0xE0:
                self.setf(EV, False); self.setf(EH, False)
            elif op == 0x20:
                self.psw &= ~EP
            elif op == 0x40:
                self.psw |= EP
            elif op == 0xA0:
                self.setf(EI, True)
            else:
                self.setf(EI, False)
            return

        # ---- 条件跳转（带内存操作数）----
        if op in (0x2E, 0xDE):       # CBNE dp,rel / CBNE dp+X,rel
            d0 = self.fetch()
            d = self.dp((d0 + self.x) & 0xFF) if op == 0xDE else self.dp(d0)
            rel = self.fetch()
            if rel >= 0x80:
                rel -= 0x100
            if self.a != self.rd(d):
                self.pc = (self.pc + rel) & 0xFFFF
            return
        if op == 0x6E:               # DBNZ dp,rel
            d = self.dp(self.fetch())
            rel = self.fetch()
            if rel >= 0x80:
                rel -= 0x100
            v = (self.rd(d) - 1) & 0xFF
            self.wr(d, v)
            if v:
                self.pc = (self.pc + rel) & 0xFFFF
            return
        if op == 0xFE:               # DBNZ Y,rel
            rel = self.fetch()
            if rel >= 0x80:
                rel -= 0x100
            self.y = (self.y - 1) & 0xFF
            if self.y:
                self.pc = (self.pc + rel) & 0xFFFF
            return
        if op == 0x4F:               # PCALL uu
            n = self.fetch()
            self.push16(self.pc)
            self.pc = 0xFF00 | n; return
        if op == 0x7F:               # RET1
            self.psw = self.pop()
            self.pc = self.pop16(); return

        raise RuntimeError("未实现的子集外操作码 %02X" % op)

    def pdp(self, idx):
        return ((0x100 if (self.psw & EP) else 0) + idx) & 0xFFFF

    def push(self, v):
        self.wr(0x0100 | self.sp, v)
        self.sp = (self.sp - 1) & 0xFF

    def pop(self):
        self.sp = (self.sp + 1) & 0xFF
        return self.rd(0x0100 | self.sp)

    def push16(self, v):
        self.push((v >> 8) & 0xFF)
        self.push(v & 0xFF)

    def pop16(self):
        lo = self.pop()
        hi = self.pop()
        return lo | (hi << 8)


# ---------------- 用例生成 ----------------
SUBSET_ALU = [0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19]
SUBSET_SHIFT = [0x0B, 0x0C, 0x1B, 0x1C]

# 显式操作码清单（不含 ALU/移位族，那些按 base+form 组合生成）
OPCODES = [
    # 栈
    0x2D, 0x4D, 0x6D, 0x0D, 0xAE, 0xCE, 0xEE, 0x8E,
    # 传送
    0xE8, 0xCD, 0x8D, 0x7D, 0x5D, 0xDD, 0xFD, 0x9D, 0xBD,
    0xE4, 0xE5, 0xC4, 0x8F,
    # 16 位
    0x1A, 0x3A, 0x5A, 0x7A, 0x9A, 0xCF, 0x9E,
    # 分支/调用
    0xF0, 0xD0, 0x2F, 0x5F, 0x3F, 0x6F, 0x4F, 0x7F,
    # 位操作
    0x02, 0x12, 0x0A, 0x4A, 0x8A,
    # 间接传送
    0xE6, 0xC6, 0xBF, 0xAF, 0xE7, 0xF7, 0xC7, 0xD7,
    0xF4, 0xF8, 0xF9, 0xEB, 0xFB, 0xE9, 0xEC, 0xFA, 0xBA, 0xDA,
    # 特殊 ALU / 标志
    0x9F, 0xDF, 0xBE, 0x60, 0x80, 0xED, 0xE0, 0x20, 0x40, 0xA0, 0xC0,
    # 条件跳转（带内存操作数）
    0x2E, 0xDE, 0x6E, 0xFE,
]


def gen_case(rng):
    r = rng.random()
    if r < 0.35:
        op = rng.choice(OPCODES)
    elif r < 0.75:
        base = rng.choice([0x00, 0x20, 0x40, 0x60, 0x80, 0xA0])
        op = base | rng.choice(SUBSET_ALU)
    else:
        base = rng.choice([0x00, 0x20, 0x40, 0x60, 0x80, 0xA0])
        op = base | rng.choice(SUBSET_SHIFT)
    # 代码字节：op + 最多 2 个操作数（用随机值）
    code = [op] + [rng.randrange(256) for _ in range(2)]

    spc = Spc()
    spc.a = rng.randrange(256)
    spc.x = rng.randrange(256)
    spc.y = rng.randrange(256)
    spc.sp = 0xEF
    spc.psw = (rng.randrange(256) & ~0x20) | 0x02   # P 位固定 0，简化地址计算
    spc.pc = PC_BASE

    # ★ 观测窗口 0x0000-0x02FF 整块随机：dp/栈/绝对/间接指针都落在这里，
    #   避免上一版"只随机前 48 字节、却按随机地址读"的错位。
    for i in range(WIN_SIZE):
        spc.ram[WIN_BASE + i] = rng.randrange(256)
    for i, b in enumerate(code):
        spc.ram[PC_BASE + i] = b

    init = (spc.a, spc.x, spc.y, spc.sp, spc.psw, spc.pc)
    init_win = [spc.ram[WIN_BASE + i] for i in range(WIN_SIZE)]

    spc.step()
    final = (spc.a, spc.x, spc.y, spc.sp, spc.psw, spc.pc)
    fin_win = [spc.ram[WIN_BASE + i] for i in range(WIN_SIZE)]
    return init, code, init_win, final, fin_win, spc.writes


def main():
    n = int(sys.argv[1]) if len(sys.argv) > 1 else 500
    out = sys.argv[2] if len(sys.argv) > 2 else r"gba/spc_cases.txt"
    rng = random.Random(20251101)
    lines = []
    for _ in range(n):
        init, code, iwin, fin, fwin, writes = gen_case(rng)
        wstr = " ".join("%X:%X" % w for w in writes)
        lines.append(
            "%02X %02X %02X %02X %02X %04X | %02X %02X %02X | %s | %02X %02X %02X %02X %02X %04X | %s | %s"
            % (*init, *code,
               " ".join("%02X" % b for b in iwin),
               *fin,
               " ".join("%02X" % b for b in fwin),
               wstr))
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print("wrote", out, len(lines), "cases")


if __name__ == "__main__":
    main()
