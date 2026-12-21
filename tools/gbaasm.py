# -*- coding: utf-8 -*-
"""gbaasm.py —— 自研迷你 ARM(ARMv4T) / THUMB 汇编器（第 75 轮：给 GBA 核心造夹具）

为什么自己写：本机没有任何 GBA/GB ROM，也不能拿商业 ROM 当验收基准（版权 + 不可预期）。
自写 ROM 同时是**首启内容**与**测试夹具**，且必须走与用户文件完全同一条载入路径。

编码表出处：与仓库里已用了 70 轮的 `tools/disasm.py` **交叉验证**（见 gbademo.py 的 --check）：
本模块每条指令都带一个 `mn`（预期助记符前缀），装配完用 disasm.py 反汇编回来，
断言首词与地址一致 —— 两个独立实现（装配器 vs 反汇编器）不一致就判红。
★ 只交叉验证**指令类别与字段**，真正的"语义对不对"由 ROM 在核心上跑出来的结果表决定。

用法（两趟：先记条目，再解标号）：
    a = Asm(0x08000000)
    a.lab('start'); a.mov('r0', 0x1234); a.b('start')
    blob, syms = a.build()
"""
import struct

COND = {"EQ":0,"NE":1,"CS":2,"CC":3,"MI":4,"PL":5,"VS":6,"VC":7,"HI":8,"LS":9,
        "GE":10,"LT":11,"GT":12,"LE":13,"AL":14}
# 与 disasm.py 的 DPOP 同序（独立实现的锚点）
DPOP = ["AND","EOR","SUB","RSB","ADD","ADC","SBC","RSC","TST","TEQ","CMP","CMN","ORR","MOV","BIC","MVN"]


def reg(x):
    """r0-r15 / sp=13 / lr=14 / pc=15"""
    if isinstance(x, int):
        return x & 0xF
    s = x.lower()
    fixed = {"sp":13, "lr":14, "pc":15}
    if s in fixed:
        return fixed[s]
    if s.startswith("r") and s[1:].isdigit():
        return int(s[1:]) & 0xF
    raise ValueError("非法寄存器 %r" % x)


def encode_imm(v):
    """8 位常数 + 偶数位右旋 ⇒ (rot, imm8)；失败返回 None"""
    v &= 0xFFFFFFFF
    for rot in range(16):
        n = (rot * 2) % 32
        cand = ((v << n) | (v >> (32 - n))) & 0xFFFFFFFF if n else v
        if cand <= 0xFF:
            return (rot << 8) | cand
    return None


