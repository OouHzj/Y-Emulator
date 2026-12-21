// cpu_thumb.inc - Thumb 指令执行（被 cpu.h 包含）
// 采用 ARM ARM 标准 Thumb 格式 1-19 的掩码分派
#pragma once

template<typename BusT>
void CPU<BusT>::ExecThumb(u16 op)
{
    u32 pc = CurPC();               // 本指令地址
    u32 r15r = pc + 4;              // Thumb 读 R15 的基准（指令地址+4）

    // ======== 格式 1 / 2: 000xx ========
    if ((op & 0xE000) == 0x0000) {
        if ((op & 0x1800) == 0x1800) {
            // ---- 格式 2: ADD/SUB Rd, Rs, Rn/#imm3 ----
            u32 I = (op >> 10) & 1, sub = (op >> 9) & 1;
            u32 rn = (op >> 3) & 0x7, rd = op & 0x7;
            u32 op2 = I ? ((op >> 6) & 0x7) : r[(op >> 6) & 0x7];
            u32 a = r[rn];
            if (sub) r[rd] = SubWithCarry(a, op2, true, true);
            else     r[rd] = AddWithCarry(a, op2, 0, true);
            return;
        }
        // ---- 格式 1: 移位立即数 ----
        u32 type = (op >> 11) & 0x3;       // 0=LSL 1=LSR 2=ASR
        u32 rs = (op >> 3) & 0x7, rd = op & 0x7;
        u32 amt = (op >> 6) & 0x1F;
        u32 v = r[rs];
        bool carry = GetFlag(FLAG_C);
        u32 res;
        if (type == 0 && amt == 0) {        // LSL #0：不影响标志
            r[rd] = v;
            return;
        }
        if (type == 1 && amt == 0) { carry = (v >> 31) & 1; res = 0; }
        else if (type == 2 && amt == 0) { carry = (v >> 31) & 1; res = (u32)((s32)v >> 31); }
        else res = Shift(v, type, amt, carry);
        r[rd] = res;
        SetNZ(res);
        SetFlag(FLAG_C, carry);
        return;
    }
    // ======== 格式 3: 001xx MOV/CMP/ADD/SUB 立即数 ========
    if ((op & 0xE000) == 0x2000) {
        u32 o = (op >> 11) & 0x3, rd = (op >> 8) & 0x7, imm = op & 0xFF;
        switch (o) {
            case 0: r[rd] = SetNZ(imm); break;                        // MOV：C/V 不变
            case 1: SubWithCarry(r[rd], imm, true, true); break;      // CMP
            case 2: r[rd] = AddWithCarry(r[rd], imm, 0, true); break; // ADD
            case 3: r[rd] = SubWithCarry(r[rd], imm, true, true); break;
        }
        return;
    }
    // ======== 格式 4: 010000 ALU 操作 ========
    if ((op & 0xFC00) == 0x4000) {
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
        return;
    }
    // ======== 格式 5: 010001 高寄存器操作 / BX ========
    if ((op & 0xFC00) == 0x4400) {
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
        return;
    }
    // ======== 格式 6: 01001 PC 相对加载 ========
    if ((op & 0xF800) == 0x4800) {
        u32 rd = (op >> 8) & 0x7, imm = op & 0xFF;
        r[rd] = bus->Read32(((pc + 4) & ~3u) + imm * 4);
        return;
    }
    // ======== 格式 7/8: 0101 寄存器偏移 / 符号扩展加载 ========
    if ((op & 0xF000) == 0x5000) {
        u32 o = (op >> 9) & 0x7, ro = (op >> 6) & 0x7, rb = (op >> 3) & 0x7, rd = op & 0x7;
        u32 addr = r[rb] + Reg(ro, pc);
        switch (o) {
            case 0x0: bus->Write32(addr & ~3u, r[rd]); break;             // STR
            case 0x1: bus->Write16(addr & ~1u, (u16)r[rd]); break;        // STRH
            case 0x2: bus->Write8(addr, (u8)r[rd]); break;                // STRB
            case 0x3: r[rd] = (u32)(s32)(s8)bus->Read8(addr); break;      // LDRSB
            case 0x4: r[rd] = bus->Read32(addr & ~3u); break;             // LDR
            case 0x5: r[rd] = bus->Read16(addr & ~1u); break;             // LDRH
            case 0x6: r[rd] = bus->Read8(addr); break;                    // LDRB
            case 0x7: r[rd] = (u32)(s32)(s16)bus->Read16(addr & ~1u); break; // LDRSH
        }
        return;
    }
    // ======== 格式 9: 011xx 立即数偏移加载/存储（字/字节）========
    if ((op & 0xE000) == 0x6000) {
        u32 B = (op >> 12) & 1, L = (op >> 11) & 1;
        u32 imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
        u32 addr = r[rb] + (B ? imm : imm * 4);
        if (L) r[rd] = B ? bus->Read8(addr) : bus->Read32(addr & ~3u);
        else { if (B) bus->Write8(addr, (u8)r[rd]); else bus->Write32(addr & ~3u, r[rd]); }
        return;
    }
    // ======== 格式 10: 1000 LDRH/STRH 立即数 ========
    if ((op & 0xF000) == 0x8000) {
        u32 L = (op >> 11) & 1, imm = (op >> 6) & 0x1F, rb = (op >> 3) & 0x7, rd = op & 0x7;
        u32 addr = r[rb] + imm * 2;
        if (L) r[rd] = bus->Read16(addr & ~1u);
        else bus->Write16(addr & ~1u, (u16)r[rd]);
        return;
    }
    // ======== 格式 11: 1001 SP 相对加载/存储 ========
    if ((op & 0xF000) == 0x9000) {
        u32 L = (op >> 11) & 1, rd = (op >> 8) & 0x7, imm = op & 0xFF;
        u32 addr = r[13] + imm * 4;
        if (L) r[rd] = bus->Read32(addr & ~3u);
        else bus->Write32(addr & ~3u, r[rd]);
        return;
    }
    // ======== 格式 12: 1010 取得地址 ========
    if ((op & 0xF000) == 0xA000) {
        u32 sp = (op >> 11) & 1, rd = (op >> 8) & 0x7, imm = op & 0xFF;
        r[rd] = (sp ? r[13] : ((pc + 4) & ~3u)) + imm * 4;
        return;
    }
    // ======== 格式 13: 1011 SP 调整 / PUSH / POP / 扩展 / REV ========
    if ((op & 0xF000) == 0xB000) {
        u32 o = (op >> 9) & 0x7;
        if (o == 0x0) { u32 imm = (op & 0x7F) * 4; r[13] += ((op >> 7) & 1) ? -(s32)imm : (s32)imm; return; }  // ADD/SUB SP
        if (o == 0x1) {   // SXTH/SXTB/UXTH/UXTB（ARMv5，0xB2xx）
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
        if (o == 0x2) {   // PUSH
            u32 list = op & 0xFF; if (op & 0x100) list |= 1u << 14;
            for (int i = 15; i >= 0; i--) if (list & (1u << i)) { r[13] -= 4; bus->Write32(r[13] & ~3u, r[i]); }
            return;
        }
        if (o == 0x5) {   // REV/REV16/REVSH（0xBAxx）
            u32 rd = (op >> 2) & 0x7, rs = op & 0x7;
            u32 v = r[rs], res;
            if ((op & 0x0300) == 0x0000) res = ((v & 0xFF) << 24) | ((v & 0xFF00) << 8) | ((v >> 8) & 0xFF00) | ((v >> 24) & 0xFF);   // REV
            else if ((op & 0x0300) == 0x0100) res = ((v & 0xFF) << 8) | ((v >> 8) & 0xFF) | ((v & 0xFF0000) << 8) | ((v >> 8) & 0xFF0000); // REV16
            else res = (u32)(s32)(s16)((s16)((v & 0xFF) << 8) | ((v >> 8) & 0xFF));  // REVSH
            r[rd] = res;
            return;
        }
        if (o == 0x6) {   // POP
            u32 list = op & 0xFF;
            for (int i = 0; i < 8; i++) if (list & (1u << i)) { r[i] = bus->Read32(r[13] & ~3u); r[13] += 4; }
            if (op & 0x100) {
                u32 v = bus->Read32(r[13] & ~3u); r[13] += 4;
                // ARMv5TE (NDS ARM9) 支持 POP {pc} 按 bit0 切 ARM；ARMv4T (GBA / NDS ARM7) 恒保持 Thumb 态
                if (vectorBase == 0xFFFF0000u) BranchTo(v);
                else                           r[15] = v & ~1u;
            }
            return;
        }
        if (o == 0x7) return;    // BKPT（忽略）
        bus->OnUndefined(op, true);
        return;
    }
    // ======== 格式 14: 1100 多寄存器加载/存储 ========
    if ((op & 0xF000) == 0xC000) {
        u32 L = (op >> 11) & 1, rb = (op >> 8) & 0x7, list = op & 0xFF;
        u32 addr = r[rb];
        for (int i = 0; i < 8; i++) if (list & (1u << i)) {
            if (L) r[i] = bus->Read32(addr & ~3u);
            else    bus->Write32(addr & ~3u, r[i]);
            addr += 4;
        }
        r[rb] = addr;
        return;
    }
    // ======== 格式 15: 1101 条件分支 / SWI ========
    if ((op & 0xF000) == 0xD000) {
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
    if ((op & 0xF800) == 0xE000) {
        u32 off = op & 0x7FF;
        if (off & 0x400) off |= 0xFFFFF800;
        r[15] = pc + 4 + (off << 1);
        return;
    }
    // ======== 格式 17/18/19: 长分支 BL/BLX（ARMv5TE 23 位有符号偏移）========
    if ((op & 0xF800) == 0xF000) {              // 第一半（11110）；第二半 11111=BL / 11101=BLX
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
    if ((op & 0xE800) == 0xE800) {              // 单独后置半字（两步式 BL/BLX）
        u32 target = r[14] + ((u32)(op & 0x7FFu) << 1);
        r[14] = (pc + 2) | 1u;
        if ((op & 0xF800) == 0xE800) {
            cpsr &= ~FLAG_T;
            r[15] = target & ~3u;
        } else {
            r[15] = target & ~1u;
        }
        return;
    }
    bus->OnUndefined(op, true);
}