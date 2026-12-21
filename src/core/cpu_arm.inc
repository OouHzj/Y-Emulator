// cpu_arm.inc - ARM 指令执行（被 cpu.h 包含）
#pragma once

template<typename BusT>
void CPU<BusT>::ExecARM(u32 op)
{
    u32 pc = CurPC();
    u32 cond = op >> 28;
    if (cond == 0xF) {
        // ARMv5 特例：cond=1111 且 bits[27:25]=101 → BLX 立即数（无条件、切 Thumb）
        if ((op & 0x0E000000) == 0x0A000000) {
            u32 off = op & 0x00FFFFFF;
            if (off & 0x00800000) off |= 0xFF000000;
            u32 target = pc + 8 + (off << 2) + ((op >> 23) & 2);   // H 位（bit24）补半字
            r[14] = pc + 4;
            cpsr |= FLAG_T;
            r[15] = target & ~1u;
            return;
        }
        bus->OnUndefined(op, false);
        return;
    }
    if (cond != 0xEu && !Cond(cond)) {
        return;
    }

    // ---------- 分支 ----------
    if ((op & 0x0E000000) == 0x0A000000) {
        u32 off = op & 0x00FFFFFF;
        if (off & 0x00800000) off |= 0xFF000000;
        u32 target = pc + 8 + (off << 2);
        if (op & (1u << 24)) r[14] = pc + 4;
        r[15] = target & ~3u;
        return;
    }

    // ---------- 数据处理族 ----------
    if ((op & 0x0C000000) == 0x00000000) {
        // 乘法 / 交换 / 半字传输 / 杂项 / DSP（v5TE）
        u32 pat = op & 0x0F0000F0;

        // MUL / MLA：0000000S
        if ((op & 0x0FC000F0) == 0x00000090) {
            u32 rd = (op >> 16) & 0xF, rn = (op >> 12) & 0xF, rs = (op >> 8) & 0xF, rm = op & 0xF;
            u32 res = Reg(rm, pc) * Reg(rs, pc);
            if (op & (1u << 21)) res += Reg(rn, pc);
            r[rd] = res;
            if (op & (1u << 20)) { SetNZ(res); SetFlag(FLAG_C, false); /* C 不固定，可忽略 */ }
            return;
        }
        // UMULL/UMLAL/SMULL/SMLAL：00001UAS
        if ((op & 0x0F8000F0) == 0x00800090) {
            u32 rdhi = (op >> 16) & 0xF, rdlo = (op >> 12) & 0xF;
            u32 rs = (op >> 8) & 0xF, rm = op & 0xF;
            bool sign = (op & (1u << 22)) != 0;
            bool acc  = (op & (1u << 21)) != 0;
            u64 res;
            if (sign) res = (u64)(s64)(s32)Reg(rm, pc) * (s64)(s32)Reg(rs, pc);
            else      res = (u64)Reg(rm, pc) * (u64)Reg(rs, pc);
            if (acc) {
                u64 acc64 = ((u64)r[rdhi] << 32) | r[rdlo];
                if (sign) res = (u64)((s64)acc64 + (s64)res);
                else      res = acc64 + res;
            }
            r[rdlo] = (u32)res; r[rdhi] = (u32)(res >> 32);
            if (op & (1u << 20)) { SetFlag(FLAG_N, (res >> 63) & 1); SetFlag(FLAG_Z, res == 0); SetFlag(FLAG_C, false); }
            return;
        }
        // SWP / SWPB：00010000
        if ((op & 0x0FB00FF0) == 0x01000090) {
            u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF, rm = op & 0xF;
            u32 addr = Reg(rn, pc);
            if (op & (1u << 22)) {
                u8 v = bus->Read8(addr);
                bus->Write8(addr, (u8)Reg(rm, pc));
                r[rd] = v;
            } else {
                u32 v = bus->Read32(addr & ~3u);
                bus->Write32(addr & ~3u, Reg(rm, pc));
                r[rd] = v;
            }
            return;
        }
        // CLZ：00010110 1111
        if ((op & 0x0FFF0FF0) == 0x016F0F10) {
            u32 rd = (op >> 12) & 0xF, rm = op & 0xF;
            u32 v = Reg(rm, pc);
            u32 c = 0;
            while (c < 32 && !(v & (1u << 31))) { v <<= 1; c++; }
            r[rd] = c;
            return;
        }
        // QADD/QSUB/QDADD/QDSUB：00010x00
        if ((op & 0x0F9000F0) == 0x01000050) {
            u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF, rm = op & 0xF;
            u32 a = Reg(rn, pc), b = Reg(rm, pc);
            u32 r2 = op & 0x60;
            u32 res;
            if (r2 == 0x00) { // QADD
                s64 v = (s64)(s32)a + (s64)(s32)b;
                if (v > 0x7FFFFFFF) { v = 0x7FFFFFFF; cpsr |= FLAG_Q; }
                if (v < (s64)(s32)0x80000000) { v = (s64)(s32)0x80000000; cpsr |= FLAG_Q; }
                res = (u32)(s32)v;
            } else if (r2 == 0x20) { // QSUB
                s64 v = (s64)(s32)a - (s64)(s32)b;
                if (v > 0x7FFFFFFF) { v = 0x7FFFFFFF; cpsr |= FLAG_Q; }
                if (v < (s64)(s32)0x80000000) { v = (s64)(s32)0x80000000; cpsr |= FLAG_Q; }
                res = (u32)(s32)v;
            } else { // QDADD / QDSUB
                s64 dbl = (s64)(s32)b * 2;
                if (dbl > 0x7FFFFFFF) { dbl = 0x7FFFFFFF; cpsr |= FLAG_Q; }
                if (dbl < (s64)(s32)0x80000000) { dbl = (s64)(s32)0x80000000; cpsr |= FLAG_Q; }
                s64 v = (r2 == 0x40) ? (s64)(s32)a + dbl : (s64)(s32)a - dbl;
                if (v > 0x7FFFFFFF) { v = 0x7FFFFFFF; cpsr |= FLAG_Q; }
                if (v < (s64)(s32)0x80000000) { v = (s64)(s32)0x80000000; cpsr |= FLAG_Q; }
                res = (u32)(s32)v;
            }
            r[rd] = res;
            return;
        }
        // SMLAxy / SMLAWy / SMULWy / SMLALxy / SMULxy（ARMv5TE DSP 半字乘法族）
        if ((op & 0x0F900090) == 0x01000080) {
            u32 rd = (op >> 16) & 0xF, rn = (op >> 12) & 0xF, rs = (op >> 8) & 0xF, rm = op & 0xF;
            s32 a = (s32)Reg(rm, pc), b = (s32)Reg(rs, pc);
            bool x = (op >> 5) & 1, y = (op >> 6) & 1;
            s32 av = x ? (a >> 16) : (s16)a;
            s32 bv = y ? (b >> 16) : (s16)b;
            switch ((op >> 21) & 0x3) {
                case 0: {   // SMLAxy Rd, Rm, Rs, Rn
                    s64 v = (s64)av * (s64)bv + (s64)(s32)Reg(rn, pc);
                    if (v > 0x7FFFFFFFLL || v < -0x80000000LL) cpsr |= FLAG_Q;
                    r[rd] = (u32)(s32)v;
                    return;
                }
                case 1: {   // SMLAWy (x=0) / SMULWy (x=1)
                    s64 prod = ((s64)a * (s64)bv) >> 16;
                    if (!x) {
                        s64 v = prod + (s64)(s32)Reg(rn, pc);
                        if (v > 0x7FFFFFFFLL || v < -0x80000000LL) cpsr |= FLAG_Q;
                        r[rd] = (u32)(s32)v;
                    } else {
                        r[rd] = (u32)(s32)prod;
                    }
                    return;
                }
                case 2: {   // SMLALxy RdLo(=rn), RdHi(=rd), Rm, Rs
                    s64 acc = ((s64)(s32)r[rd] << 32) | (u64)r[rn];
                    s64 rr = acc + (s64)av * (s64)bv;
                    r[rn] = (u32)rr;
                    r[rd] = (u32)(rr >> 32);
                    return;
                }
                default: {  // SMULxy Rd, Rm, Rs
                    r[rd] = (u32)(av * bv);
                    return;
                }
            }
        }
        // LDRD/STRD（ARMv5TE：bit20=0, bits[7:4]=1101(LDRD) / 1111(STRD)）
        if ((op & 0x0E1000D0) == 0x000000D0) {
            u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF;
            bool pre = (op >> 24) & 1, up = (op >> 23) & 1, immed = (op >> 22) & 1;
            bool wb = (op >> 21) & 1;
            bool isStore = ((op >> 5) & 1) != 0;
            u32 off = immed ? (((op >> 4) & 0xF0u) | (op & 0xFu)) : Reg(op & 0xF, pc);
            u32 addr = Reg(rn, pc);
            u32 ea = pre ? (up ? addr + off : addr - off) : addr;
            if (!isStore) {
                u32 v1 = bus->Read32(ea & ~3u), v2 = bus->Read32((ea + 4) & ~3u);
                if (!pre || wb) r[rn] = up ? addr + off : addr - off;
                r[rd] = v1;
                if (rd + 1 < 16) r[rd + 1] = v2;
            } else {
                bus->Write32(ea & ~3u, r[rd]);
                bus->Write32((ea + 4) & ~3u, (rd + 1 < 16) ? r[rd + 1] : 0u);
                if (!pre || wb) r[rn] = up ? addr + off : addr - off;
            }
            return;
        }
        // 半字与有符号字节传输：000xxxx1 / 000xxxxB
        if ((op & 0x0E000090) == 0x00000090 && (op & 0x60) != 0) {
            u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF;
            bool pre = (op >> 24) & 1, up = (op >> 23) & 1, immed = (op >> 22) & 1;
            bool wb = (op >> 21) & 1, load = (op >> 20) & 1;
            u32 kind = (op >> 5) & 0x3;   // 1=H, 2=SB, 3=SH
            u32 off = immed ? (((op >> 4) & 0xF0) | (op & 0xF)) : Reg(op & 0xF, pc);
            u32 addr = Reg(rn, pc);
            u32 ea = pre ? (up ? addr + off : addr - off) : addr;
            if (load) {
                u32 v = 0;
                if (kind == 1) v = bus->Read16(ea & ~1u);
                else if (kind == 2) v = (u32)(s32)(s8)bus->Read8(ea);
                else v = (u32)(s32)(s16)bus->Read16(ea & ~1u);
                r[rd] = v;
            } else {
                bus->Write16(ea & ~1u, (u16)r[rd]);
            }
            if (!pre || wb) r[rn] = up ? addr + off : addr - off;
            return;
        }
        // MRS / MSR
        // 掩码必须保留 bit22（R 位，区分 CPSR/SPSR），否则 MRS Rd,SPSR 会被误判为 MRS Rd,CPSR
        if ((op & 0x0FFF0000) == 0x010F0000) {   // MRS Rd, CPSR（R=0）
            r[(op >> 12) & 0xF] = cpsr;
            return;
        }
        if ((op & 0x0FFF0000) == 0x014F0000) {   // MRS Rd, SPSR（R=1）
            r[(op >> 12) & 0xF] = bank_spsr[ModeIdx()];
            return;
        }
        if ((op & 0x0FB0FFF0) == 0x0120F000) {   // MSR reg
            u32 rm = op & 0xF;
            u32 val = Reg(rm, pc);
            u32 mask = 0;
            if (op & (1u << 16)) mask |= 0x000000FF;
            if (op & (1u << 17)) mask |= 0x0000FF00;
            if (op & (1u << 18)) mask |= 0x00FF0000;
            if (op & (1u << 19)) mask |= 0xFF000000;
            u32 oldmode = cpsr & 0x1F;
            if (op & (1u << 22)) {   // SPSR
                bank_spsr[ModeIdx()] = (bank_spsr[ModeIdx()] & ~mask) | (val & mask);
            } else {
                u32 nc = (cpsr & ~mask) | (val & mask);
                if ((nc & 0x1F) != oldmode) {
                    // 模式切换要搬运存储体
                    u32 saveCs = nc;
                    // 先保存当前，切换后再恢复标志位
                    SwapBanks(ModeIdx(), ModeIdxOf(nc));
                    cpsr = saveCs;
                } else {
                    cpsr = nc;
                }
            }
            return;
        }
        if ((op & 0x0FB0F000) == 0x0320F000) {   // MSR imm
            u32 imm = RotateRight(op & 0xFF, ((op >> 8) & 0xF) * 2);
            u32 mask = 0;
            if (op & (1u << 16)) mask |= 0x000000FF;
            if (op & (1u << 17)) mask |= 0x0000FF00;
            if (op & (1u << 18)) mask |= 0x00FF0000;
            if (op & (1u << 19)) mask |= 0xFF000000;
            u32 oldmode = cpsr & 0x1F;
            if (op & (1u << 22)) {
                bank_spsr[ModeIdx()] = (bank_spsr[ModeIdx()] & ~mask) | (imm & mask);
            } else {
                u32 nc = (cpsr & ~mask) | (imm & mask);
                if ((nc & 0x1F) != oldmode) {
                    SwapBanks(ModeIdx(), ModeIdxOf(nc));
                }
                cpsr = nc;
            }
            return;
        }
        // BX / BLX 寄存器
        if ((op & 0x0FFFFFF0) == 0x012FFF10 || (op & 0x0FFFFFF0) == 0x012FFF30) {
            u32 rm = op & 0xF;
            u32 target = Reg(rm, pc);
            if ((op & 0x0FFFFFF0) == 0x012FFF30) r[14] = pc + 4;  // BLX
            BranchTo(target);
            return;
        }
        // BKPT：本模拟器按未定义处理（不进入调试）
        if ((op & 0x0FF000F0) == 0x01200070) {
            bus->OnUndefined(op, false);
            EnterException(0x04, MODE_UND, pc + 4, true, false, true);
            return;
        }
        // ---- 普通数据处理 ----
        bool I = (op >> 25) & 1, S = (op >> 20) & 1;
        u32 opc = (op >> 21) & 0xF;
        u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF;
        u32 op2;
        bool shcarry = GetFlag(FLAG_C);
        if (I) {
            op2 = RotateRight(op & 0xFF, ((op >> 8) & 0xF) * 2);
            if ((op & 0xF00) != 0) shcarry = (op2 >> 31) & 1;
        } else {
            u32 rm = op & 0xF;
            u32 type = (op >> 5) & 0x3;
            u32 amt;
            if (op & 0x10) {         // 寄存器移位
                u32 rs = (op >> 8) & 0xF;
                amt = Reg(rs, pc) & 0xFF;
                if (rs == 15) amt = (pc + 12) & 0xFF;
                u32 v = Reg(rm, pc);
                if (rm == 15) v = pc + 8;
                // 寄存器移位量 0 = 不移位（与立即数编码里 #0 表示 #32 的语义不同！）
                // 曾因此使 `MOV r0, r3, ASR r2`（r2=0）返回 0 而非 r3，导致
                // ARM7 内核 CRC 校验（0x037F802C）算错、设置条目校验失败、ARM9 卡死。
                if (amt == 0) op2 = v;
                else op2 = Shift(v, type, amt, shcarry);
            } else {
                amt = (op >> 7) & 0x1F;
                u32 v = rm == 15 ? pc + 8 : r[rm];
                if (type == 0 && amt == 0) op2 = v;                 // LSL #0
                else if (amt == 0 && (type == 1 || type == 2)) {   // LSR/ASR #32
                    if (type == 1) { shcarry = (v >> 31) & 1; op2 = 0; }
                    else { shcarry = (v >> 31) & 1; op2 = (u32)(((s32)v) >> 31); }
                } else op2 = Shift(v, type, amt, shcarry);
            }
        }
        u32 a = Reg(rn, pc), b = op2, res = 0;
        bool writeRes = true, setFlags = S;
        switch (opc) {
            case 0x0: res = a & b; break;
            case 0x1: res = a ^ b; break;
            case 0x2: res = SubWithCarry(a, b, true, S);  setFlags = false; break;   // SUB
            case 0x3: res = SubWithCarry(b, a, true, S);  setFlags = false; break;   // RSB
            case 0x4: res = AddWithCarry(a, b, 0, S);     setFlags = false; break;   // ADD
            case 0x5: res = AddWithCarry(a, b, GetFlag(FLAG_C) ? 1 : 0, S); setFlags = false; break; // ADC
            case 0x6: res = SubWithCarry(a, b, GetFlag(FLAG_C), S); setFlags = false; break;         // SBC
            case 0x7: res = SubWithCarry(b, a, GetFlag(FLAG_C), S); setFlags = false; break;         // RSC
            case 0x8: res = a & b; writeRes = false; break;   // TST
            case 0x9: res = a ^ b; writeRes = false; break;   // TEQ
            case 0xA: res = SubWithCarry(a, b, true, true); writeRes = false; setFlags = false; break; // CMP
            case 0xB: res = AddWithCarry(a, b, 0, true);    writeRes = false; setFlags = false; break; // CMN
            case 0xC: res = a | b; break;
            case 0xD: res = b; break;
            case 0xE: res = a & ~b; break;
            default:  res = ~b; break;
        }
        if (setFlags) {
            SetNZ(res);
            SetFlag(FLAG_C, shcarry);
        }
        if (writeRes) {
            if (rd == 15) {
                if (S) {
                    // 异常返回：PC = 结果，CPSR = SPSR（含状态切换）
                    u32 ns = bank_spsr[ModeIdx()];
                    u32 oldmode = cpsr & 0x1F;
                    u32 nm = ns & 0x1F;
                    static int lgret = 0;
                    if (lgret < 40) { LOGI("异常返回 cpu%d PC=0x%08X 恢复CPSR=0x%08X(旧模式=0x%X)", cpuIdx, res, ns, oldmode); lgret++; }
                    if (oldmode == MODE_IRQ && nm != MODE_IRQ) irqRetCnt++;   // 探针：真正的"IRQ 返回"
                    if (nm != oldmode) {
                        SwapBanks(ModeIdx(), ModeIdxOf(ns));
                    }
                    cpsr = ns;
                    // T 位来自 SPSR：PRIV 态且 SPSR.T=1 时按半字对齐取指
                    r[15] = (ns & FLAG_T) ? (res & ~1u) : res;
                } else {
                    BranchTo(res);
                }
            } else {
                r[rd] = res;
            }
        }
        return;
    }

    // ---------- 单数据传送 ----------
    if ((op & 0x0C000000) == 0x04000000) {
        u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF;
        bool I = (op >> 25) & 1, P = (op >> 24) & 1, U = (op >> 23) & 1;
        bool B = (op >> 22) & 1, W = (op >> 21) & 1, L = (op >> 20) & 1;
        u32 off;
        if (!I) {              // I=0：12 位立即数偏移（ARM 单数据传送不做旋转，直接用低 12 位）
            off = op & 0xFFF;
        } else {               // I=1：寄存器偏移，必须套用移位（LSL/LSR/ASR/ROR），否则 [r1,r0,LSL #2] 会算错地址
            u32 rm = op & 0xF;
            int st = (int)((op >> 5) & 3);
            u32 sa = (op >> 7) & 0x1F;
            bool c = false;
            u32 base = (rm == 15) ? (pc + 12) : Reg(rm, pc);
            off = Shift(base, st, sa, c);
        }
        u32 addr = Reg(rn, pc);
        if (rn == 15) addr = pc + 8;
        u32 ea = P ? (U ? addr + off : addr - off) : addr;
        if (L) {
            u32 v;
            if (B) v = bus->Read8(ea);
            else v = bus->Read32(ea & ~3u);
            if (rd == 15) BranchTo(v);      // 写 PC 时按 bit0 切换状态（ARMv5）
            else r[rd] = v;
        } else {
            if (B) bus->Write8(ea, (u8)r[rd]);
            else bus->Write32(ea & ~3u, r[rd]);
        }
        if (!P || W) r[rn] = U ? addr + off : addr - off;
        return;
    }

    // ---------- 块传送 ----------
    if ((op & 0x0E000000) == 0x08000000) {
        u32 rn = (op >> 16) & 0xF;
        bool P = (op >> 24) & 1, U = (op >> 23) & 1, S = (op >> 22) & 1;
        bool W = (op >> 21) & 1, L = (op >> 20) & 1;
        u32 list = op & 0xFFFF;
        u32 n = BitCount(list);
        u32 addr = Reg(rn, pc);
        // ARM 块传送起始地址：
        //   P=1,U=0 DB: addr-4n ; P=1,U=1 IB: addr+4 ; P=0,U=0 DA: addr-4n+4 ; P=0,U=1 IA: addr
        u32 start = P ? (U ? addr + 4 : addr - 4 * n) : (U ? addr : addr - 4 * n + 4);
        u32 ea = start;
        // 用户模式寄存器访问（S 位）：r8-r14 取自 USR/SYS 存储体
        bool forceUsr = S && !(list & 0x8000);
        int usrIdx = ModeIdxOf(MODE_USR);
        int curIdx = ModeIdx();
        auto getr = [&](int i) -> u32 {
            if (forceUsr && i >= 8 && i <= 14) {
                if (i == 13) return bank_r13[usrIdx];
                if (i == 14) return bank_r14[usrIdx];
                if constexpr (CpuR8BankTrait<BusT>::kFiqOnly) {
                    return (curIdx == 1) ? bank_r8[usrIdx][i - 8] : r[i];
                }
                return bank_r8[usrIdx][i - 8];
            }
            return Reg(i, pc);
        };
        auto setr = [&](int i, u32 v) {
            if (forceUsr && i >= 8 && i <= 14) {
                if (i == 13) { bank_r13[usrIdx] = v; return; }
                if (i == 14) { bank_r14[usrIdx] = v; return; }
                if constexpr (CpuR8BankTrait<BusT>::kFiqOnly) {
                    if (curIdx == 1) bank_r8[usrIdx][i - 8] = v;
                    else r[i] = v;
                    return;
                }
                bank_r8[usrIdx][i - 8] = v; return;
            }
            r[i] = v;
        };
        if (L) {
            for (int i = 0; i < 16; i++) {
                if (list & (1u << i)) {
                    u32 v = bus->Read32(ea & ~3u);
                    if (i == 15) {
                        if (S) {
                            u32 ns = bank_spsr[ModeIdx()];
                            r[15] = v & ~3u;
                            u32 nm = ns & 0x1F;
                            if (nm != (cpsr & 0x1F)) {
                                SwapBanks(ModeIdx(), ModeIdxOf(ns));
                            }
                            cpsr = ns;
                        } else BranchTo(v);
                    } else setr(i, v);
                    ea += 4;
                }
            }
        } else {
            for (int i = 0; i < 16; i++) {
                if (list & (1u << i)) {
                    bus->Write32(ea & ~3u, getr(i));
                    ea += 4;
                }
            }
        }
        if (W) r[rn] = U ? addr + 4 * n : addr - 4 * n;
        (void)curIdx;
        return;
    }

    // ---------- 协处理器 / SWI ----------
    if ((op & 0x0F000000) == 0x0F000000) {           // SWI（兼容商业 ROM 的 (op>>16)&0xFF 与自制夹具的 op&0xFF）
        u32 swiNum = (op >> 16) & 0xFFu;
        if (swiNum == 0) swiNum = op & 0xFFu;
        DoSwi(swiNum);
        return;
    }
    if ((op & 0x0C000000) == 0x0C000000) {           // 协处理器
        u32 cpnum = (op >> 8) & 0xF;
        if (cpnum == 15) {
            u32 crn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF, crm = op & 0xF;
            u32 op2 = (op >> 5) & 7u;
            bool L = (op >> 20) & 1;
            if (L) {
                u32 v = 0;
                // CP15：仅实现必要的控制寄存器（游戏可读）
                if (crn == 1) v = 0x00012078;          // 控制寄存器
                else if (crn == 9 && crm == 1 && op2 == 0) v = dtcmBase | 0x0Au;
                else if (crn == 9 && crm == 1 && op2 == 1) v = 0x00000020u;
                else v = 0;
                r[rd] = v;
            } else {
                // 写 CP15（缓存/MMU/DTCM 等）——大多忽略；仅记录 DTCM 区寄存器（c9,c1,0）
                // WFI：MCR p15,0,Rt,c7,c0,4 → 进停机（ARM9 侧 RTOS 等待原语 0x02143648 用它）
                if (crn == 7 && crm == 0 && op2 == 4) {
                    // WFI 停机：续点同样是"下一条指令"。ARM9 的空闲原语是
                    // `0x02143648: MOV r0,#0; MCR WFI; BX LR` —— 续点正是 WFI 助手的 `BX LR`，
                    // 若唤醒时取中断会覆盖 LR，返回后 BX LR 跳野地址（实测卡 0x02143654 自环）。
                    AdvanceHaltPointPastBxLr();
                    halted = true; haltEnterCnt++;               // 探针：WFI 停机次数
                    return;
                }
                if (crn == 9 && crm == 1) {
                    if (op2 == 0) {
                        u32 nv = r[rd] & 0xFFFFF000u;
                        static int lg9 = 0;
                        if (lg9++ < 8)
                            LOGI("CP15 c9,c1,0 写: 值=0x%08X → DTCM 基址=0x%08X (cpu%d)", r[rd], nv, cpuIdx);
                        dtcmBase = nv;
                    } else if (op2 == 1) {
                        static int lgi = 0;
                        if (lgi++ < 8)
                            LOGI("CP15 c9,c1,1 写: 值=0x%08X → ITCM 区域 (cpu%d)", r[rd], cpuIdx);
                    }
                }
                (void)crm;
            }
            return;
        }
        // 其它协处理器指令按 NOP 处理
        return;
    }

    bus->OnUndefined(op, false);
    EnterException(0x04, MODE_UND, pc + 4, true, false, true);
}