class Asm:
    def __init__(self, base=0x08000000):
        self.base = base
        self.items = []          # (gen, text, mn)  gen: int 或 callable(syms,addr)->int
        self.syms = {}
        self.pool = []           # li() 攒下的字面量：(label, value)
        self.pool_base = None    # 非 None ⇒ 池放到该固定 ROM 地址，li() 用 r10 相对寻址
        self.offsets = []          # build() 填：每条条目的字节偏移
        self.thumb = False

    # ---------------- 基础设施 ----------------
    def _emit(self, gen, text, mn=""):
        self.items.append((gen, text, mn))
        return self

    def _isz(self, gen):
        if isinstance(gen, tuple):
            return 2 if gen[0] == 'h' else len(gen[1])
        return 4

    def size(self):
        """已发条目的真实字节数（bytes_/halfword 条目不是 4 字节 ⇒ 不能按条数算地址）"""
        return sum(self._isz(g) for g, _t, _m in self.items)

    @property
    def pc(self):
        return self.base + self.size()      # 标号一律落在代码区（字面量池在代码之后，地址由 build() 现算）

    def lab(self, name):
        self.syms[name] = self.pc
        return self

    def word(self, v, text=""):
        return self._emit(v & 0xFFFFFFFF, text or ".word 0x%X" % v)

    def halfword(self, v, text=""):
        return self._emit(("h", v & 0xFFFF), text or ".hword 0x%X" % v)

    def bytes_(self, bs, text=""):
        return self._emit(("b", bytes(bs)), text or ".bytes")

    def build(self):
        out = bytearray()
        self.offsets = []                       # 每条条目的**真实**字节偏移（bytes_/halfword 不是 4 字节）
        for gen, text, mn in self.items:
            self.offsets.append(len(out))
            addr = self.base + len(out)
            if isinstance(gen, tuple):
                if gen[0] == 'h': out += struct.pack("<H", gen[1])
                else: out += gen[1]
                continue
            v = gen(self.syms, addr) if callable(gen) else gen
            out += struct.pack("<I", v & 0xFFFFFFFF)
        # 字面量池：设了 pool_base 就放到那个固定 ROM 地址（li() 用 r10 相对寻址），否则紧跟代码尾部
        for idx, (name, val) in enumerate(self.pool):
            at = (self.pool_base + 4 * idx) if self.pool_base is not None else (self.base + len(out))
            v = val(self.syms) if callable(val) else val
            self.syms[name] = at
            while len(out) < at - self.base:
                out.append(0)
            out += struct.pack("<I", v & 0xFFFFFFFF)
        return bytes(out), self.syms

    # ---------------- 数据处理 ----------------
    def _op2(self, op2):
        """op2: int(立即数) / ('shift', rm, type, amount) / reg"""
        if isinstance(op2, int):
            e = encode_imm(op2)
            if e is None:
                raise ValueError("立即数无法用 rotate 编码: 0x%X" % (op2 & 0xFFFFFFFF))
            return (1 << 25) | e
        return reg(op2)

    def dp(self, mn, rd=None, rn=None, op2=0, s=False, cond="AL"):
        op = DPOP.index(mn)
        c = COND[cond]
        w = (c << 28) | (op << 21) | ((1 if s else 0) << 20)
        imm = isinstance(op2, int)
        w |= (1 << 25) if imm else 0
        if rd is not None: w |= reg(rd) << 12
        if rn is not None: w |= reg(rn) << 16
        w |= self._op2(op2) if imm else (reg(op2) if not isinstance(op2, tuple) else self._shift(op2))
        return self._emit(w, "%s%s %s" % (mn, "S" if s and op not in (8,9,10,11) else "", _fmt(rd, rn, op2, imm)), mn)

    def _shift(self, t):
        kind, rm, amt = t[0], t[1], t[2]
        sh = {"LSL":0, "LSR":1, "ASR":2, "ROR":3}[kind]
        if kind == "LSL" and amt == 0: return reg(rm)
        return reg(rm) | (amt << 7) | (sh << 5)

    def mov(self, rd, op2, s=False, cond="AL"):
        """MOV —— 立即数不可 rotate 编码时自动改走字面量池（真汇编器的 =form 行为）"""
        if isinstance(op2, int) and not s and encode_imm(op2) is None:
            return self.li(rd, op2)
        return self.dp("MOV", rd, None, op2, s, cond)
    def mvn(self, rd, op2, s=False, cond="AL"):  return self.dp("MVN", rd, None, op2, s, cond)
    def add(self, rd, rn, op2, s=False, cond="AL"): return self.dp("ADD", rd, rn, op2, s, cond)
    def sub(self, rd, rn, op2, s=False, cond="AL"): return self.dp("SUB", rd, rn, op2, s, cond)
    def rsb(self, rd, rn, op2, s=False, cond="AL"): return self.dp("RSB", rd, rn, op2, s, cond)
    def andr(self, rd, rn, op2, s=False, cond="AL"): return self.dp("AND", rd, rn, op2, s, cond)
    def orr(self, rd, rn, op2, s=False, cond="AL"):  return self.dp("ORR", rd, rn, op2, s, cond)
    def eor(self, rd, rn, op2, s=False, cond="AL"):  return self.dp("EOR", rd, rn, op2, s, cond)
    def bic(self, rd, rn, op2, s=False, cond="AL"):  return self.dp("BIC", rd, rn, op2, s, cond)
    def tst(self, rn, op2, cond="AL"):  return self.dp("TST", None, rn, op2, True, cond)
    def teq(self, rn, op2, cond="AL"):  return self.dp("TEQ", None, rn, op2, True, cond)
    def cmp(self, rn, op2, cond="AL"):  return self.dp("CMP", None, rn, op2, True, cond)
    def cmn(self, rn, op2, cond="AL"):  return self.dp("CMN", None, rn, op2, True, cond)

    def mul(self, rd, rm, rs=0, s=False, cond="AL"):
        """MUL Rd, Rm, Rs  (Rn=0)"""
        c = COND[cond]
        w = (c << 28) | ((1 if s else 0) << 20) | (reg(rs) << 8) | (reg(rd) << 16) | (reg(rm)) | 0x90
        return self._emit(w, "MUL r%d, r%d, r%d" % (reg(rd), reg(rm), reg(rs)), "MUL")

    def mla(self, rd, rm, rs, rn, s=False, cond="AL"):
        c = COND[cond]
        w = (c << 28) | (1 << 21) | ((1 if s else 0) << 20) | (reg(rs) << 8) | (reg(rd) << 16) | (reg(rn) << 12) | reg(rm) | 0x90
        return self._emit(w, "MLA r%d, r%d, r%d, r%d" % (reg(rd), reg(rm), reg(rs), reg(rn)), "MLA")

    def _mul_l(self, mn, rdlo, rdhi, rm, rs, s, cond):
        # ARMv4 长乘：bit23 = M(长) 恒 1、bit22 = U(有符号)、bit21 = A(累加)、bit20 = S
        op = {"UMULL":0, "UMLAL":1, "SMULL":2, "SMLAL":3}[mn]
        c = COND[cond]
        w = (c << 28) | (1 << 23) | (op << 21) | ((1 if s else 0) << 20) | (reg(rs) << 8)             | (reg(rdhi) << 16) | (reg(rdlo) << 12) | reg(rm) | 0x90
        return self._emit(w, "%s r%d, r%d, r%d, r%d" % (mn, reg(rdlo), reg(rdhi), reg(rm), reg(rs)), mn)

    def umull(self, rdlo, rdhi, rm, rs, s=False, cond="AL"): return self._mul_l("UMULL", rdlo, rdhi, rm, rs, s, cond)
    def smull(self, rdlo, rdhi, rm, rs, s=False, cond="AL"): return self._mul_l("SMULL", rdlo, rdhi, rm, rs, s, cond)

    # ---------------- 加载/存储 ----------------
    def _mem(self, mn, rd, rn, off, w=False, pre=True, idx_shift=None, cond="AL"):
        c = COND[cond]
        L = 1 if mn.startswith("L") else 0
        B = 1 if mn.endswith("B") else 0
        H = 1 if idx_shift is not None else 0
        # ★ U 位（bit23）：偏移非负 ⇒ 1。旧实现恒置 0 ⇒ 所有正偏移被编成"向下"（STR r0,[r4,#-4]!）
        wv = (c << 28) | (0x2 << 25) | ((1 if pre else 0) << 24) | (1 << 23) | ((1 << 22) if H else 0) \
             | ((1 if w else 0) << 21) | (L << 20) | (reg(rn) << 16) | (reg(rd) << 12)
        if H:
            # 半字/有符号传输（照 tools/disasm.py 的解码式反推）：bit7、bit4 恒 1；bits6-5 = 类型；
            # 立即数形式 bit22=1 且偏移拆成 [11:8]=高 4 位、[3:0]=低 4 位。
            sh = {"H":1, "SB":2, "SH":3}[idx_shift]
            wv &= ~(7 << 25)                      # ★ 半字传输的 op 场是 bits27-25 = 000（通用前缀给的 bit26 要清掉）
            wv |= (1 << 7) | (1 << 4) | (sh << 5)
            if isinstance(off, int):
                wv |= (1 << 22) | (((off >> 4) & 0xF) << 8) | (off & 0xF)
                if off < 0: wv &= ~(1 << 23)
            else:
                wv |= reg(off)
            return self._emit(wv, "%s r%d,[r%d,#0x%X]" % (mn, reg(rd), reg(rn), off if isinstance(off, int) else 0), mn[:4])
        if isinstance(off, int):
            wv |= (abs(off) & 0xFFF)
            if off < 0: wv &= ~(1 << 23)
        else:
            wv |= (1 << 25) | reg(off)
        # ★ 第 80 轮修复：字节传输（LDRB/STRB）必须置 bit22 —— B 标志此前算了却从未用上，
        #   字节读写全被发射成 32 位 STR/LDR（FLASH 命令只能走 8 位总线 ⇒ 状态机永远收不到命令）。
        if B: wv |= 1 << 22
        if w: wv |= 1 << 21
        return self._emit(wv, "%s r%d,[r%d,#0x%X]%s" % (mn, reg(rd), reg(rn), abs(off) if isinstance(off, int) else 0, "!" if w else ""), mn[:3])

    def ldr(self, rd, rn, off=0, w=False, pre=True, cond="AL"):  return self._mem("LDR", rd, rn, off, w, pre, None, cond)
    def str(self, rd, rn, off=0, w=False, pre=True, cond="AL"):  return self._mem("STR", rd, rn, off, w, pre, None, cond)
    def ldrb(self, rd, rn, off=0, w=False, pre=True, cond="AL"): return self._mem("LDRB", rd, rn, off, w, pre, None, cond)
    def strb(self, rd, rn, off=0, w=False, pre=True, cond="AL"): return self._mem("STRB", rd, rn, off, w, pre, None, cond)
    def ldrh(self, rd, rn, off=0, w=False, pre=True, cond="AL"): return self._mem("LDRH", rd, rn, off, w, pre, "H", cond)
    def strh(self, rd, rn, off=0, w=False, pre=True, cond="AL"): return self._mem("STRH", rd, rn, off, w, pre, "H", cond)
    def ldrsb(self, rd, rn, off=0, w=False, pre=True, cond="AL"):return self._mem("LDRSB", rd, rn, off, w, pre, "SB", cond)
    def ldrsh(self, rd, rn, off=0, w=False, pre=True, cond="AL"):return self._mem("LDRSH", rd, rn, off, w, pre, "SH", cond)

    def ldr_pc(self, rd, label, cond="AL"):
        """LDR Rd, [pc, #label-(pc+8)] —— 字面量池访问（ARM 的 pc 相对读只有 ±4KB，可正可负）"""
        def gen(s, a, rd=rd, label=label, c=COND[cond]):
            d = s[label] - (a + 8)
            if not (-4096 <= d <= 4095):
                raise ValueError("字面量池越界：%s 距用点 %d 字节（须 ±4KB 内）" % (label, d))
            return (c << 28) | (0x2 << 25) | (1 << 24) | ((1 if d >= 0 else 0) << 23) | (1 << 20) \
                   | (15 << 16) | (reg(rd) << 12) | (abs(d) & 0xFFF)
        return self._emit(gen, "LDR r%d, =%s" % (reg(rd), label), "LDR")

    def li(self, rd, val):
        """任意 32 位常数。
        · 设过 set_pool_base() ⇒ 走 `LDR rd,[r10,#池偏移]`（池在固定地址，r10 由 init_pool_base() 装好基址）
          —— 这是远距离常数的标准做法，不受代码到池的 ±4KB 限制。
        · 否则退回 `LDR rd,[pc,#imm]`（池紧跟代码之后）。
        val 可以是 callable(syms)->int（要等所有标号定完才知道值的池项，如预装配的跳转字）。
        """
        name = "__lit_%d" % len(self.pool)
        self.pool.append((name, val if callable(val) else (val & 0xFFFFFFFF)))
        if self.pool_base is not None:
            idx = len(self.pool) - 1
            if idx * 4 > 0xFFF:
                raise ValueError("字面量池超过 4KB（%d 项）⇒ 需要第二个基址寄存器" % len(self.pool))
            c = COND["AL"]
            return self._emit((c << 28) | (0x2 << 25) | (1 << 24) | (1 << 23) | (1 << 20)
                              | (10 << 16) | (reg(rd) << 12) | (idx * 4),
                              "LDR r%d, [r10,#0x%X]  ; =0x%X" % (reg(rd), idx * 4, 0), "LDR")
        return self.ldr_pc(rd, name)

    def set_pool_base(self, addr):
        """声明字面量池的固定 ROM 地址（build() 会把池放到这里）。"""
        self.pool_base = addr
        return self

    def init_pool_base(self, hi_imm, lo_imm):
        """用两条**可 rotate 编码**的指令把池基址装进 r10（不能走 li，否则第一条 li 就要用还没装好的 r10）。"""
        if encode_imm(hi_imm) is None or encode_imm(lo_imm) is None:
            raise ValueError("池基址的两段立即数必须可 rotate 编码（给的是 0x%X / 0x%X）" % (hi_imm, lo_imm))
        self.dp("MOV", 'r10', None, hi_imm)
        self.dp("ORR", 'r10', 'r10', lo_imm)
        return self

    def pad_to(self, addr, text="pad"):
        n = addr - (self.base + self.size())
        if n < 0:
            raise ValueError("pad_to(0x%X)：当前已到 0x%X" % (addr, self.base + self.size()))
        return self.bytes_(b'\0' * n, text)

    def _block(self, mn, rn, list_, w, cond):
        c = COND[cond]
        L = 1 if mn.startswith("LDM") else 0
        # ★ P/U 位照 ARM 寻址模式表：IA = P0 U1 / IB = P1 U1 / DA = P0 U0 / DB = P1 U0
        #   （旧实现把 IA 编成 IB、DB 编成 IA ⇒ PUSH/POP 存取地址错开，实测 r8 压栈弹回是 0）
        U = 1 if mn.endswith("IA") else 0
        P = 1 if mn.endswith("DB") else 0
        mask = 0
        for x in list_:
            mask |= 1 << reg(x)
        return self._emit((c << 28) | (0x4 << 25) | (P << 24) | (U << 23) | ((1 if w else 0) << 21) | (L << 20)
                          | (reg(rn) << 16) | mask, "%s r%d%s {%s}" % (mn, reg(rn), "!" if w else "",
                          ",".join("r%d" % reg(x) for x in list_)), mn[:3])

    def ldmia(self, rn, list_, w=True, cond="AL"):  return self._block("LDMIA", rn, list_, w, cond)
    def stmia(self, rn, list_, w=True, cond="AL"):  return self._block("STMIA", rn, list_, w, cond)
    def stmdb(self, rn, list_, w=True, cond="AL"):
        c = COND[cond]
        mask = sum(1 << reg(x) for x in list_)
        # STMDB = P1 U0（PUSH {..} 的规范编码是 0xE92Dxxxx；旧写法给出 0xE8AD = STMIA ⇒ 栈向上长）
        return self._emit((c << 28) | (0x4 << 25) | (1 << 24) | (0 << 23) | ((1 if w else 0) << 21) | (reg(rn) << 16) | mask,
                          "STMDB r%d%s {r%s}" % (reg(rn), "!" if w else "", ",".join(str(reg(x)) for x in list_)), "STM")

    def push(self, list_, cond="AL"):  return self.stmdb("sp", list_, True, cond)
    def pop(self, list_, cond="AL"):   return self.ldmia("sp", list_, True, cond)

    # ---------------- 分支 ----------------
    def b(self, label, cond="AL"):  return self._br(False, label, cond)
    def bl(self, label, cond="AL"): return self._br(True, label, cond)

    def _br(self, link, label, cond):
        c = COND[cond]
        return self._emit(lambda s, a, l=label, k=link, c=c:
                          (c << 28) | (0x5 << 25) | ((1 if k else 0) << 24)
                          | (((s[l] - (a + 8)) >> 2) & 0xFFFFFF),
                          "%s %s%s" % ("BL" if link else "B", cond if cond != "AL" else "", label), "B")

    def bx(self, rm, cond="AL"):
        c = COND[cond]
        return self._emit((c << 28) | 0x012FFF10 | reg(rm), "BX r%d" % reg(rm), "BX")

    def blx_r(self, rm, cond="AL"):
        c = COND[cond]
        return self._emit((c << 28) | 0x012FFF30 | reg(rm), "BLX r%d" % reg(rm), "BLX")

    def swi(self, num, cond="AL"):
        c = COND[cond]
        return self._emit((c << 28) | (0xF << 24) | (num & 0xFFFFFF), "SWI 0x%X" % num, "SWI")

    # ---------------- MSR/MRS ----------------
    def mrs(self, rd, spsr=False, cond="AL"):
        c = COND[cond]
        return self._emit((c << 28) | 0x010F0000 | ((1 << 22) if spsr else 0) | (reg(rd) << 12),
                          "MRS r%d, %s" % (reg(rd), "SPSR" if spsr else "CPSR"), "MRS")

    def msr(self, mask, val, spsr=False, cond="AL"):
        """mask: 'cpsr'/'cpsr_flg'/位串 'csxf'"""
        c = COND[cond]
        bits = 0
        m = mask.lower().replace("cpsr", "").replace("spsr", "")
        for ch in m:
            if ch not in "fsxc":
                continue                                   # 分隔符（下划线等）忽略
            bits |= {"f": 1 << 3, "s": 1 << 2, "x": 1 << 1, "c": 1 << 0}[ch]
        if bits == 0: bits = 0xF
        base = (c << 28) | 0x0120F000 | ((1 << 22) if spsr else 0) | (bits << 16)
        if isinstance(val, int):
            e = encode_imm(val)
            if e is None: raise ValueError("MSR 立即数不可编码")
            return self._emit(base | (1 << 21) | e, "MSR %s, #0x%X" % (mask, val), "MSR")
        return self._emit(base | reg(val), "MSR %s, r%d" % (mask, reg(val)), "MSR")

    # ---------------- THUMB ----------------
    # ★ 本轮不做 THUMB 互操作测试：THUMB 解码器已被 NDS 核心（真实商业 ROM 大量 Thumb 代码）验证过 70 轮，
    #   GBA 侧重复测收益低；且其编码表当前缺少可当场核对的出处 ⇒ 留 R76。


def _fmt(rd, rn, op2, imm):
    def r(x): return "r%d" % reg(x) if x is not None else "?"
    o = ("#0x%X" % op2) if imm else (("%s r%d,#%d" % (op2[0], reg(op2[1]), op2[2])) if isinstance(op2, tuple) else r(op2))
    if rd is not None and rn is not None: return "%s, %s, %s" % (r(rd), r(rn), o)
    if rd is not None: return "%s, %s" % (r(rd), o)
    if rn is not None: return "%s, %s" % (r(rn), o)
    return ""
