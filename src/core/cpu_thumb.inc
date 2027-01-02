// cpu_thumb.inc - Thumb 指令执行（被 cpu.h 包含）
// 采用 ARM ARM 标准 Thumb 格式 1-19 的 32 路稠密跳转表分派（op >> 11）
#pragma once

template<typename BusT>
void CPU<BusT>::ExecThumb(u16 op)
{
    u32 pc = CurPC();               // 本指令地址

    switch (op >> 11) {
        // ======== 格式 1: 00000..00010 移位立即数（LSL / LSR / ASR）========
        case 0: {   // LSL Rd, Rs, #imm5
            u32 rs = (op >> 3) & 0x7, rd = op & 0x7;
            u32 amt = (op >> 6) & 0x1F;
            u32 v = r[rs];
            if (amt == 0) {         // LSL #0：不影响标志
                r[rd] = v;
                return;
            }
            bool carry = GetFlag(FLAG_C);
            u32 res = Shift(v, 0, amt, carry);
            r[rd] = res;
            SetNZ(res);
            SetFlag(FLAG_C, carry);
            return;
        }
        case 1: {   // LSR Rd, Rs, #imm5
            u32 rs = (op >> 3) & 0x7, rd = op & 0x7;
            u32 amt = (op >> 6) & 0x1F;
            u32 v = r[rs];
            bool carry = GetFlag(FLAG_C);
            u32 res;
            if (amt == 0) { carry = (v >> 31) & 1; res = 0; }
            else res = Shift(v, 1, amt, carry);
            r[rd] = res;
            SetNZ(res);
            SetFlag(FLAG_C, carry);
            return;
        }
        case 2: {   // ASR Rd, Rs, #imm5
            u32 rs = (op >> 3) & 0x7, rd = op & 0x7;
            u32 amt = (op >> 6) & 0x1F;
            u32 v = r[rs];
            bool carry = GetFlag(FLAG_C);
            u32 res;
            if (amt == 0) { carry = (v >> 31) & 1; res = (u32)((s32)v >> 31); }
            else res = Shift(v, 2, amt, carry);
            r[rd] = res;
            SetNZ(res);
            SetFlag(FLAG_C, carry);
            return;
        }
        // ======== 格式 2: 00011 ADD/SUB Rd, Rs, Rn/#imm3 ========
        case 3: {
            u32 I = (op >> 10) & 1, sub = (op >> 9) & 1;
            u32 rn = (op >> 3) & 0x7, rd = op & 0x7;
            u32 op2 = I ? ((op >> 6) & 0x7) : r[(op >> 6) & 0x7];
            u32 a = r[rn];
            if (sub) r[rd] = SubWithCarry(a, op2, true, true);
            else     r[rd] = AddWithCarry(a, op2, 0, true);
            return;
        }
        // ======== 格式 3: 001xx MOV/CMP/ADD/SUB 立即数 ========
        case 4: {   // MOV Rd, #imm8（C/V 不变）
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            r[rd] = SetNZ(imm);
            return;
        }
        case 5: {   // CMP Rd, #imm8
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            SubWithCarry(r[rd], imm, true, true);
            return;
        }
        case 6: {   // ADD Rd, #imm8
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            r[rd] = AddWithCarry(r[rd], imm, 0, true);
            return;
        }
        case 7: {   // SUB Rd, #imm8
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            r[rd] = SubWithCarry(r[rd], imm, true, true);
            return;
        }
        // ======== 格式 4 / 5: 01000 ALU 操作 / 高寄存器操作 / BX / BLX ========
        case 8: {
            if ((op & 0x0400) == 0) {
                // ---- 格式 4: 010000 ALU 操作 ----
                u32 o = (op >> 6) & 0xF, rs = (op >> 3) & 0x7, rd = op & 0x7;
                u32 a = r[rd], b = r[rs];
                bool carry = GetFlag(FLAG_C);
                switch (o) {
                    case 0x0: r[rd] = SetNZ(a & b); break;
                    case 0x1: r[rd] = SetNZ(a ^ b); break;
                    case 0x2: case 0x3: case 0x4: {
                        u32 amt = b & 0xFF;
                        u32 res = (amt == 0) ? a : Shift(a, o - 2, amt, carry);
                        r[rd] = res; SetNZ(res);
                        if (amt != 0) SetFlag(FLAG_C, carry);
                        break; }
                    case 0x5: r[rd] = AddWithCarry(a, b, GetFlag(FLAG_C) ? 1 : 0, true); break;
                    case 0x6: r[rd] = SubWithCarry(a, b, GetFlag(FLAG_C), true); break;
                    case 0x7: { u32 amt = b & 0xFF; u32 res = (amt == 0) ? a : Shift(a, 3, amt, carry);
                                r[rd] = res; SetNZ(res); if (amt != 0) SetFlag(FLAG_C, carry); break; }
                    case 0x8: SetNZ(a & b); break;                          // TST
                    case 0x9: r[rd] = SubWithCarry(0, b, true, true); break; // NEG
                    case 0xA: SubWithCarry(a, b, true, true); break;         // CMP
                    case 0xB: AddWithCarry(a, b, 0, true); break;            // CMN
                    case 0xC: r[rd] = SetNZ(a | b); break;
                    case 0xD: { u32 res = a * b; r[rd] = res; SetNZ(res); break; }
                    case 0xE: r[rd] = SetNZ(a & ~b); break;
                    case 0xF: r[rd] = SetNZ(~b); break;
                }
            } else {
                // ---- 格式 5: 010001 高寄存器操作 / BX / BLX ----
                u32 o = (op >> 8) & 0x3;
                u32 rs = ((op >> 3) & 0x7) | (((op >> 6) & 1) << 3);   // H2
                u32 rd = (op & 0x7) | (((op >> 7) & 1) << 3);          // H1
                u32 a = Reg(rd, pc), b = Reg(rs, pc);
                if (o == 0x3) {                     // BX / BLX
                    if (op & 0x80) { r[14] = (pc + 2) | 1; BranchTo(b); return; }  // BLX Rm：按 bit0 切 ARM/Thumb
                    BranchTo(b);
                    return;
                }
                switch (o) {
                    case 0x0: { u32 res = a + b; if (rd == 15) r[15] = res & ~1u; else r[rd] = res; break; }  // ADD（不改标志）
                    case 0x1: SubWithCarry(a, b, true, true); break;                                          // CMP
                    case 0x2: if (rd == 15) r[15] = b & ~1u; else r[rd] = b; break;                           // MOV
                }
            }
            return;
        }
        // ======== 格式 6: 01001 PC 相对加载 ========
        case 9: {
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            r[rd] = bus->Read32(((pc + 4) & ~3u) + imm * 4);
            return;
        }
        // ======== 格式 7/8: 0101x 寄存器偏移 / 符号扩展加载 ========
        case 10: {
            u32 o = (op >> 9) & 0x3, ro = (op >> 6) & 0x7, rb = (op >> 3) & 0x7, rd = op & 0x7;
            u32 addr = r[rb] + Reg(ro, pc);
            switch (o) {
                case 0x0: bus->Write32(addr & ~3u, r[rd]); break;             // STR
                case 0x1: bus->Write16(addr & ~1u, (u16)r[rd]); break;        // STRH
                case 0x2: bus->Write8(addr, (u8)r[rd]); break;                // STRB
                case 0x3: r[rd] = (u32)(s32)(s8)bus->Read8(addr); break;      // LDRSB
            }
            return;
        }
        case 11: {
            u32 o = (op >> 9) & 0x3, ro = (op >> 6) & 0x7, rb = (op >> 3) & 0x7, rd = op & 0x7;
            u32 addr = r[rb] + Reg(ro, pc);
            switch (o) {
                case 0x0: r[rd] = bus->Read32(addr & ~3u); break;             // LDR
                case 0x1: r[rd] = bus->Read16(addr & ~1u); break;             // LDRH
                case 0x2: r[rd] = bus->Read8(addr); break;                    // LDRB
                case 0x3: r[rd] = (u32)(s32)(s16)bus->Read16(addr & ~1u); break; // LDRSH
            }
            return;
        }
        // ======== 格式 9: 011xx 立即数偏移加载/存储（字/字节）========
        case 12: {  // STR Rd, [Rb, #imm5*4]
            u32 imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
            bus->Write32((r[rb] + imm * 4) & ~3u, r[rd]);
            return;
        }
        case 13: {  // LDR Rd, [Rb, #imm5*4]
            u32 imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
            r[rd] = bus->Read32((r[rb] + imm * 4) & ~3u);
            return;
        }
        case 14: {  // STRB Rd, [Rb, #imm5]
            u32 imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
            bus->Write8(r[rb] + imm, (u8)r[rd]);
            return;
        }
        case 15: {  // LDRB Rd, [Rb, #imm5]
            u32 imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
            r[rd] = bus->Read8(r[rb] + imm);
            return;
        }
        // ======== 格式 10: 1000x LDRH/STRH 立即数 ========
        case 16: {  // STRH Rd, [Rb, #imm5*2]
            u32 imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
            bus->Write16((r[rb] + imm * 2) & ~1u, (u16)r[rd]);
            return;
        }
        case 17: {  // LDRH Rd, [Rb, #imm5*2]
            u32 imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
            r[rd] = bus->Read16((r[rb] + imm * 2) & ~1u);
            return;
        }
        // ======== 格式 11: 1001x SP 相对加载/存储 ========
        case 18: {  // STR Rd, [SP, #imm8*4]
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            bus->Write32((r[13] + imm * 4) & ~3u, r[rd]);
            return;
        }
        case 19: {  // LDR Rd, [SP, #imm8*4]
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            r[rd] = bus->Read32((r[13] + imm * 4) & ~3u);
            return;
        }
        // ======== 格式 12: 1010x 取得地址 ========
        case 20: {  // ADD Rd, PC, #imm8*4
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            r[rd] = ((pc + 4) & ~3u) + imm * 4;
            return;
        }
        case 21: {  // ADD Rd, SP, #imm8*4
            u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
            r[rd] = r[13] + imm * 4;
            return;
        }
        // ======== 格式 13: 1011x SP 调整 / PUSH / POP / 扩展 / REV / BKPT ========
        case 22: {
            u32 o = (op >> 9) & 0x3;
            if (o == 0x0) {  // ADD/SUB SP
                u32 imm = (op & 0x7F) * 4;
                r[13] += ((op >> 7) & 1) ? -(s32)imm : (s32)imm;
                return;
            }
            if (o == 0x1) {  // SXTH/SXTB/UXTH/UXTB（ARMv5，0xB2xx）
                u32 rd = (op >> 2) & 0x7, rs = op & 0x7;
                u32 hv = (op >> 6) & 0x3;        // 00=SXTH 01=SXTB 10=UXTH 11=UXTB
                switch (hv) {
                    case 0: r[rd] = (u32)(s32)(s16)(r[rs] & 0xFFFF); break;
                    case 1: r[rd] = (u32)(s32)(s8)(r[rs] & 0xFF); break;
                    case 2: r[rd] = r[rs] & 0xFFFF; break;
                    case 3: r[rd] = r[rs] & 0xFF; break;
                }
                return;
            }
            if (o == 0x2) {  // PUSH
                u32 list = op & 0xFF; if (op & 0x100) list |= 1u << 14;
                u32 cnt = BitCount(list);
                r[13] -= cnt * 4u;
                u32 addr = r[13] & ~3u;
                for (u32 m = list; m; m &= m - 1u) {
                    int i = __builtin_ctz(m);
                    bus->Write32(addr, r[i]);
                    addr += 4u;
                }
                return;
            }
            bus->OnUndefined(op, true);
            return;
        }
        case 23: {
            u32 o = (op >> 9) & 0x3;
            if (o == 0x1) {  // REV/REV16/REVSH（0xBAxx）
                u32 rd = (op >> 2) & 0x7, rs = op & 0x7;
                u32 v = r[rs], res;
                if ((op & 0x0300) == 0x0000) res = ((v & 0xFF) << 24) | ((v & 0xFF00) << 8) | ((v >> 8) & 0xFF00) | ((v >> 24) & 0xFF);   // REV
                else if ((op & 0x0300) == 0x0100) res = ((v & 0xFF) << 8) | ((v >> 8) & 0xFF) | ((v & 0xFF0000) << 8) | ((v >> 8) & 0xFF0000); // REV16
                else res = (u32)(s32)(s16)((s16)((v & 0xFF) << 8) | ((v >> 8) & 0xFF));  // REVSH
                r[rd] = res;
                return;
            }
            if (o == 0x2) {  // POP
                u32 list = op & 0xFF;
                for (u32 m = list; m; m &= m - 1u) {
                    int i = __builtin_ctz(m);
                    r[i] = bus->Read32(r[13] & ~3u);
                    r[13] += 4;
                }
                if (op & 0x100) {
                    u32 v = bus->Read32(r[13] & ~3u); r[13] += 4;
                    // ARMv5TE (NDS ARM9) 支持 POP {pc} 按 bit0 切 ARM；ARMv4T (GBA / NDS ARM7) 恒保持 Thumb 态
                    if (vectorBase == 0xFFFF0000u) BranchTo(v);
                    else                           r[15] = v & ~1u;
                }
                return;
            }
            if (o == 0x3) return;    // BKPT（忽略）
            bus->OnUndefined(op, true);
            return;
        }
        // ======== 格式 14: 1100x 多寄存器加载/存储 ========
        case 24: {  // STMIA Rb!, {rlist}
            u32 rb = (op >> 8) & 0x7, list = op & 0xFF;
            u32 addr = r[rb];
            for (u32 m = list; m; m &= m - 1u) {
                int i = __builtin_ctz(m);
                bus->Write32(addr & ~3u, r[i]);
                addr += 4;
            }
            r[rb] = addr;
            return;
        }
        case 25: {  // LDMIA Rb!, {rlist}
            u32 rb = (op >> 8) & 0x7, list = op & 0xFF;
            u32 addr = r[rb];
            for (u32 m = list; m; m &= m - 1u) {
                int i = __builtin_ctz(m);
                r[i] = bus->Read32(addr & ~3u);
                addr += 4;
            }
            r[rb] = addr;
            return;
        }
        // ======== 格式 15: 1101x 条件分支 / SWI ========
        case 26: {  // B<cond> (cond 0..7)
            u32 cond = (op >> 8) & 0xF;
            if (Cond(cond)) {
                u32 off = op & 0xFF;
                if (off & 0x80) off |= 0xFFFFFF00;
                r[15] = pc + 4 + (off << 1);
            }
            return;
        }
        case 27: {  // B<cond> (cond 8..14) / SWI (cond 0xF)
            u32 cond = (op >> 8) & 0xF;
            if (cond == 0xF) {                       // SWI（进 SVC 上下文执行 HLE，见 DoSwi）
                DoSwi(op & 0xFF);
                return;
            }
            if (Cond(cond)) {
                u32 off = op & 0xFF;
                if (off & 0x80) off |= 0xFFFFFF00;
                r[15] = pc + 4 + (off << 1);
            }
            return;
        }
        // ======== 格式 16: 11100 无条件分支 ========
        case 28: {
            u32 off = op & 0x7FF;
            if (off & 0x400) off |= 0xFFFFF800;
            r[15] = pc + 4 + (off << 1);
            return;
        }
        // ======== 格式 19: 11101 单独后置半字（两步式 BLX）========
        case 29: {
            u32 target = r[14] + ((u32)(op & 0x7FFu) << 1);
            r[14] = (pc + 2) | 1u;
            cpsr &= ~FLAG_T;
            r[15] = target & ~3u;
            return;
        }
        // ======== 格式 17/18/19: 11110 长分支 BL/BLX 前置半字（ARMv5TE 23 位有符号偏移）========
        case 30: {
            u16 hw2 = bus->Read16((pc + 2) & ~1u);
            s32 hi = (s32)((u32)(op & 0x7FFu) << 21) >> 9;   // sext(imm11) << 12
            if ((hw2 & 0xE800) == 0xE800) {
                u32 target = (u32)((s32)(pc + 4) + hi) + ((u32)(hw2 & 0x7FFu) << 1);
                r[14] = (pc + 4) | 1u;
                if ((hw2 & 0xF800) == 0xE800) {     // BLX 立即数（v5TE）：切换到 ARM 并 4 字节对齐
                    cpsr &= ~FLAG_T;
                    r[15] = target & ~3u;
                } else {                            // BL：仍为 Thumb
                    r[15] = target & ~1u;
                }
                return;
            }
            r[14] = (u32)((s32)(pc + 4) + hi);
            return;
        }
        // ======== 格式 19: 11111 单独后置半字（两步式 BL）========
        case 31: {
            u32 target = r[14] + ((u32)(op & 0x7FFu) << 1);
            r[14] = (pc + 2) | 1u;
            r[15] = target & ~1u;
            return;
        }
    }
    bus->OnUndefined(op, true);
}