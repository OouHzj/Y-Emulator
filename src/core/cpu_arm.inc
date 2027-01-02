// cpu_arm.inc - ARM 指令执行（被 cpu.h 包含）
// 热路径（条件判别 / B·BL / 普通数据处理 / LDR·STR）精简内联以消除逐指令栈帧与寄存器溢出，
// 冷路径（乘/交换/半字/DSP/MRS·MSR/BX/LDM·STM/SWI/CP15/异常返回）拆入 noinline 助手。
#pragma once

template<typename BusT>
[[gnu::noinline]] void CPU<BusT>::ExecARMExceptionReturn(u32 res)
{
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
}

template<typename BusT>
[[gnu::noinline]] void CPU<BusT>::ExecARMSlow(u32 op, u32 pc)
{
    // ---------- 数据处理扩展族：乘 / 交换 / 双字 / 半字 / DSP / MRS·MSR / BX·BLX / BKPT ----------
    if ((op & 0x0C000000u) == 0x00000000u) {
        if ((op & (1u << 25)) == 0u) {
            if ((op & 0x90u) == 0x90u) {
                // MUL / MLA：0000000S
                if ((op & 0x0FC000F0) == 0x00000090) {
                    u32 rd = (op >> 16) & 0xF, rn = (op >> 12) & 0xF, rs = (op >> 8) & 0xF, rm = op & 0xF;
                    u32 res = Reg(rm, pc) * Reg(rs, pc);
                    if (op & (1u << 21)) res += Reg(rn, pc);
                    r[rd] = res;
                    if (op & (1u << 20)) { SetNZ(res); SetFlag(FLAG_C, false); }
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
            }
            if ((op & 0x01900000u) == 0x01000000u) {
                // CLZ：00010110 1111
                if ((op & 0x0FFF0FF0) == 0x016F0F10) {
                    u32 rd = (op >> 12) & 0xF, rm = op & 0xF;
                    u32 v = Reg(rm, pc);
                    r[rd] = v ? (u32)__builtin_clz(v) : 32u;
                    return;
                }
                // QADD/QSUB/QDADD/QDSUB：00010x00
                if ((op & 0x0F9000F0) == 0x01000050) {
                    u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF, rm = op & 0xF;
                    u32 a = Reg(rn, pc), b = Reg(rm, pc);
                    u32 r2 = op & 0x60;
                    u32 res;
                    if (r2 == 0x00) {
                        s64 v = (s64)(s32)a + (s64)(s32)b;
                        if (v > 0x7FFFFFFF) { v = 0x7FFFFFFF; cpsr |= FLAG_Q; }
                        if (v < (s64)(s32)0x80000000) { v = (s64)(s32)0x80000000; cpsr |= FLAG_Q; }
                        res = (u32)(s32)v;
                    } else if (r2 == 0x20) {
                        s64 v = (s64)(s32)a - (s64)(s32)b;
                        if (v > 0x7FFFFFFF) { v = 0x7FFFFFFF; cpsr |= FLAG_Q; }
                        if (v < (s64)(s32)0x80000000) { v = (s64)(s32)0x80000000; cpsr |= FLAG_Q; }
                        res = (u32)(s32)v;
                    } else {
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
                        case 0: {
                            s64 v = (s64)av * (s64)bv + (s64)(s32)Reg(rn, pc);
                            if (v > 0x7FFFFFFFLL || v < -0x80000000LL) cpsr |= FLAG_Q;
                            r[rd] = (u32)(s32)v;
                            return;
                        }
                        case 1: {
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
                        case 2: {
                            s64 acc = ((s64)(s32)r[rd] << 32) | (u64)r[rn];
                            s64 rr = acc + (s64)av * (s64)bv;
                            r[rn] = (u32)rr;
                            r[rd] = (u32)(rr >> 32);
                            return;
                        }
                        default: {
                            r[rd] = (u32)(av * bv);
                            return;
                        }
                    }
                }
                // MRS / MSR
                if ((op & 0x0FFF0000) == 0x010F0000) { r[(op >> 12) & 0xF] = cpsr; return; }
                if ((op & 0x0FFF0000) == 0x014F0000) { r[(op >> 12) & 0xF] = bank_spsr[ModeIdx()]; return; }
                if ((op & 0x0FB0FFF0) == 0x0120F000) {
                    u32 rm = op & 0xF;
                    u32 val = Reg(rm, pc);
                    u32 mask = 0;
                    if (op & (1u << 16)) mask |= 0x000000FF;
                    if (op & (1u << 17)) mask |= 0x0000FF00;
                    if (op & (1u << 18)) mask |= 0x00FF0000;
                    if (op & (1u << 19)) mask |= 0xFF000000;
                    u32 oldmode = cpsr & 0x1F;
                    if (op & (1u << 22)) {
                        bank_spsr[ModeIdx()] = (bank_spsr[ModeIdx()] & ~mask) | (val & mask);
                    } else {
                        u32 nc = (cpsr & ~mask) | (val & mask);
                        if ((nc & 0x1F) != oldmode) {
                            u32 saveCs = nc;
                            SwapBanks(ModeIdx(), ModeIdxOf(nc));
                            cpsr = saveCs;
                        } else {
                            cpsr = nc;
                        }
                    }
                    return;
                }
                // BX / BLX 寄存器
                if ((op & 0x0FFFFFF0) == 0x012FFF10 || (op & 0x0FFFFFF0) == 0x012FFF30) {
                    u32 rm = op & 0xF;
                    u32 target = Reg(rm, pc);
                    if ((op & 0x0FFFFFF0) == 0x012FFF30) r[14] = pc + 4;
                    BranchTo(target);
                    return;
                }
                // BKPT
                if ((op & 0x0FF000F0) == 0x01200070) {
                    bus->OnUndefined(op, false);
                    EnterException(0x04, MODE_UND, pc + 4, true, false, true);
                    return;
                }
            }
        } else if ((op & 0x0FB0F000u) == 0x0320F000u) {   // MSR imm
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
    }

    // ---------- 块传送 LDM / STM（bits[27:25] = 100）----------
    if ((op & 0x0E000000u) == 0x08000000u) {
        u32 rn = (op >> 16) & 0xF;
        bool P = (op >> 24) & 1, U = (op >> 23) & 1, S = (op >> 22) & 1;
        bool W = (op >> 21) & 1, L = (op >> 20) & 1;
        u32 list = op & 0xFFFF;
        u32 n = BitCount(list);
        u32 addr = Reg(rn, pc);
        u32 start = P ? (U ? addr + 4 : addr - 4 * n) : (U ? addr : addr - 4 * n + 4);
        u32 ea = start;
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
            for (u32 m = list; m; m &= m - 1u) {
                int i = __builtin_ctz(m);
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
        } else {
            for (u32 m = list; m; m &= m - 1u) {
                int i = __builtin_ctz(m);
                bus->Write32(ea & ~3u, getr(i));
                ea += 4;
            }
        }
        if (W) r[rn] = U ? addr + 4 * n : addr - 4 * n;
        (void)curIdx;
        return;
    }

    // ---------- SWI（bits[27:24] = 1111）----------
    if ((op & 0x0F000000u) == 0x0F000000u) {
        u32 swiNum = (op >> 16) & 0xFFu;
        if (swiNum == 0) swiNum = op & 0xFFu;
        DoSwi(swiNum);
        return;
    }

    // ---------- 协处理器（bits[27:26] = 11）----------
    if ((op & 0x0C000000u) == 0x0C000000u) {
        u32 cpnum = (op >> 8) & 0xF;
        if (cpnum == 15) {
            u32 crn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF, crm = op & 0xF;
            u32 op2 = (op >> 5) & 7u;
            bool L = (op >> 20) & 1;
            if (L) {
                u32 v = 0;
                if (crn == 1) v = 0x00012078;
                else if (crn == 9 && crm == 1 && op2 == 0) v = dtcmBase | 0x0Au;
                else if (crn == 9 && crm == 1 && op2 == 1) v = 0x00000020u;
                else v = 0;
                r[rd] = v;
            } else {
                if (crn == 7 && crm == 0 && op2 == 4) {
                    AdvanceHaltPointPastBxLr();
                    halted = true; haltEnterCnt++;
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
        return;
    }

    bus->OnUndefined(op, false);
    EnterException(0x04, MODE_UND, pc + 4, true, false, true);
}

template<typename BusT>
inline void CPU<BusT>::ExecARM(u32 op)
{
    u32 pc = CurPC();
    u32 cond = op >> 28;
    if (__builtin_expect(cond != 0xEu, 0)) {
        if (__builtin_expect(cond == 0xFu, 0)) {
            if ((op & 0x0E000000u) == 0x0A000000u) {
                u32 off = op & 0x00FFFFFFu;
                if (off & 0x00800000u) off |= 0xFF000000u;
                u32 target = pc + 8 + (off << 2) + ((op >> 23) & 2u);
                r[14] = pc + 4;
                cpsr |= FLAG_T;
                r[15] = target & ~1u;
                return;
            }
            bus->OnUndefined(op, false);
            return;
        }
        if (!Cond(cond)) return;
    }

    // 热路径 1：B / BL（bits[27:25] == 101）
    if ((op & 0x0E000000u) == 0x0A000000u) {
        u32 off = op & 0x00FFFFFFu;
        if (off & 0x00800000u) off |= 0xFF000000u;
        u32 target = pc + 8 + (off << 2);
        if (op & (1u << 24)) r[14] = pc + 4;
        r[15] = target & ~3u;
        return;
    }

    // 热路径 2：普通数据处理（bits[27:26] == 00）
    if ((op & 0x0C000000u) == 0x00000000u) {
        bool I = (op >> 25) & 1;
        if (!I) {
            if (__builtin_expect((op & 0x90u) == 0x90u || (op & 0x01900000u) == 0x01000000u, 0)) {
                // 仅当确实命中扩展编码时进入慢路径（普通寄存器移位 DP 如 bit7=1,bit4=0 不受影响）
                if ((op & 0x90u) == 0x90u) {
                    if ((op & 0x0FC000F0u) == 0x00000090u ||
                        (op & 0x0F8000F0u) == 0x00800090u ||
                        (op & 0x0FB00FF0u) == 0x01000090u ||
                        (op & 0x0E1000D0u) == 0x000000D0u ||
                        ((op & 0x0E000090u) == 0x00000090u && (op & 0x60u) != 0u)) {
                        ExecARMSlow(op, pc);
                        return;
                    }
                }
                if ((op & 0x01900000u) == 0x01000000u) {
                    if ((op & 0x0FFF0FF0u) == 0x016F0F10u ||
                        (op & 0x0F9000F0u) == 0x01000050u ||
                        (op & 0x0F900090u) == 0x01000080u ||
                        (op & 0x0FFF0000u) == 0x010F0000u ||
                        (op & 0x0FFF0000u) == 0x014F0000u ||
                        (op & 0x0FB0FFF0u) == 0x0120F000u ||
                        (op & 0x0FFFFFF0u) == 0x012FFF10u ||
                        (op & 0x0FFFFFF0u) == 0x012FFF30u ||
                        (op & 0x0FF000F0u) == 0x01200070u) {
                        ExecARMSlow(op, pc);
                        return;
                    }
                }
            }
        } else if (__builtin_expect((op & 0x0FB0F000u) == 0x0320F000u, 0)) {
            ExecARMSlow(op, pc);
            return;
        }

        bool S = (op >> 20) & 1;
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
            if (op & 0x10) {
                u32 rs = (op >> 8) & 0xF;
                amt = Reg(rs, pc) & 0xFF;
                if (rs == 15) amt = (pc + 12) & 0xFF;
                u32 v = (rm == 15) ? (pc + 8) : r[rm];
                op2 = (amt == 0) ? v : Shift(v, type, amt, shcarry);
            } else {
                amt = (op >> 7) & 0x1F;
                u32 v = (rm == 15) ? (pc + 8) : r[rm];
                if (type == 0 && amt == 0) op2 = v;
                else if (amt == 0 && (type == 1 || type == 2)) {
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
            case 0x2: res = SubWithCarry(a, b, true, S);  setFlags = false; break;
            case 0x3: res = SubWithCarry(b, a, true, S);  setFlags = false; break;
            case 0x4: res = AddWithCarry(a, b, 0, S);     setFlags = false; break;
            case 0x5: res = AddWithCarry(a, b, GetFlag(FLAG_C) ? 1 : 0, S); setFlags = false; break;
            case 0x6: res = SubWithCarry(a, b, GetFlag(FLAG_C), S); setFlags = false; break;
            case 0x7: res = SubWithCarry(b, a, GetFlag(FLAG_C), S); setFlags = false; break;
            case 0x8: res = a & b; writeRes = false; break;
            case 0x9: res = a ^ b; writeRes = false; break;
            case 0xA: res = SubWithCarry(a, b, true, true); writeRes = false; setFlags = false; break;
            case 0xB: res = AddWithCarry(a, b, 0, true);    writeRes = false; setFlags = false; break;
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
            if (__builtin_expect(rd == 15, 0)) {
                if (S) ExecARMExceptionReturn(res);
                else   BranchTo(res);
            } else {
                r[rd] = res;
            }
        }
        return;
    }

    // 热路径 3：单数据传送 LDR / STR（bits[27:26] == 01）
    if ((op & 0x0C000000u) == 0x04000000u) {
        u32 rn = (op >> 16) & 0xF, rd = (op >> 12) & 0xF;
        bool I = (op >> 25) & 1, P = (op >> 24) & 1, U = (op >> 23) & 1;
        bool B = (op >> 22) & 1, W = (op >> 21) & 1, L = (op >> 20) & 1;
        u32 off;
        if (!I) {
            off = op & 0xFFF;
        } else {
            u32 rm = op & 0xF;
            int st = (int)((op >> 5) & 3);
            u32 sa = (op >> 7) & 0x1F;
            bool c = false;
            u32 base = (rm == 15) ? (pc + 12) : Reg(rm, pc);
            off = Shift(base, st, sa, c);
        }
        u32 addr = (rn == 15) ? (pc + 8) : r[rn];
        u32 ea = P ? (U ? addr + off : addr - off) : addr;
        if (L) {
            u32 v = B ? bus->Read8(ea) : bus->Read32(ea & ~3u);
            if (__builtin_expect(rd == 15, 0)) BranchTo(v);
            else r[rd] = v;
        } else {
            if (B) bus->Write8(ea, (u8)r[rd]);
            else   bus->Write32(ea & ~3u, r[rd]);
        }
        if (!P || W) r[rn] = U ? addr + off : addr - off;
        return;
    }

    ExecARMSlow(op, pc);
}
